// CAM no Windows: Media Foundation. A câmera pelo Source Reader (convertida para RGB32), o vídeo
// H.264 pelo Sink Writer e a junção copiando o vídeo e codificando o áudio em AAC num MP4.

#include "platform/Camera.h"

#include <juce_events/juce_events.h>

#ifndef NOMINMAX
#define NOMINMAX  // o windows.h não pode virar std::min/std::max em macro
#endif
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <codecapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace bk::cam {

namespace {

/// COM na thread de quem chama (as threads da câmera e da junção são nossas).
struct ComScope {
  HRESULT hr;
  ComScope() : hr(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
  ~ComScope() {
    if (SUCCEEDED(hr)) CoUninitialize();
  }
};

bool startMediaFoundation() {
  static const bool ok = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_FULL));
  return ok;
}

std::wstring wide(const juce::File& file) { return file.getFullPathName().toWideCharPointer(); }

std::string text(IMFActivate* device, const GUID& key) {
  WCHAR* value = nullptr;
  UINT32 length = 0;
  if (FAILED(device->GetAllocatedString(key, &value, &length)) || value == nullptr) return {};
  const std::string result = juce::String(value).toStdString();
  CoTaskMemFree(value);
  return result;
}

std::vector<ComPtr<IMFActivate>> videoDevices() {
  std::vector<ComPtr<IMFActivate>> list;
  ComPtr<IMFAttributes> attributes;
  if (FAILED(MFCreateAttributes(&attributes, 1)) ||
      FAILED(attributes->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID)))
    return list;
  IMFActivate** devices = nullptr;
  UINT32 count = 0;
  if (FAILED(MFEnumDeviceSources(attributes.Get(), &devices, &count))) return list;
  for (UINT32 i = 0; i < count; ++i) {
    list.emplace_back(devices[i]);
    devices[i]->Release();
  }
  CoTaskMemFree(devices);
  return list;
}

struct NativeType {
  ComPtr<IMFMediaType> type;
  UINT32 width = 0, height = 0;
  double fps = 0;
  int rank = 0;  // NV12 > YUY2 > MJPG > outros
};

std::vector<NativeType> nativeTypes(IMFSourceReader* reader) {
  std::vector<NativeType> list;
  for (DWORD index = 0;; ++index) {
    ComPtr<IMFMediaType> type;
    if (FAILED(reader->GetNativeMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), index, &type))) break;
    NativeType entry;
    entry.type = type;
    MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &entry.width, &entry.height);
    UINT32 numerator = 0, denominator = 0;
    if (SUCCEEDED(MFGetAttributeRatio(type.Get(), MF_MT_FRAME_RATE, &numerator, &denominator)) && denominator > 0)
      entry.fps = static_cast<double>(numerator) / denominator;
    GUID subtype{};
    type->GetGUID(MF_MT_SUBTYPE, &subtype);
    entry.rank = subtype == MFVideoFormat_NV12 ? 3 : subtype == MFVideoFormat_YUY2 ? 2 : subtype == MFVideoFormat_MJPG ? 1 : 0;
    list.push_back(entry);
  }
  return list;
}

int qualityHeight(UINT32 width, UINT32 height) {
  if (width == 3840 && height == 2160) return 2160;
  if (width == 1920 && height == 1080) return 1080;
  if (width == 1280 && height == 720) return 720;
  return 0;
}

}  // namespace

double hostSeconds() {
  static const double frequency = [] {
    LARGE_INTEGER value;
    QueryPerformanceFrequency(&value);
    return static_cast<double>(value.QuadPart);
  }();
  LARGE_INTEGER now;
  QueryPerformanceCounter(&now);
  return static_cast<double>(now.QuadPart) / frequency;
}

// O Windows não pergunta antes: a privacidade da câmera aparece como falha ao abrir (denied()).
Access cameraAccess() { return Access::granted; }
Access microphoneAccess() { return Access::granted; }
void requestCameraAccess(std::function<void(bool)> done) {
  juce::MessageManager::callAsync([done] { if (done) done(true); });
}
void requestMicrophoneAccess(std::function<void(bool)> done) {
  juce::MessageManager::callAsync([done] { if (done) done(true); });
}

// MARK: câmera

class WinCapture;

/// Recebe os quadros do Source Reader (thread do Media Foundation) e pede o próximo.
class ReaderCallback final : public IMFSourceReaderCallback {
public:
  explicit ReaderCallback(WinCapture* owner) : owner_(owner) {}

  STDMETHODIMP QueryInterface(REFIID iid, void** object) override {
    if (object == nullptr) return E_POINTER;
    if (iid == __uuidof(IUnknown) || iid == __uuidof(IMFSourceReaderCallback)) {
      *object = static_cast<IMFSourceReaderCallback*>(this);
      AddRef();
      return S_OK;
    }
    *object = nullptr;
    return E_NOINTERFACE;
  }
  STDMETHODIMP_(ULONG) AddRef() override { return ++references_; }
  STDMETHODIMP_(ULONG) Release() override {
    const ULONG count = --references_;
    if (count == 0) delete this;
    return count;
  }

  STDMETHODIMP OnReadSample(HRESULT status, DWORD, DWORD flags, LONGLONG, IMFSample* sample) override;
  STDMETHODIMP OnFlush(DWORD) override {
    std::lock_guard<std::mutex> lock(mutex_);
    flushed_ = true;
    signal_.notify_all();
    return S_OK;
  }
  STDMETHODIMP OnEvent(DWORD, IMFMediaEvent*) override { return S_OK; }

  void setReader(IMFSourceReader* reader) { reader_ = reader; }
  /// Para de entregar quadros (espera o que está sendo entregue) e esvazia o leitor.
  void stop() {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      owner_ = nullptr;
      flushed_ = false;
    }
    if (reader_ != nullptr && SUCCEEDED(reader_->Flush(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS)))) {
      std::unique_lock<std::mutex> lock(mutex_);
      signal_.wait_for(lock, std::chrono::seconds(2), [this] { return flushed_; });
    }
    reader_ = nullptr;
  }

private:
  std::atomic<ULONG> references_{1};
  std::mutex mutex_;
  std::condition_variable signal_;
  bool flushed_ = false;
  WinCapture* owner_;
  IMFSourceReader* reader_ = nullptr;
};

class WinCapture final : public Capture {
public:
  WinCapture() { startMediaFoundation(); }
  ~WinCapture() override { close(); }

  std::vector<CameraInfo> cameras() override {
    ComScope com;
    std::vector<CameraInfo> list;
    links_.clear();
    for (const auto& device : videoDevices()) {
      list.push_back({text(device.Get(), MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME), true});
      links_.push_back(text(device.Get(), MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK));
    }
    return list;
  }

  std::vector<int> qualities(int camera) override {
    ComScope com;
    std::vector<int> list;
    ComPtr<IMFMediaSource> source;
    if (!activate(camera, source)) return list;
    ComPtr<IMFSourceReader> reader;
    if (SUCCEEDED(MFCreateSourceReaderFromMediaSource(source.Get(), nullptr, &reader))) {
      for (const auto& type : nativeTypes(reader.Get())) {
        const int height = qualityHeight(type.width, type.height);
        if (height > 0 && std::find(list.begin(), list.end(), height) == list.end()) list.push_back(height);
      }
    }
    reader.Reset();
    source->Shutdown();
    std::sort(list.begin(), list.end());
    return list;
  }

  bool open(int camera, int height) override {
    ComScope com;
    close();
    denied_ = false;
    ComPtr<IMFMediaSource> source;
    if (!activate(camera, source)) return false;
    auto* callback = new ReaderCallback(this);
    ComPtr<IMFAttributes> attributes;
    MFCreateAttributes(&attributes, 2);
    attributes->SetUnknown(MF_SOURCE_READER_ASYNC_CALLBACK, callback);
    attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    ComPtr<IMFSourceReader> reader;
    if (FAILED(MFCreateSourceReaderFromMediaSource(source.Get(), attributes.Get(), &reader))) {
      callback->Release();
      source->Shutdown();
      return false;
    }
    // O formato da câmera: a altura pedida, o quadro mais perto de 30 por segundo e o formato mais leve.
    const NativeType* best = nullptr;
    const auto types = nativeTypes(reader.Get());
    for (const auto& type : types) {
      if (static_cast<int>(type.height) != height || qualityHeight(type.width, type.height) == 0) continue;
      const double fps = std::min(type.fps, 30.0);
      if (best == nullptr || fps > std::min(best->fps, 30.0) + 0.5 || (std::abs(fps - std::min(best->fps, 30.0)) <= 0.5 && type.rank > best->rank))
        best = &type;
    }
    if (best != nullptr) reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, best->type.Get());
    ComPtr<IMFMediaType> rgb;
    MFCreateMediaType(&rgb);
    rgb->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    rgb->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    ComPtr<IMFMediaType> current;
    if (FAILED(reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, rgb.Get())) ||
        FAILED(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &current))) {
      callback->Release();
      reader.Reset();
      source->Shutdown();
      return false;
    }
    UINT32 width = 0, frameHeight = 0;
    MFGetAttributeSize(current.Get(), MF_MT_FRAME_SIZE, &width, &frameHeight);
    width_ = static_cast<int>(width);
    height_ = static_cast<int>(frameHeight);
    // RGB sem MF_MT_DEFAULT_STRIDE vem de baixo para cima (como um DIB).
    UINT32 stride = 0;
    stride_ = SUCCEEDED(current->GetUINT32(MF_MT_DEFAULT_STRIDE, &stride)) ? static_cast<LONG>(static_cast<INT32>(stride)) : -static_cast<LONG>(width * 4);
    callback->setReader(reader.Get());
    source_ = source;
    reader_ = reader;
    callback_ = callback;
    if (FAILED(reader_->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, nullptr, nullptr, nullptr, nullptr))) {
      close();
      return false;
    }
    return true;
  }

  void close() override {
    if (callback_ != nullptr) {
      callback_->stop();
      callback_->Release();
      callback_ = nullptr;
    }
    reader_.Reset();
    if (source_) source_->Shutdown();
    source_.Reset();
  }

  bool denied() const override { return denied_; }

  /// Thread do Media Foundation: copia de cima para baixo e com o alfa cheio (o RGB32 vem com 0 no alfa).
  void deliver(IMFSample* sample) {
    if (!onFrame || width_ <= 0 || height_ <= 0) return;
    ComPtr<IMFMediaBuffer> buffer;
    if (FAILED(sample->ConvertToContiguousBuffer(&buffer))) return;
    BYTE* first = nullptr;
    LONG pitch = 0;
    ComPtr<IMF2DBuffer> flat;
    bool locked2D = false;
    BYTE* data = nullptr;
    if (SUCCEEDED(buffer.As(&flat)) && SUCCEEDED(flat->Lock2D(&first, &pitch))) {
      locked2D = true;
    } else {
      DWORD length = 0;
      if (FAILED(buffer->Lock(&data, nullptr, &length))) return;
      pitch = stride_;
      first = pitch < 0 ? data + static_cast<std::ptrdiff_t>(height_ - 1) * (-pitch) : data;
    }
    const std::size_t rowBytes = static_cast<std::size_t>(width_) * 4;
    frame_.resize(rowBytes * static_cast<std::size_t>(height_));
    for (int y = 0; y < height_; ++y) {
      const auto* in = reinterpret_cast<const std::uint32_t*>(first + static_cast<std::ptrdiff_t>(y) * pitch);
      auto* out = reinterpret_cast<std::uint32_t*>(frame_.data() + rowBytes * static_cast<std::size_t>(y));
      for (int x = 0; x < width_; ++x) out[x] = in[x] | 0xFF000000u;
    }
    if (locked2D) flat->Unlock2D();
    else buffer->Unlock();
    Frame frame;
    frame.pixels = frame_.data();
    frame.width = width_;
    frame.height = height_;
    frame.stride = static_cast<std::ptrdiff_t>(rowBytes);
    frame.time = hostSeconds();
    frame.mirrored = true;  // as câmeras do PC olham para quem está tocando
    onFrame(frame);
  }

  void readNext() {
    if (reader_) reader_->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, nullptr, nullptr, nullptr, nullptr);
  }

private:
  bool activate(int camera, ComPtr<IMFMediaSource>& source) {
    if (camera < 0 || camera >= static_cast<int>(links_.size())) cameras();
    if (camera < 0 || camera >= static_cast<int>(links_.size())) return false;
    for (const auto& device : videoDevices()) {
      if (text(device.Get(), MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK) != links_[static_cast<std::size_t>(camera)]) continue;
      const HRESULT hr = device->ActivateObject(IID_PPV_ARGS(&source));
      if (hr == E_ACCESSDENIED) denied_ = true;
      return SUCCEEDED(hr) && source;
    }
    return false;
  }

  std::vector<std::string> links_;
  ComPtr<IMFMediaSource> source_;
  ComPtr<IMFSourceReader> reader_;
  ReaderCallback* callback_ = nullptr;
  int width_ = 0, height_ = 0;
  LONG stride_ = 0;
  std::vector<std::uint8_t> frame_;
  std::atomic<bool> denied_{false};
};

STDMETHODIMP ReaderCallback::OnReadSample(HRESULT status, DWORD, DWORD flags, LONGLONG, IMFSample* sample) {
  std::lock_guard<std::mutex> lock(mutex_);
  if (owner_ == nullptr) return S_OK;
  if (FAILED(status) || (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_ENDOFSTREAM)) != 0) return S_OK;
  if (sample != nullptr) owner_->deliver(sample);
  owner_->readNext();
  return S_OK;
}

std::unique_ptr<Capture> Capture::create() { return std::make_unique<WinCapture>(); }

// MARK: vídeo

class WinVideoWriter final : public VideoWriter {
public:
  bool start(const juce::File& file, int width, int height, int bitRate) {
    ComScope com;
    if (!startMediaFoundation()) return false;
    file.deleteFile();
    width_ = width;
    height_ = height;
    ComPtr<IMFAttributes> attributes;
    MFCreateAttributes(&attributes, 1);
    attributes->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    if (FAILED(MFCreateSinkWriterFromURL(wide(file).c_str(), nullptr, attributes.Get(), &writer_))) return false;
    ComPtr<IMFMediaType> out;
    MFCreateMediaType(&out);
    out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    out->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
    out->SetUINT32(MF_MT_AVG_BITRATE, static_cast<UINT32>(bitRate));
    out->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    out->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
    MFSetAttributeSize(out.Get(), MF_MT_FRAME_SIZE, static_cast<UINT32>(width), static_cast<UINT32>(height));
    MFSetAttributeRatio(out.Get(), MF_MT_FRAME_RATE, 30, 1);
    MFSetAttributeRatio(out.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    if (FAILED(writer_->AddStream(out.Get(), &stream_))) return false;
    ComPtr<IMFMediaType> in;
    MFCreateMediaType(&in);
    in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    in->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    in->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    in->SetUINT32(MF_MT_DEFAULT_STRIDE, static_cast<UINT32>(width * 4));
    MFSetAttributeSize(in.Get(), MF_MT_FRAME_SIZE, static_cast<UINT32>(width), static_cast<UINT32>(height));
    MFSetAttributeRatio(in.Get(), MF_MT_FRAME_RATE, 30, 1);
    MFSetAttributeRatio(in.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    if (FAILED(writer_->SetInputMediaType(stream_, in.Get(), nullptr))) return false;
    return SUCCEEDED(writer_->BeginWriting());
  }

  bool begin(std::uint8_t** pixels, std::ptrdiff_t* stride) override {
    if (!writer_ || buffer_) return false;
    const DWORD bytes = static_cast<DWORD>(width_) * 4 * static_cast<DWORD>(height_);
    BYTE* data = nullptr;
    if (FAILED(MFCreateMemoryBuffer(bytes, &buffer_)) || FAILED(buffer_->Lock(&data, nullptr, nullptr))) {
      buffer_.Reset();
      return false;
    }
    *pixels = data;
    *stride = static_cast<std::ptrdiff_t>(width_) * 4;
    return true;
  }

  bool commit(double seconds) override {
    if (!buffer_) return false;
    buffer_->Unlock();
    buffer_->SetCurrentLength(static_cast<DWORD>(width_) * 4 * static_cast<DWORD>(height_));
    ComPtr<IMFSample> sample;
    bool ok = SUCCEEDED(MFCreateSample(&sample)) && SUCCEEDED(sample->AddBuffer(buffer_.Get()));
    buffer_.Reset();
    if (!ok) return false;
    const LONGLONG time = static_cast<LONGLONG>(std::llround(std::max(0.0, seconds) * 10000000.0));
    sample->SetSampleTime(time);
    sample->SetSampleDuration(333333);
    return SUCCEEDED(writer_->WriteSample(stream_, sample.Get()));
  }

  bool finish() override {
    ComScope com;
    if (!writer_) return false;
    const bool ok = SUCCEEDED(writer_->Finalize());
    writer_.Reset();
    return ok;
  }

private:
  ComPtr<IMFSinkWriter> writer_;
  ComPtr<IMFMediaBuffer> buffer_;
  DWORD stream_ = 0;
  int width_ = 0, height_ = 0;
};

std::unique_ptr<VideoWriter> VideoWriter::create(const juce::File& file, int width, int height, int bitRate) {
  auto writer = std::make_unique<WinVideoWriter>();
  if (!writer->start(file, width, height, bitRate)) return nullptr;
  return writer;
}

// MARK: junção

bool mux(const juce::File& video, const std::function<int(float*, int)>& audio, const juce::File& output) {
  ComScope com;
  if (!startMediaFoundation()) return false;
  output.deleteFile();
  ComPtr<IMFSourceReader> reader;
  if (FAILED(MFCreateSourceReaderFromURL(wide(video).c_str(), nullptr, &reader))) return false;
  const DWORD videoIndex = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
  ComPtr<IMFMediaType> videoType;
  // O vídeo é copiado como está (H.264): o tipo de entrada igual ao de saída, sem codificar de novo.
  if (FAILED(reader->GetNativeMediaType(videoIndex, 0, &videoType)) || FAILED(reader->SetCurrentMediaType(videoIndex, nullptr, videoType.Get())))
    return false;
  ComPtr<IMFSinkWriter> writer;
  if (FAILED(MFCreateSinkWriterFromURL(wide(output).c_str(), nullptr, nullptr, &writer))) return false;
  DWORD videoStream = 0, audioStream = 0;
  if (FAILED(writer->AddStream(videoType.Get(), &videoStream)) || FAILED(writer->SetInputMediaType(videoStream, videoType.Get(), nullptr))) return false;
  ComPtr<IMFMediaType> aac;
  MFCreateMediaType(&aac);
  aac->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
  aac->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
  aac->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
  aac->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
  aac->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
  aac->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);  // 192 kbps
  ComPtr<IMFMediaType> pcm;
  MFCreateMediaType(&pcm);
  pcm->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
  pcm->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
  pcm->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
  pcm->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
  pcm->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
  pcm->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
  pcm->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 48000 * 4);
  pcm->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
  const bool withAudio = SUCCEEDED(writer->AddStream(aac.Get(), &audioStream)) && SUCCEEDED(writer->SetInputMediaType(audioStream, pcm.Get(), nullptr));
  if (FAILED(writer->BeginWriting())) return false;

  constexpr int kChunk = 4096;
  std::vector<float> chunk(static_cast<std::size_t>(kChunk) * 2);
  bool videoDone = false, audioDone = !withAudio, ok = true;
  LONGLONG videoTime = 0;
  std::int64_t position = 0;
  while (ok && (!videoDone || !audioDone)) {
    const LONGLONG audioTime = position * 10000000 / 48000;
    // Vídeo e áudio intercalados pelo tempo.
    if (!videoDone && (audioDone || videoTime <= audioTime)) {
      DWORD flags = 0;
      LONGLONG time = 0;
      ComPtr<IMFSample> sample;
      if (FAILED(reader->ReadSample(videoIndex, 0, nullptr, &flags, &time, &sample))) { ok = false; break; }
      if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0) videoDone = true;
      if (sample) {
        videoTime = time;
        ok = SUCCEEDED(writer->WriteSample(videoStream, sample.Get()));
      } else if (!videoDone && (flags & MF_SOURCE_READERF_STREAMTICK) == 0) {
        videoDone = true;
      }
      continue;
    }
    const int frames = audio(chunk.data(), kChunk);
    if (frames <= 0) {
      audioDone = true;
      continue;
    }
    const DWORD bytes = static_cast<DWORD>(frames) * 4;
    ComPtr<IMFMediaBuffer> buffer;
    BYTE* data = nullptr;
    if (FAILED(MFCreateMemoryBuffer(bytes, &buffer)) || FAILED(buffer->Lock(&data, nullptr, nullptr))) { ok = false; break; }
    auto* out = reinterpret_cast<std::int16_t*>(data);
    for (int i = 0; i < frames * 2; ++i) out[i] = static_cast<std::int16_t>(std::lround(std::max(-1.0f, std::min(1.0f, chunk[static_cast<std::size_t>(i)])) * 32767.0f));
    buffer->Unlock();
    buffer->SetCurrentLength(bytes);
    ComPtr<IMFSample> sample;
    ok = SUCCEEDED(MFCreateSample(&sample)) && SUCCEEDED(sample->AddBuffer(buffer.Get())) &&
         SUCCEEDED(sample->SetSampleTime(position * 10000000 / 48000)) && SUCCEEDED(sample->SetSampleDuration(static_cast<LONGLONG>(frames) * 10000000 / 48000)) &&
         SUCCEEDED(writer->WriteSample(audioStream, sample.Get()));
    position += frames;
  }
  const bool finished = SUCCEEDED(writer->Finalize());
  if (!ok || !finished) {
    output.deleteFile();
    return false;
  }
  return true;
}

// MARK: microfone

bool builtInAudioInput(const juce::String& deviceName) {
  // O nome do WASAPI traz o controlador entre parênteses: "Microfone (Realtek(R) Audio)".
  if (deviceName.containsIgnoreCase("USB") || deviceName.containsIgnoreCase("Bluetooth") || deviceName.containsIgnoreCase("Hands-Free")) return false;
  for (const char* maker : {"Realtek", "Array", "Intel", "Conexant", "IDT", "Cirrus", "SoundWire", "Smart Sound", "AMD", "Synaptics",
                            "High Definition Audio"})
    if (deviceName.containsIgnoreCase(maker)) return true;
  return false;
}

}  // namespace bk::cam
