#pragma once

#include "LiveVoiceInput.hpp"

#include <array>

extern "C" {
struct DenoiseState;
}

namespace hook_keys {

// Android, Windows e macOS antigo: do bloco da captura até o motor. Escolhe o canal (ou soma
// todos), passa a voz pelo isolador quando ele está ligado e entrega ao LiveVoiceInput.
// No iPhone, iPad e Mac novos o isolador é o da Apple (BronzeVoiceCapture.inc).
//
// O isolador é o RNNoise (rede neural da Xiph, BSD) com o modelo oficial grande: separa a voz
// dos instrumentos e do barulho. Trabalha a 48 kHz em quadros de 10 ms e atrasa a voz em 20 ms.
class VoiceCaptureFeed final {
public:
  VoiceCaptureFeed() noexcept;
  ~VoiceCaptureFeed();
  VoiceCaptureFeed(const VoiceCaptureFeed&) = delete;
  VoiceCaptureFeed& operator=(const VoiceCaptureFeed&) = delete;

  // Controle, com a captura parada.
  bool open(std::shared_ptr<LiveVoiceInput> voice, double captureRate, unsigned capturePeriod,
            double renderRate, unsigned renderPeriod) noexcept;
  void close() noexcept;
  // Controle, a qualquer momento. -1 = todas as entradas somadas.
  void setChannel(int channel) noexcept { channel_.store(channel, std::memory_order_relaxed); }
  void setIsolation(bool enabled) noexcept { isolate_.store(enabled, std::memory_order_relaxed); }

  // Thread da captura.
  void deliver(const float* interleaved, std::size_t frames, unsigned channels) noexcept;

private:
  static constexpr unsigned kFrame = 480, kBlock = 1024;
  static constexpr double kRate = 48000.0;
  void isolate(float* mono, unsigned frames) noexcept;
  void resample(const float* mono, unsigned frames) noexcept;

  std::shared_ptr<LiveVoiceInput> voice_;
  DenoiseState* denoiser_ = nullptr;
  std::atomic<int> channel_{-1};
  std::atomic<bool> isolate_{false};
  float mix_ = 0.0f;
  unsigned position_ = 0;
  std::array<float, kFrame> pending_{}, clean_{};
  std::array<float, kBlock> mono_{}, converted_{};
  // Captura fora de 48 kHz: conversor sinc antes do isolador.
  static constexpr unsigned kTaps = 32, kPhases = 256;
  double step_ = 1.0, phase_ = 0.0;
  std::vector<float> coefficients_;
  std::array<float, kTaps> history_{};
};

} // namespace hook_keys
