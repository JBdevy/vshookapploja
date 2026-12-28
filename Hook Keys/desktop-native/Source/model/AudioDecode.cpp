#include "model/AudioDecode.h"

#include <algorithm>
#include <cmath>

namespace bk {

bool decodeAudioFile(const juce::File& file, double sampleRate, std::vector<float>& stereo) {
  stereo.clear();
  if (!file.existsAsFile() || !std::isfinite(sampleRate) || sampleRate <= 0) return false;
  juce::AudioFormatManager formats;
  formats.registerBasicFormats();
  std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
  if (!reader || reader->sampleRate <= 0 || reader->numChannels == 0) return false;
  const auto frames = reader->lengthInSamples;
  if (frames <= 0 || static_cast<double>(frames) > reader->sampleRate * 60.0 * 20.0) return false;
  const int length = static_cast<int>(frames);
  juce::AudioBuffer<float> source;
  try {
    source.setSize(2, length);
  } catch (...) {
    return false;
  }
  source.clear();
  // Mono: o mesmo sinal nos dois lados; mais de dois canais: os dois primeiros.
  const bool mono = reader->numChannels == 1;
  if (!reader->read(&source, 0, length, 0, true, !mono)) return false;
  if (mono) source.copyFrom(1, 0, source, 0, 0, length);

  const double ratio = reader->sampleRate / sampleRate;  // amostras da fonte por amostra de saída
  int outputFrames = length;
  juce::AudioBuffer<float> converted;
  const juce::AudioBuffer<float>* output = &source;
  if (std::abs(ratio - 1.0) > 1e-9) {
    outputFrames = std::max(1, static_cast<int>(std::floor(static_cast<double>(length) / ratio)));
    try {
      converted.setSize(2, outputFrames);
    } catch (...) {
      return false;
    }
    // Interpolação de alta qualidade (sinc com janela), como o conversor do ExtAudioFile.
    for (int channel = 0; channel < 2; ++channel) {
      juce::WindowedSincInterpolator interpolator;
      interpolator.process(ratio, source.getReadPointer(channel), converted.getWritePointer(channel), outputFrames, length, 0);
    }
    output = &converted;
  }
  try {
    stereo.resize(static_cast<std::size_t>(outputFrames) * 2);
  } catch (...) {
    return false;
  }
  const float* left = output->getReadPointer(0);
  const float* right = output->getReadPointer(1);
  for (int frame = 0; frame < outputFrames; ++frame) {
    stereo[static_cast<std::size_t>(frame) * 2] = std::isfinite(left[frame]) ? left[frame] : 0.0f;
    stereo[static_cast<std::size_t>(frame) * 2 + 1] = std::isfinite(right[frame]) ? right[frame] : 0.0f;
  }
  return outputFrames > 0;
}

namespace {

class FileTrackDecoder final : public hook_keys::TrackDecoder {
public:
  FileTrackDecoder(std::unique_ptr<juce::AudioFormatReader> reader, double sampleRate)
      : fileFrames_(reader->lengthInSamples), ratio_(sampleRate / reader->sampleRate) {
    const double sourceRate = reader->sampleRate;
    source_ = std::make_unique<juce::AudioFormatReaderSource>(reader.release(), true);
    resampler_ = std::make_unique<juce::ResamplingAudioSource>(source_.get(), false, 2);
    resampler_->setResamplingRatio(sourceRate / sampleRate);
    resampler_->prepareToPlay(kBlock, sampleRate);
    buffer_.setSize(2, kBlock);
    frames_ = static_cast<std::uint64_t>(std::llround(static_cast<double>(fileFrames_) * ratio_));
  }

  [[nodiscard]] std::uint64_t frameCount() const noexcept override { return frames_; }

  [[nodiscard]] bool seek(std::uint64_t frame) noexcept override {
    position_ = std::min(frame, frames_);
    const auto fileFrame = std::min<juce::int64>(fileFrames_, static_cast<juce::int64>(std::llround(static_cast<double>(position_) / ratio_)));
    source_->setNextReadPosition(fileFrame);
    resampler_->flushBuffers();
    return true;
  }

  [[nodiscard]] std::size_t read(float* stereo, std::size_t frames) noexcept override {
    std::size_t done = 0;
    try {
      while (done < frames && position_ < frames_) {
        const auto count = static_cast<int>(std::min<std::uint64_t>({static_cast<std::uint64_t>(frames - done), frames_ - position_,
                                                                      static_cast<std::uint64_t>(kBlock)}));
        juce::AudioSourceChannelInfo info(&buffer_, 0, count);
        resampler_->getNextAudioBlock(info);
        const float* left = buffer_.getReadPointer(0);
        const float* right = buffer_.getReadPointer(1);
        for (int index = 0; index < count; ++index) {
          stereo[(done + static_cast<std::size_t>(index)) * 2] = std::isfinite(left[index]) ? left[index] : 0.0f;
          stereo[(done + static_cast<std::size_t>(index)) * 2 + 1] = std::isfinite(right[index]) ? right[index] : 0.0f;
        }
        done += static_cast<std::size_t>(count);
        position_ += static_cast<std::uint64_t>(count);
      }
    } catch (...) {
    }
    return done;
  }

private:
  static constexpr int kBlock = 4096;
  juce::int64 fileFrames_;
  double ratio_;  // quadros do motor por quadro do arquivo
  std::uint64_t frames_ = 0, position_ = 0;
  std::unique_ptr<juce::AudioFormatReaderSource> source_;
  std::unique_ptr<juce::ResamplingAudioSource> resampler_;
  juce::AudioBuffer<float> buffer_;
};

}  // namespace

std::unique_ptr<hook_keys::TrackDecoder> openTrackDecoder(const juce::File& file, double sampleRate) {
  if (!file.existsAsFile() || !std::isfinite(sampleRate) || sampleRate <= 0) return nullptr;
  juce::AudioFormatManager formats;
  formats.registerBasicFormats();
  std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
  if (!reader || reader->sampleRate <= 0 || reader->numChannels == 0 || reader->lengthInSamples <= 0) return nullptr;
  try {
    return std::make_unique<FileTrackDecoder>(std::move(reader), sampleRate);
  } catch (...) {
    return nullptr;
  }
}

EffectDecoder::EffectDecoder() : pool_(juce::ThreadPoolOptions{}.withThreadName("Bronze FX").withNumberOfThreads(1)) {}

EffectDecoder::~EffectDecoder() { pool_.removeAllJobs(true, 4000); }

void EffectDecoder::request(int tag, int generation, double sampleRate, std::vector<Item> items) {
  pool_.addJob([this, tag, generation, sampleRate, items = std::move(items)] {
    Batch batch;
    batch.tag = tag;
    batch.generation = generation;
    batch.sampleRate = sampleRate;
    for (const auto& item : items) {
      Result result;
      result.sample = item.sample;
      result.ok = decodeAudioFile(item.file, sampleRate, result.stereo);
      batch.results.push_back(std::move(result));
    }
    std::scoped_lock lock(mutex_);
    done_.push_back(std::move(batch));
  });
}

std::vector<EffectDecoder::Batch> EffectDecoder::take() {
  std::scoped_lock lock(mutex_);
  std::vector<Batch> out;
  out.swap(done_);
  return out;
}

}  // namespace bk
