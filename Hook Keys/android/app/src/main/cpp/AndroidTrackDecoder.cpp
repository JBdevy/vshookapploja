#include "AndroidTrackDecoder.hpp"

#include <media/NdkMediaCodec.h>
#include <media/NdkMediaExtractor.h>
#include <media/NdkMediaFormat.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <vector>

namespace {
using Format = std::unique_ptr<AMediaFormat, decltype(&AMediaFormat_delete)>;
using StereoFrame = std::array<float, 2>;

class AndroidTrackDecoder final : public hook_keys::TrackDecoder {
public:
  explicit AndroidTrackDecoder(double renderRate) : renderRate_(renderRate) {}

  ~AndroidTrackDecoder() override {
    if (started_) AMediaCodec_stop(codec_.get());
  }

  bool open(const std::string& path) {
    if (!extractor_ || renderRate_ <= 0) return false;
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat info{};
    const bool opened = fstat(fd, &info) == 0 && info.st_size > 0 &&
        AMediaExtractor_setDataSourceFd(extractor_.get(), fd, 0, info.st_size) == AMEDIA_OK;
    close(fd);
    if (!opened) return false;
    for (size_t i = 0; i < AMediaExtractor_getTrackCount(extractor_.get()); ++i) {
      Format format(AMediaExtractor_getTrackFormat(extractor_.get(), i), AMediaFormat_delete);
      const char* mime = nullptr;
      if (!format || !AMediaFormat_getString(format.get(), AMEDIAFORMAT_KEY_MIME, &mime) ||
          std::strncmp(mime, "audio/", 6) != 0) continue;
      int64_t duration = 0;
      if (!AMediaFormat_getInt64(format.get(), AMEDIAFORMAT_KEY_DURATION, &duration) || duration <= 0 ||
          !updateFormat(format.get()) || AMediaExtractor_selectTrack(extractor_.get(), i) != AMEDIA_OK) return false;
      totalFrames_ = std::max<int64_t>(1, std::llround(duration * renderRate_ / 1000000.0));
      if (std::strcmp(mime, "audio/raw") == 0) return true;
      codec_.reset(AMediaCodec_createDecoderByType(mime));
      if (!codec_ || AMediaCodec_configure(codec_.get(), format.get(), nullptr, nullptr, 0) != AMEDIA_OK ||
          AMediaCodec_start(codec_.get()) != AMEDIA_OK) return false;
      started_ = true;
      return true;
    }
    return false;
  }

  uint64_t frameCount() const noexcept override { return totalFrames_; }

  bool seek(uint64_t frame) noexcept override {
    pendingSeek_ = std::min(frame, totalFrames_);
    return true;
  }

  size_t read(float* destination, size_t frames) noexcept override {
    if (pendingSeek_) {
      const uint64_t frame = *pendingSeek_;
      pendingSeek_.reset();
      const int64_t timeUs = std::llround(frame * 1000000.0 / renderRate_);
      if ((used_ || frame != 0) && (AMediaExtractor_seekTo(extractor_.get(), timeUs,
              AMEDIAEXTRACTOR_SEEK_PREVIOUS_SYNC) != AMEDIA_OK ||
          (codec_ && used_ && AMediaCodec_flush(codec_.get()) != AMEDIA_OK))) return 0;
      skipUntilUs_ = timeUs;
      position_ = frame;
      pcm_.clear();
      pcmOffset_ = 0;
      primed_ = inputEnded_ = outputEnded_ = false;
      phase_ = 0;
    }
    used_ = true;
    if (position_ >= totalFrames_) return 0;
    if (!primed_) {
      if (!nextFrame(current_)) return 0;
      haveFollowing_ = nextFrame(following_);
      if (!haveFollowing_) following_ = current_;
      primed_ = true;
    }
    size_t written = 0;
    while (written < frames && position_ < totalFrames_ && primed_) {
      for (size_t c = 0; c < 2; ++c) {
        destination[written * 2 + c] = current_[c] + (following_[c] - current_[c]) * static_cast<float>(phase_);
      }
      ++written;
      ++position_;
      phase_ += sourceRate_ / renderRate_;
      while (phase_ >= 1.0) {
        phase_ -= 1.0;
        if (!haveFollowing_) { primed_ = false; break; }
        current_ = following_;
        haveFollowing_ = nextFrame(following_);
        if (!haveFollowing_) following_ = current_;
      }
    }
    return written;
  }

private:
  bool updateFormat(AMediaFormat* format) {
    int32_t rate = 0, channels = 0;
    if (!AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_SAMPLE_RATE, &rate) || rate <= 0 ||
        !AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_CHANNEL_COUNT, &channels) ||
        channels < 1 || channels > 32) return false;
    int32_t encoding = 2; // Android's default PCM output is signed 16-bit.
    AMediaFormat_getInt32(format, "pcm-encoding", &encoding);
    switch (encoding) {
      case 2: bytesPerSample_ = 2; break;
      case 3: bytesPerSample_ = 1; break;
      case 4: case 22: bytesPerSample_ = 4; break;
      case 21: bytesPerSample_ = 3; break;
      default: return false;
    }
    encoding_ = encoding;
    sourceRate_ = rate;
    channels_ = channels;
    return true;
  }

  float sample(const uint8_t* p) const noexcept {
    if (encoding_ == 2) {
      int16_t value; std::memcpy(&value, p, sizeof(value));
      return value / 32768.0f;
    }
    if (encoding_ == 3) return (static_cast<int>(p[0]) - 128) / 128.0f;
    if (encoding_ == 4) {
      float value; std::memcpy(&value, p, sizeof(value));
      return std::isfinite(value) ? value : 0.0f;
    }
    if (encoding_ == 21) {
      const int32_t packed = p[0] | (p[1] << 8) | (p[2] << 16);
      return ((packed ^ 0x800000) - 0x800000) / 8388608.0f;
    }
    int32_t value; std::memcpy(&value, p, sizeof(value));
    return static_cast<float>(value / 2147483648.0);
  }

  void accept(const uint8_t* bytes, size_t size, int64_t timeUs) {
    const size_t stride = static_cast<size_t>(channels_ * bytesPerSample_);
    const size_t count = size / stride;
    size_t first = 0;
    if (skipUntilUs_) {
      const auto delta = std::max<int64_t>(0, *skipUntilUs_ - timeUs);
      first = std::min<size_t>(count, static_cast<size_t>(std::llround(delta * sourceRate_ / 1000000.0)));
      if (first == count) return;
      skipUntilUs_.reset();
    }
    pcm_.resize(count - first);
    for (size_t i = first; i < count; ++i) {
      const uint8_t* start = bytes + i * stride;
      const float left = sample(start);
      pcm_[i - first] = {left, channels_ == 1 ? left : sample(start + bytesPerSample_)};
    }
  }

  bool readPacket() {
    const auto size = AMediaExtractor_getSampleSize(extractor_.get());
    if (size <= 0 || size > 16 * 1024 * 1024) return false;
    packet_.resize(static_cast<size_t>(size));
    const auto n = AMediaExtractor_readSampleData(extractor_.get(), packet_.data(), packet_.size());
    if (n != size) return false;
    accept(packet_.data(), static_cast<size_t>(n), AMediaExtractor_getSampleTime(extractor_.get()));
    AMediaExtractor_advance(extractor_.get());
    return true;
  }

  bool feedCodec() {
    const ssize_t slot = AMediaCodec_dequeueInputBuffer(codec_.get(), 0);
    if (slot == AMEDIACODEC_INFO_TRY_AGAIN_LATER) return true;
    if (slot < 0) return false;
    size_t capacity = 0;
    uint8_t* bytes = AMediaCodec_getInputBuffer(codec_.get(), slot, &capacity);
    if (!bytes) return false;
    const auto size = AMediaExtractor_getSampleSize(extractor_.get());
    const bool end = size < 0;
    const auto timeUs = end ? 0 : AMediaExtractor_getSampleTime(extractor_.get());
    if (!end && (static_cast<size_t>(size) > capacity ||
        AMediaExtractor_readSampleData(extractor_.get(), bytes, capacity) != size)) return false;
    if (AMediaCodec_queueInputBuffer(codec_.get(), slot, 0, end ? 0 : static_cast<size_t>(size),
            std::max<int64_t>(0, timeUs), end ? AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM : 0) != AMEDIA_OK) return false;
    if (end) inputEnded_ = true; else AMediaExtractor_advance(extractor_.get());
    return true;
  }

  bool decodePacket() {
    if (!inputEnded_ && !feedCodec()) return false;
    AMediaCodecBufferInfo info{};
    const ssize_t slot = AMediaCodec_dequeueOutputBuffer(codec_.get(), &info, 2000);
    if (slot == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
      Format output(AMediaCodec_getOutputFormat(codec_.get()), AMediaFormat_delete);
      return output && updateFormat(output.get());
    }
    if (slot == AMEDIACODEC_INFO_TRY_AGAIN_LATER || slot == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) return true;
    if (slot < 0) return false;
    size_t capacity = 0;
    const uint8_t* bytes = AMediaCodec_getOutputBuffer(codec_.get(), slot, &capacity);
    const bool data = info.size > 0 && !(info.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG);
    // The NDK returns a pointer to the valid region; use info.size for its length.
    if (data && bytes) accept(bytes, static_cast<size_t>(info.size), info.presentationTimeUs);
    outputEnded_ = (info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) != 0;
    const auto released = AMediaCodec_releaseOutputBuffer(codec_.get(), slot, false);
    return released == AMEDIA_OK && (!data || bytes);
  }

  bool nextFrame(StereoFrame& frame) {
    if (pcmOffset_ == pcm_.size()) {
      pcm_.clear(); pcmOffset_ = 0;
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
      while (pcm_.empty()) {
        if (outputEnded_ || !(codec_ ? decodePacket() : readPacket()) ||
            std::chrono::steady_clock::now() >= deadline) { outputEnded_ = true; return false; }
      }
    }
    frame = pcm_[pcmOffset_++];
    return true;
  }

  std::unique_ptr<AMediaExtractor, decltype(&AMediaExtractor_delete)> extractor_{AMediaExtractor_new(), AMediaExtractor_delete};
  std::unique_ptr<AMediaCodec, decltype(&AMediaCodec_delete)> codec_{nullptr, AMediaCodec_delete};
  const double renderRate_;
  int sourceRate_ = 0, channels_ = 0, encoding_ = 2, bytesPerSample_ = 2;
  uint64_t totalFrames_ = 0, position_ = 0;
  std::optional<uint64_t> pendingSeek_;
  std::optional<int64_t> skipUntilUs_;
  std::vector<uint8_t> packet_;
  std::vector<StereoFrame> pcm_;
  size_t pcmOffset_ = 0;
  StereoFrame current_{}, following_{};
  double phase_ = 0;
  bool started_ = false, used_ = false, inputEnded_ = false, outputEnded_ = false;
  bool primed_ = false, haveFollowing_ = false;
};
} // namespace

std::unique_ptr<hook_keys::TrackDecoder> openAndroidTrack(const std::string& path, double renderRate) {
  auto decoder = std::make_unique<AndroidTrackDecoder>(renderRate);
  if (!decoder->open(path)) return {};
  return decoder;
}
