#pragma once

// Entrada de voz do Vocoder: um microfone ou canal de placa num aparelho diferente do da saída.
// O JUCE abre a captura no próprio relógio dela e o VoiceCaptureFeed do motor acerta a diferença.

#include <juce_audio_devices/juce_audio_devices.h>

#include "hook_keys/VoiceCaptureFeed.hpp"

#include <array>
#include <atomic>
#include <memory>
#include <string>

namespace bk {

class VoiceInput final : private juce::AudioIODeviceCallback {
public:
  ~VoiceInput() override { close(); }

  /// Abre `name` do tipo (thread da interface). A saída do motor pode estar tocando.
  bool open(juce::AudioIODeviceType& type, const juce::String& name, std::shared_ptr<hook_keys::LiveVoiceInput> voice,
            double renderRate, int renderPeriod);
  void close();
  [[nodiscard]] bool isOpen() const noexcept { return device_ != nullptr; }
  /// A captura parou sozinha ou o aparelho mudou de taxa: precisa abrir de novo.
  [[nodiscard]] bool broken() const noexcept { return broken_.load(std::memory_order_acquire); }
  [[nodiscard]] const juce::String& name() const noexcept { return name_; }

  /// -1 = todas as entradas somadas.
  void setChannel(int channel) noexcept { feed_.setChannel(channel); }
  void setIsolation(bool enabled) noexcept { feed_.setIsolation(enabled); }

private:
  static constexpr int kChunk = 512, kChannels = 32;
  void audioDeviceIOCallbackWithContext(const float* const* input, int inputChannels, float* const* output, int outputChannels,
                                        int frames, const juce::AudioIODeviceCallbackContext&) override;
  void audioDeviceAboutToStart(juce::AudioIODevice* device) override;
  void audioDeviceStopped() override;
  void audioDeviceError(const juce::String&) override { broken_.store(true, std::memory_order_release); }

  hook_keys::VoiceCaptureFeed feed_;
  std::unique_ptr<juce::AudioIODevice> device_;
  juce::String name_;
  double rate_ = 0;
  std::atomic<bool> broken_{false}, running_{false};
  std::array<float, static_cast<std::size_t>(kChunk * kChannels)> interleaved_{};
};

}  // namespace bk
