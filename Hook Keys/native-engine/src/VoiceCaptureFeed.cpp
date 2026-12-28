#include "hook_keys/VoiceCaptureFeed.hpp"

#include "rnnoise.h"

namespace hook_keys {

VoiceCaptureFeed::VoiceCaptureFeed() noexcept = default;

VoiceCaptureFeed::~VoiceCaptureFeed() { close(); }

bool VoiceCaptureFeed::open(std::shared_ptr<LiveVoiceInput> voice, double captureRate, unsigned capturePeriod,
                            double renderRate, unsigned renderPeriod) noexcept {
  close();
  if (!voice || !(captureRate >= 8000.0) || !(captureRate <= 384000.0)) return false;
  step_ = captureRate / kRate;
  phase_ = 0.0;
  history_.fill(0.0f);
  coefficients_.clear();
  if (std::abs(step_ - 1.0) > 1.e-9) {
    try {
      coefficients_.resize((kPhases + 1) * kTaps);
    } catch (...) {
      return false;
    }
    const double cutoff = .95 * std::min(1.0, 1.0 / step_);
    constexpr double pi = 3.14159265358979323846;
    constexpr double half = kTaps / 2;
    for (unsigned phase = 0; phase <= kPhases; ++phase) {
      double sum = 0;
      auto* row = coefficients_.data() + std::size_t(phase) * kTaps;
      for (unsigned tap = 0; tap < kTaps; ++tap) {
        const double distance = double(tap) - (half - 1) - double(phase) / kPhases;
        const double x = pi * cutoff * distance;
        const double window = std::abs(distance) >= half ? 0.0
            : .42 + .5 * std::cos(pi * distance / half) + .08 * std::cos(2 * pi * distance / half);
        const double value = cutoff * (std::abs(x) < 1.e-12 ? 1.0 : std::sin(x) / x) * window;
        row[tap] = float(value);
        sum += value;
      }
      for (unsigned tap = 0; tap < kTaps; ++tap) row[tap] = float(row[tap] / sum);
    }
  }
  denoiser_ = rnnoise_create(nullptr);
  if (denoiser_ == nullptr) return false;
  mix_ = 0.0f;
  position_ = 0;
  pending_.fill(0.0f);
  clean_.fill(0.0f);
  const auto period = static_cast<unsigned>(std::ceil(double(capturePeriod) / step_));
  if (!voice->open(kRate, renderRate, period, renderPeriod)) {
    close();
    return false;
  }
  voice_ = std::move(voice);
  return true;
}

void VoiceCaptureFeed::close() noexcept {
  if (voice_) voice_->close();
  voice_.reset();
  if (denoiser_ != nullptr) rnnoise_destroy(denoiser_);
  denoiser_ = nullptr;
}

void VoiceCaptureFeed::deliver(const float* interleaved, std::size_t frames, unsigned channels) noexcept {
  if (!voice_ || interleaved == nullptr || channels == 0) return;
  const int wanted = channel_.load(std::memory_order_relaxed);
  // Canal escolhido que esta placa não tem: soma todos, para não ficar mudo.
  const bool single = wanted >= 0 && unsigned(wanted) < channels;
  while (frames > 0) {
    const auto count = unsigned(std::min<std::size_t>(frames, kBlock));
    for (unsigned n = 0; n < count; ++n) {
      float value = 0.0f;
      if (single) value = interleaved[n * channels + unsigned(wanted)];
      else for (unsigned c = 0; c < channels; ++c) value += interleaved[n * channels + c];
      mono_[n] = std::isfinite(value) ? value : 0.0f;
    }
    if (coefficients_.empty()) {
      isolate(mono_.data(), count);
      voice_->push(mono_.data(), count);
    } else {
      resample(mono_.data(), count);
    }
    interleaved += std::size_t(count) * channels;
    frames -= count;
  }
}

void VoiceCaptureFeed::resample(const float* mono, unsigned frames) noexcept {
  unsigned written = 0;
  const auto flush = [&] {
    isolate(converted_.data(), written);
    voice_->push(converted_.data(), written);
    written = 0;
  };
  for (unsigned n = 0; n < frames; ++n) {
    std::copy(history_.begin() + 1, history_.end(), history_.begin());
    history_[kTaps - 1] = mono[n];
    // phase_ conta, em amostras da captura, quanto falta para a próxima saída.
    while (phase_ < 1.0) {
      const double position = phase_ * kPhases;
      const auto index = std::min(kPhases - 1, unsigned(position));
      const float blend = float(position - index);
      const auto* a = coefficients_.data() + std::size_t(index) * kTaps;
      const auto* b = a + kTaps;
      float value = 0.0f;
      for (unsigned tap = 0; tap < kTaps; ++tap) value += history_[tap] * (a[tap] + blend * (b[tap] - a[tap]));
      converted_[written++] = value;
      if (written == kBlock) flush();
      phase_ += step_;
    }
    phase_ -= 1.0;
  }
  if (written > 0) flush();
}

void VoiceCaptureFeed::isolate(float* mono, unsigned frames) noexcept {
  const float target = isolate_.load(std::memory_order_relaxed) ? 1.0f : 0.0f;
  if (target == 0.0f && mix_ == 0.0f) return;
  constexpr float fade = 1.0f / float(kRate * .015);
  for (unsigned n = 0; n < frames; ++n) {
    const float dry = mono[n], wet = clean_[position_];
    pending_[position_] = dry * 32768.0f; // escala de 16 bits do RNNoise
    if (++position_ == kFrame) {
      position_ = 0;
      rnnoise_process_frame(denoiser_, clean_.data(), pending_.data());
      for (auto& value : clean_) value /= 32768.0f;
    }
    // Passagem de 15 ms ao ligar e desligar.
    mix_ = std::clamp(mix_ + (target > .5f ? fade : -fade), 0.0f, 1.0f);
    mono[n] = dry + (wet - dry) * mix_;
  }
}

} // namespace hook_keys
