#include "desktop_track_decoder.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propvarutil.h>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "propsys.lib")

namespace {

template <typename T>
struct ComPtr {
  T* value = nullptr;
  ComPtr() = default;
  ComPtr(const ComPtr&) = delete;
  ComPtr& operator=(const ComPtr&) = delete;
  ~ComPtr() { reset(); }
  void reset() { if (value) { value->Release(); value = nullptr; } }
  T** put() { reset(); return &value; }
  T* operator->() const { return value; }
  explicit operator bool() const { return value != nullptr; }
};

// O Media Foundation roda em MTA; a thread de leitura do player nunca
// inicializou COM, então cada thread que toca no decoder se registra uma vez.
void ensureThreadCom() {
  struct Guard {
    bool ok;
    Guard() : ok(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {}
    ~Guard() { if (ok) CoUninitialize(); }
  };
  thread_local Guard guard;
}

bool startMediaFoundation() {
  static const bool started = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
  return started;
}

std::wstring widen(const std::string& utf8) {
  if (utf8.empty()) return {};
  const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
  std::wstring wide(static_cast<std::size_t>(std::max(size, 0)), L'\0');
  if (size > 0) MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), size);
  return wide;
}

class MediaFoundationTrack final : public hook_keys::TrackDecoder {
public:
  static std::unique_ptr<MediaFoundationTrack> open(const std::string& path, double rate) {
    ensureThreadCom();
    if (!startMediaFoundation()) return nullptr;
    auto track = std::unique_ptr<MediaFoundationTrack>(new MediaFoundationTrack());
    track->rate_ = rate;
    if (FAILED(MFCreateSourceReaderFromURL(widen(path).c_str(), nullptr, track->reader_.put()))) return nullptr;
    track->reader_->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE);
    track->reader_->SetStreamSelection(MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE);
    ComPtr<IMFMediaType> type;
    if (FAILED(MFCreateMediaType(type.put()))) return nullptr;
    const UINT32 sampleRate = static_cast<UINT32>(std::lround(rate));
    type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    type->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
    type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
    type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, sampleRate);
    type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 32);
    type->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 8);
    type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, sampleRate * 8);
    type->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
    if (FAILED(track->reader_->SetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, type.value))) return nullptr;
    PROPVARIANT duration;
    PropVariantInit(&duration);
    if (FAILED(track->reader_->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &duration))) return nullptr;
    const auto hundredNanoseconds = duration.vt == VT_UI8 ? duration.uhVal.QuadPart : 0;
    PropVariantClear(&duration);
    track->frames_ = static_cast<std::uint64_t>(static_cast<double>(hundredNanoseconds) * rate / 1e7);
    return track->frames_ > 0 ? std::move(track) : nullptr;
  }

  std::uint64_t frameCount() const noexcept override { return frames_; }

  bool seek(std::uint64_t frame) noexcept override {
    ensureThreadCom();
    PROPVARIANT position;
    PropVariantInit(&position);
    position.vt = VT_I8;
    position.hVal.QuadPart = static_cast<LONGLONG>(static_cast<double>(frame) * 1e7 / rate_);
    const bool ok = SUCCEEDED(reader_->SetCurrentPosition(GUID_NULL, position));
    PropVariantClear(&position);
    pending_.clear();
    pendingOffset_ = 0;
    ended_ = false;
    return ok;
  }

  std::size_t read(float* stereo, std::size_t frames) noexcept override {
    ensureThreadCom();
    std::size_t written = 0;
    try {
      while (written < frames) {
        if (pendingOffset_ >= pending_.size()) {
          if (ended_ || !fill()) break;
          continue;
        }
        const auto available = (pending_.size() - pendingOffset_) / 2;
        const auto count = std::min(available, frames - written);
        std::memcpy(stereo + written * 2, pending_.data() + pendingOffset_, count * 2 * sizeof(float));
        pendingOffset_ += count * 2;
        written += count;
      }
    } catch (...) {}
    return written;
  }

private:
  MediaFoundationTrack() = default;

  bool fill() {
    pending_.clear();
    pendingOffset_ = 0;
    for (int attempt = 0; attempt < 64; ++attempt) {
      DWORD flags = 0;
      ComPtr<IMFSample> sample;
      if (FAILED(reader_->ReadSample(MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nullptr, &flags, nullptr, sample.put()))) {
        ended_ = true;
        return false;
      }
      if (flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR)) ended_ = true;
      if (!sample) {
        if (ended_) return false;
        continue;
      }
      ComPtr<IMFMediaBuffer> buffer;
      if (FAILED(sample->ConvertToContiguousBuffer(buffer.put()))) continue;
      BYTE* data = nullptr;
      DWORD length = 0;
      if (FAILED(buffer->Lock(&data, nullptr, &length))) continue;
      const auto floats = length / sizeof(float);
      pending_.assign(reinterpret_cast<const float*>(data), reinterpret_cast<const float*>(data) + floats - floats % 2);
      buffer->Unlock();
      if (!pending_.empty()) return true;
      if (ended_) return false;
    }
    return false;
  }

  ComPtr<IMFSourceReader> reader_;
  double rate_ = 48000.0;
  std::uint64_t frames_ = 0;
  std::vector<float> pending_;
  std::size_t pendingOffset_ = 0;
  bool ended_ = false;
};

} // namespace

std::unique_ptr<hook_keys::TrackDecoder> openDesktopTrack(const std::string& utf8Path, double renderRate) {
  try { return MediaFoundationTrack::open(utf8Path, renderRate); }
  catch (...) { return nullptr; }
}

#elif defined(__APPLE__)

#include <AudioToolbox/AudioToolbox.h>
#include <CoreFoundation/CoreFoundation.h>

namespace {

// AudioToolbox (ExtAudioFile) lê mp3, m4a/aac, wav, aiff, flac e já entrega
// estéreo float na taxa do motor; existe desde o macOS 10.6.
class ExtAudioTrack final : public hook_keys::TrackDecoder {
public:
  static std::unique_ptr<ExtAudioTrack> open(const std::string& path, double rate) {
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(
        kCFAllocatorDefault, reinterpret_cast<const UInt8*>(path.c_str()), static_cast<CFIndex>(path.size()), false);
    if (!url) return nullptr;
    auto track = std::unique_ptr<ExtAudioTrack>(new ExtAudioTrack());
    const OSStatus opened = ExtAudioFileOpenURL(url, &track->file_);
    CFRelease(url);
    if (opened != noErr || !track->file_) { track->file_ = nullptr; return nullptr; }

    AudioStreamBasicDescription source{};
    UInt32 size = sizeof(source);
    if (ExtAudioFileGetProperty(track->file_, kExtAudioFileProperty_FileDataFormat, &size, &source) != noErr ||
        source.mSampleRate <= 0) return nullptr;
    SInt64 fileFrames = 0;
    size = sizeof(fileFrames);
    if (ExtAudioFileGetProperty(track->file_, kExtAudioFileProperty_FileLengthFrames, &size, &fileFrames) != noErr ||
        fileFrames <= 0) return nullptr;

    AudioStreamBasicDescription client{};
    client.mSampleRate = rate;
    client.mFormatID = kAudioFormatLinearPCM;
    client.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
    client.mChannelsPerFrame = 2;
    client.mBitsPerChannel = 32;
    client.mBytesPerFrame = 8;
    client.mFramesPerPacket = 1;
    client.mBytesPerPacket = 8;
    if (ExtAudioFileSetProperty(track->file_, kExtAudioFileProperty_ClientDataFormat, sizeof(client), &client) != noErr) return nullptr;

    track->fileRate_ = source.mSampleRate;
    track->rate_ = rate;
    track->frames_ = static_cast<std::uint64_t>(static_cast<double>(fileFrames) * rate / source.mSampleRate);
    return track->frames_ > 0 ? std::move(track) : nullptr;
  }

  ~ExtAudioTrack() override { if (file_) ExtAudioFileDispose(file_); }

  std::uint64_t frameCount() const noexcept override { return frames_; }

  bool seek(std::uint64_t frame) noexcept override {
    const auto target = static_cast<SInt64>(static_cast<double>(frame) * fileRate_ / rate_);
    return ExtAudioFileSeek(file_, target) == noErr;
  }

  std::size_t read(float* stereo, std::size_t frames) noexcept override {
    std::size_t written = 0;
    while (written < frames) {
      UInt32 request = static_cast<UInt32>(std::min<std::size_t>(frames - written, 1u << 16));
      AudioBufferList list{};
      list.mNumberBuffers = 1;
      list.mBuffers[0].mNumberChannels = 2;
      list.mBuffers[0].mDataByteSize = request * 8;
      list.mBuffers[0].mData = stereo + written * 2;
      if (ExtAudioFileRead(file_, &request, &list) != noErr || request == 0) break;
      written += request;
    }
    return written;
  }

private:
  ExtAudioTrack() = default;
  ExtAudioFileRef file_ = nullptr;
  double fileRate_ = 48000.0;
  double rate_ = 48000.0;
  std::uint64_t frames_ = 0;
};

} // namespace

std::unique_ptr<hook_keys::TrackDecoder> openDesktopTrack(const std::string& utf8Path, double renderRate) {
  try { return ExtAudioTrack::open(utf8Path, renderRate); }
  catch (...) { return nullptr; }
}

#else

namespace {

// WAV PCM 16/24/32 e float 32, em memória, com reamostragem linear.
class WavTrack final : public hook_keys::TrackDecoder {
public:
  static std::unique_ptr<WavTrack> open(const std::string& path, double rate) {
    std::FILE* file = std::fopen(path.c_str(), "rb");
    if (!file) return nullptr;
    std::vector<unsigned char> bytes;
    unsigned char chunk[1 << 16];
    for (std::size_t read; (read = std::fread(chunk, 1, sizeof(chunk), file)) > 0;) bytes.insert(bytes.end(), chunk, chunk + read);
    std::fclose(file);
    if (bytes.size() < 44 || std::memcmp(bytes.data(), "RIFF", 4) != 0 || std::memcmp(bytes.data() + 8, "WAVE", 4) != 0) return nullptr;
    auto u16 = [&](std::size_t at) { return static_cast<unsigned>(bytes[at] | (bytes[at + 1] << 8)); };
    auto u32 = [&](std::size_t at) { return static_cast<std::uint32_t>(u16(at) | (u16(at + 2) << 16)); };
    unsigned format = 0, channels = 0, bits = 0;
    std::uint32_t sourceRate = 0;
    std::size_t dataAt = 0, dataSize = 0;
    for (std::size_t at = 12; at + 8 <= bytes.size();) {
      const auto size = u32(at + 4);
      if (std::memcmp(&bytes[at], "fmt ", 4) == 0 && at + 8 + 16 <= bytes.size()) {
        format = u16(at + 8); channels = u16(at + 10); sourceRate = u32(at + 12); bits = u16(at + 22);
      } else if (std::memcmp(&bytes[at], "data", 4) == 0) {
        dataAt = at + 8;
        dataSize = std::min<std::size_t>(size, bytes.size() - dataAt);
        break;
      }
      at += 8 + size + (size & 1);
    }
    const bool isFloat = format == 3 && bits == 32;
    if (!(format == 1 || isFloat) || channels < 1 || channels > 2 || sourceRate == 0 || dataSize == 0) return nullptr;
    if (!isFloat && bits != 16 && bits != 24 && bits != 32) return nullptr;
    const auto bytesPerSample = bits / 8;
    const auto sourceFrames = dataSize / (bytesPerSample * channels);
    std::vector<float> source(sourceFrames * 2);
    for (std::size_t frame = 0; frame < sourceFrames; ++frame) {
      float values[2] = {0, 0};
      for (unsigned channel = 0; channel < channels; ++channel) {
        const unsigned char* p = &bytes[dataAt + (frame * channels + channel) * bytesPerSample];
        float value;
        if (isFloat) std::memcpy(&value, p, 4);
        else if (bits == 16) value = static_cast<std::int16_t>(p[0] | (p[1] << 8)) / 32768.0f;
        else if (bits == 24) {
          std::int32_t v = p[0] | (p[1] << 8) | (p[2] << 16);
          if (v & 0x800000) v -= 0x1000000;
          value = static_cast<float>(v) / 8388608.0f;
        } else value = static_cast<float>(static_cast<std::int32_t>(p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<std::uint32_t>(p[3]) << 24)) / 2147483648.0);
        values[channel] = value;
      }
      if (channels == 1) values[1] = values[0];
      source[frame * 2] = values[0];
      source[frame * 2 + 1] = values[1];
    }
    auto track = std::unique_ptr<WavTrack>(new WavTrack());
    const double ratio = static_cast<double>(sourceRate) / rate;
    const auto outFrames = static_cast<std::size_t>(static_cast<double>(sourceFrames) / ratio);
    track->samples_.resize(outFrames * 2);
    for (std::size_t frame = 0; frame < outFrames; ++frame) {
      const double position = static_cast<double>(frame) * ratio;
      const auto index = static_cast<std::size_t>(position);
      const auto next = std::min(index + 1, sourceFrames - 1);
      const auto fraction = static_cast<float>(position - static_cast<double>(index));
      for (int channel = 0; channel < 2; ++channel) {
        const auto a = source[index * 2 + channel], b = source[next * 2 + channel];
        track->samples_[frame * 2 + channel] = a + (b - a) * fraction;
      }
    }
    return outFrames > 0 ? std::move(track) : nullptr;
  }

  std::uint64_t frameCount() const noexcept override { return samples_.size() / 2; }
  bool seek(std::uint64_t frame) noexcept override { position_ = std::min<std::uint64_t>(frame, frameCount()); return true; }
  std::size_t read(float* stereo, std::size_t frames) noexcept override {
    const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(frames, frameCount() - position_));
    std::memcpy(stereo, samples_.data() + position_ * 2, count * 2 * sizeof(float));
    position_ += count;
    return count;
  }

private:
  WavTrack() = default;
  std::vector<float> samples_;
  std::uint64_t position_ = 0;
};

} // namespace

std::unique_ptr<hook_keys::TrackDecoder> openDesktopTrack(const std::string& utf8Path, double renderRate) {
  try { return WavTrack::open(utf8Path, renderRate); }
  catch (...) { return nullptr; }
}

#endif
