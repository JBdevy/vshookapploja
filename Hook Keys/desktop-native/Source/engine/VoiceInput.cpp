#include "engine/VoiceInput.h"

#include <algorithm>
#include <cmath>

namespace bk {

bool VoiceInput::open(juce::AudioIODeviceType& type, const juce::String& name, std::shared_ptr<hook_keys::LiveVoiceInput> voice,
                      double renderRate, int renderPeriod) {
  close();
  if (voice == nullptr || name.isEmpty() || renderRate <= 0) return false;
  std::unique_ptr<juce::AudioIODevice> device{type.createDevice({}, name)};
  if (device == nullptr) return false;
  const int channels = std::min(kChannels, device->getInputChannelNames().size());
  if (channels < 1) return false;
  // A taxa em que o aparelho já está: outro programa pode estar usando ele.
  double rate = device->getCurrentSampleRate();
  if (rate <= 0) {
    const auto rates = device->getAvailableSampleRates();
    rate = rates.isEmpty() || rates.contains(48000.0) ? 48000.0 : rates[0];
  }
  juce::BigInteger inputs;
  inputs.setRange(0, channels, true);
  const auto sizes = device->getAvailableBufferSizes();
  const int wanted = std::clamp(renderPeriod, 128, 512);
  const int buffer = sizes.isEmpty() || sizes.contains(wanted) ? wanted : device->getDefaultBufferSize();
  if (device->open(inputs, {}, rate, buffer).isNotEmpty() || !device->isOpen()) return false;
  rate_ = device->getCurrentSampleRate() > 0 ? device->getCurrentSampleRate() : rate;
  int period = std::max(1, device->getCurrentBufferSizeSamples());
#if JUCE_WINDOWS
  // O modo compartilhado do Windows entrega a voz em blocos de 10 ms, qualquer que seja o buffer pedido.
  period = std::max(period, static_cast<int>(std::ceil(rate_ / 100)));
#endif
  if (!feed_.open(std::move(voice), rate_, static_cast<unsigned>(period), renderRate, static_cast<unsigned>(std::max(1, renderPeriod)))) {
    device->close();
    return false;
  }
  name_ = name;
  broken_.store(false, std::memory_order_release);
  running_.store(true, std::memory_order_release);
  device_ = std::move(device);
  device_->start(this);
  return true;
}

void VoiceInput::close() {
  if (device_ == nullptr) return;
  running_.store(false, std::memory_order_release);
  // stop() só volta depois do último bloco: daí a voz pode sair do motor.
  device_->stop();
  device_->close();
  device_.reset();
  feed_.close();
  name_.clear();
  broken_.store(false, std::memory_order_release);
}

void VoiceInput::audioDeviceAboutToStart(juce::AudioIODevice* device) {
  // O JUCE reinicia a captura quando a taxa do aparelho muda: o conversor é refeito na próxima abertura.
  if (device != nullptr && std::abs(device->getCurrentSampleRate() - rate_) > 0.5) broken_.store(true, std::memory_order_release);
}

void VoiceInput::audioDeviceStopped() {
  if (running_.load(std::memory_order_acquire)) broken_.store(true, std::memory_order_release);
}

void VoiceInput::audioDeviceIOCallbackWithContext(const float* const* input, int inputChannels, float* const* output,
                                                  int outputChannels, int frames, const juce::AudioIODeviceCallbackContext&) {
  for (int channel = 0; channel < outputChannels; ++channel)
    if (output[channel] != nullptr) std::fill_n(output[channel], frames, 0.0f);
  if (input == nullptr || inputChannels <= 0 || broken_.load(std::memory_order_relaxed)) return;
  const int channels = std::min(inputChannels, kChannels);
  for (int offset = 0; offset < frames; offset += kChunk) {
    const int chunk = std::min(kChunk, frames - offset);
    for (int channel = 0; channel < channels; ++channel) {
      const float* source = input[channel];
      for (int frame = 0; frame < chunk; ++frame)
        interleaved_[static_cast<std::size_t>(frame * channels + channel)] = source != nullptr ? source[offset + frame] : 0.0f;
    }
    feed_.deliver(interleaved_.data(), static_cast<std::size_t>(chunk), static_cast<unsigned>(channels));
  }
}

}  // namespace bk
