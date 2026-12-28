#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

#include <memory>

namespace bk {

/// WaveOut (MME): o driver mais antigo do Windows, que o JUCE não tem mais. Só saída.
std::unique_ptr<juce::AudioIODeviceType> createWaveOutDeviceType();

}  // namespace bk
