#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

namespace hook_keys {

// Entrada de voz (microfone ou canal da placa) num aparelho diferente do da saída.
// Vem do CatLive (DuplexInputBridge): um produtor (captura) e um consumidor (motor), cada
// um no seu relógio. O anel acompanha a saída com uma correção lenta de até 500 ppm e um
// filtro sinc, então as duas placas podem ficar horas juntas sem estalar nem desafinar.
class LiveVoiceInput final {
public:
  // Controle, com a captura parada. O motor pode estar tocando.
  bool open(double captureRate, double renderRate, unsigned capturePeriod, unsigned renderPeriod) noexcept {
    close();
    try {
      auto next = std::make_unique<Ring>(captureRate, renderRate, capturePeriod, renderPeriod);
      ring_ = std::move(next);
    } catch (...) {
      return false;
    }
    active_.store(ring_.get());
    return true;
  }
  // Controle, com a captura parada: espera o bloco em andamento do motor.
  void close() noexcept {
    active_.store(nullptr);
    while (pulling_.load()) std::this_thread::yield();
    ring_.reset();
  }
  // Thread da captura.
  void push(const float* mono, unsigned frames) noexcept {
    if (auto* ring = active_.load()) ring->push(mono, frames);
  }
  // Thread do áudio. Devolve false (e zeros) sem entrada ou enquanto o anel enche.
  bool pull(float* output, unsigned frames) noexcept {
    std::fill_n(output, frames, 0.0f);
    pulling_.store(true);
    auto* ring = active_.load();
    const bool live = ring != nullptr && ring->pull(output, frames);
    pulling_.store(false);
    return live;
  }
  [[nodiscard]] bool isOpen() const noexcept { return active_.load(std::memory_order_relaxed) != nullptr; }

private:
  class Ring final {
  public:
    Ring(double captureRate, double renderRate, unsigned capturePeriod, unsigned renderPeriod)
        : captureRate_(std::clamp(captureRate, 8000.0, 384000.0)), renderRate_(std::clamp(renderRate, 8000.0, 384000.0)),
          nominalRatio_(captureRate_ / renderRate_) {
      capturePeriod = std::clamp(capturePeriod, 16u, 8192u);
      renderPeriod = std::clamp(renderPeriod, 16u, 8192u);
      step_ = std::max(16u, capturePeriod / 2);
      target_ = unsigned(std::ceil(std::max(double(capturePeriod) * 1.5,
          double(capturePeriod) + double(renderPeriod) * nominalRatio_ * 0.5))) + kTaps;
      while (capacity_ < target_ * 4u + 16384u) capacity_ <<= 1u;
      mask_ = capacity_ - 1;
      samples_.resize(capacity_);
      coefficients_.resize((kPhases + 1) * kTaps);
      const double cutoff = .95 * std::min(1., 1. / (nominalRatio_ * 1.001));
      constexpr double pi = 3.14159265358979323846;
      for (unsigned phase = 0; phase <= kPhases; ++phase) {
        double sum = 0;
        for (unsigned tap = 0; tap < kTaps; ++tap) {
          const double distance = double(tap) - (kHalf - 1) - double(phase) / kPhases;
          const double x = pi * cutoff * distance;
          const double window = std::abs(distance) >= kHalf ? 0. :
              .42 + .5 * std::cos(pi * distance / kHalf) + .08 * std::cos(2 * pi * distance / kHalf);
          const double value = cutoff * (std::abs(x) < 1.e-12 ? 1. : std::sin(x) / x) * window;
          coefficients_[std::size_t(phase) * kTaps + tap] = float(value);
          sum += value;
        }
        for (unsigned tap = 0; tap < kTaps; ++tap) coefficients_[std::size_t(phase) * kTaps + tap] /= float(sum);
      }
    }
    void push(const float* source, unsigned frames) noexcept {
      const auto end = write_.load(std::memory_order_relaxed);
      const auto begin = read_.load(std::memory_order_acquire);
      if (source == nullptr || frames > capacity_ - unsigned(std::min<std::uint64_t>(end - begin, capacity_))) {
        gap_.fetch_add(1, std::memory_order_release);
        return;
      }
      const unsigned start = unsigned(end) & mask_, first = std::min(frames, capacity_ - start);
      std::copy_n(source, first, samples_.data() + start);
      std::copy_n(source + first, frames - first, samples_.data());
      write_.store(end + frames, std::memory_order_release);
    }
    bool pull(float* output, unsigned frames) noexcept {
      const auto end = write_.load(std::memory_order_acquire);
      const auto generation = gap_.load(std::memory_order_acquire);
      if (generation != seenGap_) {
        seenGap_ = generation;
        restart(end);
      }
      if (!primed_) {
        if (end - read_.load(std::memory_order_relaxed) < target_) return false;
        position_ = end - target_ + kHalf - 1;
        fraction_ = 0;
        primed_ = true;
        fade_ = 0.0f;
      }
      const double dt = double(frames) / renderRate_;
      const double error = double(end - position_) - (target_ - kHalf + 1);
      filteredError_ += (error - filteredError_) * std::min(1., dt / 2.);
      const double desired = std::clamp(filteredError_ / (captureRate_ * 5.), -.0005, .0005);
      correction_ += std::clamp(desired - correction_, -dt * .0001, dt * .0001);
      const double ratio = nominalRatio_ * (1. + correction_);
      for (unsigned frame = 0; frame < frames; ++frame) {
        if (position_ + kHalf >= end) {
          // Faltou som: recomeça com um pouco mais de folga, para não repetir a falha.
          target_ = std::min(target_ + step_, capacity_ / 2);
          restart(end);
          return frame > 0;
        }
        const double phasePosition = fraction_ * kPhases;
        const unsigned phase = std::min(kPhases - 1, unsigned(phasePosition));
        const float mix = float(phasePosition - phase);
        const auto* a = coefficients_.data() + std::size_t(phase) * kTaps;
        const auto* b = a + kTaps;
        const auto start = position_ - (kHalf - 1);
        float value = 0;
        for (unsigned tap = 0; tap < kTaps; ++tap)
          value += samples_[unsigned(start + tap) & mask_] * (a[tap] + mix * (b[tap] - a[tap]));
        fade_ = std::min(1.0f, fade_ + 0.005f);
        output[frame] = std::isfinite(value) ? value * fade_ : 0.0f;
        fraction_ += ratio;
        const auto advance = std::uint64_t(fraction_);
        fraction_ -= double(advance);
        position_ += advance;
      }
      read_.store(position_ - (kHalf - 1), std::memory_order_release);
      return true;
    }

  private:
    static constexpr unsigned kTaps = 32, kHalf = kTaps / 2, kPhases = 512;
    void restart(std::uint64_t end) noexcept {
      primed_ = false;
      filteredError_ = correction_ = 0;
      read_.store(end, std::memory_order_release);
    }
    double captureRate_, renderRate_, nominalRatio_;
    unsigned capacity_ = 1, mask_ = 0, target_ = 0, step_ = 0;
    double fraction_ = 0, filteredError_ = 0, correction_ = 0;
    float fade_ = 0.0f;
    std::uint64_t position_ = 0, seenGap_ = 0;
    bool primed_ = false;
    std::vector<float> samples_, coefficients_;
    alignas(64) std::atomic<std::uint64_t> read_{0};
    alignas(64) std::atomic<std::uint64_t> write_{0}, gap_{0};
  };
  std::unique_ptr<Ring> ring_;
  std::atomic<Ring*> active_{nullptr};
  std::atomic<bool> pulling_{false};
};

} // namespace hook_keys
