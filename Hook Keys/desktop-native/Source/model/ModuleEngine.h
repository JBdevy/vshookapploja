#pragma once

// Envio de um módulo da sessão (formato Codable do Swift: BronzeModuleSnapshot) para o motor.
// Porta das funções send* do BronzeNativeAppModel.swift e das conversões do HookKeysNativeEngine.mm,
// na mesma ordem e com os mesmos padrões do app do Mac.

#include <juce_core/juce_core.h>

#include "hook_keys/NativeEngineRuntime.hpp"

#include <array>

namespace bk {

struct ModuleContext {
  double tempo = 120;
  int numerator = 4, denominator = 4;
  // Velocity Global (workspace.globalVelocity): a curva dos módulos em Global.
  std::array<int, 5> globalCurve{0, 32, 64, 96, 127};
  std::array<int, 5> globalInputs{0, 32, 64, 96, 127};
  // O timbre do módulo aceita Pedal Noise, Release Noise e Felt (Grand Piano/Upright do catálogo).
  bool pedalNoise = false, releaseNoise = false, felt = false;
};

namespace moduleEngine {

using Runtime = hook_keys::NativeEngineRuntime;

bool sendPerformance(Runtime& runtime, int index, const juce::var& performance, const ModuleContext& context);
bool sendGlide(Runtime& runtime, int index, const juce::var& performance, const juce::var& envelope, const ModuleContext& context);
bool sendTone(Runtime& runtime, int index, const juce::var& tone);
bool sendEqualizer(Runtime& runtime, int index, const juce::var& equalizer);
bool sendReverb(Runtime& runtime, int index, const juce::var& reverb);
bool sendDelay(Runtime& runtime, int index, const juce::var& delay);
bool sendSoundEffects(Runtime& runtime, int index, const juce::var& effects);
bool sendPulse(Runtime& runtime, int index, const juce::var& pulse, const ModuleContext& context);
bool sendArpeggiator(Runtime& runtime, int index, const juce::var& arpeggiator, const ModuleContext& context);
bool sendEnvelope(Runtime& runtime, int index, const juce::var& envelope, const juce::var& performance, const ModuleContext& context);
bool sendSynth(Runtime& runtime, const juce::var& synth);

/// O módulo inteiro, na ordem do applySnapshot do Mac. O SF2, o Synth e a ativação ficam com quem chama.
bool sendModule(Runtime& runtime, int index, const juce::var& module, const ModuleContext& context);

/// BronzeModulePerformance.glideTime(bpm:).
double glideTime(const juce::var& performance, double bpm);

}  // namespace moduleEngine
}  // namespace bk
