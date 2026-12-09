#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include "hook_keys/PedalNoiseData.hpp"

namespace hook_keys {

// Ruído do pedal de sustain de um piano acústico, a partir de uma gravação
// (assets/pedal: pedal-press.wav ao pisar, pedal-release.wav ao soltar). Um novo
// toque abafa o anterior em 80 ms. O volume vem das configurações do módulo
// (dB, padrão -22).
class PedalNoise final {
public:
  struct Sample { std::vector<float> left, right; };
  struct Bank { Sample press, release; };

  // Fora da thread de áudio: decodifica e reamostra uma vez por taxa.
  void prepare(double sampleRate) {
    rate_ = std::max(8000.0, sampleRate);
    bank_ = bankFor(rate_);
    fadeStep_ = static_cast<float>(1.0 / (0.08 * rate_));
    reset();
  }

  void reset() noexcept { for (auto& voice : voices_) voice = {}; }

  [[nodiscard]] bool active() const noexcept {
    return std::any_of(voices_.begin(), voices_.end(), [](const Voice& voice) { return voice.sample != nullptr; });
  }

  // 0 dB toca a gravação como está; -60 dB ou menos silencia.
  void setGainDb(float db) noexcept {
    db = std::clamp(db, -60.0f, 12.0f);
    gain_ = db <= -60.0f ? 0.0f : std::pow(10.0f, db / 20.0f);
  }

  // Pisar toca o press; soltar toca o release e abafa o que ainda soa.
  void trigger(bool down) noexcept {
    if (!bank_) return;
    for (auto& voice : voices_) if (voice.sample) voice.fading = true;
    Voice* slot = &voices_[0];
    for (auto& voice : voices_) {
      if (!voice.sample) { slot = &voice; break; }
      if (voice.level < slot->level) slot = &voice;
    }
    *slot = {down ? &bank_->press : &bank_->release, 0, 1.0f, false};
  }

  void renderAdd(float* left, float* right, std::size_t frames) noexcept {
    if (left == nullptr || right == nullptr) return;
    for (auto& voice : voices_) {
      if (!voice.sample) continue;
      const auto& sample = *voice.sample;
      for (std::size_t frame = 0; frame < frames; ++frame) {
        if (voice.position >= sample.left.size() || voice.level <= 0.0f) { voice = {}; break; }
        const float amount = gain_ * voice.level;
        left[frame] += sample.left[voice.position] * amount;
        right[frame] += sample.right[voice.position] * amount;
        ++voice.position;
        if (voice.fading) voice.level -= fadeStep_;
      }
    }
  }

private:
  struct Voice {
    const Sample* sample = nullptr;
    std::size_t position = 0;
    float level = 0.0f;
    bool fading = false;
  };

  static Sample decode(const std::int16_t* values, std::size_t count, unsigned sourceRate, double rate) {
    const std::size_t sourceFrames = count / 2;
    Sample sample;
    if (sourceFrames == 0) return sample;
    const auto frames = static_cast<std::size_t>(std::ceil(static_cast<double>(sourceFrames) * rate / sourceRate));
    sample.left.resize(frames);
    sample.right.resize(frames);
    const double step = static_cast<double>(sourceRate) / rate;
    for (std::size_t frame = 0; frame < frames; ++frame) {
      const double position = std::min(static_cast<double>(sourceFrames - 1), static_cast<double>(frame) * step);
      const auto first = static_cast<std::size_t>(position);
      const auto second = std::min(first + 1, sourceFrames - 1);
      const auto fraction = static_cast<float>(position - static_cast<double>(first));
      const auto at = [&](std::size_t index, std::size_t channel) { return static_cast<float>(values[index * 2 + channel]) / 32768.0f; };
      sample.left[frame] = at(first, 0) + (at(second, 0) - at(first, 0)) * fraction;
      sample.right[frame] = at(first, 1) + (at(second, 1) - at(first, 1)) * fraction;
    }
    // Fim sem clique: as gravações já terminam quase em silêncio.
    const auto tail = std::min<std::size_t>(frames, static_cast<std::size_t>(rate * 0.01));
    for (std::size_t i = 0; i < tail; ++i) {
      const float fade = static_cast<float>(i) / static_cast<float>(tail);
      sample.left[frames - 1 - i] *= fade;
      sample.right[frames - 1 - i] *= fade;
    }
    return sample;
  }

  static std::shared_ptr<const Bank> bankFor(double rate) {
    static std::mutex mutex;
    static std::vector<std::pair<double, std::shared_ptr<const Bank>>> cache;
    std::lock_guard<std::mutex> lock(mutex);
    for (const auto& entry : cache) if (std::abs(entry.first - rate) < 0.5) return entry.second;
    namespace data = pedal_noise_data;
    auto bank = std::make_shared<Bank>();
    bank->press = decode(data::kPedalPress, std::size(data::kPedalPress), data::kPedalPressRate, rate);
    bank->release = decode(data::kPedalRelease, std::size(data::kPedalRelease), data::kPedalReleaseRate, rate);
    cache.emplace_back(rate, bank);
    return bank;
  }

  double rate_ = 48000.0;
  std::shared_ptr<const Bank> bank_;
  std::array<Voice, 2> voices_{};
  float gain_ = 1.0f, fadeStep_ = 0.0f;
};

} // namespace hook_keys
