#include "hook_keys/HookKeysEngine.hpp"
#include "hook_keys/AnalogSynthModule.hpp"
#include "hook_keys/DrummerBus.hpp"
#include "hook_keys/ModuleEffects.hpp"
#include "hook_keys/NativeEngineRuntime.hpp"
#include "hook_keys/OrganModule.hpp"
#include "hook_keys/RealtimeCommandQueue.hpp"
#include "hook_keys/TinySoundFontModule.hpp"
#include "../src/ProgressiveSamples.hpp"
#include "../../../JarasLive/Core/Include/EQAnalysis.hpp"

#include <functional>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <numeric>
#include <thread>
#include <vector>

namespace {

struct Event final {
  enum class Type { noteOn, noteOff, controlChange, pitchBend, allNotesOff, rehold } type;
  int data1 = 0;
  int data2 = 0;
};

class RecordingSynth final : public hook_keys::ModuleSynth {
public:
  void noteOn(std::uint8_t note, std::uint8_t velocity) noexcept override {
    events.push_back({Event::Type::noteOn, note, velocity});
  }
  void noteOff(std::uint8_t note) noexcept override {
    events.push_back({Event::Type::noteOff, note, 0});
  }
  void stealNote(std::uint8_t note) noexcept override {
    ++stealCount;
    noteOff(note);
  }
  void keepNoteStrikes(std::uint8_t, std::size_t previous) noexcept override {
    ++keepStrikesCount;
    keptPreviousStrikes = previous;
  }
  void reholdNote(std::uint8_t note) noexcept override {
    events.push_back({Event::Type::rehold, note, 0});
  }
  void controlChange(std::uint8_t controller, std::uint8_t value) noexcept override {
    events.push_back({Event::Type::controlChange, controller, value});
  }
  void pitchBend(std::uint16_t value) noexcept override {
    events.push_back({Event::Type::pitchBend, value, 0});
  }
  void allNotesOff() noexcept override {
    events.push_back({Event::Type::allNotesOff, 0, 0});
  }
  void renderAdd(float*, float*, std::size_t, float) noexcept override {}
  bool isVoicePoolNearlyFull() const noexcept override { return voicePoolNearlyFull; }
  void setTuning(float semitones) noexcept override { tuning = semitones; }

  std::vector<Event> events;
  bool voicePoolNearlyFull = false;
  int stealCount = 0;
  int keepStrikesCount = 0;
  std::size_t keptPreviousStrikes = 0;
  float tuning = 0.0f;
};

class StereoSignalSynth final : public hook_keys::ModuleSynth {
public:
  void noteOn(std::uint8_t, std::uint8_t) noexcept override {}
  void noteOff(std::uint8_t) noexcept override {}
  void controlChange(std::uint8_t, std::uint8_t) noexcept override {}
  void pitchBend(std::uint16_t) noexcept override {}
  void allNotesOff() noexcept override {}
  void renderAdd(float* left, float* right, std::size_t frames, float gain) noexcept override {
    for (std::size_t frame = 0; frame < frames; ++frame) {
      left[frame] += 0.25f * gain;
      right[frame] += 0.75f * gain;
    }
  }
};

[[noreturn]] void fail(const char* message) {
  std::cerr << "FAILED: " << message << '\n';
  std::exit(EXIT_FAILURE);
}

void expect(bool condition, const char* message) {
  if (!condition) fail(message);
}

void process(hook_keys::HookKeysEngine& engine) {
  std::array<float, 32> left{};
  std::array<float, 32> right{};
  engine.render(left.data(), right.data(), left.size());
}

hook_keys::MidiMessage midi(
    std::uint8_t status, std::uint8_t data1, std::uint8_t data2, std::uint8_t inputSlot = 0) {
  return {status, data1, data2, inputSlot, 0};
}

void testGlobalTranspose() {
  RecordingSynth synth;
  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[0] = &synth;
  hook_keys::HookKeysEngine engine(modules);

  hook_keys::ModuleConfig config;
  expect(engine.setModuleConfig(0, config), "configure module for global transpose test");

  expect(engine.enqueueMidi(midi(0x90, 60, 100)), "queue note on, no transpose yet");
  process(engine);
  expect(synth.events.back().data1 == 60, "no transpose leaves the note as played");

  expect(engine.setGlobalTranspose(5), "raise the global transpose by 5 semitones");
  expect(engine.enqueueMidi(midi(0x90, 60, 100)), "queue note on with +5 transpose");
  process(engine);
  expect(synth.events.back().data1 == 65, "global transpose shifts every module up by the same amount");

  expect(engine.setGlobalTranspose(-3), "lower the global transpose to -3 semitones");
  expect(engine.enqueueMidi(midi(0x90, 60, 100)), "queue note on with -3 transpose");
  process(engine);
  expect(synth.events.back().data1 == 57, "a negative global transpose shifts down");

  // Soma com o Oct do próprio módulo: uma oitava acima (+12) e mais 2 semitons
  // do transpose geral.
  config.octaveShift = 1;
  expect(engine.setModuleConfig(0, config), "raise the module's own octave too");
  expect(engine.setGlobalTranspose(2), "set the global transpose to +2 semitones");
  expect(engine.enqueueMidi(midi(0x90, 60, 100)), "queue note on with octave and transpose combined");
  process(engine);
  expect(synth.events.back().data1 == 74, "global transpose stacks with the module's own octave shift");
}

void testModuleTransposeAndTuning() {
  RecordingSynth synth;
  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[0] = &synth;
  hook_keys::HookKeysEngine engine(modules);
  hook_keys::ModuleConfig config;
  config.transposeSemitones = 2;
  expect(engine.setModuleConfig(0, config), "configure Trs +2");
  expect(engine.enqueueMidi(midi(0x90, 60, 100)), "queue note on with Trs +2");
  process(engine);
  expect(synth.events.back().data1 == 62, "Trs moves the played note by semitones");
  config.octaveShift = -1;
  config.transposeSemitones = -3;
  expect(engine.setModuleConfig(0, config), "Trs -3 with Oct -1 while the note is held");
  process(engine);
  bool cleared = false;
  for (const auto& event : synth.events) cleared = cleared || event.type == Event::Type::allNotesOff;
  expect(cleared, "changing Trs releases notes started at the old pitch");
  expect(engine.enqueueMidi(midi(0x90, 60, 100)), "queue note on with Oct -1 and Trs -3");
  process(engine);
  expect(synth.events.back().data1 == 45, "Trs stacks with the module octave");
  config.transposeSemitones = 40;
  config.tuningSemitones = -0.5f;
  expect(engine.setModuleConfig(0, config), "Tuner -0.5 and an out-of-range Trs");
  process(engine);
  expect(std::abs(synth.tuning + 0.5f) < 0.0001f, "Tuner reaches the synth in semitones");
  expect(engine.enqueueMidi(midi(0x90, 60, 100)), "queue note on with clamped Trs");
  process(engine);
  expect(synth.events.back().data1 == 60 - 12 + 12, "Trs is clamped to +12");
}

void testModuleLowCut() {
  const auto lowEnergy = [](float lowCutHz) {
    hook_keys::ModuleEffects effects;
    effects.prepare(48000.0);
    hook_keys::ModuleEffectsConfig config;
    config.lowCutHz = lowCutHz;
    effects.setConfig(config, 120.0f);
    std::array<float, 9600> left{}, right{};
    for (std::size_t i = 0; i < left.size(); ++i)
      left[i] = right[i] = static_cast<float>(0.5 * std::sin(2.0 * 3.141592653589793 * 50.0 * double(i) / 48000.0));
    effects.process(left.data(), right.data(), left.size());
    double energy = 0.0;
    for (std::size_t i = left.size() / 2; i < left.size(); ++i) energy += double(left[i]) * left[i];
    return energy;
  };
  const auto open = lowEnergy(20.0f), cut = lowEnergy(800.0f);
  expect(open > 100.0, "Low Cut off keeps a 50 Hz tone");
  expect(cut < open * 0.02, "Low Cut at 800 Hz removes a 50 Hz tone");
}

void testModuleDualMonoOutputRouting() {
  StereoSignalSynth synth;
  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[7] = &synth;
  hook_keys::HookKeysEngine engine(modules);
  hook_keys::ModuleConfig config;
  config.outputChannelStart = 2;
  config.outputChannelCount = 2;
  expect(engine.setModuleConfig(7, config), "configure stereo module route on outputs 3+4");

  std::array<float, 8> output{};
  engine.renderInterleaved(output.data(), 2, 4);
  expect(std::abs(output[2] - 0.25f) < 0.0001f && std::abs(output[3] - 0.75f) < 0.0001f,
      "stereo keeps L on output 3 and R on output 4");

  config.outputDualMono = true;
  expect(engine.setModuleConfig(7, config), "enable dual mono for the same module route");
  engine.renderInterleaved(output.data(), 2, 4);
  expect(std::abs(output[2] - 1.0f) < 0.0001f && std::abs(output[3] - 1.0f) < 0.0001f,
      "dual mono sends the uncompensated L+R sum to both outputs 3 and 4");

  config.outputDualMono = false;
  config.outputChannelStart = 3;
  config.outputChannelCount = 1;
  expect(engine.setModuleConfig(7, config), "configure an individual output 4 route");
  engine.renderInterleaved(output.data(), 2, 4);
  expect(std::abs(output[3] - 0.5f) < 0.0001f,
      "an individual output always receives the L+R mono mix");
}

void testSampleModuleOutputTrim() {
  for (const std::size_t index : {0, 1, 2, 3, 6, 7}) {
    StereoSignalSynth reference;
    hook_keys::HookKeysEngine::SynthModules modules{};
    modules[index] = &reference;
    hook_keys::HookKeysEngine engine(modules);
    hook_keys::ModuleConfig config;
    config.gainLinear = 0.25f;
    expect(engine.setModuleConfig(index, config), "configure six-module trim measurement");
    std::array<float, 2048> left{}, right{};
    engine.render(left.data(), right.data(), left.size());
    const float expectedDb = index < 4 ? 4.0f : 0.0f;
    const auto measured = [](float sample, float input) { return 20.0f * std::log10(sample / input); };
    expect(std::abs(measured(left.back(), 0.25f * 0.25f) - expectedDb) < 0.001f &&
           std::abs(measured(right.back(), 0.75f * 0.25f) - expectedDb) < 0.001f,
           "normal modules receive +4 dB in both planar channels; organ and synth stay at unity");
    std::array<float, 64> stereo{};
    engine.renderInterleaved(stereo.data(), stereo.size() / 2, 2);
    expect(std::abs(stereo[0] - left.back()) < 0.00001f && std::abs(stereo[1] - right.back()) < 0.00001f,
           "both output formats use the same module calibration");
  }
}

void testNewLayerStartsAtItsFaderGain() {
  // Uma camada nova nasce com 0 dB e recebe o fader logo depois, antes do primeiro
  // bloco: o som não pode começar em 0 dB e descer em rampa.
  StereoSignalSynth reference;
  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[0] = &reference;
  hook_keys::HookKeysEngine engine(modules);
  hook_keys::ModuleConfig config;
  expect(engine.setModuleConfig(0, config), "layer starts with the default 0 dB module");
  config.gainLinear = 0.25f;
  expect(engine.setPreparedModuleConfig(0, config), "the fader arrives before the first block");
  std::array<float, 64> left{}, right{};
  engine.render(left.data(), right.data(), left.size());
  expect(std::abs(left.front() - left.back()) < 0.00001f,
         "the first frame already has the fader gain, with no ramp from 0 dB");
  config.gainLinear = 1.0f;
  expect(engine.setPreparedModuleConfig(0, config), "a fader moved while playing");
  engine.render(left.data(), right.data(), left.size());
  expect(left.front() < left.back() - 0.001f, "a fader moved while playing still ramps smoothly");
}

class LoudFeltSynth final : public hook_keys::ModuleSynth {
public:
  void noteOn(std::uint8_t, std::uint8_t) noexcept override {}
  void noteOff(std::uint8_t) noexcept override {}
  void controlChange(std::uint8_t, std::uint8_t) noexcept override {}
  void pitchBend(std::uint16_t) noexcept override {}
  void allNotesOff() noexcept override {}
  bool hasActiveVoices() const noexcept override { return true; }
  void renderAdd(float* left, float* right, std::size_t frames, float gain) noexcept override {
    for (std::size_t frame = 0; frame < frames; ++frame) { left[frame] += 0.25f * gain; right[frame] += 0.25f * gain; }
  }
};

void testFeltFollowsTheKeysTheSustainPedalAndItsOwnVolume() {
  RecordingSynth piano, felt;
  hook_keys::HookKeysEngine::SynthModules modules{}, feltModules{};
  modules[0] = &piano;
  feltModules[0] = &felt;
  hook_keys::HookKeysEngine engine(modules);
  engine.setFeltSynths(feltModules);
  hook_keys::ModuleConfig config;
  config.midiInputSlot = hook_keys::kAllMidiInputs;
  expect(engine.setModuleConfig(0, config), "Felt off by default");
  expect(engine.enqueueMidi(midi(0x90, 60, 100)), "queue note on with Felt off");
  process(engine);
  expect(std::none_of(felt.events.begin(), felt.events.end(),
             [](const Event& event) { return event.type == Event::Type::noteOn || event.type == Event::Type::noteOff; }),
         "Felt off plays nothing");
  config.felt = true;
  config.octaveShift = 1;
  expect(engine.setModuleConfig(0, config), "turn Felt on");
  expect(engine.enqueueMidi(midi(0x90, 60, 100)), "queue note on with Felt on");
  expect(engine.enqueueMidi(midi(0xb0, 64, 127)), "pedal down");
  expect(engine.enqueueMidi(midi(0x80, 60, 0)), "key up");
  process(engine);
  const auto onFelt = [&](Event::Type type) {
    return std::count_if(felt.events.begin(), felt.events.end(), [type](const Event& event) { return event.type == type; });
  };
  const auto played = std::find_if(felt.events.begin(), felt.events.end(),
      [](const Event& event) { return event.type == Event::Type::noteOn; });
  expect(onFelt(Event::Type::noteOn) == 1 && played != felt.events.end() && played->data1 == 72 &&
         played->data2 == std::find_if(piano.events.rbegin(), piano.events.rend(),
             [](const Event& event) { return event.type == Event::Type::noteOn; })->data2,
         "Felt plays with the key, at the piano's pitch (octave shift) and velocity");
  expect(onFelt(Event::Type::noteOff) == 1 && onFelt(Event::Type::controlChange) == 1,
         "Felt gets the key release and the sustain pedal, like the piano");
  config.felt = false;
  expect(engine.setModuleConfig(0, config), "turn Felt off while sounding");
  process(engine);
  expect(onFelt(Event::Type::allNotesOff) >= 1, "turning Felt off lets what was sounding go");

  LoudFeltSynth loud;
  StereoSignalSynth reference;
  hook_keys::HookKeysEngine::SynthModules sound{}, loudModules{};
  sound[0] = &reference;
  loudModules[0] = &loud;
  hook_keys::HookKeysEngine mixed(sound);
  mixed.setFeltSynths(loudModules);
  hook_keys::ModuleConfig volume;
  volume.felt = true;
  volume.feltDb = -12.0f;
  volume.gainLinear = 0.25f;
  expect(mixed.setModuleConfig(0, volume), "Felt volume");
  std::array<float, 256> left{}, right{};
  mixed.render(left.data(), right.data(), left.size());
  // Piano 0,25 + Felt 0,25 x 10^(-12/20) x 3,981 (folga do sampler) = 0,25 x 1,0, com o +4 dB do módulo.
  const float expected = (0.25f + 0.25f * std::pow(10.0f, -12.0f / 20.0f) * 3.98107171f) * 0.25f * 1.58489319f;
  expect(std::abs(left.back() - expected) < 0.002f, "Felt is mixed at its own dB, 0 dB being the recording as is");
}

void testRuntimeFeltPlaysTheBundledSoundFont() {
  hook_keys::NativeEngineRuntime plain(48000.0, 128), withFelt(48000.0, 128);
  const char* piano = "third_party/TinySoundFont/examples/florestan-subset.sf2";
  expect(withFelt.loadFeltSoundFont("assets/felt/Felt.sf2"), "load the fixed Felt SF2");
  for (auto* runtime : {&plain, &withFelt}) {
    expect(runtime->loadSoundFont(0, piano), "piano for the Felt test");
    hook_keys::ModuleConfig config;
    config.midiInputSlot = hook_keys::kAllMidiInputs;
    config.gainLinear = 0.1f;
    expect(runtime->setModuleConfig(0, config), "module for the Felt test");
  }
  expect(withFelt.setModuleNoise(0, false, -20.0f, false, -20.0f, true, 0.0f), "Felt on at 0 dB");
  const auto energy = [](hook_keys::NativeEngineRuntime& runtime) {
    std::array<float, 128 * 2> audio{};
    double total = 0.0;
    for (int block = 0; block < 4; ++block) runtime.renderInterleaved(audio.data(), 128, 2);
    expect(runtime.sendMidi(0, 0x90, 60, 100), "note for the Felt test");
    for (int block = 0; block < 40; ++block) {
      runtime.renderInterleaved(audio.data(), 128, 2);
      for (float sample : audio) total += static_cast<double>(sample) * sample;
    }
    expect(runtime.sendMidi(0, 0x80, 60, 0), "release the Felt test note");
    for (int block = 0; block < 400; ++block) runtime.renderInterleaved(audio.data(), 128, 2);
    return total;
  };
  const double base = energy(plain), layered = energy(withFelt);
  // O Felt.sf2 do app é gravado bem baixo (pico perto de -40 dBFS): a 0 dB ele soma pouco, mas soma.
  expect(base > 0.0 && layered > base * 1.001, "the Felt layer adds its own sound to the piano note");
  // Troca de preset: a camada nova também leva o Felt.
  expect(withFelt.beginPresetTransition(true, true), "preset transition keeps the Felt");
  expect(withFelt.commitPresetTransition(), "commit the preset transition");
  const double afterSwitch = energy(withFelt);
  expect(afterSwitch > base * 1.001, "the new preset layer plays the Felt too");
  expect(withFelt.setModuleNoise(0, false, -20.0f, false, -20.0f, false, 0.0f), "Felt off");
  const double off = energy(withFelt);
  expect(off < base * 1.02, "Felt off returns to the plain piano");
}

void testRuntimeReleaseNoiseSoundFontPlaysOnKeyRelease() {
  // O ReleaseNoise.sf2 mora ao lado do Felt.sf2. Como SF2, ele só sabe tocar ao apertar uma nota:
  // o motor dispara a amostra quando a tecla SOBE e deixa ela tocar até o fim.
  const char* piano = "third_party/TinySoundFont/examples/florestan-subset.sf2";
  hook_keys::NativeEngineRuntime plain(48000.0, 128), noisy(48000.0, 128);
  expect(noisy.loadFeltSoundFont("assets/felt/Felt.sf2"), "load the Felt SF2 and the Release Noise SF2 next to it");
  for (auto* runtime : {&plain, &noisy}) {
    expect(runtime->loadSoundFont(0, piano), "piano for the Release Noise test");
    hook_keys::ModuleConfig config;
    config.midiInputSlot = hook_keys::kAllMidiInputs;
    config.gainLinear = 0.1f;
    expect(runtime->setModuleConfig(0, config), "module for the Release Noise test");
  }
  expect(noisy.setModuleNoise(0, false, -20.0f, true, 0.0f, false, 0.0f), "Release Noise on at 0 dB");
  std::array<float, 128 * 2> audio{};
  const auto energy = [&](hook_keys::NativeEngineRuntime& runtime, int blocks) {
    double total = 0.0;
    for (int block = 0; block < blocks; ++block) {
      runtime.renderInterleaved(audio.data(), 128, 2);
      for (float sample : audio) total += static_cast<double>(sample) * sample;
    }
    return total;
  };
  for (auto* runtime : {&plain, &noisy}) (void)energy(*runtime, 8);
  expect(plain.sendMidi(0, 0x90, 60, 100) && noisy.sendMidi(0, 0x90, 60, 100), "press the key");
  const double heldPlain = energy(plain, 60), heldNoisy = energy(noisy, 60);
  expect(heldPlain > 0.0 && std::abs(heldNoisy - heldPlain) <= heldPlain * 1.0e-4,
      "pressing the key makes no release noise");
  expect(plain.sendMidi(0, 0x80, 60, 0) && noisy.sendMidi(0, 0x80, 60, 0), "release the key");
  const double tailPlain = energy(plain, 150), tailNoisy = energy(noisy, 150);
  expect(tailNoisy > tailPlain * 1.2, "releasing the key plays the Release Noise SF2");
  // As amostras duram ~3 s e acabam sozinhas, sem note off: depois disso só resta silêncio.
  (void)energy(plain, 48000 * 6 / 128);
  (void)energy(noisy, 48000 * 6 / 128);
  expect(energy(noisy, 100) == 0.0 && energy(plain, 100) == 0.0, "the one-shot Release Noise ends by itself");
  expect(noisy.setModuleNoise(0, false, -20.0f, false, 0.0f, false, 0.0f), "Release Noise off");
  expect(noisy.sendMidi(0, 0x90, 64, 100), "second key");
  (void)energy(noisy, 20);
  expect(noisy.sendMidi(0, 0x80, 64, 0), "release the second key");
  expect(energy(noisy, 400) < tailNoisy * 0.5, "Release Noise off keeps the SF2 silent");
}

void testSustainPedalCatchesNotesStillReleasing() {
  // Re-pedalada: tecla solta, nota ainda caindo no release, pedal pisado. A nota fica presa de onde estava
  // (sem tocar de novo) e só cai quando o pedal sobe. O Organ e o Synth não fazem isso.
  const char* piano = "third_party/TinySoundFont/examples/florestan-subset.sf2";
  const auto tail = [&](std::size_t module, bool pedalDuringRelease, bool pedalUp, bool rePedaling = true) {
    hook_keys::NativeEngineRuntime runtime(48000.0, 128);
    expect(runtime.loadSoundFont(module, piano), "piano for the re-pedal test");
    hook_keys::ModuleConfig config;
    config.midiInputSlot = hook_keys::kAllMidiInputs;
    config.gainLinear = 0.2f;
    expect(runtime.setModuleConfig(module, config), "module for the re-pedal test");
    if (!rePedaling) expect(runtime.setModuleNoise(module, false, -14.0f, false, -12.0f, false, -37.0f, 0, false), "re-pedaling off");
    std::array<float, 128 * 2> audio{};
    for (int block = 0; block < 4; ++block) runtime.renderInterleaved(audio.data(), 128, 2);
    expect(runtime.sendMidi(module, 0x90, 60, 100), "note for the re-pedal test");
    for (int block = 0; block < 100; ++block) runtime.renderInterleaved(audio.data(), 128, 2);
    expect(runtime.sendMidi(module, 0x80, 60, 0), "release the re-pedal note");
    for (int block = 0; block < 20; ++block) runtime.renderInterleaved(audio.data(), 128, 2);  // ~53 ms de release
    if (pedalDuringRelease) expect(runtime.sendMidi(module, 0xB0, 64, 127), "pedal pressed during the release");
    if (pedalUp) {
      for (int block = 0; block < 40; ++block) runtime.renderInterleaved(audio.data(), 128, 2);
      expect(runtime.sendMidi(module, 0xB0, 64, 0), "pedal lifted again");
    }
    double energy = 0.0;
    for (int block = 0; block < 600; ++block) {
      runtime.renderInterleaved(audio.data(), 128, 2);
      if (block >= 400) for (float sample : audio) energy += static_cast<double>(sample) * sample;
    }
    return energy;
  };
  const double fallen = tail(0, false, false);
  const double caught = tail(0, true, false);
  expect(caught > fallen * 4.0 + 1e-9, "a note caught by the pedal keeps sounding instead of finishing its release");
  const double released = tail(0, true, true);
  expect(released < caught * 0.25, "lifting the pedal lets the caught note fall");
  const double off = tail(0, true, false, false);
  expect(off < fallen * 4.0 + 1e-9, "with Re-Pedaling off the pedal does not catch the releasing note");
  const double organ = tail(hook_keys::kOrganModule, true, false);
  const double organPlain = tail(hook_keys::kOrganModule, false, false);
  expect(organ < organPlain * 4.0 + 1e-9, "the Organ module does not catch releasing notes");
}

void testPerModuleOutputLimiter() {
  StereoSignalSynth synth;
  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[0] = &synth;
  hook_keys::HookKeysEngine engine(modules);
  hook_keys::ModuleConfig config;
  config.gainLinear = 2.0f;
  expect(engine.setModuleConfig(0, config), "configure a hot module for limiter test");

  constexpr float ceiling = 0.97723722096f; // -0.2 dBFS
  std::array<float, 1024> output{};
  engine.renderInterleaved(output.data(), output.size() / 2, 2);
  const auto peak = *std::max_element(output.begin(), output.end());
  expect(peak <= ceiling + 0.000001f,
      "each module is limited internally to -0.2 dBFS after its fader");
  expect(output[output.size() - 1] > ceiling - 0.0001f,
      "the module limiter reaches the configured ceiling instead of clipping lower");
  expect(std::abs(output[output.size() - 2] * 3.0f - output[output.size() - 1]) < 0.0001f,
      "the linked stereo limiter preserves the module's L/R image");

  std::array<float, 256> left{}, right{};
  engine.render(left.data(), right.data(), left.size());
  expect(*std::max_element(right.begin(), right.end()) <= ceiling + 0.000001f,
      "the planar render path uses the same per-module -0.2 dBFS limiter");
}

void testRangeAndOctaveRouting() {
  RecordingSynth first;
  RecordingSynth second;
  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[0] = &first;
  modules[1] = &second;
  hook_keys::HookKeysEngine engine(modules);

  hook_keys::ModuleConfig firstConfig;
  firstConfig.lowNote = 48;
  firstConfig.highNote = 72;
  firstConfig.octaveShift = 1;
  hook_keys::ModuleConfig secondConfig;
  secondConfig.lowNote = 73;
  secondConfig.highNote = 96;
  expect(engine.setModuleConfig(0, firstConfig), "configure module 1");
  expect(engine.setModuleConfig(1, secondConfig), "configure module 2");
  expect(engine.enqueueMidi(midi(0x90, 60, 100)), "queue note on");
  process(engine);

  expect(first.events.size() == 1, "module 1 receives in-range note");
  expect(first.events[0].type == Event::Type::noteOn && first.events[0].data1 == 72, "module 1 transposes one octave");
  expect(second.events.empty(), "module 2 rejects out-of-range note");

  // Changing the range after note-on must not lose the matching note-off.
  firstConfig.lowNote = 80;
  expect(engine.setModuleConfig(0, firstConfig), "queue range change");
  expect(engine.enqueueMidi(midi(0x80, 60, 0)), "queue note off");
  process(engine);
  expect(first.events.back().type == Event::Type::noteOff && first.events.back().data1 == 72, "note-off uses original routed note");

  // OCT -/+ durante uma nota pressionada encerra a voz antiga no próprio
  // módulo. Caso contrário o Note Off posterior podia não alcançar a nota.
  firstConfig.lowNote = 48;
  firstConfig.octaveShift = 0;
  expect(engine.setModuleConfig(0, firstConfig), "restore range and octave");
  expect(engine.enqueueMidi(midi(0x90, 61, 100)), "hold note before octave change");
  process(engine);
  firstConfig.octaveShift = 1;
  expect(engine.setModuleConfig(0, firstConfig), "change octave while note is held");
  process(engine);
  expect(first.events.back().type == Event::Type::allNotesOff,
      "changing module octave releases held notes instead of leaving a stuck voice");
}

void testKeyboardBroadcastRouting() {
  std::array<RecordingSynth, 4> synths;
  hook_keys::HookKeysEngine::SynthModules modules{};
  for (std::size_t index = 0; index < synths.size(); ++index) modules[index] = &synths[index];
  hook_keys::HookKeysEngine engine(modules);
  for (std::size_t index = 0; index < synths.size(); ++index) {
    hook_keys::ModuleConfig config;
    config.midiInputSlot = index == 3 ? hook_keys::kAllMidiInputs : static_cast<std::uint8_t>(index);
    expect(engine.setModuleConfig(index, config), "configure keyboard routing");
  }
  expect(engine.enqueueMidi(midi(0x90, 60, 110, 1)), "keyboard on MIDI 2");
  process(engine);
  expect(synths[0].events.empty() && synths[2].events.empty(), "MIDI 2 excludes MIDI 1 and 3 modules");
  expect(synths[1].events.size() == 1 && synths[3].events.size() == 1, "MIDI 2 includes matching and all-input modules once");
  expect(engine.enqueueMidi(midi(0x80, 60, 0, 1)), "release MIDI 2");
  process(engine);
  for (auto& synth : synths) synth.events.clear();
  expect(engine.enqueueMidi(midi(0x90, 64, 110, hook_keys::kKeyboardBroadcastInput)), "broadcast keyboard without hardware");
  process(engine);
  for (auto& synth : synths) expect(synth.events.size() == 1, "broadcast plays each module exactly once");
  expect(engine.enqueueMidi(midi(0x80, 64, 0, hook_keys::kKeyboardBroadcastInput)), "release broadcast keyboard");
  process(engine);
  for (auto& synth : synths) expect(synth.events.size() == 2 && synth.events.back().type == Event::Type::noteOff, "broadcast releases each note");
  // Desde que cada módulo ganhou seu próprio slot gerado (base 4 + índice do
  // módulo), o slot 6 passou a ser válido (o do módulo 3) — o teste agora usa
  // um slot além do fim da faixa roteável para continuar inválido.
  expect(!engine.enqueueMidi(midi(0x90, 64, 110, static_cast<std::uint8_t>(hook_keys::kRoutableMidiInputCount))),
      "reject invalid virtual input");
}

void testPatternGeneratorRouting() {
  std::array<RecordingSynth, hook_keys::kModuleCount> synths;
  hook_keys::HookKeysEngine::SynthModules modules{};
  for (std::size_t index = 0; index < synths.size(); ++index) {
    modules[index] = &synths[index];
  }
  hook_keys::HookKeysEngine engine(modules);
  // Cada módulo tem seu próprio Arpeggiator: cada um escuta o seu próprio slot
  // gerado (base + índice do módulo) — ver arpeggiatorInputForModule em
  // EngineTypes.hpp. O módulo 5 (índice 4) usa o dele nesta primeira parte.
  for (std::size_t index = 0; index < synths.size(); ++index) {
    hook_keys::ModuleConfig config;
    config.midiInputSlot = index == 4
        ? hook_keys::arpeggiatorInputForModule(index) : hook_keys::kAllMidiInputs;
    expect(engine.setModuleConfig(index, config), "configure generated-note routing");
  }
  expect(engine.enqueueMidi(midi(0x90, 67, 108, hook_keys::arpeggiatorInputForModule(4))),
      "queue arpeggiator note for module 5's own generated slot");
  process(engine);
  for (std::size_t index = 0; index < synths.size(); ++index) {
    const auto expected = index == 4 ? 1U : 0U;
    expect(synths[index].events.size() == expected, "generated notes stay inside their module");
  }
  expect(synths[4].events[0].data1 == 67, "arpeggiator reaches module 5");
  for (auto& synth : synths) synth.events.clear();

  // O pedal físico segura o acorde-fonte no controlador do arpejador, mas não
  // pode chegar ao synth e prender todas as notas geradas em forma de acorde.
  expect(engine.enqueueMidi(midi(0xb0, 64, 127, 0)), "queue physical sustain for arpeggiator source");
  process(engine);
  expect(synths[4].events.empty(), "physical sustain does not latch generated arpeggiator voices");
  expect(engine.enqueueMidi(midi(0x90, 69, 100, hook_keys::arpeggiatorInputForModule(4))),
      "queue generated note while the physical pedal is down");
  expect(engine.enqueueMidi(midi(0x80, 69, 0, hook_keys::arpeggiatorInputForModule(4))),
      "release generated note while the physical pedal is down");
  process(engine);
  expect(synths[4].events.size() == 2 && synths[4].events[0].type == Event::Type::noteOn &&
         synths[4].events[1].type == Event::Type::noteOff,
      "generated notes still release under the physical sustain pedal");
  expect(synths[4].stealCount == 1,
      "arpeggiator Gate uses the short anti-click release instead of stacking envelope tails");
  for (auto& synth : synths) synth.events.clear();

  // Um segundo módulo com seu próprio Arpeggiator não ouve a frase do
  // primeiro: cada slot gerado pertence a um único módulo.
  hook_keys::ModuleConfig secondGenerator;
  secondGenerator.midiInputSlot = hook_keys::arpeggiatorInputForModule(1);
  expect(engine.setModuleConfig(1, secondGenerator), "give module 2 its own Arpeggiator slot");
  expect(engine.enqueueMidi(midi(0x90, 70, 100, hook_keys::arpeggiatorInputForModule(4))),
      "queue another note for module 5's generated slot");
  process(engine);
  const auto secondModuleReceivedNote = std::any_of(
      synths[1].events.begin(), synths[1].events.end(),
      [](const Event& event) { return event.type == Event::Type::noteOn; });
  // Trocar a rota do módulo 2 solta o CC64 que ainda estava abaixado, portanto
  // ele pode registrar esse CC de limpeza; o que nunca pode receber é a nota
  // gerada pelo Arpeggiator exclusivo do módulo 5.
  expect(synths[4].events.size() == 1 && !secondModuleReceivedNote,
      "each module's generated slot stays independent from the others");
  for (auto& synth : synths) synth.events.clear();

  expect(engine.enqueueMidi(midi(0x90, 60, 100, hook_keys::kKeyboardBroadcastInput)),
         "queue touch keyboard broadcast while the arpeggiator is active");
  process(engine);
  expect(synths[4].events.empty(),
         "touch keyboard roots do not bypass the arpeggiator");
  expect(synths[0].events.size() == 1 && synths[7].events.size() == 1,
         "touch keyboard still broadcasts to ordinary modules");
}

// Os teclados de dentro das telas do B3 e do Synth tocam só o módulo deles, em qualquer dispositivo.
void testModuleScreenKeyboardsPlayOnlyTheirModule() {
  using namespace hook_keys;
  std::array<RecordingSynth, kModuleCount> synths;
  HookKeysEngine::SynthModules modules{};
  for (std::size_t index = 0; index < synths.size(); ++index) modules[index] = &synths[index];
  // No heap: as tabelas de notas do motor não cabem na pilha do teste.
  const auto engineOwner = std::make_unique<HookKeysEngine>(modules);
  auto& engine = *engineOwner;
  const auto count = [&](std::size_t index, Event::Type type) {
    return std::count_if(synths[index].events.begin(), synths[index].events.end(),
        [&](const Event& event) { return event.type == type; });
  };
  for (const std::uint8_t device : {kAllMidiInputs, std::uint8_t{0}, std::uint8_t{2}}) {
    for (std::size_t index = 0; index < kModuleCount; ++index) {
      ModuleConfig config;
      config.midiInputSlot = device;
      expect(engine.setModuleConfig(index, config), "configure every module on the same device");
    }
    process(engine);
    for (const auto input : {kOrganUpperScreenInput, kOrganLowerScreenInput, kSynthScreenInput}) {
      const auto owner = static_cast<std::size_t>(screenInputModule(input));
      for (auto& synth : synths) synth.events.clear();
      expect(engine.enqueueMidi(midi(0x90, 60, 100, input)), "press a key of the module screen keyboard");
      process(engine);
      expect(engine.enqueueMidi(midi(0x80, 60, 0, input)), "release it");
      process(engine);
      for (std::size_t index = 0; index < kModuleCount; ++index) {
        const auto expected = index == owner ? 1 : 0;
        expect(count(index, Event::Type::noteOn) == expected && count(index, Event::Type::noteOff) == expected,
            "a module screen keyboard plays and releases only its own module");
      }
    }
    for (auto& synth : synths) synth.events.clear();
    expect(engine.enqueueMidi(midi(0x90, 62, 100, kKeyboardBroadcastInput)), "general keyboard");
    expect(engine.enqueueMidi(midi(0x80, 62, 0, kKeyboardBroadcastInput)), "release the general keyboard");
    process(engine);
    for (std::size_t index = 0; index < kModuleCount; ++index)
      expect(count(index, Event::Type::noteOn) == 1, "the general keyboard still plays every module");
  }

  // Arpeggiator do Synth: a tecla da tela alimenta o arpejo dele, e o pedal a segura.
  ModuleConfig arpeggiated;
  arpeggiated.midiInputSlot = kAllMidiInputs;
  arpeggiated.nativeArpeggiator.enabled = true;
  expect(engine.setModuleConfig(kSynthModule, arpeggiated), "arpeggiate the Synth");
  expect(engine.setModuleConfig(0, arpeggiated), "arpeggiate module 1 as well");
  process(engine);
  for (auto& synth : synths) synth.events.clear();
  const auto run = [&] { for (int block = 0; block < 400; ++block) process(engine); };
  expect(engine.enqueueMidi(midi(0x90, 64, 100, kSynthScreenInput)), "hold a Synth screen key");
  run();
  expect(count(kSynthModule, Event::Type::noteOn) > 1, "the Synth arpeggiator plays the screen key");
  expect(count(0, Event::Type::noteOn) == 0, "the arpeggiator of another module stays silent");
  expect(engine.enqueueMidi(midi(0xb0, 64, 127, 0)), "press the pedal");
  expect(engine.enqueueMidi(midi(0x80, 64, 0, kSynthScreenInput)), "release the key under the pedal");
  run();
  for (auto& synth : synths) synth.events.clear();
  run();
  expect(count(kSynthModule, Event::Type::noteOn) > 0, "the pedal keeps the screen key in the arpeggio");
  expect(engine.enqueueMidi(midi(0xb0, 64, 0, 0)), "release the pedal");
  run();
  for (auto& synth : synths) synth.events.clear();
  run();
  expect(count(kSynthModule, Event::Type::noteOn) == 0, "the arpeggio stops with the pedal");
}

void testMonoVoiceSteal() {
  RecordingSynth mono;
  hook_keys::HookKeysEngine::SynthModules monoModules{};
  monoModules[0] = &mono;
  hook_keys::HookKeysEngine monoEngine(monoModules);
  hook_keys::ModuleConfig monoConfig;
  monoConfig.midiInputSlot = hook_keys::kAllMidiInputs;
  monoConfig.polyphony = 1;
  expect(monoEngine.setModuleConfig(0, monoConfig), "configure mono module");
  expect(monoEngine.enqueueMidi(midi(0x90, 60, 100)), "queue first mono note");
  expect(monoEngine.enqueueMidi(midi(0x90, 64, 100)), "queue replacing mono note");
  process(monoEngine);
  expect(mono.events.size() >= 3, "mono voice is replaced instead of rejecting the next note");
  expect(mono.events.back().type == Event::Type::noteOn && mono.events.back().data1 == 64,
         "latest mono note wins");
}

void testRepeatedNoteLayersUntilNoteOff() {
  RecordingSynth synth;
  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[0] = &synth;
  hook_keys::HookKeysEngine engine(modules);
  hook_keys::ModuleConfig config;
  config.midiInputSlot = hook_keys::kAllMidiInputs;
  config.polyphony = 128;
  expect(engine.setModuleConfig(0, config), "configure repeated-note layering");
  expect(engine.enqueueMidi(midi(0x90, 60, 70)), "queue first instance of repeated note");
  expect(engine.enqueueMidi(midi(0x90, 60, 115)), "queue second instance of repeated note");
  process(engine);
  expect(synth.events.size() == 2 &&
         synth.events[0].type == Event::Type::noteOn &&
         synth.events[1].type == Event::Type::noteOn,
      "repeated Note On layers a new voice without cutting the previous one");
  expect(engine.enqueueMidi(midi(0x80, 60, 0)), "queue repeated-note release");
  process(engine);
  expect(synth.events.size() == 3 && synth.events.back().type == Event::Type::noteOff &&
         synth.events.back().data1 == 60,
      "one Note Off asks the synth to release the complete repeated-note group");
}

void testGmDrumHiHatChoke() {
  RecordingSynth drum;
  RecordingSynth piano;
  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[0] = &drum;
  modules[1] = &piano;
  hook_keys::HookKeysEngine engine(modules);
  hook_keys::ModuleConfig drumConfig;
  drumConfig.midiInputSlot = hook_keys::kAllMidiInputs;
  drumConfig.gmDrumHiHatChoke = true;
  hook_keys::ModuleConfig pianoConfig;
  pianoConfig.midiInputSlot = hook_keys::kAllMidiInputs;
  expect(engine.setModuleConfig(0, drumConfig), "configure GM drum hi-hat choke");
  expect(engine.setModuleConfig(1, pianoConfig), "configure regular layered module");
  expect(engine.enqueueMidi(midi(0x90, 46, 100)), "play GM open hi-hat");
  expect(engine.enqueueMidi(midi(0x90, 42, 110)), "closed hi-hat chokes open hi-hat");
  expect(engine.enqueueMidi(midi(0x90, 44, 105)), "pedal hi-hat chokes closed hi-hat");
  process(engine);

  expect(drum.events.size() == 5, "each new GM hi-hat chokes the preceding drum voice");
  expect(drum.events[0].type == Event::Type::noteOn && drum.events[0].data1 == 46,
      "GM open hi-hat starts normally");
  expect(drum.events[1].type == Event::Type::noteOff && drum.events[1].data1 == 46 &&
         drum.events[2].type == Event::Type::noteOn && drum.events[2].data1 == 42,
      "GM closed hi-hat immediately cuts the open hi-hat");
  expect(drum.events[3].type == Event::Type::noteOff && drum.events[3].data1 == 42 &&
         drum.events[4].type == Event::Type::noteOn && drum.events[4].data1 == 44,
      "GM pedal hi-hat immediately cuts the closed hi-hat");
  expect(engine.enqueueMidi(midi(0x80, 44, 0)), "release GM pedal hi-hat before its tail ends");
  expect(engine.enqueueMidi(midi(0x90, 46, 100)), "open hi-hat also chokes a released pedal tail");
  process(engine);
  expect(drum.events.size() == 8 &&
         drum.events[5].type == Event::Type::noteOff && drum.events[5].data1 == 44 &&
         drum.events[6].type == Event::Type::noteOff && drum.events[6].data1 == 44 &&
         drum.events[7].type == Event::Type::noteOn && drum.events[7].data1 == 46,
      "a new GM hi-hat chokes the preceding sample even after its key was released");
  expect(piano.events.size() == 5 &&
         std::all_of(piano.events.begin(), piano.events.begin() + 3, [](const Event& event) {
           return event.type == Event::Type::noteOn;
         }) && piano.events[3].type == Event::Type::noteOff &&
         piano.events[4].type == Event::Type::noteOn,
      "the same GM notes keep normal key behavior outside the Drum category");
}

void testPianoKeyIsMonoOnItself() {
  RecordingSynth piano;
  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[0] = &piano;
  hook_keys::HookKeysEngine engine(modules);
  hook_keys::ModuleConfig config;
  config.midiInputSlot = hook_keys::kAllMidiInputs;
  config.sameKeyMode = 2;
  expect(engine.setModuleConfig(0, config), "configure the two-strikes-per-key module");
  expect(engine.enqueueMidi(midi(0xB0, 64, 127, 0)), "pedal down");
  expect(engine.enqueueMidi(midi(0x90, 60, 100, 0)), "first press");
  expect(engine.enqueueMidi(midi(0x80, 60, 0, 0)), "release under the pedal");
  expect(engine.enqueueMidi(midi(0x90, 60, 100, 0)), "press the same key again");
  expect(engine.enqueueMidi(midi(0x90, 64, 100, 0)), "another key is not affected");
  process(engine);
  const auto noteOns = std::count_if(piano.events.begin(), piano.events.end(), [](const Event& e) { return e.type == Event::Type::noteOn; });
  expect(noteOns == 3, "the new strike of the same key does sound");
  expect(piano.stealCount == 0, "the previous strike of the key is not cut on the second strike");
  expect(piano.keepStrikesCount == 3 && piano.keptPreviousStrikes == 3,
      "every strike keeps at most three previous strikes of its own key (four per key)");
  // Soltar a tecla com o pedal solto encerra a tecla normalmente.
  expect(engine.enqueueMidi(midi(0xB0, 64, 0, 0)), "pedal up");
  expect(engine.enqueueMidi(midi(0x80, 60, 0, 0)), "release the key");
  process(engine);
  const auto offs60 = std::count_if(piano.events.begin(), piano.events.end(), [](const Event& e) {
    return e.type == Event::Type::noteOff && e.data1 == 60; });
  expect(offs60 >= 2, "the key ends normally afterwards");
}

// Com o SF2 de verdade (TinySoundFont), pedal pisado: até a quarta batida da mesma tecla tudo soma;
// na quinta, a mais antiga sai (em 300 ms) e sobram exatamente as quatro últimas.
void testPianoKeyMonoWithRealSoundFont() {
  // Batidas da tecla 60 nos "slots" first..last (um slot = 44 blocos de 512 amostras).
  const auto render = [](std::uint8_t sameKeyMode, int first, int last) {
    hook_keys::TinySoundFontModule synth(48000.0, 512);
    expect(synth.loadFromFile("third_party/TinySoundFont/examples/florestan-subset.sf2"), "load SF2 for two-strikes test");
    hook_keys::HookKeysEngine::SynthModules modules{};
    modules[0] = &synth;
    hook_keys::HookKeysEngine engine(modules);
    hook_keys::ModuleConfig config;
    config.midiInputSlot = hook_keys::kAllMidiInputs;
    config.sameKeyMode = sameKeyMode;
    expect(engine.setModuleConfig(0, config), "configure two-strikes SF2 module");
    std::vector<float> left(512), right(512);
    const auto block = [&](int count) { for (int i = 0; i < count; ++i) engine.render(left.data(), right.data(), left.size()); };
    expect(engine.enqueueMidi(midi(0xB0, 64, 127)), "pedal down");
    for (int slot = 0; slot <= 4; ++slot) {
      if (slot >= first && slot <= last) expect(engine.enqueueMidi(midi(0x90, 60, 110)), "strike");
      block(40);
      if (slot >= first && slot <= last) expect(engine.enqueueMidi(midi(0x80, 60, 0)), "release under the pedal");
      block(4);
    }
    double energy = 0.0;
    for (int i = 0; i < 20; ++i) {
      block(1);
      for (const auto sample : left) energy += static_cast<double>(sample) * sample;
    }
    return energy;
  };
  const auto lastTwo = render(0, 1, 4);
  const auto twoStrikes = render(2, 1, 4);
  const auto threeStrikes = render(2, 0, 4);
  const auto stacked = render(0, 0, 4);
  expect(lastTwo > 0.0001, "the reference strikes are audible");
  expect(std::abs(twoStrikes - lastTwo) < lastTwo * 0.02, "four strikes of the same key all keep sounding");
  expect(std::abs(threeStrikes - lastTwo) < lastTwo * 0.05, "on the fifth strike only the four latest strikes remain");
  // Camadas do mesmo sample se somam com fase diferente: sem a regra o resultado muda (não
  // necessariamente para mais), porque a primeira batida continua misturada.
  expect(std::abs(stacked - lastTwo) > lastTwo * 0.05, "without the rule the first strike still mixes in");
}

// Bronze B3 de dois manuais: Upper e Lower escutam cada um o seu dispositivo (Map Keyboard) e
// tocam com os seus próprios drawbars. O Lower começa fechado e, por padrão, os dois seguem a
// entrada do módulo.
void testOrganTwoManualsFollowTheirDevices() {
  const char* path = "assets/hook-b3/drawbar-2.sf2";
  hook_keys::OrganModule organ(48000.0, 256);
  expect(organ.loadVoice(2, path), "load the 8' drawbar for both manuals");
  expect(organ.manualsForInput(0, hook_keys::kAllMidiInputs) == 0b11 &&
         organ.manualsForInput(2, 1) == 0 && organ.manualsForInput(1, 1) == 0b11,
      "by default both manuals follow the module input");
  organ.setManualInputs(0, 1);
  expect(organ.manualsForInput(0, hook_keys::kAllMidiInputs) == 0b01 &&
         organ.manualsForInput(1, hook_keys::kAllMidiInputs) == 0b10 &&
         organ.manualsForInput(2, hook_keys::kAllMidiInputs) == 0 &&
         organ.manualsForInput(hook_keys::kKeyboardBroadcastInput, 0) == 0b11,
      "each manual listens only to its device; the screen keyboard broadcast reaches both");
  expect(organ.manualsForInput(hook_keys::kOrganUpperScreenInput, 2) == 0b01 &&
         organ.manualsForInput(hook_keys::kOrganLowerScreenInput, 2) == 0b10,
      "with separate devices each screen manual plays only itself");
  organ.setManualInputs(hook_keys::OrganModule::kModuleInput, hook_keys::OrganModule::kModuleInput);
  expect(organ.manualsForInput(hook_keys::kOrganUpperScreenInput, 2) == 0b11 &&
         organ.manualsForInput(hook_keys::kOrganLowerScreenInput, 2) == 0b11,
      "on the same device the screen manuals sound together, like the physical keyboard");
  organ.setManualInputs(0, 1);

  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[6] = &organ;
  hook_keys::HookKeysEngine engine(modules);
  hook_keys::ModuleConfig config;
  config.midiInputSlot = hook_keys::kAllMidiInputs;
  expect(engine.setModuleConfig(6, config), "configure the Organ module");
  const auto energy = [&](std::size_t blocks) {
    std::array<float, 256> left{}, right{};
    float sum = 0.0f;
    for (std::size_t block = 0; block < blocks; ++block) {
      left.fill(0.0f);
      right.fill(0.0f);
      engine.render(left.data(), right.data(), left.size());
      for (std::size_t i = 0; i < left.size(); ++i) sum += std::abs(left[i]) + std::abs(right[i]);
    }
    return sum;
  };
  (void)energy(2);
  organ.setManualDrawbarPosition(hook_keys::OrganModule::kUpperManual, 2, 8);
  expect(engine.enqueueMidi(midi(0x90, 60, 100, 1)), "play on the Lower device");
  expect(energy(40) < 0.0001f, "the Lower starts with every drawbar closed");
  expect(engine.enqueueMidi(midi(0x80, 60, 0, 1)), "release the Lower key");
  expect(engine.enqueueMidi(midi(0x90, 64, 100, 0)), "play on the Upper device");
  expect(energy(40) > 1.0f, "the Upper plays with its own drawbars");
  expect(engine.enqueueMidi(midi(0x80, 64, 0, 0)), "release the Upper key");
  (void)energy(400);

  organ.setManualDrawbarPosition(hook_keys::OrganModule::kUpperManual, 2, 0);
  organ.setManualDrawbarPosition(hook_keys::OrganModule::kLowerManual, 2, 8);
  (void)energy(20);
  expect(engine.enqueueMidi(midi(0x90, 67, 100, 0)), "Upper device with the Upper closed");
  expect(energy(40) < 0.0001f, "a note from the Upper device never sounds the Lower drawbars");
  expect(engine.enqueueMidi(midi(0x80, 67, 0, 0)), "release it");
  expect(engine.enqueueMidi(midi(0x90, 72, 100, 1)), "Lower device with the Lower open");
  expect(energy(40) > 1.0f, "the Lower plays its own registration");
  expect(engine.enqueueMidi(midi(0x80, 72, 0, 1)), "release the Lower key");
}

void testOrganSustainedNoteDoesNotOverlap() {
  RecordingSynth synth, plain;
  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[0] = &synth;
  modules[1] = &plain;
  hook_keys::HookKeysEngine engine(modules);
  hook_keys::ModuleConfig config;
  config.midiInputSlot = hook_keys::kAllMidiInputs;
  config.sameKeyMode = 1;
  expect(engine.setModuleConfig(0, config), "configure the no-overlap module");
  config.sameKeyMode = 0;
  expect(engine.setModuleConfig(1, config), "configure a regular module");
  const auto count = [](const RecordingSynth& s, Event::Type type) {
    return std::count_if(s.events.begin(), s.events.end(), [type](const Event& e) { return e.type == type; });
  };
  expect(engine.enqueueMidi(midi(0xB0, 64, 127, 0)), "pedal down");
  expect(engine.enqueueMidi(midi(0x90, 60, 100, 0)), "first press");
  expect(engine.enqueueMidi(midi(0x80, 60, 0, 0)), "release under the pedal");
  expect(engine.enqueueMidi(midi(0x90, 60, 100, 0)), "press again while the pedal holds it");
  process(engine);
  expect(count(synth, Event::Type::noteOn) == 1 && count(synth, Event::Type::rehold) == 1,
      "a note already held by the pedal plays nothing new, it only becomes a held key again");
  expect(count(plain, Event::Type::noteOn) == 2, "other modules still stack the repeated note");
  expect(engine.enqueueMidi(midi(0xB0, 64, 0, 0)), "pedal up while the key is held");
  process(engine);
  const auto offsBefore = count(synth, Event::Type::noteOff);
  expect(engine.enqueueMidi(midi(0x80, 60, 0, 0)), "release the held key");
  process(engine);
  expect(count(synth, Event::Type::noteOff) == offsBefore + 1 && count(synth, Event::Type::noteOn) == 1,
      "the re-held key still ends normally when released, so no note gets stuck");

  // A mesma nota vinda de outro teclado, ou repetida sem Note Off, também não soa de novo.
  expect(engine.enqueueMidi(midi(0xB0, 64, 127, 0)), "pedal down again");
  expect(engine.enqueueMidi(midi(0x90, 67, 100, 0)), "press on the first keyboard");
  expect(engine.enqueueMidi(midi(0x90, 67, 100, 0)), "the same Note On twice");
  expect(engine.enqueueMidi(midi(0x80, 67, 0, 0)), "release it under the pedal");
  expect(engine.enqueueMidi(midi(0x90, 67, 100, 1)), "press the same note on the second keyboard");
  process(engine);
  expect(count(synth, Event::Type::noteOn) == 2 && count(synth, Event::Type::rehold) == 3,
      "a doubled Note On and a second keyboard never stack a note that already sounds");
  expect(engine.enqueueMidi(midi(0xB0, 64, 0, 0)), "pedal up with the second keyboard holding the key");
  process(engine);
  const auto offsBeforeSecond = count(synth, Event::Type::noteOff);
  expect(engine.enqueueMidi(midi(0x80, 67, 0, 1)), "release the second keyboard");
  expect(engine.enqueueMidi(midi(0x90, 67, 100, 0)), "without the pedal the note plays again");
  process(engine);
  expect(count(synth, Event::Type::noteOff) == offsBeforeSecond + 1 && count(synth, Event::Type::noteOn) == 3,
      "the note ends with its last key and plays normally afterwards");
}

// Pedal pisado e nota soando: tocar a mesma tecla de novo tem que sair idêntico a não ter tocado,
// venha a repetição do mesmo teclado, de outro, dobrada em dois canais ou depois de trocar de preset.
// Ao soltar a tecla com Release curto, a caixa e os rotores terminam sozinhos: o motor parava junto
// com a voz e o resto era cortado a -30 dB (estalo), e ainda saía no começo da nota seguinte.
void testOrganReleaseDoesNotCutTheCabinet() {
  for (const bool rotary : {true, false}) {
    hook_keys::OrganModule organ(48000.0, 64);
    expect(organ.loadVoice(2, "assets/hook-b3/drawbar-2.sf2"), "load the 8' drawbar for the release test");
    organ.setManualDrawbarPosition(hook_keys::OrganModule::kUpperManual, 2, 8);
    organ.setVolumeEnvelope(0.0f, 15000.0f, 25000.0f, 35.0f);
    hook_keys::HookKeysEngine::SynthModules modules{};
    modules[6] = &organ;
    hook_keys::HookKeysEngine engine(modules);
    hook_keys::ModuleConfig config;
    config.midiInputSlot = hook_keys::kAllMidiInputs;
    config.effects.rotary.enabled = rotary;
    config.effects.rotary.cabinetEnabled = true;
    config.effects.rotary.mix = 1.0f;
    expect(engine.setModuleConfig(6, config), "configure the Organ release test");
    std::vector<float> output;
    const auto render = [&](int blocks) {
      std::array<float, 64> left{}, right{};
      for (int block = 0; block < blocks; ++block) {
        left.fill(0.0f);
        right.fill(0.0f);
        engine.render(left.data(), right.data(), left.size());
        output.insert(output.end(), left.begin(), left.end());
      }
    };
    expect(engine.enqueueMidi(midi(0x90, 60, 100, 0)), "press the release test note");
    render(600);
    const auto released = output.size();
    expect(engine.enqueueMidi(midi(0x80, 60, 0, 0)), "release the test note");
    render(1200);
    float peak = 0.0f;
    for (std::size_t index = released - 9600; index < released; ++index) peak = std::max(peak, std::abs(output[index]));
    std::size_t last = output.size() - 1;
    while (last > released && output[last] == 0.0f) --last;
    expect(peak > 0.01f && std::abs(output[last]) < peak * 0.0001f, "the cabinet fades out by itself after the key is released");
    expect(last + 6400 < output.size(), "the Organ still goes idle after the cabinet fades out");
  }
}

void testOrganRepeatedKeyUnderPedalChangesNothing() {
  const auto play = [](int scenario) {
    hook_keys::OrganModule organ(48000.0, 256);
    expect(organ.loadVoice(2, "assets/hook-b3/drawbar-2.sf2"), "load the 8' drawbar for the repeated key test");
    organ.setManualDrawbarPosition(hook_keys::OrganModule::kUpperManual, 2, 8);
    hook_keys::HookKeysEngine::SynthModules modules{};
    modules[6] = &organ;
    // O Organ é o mesmo nos dois presets; a contagem de notas é de cada um.
    // No heap: as tabelas de notas dos dois motores não cabem na pilha do teste.
    const auto firstOwner = std::make_unique<hook_keys::HookKeysEngine>(modules);
    const auto secondOwner = std::make_unique<hook_keys::HookKeysEngine>(modules);
    auto& first = *firstOwner;
    auto& second = *secondOwner;
    hook_keys::ModuleConfig config;
    config.midiInputSlot = hook_keys::kAllMidiInputs;
    config.sameKeyMode = 1;
    expect(first.setModuleConfig(6, config) && second.setModuleConfig(6, config), "configure the Organ twice");
    std::vector<float> output;
    const auto render = [&](hook_keys::HookKeysEngine& engine, int blocks) {
      std::array<float, 256> left{}, right{};
      for (int block = 0; block < blocks; ++block) {
        left.fill(0.0f);
        right.fill(0.0f);
        engine.render(left.data(), right.data(), left.size());
        output.insert(output.end(), left.begin(), left.end());
      }
    };
    expect(first.enqueueMidi(midi(0xB0, 64, 127, 0)) && first.enqueueMidi(midi(0x90, 60, 100, 0)), "pedal and note");
    render(first, 40);
    expect(first.enqueueMidi(midi(0x80, 60, 0, 0)), "only the pedal holds the note");
    render(first, 40);
    auto& engine = scenario == 4 ? second : first;
    if (scenario == 4) expect(second.enqueueMidi(midi(0xB0, 64, 127, 0)), "the new preset receives the held pedal");
    const auto slot = scenario == 2 ? 1 : 0;
    if (scenario != 0) {
      for (int press = 0; press < 3; ++press) {
        expect(engine.enqueueMidi(midi(0x90, 60, 100, slot)), "press the sounding note again");
        if (scenario == 3) expect(engine.enqueueMidi(midi(0x91, 60, 100, slot)), "the second channel repeats it");
        render(engine, 10);
        expect(engine.enqueueMidi(midi(0x80, 60, 0, slot)), "release it");
        if (scenario == 3) expect(engine.enqueueMidi(midi(0x81, 60, 0, slot)), "release the second channel");
        render(engine, 10);
      }
    } else {
      render(engine, 60);
    }
    expect(engine.enqueueMidi(midi(0xB0, 64, 0, 0)), "pedal up");
    render(engine, 600);
    return output;
  };
  const auto reference = play(0);
  float loudest = 0.0f, tail = 0.0f;
  for (const auto sample : reference) loudest = std::max(loudest, std::abs(sample));
  for (std::size_t i = reference.size() - 256; i < reference.size(); ++i) tail = std::max(tail, std::abs(reference[i]));
  expect(loudest > 0.01f && tail < 0.0001f, "the reference note sounds and ends with the pedal");
  for (int scenario = 1; scenario <= 4; ++scenario) {
    const auto repeated = play(scenario);
    float difference = 0.0f;
    for (std::size_t i = 0; i < reference.size(); ++i) difference = std::max(difference, std::abs(repeated[i] - reference[i]));
    expect(difference < 0.000001f, "pressing a sounding Organ note again under the pedal changes nothing");
  }
}

void testFifoPolyphonySteal() {
  RecordingSynth synth;
  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[0] = &synth;
  hook_keys::HookKeysEngine engine(modules);
  hook_keys::ModuleConfig config;
  config.midiInputSlot = hook_keys::kAllMidiInputs;
  config.polyphony = 2;
  expect(engine.setModuleConfig(0, config), "configure two-voice FIFO polyphony");
  expect(engine.enqueueMidi(midi(0x90, 60, 100, 0)), "queue oldest poly note");
  expect(engine.enqueueMidi(midi(0x90, 64, 100, 1)), "queue second poly note");
  expect(engine.enqueueMidi(midi(0x90, 67, 100, 2)), "queue replacement poly note");
  process(engine);
  expect(synth.events.size() == 4, "full polyphony steals one voice and still accepts the new note");
  expect(synth.events[0].type == Event::Type::noteOn && synth.events[0].data1 == 60,
      "FIFO polyphony starts with the first note");
  expect(synth.events[2].type == Event::Type::noteOff && synth.events[2].data1 == 60,
      "FIFO polyphony steals the globally oldest note across MIDI inputs");
  expect(synth.events[3].type == Event::Type::noteOn && synth.events[3].data1 == 67,
      "FIFO polyphony starts the incoming note after stealing");

  expect(engine.enqueueMidi(midi(0x80, 60, 0, 0)), "late Note Off for stolen note is accepted");
  process(engine);
  expect(synth.events.size() == 4, "late Note Off cannot stop a different live voice");
}

void testArpeggiatorRouteClearsSustain() {
  RecordingSynth synth;
  hook_keys::HookKeysEngine::SynthModules modules{};
  // Índice 4 = módulo 5, o Arpeggiator desde a renumeração.
  modules[4] = &synth;
  hook_keys::HookKeysEngine engine(modules);
  hook_keys::ModuleConfig regular;
  regular.midiInputSlot = 0;
  expect(engine.setModuleConfig(4, regular), "configure physical arpeggiator input before enabling processor");
  expect(engine.enqueueMidi(midi(0xB0, 64, 127, 0)), "press sustain before enabling arpeggiator");
  process(engine);
  synth.events.clear();

  auto generated = regular;
  // Slot próprio do módulo 5 (índice 4): base + índice, não o slot cravado.
  generated.midiInputSlot = hook_keys::arpeggiatorInputForModule(4);
  generated.sustainInputEnabled = false;
  expect(engine.setModuleConfig(4, generated), "route arpeggiator to generated notes only");
  process(engine);
  expect(synth.events.size() == 1 && synth.events[0].type == Event::Type::controlChange &&
         synth.events[0].data1 == 64 && synth.events[0].data2 == 0,
      "enabling arpeggiator explicitly releases an earlier sustain pedal state");
  synth.events.clear();
  expect(engine.enqueueMidi(midi(0xB0, 64, 127, 0)), "physical sustain remains valid input data");
  expect(engine.enqueueMidi(midi(0x90, 67, 100, hook_keys::arpeggiatorInputForModule(4))), "generated arpeggio note starts");
  expect(engine.enqueueMidi(midi(0x80, 67, 0, hook_keys::arpeggiatorInputForModule(4))), "generated arpeggio note stops");
  process(engine);
  expect(synth.events.size() == 2 && synth.events[0].type == Event::Type::noteOn &&
         synth.events[1].type == Event::Type::noteOff,
      "with its Sustain switch off the arpeggiator follows only the generated key gate");

  // Com o botão Sustain do módulo ligado, o pedal físico é consumido pelo
  // controlador do Arpeggiator. Ele segura o acorde-fonte, mas não chega ao
  // synth para prender cada nota gerada e formar um acorde por baixo.
  auto pedal = generated;
  pedal.sustainInputEnabled = true;
  expect(engine.setModuleConfig(4, pedal), "turn the arpeggiator module Sustain switch back on");
  process(engine);
  synth.events.clear();
  expect(engine.enqueueMidi(midi(0xB0, 64, 127, 0)), "press the pedal on the physical keyboard");
  expect(engine.enqueueMidi(midi(0xE0, 0, 96, 0)), "bend the wheel on the physical keyboard");
  process(engine);
  expect(synth.events.size() == 1 && synth.events[0].type == Event::Type::pitchBend,
      "the arpeggiator consumes physical sustain without latching generated notes");
  synth.events.clear();
  expect(engine.enqueueMidi(midi(0xB0, 64, 0, 0)), "release the pedal");
  process(engine);
  expect(synth.events.empty(),
      "releasing physical sustain is also kept out of the generated-note synth");
}

void testPerModuleControllerFilters() {
  RecordingSynth first;
  RecordingSynth second;
  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[0] = &first;
  modules[1] = &second;
  hook_keys::HookKeysEngine engine(modules);

  hook_keys::ModuleConfig firstConfig;
  firstConfig.sustainInputEnabled = false;
  firstConfig.modulationInputEnabled = false;
  expect(engine.setModuleConfig(0, firstConfig), "configure controller filters");
  expect(engine.enqueueMidi(midi(0xB0, 64, 127)), "queue sustain");
  expect(engine.enqueueMidi(midi(0xB0, 1, 75)), "queue modulation");
  expect(engine.enqueueMidi(midi(0xB0, 74, 50)), "queue regular controller");
  process(engine);

  expect(first.events.size() == 2 && first.events[0].data1 == 1 && first.events[0].data2 == 0 &&
         first.events[1].data1 == 74,
      "disabling modulation neutralizes the wheel once, then filters sustain and modulation");
  expect(second.events.size() == 3, "unfiltered module receives all controllers");
}

void testDisableAndPanic() {
  RecordingSynth synth;
  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[0] = &synth;
  hook_keys::HookKeysEngine engine(modules);

  expect(engine.enqueueMidi(midi(0x90, 64, 110)), "queue note before disable");
  expect(engine.enqueueMidi(midi(0xB0, 64, 127)), "queue sustain down");
  process(engine);
  const auto beforeDisable = synth.events.size();
  hook_keys::ModuleConfig disabled;
  disabled.enabled = false;
  expect(engine.setModuleConfig(0, disabled), "disable module");
  process(engine);
  // Desligar o módulo é só fechar a porta do MIDI: o que estava soando segue.
  expect(synth.events.size() == beforeDisable, "disabling a module does not cut the sound");

  expect(engine.enqueueMidi(midi(0x90, 67, 110)), "queue note while disabled");
  expect(engine.enqueueMidi(midi(0xB0, 74, 50)), "queue controller while disabled");
  process(engine);
  expect(synth.events.size() == beforeDisable, "a disabled module takes no notes and no controllers");

  // O sustain continua inteiro: Solo/Off fecha notas novas, mas o pedal ainda
  // pode soltar e voltar a segurar as caudas que já pertencem ao módulo.
  expect(engine.enqueueMidi(midi(0xB0, 64, 0)), "queue pedal release while disabled");
  process(engine);
  expect(synth.events.size() == beforeDisable + 1 &&
         synth.events.back().data1 == 64 && synth.events.back().data2 == 0,
      "releasing the pedal still reaches a disabled module");
  expect(engine.enqueueMidi(midi(0xB0, 64, 127)), "queue pedal down while disabled");
  process(engine);
  expect(synth.events.size() == beforeDisable + 2 &&
         synth.events.back().data1 == 64 && synth.events.back().data2 == 127,
      "pressing the pedal still reaches a disabled module");

  // E a tecla solta depois de desligar ainda para a nota dela.
  expect(engine.enqueueMidi(midi(0x80, 64, 0)), "queue note off while disabled");
  process(engine);
  expect(synth.events.back().type == Event::Type::noteOff, "note off still reaches a disabled module");

  expect(engine.stopAllNotes(), "queue panic");
  process(engine);
  expect(synth.events.back().type == Event::Type::allNotesOff, "panic reaches every module");
}

void testModuleEnabledMaskPreservesTailsAndSustain() {
  std::array<RecordingSynth, hook_keys::kModuleCount> synths;
  hook_keys::HookKeysEngine::SynthModules modules{};
  for (std::size_t index = 0; index < synths.size(); ++index) modules[index] = &synths[index];
  auto engine = std::make_unique<hook_keys::HookKeysEngine>(modules);
  expect(engine->enqueueMidi(midi(0x90, 60, 100)), "start a note in every module");
  expect(engine->enqueueMidi(midi(0xB0, 64, 127)), "hold pedal before solo");
  process(*engine);
  for (auto& synth : synths) synth.events.clear();

  expect(engine->setModuleEnabledMask(1u << 6), "solo organ with one atomic command");
  process(*engine);
  for (const auto& synth : synths) {
    expect(synth.events.empty(), "solo must not cut, retrigger or reset existing voices");
  }
  expect(engine->enqueueMidi(midi(0x90, 64, 100)), "new note while organ is soloed");
  expect(engine->enqueueMidi(midi(0xB0, 1, 100)), "mod wheel while soloed");
  expect(engine->enqueueMidi(midi(0xE0, 0, 80)), "pitch wheel while soloed");
  process(*engine);
  for (std::size_t index = 0; index < synths.size(); ++index) {
    expect(synths[index].events.size() == (index == 6 ? 3u : 0u),
        "only solo module receives new notes, modulation and pitch");
    synths[index].events.clear();
  }
  expect(engine->enqueueMidi(midi(0x80, 60, 0)), "release original keys under solo");
  expect(engine->enqueueMidi(midi(0xB0, 64, 0)), "release pedal under solo");
  process(*engine);
  for (auto& synth : synths) {
    expect(synth.events.size() == 2 && synth.events[0].type == Event::Type::noteOff &&
        synth.events[1].type == Event::Type::controlChange && synth.events[1].data1 == 64,
        "note-off and sustain release still reach all original modules");
    synth.events.clear();
  }
  expect(engine->setModuleEnabledMask(0x81), "restore original on/off mask, modules 1 and 8");
  expect(engine->enqueueMidi(midi(0x90, 67, 100, hook_keys::kKeyboardBroadcastInput)),
      "screen keyboard follows restored power states");
  process(*engine);
  for (std::size_t index = 0; index < synths.size(); ++index) {
    expect(synths[index].events.size() == (index == 0 || index == 7 ? 1u : 0u),
        "restoring power states must not enable modules that were off before solo");
  }

  StereoSignalSynth tail;
  modules.fill(nullptr);
  modules[0] = &tail;
  auto tailEngine = std::make_unique<hook_keys::HookKeysEngine>(modules);
  expect(tailEngine->setModuleEnabledMask(0), "close all MIDI gates");
  std::array<float, 32> left{}, right{};
  tailEngine->render(left.data(), right.data(), left.size());
  expect(left.back() > 0 && right.back() > 0, "disabled modules continue rendering their tails");
}

void testMidiInputRouting() {
  RecordingSynth synth;
  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[0] = &synth;
  hook_keys::HookKeysEngine engine(modules);

  hook_keys::ModuleConfig config;
  config.midiInputSlot = 1;
  expect(engine.setModuleConfig(0, config), "select MIDI input 2");
  expect(engine.enqueueMidi(midi(0x90, 60, 100, 0)), "queue note from input 1");
  expect(engine.enqueueMidi(midi(0x90, 62, 100, 1)), "queue note from input 2");
  expect(engine.enqueueMidi(midi(0xE0, 0, 64, 0)), "queue pitch bend from input 1");
  expect(engine.enqueueMidi(midi(0xE0, 1, 64, 1)), "queue pitch bend from input 2");
  expect(engine.enqueueMidi(midi(0xB0, 1, 90, 0)), "queue modulation from input 1");
  expect(engine.enqueueMidi(midi(0xB0, 1, 91, 1)), "queue modulation from input 2");
  process(engine);

  expect(synth.events.size() == 3, "module receives notes, pitch and modulation only from selected input");
  expect(synth.events[0].type == Event::Type::noteOn && synth.events[0].data1 == 62,
         "selected MIDI input routes notes");
  expect(synth.events[1].type == Event::Type::pitchBend, "selected MIDI input routes pitch bend");
  expect(synth.events[2].type == Event::Type::controlChange && synth.events[2].data1 == 1,
         "selected MIDI input routes modulation");

  config.midiInputSlot = 2;
  expect(engine.setModuleConfig(0, config), "switch MIDI input");
  process(engine);
  expect(synth.events.back().type == Event::Type::allNotesOff, "switching MIDI input releases old voices");
  // Slot 6 hoje é válido (o gerado do módulo 3); use um além do fim da faixa.
  expect(!engine.enqueueMidi(midi(0x90, 64, 100, static_cast<std::uint8_t>(hook_keys::kRoutableMidiInputCount))),
      "reject invalid MIDI input slot");
}

void testAllMidiInputsRouting() {
  RecordingSynth synth;
  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[0] = &synth;
  hook_keys::HookKeysEngine engine(modules);

  hook_keys::ModuleConfig config;
  config.midiInputSlot = hook_keys::kAllMidiInputs;
  expect(engine.setModuleConfig(0, config), "select all MIDI inputs");
  expect(engine.enqueueMidi(midi(0x90, 60, 100, 0)), "queue note from all-input slot 1");
  expect(engine.enqueueMidi(midi(0x90, 62, 100, 2)), "queue note from all-input slot 3");
  expect(engine.enqueueMidi(midi(0xE0, 0, 64, 1)), "queue pitch from all-input slot 2");
  expect(engine.enqueueMidi(midi(0xB0, 1, 70, 2)), "queue modulation from all-input slot 3");
  process(engine);

  expect(synth.events.size() == 4, "all-input module receives notes and expressive MIDI from every slot");
  expect(synth.events[0].type == Event::Type::noteOn && synth.events[1].type == Event::Type::noteOn,
         "all-input module routes both notes");
  expect(synth.events[2].type == Event::Type::pitchBend, "all-input module routes pitch bend");
  expect(synth.events[3].type == Event::Type::controlChange, "all-input module routes modulation");
}

void testConcurrentProducers() {
  struct QueueValue final {
    std::uint16_t producer = 0;
    std::uint16_t sequence = 0;
  };

  constexpr std::size_t producerCount = 4;
  constexpr std::size_t valuesPerProducer = 200;
  hook_keys::RealtimeCommandQueue<QueueValue, 1024> queue;
  std::atomic<bool> start{false};
  std::array<std::thread, producerCount> producers;

  for (std::size_t producer = 0; producer < producerCount; ++producer) {
    producers[producer] = std::thread([producer, &queue, &start, valuesPerProducer] {
      while (!start.load(std::memory_order_acquire)) std::this_thread::yield();
      for (std::size_t sequence = 0; sequence < valuesPerProducer; ++sequence) {
        const QueueValue value{static_cast<std::uint16_t>(producer), static_cast<std::uint16_t>(sequence)};
        if (!queue.tryPush(value)) fail("MPSC queue unexpectedly full");
      }
    });
  }

  start.store(true, std::memory_order_release);
  for (auto& producer : producers) producer.join();

  std::array<std::array<bool, valuesPerProducer>, producerCount> received{};
  QueueValue value;
  std::size_t count = 0;
  while (queue.tryPop(value)) {
    expect(value.producer < producerCount && value.sequence < valuesPerProducer, "valid queued value");
    expect(!received[value.producer][value.sequence], "concurrent queue does not duplicate values");
    received[value.producer][value.sequence] = true;
    ++count;
  }
  expect(count == producerCount * valuesPerProducer, "concurrent queue preserves all values");
}

void testTinySoundFontRendering() {
  hook_keys::TinySoundFontModule synth(48000.0, 128);
  expect(synth.loadFromFile("third_party/TinySoundFont/examples/florestan-subset.sf2"),
         "load TinySoundFont example SF2");
  expect(synth.hasPendingSoundFont(), "loaded SF2 waits for the audio block");

  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[0] = &synth;
  hook_keys::HookKeysEngine engine(modules);
  expect(engine.enqueueMidi(midi(0x90, 60, 120)), "queue SF2 test note");

  std::array<float, 2048> left{};
  std::array<float, 2048> right{};
  engine.render(left.data(), right.data(), left.size());
  const auto energy = std::accumulate(left.begin(), left.end(), 0.0,
                                      [](double sum, float sample) { return sum + std::abs(sample); });
  expect(energy > 0.001, "TinySoundFont generates audible samples");
  expect(!synth.hasPendingSoundFont(), "audio block activates the loaded SF2");

  expect(engine.enqueueMidi(midi(0x80, 60, 0)), "queue SF2 note off");
  process(engine);
  synth.unload();
  process(engine);
  synth.collectRetiredSoundFonts();
}

void testSoundFontModWheelModes() {
  const auto render = [](bool lfo, float rateHz, std::uint8_t wheel) {
    hook_keys::TinySoundFontModule synth(48000.0, 128);
    expect(synth.loadFromFile("third_party/TinySoundFont/examples/florestan-subset.sf2"),
           "load SF2 for Mod mode test");
    synth.setModulationMode(lfo ? 1 : 0, rateHz);
    synth.beginBlock();
    synth.controlChange(1, wheel);
    synth.noteOn(60, 120);
    std::vector<float> left(24000), right(24000);
    synth.renderAdd(left.data(), right.data(), left.size(), 1.0f);
    return left;
  };
  const auto distance = [](const auto& first, const auto& second) {
    double result = 0;
    for (std::size_t index = 0; index < first.size(); ++index) {
      result += std::abs(first[index] - second[index]);
    }
    return result;
  };

  const auto userWithoutWheel = render(false, 7.55f, 0);
  const auto userWithWheel = render(false, 7.55f, 127);
  expect(userWithoutWheel == userWithWheel,
      "User Mod does not add Hook Keys pitch vibrato to the SF2");
  const auto defaultLfo = render(true, 7.55f, 127);
  expect(distance(defaultLfo, userWithoutWheel) > 1.0,
      "LFO Mod applies pitch vibrato when the wheel is raised");
  const auto slowerLfo = render(true, 2.0f, 127);
  expect(distance(defaultLfo, slowerLfo) > 1.0,
      "Mod Rate changes the pitch LFO frequency");
  expect(render(true, 7.55f, 0) == userWithoutWheel,
      "LFO mode stays neutral while the Mod wheel is at zero");
}

void testSameSoundFontRunsIndependentlyAcrossModules() {
  hook_keys::NativeEngineRuntime runtime(48000.0, 128);
  const char* path = "third_party/TinySoundFont/examples/florestan-subset.sf2";
  expect(runtime.loadSoundFont(0, path) && runtime.cloneSoundFont(0, 1),
      "same SF2 samples load once and clone into an independent module instance");
  hook_keys::ModuleConfig first;
  first.midiInputSlot = 0;
  first.outputChannelStart = 0;
  first.outputChannelCount = 2;
  hook_keys::ModuleConfig second = first;
  second.midiInputSlot = 1;
  second.outputChannelStart = 2;
  expect(runtime.setModuleConfig(0, first) && runtime.setModuleConfig(1, second),
      "same-SF2 modules retain independent routing and settings");
  expect(runtime.sendMidi(0, 0x90, 60, 110), "play only the first same-SF2 instance");
  std::vector<float> firstPass(4096 * 4);
  runtime.renderInterleaved(firstPass.data(), 4096, 4);
  double firstEnergy = 0.0;
  double secondEnergy = 0.0;
  for (std::size_t frame = 0; frame < 4096; ++frame) {
    firstEnergy += std::abs(firstPass[frame * 4]);
    secondEnergy += std::abs(firstPass[frame * 4 + 2]);
  }
  expect(firstEnergy > 0.01 && secondEnergy < 0.00001,
      "triggering one module does not trigger the other instance of the same SF2");

  expect(runtime.sendMidi(1, 0x90, 67, 110), "play the second same-SF2 instance independently");
  std::vector<float> secondPass(4096 * 4);
  runtime.renderInterleaved(secondPass.data(), 4096, 4);
  firstEnergy = 0.0;
  secondEnergy = 0.0;
  for (std::size_t frame = 0; frame < 4096; ++frame) {
    firstEnergy += std::abs(secondPass[frame * 4]);
    secondEnergy += std::abs(secondPass[frame * 4 + 2]);
  }
  expect(firstEnergy > 0.01 && secondEnergy > 0.01,
      "same SF2 voices continue with separate note, output and processor state");
}

void testDefaultVolumeEnvelopes() {
  hook_keys::AnalogSynthConfig defaults;
  expect(defaults.attackMs == 0.0f && defaults.releaseMs == 300.0f, "Synth defaults to zero Attack and 300 ms Release");
  expect(defaults.holdMs == 15000.0f && defaults.decayMs == 25000.0f && defaults.filterCutoffHz == 20000.0f,
      "Synth Hold, Decay and Cutoff default to maximum");
  defaults.sustain = 0.25f;
  defaults.normalize(48000.0);
  expect(defaults.sustain == 1.0f, "native Synth Sustain is always fixed to full gain");

  hook_keys::AnalogSynthModule synth(48000.0);
  synth.noteOn(60, 127);
  std::array<float, 256> left{};
  std::array<float, 256> right{};
  synth.renderAdd(left.data(), right.data(), left.size(), 1.0f);
  expect(std::any_of(left.begin(), left.end(), [](float value) { return value != 0.0f; }), "zero Attack sounds immediately");
  synth.noteOff(60);
  std::vector<float> tailLeft(16000, 0.0f);
  std::vector<float> tailRight(16000, 0.0f);
  synth.renderAdd(tailLeft.data(), tailRight.data(), tailLeft.size(), 1.0f);
  const auto tailEnd = std::find_if(tailLeft.rbegin(), tailLeft.rend(), [](float value) { return value != 0.0f; });
  const auto releaseFrames = static_cast<std::size_t>(std::distance(tailLeft.begin(), tailEnd.base()));
  expect(releaseFrames >= 14380 && releaseFrames <= 14420, "native Synth Release lasts 300 ms at 48 kHz");

  const auto renderSoundFont = [](bool explicitDefaults) {
    hook_keys::TinySoundFontModule sf2(48000.0, 128);
    if (explicitDefaults) sf2.setVolumeEnvelope(0.0f, 15000.0f, 25000.0f, 300.0f);
    expect(sf2.loadFromFile("third_party/TinySoundFont/examples/florestan-subset.sf2"), "load SF2 for envelope default test");
    sf2.beginBlock();
    sf2.noteOn(60, 127);
    std::array<std::vector<float>, 2> audio{std::vector<float>(8192), std::vector<float>(8192)};
    sf2.renderAdd(audio[0].data(), audio[1].data(), 2048, 1.0f);
    sf2.noteOff(60);
    sf2.renderAdd(audio[0].data() + 2048, audio[1].data() + 2048, 6144, 1.0f);
    return audio;
  };
  expect(renderSoundFont(false) == renderSoundFont(true),
      "standalone SF2 modules keep their documented envelope defaults");
}

void testNativeRuntimeSignalPath() {
  hook_keys::NativeEngineRuntime runtime(48000.0, 128);
  expect(runtime.loadSoundFont(0, "third_party/TinySoundFont/examples/florestan-subset.sf2"),
         "native runtime loads a module SF2");
  hook_keys::ModuleConfig config;
  config.midiInputSlot = hook_keys::kAllMidiInputs;
  expect(runtime.setModuleConfig(0, config), "native runtime configures all MIDI inputs");
  expect(runtime.sendMidi(2, 0x90, 60, 120), "native runtime queues a MIDI note");

  std::array<float, 2048> left{};
  std::array<float, 2048> right{};
  runtime.render(left.data(), right.data(), left.size());
  const auto energy = std::accumulate(left.begin(), left.end(), 0.0,
                                      [](double sum, float sample) { return sum + std::abs(sample); });
  expect(energy > 0.001, "native runtime renders the complete MIDI-to-audio path");

  runtime.setOutputGainDb(-90.0f, true);
  runtime.render(left.data(), right.data(), left.size());
  runtime.render(left.data(), right.data(), left.size());
  const auto mutedEnergy = std::accumulate(left.begin(), left.end(), 0.0,
                                           [](double sum, float sample) { return sum + std::abs(sample); });
  expect(mutedEnergy == 0.0, "native runtime maps the minimum fader position to silence");
}

void testNativeRuntimeStereoRecording() {
  namespace fs = std::filesystem;
  const auto path = fs::temp_directory_path() / "hook_keys_rec_test.wav";
  const auto silentPath = fs::temp_directory_path() / "hook_keys_rec_silent.wav";
  hook_keys::NativeEngineRuntime runtime(48000.0, 128);
  expect(runtime.loadSoundFont(0, "third_party/TinySoundFont/examples/florestan-subset.sf2"),
         "recording test loads a module SF2");
  hook_keys::ModuleConfig config;
  config.midiInputSlot = hook_keys::kAllMidiInputs;
  expect(runtime.setModuleConfig(0, config), "recording test configures the module");
  std::vector<float> output(512 * 4);
  expect(runtime.startRecording(path.string().c_str(), hook_keys::StereoRecorder::kAllSources),
         "runtime starts a stereo recording");
  expect(runtime.recording(), "runtime reports an active recording");
  expect(runtime.sendMidi(2, 0x90, 60, 120), "recording test queues a note");
  for (int block = 0; block < 94; ++block) runtime.renderInterleaved(output.data(), 512, 4);
  const auto seconds = runtime.stopRecording();
  expect(!runtime.recording(), "runtime stops the recording");
  expect(std::abs(seconds - 1.0027) < 0.01, "recording length matches the rendered audio");
  expect(fs::file_size(path) == 44 + 94u * 512u * 6u, "recording is 24-bit stereo WAV with a 44-byte header");
  std::ifstream file(path, std::ios::binary);
  std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(file)), {});
  expect(std::string(bytes.begin(), bytes.begin() + 4) == "RIFF" &&
         std::string(bytes.begin() + 8, bytes.begin() + 12) == "WAVE", "recording has a RIFF/WAVE header");
  const auto dataSize = bytes[40] | (bytes[41] << 8) | (bytes[42] << 16) | (bytes[43] << 24);
  expect(dataSize == 94 * 512 * 6, "recording header carries the final data size");
  double energy = 0.0;
  for (std::size_t i = 44; i + 2 < bytes.size(); i += 3) {
    auto value = bytes[i] | (bytes[i + 1] << 8) | (bytes[i + 2] << 16);
    if (value & 0x800000) value -= 0x1000000;
    energy += std::abs(value) / 8388608.0;
  }
  expect(energy > 1.0, "recording captures the module audio");

  // Sem Módulos marcados, a nota não entra no arquivo.
  expect(runtime.startRecording(silentPath.string().c_str(), hook_keys::StereoRecorder::kClick),
         "runtime starts a click-only recording");
  expect(runtime.sendMidi(2, 0x90, 64, 120), "recording test queues a second note");
  for (int block = 0; block < 20; ++block) runtime.renderInterleaved(output.data(), 512, 4);
  runtime.stopRecording();
  std::ifstream silent(silentPath, std::ios::binary);
  std::vector<unsigned char> silentBytes((std::istreambuf_iterator<char>(silent)), {});
  expect(silentBytes.size() == 44 + 20u * 512u * 6u &&
         std::all_of(silentBytes.begin() + 44, silentBytes.end(), [](unsigned char b) { return b == 0; }),
         "unselected sources stay out of the recording");
  file.close(); // O Windows não apaga arquivo aberto.
  silent.close();
  fs::remove(path);
  fs::remove(silentPath);
}

// REC com o metrônomo já tocando: o tempo 1 (acentuado) cai no primeiro bloco gravado.
void testMetronomeRestartsWithRecording() {
  namespace fs = std::filesystem;
  const auto path = fs::temp_directory_path() / "hook_keys_rec_metronome.wav";
  hook_keys::NativeEngineRuntime runtime(48000.0, 128);
  runtime.setMetronome(true, 120.0f, 1.0f, 1, true, false, 4, 4, true);
  std::vector<float> output(512 * 2);
  auto peak = [&] {
    std::fill(output.begin(), output.end(), 0.0f);
    runtime.renderInterleaved(output.data(), 512, 2);
    float value = 0;
    for (const auto sample : output) value = std::max(value, std::abs(sample));
    return value;
  };
  const auto accent = peak();
  // 0,75 s depois: no meio do segundo tempo, em silêncio.
  for (int block = 1; block < 70; ++block) static_cast<void>(peak());
  expect(peak() < accent * 0.01f, "metronome is between beats before recording");
  expect(runtime.startRecording(path.string().c_str(), hook_keys::StereoRecorder::kClick), "recording starts with the metronome on");
  expect(std::abs(peak() - accent) < accent * 0.02f, "metronome restarts on beat one with the recording");
  for (int block = 1; block < 40; ++block) static_cast<void>(peak());
  expect(peak() < accent * 0.01f, "metronome restarts only once per recording");
  runtime.stopRecording();
  std::ifstream file(path, std::ios::binary);
  std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(file)), {});
  file.close();
  float first = 0;
  for (std::size_t i = 44; i + 2 < std::min<std::size_t>(bytes.size(), 44 + 512 * 6); i += 3) {
    auto value = bytes[i] | (bytes[i + 1] << 8) | (bytes[i + 2] << 16);
    if (value & 0x800000) value -= 0x1000000;
    first = std::max(first, std::abs(static_cast<float>(value) / 8388608.0f));
  }
  expect(first > 0.05f, "first recorded block carries the click");
  fs::remove(path);
}

void testNativeRuntimeLiveEffectGain() {
  hook_keys::NativeEngineRuntime runtime(48000.0, 128);
  std::vector<float> sample(48000 * 2, 0.25f);
  expect(runtime.loadEffectSample(0, sample.data(), 48000, 48000.0), "load long FX");
  expect(runtime.triggerEffectSample(0, true), "start long FX");
  std::array<float, 256> output{};
  runtime.renderInterleaved(output.data(), 128, 2);
  expect(std::abs(output[0] - 0.25f) < 0.001f, "FX begins at unity");
  expect(runtime.setEffectSampleGain(1, -36.0f), "other FX gain accepted");
  runtime.renderInterleaved(output.data(), 128, 2);
  expect(std::abs(output[0] - 0.25f) < 0.001f, "other pad gain does not change playing FX");
  expect(runtime.setEffectSampleGain(0, -12.0f), "change playing FX gain");
  runtime.renderInterleaved(output.data(), 128, 2);
  expect(output[0] > 0.24f && output.back() < output[0], "gain starts a smooth ramp");
  for (int i = 0; i < 60; ++i) runtime.renderInterleaved(output.data(), 128, 2);
  expect(std::abs(output.back() - 0.25f * std::pow(10.0f, -12.0f / 20.0f)) < 0.001f,
      "playing FX reaches slider gain without restarting");
}

void testNativeRuntimeEffectPadsAndMidiChannel10() {
  hook_keys::NativeEngineRuntime runtime(48000.0, 128);
  std::array<float, 128 * 2> sample{};
  for (std::size_t frame = 0; frame < 128; ++frame) {
    sample[frame * 2] = 0.25f;
    sample[frame * 2 + 1] = -0.5f;
  }
  expect(runtime.loadEffectSample(0, sample.data(), 128, 48000.0),
      "native runtime decodes an FX pad into preallocated PCM");
  expect(runtime.triggerEffectSample(0, true), "UI can trigger a native FX pad");
  std::array<float, 128 * 2> output{};
  runtime.renderInterleaved(output.data(), 128, 2);
  expect(std::abs(output[0] - 0.25f) < 0.0001f && std::abs(output[1] + 0.5f) < 0.0001f,
      "native FX keeps stereo samples off the UI thread");
  const auto peaks = runtime.consumeEffectPeaks();
  expect(peaks[0] >= 0.25f && peaks[1] >= 0.5f,
      "FX meter measures the native post-gain output");

  runtime.setPerformanceMapping(48, 2, 0, 0, 0, -6.0f);
  output.fill(0.0f);
  expect(runtime.sendMidi(0, 0x99, 48, 127),
      "MIDI channel 10 reaches the native performance mapping");
  runtime.renderInterleaved(output.data(), 128, 2);
  expect(std::abs(output[0]) > 0.12f && std::abs(output[0]) < 0.13f,
      "channel 10 triggers the mapped FX with its saved gain");

  runtime.clearPerformanceMappings();
  output.fill(0.0f);
  expect(runtime.sendMidi(0, 0x99, 48, 127), "unmapped channel 10 note is consumed safely");
  runtime.renderInterleaved(output.data(), 128, 2);
  expect(std::all_of(output.begin(), output.end(), [](float value) { return value == 0.0f; }),
      "clearing the native mapping prevents a stale FX trigger");
}

void testRuntimeSoundFontUsesConfiguredEnvelope() {
  constexpr std::size_t frames = 4096;
  constexpr std::size_t block = 128;
  const char* path = "third_party/TinySoundFont/examples/florestan-subset.sf2";

  hook_keys::NativeEngineRuntime runtime(48000.0, block);
  expect(runtime.loadSoundFont(0, path), "neutral SF2 path loads the runtime timbre");
  hook_keys::ModuleConfig config;
  config.midiInputSlot = hook_keys::kAllMidiInputs;
  expect(runtime.setModuleConfig(0, config), "neutral SF2 path enables module 1");
  expect(runtime.setModuleEnvelope(0, 0.0f, 15000.0f, 25000.0f, 300.0f, 0.0f, 0.0f),
      "neutral SF2 path sends the UI factory envelope");
  expect(runtime.sendMidi(0, 0x90, 60, 127), "neutral SF2 path starts a note");
  std::array<std::vector<float>, 2> actual{
      std::vector<float>(frames), std::vector<float>(frames)};
  runtime.render(actual[0].data(), actual[1].data(), frames);

  hook_keys::TinySoundFontModule reference(48000.0, block);
  reference.setVolumeEnvelope(0.0f, 15000.0f, 25000.0f, 300.0f);
  expect(reference.loadFromFile(path), "neutral SF2 path loads the configured envelope reference");
  reference.beginBlock();
  reference.noteOn(60, 127);
  std::array<std::vector<float>, 2> expected{
      std::vector<float>(frames), std::vector<float>(frames)};
  reference.renderAdd(expected[0].data(), expected[1].data(), frames, 1.0f);

  for (auto& channel : expected) for (auto& sample : channel) sample *= std::pow(10.0f, 4.0f / 20.0f);
  expect(actual == expected,
      "module 1 with every processor neutral reaches the output with the exact envelope configured in the UI");
}

void testSoundFontReleaseDuration() {
  constexpr int sampleRate = 48000;
  static constexpr std::size_t block = 64;
  auto lastAudibleFrame = [&](float releaseMs) {
    hook_keys::TinySoundFontModule instrument(sampleRate, block);
    expect(instrument.loadFromFile("third_party/TinySoundFont/examples/florestan-subset.sf2"),
           "load SF2 for release timing");
    instrument.setVolumeEnvelope(0.0f, 15000.0f, 25000.0f, releaseMs);
    instrument.beginBlock();
    instrument.noteOn(60, 80);
    std::array<float, block> left{}, right{};
    const auto render = [&] {
      left.fill(0.0f);
      right.fill(0.0f);
      instrument.renderAdd(left.data(), right.data(), block, 1.0f);
    };
    for (int i = 0; i < 100; ++i) render();
    instrument.noteOff(60);
    int last = -1;
    for (int start = 0; start < sampleRate / 2; start += block) {
      render();
      for (std::size_t i = 0; i < block; ++i) {
        if (std::max(std::abs(left[i]), std::abs(right[i])) > 0.00001f)
          last = start + static_cast<int>(i);
      }
    }
    return last;
  };
  const int at300 = lastAudibleFrame(300.0f);
  const int at310 = lastAudibleFrame(310.0f);
  expect(at300 > sampleRate / 4 && at310 > at300,
         "increasing SF2 Release from 300 to 310 ms lengthens the audible note tail");
}

void testGmDrumPerNoteZeroRelease() {
  RecordingSynth drum;
  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[0] = &drum;
  hook_keys::HookKeysEngine engine(modules);
  hook_keys::ModuleConfig config;
  config.midiInputSlot = hook_keys::kAllMidiInputs;
  config.gmDrumHiHatChoke = true;
  config.drumZeroReleaseNoteMasks[1] = std::uint32_t{1} << (38 - 32);
  expect(engine.setModuleConfig(0, config), "configure per-note Drum Release 0");
  expect(engine.enqueueMidi(midi(0x90, 38, 100)), "play zero-release snare note");
  expect(engine.enqueueMidi(midi(0x80, 38, 0)), "release zero-release snare note");
  process(engine);
  expect(drum.events.size() == 2 && drum.events[1].type == Event::Type::noteOff && drum.events[1].data1 == 38,
      "a Drum key marked Release 0 uses immediate voice stealing on Note Off");
}

void testModulesMeterUsesEveryOutput() {
  const char* soundFont = "third_party/TinySoundFont/examples/florestan-subset.sf2";
  hook_keys::NativeEngineRuntime defaultRoute(48000.0, 128);
  expect(defaultRoute.loadSoundFont(0, soundFont), "load SF2 for Modules meter test");
  hook_keys::ModuleConfig config;
  config.midiInputSlot = hook_keys::kAllMidiInputs;
  expect(defaultRoute.setModuleConfig(0, config), "route timbre to default stereo pair");
  expect(defaultRoute.sendMidi(0, 0x90, 60, 120), "start default-route timbre");
  std::array<float, 4096> left{}, right{};
  defaultRoute.render(left.data(), right.data(), left.size());
  const auto defaultPeaks = defaultRoute.consumeMasterPeaks();
  expect(defaultPeaks[0] > 0.0f && defaultPeaks[1] > 0.0f,
      "Modules meter reads both channels of the default timbre output");
  expect(defaultRoute.consumeMasterPeaks() == std::array<float, 2>{},
      "Modules meter peaks reset after the UI reads them");

  hook_keys::NativeEngineRuntime customRoute(48000.0, 128);
  expect(customRoute.loadSoundFont(0, soundFont), "load SF2 for custom route test");
  config.outputChannelStart = 2;
  expect(customRoute.setModuleConfig(0, config), "route timbre to outputs 3+4");
  expect(customRoute.sendMidi(0, 0x90, 60, 120), "start custom-route timbre");
  customRoute.setOutputGainDb(-90.0f, true);
  std::array<float, 4096 * 4> output{};
  customRoute.renderInterleaved(output.data(), 4096, 4);
  (void)customRoute.consumeMasterPeaks();
  customRoute.renderInterleaved(output.data(), 4096, 4);
  expect(customRoute.consumeMasterPeaks() == std::array<float, 2>{},
      "muted Modules bus reports silence on custom outputs too");
  expect(std::all_of(output.begin(), output.end(), [](float sample) { return sample == 0.0f; }),
      "Modules fader mutes timbres routed to outputs 3+4");

  customRoute.setOutputGainDb(0.0f, true, 2, 2);
  customRoute.renderInterleaved(output.data(), 4096, 4);
  const auto routedPeaks = customRoute.consumeMasterPeaks();
  expect(routedPeaks[0] > 0.0f && routedPeaks[1] > 0.0f,
      "Modules meter includes timbres routed to outputs 3+4");
  customRoute.setOutputGainDb(-90.0f, true, 2, 2);
  customRoute.renderInterleaved(output.data(), 4096, 4);
  customRoute.renderInterleaved(output.data(), 4096, 4);
  expect(std::all_of(output.begin(), output.end(), [](float sample) {
    return sample == 0.0f;
  }), "Modules fader keeps every timbre output muted");
}

void testLiteModeSuspendsOrganOnly() {
  constexpr auto* path = "third_party/TinySoundFont/examples/florestan-subset.sf2";
  hook_keys::NativeEngineRuntime runtime(48000.0, 128);
  runtime.setSeamlessPresetSwitching(true);
  runtime.setLiteMode(true);
  expect(!runtime.loadOrganVoice(0, path), "Lite rejects direct Organ loads");
  expect(runtime.loadPadBank(0, path) && runtime.loadPadBank(1, path), "Lite loads both pad banks");
  std::array<float, 512 * 2> output{};
  const auto rendersSignal = [&] {
    runtime.renderInterleaved(output.data(), 512, 2);
    return std::any_of(output.begin(), output.end(), [](float sample) { return std::abs(sample) > 0.0001f; });
  };
  runtime.setPerformanceMapping(48, 1, 0, 0, 0, 0.0f);
  expect(runtime.sendMidi(0, 0x99, 48, 127) && rendersSignal(), "Lite keeps mapped Pad 1 MIDI active");
  runtime.setLiteMode(false);
  expect(rendersSignal(), "leaving Lite preserves the playing pad");
  expect(runtime.setPadNote(0, 60, false, 127) && runtime.setPadNote(1, 64, true, 127),
      "both banks accept control from the app");
  runtime.setLiteMode(true);
  expect(rendersSignal(), "entering Lite preserves the playing pad");

  hook_keys::OrganModule organ(48000.0, 128);
  std::weak_ptr<hook_keys::ProgressiveSamples> samples;
  {
    hook_keys::TinySoundFontModule source(48000.0, 1, 1);
    expect(source.prepareBankSource(path), "prepare partial Organ samples");
    samples = organ.playBankVoice(0, source);
  }
  organ.beginBlock();
  expect(!samples.expired(), "the Organ keeps its loaded sample data");
  organ.setSuspended(true);
  organ.unloadBankVoices();
  organ.beginBlock();
  organ.collectRetired();
  expect(samples.expired(), "Lite releases the Organ sample data");
}

void testPadReleaseLeavesNoGapBeforeTheNextPad() {
  // Ao trocar de pad o anterior precisa durar até o novo crescer: depois de
  // 3 s da troca ele ainda tem que estar acima de -30 dB do nível sustentado.
  constexpr std::size_t block = 512;
  constexpr double rate = 48000.0;
  hook_keys::NativeEngineRuntime runtime(rate, block);
  expect(runtime.loadPadBank(0, "assets/pads/pads-1.sf2"), "load the pad bank");
  std::array<float, block * 2> output{};
  const auto peakOver = [&](double seconds) {
    float peak = 0.0f;
    for (std::size_t i = 0; i < static_cast<std::size_t>(rate * seconds / block); ++i) {
      runtime.renderInterleaved(output.data(), block, 2);
      for (const auto sample : output) peak = std::max(peak, std::abs(sample));
      // O pad é lido em streaming: mantém o relógio do teste perto do tempo real.
      if (i % 16 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return peak;
  };
  expect(runtime.setPadNote(0, 60, true, 127), "start the pad");
  peakOver(4.0);
  const auto sustained = peakOver(0.5);
  expect(sustained > 0.0001f, "the pad is audible while held");
  expect(runtime.setPadNote(0, 60, false, 127), "release the pad");
  peakOver(2.5);
  const auto tail = peakOver(0.5);
  expect(tail > sustained * 0.0316f, "the released pad is still audible 3 s after the switch");
  peakOver(12.0);
  expect(peakOver(0.5) < sustained * 0.01f, "the released pad eventually fades out");
}

void testContinuousPadStreaming() {
  constexpr std::size_t block = 512;
  constexpr double sampleRate = 48000;
  for (const auto* path : {"assets/pads/pads-1.sf2", "assets/pads/pads-2.sf2"}) {
    hook_keys::TinySoundFontModule resident(sampleRate, block, 16), streamed(sampleRate, block, 16);
    expect(resident.loadFromFile(path), "load reference Pad samples");
    expect(streamed.loadStreamedPadBank(path), "prime streamed Pad attacks and loop boundaries");
    expect(streamed.sampleBytes() < 12 * 1024 * 1024, "Pad sample cache stays below 12 MiB per bank");
    std::cout << path << ": Pad PCM cache " << streamed.sampleBytes()
              << " bytes, resident bank " << resident.sampleBytes() << " bytes\n";
    for (auto* synth : {&resident, &streamed}) {
      synth->setReleaseOverride(5000.0f);
      synth->beginBlock();
      synth->noteOn(60, 127);
    }
    std::array<float, block> referenceL{}, referenceR{}, streamedL{}, streamedR{};
    float largestDifference = 0.0f;
    const auto releaseAfter = static_cast<std::size_t>(sampleRate * 59.0 / block);
    for (std::size_t i = 0; i < static_cast<std::size_t>(sampleRate * 65.0 / block); ++i) {
      if (i == releaseAfter) {
        for (auto* synth : {&resident, &streamed}) {
          synth->noteOff(60);
          synth->noteOn(71, 127);
        }
      }
      referenceL.fill(0.0f); referenceR.fill(0.0f); streamedL.fill(0.0f); streamedR.fill(0.0f);
      resident.renderAdd(referenceL.data(), referenceR.data(), block, 1.0f);
      streamed.renderAdd(streamedL.data(), streamedR.data(), block, 1.0f);
      for (std::size_t frame = 0; frame < block; ++frame) {
        largestDifference = std::max({largestDifference, std::abs(referenceL[frame] - streamedL[frame]),
            std::abs(referenceR[frame] - streamedR[frame])});
      }
      // Keep the accelerated test's clock within the I/O worker's scheduling window.
      if (i % 16 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    expect(largestDifference < 0.000001f, "streamed Pad matches resident PCM through the loop and crossfade");
    expect(streamed.sampleBytes() < 12 * 1024 * 1024, "a long-running pad cannot grow the PCM cache");
  }
}

void testNativeRuntimeOrganDrawbars() {
  hook_keys::NativeEngineRuntime runtime(48000.0, 128);
  for (std::size_t index = 0; index < 9; ++index) {
    const auto path = "assets/hook-b3/drawbar-" + std::to_string(index) + ".sf2";
    expect(runtime.loadOrganVoice(index, path.c_str()), "native runtime loads every Organ drawbar SF2");
    runtime.setOrganDrawbarPosition(index, index == 0 ? 8 : 0);
  }
  hook_keys::ModuleConfig config;
  config.midiInputSlot = hook_keys::kAllMidiInputs;
  expect(runtime.setModuleConfig(6, config), "native runtime enables the Organ module");
  expect(runtime.sendMidi(0, 0x90, 60, 127), "native runtime queues an Organ note");

  std::array<float, 4096> left{};
  std::array<float, 4096> right{};
  runtime.render(left.data(), right.data(), left.size());
  const auto energy = std::accumulate(left.begin(), left.end(), 0.0,
                                      [](double sum, float sample) { return sum + std::abs(sample); });
  expect(energy > 0.001, "a pulled Organ drawbar produces audio through module 7");

  // O envelope do B3 é fixo: um Release de 5 s salvo antes não muda a soltura.
  expect(runtime.setModuleEnvelope(6, 5000.0f, 0.0f, 0.0f, 5000.0f, 0.0f, -60.0f), "Organ accepts and ignores a saved envelope");
  expect(runtime.sendMidi(0, 0x90, 64, 127), "play the Organ with a saved envelope");
  runtime.render(left.data(), right.data(), left.size());
  const auto fixedEnergy = std::accumulate(left.begin(), left.end(), 0.0,
                                           [](double sum, float sample) { return sum + std::abs(sample); });
  expect(fixedEnergy > energy * 0.5, "a saved Organ Attack does not slow the note");
  expect(runtime.sendMidi(0, 0x80, 60, 0) && runtime.sendMidi(0, 0x80, 64, 0), "release the Organ keys");
  for (int block = 0; block < 3; ++block) runtime.render(left.data(), right.data(), left.size());
  const auto releasedEnergy = std::accumulate(left.begin(), left.end(), 0.0,
                                              [](double sum, float sample) { return sum + std::abs(sample); });
  expect(releasedEnergy < energy * 0.001, "a saved Organ Release does not stretch the note");
  expect(runtime.sendMidi(0, 0x90, 60, 127), "hold the Organ note again");
  runtime.render(left.data(), right.data(), left.size());

  hook_keys::ModuleEffectsConfig::TranceGateConfig pulse;
  pulse.enabled = true;
  pulse.steps = 0;
  pulse.length = 1;
  pulse.beatMultiplier = 0.0625f;
  pulse.depth = 1.0f;
  pulse.attackMs = 0.1f;
  pulse.releaseMs = 0.1f;
  expect(runtime.setTranceGate(6, pulse), "Pulse config reaches the Organ engine");
  expect(runtime.sendMidi(0, 0x90, 64, 127), "Organ Pulse receives a fresh note");
  std::array<float, 4096> gatedLeft{}, gatedRight{};
  runtime.render(gatedLeft.data(), gatedRight.data(), gatedLeft.size());
  const auto gatedTail = std::accumulate(gatedLeft.end() - 1024, gatedLeft.end(), 0.0,
      [](double sum, float sample) { return sum + std::abs(sample); });
  expect(gatedTail < energy * 0.001, "Pulse closes the audible Organ signal");
}

void testDryOrganPreservesItsSoundFontVoice() {
  constexpr std::size_t frames = 4096;
  constexpr std::size_t block = 256;
  const char* path = "assets/hook-b3/drawbar-0.sf2";

  hook_keys::OrganModule organ(48000.0, block);
  expect(organ.loadVoice(0, path), "dry Organ test loads its first drawbar");
  organ.setDrawbarPosition(0, 8);

  hook_keys::TinySoundFontModule reference(48000.0, block);
  expect(reference.loadFromFile(path), "dry Organ test loads the reference SF2 voice");
  reference.setNoVelocitySensitivity(true);
  reference.useEmbeddedVolumeEnvelope();

  organ.beginBlock();
  reference.beginBlock();
  organ.noteOn(60, 127);
  reference.noteOn(60, 127);
  std::array<std::vector<float>, 2> actual{
      std::vector<float>(frames), std::vector<float>(frames)};
  std::array<std::vector<float>, 2> expected{
      std::vector<float>(frames), std::vector<float>(frames)};
  for (std::size_t offset = 0; offset < frames; offset += block) {
    organ.beginBlock();
    reference.beginBlock();
    organ.renderAdd(actual[0].data() + offset, actual[1].data() + offset, block, 1.0f);
    reference.renderAdd(expected[0].data() + offset, expected[1].data() + offset, block, 1.0f);
  }
  // O B3 tem só o corte fixo de -8 dB dos drawbars por cima da voz do SF2.
  for (auto& lane : expected) for (auto& sample : lane) sample *= hook_keys::OrganModule::kDrawbarTrim;
  expect(actual == expected,
      "dry Organ adds no hidden click, envelope or first-note drawbar fade to the SF2 voice (only the fixed -8 dB trim)");
}

void testLateOrganDrawbarHonorsNoteOff() {
  for (bool released : {false, true}) {
    hook_keys::OrganModule organ(48000, 128);
    organ.setDrawbarPosition(0, 8);
    organ.noteOn(60, 90);
    if (released) organ.noteOff(60);
    expect(organ.loadVoice(0, "assets/hook-b3/drawbar-0.sf2"), "stage a late Organ drawbar");
    bool heard = false;
    for (int block = 0; block < 64; ++block) {
      organ.beginBlock();
      std::array<float, 128> left{}, right{};
      organ.renderAdd(left.data(), right.data(), left.size(), 1.0f);
      heard |= std::any_of(left.begin(), left.end(), [](float x) { return x != 0.0f; });
    }
    expect(heard != released, "only a still-held key sounds after the Organ drawbar arrives");
  }
}

void testOrganEnvelopeAndPermanentNoSens() {
  const auto render = [](float attackMs, std::uint8_t velocity) {
    hook_keys::OrganModule organ(48000.0, 256);
    expect(organ.loadVoice(0, "assets/hook-b3/drawbar-0.sf2"), "Organ envelope test loads a drawbar");
    organ.setDrawbarPosition(0, 8);
    organ.setNoVelocitySensitivity(false); // The Organ must ignore attempts to disable No Sens.
    organ.setVolumeEnvelope(attackMs, 15000.0f, 0.0f, 30.0f, 0.0f);
    organ.beginBlock();
    organ.noteOn(60, velocity);
    std::vector<float> left(4096), right(4096);
    for (std::size_t offset = 0; offset < left.size(); offset += 256) {
      organ.beginBlock();
      organ.renderAdd(left.data() + offset, right.data() + offset,
          std::min<std::size_t>(256, left.size() - offset), 1.0f);
    }
    return std::accumulate(left.begin(), left.end(), 0.0,
        [](double sum, float sample) { return sum + std::abs(sample); });
  };
  const auto immediateSoft = render(0.0f, 20);
  const auto immediateHard = render(0.0f, 127);
  const auto slowAttack = render(2000.0f, 127);
  expect(immediateSoft > immediateHard * 0.85 && immediateSoft < immediateHard * 1.15,
      "Organ keeps No Sens active internally at every key velocity");
  expect(slowAttack < immediateHard * 0.2,
      "Organ forwards its Attack envelope to every drawbar voice");
}

void testExternalMidiControllersDoNotOverrideSoundFontParameters() {
  for (bool compatibility : {false, true}) {
    hook_keys::NativeEngineRuntime actual(48000, 128), reference(48000, 128);
    hook_keys::ModuleConfig module;
    module.midiInputSlot = 0;
    for (auto* runtime : {&actual, &reference}) {
      runtime->setCompatibilityMode(compatibility);
      expect(runtime->loadSoundFont(0, "third_party/TinySoundFont/examples/florestan-subset.sf2"), "load SF2 for external CCs");
      expect(runtime->setModuleConfig(0, module), "configure SF2 for external CCs");
      expect(runtime->sendMidi(0, 0x90, 60, 110), "start reference note");
    }
    std::array<float, 128 * 2> audio{}, expected{};
    for (int controller = 0; controller < 128; ++controller) {
      if (controller == 1 || controller == 64) continue;
      for (int value : {0, 127}) {
        expect(actual.sendMidi(0, 0xb0, controller, value), "receive unmapped external CC");
        actual.renderInterleaved(audio.data(), 128, 2);
        reference.renderInterleaved(expected.data(), 128, 2);
        expect(audio == expected, "unmapped CC leaves both channels of a held note unchanged");
      }
    }
    for (auto* runtime : {&actual, &reference}) {
      expect(runtime->sendMidi(0, 0x90, 67, 110), "trigger a new note after the CC sweep");
    }
    actual.renderInterleaved(audio.data(), 128, 2);
    reference.renderInterleaved(expected.data(), 128, 2);
    expect(audio == expected, "unmapped CCs leave the next note unchanged too");
    expect(std::any_of(audio.begin(), audio.end(), [](float sample) { return std::abs(sample) > 0.00001f; }), "the reference timbre is audible");
  }
}

void testExternalWheelAndSustainWorkWithoutLearn() {
  auto render = [](bool compatibility, int controller, int value) {
    hook_keys::NativeEngineRuntime runtime(48000, 128);
    runtime.setCompatibilityMode(compatibility);
    expect(runtime.loadSoundFont(0, "third_party/TinySoundFont/examples/florestan-subset.sf2"), "load SF2 for wheel and pedal");
    hook_keys::ModuleConfig module;
    module.midiInputSlot = 0;
    expect(runtime.setModuleConfig(0, module), "route physical MIDI to module");
    expect(runtime.setModuleModulationMode(0, 1, 6.0f), "assign the wheel to pitch modulation");
    expect(runtime.setModuleEnvelope(0, 0, 1000, 1000, 8), "use a short key release for the pedal test");
    expect(runtime.sendMidi(0, 0xb0, controller, value), "send physical controller");
    expect(runtime.sendMidi(0, 0x90, 60, 110), "press key");
    std::vector<float> stereo(8192 * 2);
    runtime.renderInterleaved(stereo.data(), 4096, 2);
    expect(runtime.sendMidi(0, 0x80, 60, 0), "release key");
    runtime.renderInterleaved(stereo.data() + 4096 * 2, 4096, 2);
    return stereo;
  };
  for (bool compatibility : {false, true}) {
    const auto wheelOff = render(compatibility, 1, 0), wheelOn = render(compatibility, 1, 127);
    expect(!std::equal(wheelOff.begin(), wheelOff.begin() + 4096 * 2, wheelOn.begin()),
        "CC1 changes the sound while the key is held without a Learn mapping");
    const auto pedalUp = render(compatibility, 64, 0), pedalDown = render(compatibility, 64, 127);
    expect(std::equal(pedalUp.begin(), pedalUp.begin() + 4096 * 2, pedalDown.begin()) &&
           !std::equal(pedalUp.begin() + 4096 * 2, pedalUp.end(), pedalDown.begin() + 4096 * 2),
        "CC64 sustains the released note without changing the key attack or requiring Learn");
  }
}

void testSharedSoundFontEnvelopeIsolation() {
  hook_keys::TinySoundFontModule slow(48000, 128), fast(48000, 128), reference(48000, 128);
  const char* path = "third_party/TinySoundFont/examples/florestan-subset.sf2";
  expect(slow.loadFromFile(path) && fast.copySoundFontFrom(slow) && reference.loadFromFile(path), "copy sample data across independent envelopes");
  slow.setVolumeEnvelope(500, 15000, 25000, 400);
  reference.setVolumeEnvelope(500, 15000, 25000, 400);
  fast.setVolumeEnvelope(0, 10, 10, 10);
  slow.beginBlock();
  reference.beginBlock();
  fast.beginBlock(); // must not change slow's parameters for FUTURE note-ons
  slow.noteOn(60, 127);
  reference.noteOn(60, 127);
  std::array<float, 1024> left{}, right{}, expectedLeft{}, expectedRight{};
  slow.renderAdd(left.data(), right.data(), left.size(), 1);
  reference.renderAdd(expectedLeft.data(), expectedRight.data(), left.size(), 1);
  expect(left == expectedLeft && right == expectedRight, "shared samples never share mutable Attack/Hold/Decay/Release parameters");
}

void testIndependentPresetTails() {
  hook_keys::NativeEngineRuntime actual(48000.0, 128);
  hook_keys::NativeEngineRuntime previous(48000.0, 128);
  hook_keys::NativeEngineRuntime current(48000.0, 128);
  hook_keys::ModuleConfig oldModule;
  oldModule.midiInputSlot = 0;
  oldModule.gainLinear = 0.5f;
  oldModule.outputChannelStart = 0;
  hook_keys::ModuleEffectsConfig oldEffects;
  oldEffects.delay.enabled = true;
  oldEffects.delay.mix = 0.25f;
  oldEffects.delay.delayMs = 45.0f;
  oldEffects.reverb.enabled = true;
  oldEffects.reverb.mix = 0.15f;
  hook_keys::CatSynthSettings oldSynth;
  oldSynth.patch[hook_keys::CatSynth::mono] = 0;
  oldSynth.patch[hook_keys::CatSynth::wave1] = 0;
  oldSynth.patch[hook_keys::CatSynth::level2] = 0;
  oldSynth.patch[hook_keys::CatSynth::level3] = 0;
  oldSynth.patch[hook_keys::CatSynth::glide] = 0;
  oldSynth.patch[hook_keys::CatSynth::envelopeAmount] = 0;
  oldSynth.patch[hook_keys::CatSynth::release] = 0.35f;
  for (auto* runtime : {&actual, &previous}) {
    expect(runtime->loadSoundFont(0, "third_party/TinySoundFont/examples/florestan-subset.sf2"), "preset test loads shared SF2");
    expect(runtime->setModuleConfig(0, oldModule), "old SF2 config");
    expect(runtime->setModuleConfig(7, oldModule), "old synth config");
    expect(runtime->setModuleEffects(0, oldEffects), "old effects config");
    expect(runtime->setModuleEffects(7, oldEffects), "old synth effects config");
    expect(runtime->setSynthConfig(oldSynth), "old oscillator config");
    expect(runtime->setModuleEnvelope(0, 0, 15000, 25000, 350), "old envelope config");
    expect(runtime->sendMidi(0, 0xb0, 64, 127), "old pedal held");
    expect(runtime->sendMidi(0, 0x90, 60, 100), "old note on");
  }
  std::array<float, 128 * 4> actualAudio{}, previousAudio{}, currentAudio{};
  auto compare = [&](bool renderCurrent = true) {
    actual.renderInterleaved(actualAudio.data(), 128, 4);
    previous.renderInterleaved(previousAudio.data(), 128, 4);
    if (renderCurrent) current.renderInterleaved(currentAudio.data(), 128, 4);
    else currentAudio.fill(0.0f);
    for (std::size_t sample = 0; sample < actualAudio.size(); ++sample) {
      expect(std::abs(actualAudio[sample] - previousAudio[sample] - currentAudio[sample]) < 0.00001f,
          "preset transition preserves original SF2/synth voices, effects, gain and output route sample-for-sample");
    }
  };
  // A referência nova só começa a soar depois de configurada, como a camada nova do transition.
  for (int block = 0; block < 16; ++block) compare(false);
  expect(actual.beginPresetTransition(), "prepare independent preset without panic/restart");
  hook_keys::ModuleConfig newModule;
  newModule.midiInputSlot = 1;
  newModule.outputChannelStart = 2;
  newModule.octaveShift = 1;
  newModule.sustainInputEnabled = false;
  newModule.gainLinear = 0.2f;
  hook_keys::CatSynthSettings newSynth = oldSynth;
  newSynth.patch[hook_keys::CatSynth::wave1] = 2;
  newSynth.patch[hook_keys::CatSynth::level2] = 1;
  newSynth.patch[hook_keys::CatSynth::level2] = 0.3f;
  newSynth.patch[hook_keys::CatSynth::attack] = 0.015f;
  newSynth.patch[hook_keys::CatSynth::cutoff] = 350;
  newSynth.patch[hook_keys::CatSynth::release] = 0.012f;
  // Current reference starts with the same samples but entirely separate
  // voices. Actual transition cloned the bank without rereading the SF2.
  expect(current.loadSoundFont(0, "third_party/TinySoundFont/examples/florestan-subset.sf2"), "new reference loads same SF2");
  for (auto* runtime : {&actual, &current}) {
    expect(runtime->setModuleConfig(0, newModule), "new SF2 config");
    expect(runtime->setModuleConfig(7, newModule), "new synth config");
    expect(runtime->setSynthConfig(newSynth), "new oscillators do not mutate old voices");
    expect(runtime->setModuleEnvelope(0, 25, 100, 150, 12), "new envelopes do not mutate old voices");
  }
  compare(false); // both fresh layers stay unrendered until their settings are committed
  expect(actual.commitPresetTransition(), "atomically activate a fully configured preset");
  for (auto* runtime : {&actual, &current}) expect(runtime->sendMidi(1, 0x90, 67, 90), "new notes use new layer only");
  for (int block = 0; block < 16; ++block) compare();
  for (auto* runtime : {&actual, &previous}) expect(runtime->sendMidi(0, 0x80, 60, 0), "release old key by its original route");
  for (int block = 0; block < 16; ++block) compare();
  expect(std::any_of(previousAudio.begin(), previousAudio.end(), [](float sample) { return std::abs(sample) > 0.00001f; }),
      "old sustain remains held even when the new preset disables sustain");
  expect(actual.setModuleGainDb(0, -30), "mapped fader changes only new SF2 layer");
  expect(current.setModuleGainDb(0, -30), "new reference fader");
  for (int block = 0; block < 8; ++block) compare();
  for (auto* runtime : {&actual, &previous}) expect(runtime->sendMidi(0, 0xb0, 64, 0), "pedal up releases original preset");
  for (auto* runtime : {&actual, &current}) expect(runtime->sendMidi(1, 0x80, 67, 0), "new note releases independently");
  for (int block = 0; block < 1700; ++block) compare();
  actual.collectRetiredSoundFonts();

  // Repeated silent switches recycle layers rather than retaining every
  // preset forever or cutting held voices when the bounded capacity fills.
  hook_keys::NativeEngineRuntime idle(8000.0, 128);
  std::array<float, 128 * 2> silence{};
  for (int preset = 0; preset < 40; ++preset) {
    expect(idle.beginPresetTransition(), "silent layers are reclaimed for subsequent preset switches");
    expect(idle.commitPresetTransition(), "activate prepared idle layer");
    for (int block = 0; block < 128; ++block) idle.renderInterleaved(silence.data(), 128, 2);
    idle.collectRetiredSoundFonts();
  }
}

void testCancelledNativePresetLeavesCurrentAudioUntouched() {
  hook_keys::NativeEngineRuntime actual(48000, 128), reference(48000, 128);
  hook_keys::ModuleConfig config;
  config.gainLinear = 0.15f;
  hook_keys::CatSynthSettings synth;
  synth.patch[hook_keys::CatSynth::wave1] = 0;
  synth.patch[hook_keys::CatSynth::level2] = synth.patch[hook_keys::CatSynth::level3] = 0;
  synth.patch[hook_keys::CatSynth::mono] = 0;
  for (auto* runtime : {&actual, &reference}) {
    expect(runtime->setModuleConfig(7, config), "enable test synth");
    expect(runtime->setSynthConfig(synth), "configure test synth");
    expect(runtime->sendMidi(0, 0xb0, 64, 127), "hold pedal before native preset");
    expect(runtime->sendMidi(0, 0x90, 60, 100), "hold note before native preset");
  }
  std::array<float, 256> a{}, b{};
  const auto compare = [&] {
    actual.renderInterleaved(a.data(), 128, 2);
    reference.renderInterleaved(b.data(), 128, 2);
    for (std::size_t i = 0; i < a.size(); ++i)
      expect(std::abs(a[i] - b[i]) < 0.000001f, "cancel leaves sounding voices and controls unchanged");
  };
  compare();
  for (int attempt = 0; attempt < 20; ++attempt) {
    expect(actual.beginPresetTransition(true, attempt % 2 == 0), "cancelled layers do not consume the preset limit, including deferred effects");
    expect(actual.setModuleEnabledMask(0), "stage disabled modules");
    expect(actual.setModuleEnvelope(7, 1000, 0, 1000, 1000), "stage native synth envelope");
    expect(!actual.loadSoundFont(0, "missing-native-preset.sf2"), "invalid SF2 rejects staged preset");
    compare();
    actual.cancelPresetTransition();
    compare();
  }
  for (auto* runtime : {&actual, &reference}) {
    expect(runtime->setModuleGainDb(7, -20), "controls return to the live layer after cancel");
    expect(runtime->sendMidi(0, 0x80, 60, 0), "release held key");
    expect(runtime->sendMidi(0, 0xb0, 64, 0), "release original sustain");
  }
  for (int i = 0; i < 20; ++i) compare();
  actual.cancelPresetTransition(); // no pending layer is a safe no-op
  compare();
}


void testSoundFontReplacementKeepsWaveformContinuous() {
  constexpr std::size_t frames = 64;
  const char* oldFont = "assets/hook-b3/drawbar-2.sf2";
  const char* newFont = "assets/hook-b3/drawbar-0.sf2";
  hook_keys::TinySoundFontModule actual(48000, frames), reference(48000, frames);
  for (auto* module : {&actual, &reference}) {
    expect(module->loadFromFile(oldFont), "load starting sample bank");
    module->beginBlock();
    module->noteOn(60, 120);
  }
  std::array<float, frames> left{}, right{}, refLeft{}, refRight{};
  for (int block = 0; block < 32; ++block) {
    left.fill(0); right.fill(0); refLeft.fill(0); refRight.fill(0);
    actual.renderAdd(left.data(), right.data(), frames, 1);
    reference.renderAdd(refLeft.data(), refRight.data(), frames, 1);
    if (block >= 8 && std::abs(left.back()) > 0.02f) break;
  }
  expect(std::abs(left.back()) > 0.02f, "pick a nonzero waveform boundary");
  expect(actual.loadFromFile(newFont), "stage a different bank during the note");
  actual.beginBlock();
  left.fill(0); right.fill(0); refLeft.fill(0); refRight.fill(0);
  actual.renderAdd(left.data(), right.data(), frames, 1);
  reference.renderAdd(refLeft.data(), refRight.data(), frames, 1);
  expect(std::abs(left.front() - refLeft.front()) < 0.00001f &&
         std::abs(right.front() - refRight.front()) < 0.00001f,
      "the first sample of a replacement matches uninterrupted playback");
  for (int block = 0; block < 8; ++block) {
    actual.beginBlock();
    left.fill(0); right.fill(0);
    actual.renderAdd(left.data(), right.data(), frames, 1);
  }
  expect(!actual.hasActiveVoices() && left.back() == 0, "replacement releases the outgoing waveform promptly");
  actual.noteOn(64, 110);
  for (int block = 0; block < 8; ++block) {
    left.fill(0); right.fill(0);
    actual.renderAdd(left.data(), right.data(), frames, 1);
  }
  expect(std::any_of(left.begin(), left.end(), [](float sample) { return std::abs(sample) > 0.001f; }),
      "the new bank accepts fresh notes");
}

void testPresetTransitionKeepsSharedOrganOutputContinuous() {
  constexpr std::size_t frames = 64;
  hook_keys::NativeEngineRuntime runtime(48000, frames);
  expect(runtime.loadOrganVoice(0, "assets/hook-b3/drawbar-0.sf2"), "load Organ for preset transition");
  for (std::size_t i = 0; i < 9; ++i) runtime.setOrganDrawbarPosition(i, i == 0 ? 8 : 0);
  hook_keys::ModuleConfig config;
  config.gainLinear = 1;
  expect(runtime.setModuleConfig(6, config), "enable outgoing Organ");
  expect(runtime.sendMidi(0, 0x90, 60, 120), "hold an Organ note during preset switch");
  std::array<float, frames * 4> audio{};
  float previous = 0;
  for (int block = 0; block < 64; ++block) {
    runtime.renderInterleaved(audio.data(), frames, 4);
    previous = audio[(frames - 1) * 4];
    if (block >= 8 && std::abs(previous) > 0.02f) break;
  }
  expect(std::abs(previous) > 0.02f, "test crosses a nonzero Organ waveform");
  expect(runtime.beginPresetTransition(true, true), "stage Apple preset handoff");
  config.outputChannelStart = 2;
  expect(runtime.setModuleConfig(6, config), "change the shared Organ output route");
  expect(runtime.commitPresetTransition(), "commit new Organ route during the held note");
  runtime.renderInterleaved(audio.data(), frames, 4);
  expect(std::abs(audio.front() - previous) < 0.00001f && std::abs(audio[2]) < 0.00001f,
      "preset handoff starts from the previous Organ sample on its original output");
  for (int block = 0; block < 8; ++block) runtime.renderInterleaved(audio.data(), frames, 4);
  bool newOutput = false;
  for (std::size_t frame = 0; frame < frames; ++frame) {
    expect(audio[frame * 4] == 0, "old Organ output retires after the handoff");
    newOutput |= std::abs(audio[frame * 4 + 2]) > 0.0001f;
  }
  expect(newOutput, "held Organ note continues on the new route");
}

void testProgressiveBankPlayback() {
  using hook_keys::TinySoundFontModule;
  const char* path = "assets/hook-b3/drawbar-2.sf2";
  TinySoundFontModule bank(48000, 128), live(48000,128), reference(48000,128);
  expect(bank.prepareBankSource(path), "partial bank reads a real packaged instrument");
  const auto standby = bank.sampleBytes();
  expect(standby > 0 && standby < 2 * 1024 * 1024, "standby PCM is bounded");
  auto pages = live.playBankSource(bank);
  expect(pages && live.sampleBytes() == standby, "selection initially borrows only standby PCM");
  while (pages->fillStep()) {}
  expect(reference.loadFromFile(path), "open reference with the complete decoder");
  expect(bank.sampleBytes() == standby && live.sampleBytes() >= reference.sampleBytes(),
      "completing live instrument does not grow standby source");
  live.beginBlock(); reference.beginBlock();
  live.noteOn(60, 110); reference.noteOn(60, 110);
  bool audible = false;
  for (int i = 0; i < 800; ++i) {
    std::array<float,128> a{}, b{}, c{}, d{};
    live.renderAdd(a.data(), b.data(), 128, 1);
    reference.renderAdd(c.data(), d.data(), 128, 1);
    expect(a == c && b == d, "paged playback matches full SF2 including loops and page boundaries");
    audible |= std::any_of(a.begin(), a.end(), [](float x) { return x != 0; });
  }
  expect(audible, "reference comparison includes sounding PCM");
  std::cout << "Standby PCM " << standby << " bytes, full instrument " << reference.sampleBytes() << " bytes\n";

  TinySoundFontModule cold(48000,128), late(48000,128);
  expect(cold.prepareBankSource(path, false), "stage metadata without PCM");
  for (bool release : {true,false}) {
    auto fill = late.playBankSource(cold);
    late.beginBlock(); late.noteOn(60, 110);
    std::array<float,128> l{}, r{};
    late.renderAdd(l.data(), r.data(), 128, 1);
    expect(std::all_of(l.begin(), l.end(), [](float x){ return x == 0; }), "unavailable attack stays silent");
    if (release) late.noteOff(60);
    while (fill->fillStep()) {}
    bool heard = false;
    for (int i = 0; i < 32; ++i) {
      l.fill(0); r.fill(0); late.renderAdd(l.data(),r.data(),128,1);
      heard |= std::any_of(l.begin(), l.end(), [](float x){ return x != 0; });
    }
    expect(heard == !release, "only keys still held sound when their PCM becomes ready");
  }
}

void testStandbyCoversAllPlayableKeys() {
  using hook_keys::TinySoundFontModule;
  bool heardBelowC1 = false, heardAboveC5 = false;
  for (const auto* path : {"assets/hook-b3/drawbar-2.sf2",
                           "third_party/TinySoundFont/examples/florestan-subset.sf2"}) {
    TinySoundFontModule bank(48000, 128), full(48000, 128);
    expect(bank.prepareBankSource(path), "prepare the attack of every sample zone");
    expect(full.loadFromFile(path), "load complete reference for all notes");
    for (int key = 0; key < 128; ++key) {
      for (int velocity : {25, 64, 110, 127}) {
        TinySoundFontModule active(48000, 128), reference(48000, 128);
        expect(active.playBankSource(bank) && reference.copySoundFontFrom(full), "activate both instruments");
        active.beginBlock();
        reference.beginBlock();
        active.noteOn(key, velocity);
        reference.noteOn(key, velocity);
        bool heard = false;
        for (int block = 0; block < 8; ++block) {
          std::array<float, 128> left{}, right{}, refLeft{}, refRight{};
          active.renderAdd(left.data(), right.data(), 128, 1);
          reference.renderAdd(refLeft.data(), refRight.data(), 128, 1);
          expect(left == refLeft && right == refRight, "each note attack matches full PCM before the worker fills");
          heard |= std::any_of(left.begin(), left.end(), [](float x) { return x != 0; });
        }
        if (heard && key < 36) heardBelowC1 = true;
        if (heard && key > 84) heardAboveC5 = true;
      }
    }
  }
  expect(heardBelowC1 && heardAboveC5, "SF2 notes outside the old standby range start immediately");
}

void testPresetSoundFontWarmupIsBoundedAndReused() {
  namespace fs = std::filesystem;
  const auto root = fs::temp_directory_path() / ("bronze-warm-" +
      std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  fs::create_directory(root);
  const auto a = root / "a.sf2", b = root / "b.sf2", c = root / "c.sf2";
  const auto fixture = fs::path("third_party/TinySoundFont/examples/florestan-subset.sf2");
  for (const auto& path : {a, b, c}) fs::copy_file(fixture, path);
  hook_keys::NativeEngineRuntime runtime(48000, 128);
  const auto budget = static_cast<std::size_t>(fs::file_size(fixture)) * 2;
  expect(!runtime.preloadSoundFont(a.string().c_str()), "warm-up requires seamless mode");
  runtime.setSeamlessPresetSwitching(true, budget);
  expect(runtime.preloadSoundFont(a.string().c_str()), "prepare first preset before touch");
  expect(runtime.preloadSoundFont(b.string().c_str()), "prepare second preset within the shared sample budget");
  expect(runtime.preloadSoundFont(c.string().c_str()), "three partial timbres fit the budget of two full SF2s");
  std::array<float, 256> silence{};
  runtime.renderInterleaved(silence.data(), 128, 2);
  expect(std::all_of(silence.begin(), silence.end(), [](float v) { return v == 0; }), "warm-up does not activate any module");
  fs::remove(a); fs::remove(b);
  for (int preset = 0; preset < 6; ++preset) {
    expect(runtime.beginPresetTransition(true, true), "stage warmed preset");
    const auto path = preset % 2 == 0 ? a : b;
    expect(runtime.loadSoundFont(0, path.string().c_str()), "repeated preset switches reuse samples without reopening deleted files");
    expect(runtime.commitPresetTransition(), "activate warmed preset");
    for (int block = 0; block < 128; ++block) runtime.renderInterleaved(silence.data(), 128, 2);
    runtime.collectRetiredSoundFonts();
  }
  runtime.setSeamlessPresetSwitching(false);
  expect(!runtime.loadSoundFont(0, a.string().c_str()), "disabling seamless releases retained cache");
  fs::remove_all(root);
}

void testDeferredNativePresetEffectsMatchPreparedTransition() {
  hook_keys::NativeEngineRuntime actual(48000, 128), reference(48000, 128);
  std::array<float, 256> a{}, b{};
  const auto compare = [&] {
    actual.renderInterleaved(a.data(), 128, 2);
    reference.renderInterleaved(b.data(), 128, 2);
    for (std::size_t i = 0; i < a.size(); ++i)
      expect(std::abs(a[i] - b[i]) < 0.000001f,
          "deferred preparation preserves old voices and new reverb/delay sample-for-sample");
  };
  for (int preset = 0; preset < 3; ++preset) {
    if (preset > 0) {
      expect(actual.beginPresetTransition(true, true), "defer outgoing preset effects");
      expect(reference.beginPresetTransition(true), "prepare outgoing preset effects as reference");
    }
    for (auto* runtime : {&actual, &reference}) {
      hook_keys::ModuleConfig module;
      module.gainLinear = 0.1f;
      expect(runtime->setModulePerformance(7, module), "configure target synth route");
      hook_keys::CatSynthSettings synth;
      synth.patch[hook_keys::CatSynth::wave1] = 0;
      synth.patch[hook_keys::CatSynth::level2] = synth.patch[hook_keys::CatSynth::level3] = 0;
      synth.patch[hook_keys::CatSynth::release] = 0.4f;
      expect(runtime->setSynthConfig(synth), "configure target synth");
      expect(runtime->setModuleReverb(7, preset != 1, preset == 2 ? 3 : 2, 0.4f, preset == 2 ? 0.4f : 1.0f),
          "prepare only the target reverb, including bypass and a different tail");
      hook_keys::DelayConfig delay;
      delay.enabled = preset != 1;
      delay.sync = false;
      delay.delayMs = 20;
      delay.mix = 0.4f;
      expect(runtime->setModuleDelay(7, delay), "prepare target delay");
    }
    if (preset > 0) {
      compare(); // preparing the next layer must not alter the audible old one
      expect(actual.commitPresetTransition(), "commit deferred snapshot");
      expect(reference.commitPresetTransition(), "commit reference snapshot");
    }
    for (auto* runtime : {&actual, &reference})
      expect(runtime->sendMidi(0, 0x90, static_cast<std::uint8_t>(60 + preset), 100), "play target preset");
    for (int block = 0; block < 100; ++block) compare();
    for (auto* runtime : {&actual, &reference})
      expect(runtime->sendMidi(0, 0x80, static_cast<std::uint8_t>(60 + preset), 0), "release target preset");
  }
}

// Collects the frame index of every metronome attack, rendering the runtime in
// blocks of `blockFrames` so the caller can compare different callback sizes.
// A click is an oscillator, so its samples cross zero constantly: a new onset
// only counts after a silent gap longer than any of those crossings.
std::vector<std::size_t> metronomeOnsets(
    hook_keys::NativeEngineRuntime& runtime, std::size_t totalFrames, std::size_t blockFrames) {
  constexpr std::size_t silenceGapFrames = 480; // 10 ms at 48 kHz.
  std::vector<float> left(blockFrames, 0.0f);
  std::vector<float> right(blockFrames, 0.0f);
  std::vector<std::size_t> onsets;
  std::size_t silentFrames = silenceGapFrames;
  for (std::size_t offset = 0; offset < totalFrames; offset += blockFrames) {
    // The last block is clamped so every block size covers the same span.
    const auto rendered = std::min(blockFrames, totalFrames - offset);
    std::fill(left.begin(), left.end(), 0.0f);
    std::fill(right.begin(), right.end(), 0.0f);
    runtime.render(left.data(), right.data(), rendered);
    for (std::size_t frame = 0; frame < rendered; ++frame) {
      if (std::abs(left[frame]) <= 0.0005f) {
        ++silentFrames;
        continue;
      }
      if (silentFrames >= silenceGapFrames) onsets.push_back(offset + frame);
      silentFrames = 0;
    }
  }
  return onsets;
}

void testMetronomeRunsOnTheAudioCallback() {
  constexpr double sampleRate = 48000.0;
  constexpr std::size_t totalFrames = 48000 * 2;

  hook_keys::NativeEngineRuntime idle(sampleRate, 512);
  expect(metronomeOnsets(idle, 4096, 512).empty(), "a disabled metronome stays silent");

  hook_keys::NativeEngineRuntime small(sampleRate, 512);
  hook_keys::NativeEngineRuntime large(sampleRate, 2048);
  small.setMetronome(true, 120.0f, 1.0f, 1, false, false, 4, 4);
  large.setMetronome(true, 120.0f, 1.0f, 1, false, false, 4, 4);

  const auto smallOnsets = metronomeOnsets(small, totalFrames, 64);
  const auto largeOnsets = metronomeOnsets(large, totalFrames, 2048);
  expect(smallOnsets.size() == 4, "120 BPM produces four clicks in two seconds");
  expect(smallOnsets == largeOnsets, "click timing ignores the render block size");
  for (std::size_t index = 1; index < smallOnsets.size(); ++index) {
    const auto interval = smallOnsets[index] - smallOnsets[index - 1];
    expect(interval == static_cast<std::size_t>(sampleRate * 0.5),
           "clicks keep an exact beat interval");
  }

  hook_keys::NativeEngineRuntime doubled(sampleRate, 512);
  doubled.setMetronome(true, 120.0f, 1.0f, 1, false, true, 4, 4);
  expect(metronomeOnsets(doubled, totalFrames, 256).size() == 8,
         "double time doubles the click rate");

  hook_keys::NativeEngineRuntime quiet(sampleRate, 512);
  quiet.setMetronome(true, 120.0f, 0.0f, 1, false, false, 4, 4);
  expect(metronomeOnsets(quiet, totalFrames, 256).empty(), "zero volume silences the click");

  hook_keys::NativeEngineRuntime sampled(sampleRate, 512);
  sampled.setMetronome(true, 120.0f, 1.0f, 4, false, false, 4, 4);
  expect(!metronomeOnsets(sampled, 16384, 256).empty(),
         "Click 4 plays the embedded WAV sample");

  hook_keys::NativeEngineRuntime sampledFive(sampleRate, 512);
  sampledFive.setMetronome(true, 120.0f, 1.0f, 5, false, false, 4, 4);
  expect(!metronomeOnsets(sampledFive, 16384, 256).empty(),
         "Click 5 plays the embedded MP3 converted to native PCM");

  hook_keys::NativeEngineRuntime restarted(sampleRate, 512);
  restarted.setMetronome(true, 120.0f, 1.0f, 1, false, false, 4, 4);
  (void)metronomeOnsets(restarted, 12000, 256);
  restarted.setMetronome(true, 120.0f, 1.0f, 1, false, false, 4, 4, true);
  const auto restartedOnsets = metronomeOnsets(restarted, 4096, 256);
  expect(restartedOnsets.size() == 1 && restartedOnsets.front() < 16,
         "an explicit metronome restart begins a new beat at the next audio block");
}

void testMetronomeOutputRoute() {
  static constexpr std::size_t channels = 4;
  static constexpr std::size_t frames = 4096;
  const auto energyPerChannel = [](hook_keys::NativeEngineRuntime& runtime) {
    std::vector<float> audio(frames * channels, 0.0f);
    runtime.renderInterleaved(audio.data(), frames, channels);
    std::array<double, channels> energy{};
    for (std::size_t frame = 0; frame < frames; ++frame) {
      for (std::size_t channel = 0; channel < channels; ++channel) {
        energy[channel] += std::abs(audio[frame * channels + channel]);
      }
    }
    return energy;
  };

  hook_keys::NativeEngineRuntime main(48000.0, 512);
  main.setMetronome(true, 120.0f, 1.0f, 1, false, false, 4, 4);
  const auto mainEnergy = energyPerChannel(main);
  expect(mainEnergy[0] > 0.0 && mainEnergy[1] > 0.0, "the default metronome route plays on outputs 1+2");
  expect(mainEnergy[2] == 0.0 && mainEnergy[3] == 0.0, "the default metronome route leaves outputs 3+4 silent");
  const auto clickPeaks = main.consumeMetronomePeaks();
  expect(clickPeaks[0] > 0.0f && clickPeaks[1] > 0.0f,
      "Click meter reads both post-volume metronome channels");

  hook_keys::NativeEngineRuntime cue(48000.0, 512);
  cue.setMetronome(true, 120.0f, 1.0f, 1, false, false, 4, 4);
  cue.setMetronomeOutput(2, 2);
  const auto cueEnergy = energyPerChannel(cue);
  expect(cueEnergy[0] == 0.0 && cueEnergy[1] == 0.0, "a 3+4 metronome route leaves outputs 1+2 silent");
  expect(cueEnergy[2] > 0.0 && cueEnergy[3] > 0.0, "a 3+4 metronome route plays on outputs 3+4");

  hook_keys::NativeEngineRuntime mono(48000.0, 512);
  mono.setMetronome(true, 120.0f, 1.0f, 1, false, false, 4, 4);
  mono.setMetronomeOutput(3, 1);
  const auto monoEnergy = energyPerChannel(mono);
  expect(monoEnergy[3] > 0.0 && monoEnergy[0] == 0.0 && monoEnergy[1] == 0.0 && monoEnergy[2] == 0.0,
         "a mono metronome route plays only on its output");

  hook_keys::NativeEngineRuntime missing(48000.0, 512);
  missing.setMetronome(true, 120.0f, 1.0f, 1, false, false, 4, 4);
  missing.setMetronomeOutput(8, 2);
  const auto missingEnergy = energyPerChannel(missing);
  expect(missingEnergy[0] > 0.0 && missingEnergy[1] > 0.0,
         "a route beyond the interface falls back to outputs 1+2");
}

class ConstantTrackDecoder final : public hook_keys::TrackDecoder {
public:
  ConstantTrackDecoder(std::uint64_t frames, float left, float right) noexcept
      : frames_(frames), left_(left), right_(right) {}
  [[nodiscard]] std::uint64_t frameCount() const noexcept override { return frames_; }
  [[nodiscard]] bool seek(std::uint64_t frame) noexcept override {
    position_ = std::min(frame, frames_);
    return true;
  }
  [[nodiscard]] std::size_t read(float* stereo, std::size_t frames) noexcept override {
    const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(frames, frames_ - position_));
    for (std::size_t frame = 0; frame < count; ++frame) {
      stereo[frame * 2] = left_;
      stereo[frame * 2 + 1] = right_;
    }
    position_ += count;
    return count;
  }

private:
  std::uint64_t frames_;
  std::uint64_t position_ = 0;
  float left_;
  float right_;
};

// Renderiza até a condição valer: a thread de leitura enche a fila por conta própria.
template <typename Condition>
bool renderTracksUntil(hook_keys::TrackPlayer& player, std::vector<float>& audio, std::size_t channels,
                       Condition condition, int maximumBlocks = 400) {
  static constexpr std::size_t frames = 256;
  for (int block = 0; block < maximumBlocks; ++block) {
    audio.assign(frames * channels, 0.0f);
    player.render(audio.data(), frames, channels);
    if (condition()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  return false;
}

void testTrackPlayerPlaysRoutesLoopsAndEnds() {
  static constexpr std::size_t channels = 4;
  std::vector<float> audio;
  const auto channelEnergy = [&](std::size_t channel) {
    double energy = 0.0;
    for (std::size_t frame = 0; frame < audio.size() / channels; ++frame) energy += std::abs(audio[frame * channels + channel]);
    return energy;
  };

  auto player = std::make_unique<hook_keys::TrackPlayer>(48000.0);
  expect(player->load(7, std::make_unique<ConstantTrackDecoder>(48000, 0.5f, -0.25f)), "load a track");
  expect(player->frameCount(7) == 48000, "the track reports its length");
  expect(player->status().activeId == 0, "loading does not start playback");
  expect(player->play(7), "play the loaded track");
  expect(renderTracksUntil(*player, audio, channels, [&] { return channelEnergy(0) > 0.0; }),
         "the track reaches the default output 1+2");
  expect(channelEnergy(1) > 0.0 && channelEnergy(2) == 0.0 && channelEnergy(3) == 0.0,
         "the default track route stays on outputs 1+2");
  expect(renderTracksUntil(*player, audio, channels, [&] { return audio[0] > 0.49f; }),
         "the start fade reaches full level");
  expect(std::abs(audio[1] + 0.25f) < 0.01f, "the right channel keeps its own samples");
  expect(player->status().playing && player->status().positionFrames > 0, "playback advances the position");

  player->setRightChannelOnly(true);
  expect(renderTracksUntil(*player, audio, channels, [&] { return audio[0] < -0.24f; }),
         "click off replaces left with right without stopping playback");
  expect(std::abs(audio[0] - audio[1]) < 0.0001f && player->status().playing,
         "click off sends R to both sides, without summing L or doubling volume");
  player->setRightChannelOnly(false);
  expect(renderTracksUntil(*player, audio, channels, [&] { return audio[0] > 0.49f; }),
         "click on restores the original stereo signal live");
  expect(std::abs(audio[1] + 0.25f) < 0.01f, "right remains untouched after routing changes");

  player->setOutput(2, 2);
  renderTracksUntil(*player, audio, channels, [] { return true; });
  expect(channelEnergy(0) == 0.0 && channelEnergy(1) == 0.0 && channelEnergy(2) > 0.0 && channelEnergy(3) > 0.0,
         "a 3+4 track route moves the music to outputs 3+4");
  player->setOutput(3, 1);
  renderTracksUntil(*player, audio, channels, [] { return true; });
  expect(std::abs(audio[3] - 0.125f) < 0.01f && channelEnergy(2) == 0.0,
         "a mono track route mixes both channels into its output");
  player->setOutput(0, 2);

  player->setGainDb(0.0f, false);
  expect(renderTracksUntil(*player, audio, channels, [&] { return channelEnergy(0) == 0.0; }),
         "the Music power button silences the track");
  player->setGainDb(-6.0f, true);
  expect(renderTracksUntil(*player, audio, channels, [&] { return std::abs(audio[0] - 0.25f) < 0.01f; }),
         "the Music fader scales the track");
  player->setGainDb(0.0f, true);

  expect(renderTracksUntil(*player, audio, channels, [&] { return player->status().ended; }),
         "a track without loop ends");
  expect(!player->status().playing && player->status().positionFrames == 48000, "an ended track sits at its end");

  player->setLoop(7, true);
  expect(player->play(7), "play again after the end");
  expect(player->status().positionFrames == 0, "playing after the end restarts from the beginning");
  bool wrapped = false;
  std::uint64_t previous = 0;
  renderTracksUntil(*player, audio, channels, [&] {
    const auto position = player->status().positionFrames;
    if (position < previous) wrapped = true;
    previous = position;
    return wrapped;
  }, 1200);
  expect(wrapped && !player->status().ended, "a looping track wraps without ending");

  player->pause(7);
  expect(renderTracksUntil(*player, audio, channels, [&] { return channelEnergy(0) == 0.0; }),
         "pause fades the track out");
  const auto paused = player->status().positionFrames;
  renderTracksUntil(*player, audio, channels, [] { return false; }, 20);
  expect(player->status().positionFrames == paused, "a paused track keeps its position");

  expect(player->seek(7, 24000), "move the needle while paused");
  renderTracksUntil(*player, audio, channels, [] { return true; });
  expect(player->status().positionFrames == 24000, "the needle position is reported before playing");
  player->setLoop(7, false);
  expect(player->play(7), "play from the needle");
  expect(renderTracksUntil(*player, audio, channels, [&] { return player->status().positionFrames > 24000; }),
         "playback continues from the needle");
  expect(player->status().positionFrames < 36000, "playback did not restart from the beginning");

  player->pause(7);
  expect(player->seek(7, 24000), "seek before playback-rate test");
  player->setPlaybackRate(7, 2.0f);
  expect(player->play(7), "play a tempo-synced loop at double rate");
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  audio.assign(256 * channels, 0.0f);
  player->render(audio.data(), 256, channels);
  expect(player->status().positionFrames >= 24500,
         "double playback rate advances about two source frames per output frame");
  player->setPlaybackRate(7, 1.0f);

  expect(player->load(8, std::make_unique<ConstantTrackDecoder>(4800, 0.1f, 0.1f)), "queue a second track");
  expect(player->play(8) && player->status().activeId == 8, "the queued track becomes the active one");
  expect(renderTracksUntil(*player, audio, channels, [&] { return std::abs(audio[0] - 0.1f) < 0.01f; }),
         "the second track replaces the first");
  player->unload(8);
  expect(player->status().activeId == 0, "unloading the active track stops playback");

  expect(player->load(9, std::make_unique<ConstantTrackDecoder>(4800, 0.4f, 0.4f)) && player->play(9),
         "play a short track to its end");
  expect(renderTracksUntil(*player, audio, channels, [&] { return player->status().ended; }),
         "the short track ends");
  expect(player->seek(9, 2400), "move the needle after the end");
  bool heardWhileSeeking = false;
  renderTracksUntil(*player, audio, channels, [&] {
    if (channelEnergy(0) > 0.0) heardWhileSeeking = true;
    return false;
  }, 40);
  expect(!heardWhileSeeking && !player->status().playing,
         "moving the needle after the end stays silent and stopped");
  expect(player->status().positionFrames == 2400, "the needle still reports the new position");
  expect(player->play(9), "play from the needle after the end");
  expect(renderTracksUntil(*player, audio, channels, [&] { return channelEnergy(0) > 0.0; }),
         "play after moving the needle is audible");
  expect(player->status().positionFrames >= 2400, "and starts from the needle, not the beginning");
  expect(!player->hasSource(8) && player->hasSource(7), "unload releases only its own track");

  hook_keys::NativeEngineRuntime runtime(48000.0, 512);
  expect(runtime.tracks().load(1, std::make_unique<ConstantTrackDecoder>(96000, 0.3f, 0.3f)) && runtime.tracks().play(1),
         "the runtime plays music through its own callback");
  std::vector<float> engineAudio(512 * 2, 0.0f);
  bool heard = false;
  for (int block = 0; block < 400 && !heard; ++block) {
    runtime.renderInterleaved(engineAudio.data(), 512, 2);
    heard = std::abs(engineAudio[1022] - 0.3f) < 0.01f;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  constexpr double sampleRate = 48000.0;
  constexpr std::size_t totalFrames = static_cast<std::size_t>(sampleRate * 2.0);
  hook_keys::NativeEngineRuntime sixEight(sampleRate, 512);
  sixEight.setMetronome(true, 120.0f, 1.0f, 1, false, false, 6, 8);
  const auto sixEightOnsets = metronomeOnsets(sixEight, totalFrames, 256);
  expect(sixEightOnsets.size() == 8,
         "6/8 uses eighth-note pulses instead of treating the measure as six quarter notes");
  for (std::size_t index = 1; index < sixEightOnsets.size(); ++index) {
    expect(sixEightOnsets[index] - sixEightOnsets[index - 1] ==
               static_cast<std::size_t>(sampleRate * 0.25),
           "the metronome denominator controls the pulse duration");
  }
  expect(heard, "music is mixed into the engine output");
  const auto trackPeaks = runtime.consumeTrackPeaks();
  expect(trackPeaks[0] > 0.0f && trackPeaks[1] > 0.0f,
      "Playlist meter reads the post-volume stereo track signal");
  expect(runtime.consumeTrackPeaks() == std::array<float, 2>{},
      "Playlist meter peaks reset after the UI reads them");
}

void testMutedMetronomeKeepsPhaseWhenUnmuted() {
  for (int sound = 1; sound <= 5; ++sound) {
    for (const int denominator : {4, 8}) {
      hook_keys::NativeEngineRuntime reference(48000.0, 512);
      hook_keys::NativeEngineRuntime muted(48000.0, 512);
      const int numerator = denominator == 8 ? 6 : 4;
      reference.setMetronome(true, 132.5f, 1, sound, false, false, numerator, denominator);
      muted.setMetronome(true, 132.5f, 0, sound, false, false, numerator, denominator);
      (void)metronomeOnsets(reference, 7000, 256);
      expect(metronomeOnsets(muted, 7000, 256).empty(), "loop clock stays silent while click is off");
      muted.setMetronome(true, 132.5f, 1, sound, false, false, numerator, denominator, false);
      const auto expected = metronomeOnsets(reference, 48000, 256);
      const auto actual = metronomeOnsets(muted, 48000, 256);
      if (actual != expected) {
        std::cerr << "click=" << sound << " denominator=" << denominator << " expected:";
        for (auto onset : expected) std::cerr << ' ' << onset;
        std::cerr << " actual:";
        for (auto onset : actual) std::cerr << ' ' << onset;
        std::cerr << '\n';
      }
      expect(!actual.empty() && actual == expected,
          "unmuting any click at fractional BPM preserves the running 4/4 or 6/8 phase");
      // A sampled click can still be sounding between beats. OFF must gate
      // that existing tail too, without resetting the clock.
      muted.setMetronome(true, 132.5f, 0, sound, false, false, numerator, denominator, false);
      expect(metronomeOnsets(muted, 1024, 256).empty(), "mute also gates an already running click");
    }
  }
}

void testVelocityCurveMapping() {
  RecordingSynth synth;
  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[0] = &synth;
  hook_keys::HookKeysEngine engine(modules);

  hook_keys::ModuleConfig config;
  config.velocityCurve = {0, 8, 32, 72, 127};
  expect(engine.setModuleConfig(0, config), "configure the user velocity curve");
  // Velocity 0 is a note-off in MIDI, so 1 is the softest touch the curve sees.
  expect(engine.enqueueMidi(midi(0x90, 60, 1)), "queue the softest note");
  expect(engine.enqueueMidi(midi(0x90, 62, 64)), "queue a mid note");
  expect(engine.enqueueMidi(midi(0x90, 64, 127)), "queue the hardest note");
  process(engine);

  expect(synth.events.size() == 3, "every note reaches the module");
  expect(synth.events[0].data2 == 1, "the curve never mutes a note");
  expect(synth.events[1].data2 == 33, "the curve bends the middle of the range");
  expect(synth.events[2].data2 == 127, "the curve keeps full velocity at the top");

  config.velocityCurve = {100, 100, 100, 100, 100};
  expect(engine.setModuleConfig(0, config), "configure a fixed velocity curve");
  synth.events.clear();
  expect(engine.enqueueMidi(midi(0x90, 65, 10)), "queue a soft note");
  expect(engine.enqueueMidi(midi(0x90, 67, 120)), "queue a hard note");
  process(engine);
  expect(synth.events.size() == 2 && synth.events[0].data2 == 100 && synth.events[1].data2 == 100,
         "a flat curve maps every touch to the same velocity");
}

// Limite Velocity ignora a nota acima do limite; o limitador do Velocity a
// converte para o proprio limite.
void testVelocityLimits() {
  RecordingSynth synth;
  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[0] = &synth;
  hook_keys::HookKeysEngine engine(modules);
  hook_keys::ModuleConfig config;
  config.velocityCurve = {0, 32, 64, 96, 127};
  expect(hook_keys::ModuleConfig{}.velocityIgnoreAbove == 127 && hook_keys::ModuleConfig{}.velocityCeiling == 127,
      "both velocity limits default to 127");

  config.velocityIgnoreAbove = 100;
  expect(engine.setModuleConfig(0, config), "configure Limite Velocity");
  expect(engine.enqueueMidi(midi(0x90, 60, 100)), "queue a note at the limit");
  expect(engine.enqueueMidi(midi(0x90, 62, 101)), "queue a note above the limit");
  expect(engine.enqueueMidi(midi(0x80, 62, 0)), "release the ignored note");
  expect(engine.enqueueMidi(midi(0x90, 64, 127)), "queue the hardest note");
  process(engine);
  expect(synth.events.size() == 1 && synth.events[0].data1 == 60,
      "Limite Velocity plays the limit itself and ignores every harder key, including its release");

  // Piso do Limite Velocity: a tecla mais fraca que o piso também não toca.
  synth.events.clear();
  config.velocityIgnoreAbove = 110;
  config.velocityIgnoreBelow = 40;
  expect(engine.setModuleConfig(0, config), "configure the Limite Velocity range");
  expect(engine.enqueueMidi(midi(0x90, 70, 39)), "queue a note under the floor");
  expect(engine.enqueueMidi(midi(0x80, 70, 0)), "release the note under the floor");
  expect(engine.enqueueMidi(midi(0x90, 72, 40)), "queue a note at the floor");
  expect(engine.enqueueMidi(midi(0x90, 74, 110)), "queue a note at the top");
  expect(engine.enqueueMidi(midi(0x90, 76, 111)), "queue a note above the top");
  process(engine);
  expect(synth.events.size() == 2 && synth.events[0].data1 == 72 && synth.events[1].data1 == 74,
      "the Limite Velocity range plays only keys between the floor and the top");
  config.velocityIgnoreBelow = 120;
  config.normalize();
  expect(config.velocityIgnoreBelow == 110, "the floor never goes above the top");
  config.velocityIgnoreBelow = 0;

  synth.events.clear();
  config.velocityIgnoreAbove = 127;
  config.velocityCeiling = 100;
  expect(engine.setModuleConfig(0, config), "configure the velocity limiter");
  expect(engine.enqueueMidi(midi(0x90, 65, 60)), "queue a soft note under the limiter");
  expect(engine.enqueueMidi(midi(0x90, 67, 127)), "queue a note above the limiter");
  process(engine);
  expect(synth.events.size() == 2 && synth.events[0].data2 < 100 && synth.events[1].data2 == 100,
      "the limiter keeps softer notes and converts harder ones to the limit");

  // Synth: each oscillator has its own limit on the raw key velocity.
  const auto renderSynth = [](std::uint8_t limit1, std::uint8_t limit2,
                              std::uint8_t limit3, std::uint8_t velocity) {
    hook_keys::AnalogSynthModule analog(48000);
    hook_keys::AnalogSynthConfig synthConfig;
    synthConfig.voiceMode = 0;
    synthConfig.oscillator1 = 0;
    synthConfig.oscillator2 = 2;
    synthConfig.oscillator3 = 3;
    synthConfig.oscillator3Octave = 1;
    synthConfig.oscillator1DetuneCents = synthConfig.oscillator2DetuneCents = synthConfig.oscillator3DetuneCents = 0.0f;
    synthConfig.glideMs = synthConfig.lfoDepth = synthConfig.filterEnvelope = 0.0f;
    expect(analog.setConfig(synthConfig), "configure oscillator velocity limits");
    analog.setOscillatorVelocityLimits(limit1, limit2, limit3);
    analog.beginBlock();
    analog.noteOnWithFilterVelocity(60, 100, velocity);
    std::vector<float> left(4800), right(4800);
    analog.renderAdd(left.data(), right.data(), left.size(), 1.0f);
    return left;
  };
  const auto energy = [](const std::vector<float>& samples) {
    double total = 0.0;
    for (const auto sample : samples) total += std::abs(sample);
    return total;
  };
  const auto all = renderSynth(127, 127, 127, 110);
  const auto onlyFirst = renderSynth(127, 100, 100, 110);
  const auto onlySecond = renderSynth(100, 127, 100, 110);
  const auto onlyThird = renderSynth(100, 100, 127, 110);
  expect(all != onlyFirst && all != onlySecond && all != onlyThird &&
         onlyFirst != onlySecond && onlyFirst != onlyThird && onlySecond != onlyThird,
      "each of the three Synth oscillators obeys its own velocity limit");
  expect(renderSynth(100, 100, 100, 90) == all,
      "below all three limits the Synth plays every oscillator");
  expect(energy(renderSynth(100, 100, 100, 110)) == 0.0,
      "above all three limits the Synth plays nothing");

  // The runtime keeps the limits when the module itself is reconfigured.
  hook_keys::NativeEngineRuntime runtime(48000, 128);
  expect(runtime.setVelocityLimits(0, 90, 80), "runtime sets the velocity limits");
  expect(runtime.setModuleConfig(0, hook_keys::ModuleConfig{}), "runtime reconfigures the module");
  expect(!runtime.setVelocityLimits(hook_keys::kModuleCount, 90, 80), "runtime rejects an unknown module");
}

void testEqualizerProcessing() {
  hook_keys::ModuleEffects effects;
  effects.prepare(48000.0);
  hook_keys::ModuleEffectsConfig config;
  config.equalizer.enabled = true;
  for (auto& band : config.equalizer.bands) band.enabled = false;
  config.equalizer.bands[0] = {true, hook_keys::EqBandType::highCut, 500.0f, 0.0f, 0.7071f, 1};
  effects.setConfig(config, 120.0f);

  std::array<float, 4096> left{};
  std::array<float, 4096> right{};
  for (std::size_t index = 0; index < left.size(); ++index) {
    left[index] = right[index] = (index & 1U) == 0 ? 1.0f : -1.0f;
  }
  effects.process(left.data(), right.data(), left.size());
  double tailEnergy = 0.0;
  for (std::size_t index = left.size() / 2; index < left.size(); ++index) tailEnergy += std::abs(left[index]);
  expect(tailEnergy < 20.0, "high-cut EQ attenuates high-frequency content");
}

double highCutToneEnergy(std::uint8_t cutStages) {
  hook_keys::ModuleEffects effects;
  effects.prepare(48000.0);
  hook_keys::ModuleEffectsConfig config;
  config.equalizer.enabled = true;
  for (auto& band : config.equalizer.bands) band.enabled = false;
  config.equalizer.bands[0] = {true, hook_keys::EqBandType::highCut, 1000.0f, 0.0f, 0.7071f, cutStages};
  effects.setConfig(config, 120.0f);

  std::array<float, 8192> left{};
  std::array<float, 8192> right{};
  for (std::size_t index = 0; index < left.size(); ++index) {
    const auto sample = static_cast<float>(std::sin(2.0 * 3.14159265358979323846 * 6000.0 *
                                                     static_cast<double>(index) / 48000.0));
    left[index] = right[index] = sample;
  }
  effects.process(left.data(), right.data(), left.size());
  double energy = 0.0;
  for (std::size_t index = left.size() / 2; index < left.size(); ++index) {
    energy += static_cast<double>(left[index]) * left[index];
  }
  return energy;
}

void testNativeEqualizerEditsPreserveOtherEffects() {
  for (const std::size_t moduleIndex : {0u, 6u, 7u}) {
  hook_keys::NativeEngineRuntime actual(48000, 128), reference(48000, 128);
  hook_keys::ModuleConfig module;
  module.gainLinear = 0.12f;
  module.effects.rotary.enabled = true;
  module.effects.rotary.speed = 2;
  module.effects.rotary.cabinetEnabled = false;
  module.effects.delay.enabled = true;
  module.effects.delay.mix = 0.1f;
  module.effects.delay.delayMs = 80;
  module.effects.chorus.enabled = true;
  module.effects.chorus.mix = 0.1f;
  hook_keys::CatSynthSettings synth;
  synth.patch[hook_keys::CatSynth::mono] = 0;
  synth.patch[hook_keys::CatSynth::wave1] = 0;
  synth.patch[hook_keys::CatSynth::level2] = synth.patch[hook_keys::CatSynth::level3] = 0;
  for (auto* runtime : {&actual, &reference}) {
    const auto* sf2 = "third_party/TinySoundFont/examples/florestan-subset.sf2";
    if (moduleIndex == 0) expect(runtime->loadSoundFont(0, sf2), "load SF2 for dedicated EQ test");
    if (moduleIndex == 6) {
      expect(runtime->loadOrganVoice(0, sf2), "load B3 voice for dedicated EQ test");
      runtime->setOrganDrawbarPosition(0, 8);
    }
    expect(runtime->setModuleConfig(moduleIndex, module), "configure native EQ test routing and gain");
    expect(runtime->setModuleEffects(moduleIndex, module.effects), "configure existing Rotary, Delay and Chorus");
    expect(runtime->setSynthConfig(synth), "configure EQ test oscillator");
    expect(runtime->sendMidi(0, 0x90, 64, 80), "hold tone during continuous band edits");
  }
  std::array<float, 256> a{}, b{};
  double energy = 0;
  const auto compare = [&] {
    actual.renderInterleaved(a.data(), 128, 2);
    reference.renderInterleaved(b.data(), 128, 2);
    for (std::size_t i = 0; i < a.size(); ++i) {
      expect(std::isfinite(a[i]) && std::abs(a[i] - b[i]) < 0.000001f,
          "dedicated EQ edit preserves Rotary, Delay, Chorus, gain and active voices sample-for-sample");
      energy += std::abs(a[i]);
    }
  };
  for (int block = 0; block < 60; ++block) compare();
  for (int step = 0; step < 120; ++step) {
    auto& eq = module.effects.equalizer;
    eq.enabled = step % 30 != 0;
    eq.bands[2].frequencyHz = 300.0f + step * 20.0f;
    eq.bands[2].gainDb = std::sin(step * 0.1f) * 8.0f;
    eq.bands[2].quality = 0.5f + (step % 10) * 0.1f;
    expect(actual.setModuleEqualizer(moduleIndex, eq), "drag sends native EQ settings on every step");
    expect(reference.setModuleEffects(moduleIndex, module.effects), "full reference retains identical effects");
    compare();
  }
  auto invalid = module.effects.equalizer;
  invalid.bands[0].frequencyHz = std::numeric_limits<float>::quiet_NaN();
  expect(!actual.setModuleEqualizer(moduleIndex, invalid), "reject non-finite native EQ without changing state");
  invalid = module.effects.equalizer;
  invalid.bands[0].type = static_cast<hook_keys::EqBandType>(99);
  expect(!actual.setModuleEqualizer(moduleIndex, invalid), "reject unknown filter type");
  expect(!actual.setModuleEqualizer(hook_keys::kModuleCount, {}), "reject invalid module");
  for (int block = 0; block < 20; ++block) compare();
  expect(energy > 1.0, "native EQ comparison must contain sounding audio");
  }
}

void testNativeSoundEffectsEditsPreserveOtherEffects() {
  hook_keys::ModuleEffectsConfig::TranceGateConfig pulse;
  pulse.beatMultiplier = 0.02f;
  pulse.normalize();
  expect(pulse.beatMultiplier == 0.02f, "free Pulse supports 20 ms at 60 BPM without clamp");
  pulse.beatMultiplier = 10.0f;
  pulse.normalize();
  expect(pulse.beatMultiplier == 10.0f, "free Pulse supports 2000 ms at 300 BPM without clamp");
  for (const std::size_t moduleIndex : {0u, 6u, 7u}) {
    hook_keys::NativeEngineRuntime actual(48000, 128), reference(48000, 128);
    hook_keys::ModuleConfig module;
    module.gainLinear = 0.12f;
    module.effects.equalizer.enabled = true;
    module.effects.equalizer.bands[2].gainDb = -4;
    module.effects.rotary.enabled = true;
    module.effects.rotary.speed = 2;
    module.effects.delay.enabled = true;
    module.effects.delay.mix = 0.1f;
    module.effects.delay.delayMs = 80;
    module.effects.tranceGate.enabled = true;
    module.effects.tranceGate.steps = 0xaaaa;
    module.effects.tranceGate.depth = 0.7f;
    for (auto* runtime : {&actual, &reference}) {
      const auto* sf2 = "third_party/TinySoundFont/examples/florestan-subset.sf2";
      if (moduleIndex == 0) expect(runtime->loadSoundFont(0, sf2), "load SF2 for processor edit test");
      if (moduleIndex == 6) {
        expect(runtime->loadOrganVoice(0, sf2), "load B3 for processor edit test");
        runtime->setOrganDrawbarPosition(0, 8);
      }
      expect(runtime->setModuleConfig(moduleIndex, module), "configure processor test routing");
      expect(runtime->setModuleEffects(moduleIndex, module.effects), "configure other effects before editing");
      expect(runtime->setTranceGate(moduleIndex, module.effects.tranceGate), "configure Pulse before processor edits");
      expect(runtime->sendMidi(0, 0x90, 64, 80), "hold note during processor edits");
    }
    std::array<float, 256> a{}, b{};
    double energy = 0;
    const auto compare = [&] {
      actual.renderInterleaved(a.data(), 128, 2);
      reference.renderInterleaved(b.data(), 128, 2);
      for (std::size_t i = 0; i < a.size(); ++i) {
        expect(std::isfinite(a[i]) && std::abs(a[i] - b[i]) < 0.000001f,
            "processor editor preserves EQ, Rotary, Delay and held voices sample-for-sample");
        energy += std::abs(a[i]);
      }
    };
    for (int block = 0; block < 60; ++block) compare();
    for (int step = 0; step < 80; ++step) {
      auto& e = module.effects;
      e.compressor.enabled = moduleIndex != 6 && step % 20 != 0;
      e.compressor.thresholdDb = -40 + step * 0.2f;
      e.chorus.enabled = step % 15 != 0;
      e.chorus.depth = step / 80.0f;
      e.loFi.enabled = moduleIndex != 6 && step % 20 != 0;
      e.loFi.vinylEnabled = step % 3 == 0;
      e.loFi.noiseGainDb = -36 + step * 0.4f;
      e.loFi.amountSemitones = step / 80.0f;
      expect(actual.setModuleSoundEffects(moduleIndex, e.compressor, e.chorus, e.loFi), "apply native processor edits");
      expect(reference.setModuleEffects(moduleIndex, e), "apply matching reference processor edits");
      compare();
    }
    auto bad = module.effects.loFi;
    bad.rateHz = std::numeric_limits<float>::quiet_NaN();
    expect(!actual.setModuleSoundEffects(moduleIndex, {}, {}, bad), "reject non-finite processor without mutation");
    expect(!actual.setModuleSoundEffects(hook_keys::kModuleCount, {}, {}, {}), "reject invalid processor module");
    auto invalidPulse = pulse;
    invalidPulse.beatMultiplier = std::numeric_limits<float>::quiet_NaN();
    expect(!actual.setTranceGate(moduleIndex, invalidPulse), "reject non-finite Pulse without state mutation");
    auto blockedVibes = hook_keys::LoFiConfig{};
    blockedVibes.enabled = true;
    expect(!actual.setModuleSoundEffects(6, {}, {}, blockedVibes), "B3 cannot enable Vibes");
    auto blockedCompressor = hook_keys::CompressorConfig{};
    blockedCompressor.enabled = true;
    expect(!actual.setModuleSoundEffects(6, blockedCompressor, {}, {}), "B3 cannot enable compressor");
    compare();
    expect(energy > 1.0, "processor comparison must render actual audio");
  }
}

void testNativeReverbEditsPreserveOtherEffects() {
  for (const std::size_t moduleIndex : {0u, 6u, 7u}) {
    hook_keys::NativeEngineRuntime actual(48000, 128), reference(48000, 128);
    hook_keys::ModuleConfig module;
    module.gainLinear = 0.12f;
    module.effects.equalizer.enabled = true;
    module.effects.equalizer.bands[2].gainDb = -6;
    module.effects.rotary.enabled = true;
    module.effects.rotary.speed = 2;
    module.effects.rotary.cabinetEnabled = false;
    module.effects.delay.enabled = true;
    module.effects.delay.mix = 0.1f;
    module.effects.delay.delayMs = 80;
    hook_keys::CatSynthSettings synth;
    synth.patch[hook_keys::CatSynth::mono] = 0;
    synth.patch[hook_keys::CatSynth::level2] = synth.patch[hook_keys::CatSynth::level3] = 0;
    for (auto* runtime : {&actual, &reference}) {
      const auto* sf2 = "third_party/TinySoundFont/examples/florestan-subset.sf2";
      if (moduleIndex == 0) expect(runtime->loadSoundFont(0, sf2), "load SF2 for native reverb test");
      if (moduleIndex == 6) {
        expect(runtime->loadOrganVoice(0, sf2), "load B3 for native reverb test");
        runtime->setOrganDrawbarPosition(0, 8);
      }
      expect(runtime->setModuleConfig(moduleIndex, module), "configure native reverb test routing");
      expect(runtime->setModuleEffects(moduleIndex, module.effects), "configure existing EQ, Rotary and Delay");
      expect(runtime->setSynthConfig(synth), "configure reverb test oscillator");
      expect(runtime->sendMidi(0, 0x90, 64, 80), "hold tone while reverb changes");
    }
    std::array<float, 256> a{}, b{};
    double energy = 0;
    const auto compare = [&] {
      actual.renderInterleaved(a.data(), 128, 2);
      reference.renderInterleaved(b.data(), 128, 2);
      for (std::size_t i = 0; i < a.size(); ++i) {
        expect(std::isfinite(a[i]) && std::abs(a[i] - b[i]) < 0.000001f,
            "dedicated reverb preserves EQ, Rotary, Delay, gain and held voices sample-for-sample");
        energy += std::abs(a[i]);
      }
    };
    for (int block = 0; block < 60; ++block) compare();
    for (int step = 0; step < 80; ++step) {
      auto& reverb = module.effects.reverb;
      reverb.enabled = step % 20 != 0;
      reverb.impulse = static_cast<std::uint8_t>(step / 20 + (step >= 60 ? 1 : 0)); // Room 1, Room 2, Hall 1, Shimmer
      reverb.mix = (step % 20) * 0.04f;
      reverb.tail = step % 20 < 10 ? 1.0f : 0.25f;
      expect(actual.setModuleReverb(moduleIndex, reverb.enabled, reverb.impulse, reverb.mix, reverb.tail),
          "prepare the IRs and update native mix continuously");
      expect(reference.setModuleEffects(moduleIndex, module.effects), "apply matching reference reverb");
      for (int block = 0; block < 4; ++block) compare();
    }
    expect(!actual.setModuleReverb(hook_keys::kModuleCount, true, 0, 0.2f), "reject invalid reverb module");
    expect(!actual.setModuleReverb(moduleIndex, true, 5, 0.2f), "reject invalid IR");
    expect(!actual.setModuleReverb(moduleIndex, true, 0, std::numeric_limits<float>::quiet_NaN()),
        "reject non-finite mix without mutating state");
    expect(!actual.setModuleReverb(moduleIndex, true, 0, 0.2f, std::numeric_limits<float>::infinity()),
        "reject non-finite Decay without mutating state");
    for (int block = 0; block < 20; ++block) compare();
    for (const float mix : {-1.0f, 2.0f}) {
      module.effects.reverb.mix = std::clamp(mix, 0.0f, 1.0f);
      expect(actual.setModuleReverb(moduleIndex, true, module.effects.reverb.impulse, mix, module.effects.reverb.tail), "clamp finite out-of-range mix");
      expect(reference.setModuleEffects(moduleIndex, module.effects), "reference uses clamped mix");
      compare();
    }
    for (int step = 0; step < 60; ++step) {
      auto& delay = module.effects.delay;
      delay.enabled = step % 20 != 0;
      delay.sync = step >= 30;
      delay.delayMs = 50.0f + step * 10;
      delay.beatMultiplier = step % 2 == 0 ? 0.75f : 1.0f / 3;
      delay.feedback = (step % 10) * 0.08f;
      delay.mix = (step % 10) * 0.1f;
      expect(actual.setModuleDelay(moduleIndex, delay), "dedicated Delay edits preserve Reverb, EQ and Rotary");
      expect(reference.setModuleEffects(moduleIndex, module.effects), "reference Delay configuration");
      expect(actual.setTempo(132.5f) && reference.setTempo(132.5f), "Delay Sync accepts fractional BPM");
      for (int block = 0; block < 4; ++block) compare();
    }
    for (int field = 0; field < 4; ++field) {
      auto invalid = module.effects.delay;
      auto* value = field == 0 ? &invalid.delayMs : field == 1 ? &invalid.beatMultiplier :
          field == 2 ? &invalid.feedback : &invalid.mix;
      *value = std::numeric_limits<float>::quiet_NaN();
      expect(!actual.setModuleDelay(moduleIndex, invalid), "reject each non-finite Delay parameter");
    }
    expect(!actual.setModuleDelay(hook_keys::kModuleCount, {}), "reject invalid Delay module");
    for (int block = 0; block < 20; ++block) compare();
    expect(energy > 1.0, "reverb comparison contains sounding audio");
  }
}

void testEqualizerCutSlope() {
  const auto subtleEnergy = highCutToneEnergy(1);
  const auto brickwallEnergy = highCutToneEnergy(8);
  expect(brickwallEnergy < subtleEnergy * 0.01, "EQ cut curve progresses from subtle to brickwall");
}

void testCutoffProcessing() {
  hook_keys::ModuleEffects effects;
  effects.prepare(48000.0);
  hook_keys::ModuleEffectsConfig config;
  config.cutoff.frequencyHz = 500.0f;
  effects.setConfig(config, 120.0f);

  std::array<float, 4096> left{};
  std::array<float, 4096> right{};
  for (std::size_t index = 0; index < left.size(); ++index) {
    left[index] = right[index] = (index & 1U) == 0 ? 1.0f : -1.0f;
  }
  effects.process(left.data(), right.data(), left.size());
  double tailEnergy = 0.0;
  for (std::size_t index = left.size() / 2; index < left.size(); ++index) tailEnergy += std::abs(left[index]);
  expect(tailEnergy < 20.0, "module cutoff attenuates frequencies above its limit");
}

void testCutoffVelocityCurve() {
  hook_keys::VoiceCutoff processor;
  hook_keys::ModuleEffectsConfig config;
  config.cutoff.frequencyHz = 20000;
  config.cutoff.velocityCurve = {0, 32, 64, 96, 127};
  const auto render = [&](std::uint8_t velocity) {
    processor.reset();
    processor.configure(config.cutoff.frequencyForVelocity(velocity), 48000);
    std::vector<float> left(4096), right(4096);
    for (std::size_t index = 0; index < left.size(); ++index) {
      left[index] = right[index] = static_cast<float>(std::sin(
          6.283185307179586 * 4000.0 * static_cast<double>(index) / 48000.0));
    }
    for (auto& sample : left) sample = processor.process(sample);
    return std::accumulate(left.begin() + 1024, left.end(), 0.0,
        [](double sum, float sample) { return sum + std::abs(sample); });
  };
  const auto soft = render(1);
  const auto hard = render(127);
  expect(hard > soft * 20.0, "filter Velocity curve opens Cutoff according to played velocity");

  config.cutoff.velocityCurve = {127, 127, 127, 127, 127};
  const auto fixedSoft = render(1);
  const auto fixedHard = render(127);
  expect(std::abs(fixedSoft - fixedHard) < fixedHard * 0.0001,
      "default Fixed 127 filter Velocity preserves the original Cutoff at every touch strength");
}

void testCutoffFilterTypesAndEnvelope() {
  const char* path = "third_party/TinySoundFont/examples/florestan-subset.sf2";
  const auto energyOf = [&](hook_keys::CutoffConfig cutoff, std::size_t skipFrames) {
    hook_keys::TinySoundFontModule sf2(48000.0, 128);
    expect(sf2.loadFromFile(path), "load SF2 for cutoff filter type/envelope test");
    sf2.beginBlock();
    sf2.setCutoffConfig(cutoff);
    sf2.noteOn(60, 127);
    if (skipFrames > 0) {
      std::vector<float> discardLeft(skipFrames, 0.0f), discardRight(skipFrames, 0.0f);
      sf2.renderAdd(discardLeft.data(), discardRight.data(), skipFrames, 1.0f);
    }
    std::vector<float> left(512, 0.0f), right(512, 0.0f);
    sf2.renderAdd(left.data(), right.data(), left.size(), 1.0f);
    double energy = 0.0;
    for (auto sample : left) energy += std::abs(sample);
    return energy;
  };

  hook_keys::CutoffConfig base;
  base.velocityCurve = {127, 127, 127, 127, 127};

  auto lowLowpass = base;
  lowLowpass.frequencyHz = 100.0f;
  lowLowpass.type = hook_keys::FilterKind::lowpass2;
  const auto lowLowpassEnergy = energyOf(lowLowpass, 0);

  auto lowHighpass = lowLowpass;
  lowHighpass.type = hook_keys::FilterKind::highpass2;
  const auto lowHighpassEnergy = energyOf(lowHighpass, 0);
  expect(lowHighpassEnergy > lowLowpassEnergy * 4.0,
      "Highpass at a low frequency lets far more energy through than Lowpass at the same frequency");

  auto midLowpass2 = base;
  midLowpass2.frequencyHz = 900.0f;
  midLowpass2.type = hook_keys::FilterKind::lowpass2;
  const auto lp2Energy = energyOf(midLowpass2, 0);

  auto midLowpass4 = midLowpass2;
  midLowpass4.type = hook_keys::FilterKind::lowpass4;
  const auto lp4Energy = energyOf(midLowpass4, 0);
  expect(lp4Energy < lp2Energy * 0.95,
      "Lowpass 4 (24 dB/octave) cuts more than Lowpass 2 at the same Cutoff");

  auto envelopeConfig = midLowpass2;
  envelopeConfig.envelope = {true, 5.0f, 5.0f, 1.0f, 5.0f, 4.0f};
  const auto earlyEnergy = energyOf(envelopeConfig, 0);
  const auto lateEnergy = energyOf(envelopeConfig, 24000);
  expect(earlyEnergy < lateEnergy * 0.5,
      "the filter envelope starts closed at Note On and opens once Attack/Decay finish");
}

// Turning the Cutoff while a note sounds must not click: the largest jump
// between two samples stays near the one of the same note with a still knob.
void testCutoffMovesWithoutClicks() {
  const char* path = "third_party/TinySoundFont/examples/florestan-subset.sf2";
  const auto largestStep = [&](bool turning, hook_keys::FilterKind type) {
    hook_keys::TinySoundFontModule sf2(48000.0, 128);
    expect(sf2.loadFromFile(path), "load SF2 for cutoff click test");
    hook_keys::CutoffConfig cutoff;
    cutoff.velocityCurve = {127, 127, 127, 127, 127};
    cutoff.type = type;
    cutoff.frequencyHz = turning ? 600.0f : 20000.0f;
    sf2.beginBlock();
    sf2.setCutoffConfig(cutoff);
    sf2.noteOn(48, 127);
    std::vector<float> left(128, 0.0f), right(128, 0.0f);
    sf2.renderAdd(left.data(), right.data(), left.size(), 1.0f);
    float previous = left.back(), largest = 0.0f;
    // A fast knob: jumps of several octaves every 128 frames, in and out of bypass.
    const float steps[] = {600, 20000, 150, 9000, 20, 4000, 20000, 300, 12000, 600};
    for (int block = 0; block < 60; ++block) {
      if (turning) {
        cutoff.frequencyHz = steps[block % 10];
        sf2.setCutoffConfig(cutoff);
      }
      std::fill(left.begin(), left.end(), 0.0f);
      std::fill(right.begin(), right.end(), 0.0f);
      sf2.renderAdd(left.data(), right.data(), left.size(), 1.0f);
      for (auto sample : left) {
        largest = std::max(largest, std::abs(sample - previous));
        previous = sample;
      }
    }
    return largest;
  };
  for (auto type : {hook_keys::FilterKind::lowpass2, hook_keys::FilterKind::lowpass4, hook_keys::FilterKind::highpass2}) {
    // Same note with the filter open: the steepest the sound itself gets.
    const auto open = largestStep(false, hook_keys::FilterKind::lowpass2);
    const auto turning = largestStep(true, type);
    std::printf("cutoff click test type %d: open %.5f turning %.5f\n", static_cast<int>(type), open, turning);
    expect(turning <= open * 1.1f, "turning the Cutoff in real time does not click");
  }
}

void testSynthCutoffMovesWithoutClicks() {
  const auto largestStep = [](bool turning) {
    hook_keys::NativeEngineRuntime runtime(48000, 128);
    hook_keys::ModuleConfig config;
    config.gainLinear = 0.2f;
    hook_keys::CatSynthSettings synth;
    synth.patch[hook_keys::CatSynth::cutoff] = turning ? 600.f : 18000.f;
    expect(runtime.setModuleConfig(7, config), "enable synth for cutoff click test");
    expect(runtime.setSynthConfig(synth), "configure synth for cutoff click test");
    expect(runtime.sendMidi(0, 0x90, 48, 110), "hold synth note");
    std::array<float, 256> out{};
    for (int block = 0; block < 20; ++block) runtime.renderInterleaved(out.data(), 128, 2);
    float previous = out[254], largest = 0.f;
    const float steps[] = {600, 18000, 150, 9000, 20, 4000, 18000, 300, 12000, 600};
    for (int block = 0; block < 60; ++block) {
      if (turning) {
        synth.patch[hook_keys::CatSynth::cutoff] = steps[block % 10];
        expect(runtime.setSynthConfig(synth), "turn synth cutoff");
      }
      runtime.renderInterleaved(out.data(), 128, 2);
      for (std::size_t i = 0; i < out.size(); i += 2) {
        largest = std::max(largest, std::abs(out[i] - previous));
        previous = out[i];
      }
    }
    return largest;
  };
  const auto open = largestStep(false);
  const auto turning = largestStep(true);
  std::printf("synth cutoff click test: open %.5f turning %.5f\n", open, turning);
  expect(turning <= open * 1.1f, "turning the Synth Cutoff in real time does not click");
}

void testNoVelocitySensitivity() {
  const char* path = "third_party/TinySoundFont/examples/florestan-subset.sf2";
  const auto blockEnergy = [](hook_keys::TinySoundFontModule& sf2) {
    std::vector<float> left(512, 0.0f), right(512, 0.0f);
    sf2.renderAdd(left.data(), right.data(), left.size(), 1.0f);
    double energy = 0.0;
    for (auto sample : left) energy += std::abs(sample);
    return energy;
  };

  hook_keys::TinySoundFontModule soft(48000.0, 128);
  expect(soft.loadFromFile(path), "load SF2 for No Sens test (soft)");
  soft.beginBlock();
  soft.noteOn(60, 20);
  const auto softEnergyBefore = blockEnergy(soft);

  hook_keys::TinySoundFontModule loud(48000.0, 128);
  expect(loud.loadFromFile(path), "load SF2 for No Sens test (loud)");
  loud.beginBlock();
  loud.noteOn(60, 127);
  const auto loudEnergyFirstBlock = blockEnergy(loud);
  expect(softEnergyBefore < loudEnergyFirstBlock * 0.5,
      "a soft key press is quieter than a hard one with No Sens off");

  // A nota já está soando (sem novo Note On): ligar o No Sens agora precisa
  // valer na hora, subindo pro ganho pleno sem esperar a próxima tecla.
  soft.setNoVelocitySensitivity(true);
  const auto softEnergyAfter = blockEnergy(soft);
  const auto loudEnergySecondBlock = blockEnergy(loud);
  expect(softEnergyAfter > softEnergyBefore * 1.8,
      "turning No Sens on immediately raises the gain of an already-sounding note");
  expect(std::abs(softEnergyAfter - loudEnergySecondBlock) < loudEnergySecondBlock * 0.15,
      "with No Sens on, a soft press sounds as loud as a hard press");
}

void testMonoNoteReturnsToStillHeldKey() {
  const char* path = "third_party/TinySoundFont/examples/florestan-subset.sf2";
  const auto energyAfterRelease = [&](bool keepFirstNoteHeld) {
    hook_keys::TinySoundFontModule sf2(48000.0, 128);
    expect(sf2.loadFromFile(path), "load SF2 for mono note-return test");
    // Release curto: sem isso o release padrão (300 ms) mantém as duas
    // variantes praticamente no mesmo volume dentro da janela testada.
    sf2.setVolumeEnvelope(0.0f, 0.0f, 0.0f, 15.0f, 0.0f);
    sf2.beginBlock();
    sf2.setVoiceMode(true, false);
    sf2.noteOn(60, 100);
    std::vector<float> left(2048, 0.0f), right(2048, 0.0f);
    sf2.renderAdd(left.data(), right.data(), left.size(), 1.0f);
    sf2.noteOn(64, 100); // a segunda tecla toma a voz da primeira (mono)
    sf2.renderAdd(left.data(), right.data(), left.size(), 1.0f); // a voz roubada morre rápido (10 ms)
    if (!keepFirstNoteHeld) sf2.noteOff(60);
    sf2.noteOff(64); // solta a tecla que estava soando
    std::vector<float> after(2048, 0.0f), afterRight(2048, 0.0f);
    sf2.renderAdd(after.data(), afterRight.data(), after.size(), 1.0f);
    double energy = 0.0;
    for (auto sample : after) energy += std::abs(sample);
    return energy;
  };
  const auto withPreviousKeyStillHeld = energyAfterRelease(true);
  const auto withNothingElseHeld = energyAfterRelease(false);
  expect(withPreviousKeyStillHeld > withNothingElseHeld * 3.0,
      "releasing the sounding mono note returns to the previous still-held key instead of going silent");
}

// Mono dos módulos normais: a nota roubada (e o Release em 0 ms) desce em linha
// reta por 10 ms. A curva exponencial do TinySoundFont derrubava 40 dB em ~2 ms.
void testMonoStolenSoundFontNoteFadesSmoothly() {
  const char* path = "assets/hook-b3/drawbar-0.sf2";
  const std::size_t on = 14400, total = 19200;
  std::vector<float> both(total, 0.0f), bothRight(total, 0.0f), only(total, 0.0f), onlyRight(total, 0.0f);
  hook_keys::TinySoundFontModule stolen(48000.0, 128), fresh(48000.0, 128);
  expect(stolen.loadFromFile(path) && fresh.loadFromFile(path), "load drawbar SF2 for the mono steal fade test");
  stolen.setVoiceMode(true, false);
  fresh.setVoiceMode(true, false);
  stolen.beginBlock();
  fresh.beginBlock();
  stolen.noteOn(48, 100);
  stolen.renderAdd(both.data(), bothRight.data(), on, 1.0f);
  fresh.renderAdd(only.data(), onlyRight.data(), on, 1.0f);
  stolen.noteOn(55, 100);
  fresh.noteOn(55, 100);
  stolen.renderAdd(both.data() + on, bothRight.data() + on, total - on, 1.0f);
  fresh.renderAdd(only.data() + on, onlyRight.data() + on, total - on, 1.0f);
  float level = 0.0f;
  for (std::size_t i = 9600; i < on; ++i) level = std::max(level, std::abs(both[i]));
  std::size_t last = on;
  for (std::size_t i = on; i < total; ++i) if (std::abs(both[i] - only[i]) > level * 0.01f) last = i;
  const double fadeMs = static_cast<double>(last - on) / 48.0;
  expect(level > 0.01f && fadeMs > 27.0 && fadeMs < 33.0, "a stolen mono SF2 note crossfades over 30 ms instead of being cut");
}

void testMonoLegatoRetunePreservesEnvelope() {
  const char* path = "third_party/TinySoundFont/examples/florestan-subset.sf2";
  // Attack de 2 s: o ganho do envelope domina o resultado, então o teste não
  // depende do conteúdo acústico específico do SF2 (picos/vales naturais da
  // amostra), só de o envelope reiniciar (retrigger) ou continuar (legato).
  const auto peakRightAfterSecondNote = [&](bool legato) {
    hook_keys::TinySoundFontModule sf2(48000.0, 128);
    expect(sf2.loadFromFile(path), "load SF2 for mono legato test");
    sf2.setVolumeEnvelope(2000.0f, 0.0f, 0.0f, 300.0f, 0.0f);
    sf2.beginBlock();
    sf2.setVoiceMode(true, legato);
    sf2.noteOn(60, 100);
    std::vector<float> left(1024, 0.0f), right(1024, 0.0f);
    sf2.renderAdd(left.data(), right.data(), left.size(), 1.0f); // envelope ainda bem no começo do attack
    sf2.noteOn(64, 100); // legato: continua o mesmo attack; sem legato: reinicia do zero
    std::vector<float> after(256, 0.0f), afterRight(256, 0.0f);
    sf2.renderAdd(after.data(), afterRight.data(), after.size(), 1.0f);
    float peak = 0.0f;
    for (auto sample : after) peak = std::max(peak, std::abs(sample));
    return peak;
  };
  const auto legatoPeak = peakRightAfterSecondNote(true);
  const auto retriggerPeak = peakRightAfterSecondNote(false);
  expect(legatoPeak > retriggerPeak * 1.3f,
      "Legato keeps the attack envelope already in progress; Legato off restarts it from zero");
}

void testCompressorProcessing() {
  hook_keys::ModuleEffects effects;
  effects.prepare(48000.0);
  hook_keys::ModuleEffectsConfig config;
  config.compressor.enabled = true;
  config.compressor.thresholdDb = -20.0f;
  config.compressor.ratio = 10.0f;
  config.compressor.attackMs = 0.1f;
  config.compressor.releaseMs = 100.0f;
  effects.setConfig(config, 120.0f);

  std::array<float, 4096> left{};
  std::array<float, 4096> right{};
  left.fill(0.8f);
  right.fill(0.8f);
  effects.process(left.data(), right.data(), left.size());
  expect(std::abs(left.back()) < 0.20f, "compressor reduces signal above threshold");
}

void testDelayProcessing() {
  hook_keys::ModuleEffects effects;
  effects.prepare(48000.0);
  hook_keys::ModuleEffectsConfig config;
  config.delay.enabled = true;
  config.delay.delayMs = 1.0f;
  config.delay.feedback = 0.0f;
  config.delay.mix = 1.0f;
  effects.prepareFor(config);
  effects.setConfig(config, 120.0f);

  std::array<float, 128> left{};
  std::array<float, 128> right{};
  left[0] = right[0] = 1.0f;
  effects.process(left.data(), right.data(), left.size());
  expect(std::abs(left[0]) < 0.001f, "fully wet delay removes the dry impulse");
  expect(std::abs(left[48] - 1.0f) < 0.01f, "delay emits the impulse at the selected time");
}

void testReverbProcessing() {
  hook_keys::ModuleEffects effects;
  effects.prepare(48000.0);
  hook_keys::ModuleEffectsConfig config;
  config.reverb.enabled = true;
  config.reverb.decay = 0.7f;
  config.reverb.dampen = 0.4f;
  config.reverb.size = 0.5f;
  config.reverb.mix = 1.0f;
  effects.prepareFor(config);
  effects.setConfig(config, 120.0f);

  std::array<float, 8192> left{};
  std::array<float, 8192> right{};
  left[0] = right[0] = 1.0f;
  effects.process(left.data(), right.data(), left.size());
  double tailEnergy = 0.0;
  for (std::size_t index = 128; index < left.size(); ++index) tailEnergy += std::abs(left[index]);
  expect(tailEnergy > 0.01, "reverb creates an audible tail");
}

void testReverbMixMovesWithoutBoundaryJump() {
  hook_keys::ModuleEffects effects;
  hook_keys::ModuleEffectsConfig config;
  config.reverb.enabled = true;
  config.reverb.mix = 0.0f;
  effects.setConfig(config, 120.0f);
  effects.prepare(48000.0);

  std::array<float, 256> left{};
  std::array<float, 256> right{};
  left.fill(1.0f);
  right.fill(1.0f);
  effects.process(left.data(), right.data(), left.size());
  const auto before = left.back();

  config.reverb.mix = 1.0f;
  effects.setConfig(config, 120.0f);
  left.fill(1.0f);
  right.fill(1.0f);
  effects.process(left.data(), right.data(), left.size());

  expect(std::abs(left.front() - before) < 0.02f,
         "moving reverb mix starts with a smoothed dry/wet transition");
}

void testReverbDecayShapesTheRealImpulse() {
  for (std::uint8_t impulse = 0; impulse < hook_keys::ReverbConfig::kImpulseCount; ++impulse) {
    const auto render = [impulse](float tail) {
      hook_keys::ModuleEffects effects;
      effects.prepare(48000);
      hook_keys::ModuleEffectsConfig config;
      config.reverb.enabled = true;
      config.reverb.mix = 1;
      config.reverb.impulse = impulse;
      config.reverb.tail = tail;
      effects.prepareFor(config);
      effects.setConfig(config, 120);
      effects.reset();
      std::vector<float> left(48000 * 8), right(left.size());
      left[0] = right[0] = 1;
      effects.process(left.data(), right.data(), left.size());
      return left;
    };
    const auto full = render(1), shortTail = render(0.1f);
    std::size_t fullEnd = 0, shortEnd = 0;
    for (std::size_t i = 0; i < full.size(); ++i) {
      expect(std::isfinite(full[i]) && std::isfinite(shortTail[i]), "Decay impulse output remains finite");
      if (std::abs(full[i]) > 1e-7f) fullEnd = i;
      if (std::abs(shortTail[i]) > 1e-7f) shortEnd = i;
      if (i < 128) expect(std::abs(full[i] - shortTail[i]) < 1e-6f, "Decay preserves the IR attack");
    }
    expect(fullEnd > 4096 && shortEnd < fullEnd * 0.3 + 2048, "Decay shortens every IR, not only its wet volume");
    expect(full == render(1), "100 percent Decay returns the unchanged original response");
  }
}

// Mod do Shimmer: 0 devolve o IR intacto, o knob só ondula o sinal do reverb
// do Shimmer e os outros ambientes não mudam.
void testShimmerModulation() {
  constexpr double rate = 48000;
  const auto render = [&](std::uint8_t impulse, float mod, float mix, bool turn = false) {
    hook_keys::ModuleEffects effects;
    effects.prepare(rate);
    hook_keys::ModuleEffectsConfig config;
    config.reverb.enabled = true;
    config.reverb.mix = mix;
    config.reverb.impulse = impulse;
    config.reverb.mod = turn ? 0 : mod;
    effects.prepareFor(config);
    effects.setConfig(config, 120);
    effects.reset();
    std::vector<float> left(static_cast<std::size_t>(rate) * 6), right(left.size());
    for (std::size_t i = 0; i < left.size(); ++i) {
      left[i] = right[i] = 0.1f * static_cast<float>(std::sin(2 * 3.14159265358979 * 440 * static_cast<double>(i) / rate));
    }
    for (std::size_t at = 0; at < left.size(); at += 128) {
      if (turn && at % 12288 == 0) {
        config.reverb.mod = at / 12288 % 2 == 0 ? mod : 0;
        effects.setConfig(config, 120);
      }
      effects.process(left.data() + at, right.data() + at, 128);
    }
    return std::make_pair(left, right);
  };
  const auto shimmer = hook_keys::ReverbConfig::kShimmerImpulse;
  expect(render(0, 0, 1) == render(0, 1, 1), "Mod belongs to the Shimmer, not to the other spaces");
  const auto still = render(shimmer, 0, 1), moving = render(shimmer, 1, 1);
  const auto level = [](const std::vector<float>& values) {
    double sum = 0;
    for (std::size_t i = values.size() / 2; i < values.size(); ++i) sum += double(values[i]) * values[i];
    return std::sqrt(sum / (values.size() / 2));
  };
  double difference = 0, stepStill = 0, stepMoving = 0, stepTurning = 0;
  const auto turning = render(shimmer, 1, 1, true);
  for (std::size_t i = still.first.size() / 2; i < still.first.size(); ++i) {
    difference = std::max(difference, double(std::abs(still.first[i] - moving.first[i])));
    stepStill = std::max(stepStill, double(std::abs(still.first[i] - still.first[i - 1])));
    stepMoving = std::max(stepMoving, double(std::abs(moving.first[i] - moving.first[i - 1])));
    stepTurning = std::max(stepTurning, double(std::abs(turning.first[i] - turning.first[i - 1])));
    expect(std::isfinite(moving.first[i]) && std::isfinite(turning.second[i]), "Mod output stays finite");
  }
  const auto loudness = level(moving.first) / level(still.first);
  std::cout << "Shimmer Mod: level " << loudness << " step " << stepMoving / stepStill << " turning " << stepTurning / stepStill << "\n";
  expect(difference > level(still.first) * 0.2, "Mod changes the Shimmer audibly");
  expect(loudness > 0.7 && loudness < 1.4, "Mod keeps the Shimmer level");
  expect(stepMoving < stepStill * 1.6 && stepTurning < stepStill * 1.6, "Mod and its knob move without clicks");
  const auto width = [&](const std::pair<std::vector<float>, std::vector<float>>& sound) {
    double sum = 0;
    for (std::size_t i = sound.first.size() / 2; i < sound.first.size(); ++i) sum += std::pow(double(sound.first[i]) - sound.second[i], 2);
    return std::sqrt(sum);
  };
  expect(width(moving) > 0, "the two sides of the Mod move apart");
  expect(render(shimmer, 1, 0).first == render(shimmer, 0, 0).first, "Mod never touches the dry sound");

  hook_keys::NativeEngineRuntime runtime(48000, 128);
  expect(runtime.setModuleReverb(0, true, shimmer, 0.5f, 1, 20, 0.6f), "runtime takes the Shimmer Mod");
  expect(runtime.setModuleReverb(0, true, shimmer, 0.5f, 1, 20), "older calls keep the Mod");
  expect(runtime.setModuleReverb(0, true, shimmer, 0.5f, 1, 20, 9), "Mod above the range is clamped");
}

void testReverbDecayPublicationDuringAudio() {
  hook_keys::NativeEngineRuntime runtime(48000, 128);
  hook_keys::ModuleConfig module;
  module.enabled = true;
  module.gainLinear = 0.12f;
  expect(runtime.setModuleConfig(7, module), "enable synth for concurrent Decay test");
  expect(runtime.setModuleReverb(7, true, 2, 0.4f), "prepare initial concurrent reverb");
  expect(runtime.sendMidi(0, 0x90, 64, 80), "hold synth while preparing new decay versions");
  std::atomic<bool> done{false};
  std::atomic<unsigned> blocks{0};
  std::atomic<bool> sounded{false};
  std::thread audio([&] {
    std::array<float, 256> output{};
    while (!done.load()) {
      runtime.renderInterleaved(output.data(), 128, 2);
      for (const auto sample : output) {
        expect(std::isfinite(sample), "concurrent Decay never produces invalid samples");
        if (std::abs(sample) > 0.0001f) sounded.store(true);
      }
      blocks.fetch_add(1);
      std::this_thread::yield();
    }
  });
  for (int step = 0; step < 32; ++step) {
    expect(runtime.setModuleReverb(7, true, step % 4, 0.4f, 0.1f + (step % 7) * 0.15f),
        "publish a new IR while the old one is rendering");
    expect(runtime.setModuleGainDb(7, -12), "gain does not re-prepare a retired IR");
    if (step % 4 == 0) expect(runtime.setModuleReverb(7, false, step % 4, 0.4f), "bypass releases the pinned IR safely");
  }
  done.store(true);
  audio.join();
  expect(blocks.load() > 0, "concurrent rendering actually ran during preparation");
  expect(sounded.load(), "concurrent test must exercise a sounding convolver, not disabled modules");
}

void testRejectedReverbDecayRestoresCache() {
  hook_keys::NativeEngineRuntime actual(48000, 128), reference(48000, 128);
  hook_keys::ModuleConfig module;
  module.enabled = true;
  module.gainLinear = 0.12f;
  for (auto* runtime : {&actual, &reference}) {
    expect(runtime->setModuleConfig(7, module), "enable synth for rejected Decay test");
    expect(runtime->setModuleReverb(7, true, 2, 1, 1), "prepare original Hall for rejected Decay test");
  }
  bool full = false;
  for (int i = 0; i < 100000; ++i) {
    const bool accepted = actual.setTempo(120);
    expect(accepted == reference.setTempo(120), "fill matching command queues");
    if (!accepted) { full = true; break; }
  }
  expect(full, "test reaches a full command queue");
  expect(!actual.setModuleReverb(7, true, 2, 1, 0.1f), "full queue rejects Decay after preparation");
  std::array<float, 256> a{}, b{};
  actual.renderInterleaved(a.data(), 128, 2);
  reference.renderInterleaved(b.data(), 128, 2);
  expect(actual.sendMidi(0, 0x90, 64, 80) && reference.sendMidi(0, 0x90, 64, 80), "play after rejected Decay");
  double energy = 0;
  for (int block = 0; block < 200; ++block) {
    actual.renderInterleaved(a.data(), 128, 2);
    reference.renderInterleaved(b.data(), 128, 2);
    for (std::size_t i = 0; i < a.size(); ++i) {
      expect(std::abs(a[i] - b[i]) < 1e-6f, "rejected Decay restores the cached original IR even before first audio");
      energy += std::abs(a[i]);
    }
  }
  expect(energy > 0.1, "rejected Decay comparison contains audible wet output");
}

void testReverbImpulseSelection() {
  const auto renderTail = [](std::uint8_t impulse) {
    hook_keys::ModuleEffects effects;
    effects.prepare(48000.0);
    hook_keys::ModuleEffectsConfig config;
    config.reverb.enabled = true;
    config.reverb.mix = 1.0f;
    config.reverb.impulse = impulse;
    effects.prepareFor(config);
    effects.setConfig(config, 120.0f);
    std::vector<float> left(8192, 0.0f), right(8192, 0.0f);
    left[0] = right[0] = 1.0f;
    effects.process(left.data(), right.data(), left.size());
    return left;
  };
  const auto room1 = renderTail(0);
  const auto hall1 = renderTail(2);
  bool differs = false;
  for (std::size_t index = 0; index < room1.size(); ++index) {
    if (std::abs(room1[index] - hall1[index]) > 1e-6f) { differs = true; break; }
  }
  expect(differs, "Room 1 and Hall 1 use different convolution impulses");
  expect(room1 == renderTail(0), "the same IR produces a deterministic convolution tail");
}

// A cauda longa do convolvedor é calculada aos poucos ao longo do período
// seguinte; o resultado precisa continuar sendo exatamente a convolução, com
// qualquer tamanho de bloco e também depois de clearHistory().
void testTwoStageConvolverMatchesDirectConvolution() {
  std::uint32_t seed = 0x1234567u;
  const auto random = [&seed] {
    seed = seed * 1664525u + 1013904223u;
    return static_cast<float>(seed >> 8) / 8388608.0f - 1.0f;
  };
  std::vector<float> impulse(700);
  for (auto& sample : impulse) sample = random() * 0.1f;
  fftconvolver::TwoStageFFTConvolver convolver;
  expect(convolver.init(8, 32, impulse.data(), impulse.size()), "two-stage convolver accepts the test IR");

  std::vector<float> input(3000);
  for (auto& sample : input) sample = random();
  const std::size_t clearAt = 1700;
  std::vector<float> output(input.size(), 0.0f);
  std::size_t position = 0;
  std::size_t chunkSeed = 7;
  while (position < input.size()) {
    if (position == clearAt) convolver.clearHistory();
    chunkSeed = (chunkSeed * 31 + 11) % 97;
    auto chunk = std::min<std::size_t>(1 + chunkSeed, input.size() - position);
    if (position < clearAt) chunk = std::min(chunk, clearAt - position);
    convolver.process(input.data() + position, output.data() + position, chunk);
    position += chunk;
  }

  double worst = 0.0;
  for (std::size_t frame = 0; frame < input.size(); ++frame) {
    // Depois do clearHistory() o que veio antes vale silêncio.
    const std::size_t start = frame >= clearAt ? clearAt : 0;
    double expected = 0.0;
    for (std::size_t tap = 0; tap < impulse.size() && tap + start <= frame; ++tap) {
      expected += static_cast<double>(impulse[tap]) * input[frame - tap];
    }
    worst = std::max(worst, std::abs(expected - output[frame]));
  }
  expect(worst < 1e-3, "sliced two-stage convolution equals the direct convolution");
}

// Delay e Reverb desligados guardavam o som antigo e o tocavam de novo ao
// serem religados; o panic tampouco pode deixar eco voltar.
void testReenabledEffectsDoNotReplayOldAudio() {
  const auto ghostPeak = [](auto enable, bool panicInstead) {
    hook_keys::ModuleEffects effects;
    effects.prepare(48000.0);
    hook_keys::ModuleEffectsConfig config;
    enable(config, true);
    effects.prepareFor(config);
    effects.setConfig(config, 120.0f);
    std::vector<float> left(256), right(256);
    const auto run = [&](int blocks, bool impulse) {
      float peak = 0.0f;
      for (int block = 0; block < blocks; ++block) {
        std::fill(left.begin(), left.end(), 0.0f);
        std::fill(right.begin(), right.end(), 0.0f);
        if (impulse && block == 0) {
          std::fill_n(left.begin(), 64, 0.8f);
          std::fill_n(right.begin(), 64, 0.8f);
        }
        effects.process(left.data(), right.data(), left.size());
        for (const auto sample : left) peak = std::max(peak, std::abs(sample));
      }
      return peak;
    };
    expect(run(20, true) > 0.01f, "the effect is audible before it is turned off");
    if (panicInstead) {
      effects.reset();
    } else {
      enable(config, false);
      effects.setConfig(config, 120.0f);
      run(400, false);
      enable(config, true);
      effects.prepareFor(config);
      effects.setConfig(config, 120.0f);
    }
    return run(200, false);
  };
  const auto delay = [](hook_keys::ModuleEffectsConfig& config, bool on) {
    config.delay.enabled = on;
    config.delay.mix = 0.5f;
    config.delay.feedback = 0.6f;
    config.delay.delayMs = 500.0f;
  };
  const auto reverb = [](hook_keys::ModuleEffectsConfig& config, bool on) {
    config.reverb.enabled = on;
    config.reverb.impulse = 2;
    config.reverb.mix = 0.5f;
  };
  expect(ghostPeak(delay, false) < 0.0001f, "Delay turned on again starts silent, without old echoes");
  expect(ghostPeak(reverb, false) < 0.0001f, "Reverb turned on again starts silent, without the old tail");
  expect(ghostPeak(delay, true) < 0.0001f, "panic silences the Delay without zeroing it in the callback");
  expect(ghostPeak(reverb, true) < 0.0001f, "panic silences the Reverb tail");
}

// A linha do Delay e o IR do Reverb nascem em setModuleConfig, na thread de
// controle: pelo motor, os dois continuam soando assim que ligados.
void testEngineReverbAndDelayThroughConfig() {
  class ImpulseSynth final : public hook_keys::ModuleSynth {
  public:
    void noteOn(std::uint8_t, std::uint8_t) noexcept override { pending_ = true; }
    void noteOff(std::uint8_t) noexcept override {}
    void controlChange(std::uint8_t, std::uint8_t) noexcept override {}
    void pitchBend(std::uint16_t) noexcept override {}
    void allNotesOff() noexcept override {}
    void renderAdd(float* left, float* right, std::size_t frames, float gain) noexcept override {
      if (!pending_ || frames == 0) return;
      left[0] += 0.5f * gain;
      right[0] += 0.5f * gain;
      pending_ = false;
    }
  private:
    bool pending_ = false;
  };
  const auto tailEnergy = [](auto enable) {
    ImpulseSynth synth;
    hook_keys::HookKeysEngine::SynthModules modules{};
    modules[0] = &synth;
    hook_keys::HookKeysEngine engine(modules);
    hook_keys::ModuleConfig config;
    config.midiInputSlot = hook_keys::kAllMidiInputs;
    enable(config.effects);
    expect(engine.setModuleConfig(0, config), "engine accepts the effect config");
    expect(engine.enqueueMidi({0x90, 60, 100, 0, 0}), "engine queues the note");
    std::vector<float> left(128), right(128);
    double energy = 0.0;
    for (int block = 0; block < 400; ++block) {
      engine.render(left.data(), right.data(), left.size());
      if (block == 0) continue;
      for (const auto sample : left) energy += std::abs(sample);
    }
    return energy;
  };
  expect(tailEnergy([](hook_keys::ModuleEffectsConfig& effects) {
    effects.reverb.enabled = true;
    effects.reverb.impulse = 3;
    effects.reverb.mix = 1.0f;
  }) > 0.01, "Reverb enabled through the engine renders its tail");
  expect(tailEnergy([](hook_keys::ModuleEffectsConfig& effects) {
    effects.delay.enabled = true;
    effects.delay.delayMs = 100.0f;
    effects.delay.feedback = 0.5f;
    effects.delay.mix = 0.5f;
  }) > 0.01, "Delay enabled through the engine renders its echoes");
}

// Drawbar fechado não é renderizado e suas vozes não andavam: a nota solta
// nunca terminava (o Organ nunca ficava ocioso) e voltava ao abrir o drawbar.
void testClosedOrganDrawbarDoesNotKeepReleasedVoices() {
  hook_keys::OrganModule organ(48000.0, 512);
  expect(organ.loadVoice(0, "assets/hook-b3/drawbar-0.sf2"), "Organ loads the 16' drawbar");
  expect(organ.loadVoice(2, "assets/hook-b3/drawbar-2.sf2"), "Organ loads the 8' drawbar");
  for (std::size_t index = 0; index < hook_keys::OrganModule::kDrawbarCount; ++index) {
    organ.setDrawbarPosition(index, index == 2 ? 8 : 0);
  }
  std::vector<float> left(512), right(512);
  const auto render = [&](double seconds) {
    float peak = 0.0f;
    for (int block = 0; block < static_cast<int>(48000.0 * seconds / 512.0); ++block) {
      organ.beginBlock();
      std::fill(left.begin(), left.end(), 0.0f);
      std::fill(right.begin(), right.end(), 0.0f);
      organ.renderAdd(left.data(), right.data(), left.size(), 1.0f);
      for (const auto sample : left) peak = std::max(peak, std::abs(sample));
    }
    return peak;
  };
  organ.beginBlock();
  organ.noteOn(60, 127);
  expect(render(0.5) > 0.001f, "the open 8' drawbar sounds");
  organ.noteOff(60);
  render(5.0);
  expect(!organ.hasActiveVoices(), "released notes of a closed drawbar do not stay alive");
  organ.setDrawbarPosition(0, 8);
  expect(render(1.0) < 0.0001f, "opening a drawbar later does not bring back an old note");
}

void testOrganCabinetImpulseSelection() {
  const auto render = [](bool rotaryOn) {
    hook_keys::ModuleEffects effects;
    effects.prepare(48000.0, true);
    hook_keys::ModuleEffectsConfig config;
    config.rotary.cabinetEnabled = true;
    config.rotary.enabled = true;
    config.rotary.organRotor = true;
    // Off (freio) usa o IR do gabinete parado; Slow usa o IR girando.
    config.rotary.speed = rotaryOn ? 1 : 0;
    config.rotary.depth = 0.0f;
    effects.setConfig(config, 120.0f);
    std::vector<float> left(2048, 0.0f), right(2048, 0.0f);
    left[0] = right[0] = 1.0f;
    effects.process(left.data(), right.data(), left.size());
    return left;
  };
  const auto rotaryOff = render(false);
  const auto rotaryOn = render(true);
  expect(rotaryOff != rotaryOn, "Organ selects the Rotary Off and Rotary On cabinet IRs");
  expect(std::any_of(rotaryOff.begin(), rotaryOff.end(), [](float value) { return std::abs(value) > 0.0001f; }),
      "Rotary Off cabinet produces audio");
}

// Off no Organ: os rotores freiam e o giro sai do som junto. Parado, o tom
// fica firme e no mesmo nível da entrada, sem coloração do rotor.
void testOrganRotaryOffIsTransparent() {
  constexpr double rate = 48000.0;
  constexpr std::size_t block = 240;
  hook_keys::ModuleEffects effects;
  effects.prepare(rate, true);
  hook_keys::ModuleEffectsConfig config;
  config.rotary = {true, 2, 0.67f, 6.2f, 1.2f, 1.0f, 1.0f};
  config.rotary.organRotor = true;
  effects.setConfig(config, 120);
  std::array<float, block> left{}, right{};
  std::size_t n = 0;
  const auto run = [&](std::size_t blocks, double& lowest, double& highest) {
    lowest = 1.0; highest = 0.0;
    for (std::size_t b = 0; b < blocks; ++b, ++n) {
      for (std::size_t i = 0; i < block; ++i) {
        left[i] = right[i] = static_cast<float>(0.15 * std::sin((n * block + i) * 4000.0 * 6.283185307179586 / rate));
      }
      effects.process(left.data(), right.data(), block);
      double power = 0.0;
      for (float value : left) power += value * value;
      power /= block;
      lowest = std::min(lowest, power);
      highest = std::max(highest, power);
    }
  };
  double lowest = 0.0, highest = 0.0;
  run(400, lowest, highest);
  expect(10.0 * std::log10(highest / lowest) > 3.0, "organ Fast really moves the horn");
  config.rotary.speed = 0;
  effects.setConfig(config, 120);
  run(1600, lowest, highest); // 8 s de frenagem
  run(200, lowest, highest);
  expect(10.0 * std::log10(highest / lowest) < 0.1, "organ rotary Off leaves a steady tone");
  const double inputPower = 0.15 * 0.15 / 2.0;
  expect(std::abs(10.0 * std::log10(highest / inputPower)) < 0.3, "organ rotary Off keeps the input level");
}

// O gabinete do Organ é um filtro fixo: metade do sinal sai com metade do
// nível. Um ganho automático (que comprime e respira) quebraria isso.
void testOrganCabinetHasFixedGain() {
  const auto render = [](float amplitude) {
    hook_keys::ModuleEffects effects;
    effects.prepare(48000.0, true);
    hook_keys::ModuleEffectsConfig config;
    config.rotary.cabinetEnabled = true;
    config.rotary.enabled = true;
    config.rotary.organRotor = true;
    config.rotary.speed = 0;
    config.rotary.depth = 0.0f;
    effects.setConfig(config, 120.0f);
    std::vector<float> left(48000), right(48000);
    for (std::size_t i = 0; i < left.size(); ++i) {
      const auto envelope = i < 24000 ? 1.0f : 0.25f;
      left[i] = right[i] = amplitude * envelope * static_cast<float>(std::sin(6.283185307179586 * 220.0 * i / 48000.0));
    }
    effects.process(left.data(), right.data(), left.size());
    double early = 0.0, late = 0.0;
    for (std::size_t i = 18000; i < 24000; ++i) early += left[i] * left[i];
    for (std::size_t i = 42000; i < 48000; ++i) late += left[i] * left[i];
    return std::sqrt(late / early);
  };
  expect(std::abs(render(0.4f) - 0.25) < 0.01, "organ cabinet keeps a quieter passage quieter");
}

// Mono: tocar a próxima nota com a anterior ainda no release não pode estalar.
// A voz segue (fase, filtro, envelope) e a troca não tem mais agudos que o
// ataque normal do preset, seja qual for o ponto da onda na hora da troca.
void testCatSynthMonoRetriggerIsSmooth() {
  using hook_keys::CatSynth;
  struct HighPass { float x1 = 0, y1 = 0; float run(float x) { const float y = .7f * (y1 + x - x1); x1 = x; y1 = y; return y; } };
  const auto treble = [](const std::vector<float>& values, std::size_t from, std::size_t to) {
    HighPass first, second;
    float result = 0.0f;
    for (std::size_t i = 0; i < to; ++i) {
      const float value = std::abs(second.run(first.run(values[i])));
      if (i >= from) result = std::max(result, value);
    }
    return result;
  };
  auto patch = CatSynth::factory(0); // Sine moog, mono de fábrica
  patch[CatSynth::noise] = 0;
  expect(patch[CatSynth::mono] >= .5f, "Sine moog is a mono preset");
  float worst = 0.0f;
  for (int gap = 0; gap <= 40; ++gap) {
    CatSynth synth(48000.0);
    synth.configure(patch, 0.f, 0);
    std::vector<float> left(28800, 0.0f), right(28800, 0.0f);
    const std::size_t off = 14400, on = off + static_cast<std::size_t>(gap) * 48;
    synth.beginBlock();
    synth.midi(0x90, 36, 100);
    synth.render(left.data(), right.data(), off);
    synth.midi(0x80, 36, 0);
    if (on > off) synth.render(left.data() + off, right.data() + off, static_cast<unsigned>(on - off));
    synth.midi(0x90, 43, 100);
    synth.render(left.data() + on, right.data() + on, static_cast<unsigned>(left.size() - on));
    CatSynth fresh(48000.0);
    fresh.configure(patch, 0.f, 0);
    std::vector<float> freshLeft(4800, 0.0f), freshRight(4800, 0.0f);
    fresh.beginBlock();
    fresh.midi(0x90, 43, 100);
    fresh.render(freshLeft.data(), freshRight.data(), 4800);
    const float reference = std::max({treble(freshLeft, 0, 1440), treble(left, 7200, off), 1.0e-9f});
    worst = std::max(worst, treble(left, on - 288, on + 288) / reference);
  }
  expect(worst < 2.0f, "a mono note played over the previous release does not click");
}

// Bronze Synth: ON/OFF de cada OSC silencia só aquele oscilador (o Level e o
// nível dos outros ficam iguais) e o Glide Auto só desliza em legato.
void testCatSynthOscillatorSwitchAndAutoGlide() {
  using hook_keys::CatSynth;
  auto patch = CatSynth::factory(0);
  patch[CatSynth::mono] = 1; patch[CatSynth::noise] = 0; patch[CatSynth::lfoPitch] = 0; patch[CatSynth::lfoFilter] = 0;
  patch[CatSynth::attack] = 0; patch[CatSynth::sustain] = 1; patch[CatSynth::release] = 0.006f; patch[CatSynth::spread] = 0;
  for (unsigned osc = 0; osc < 3; ++osc) { patch[osc * 4] = 0; patch[osc * 4 + 1] = 1; patch[osc * 4 + 2] = 0; patch[osc * 4 + 3] = 0; }
  const auto render = [&](float glide, unsigned options, bool legato) {
    auto p = patch;
    p[CatSynth::glide] = glide;
    CatSynth synth(48000.0);
    synth.configure(p, 0.f, options);
    std::vector<float> left(48000, 0.0f), right(48000, 0.0f);
    synth.beginBlock();
    synth.midi(0x90, 48, 100);
    synth.render(left.data(), right.data(), 12000);
    if (!legato) {
      synth.midi(0x80, 48, 0);
      synth.render(left.data() + 12000, right.data() + 12000, 12000);
    }
    synth.midi(0x90, 72, 100);
    synth.render(left.data() + 24000, right.data() + 24000, 24000);
    return std::vector<float>(left.begin() + 24000, left.begin() + 26400);
  };
  const auto rms = [](const std::vector<float>& values) {
    double sum = 0.0;
    for (float value : values) sum += static_cast<double>(value) * value;
    return std::sqrt(sum / static_cast<double>(values.size()));
  };
  const auto all = rms(render(0.f, 0, true));
  const auto two = rms(render(0.f, CatSynth::oscillatorOff << 2, true));
  const auto none = rms(render(0.f, 7, true));
  expect(std::abs(two / all - 2.0 / 3.0) < 0.02, "turning one OSC off removes only its share of the sound");
  expect(none < 1.0e-6, "with every OSC off the synth is silent");
  const auto snap = render(0.f, 0, false);
  expect(render(0.3f, 0, false) != snap, "normal Glide slides from the last note even after release");
  // Auto: a nota começa 2 semitons abaixo e chega na nota tocada, em Mono e Poly.
  const auto scoop = [&](float mono) {
    auto p = patch;
    p[CatSynth::glide] = 0.f; p[CatSynth::mono] = mono;
    CatSynth synth(48000.0);
    synth.configure(p, 0.f, CatSynth::glideAuto);
    std::vector<float> left(48000, 0.0f), right(48000, 0.0f);
    synth.beginBlock();
    synth.midi(0x90, 69, 100);
    synth.render(left.data(), right.data(), 48000);
    // Frequência pelo primeiro período completo a partir de start.
    const auto pitch = [&](std::size_t start) {
      std::vector<double> up;
      for (std::size_t i = start + 1; i < left.size() && up.size() < 3; ++i)
        if (left[i - 1] < 0 && left[i] >= 0) up.push_back(i - 1 + left[i - 1] / (left[i - 1] - left[i]));
      return up.size() < 3 ? 0.0 : 48000.0 / (up[2] - up[1]);
    };
    return std::make_pair(pitch(0), pitch(40000));
  };
  for (float mono : {1.f, 0.f}) {
    const auto [start, end] = scoop(mono);
    expect(std::abs(start - 392.0) < 2.0, "Auto Glide holds 2 semitones below at the start");
    expect(std::abs(end - 440.0) <= 1.0, "Auto Glide reaches the played note");
  }
}

// O Leslie do Organ fica antes do fader: um sinal quente (todos os drawbars
// passam de 1) não pode saturar ali, senão o volume baixo não limpa o som.
void testOrganRotaryStaysLinearWhenHot() {
  const auto gainAt = [](float amplitude) {
    hook_keys::ModuleEffects effects;
    effects.prepare(48000.0, true);
    hook_keys::ModuleEffectsConfig config;
    config.rotary = {true, 2, 0.67f, 6.2f, 1.2f, 0.0f, 1.0f};
    config.rotary.organRotor = true;
    config.rotary.cabinetEnabled = true;
    effects.setConfig(config, 120);
    std::vector<float> left(48000), right(48000);
    for (std::size_t i = 0; i < left.size(); ++i)
      left[i] = right[i] = amplitude * static_cast<float>(std::sin(6.283185307179586 * 220.0 * i / 48000.0));
    effects.process(left.data(), right.data(), left.size());
    double energy = 0.0;
    for (std::size_t i = 24000; i < left.size(); ++i) energy += left[i] * left[i];
    return std::sqrt(energy / 24000.0) / amplitude;
  };
  expect(std::abs(20.0 * std::log10(gainAt(2.5f) / gainAt(0.05f))) < 0.05,
      "organ rotary and cabinet stay linear with a hot full-registration signal");
}

// O de-click da saída só pode agir num salto de verdade. Num agudo a diferença
// entre amostras vizinhas é grande; tratá-la como salto fazia cada passo de um
// knob estalar em qualquer timbre.
void testEffectDeclickKeepsTrebleClean() {
  const auto render = [](bool edit) {
    hook_keys::ModuleEffects effects;
    effects.prepare(48000.0, false);
    hook_keys::ModuleEffectsConfig config;
    effects.setConfig(config, 120.0f);
    std::vector<float> output;
    std::array<float, 256> left{}, right{};
    for (int block = 0; block < 60; ++block) {
      if (edit && block == 30) {
        config.delay.enabled = true; // Mix 0: nada muda no som.
        config.delay.mix = 0.0f;
        effects.setConfig(config, 120.0f);
      }
      for (std::size_t i = 0; i < left.size(); ++i)
        left[i] = right[i] = 0.5f * static_cast<float>(std::sin(6.283185307179586 * 4000.0 * (block * 256 + i) / 48000.0));
      effects.process(left.data(), right.data(), left.size());
      output.insert(output.end(), left.begin(), left.end());
    }
    return output;
  };
  const auto reference = render(false), edited = render(true);
  float worst = 0.0f;
  for (std::size_t i = 0; i < reference.size(); ++i) worst = std::max(worst, std::abs(reference[i] - edited[i]));
  expect(worst < 0.002f, "a silent parameter edit leaves a playing treble tone untouched");
}

// Pontos livres da curva de velocity: a grade padrão continua idêntica e os
// pontos movidos na horizontal mudam onde cada trecho da curva começa.
void testVelocityCurveFreePoints() {
  const std::array<std::uint8_t, 5> linear{0, 32, 64, 96, 127}, grid{0, 32, 64, 96, 127};
  for (int velocity = 0; velocity <= 127; velocity += 9) {
    const float position = velocity * 4.0f / 127.0f;
    const auto lower = static_cast<std::size_t>(std::min(3.0f, std::floor(position)));
    const float old = linear[lower] + (static_cast<float>(linear[lower + 1]) - linear[lower]) * (position - lower);
    expect(std::abs(hook_keys::mapVelocityCurve(static_cast<float>(velocity), linear, grid) - old) < 1e-4f,
        "the default grid keeps the old velocity mapping");
  }
  const std::array<std::uint8_t, 5> outputs{20, 60, 100, 120, 127}, inputs{0, 10, 40, 100, 127};
  expect(std::abs(hook_keys::mapVelocityCurve(10.0f, outputs, inputs) - 60.0f) < 1e-4f, "a moved point is reached at its own input");
  expect(std::abs(hook_keys::mapVelocityCurve(25.0f, outputs, inputs) - 80.0f) < 1e-4f, "between free points the curve is linear");
  expect(std::abs(hook_keys::mapVelocityCurve(127.0f, outputs, inputs) - 127.0f) < 1e-4f, "the last point closes the curve");
  std::array<std::uint8_t, 5> crossed{50, 20, 90, 60, 200};
  hook_keys::normalizeVelocityInputs(crossed);
  expect(crossed == std::array<std::uint8_t, 5>{50, 50, 90, 90, 127}, "free points never cross each other");
}

// Pedal Noise: pisar e soltar fazem um ruído curto, bem abaixo das notas, e
// depois o gerador volta a ficar parado.
void testPedalNoiseIsShortAndQuiet() {
  // Gravações reais: o press ao pisar e o release ao soltar; volume em dB, padrão -20.
  const auto render = [](float db, bool down, std::size_t frames) {
    hook_keys::PedalNoise noise;
    noise.prepare(48000.0);
    noise.setGainDb(db);
    std::vector<float> left(frames, 0.0f), right(frames, 0.0f);
    noise.trigger(down);
    noise.renderAdd(left.data(), right.data(), frames);
    return std::make_pair(left, noise.active());
  };
  const auto peak = [](const std::vector<float>& values) {
    float result = 0.0f;
    for (float value : values) result = std::max(result, std::abs(value));
    return result;
  };
  hook_keys::PedalNoise idle;
  idle.prepare(48000.0);
  std::vector<float> left(4800, 0.0f), right(4800, 0.0f);
  idle.renderAdd(left.data(), right.data(), left.size());
  expect(std::all_of(left.begin(), left.end(), [](float v) { return v == 0.0f; }), "pedal noise is silent until the pedal moves");
  const auto [press, pressActive] = render(0.0f, true, 48000 * 3);
  const auto [release, releaseActive] = render(0.0f, false, 48000);
  expect(peak(release) > 0.02f && peak(release) < 0.3f && !releaseActive, "releasing the pedal plays its short recording");
  expect(peak(press) > 0.02f && peak(press) < 0.3f && !pressActive, "pressing the pedal plays its recording and ends by itself");
  expect(!std::equal(release.begin(), release.end(), press.begin()), "pressing and releasing the pedal play different recordings");
  expect(hook_keys::ModuleConfig{}.pedalNoiseDb == -21.0f, "the pedal noise volume starts at -21 dB");
  const float quieter = peak(render(-22.0f, true, 48000 * 3).first) / peak(press);
  expect(std::abs(quieter - std::pow(10.0f, -22.0f / 20.0f)) < 0.01f, "-22 dB lowers the pedal noise by 22 dB");
  expect(std::abs(peak(render(6.0f, false, 48000).first) / peak(release) - 1.995f) < 0.05f, "the pedal volume follows the dB setting");
  expect(peak(render(-60.0f, true, 48000).first) == 0.0f, "-60 dB silences the pedal noise");
  // Um novo toque abafa o anterior em ~80 ms e o som termina sozinho.
  hook_keys::PedalNoise noise;
  noise.prepare(48000.0);
  std::vector<float> l(48000 * 2, 0.0f), r(48000 * 2, 0.0f);
  noise.trigger(true);
  noise.renderAdd(l.data(), r.data(), 4800);
  noise.trigger(false);
  noise.renderAdd(l.data() + 4800, r.data() + 4800, 48000);
  expect(!noise.active(), "a new pedal movement fades the previous noise and both end by themselves");
}

// Release Noise: cada tecla solta toca o barulho do abafador no volume do
// amplificador da nota e no volume do módulo; acordes somam cópias.
void testReleaseNoisePlaysPerNoteOff() {
  const auto peak = [](const std::vector<float>& values) {
    float result = 0.0f;
    for (float value : values) result = std::max(result, std::abs(value));
    return result;
  };
  const auto render = [](float db, std::vector<float> amps, std::size_t frames) {
    hook_keys::ReleaseNoise noise;
    noise.prepare(48000.0);
    noise.setGainDb(db);
    for (float amp : amps) noise.trigger(amp);
    std::vector<float> left(frames, 0.0f), right(frames, 0.0f);
    noise.renderAdd(left.data(), right.data(), frames);
    return std::make_pair(left, noise.active());
  };
  hook_keys::ReleaseNoise idle;
  idle.prepare(48000.0);
  std::vector<float> l(4800, 0.0f), r(4800, 0.0f);
  idle.renderAdd(l.data(), r.data(), l.size());
  expect(std::all_of(l.begin(), l.end(), [](float v) { return v == 0.0f; }) && !idle.active(), "release noise is silent until a key is released");
  const auto [full, fullActive] = render(0.0f, {1.0f}, 48000 * 3);
  expect(peak(full) > 0.02f && peak(full) < 0.5f && !fullActive, "a note off plays the release recording and it ends by itself");
  expect(hook_keys::ModuleConfig{}.releaseNoiseDb == -33.0f && !hook_keys::ModuleConfig{}.releaseNoise, "release noise starts off at -33 dB");
  expect(std::abs(peak(render(-22.0f, {1.0f}, 48000 * 3).first) / peak(full) - std::pow(10.0f, -22.0f / 20.0f)) < 0.01f,
      "the release noise volume follows the dB setting");
  expect(std::abs(peak(render(0.0f, {0.25f}, 48000 * 3).first) / peak(full) - 0.25f) < 0.01f,
      "a softer note gives a softer release noise (the timbre amplifier gain)");
  expect(peak(render(0.0f, {0.0f}, 48000).first) == 0.0f && peak(render(-60.0f, {1.0f}, 48000).first) == 0.0f,
      "no amplifier gain or -60 dB keep the release noise silent");
  expect(std::abs(peak(render(0.0f, {1.0f, 1.0f, 1.0f}, 48000 * 3).first) / peak(full) - std::sqrt(3.0f)) < 0.03f,
      "keys released together add their power, not three aligned copies");
  // Sem estalo: a gravação crua começa em 0,19; a subida parte do silêncio.
  expect(std::abs(full[0]) < 0.0001f && std::abs(full[24]) < 0.02f, "release noise starts from silence");
  // Todas as cópias ocupadas: a reaproveitada não salta.
  hook_keys::ReleaseNoise busy;
  busy.prepare(48000.0);
  std::vector<float> busyLeft(240, 0.0f), busyRight(240, 0.0f);
  float last = 0.0f, jump = 0.0f, natural = 0.0f;
  for (int key = 0; key < 60; ++key) {
    busy.trigger(1.0f);
    std::fill(busyLeft.begin(), busyLeft.end(), 0.0f);
    std::fill(busyRight.begin(), busyRight.end(), 0.0f);
    busy.renderAdd(busyLeft.data(), busyRight.data(), busyLeft.size());
    jump = std::max(jump, std::abs(busyLeft[0] - last));
    for (std::size_t i = 1; i < busyLeft.size(); ++i) natural = std::max(natural, std::abs(busyLeft[i] - busyLeft[i - 1]));
    last = busyLeft.back();
  }
  expect(jump <= natural * 1.5f, "reusing a busy release noise voice does not click");
  const auto [many, manyActive] = render(0.0f, std::vector<float>(40, 0.1f), 48000 * 3);
  expect(peak(many) <= peak(full) * 16 * 0.1f + 0.01f && !manyActive, "many released keys reuse a bounded set of voices");
}

// Módulo mudo: só os ruídos do pedal e da tecla aparecem na saída.
class SilentSynth final : public hook_keys::ModuleSynth {
public:
  void noteOn(std::uint8_t, std::uint8_t) noexcept override {}
  void noteOff(std::uint8_t) noexcept override {}
  void controlChange(std::uint8_t, std::uint8_t) noexcept override {}
  void pitchBend(std::uint16_t) noexcept override {}
  void allNotesOff() noexcept override {}
  void renderAdd(float*, float*, std::size_t, float) noexcept override {}
};

void testReleaseNoisePlaysWithTheSustainPedalDown() {
  SilentSynth synth;
  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[0] = &synth;
  hook_keys::HookKeysEngine engine(modules);
  hook_keys::ModuleConfig config;
  config.midiInputSlot = hook_keys::kAllMidiInputs;
  config.releaseNoise = true;
  config.releaseNoiseDb = 0.0f;
  expect(engine.setModuleConfig(0, config), "enable Release Noise");
  const auto peak = [&](int blocks) {
    std::vector<float> left(256), right(256);
    float result = 0.0f;
    for (int block = 0; block < blocks; ++block) {
      engine.render(left.data(), right.data(), left.size());
      for (float value : left) result = std::max(result, std::abs(value));
    }
    return result;
  };
  const auto send = [&](std::uint8_t status, std::uint8_t a, std::uint8_t b) { expect(engine.enqueueMidi({status, a, b, 0, 0}), "queue MIDI"); };
  send(0x90, 60, 100);
  expect(peak(20) == 0.0f, "a note on makes no release noise");
  send(0x80, 60, 0);
  expect(peak(400) > 0.05f, "a note off with the pedal up plays the release noise");
  send(0xb0, 64, 127);
  send(0x90, 60, 100);
  send(0x80, 60, 0);
  expect(peak(4) > 0.02f, "a note off with the pedal down also plays the release noise");
  (void)peak(400);
  send(0xb0, 64, 0);
  expect(peak(100) == 0.0f, "lifting the pedal is not a key release");
  send(0x90, 60, 100);
  send(0x80, 60, 0);
  expect(peak(4) > 0.02f, "the release noise keeps playing with the pedal up");
  config.releaseNoise = false;
  expect(engine.setModuleConfig(0, config), "disable Release Noise");
  (void)peak(20);
  expect(peak(100) == 0.0f, "turning Release Noise off silences what was still ringing");
}

void testPedalNoiseStopsWhenDisabled() {
  hook_keys::NativeEngineRuntime runtime(48000.0, 128);
  hook_keys::ModuleConfig on;
  on.midiInputSlot = hook_keys::kAllMidiInputs;
  on.pedalNoise = true;
  on.pedalNoiseDb = 0.0f;
  auto off = on;
  off.pedalNoise = false;
  std::vector<float> output(256);
  const auto peak = [&](double seconds) {
    float result = 0.0f;
    for (int block = 0; block < static_cast<int>(seconds * 48000.0 / 128.0); ++block) {
      runtime.renderInterleaved(output.data(), 128, 2);
      for (float value : output) result = std::max(result, std::abs(value));
    }
    return result;
  };
  const auto pedal = [&](bool down) { expect(runtime.sendMidi(0, 0xb0, 64, down ? 127 : 0, 0), "queue pedal"); };
  expect(runtime.setModulePerformance(0, on) && runtime.setModuleEnabledMask(1), "enable Pedal Noise");
  (void)peak(0.1);
  pedal(true);
  expect(peak(0.5) > 0.01f, "Pedal Noise plays while it is on");
  expect(runtime.setModulePerformance(0, off), "disable Pedal Noise");
  (void)peak(0.1);
  expect(peak(1.0) < 0.00001f, "turning Pedal Noise off silences the recording that was playing");
  pedal(false); pedal(true);
  expect(peak(1.0) < 0.00001f, "a disabled Pedal Noise ignores the pedal");
  pedal(false);
  (void)peak(0.1);

  // O preset com Pedal Noise ligado sai e entra um com ele desligado. A camada
  // antiga segue recebendo o pedal para soltar as notas, mas sem ruído.
  expect(runtime.setModulePerformance(0, on), "Pedal Noise is on in the first preset");
  (void)peak(0.1);
  expect(runtime.beginPresetTransition(true), "prepare the next preset");
  expect(runtime.setModulePerformance(0, off) && runtime.commitPresetTransition(), "the next preset has Pedal Noise off");
  (void)peak(0.2);
  for (int press = 0; press < 4; ++press) {
    pedal(true);
    expect(peak(0.4) < 0.00001f, "the previous preset does not play its Pedal Noise");
    pedal(false);
    expect(peak(0.4) < 0.00001f, "the previous preset does not play its Pedal Noise on release");
  }

  // Trocar de preset com o pedal pisado não é uma pisada nova.
  pedal(true);
  (void)peak(0.2);
  expect(runtime.beginPresetTransition(true), "prepare a preset with Pedal Noise");
  expect(runtime.setModulePerformance(0, on) && runtime.commitPresetTransition(), "switch with the pedal held");
  expect(peak(0.5) < 0.00001f, "a preset change with the pedal held makes no pedal noise");
  pedal(false);
  expect(peak(0.3) > 0.005f, "the current preset plays its own Pedal Noise");
}

void testBypassedModuleEffectsAreBitTransparent() {
  hook_keys::ModuleEffects effects;
  effects.prepare(48000.0, false);
  hook_keys::ModuleEffectsConfig config;
  config.cutoff.enabled = false;
  config.equalizer.enabled = false;
  config.compressor.enabled = false;
  config.delay.enabled = false;
  config.reverb.enabled = false;
  config.rotary.enabled = false;
  config.rotary.cabinetEnabled = false;
  config.chorus.enabled = false;
  config.autoFader.enabled = false;
  config.tranceGate.enabled = false;
  config.inputGainDb = 0.0f;
  effects.setConfig(config, 120.0f);

  std::vector<float> left(4096), right(4096);
  for (std::size_t index = 0; index < left.size(); ++index) {
    left[index] = 0.37f * std::sin(static_cast<float>(index) * 0.037f);
    right[index] = 0.29f * std::cos(static_cast<float>(index) * 0.053f);
  }
  const auto expectedLeft = left;
  const auto expectedRight = right;
  for (std::size_t offset = 0; offset < left.size(); offset += 256) {
    effects.process(left.data() + offset, right.data() + offset, 256);
  }
  expect(left == expectedLeft && right == expectedRight,
      "all module effects OFF and Gain at 0 dB preserve audio bit for bit");
}

void testWahPhaserAmpProcessing() {
  const auto render = [](const std::function<void(hook_keys::ModuleEffectsConfig&)>& setup,
                         std::vector<float>& left, std::vector<float>& right) {
    hook_keys::ModuleEffects effects;
    effects.prepare(48000.0, false);
    hook_keys::ModuleEffectsConfig config;
    config.cutoff.enabled = false;
    config.equalizer.enabled = false;
    config.reverb.enabled = false;
    config.delay.enabled = false;
    setup(config);
    config.normalize();
    effects.setConfig(config, 120.0f);
    left.assign(48000, 0.0f);
    right.assign(48000, 0.0f);
    for (std::size_t index = 0; index < left.size(); ++index) {
      const auto note = static_cast<float>(index % 12000) / 12000.0f;
      const auto gate = note < 0.6f ? 1.0f - note : 0.0f;
      left[index] = 0.5f * gate * std::sin(static_cast<float>(index) * 2.0f * 3.14159265f * 220.0f / 48000.0f);
      right[index] = 0.5f * gate * std::sin(static_cast<float>(index) * 2.0f * 3.14159265f * 330.0f / 48000.0f);
    }
    const auto dry = left;
    for (std::size_t offset = 0; offset < left.size(); offset += 256) {
      effects.process(left.data() + offset, right.data() + offset, std::min<std::size_t>(256, left.size() - offset));
    }
    float difference = 0.0f, peak = 0.0f;
    bool finite = true;
    for (std::size_t index = 0; index < left.size(); ++index) {
      finite = finite && std::isfinite(left[index]) && std::isfinite(right[index]);
      difference = std::max(difference, std::abs(left[index] - dry[index]));
      peak = std::max(peak, std::max(std::abs(left[index]), std::abs(right[index])));
    }
    return std::array<float, 3>{finite ? 1.0f : 0.0f, difference, peak};
  };
  std::vector<float> left, right;
  auto wah = render([](auto& c) { c.wah = {true, 2.0f, 1.0f, 1.0f, 0.5f, 1.0f}; }, left, right);
  expect(wah[0] == 1.0f && wah[1] > 0.05f && wah[2] < 2.0f, "Wah filters the signal and stays bounded");
  auto phaser = render([](auto& c) { c.phaser = {true, 1.0f, 1.0f, 0.9f, 0.5f}; }, left, right);
  expect(phaser[0] == 1.0f && phaser[1] > 0.05f && phaser[2] < 2.0f, "Phaser moves the notches and stays bounded");
  auto amp = render([](auto& c) { c.amp = {true, 1.0f, 0.5f, 12.0f, 1.0f}; }, left, right);
  expect(amp[0] == 1.0f && amp[1] > 0.05f && amp[2] < 4.0f, "Amp saturates at full Drive and stays bounded");
  auto off = render([](auto& c) {
    c.wah = {false, 2.0f, 1.0f, 1.0f, 0.5f, 1.0f};
    c.phaser = {false, 1.0f, 1.0f, 0.9f, 0.5f};
    c.amp = {false, 1.0f, 0.5f, 12.0f, 1.0f};
  }, left, right);
  expect(off[1] == 0.0f, "Wah, Phaser and Amp OFF are bit transparent");

  hook_keys::NativeEngineRuntime runtime(48000.0, 128);
  expect(runtime.setModuleStompEffects(2, {true, 1.0f, 0.5f, 0.5f, 0.0f, 1.0f}, {true}, {true}),
      "runtime accepts Wah, Phaser and Amp");
  expect(runtime.setModuleStompEffects(6, {true}, {true}, {true}), "Organ accepts Wah, Phaser and Amp");
  auto bad = hook_keys::AmpConfig{};
  bad.drive = std::numeric_limits<float>::quiet_NaN();
  expect(!runtime.setModuleStompEffects(2, {}, {}, bad), "reject non-finite Amp");
  expect(!runtime.setModuleStompEffects(hook_keys::kModuleCount, {}, {}, {}), "reject invalid stomp module");
}

void testGainLimiterHoldsCeiling() {
  constexpr float ceiling = 0.98855309465f; // -0.1 dBFS
  hook_keys::ModuleEffects effects;
  effects.prepare(48000.0, false);
  hook_keys::ModuleEffectsConfig config;
  config.cutoff.enabled = false;
  config.equalizer.enabled = false;
  config.inputGainDb = 12.0f;
  config.gainLimiterEnabled = true;
  effects.setConfig(config, 120.0f);
  std::vector<float> left(48000), right(48000);
  for (std::size_t index = 0; index < left.size(); ++index) {
    left[index] = 0.8f * std::sin(static_cast<float>(index) * 0.057f);
    right[index] = -left[index];
  }
  for (std::size_t offset = 0; offset < left.size(); offset += 256) {
    effects.process(left.data() + offset, right.data() + offset, std::min<std::size_t>(256, left.size() - offset));
  }
  float peak = 0.0f, loud = 0.0f;
  for (std::size_t index = 0; index < left.size(); ++index) {
    peak = std::max(peak, std::max(std::abs(left[index]), std::abs(right[index])));
    if (index > 24000) loud = std::max(loud, std::abs(left[index]));
  }
  expect(peak <= ceiling + 0.000001f, "gain limiter keeps +12 dB of drive at -0.1 dBFS");
  expect(loud > 0.95f, "gain limiter keeps the signal loud right under the ceiling");

  hook_keys::ModuleEffects quiet;
  quiet.prepare(48000.0, false);
  config.inputGainDb = 0.0f;
  quiet.setConfig(config, 120.0f);
  std::vector<float> l(4096), r(4096);
  for (std::size_t index = 0; index < l.size(); ++index) {
    l[index] = 0.37f * std::sin(static_cast<float>(index) * 0.037f);
    r[index] = 0.29f * std::cos(static_cast<float>(index) * 0.053f);
  }
  const auto expectedLeft = l, expectedRight = r;
  quiet.process(l.data(), r.data(), l.size());
  expect(l == expectedLeft && r == expectedRight, "gain limiter leaves audio under -0.1 dBFS untouched");
}

void testOrganCabinetDoesNotBoostResonances() {
  for (const auto rotaryOn : {false, true}) {
    for (const auto frequency : {60.0, 110.0, 440.0, 925.0, 1000.0, 1255.0, 2500.0}) {
      hook_keys::ModuleEffects effects;
      effects.prepare(48000.0, true);
      hook_keys::ModuleEffectsConfig config;
      config.rotary.cabinetEnabled = true;
      config.rotary.enabled = rotaryOn;
      config.rotary.speed = 0;
      config.rotary.depth = 0.0f;
      config.rotary.mix = 0.0f;
      effects.setConfig(config, 120.0f);
      std::vector<float> left(48000), right(48000);
      for (std::size_t index = 0; index < left.size(); ++index) {
        left[index] = right[index] = 0.5f * std::sin(
            2.0 * 3.14159265358979323846 * frequency * static_cast<double>(index) / 48000.0);
      }
      for (std::size_t offset = 0; offset < left.size(); offset += 256) {
        effects.process(left.data() + offset, right.data() + offset,
            std::min<std::size_t>(256, left.size() - offset));
      }
      float peak = 0.0f;
      for (std::size_t index = 40000; index < left.size(); ++index) {
        peak = std::max(peak, std::max(std::abs(left[index]), std::abs(right[index])));
      }
      // Gabinete é um EQ fixo e suave: nenhuma ressonância anasalada passa
      // de +5 dB e nenhuma nota some (-5 dB).
      expect(peak < 0.89f, "Organ cabinet IR keeps its resonances below +5 dB");
      expect(peak > 0.28f, "Organ cabinet keeps every steady note audible");
    }
  }
}

void testVibesPitchModulationAndZeroBypass() {
  hook_keys::ModuleEffects effects;
  effects.prepare(48000.0, false);
  hook_keys::ModuleEffectsConfig config;
  config.cutoff.enabled = false;
  config.equalizer.enabled = false;
  config.loFi = {true, 2.0f, 0.0f, false, -24.0f};
  effects.setConfig(config, 120.0f);

  std::vector<float> left(512), right(512);
  for (std::size_t index = 0; index < left.size(); ++index) {
    left[index] = right[index] = 0.4f * std::sin(
        2.0 * 3.14159265358979323846 * 440.0 * static_cast<double>(index) / 48000.0);
  }
  const auto dry = left;
  effects.process(left.data(), right.data(), left.size());
  expect(left == dry && right == dry, "Vibes Amount zero is a bit-transparent bypass");

  config.loFi.amountSemitones = 1.0f;
  effects.setConfig(config, 120.0f);
  double difference = 0.0;
  std::size_t phaseFrame = left.size();
  for (int block = 0; block < 12; ++block) {
    for (std::size_t index = 0; index < left.size(); ++index, ++phaseFrame) {
      const auto sample = 0.4f * std::sin(
          2.0 * 3.14159265358979323846 * 440.0 * static_cast<double>(phaseFrame) / 48000.0);
      left[index] = right[index] = sample;
    }
    const auto input = left;
    effects.process(left.data(), right.data(), left.size());
    if (block >= 4) {
      for (std::size_t index = 0; index < left.size(); ++index) {
        difference += std::abs(static_cast<double>(left[index] - input[index]));
      }
    }
  }
  expect(difference > 1.0, "Vibes Amount modulates pitch instead of reducing bits");

  hook_keys::ModuleEffects masterBypass;
  masterBypass.prepare(48000.0, false);
  hook_keys::ModuleEffectsConfig bypassConfig;
  bypassConfig.cutoff.enabled = false;
  bypassConfig.equalizer.enabled = false;
  // Mesmo com Amount, vinil e ruído configurados, o OFF mestre do Vibes
  // precisa deixar o caminho completamente transparente.
  bypassConfig.loFi = {false, 2.0f, 1.0f, true, 0.0f};
  masterBypass.setConfig(bypassConfig, 120.0f);
  for (std::size_t index = 0; index < left.size(); ++index) {
    left[index] = right[index] = 0.4f * std::sin(
        2.0 * 3.14159265358979323846 * 440.0 * static_cast<double>(index) / 48000.0);
  }
  const auto masterDry = left;
  masterBypass.process(left.data(), right.data(), left.size());
  expect(left == masterDry && right == masterDry,
      "Vibes OFF disables pitch, vinyl coloration and NoiseRain together");
}

void testOrganFullRegistrationThroughCabinet() {
  hook_keys::OrganModule organ(48000.0, 256);
  for (std::size_t index = 0; index < hook_keys::OrganModule::kDrawbarCount; ++index) {
    expect(organ.loadVoice(index, ("assets/hook-b3/drawbar-" + std::to_string(index) + ".sf2").c_str()),
        "full-registration test loads each Organ drawbar");
    organ.setDrawbarPosition(index, 8);
  }
  organ.setNoVelocitySensitivity(true);
  for (const auto note : {48, 52, 55, 60, 64, 67}) organ.noteOn(note, 127);
  std::vector<float> rawLeft(48000), rawRight(48000);
  for (std::size_t offset = 0; offset < rawLeft.size(); offset += 256) {
    organ.beginBlock();
    organ.renderAdd(rawLeft.data() + offset, rawRight.data() + offset,
        std::min<std::size_t>(256, rawLeft.size() - offset), 1.0f);
  }
  expect(rawLeft == rawRight, "mono Organ drawbars stay identical before stereo effects");
  for (const auto rotaryOn : {false, true}) {
    hook_keys::ModuleEffects effects;
    effects.prepare(48000.0, true);
    hook_keys::ModuleEffectsConfig config;
    config.rotary.cabinetEnabled = true;
    config.rotary.enabled = rotaryOn;
    config.rotary.speed = 2;
    config.rotary.depth = 0.7f;
    config.rotary.mix = 1.0f;
    effects.setConfig(config, 120.0f);
    auto left = rawLeft;
    auto right = rawRight;
    for (std::size_t offset = 0; offset < left.size(); offset += 256) {
      effects.process(left.data() + offset, right.data() + offset,
          std::min<std::size_t>(256, left.size() - offset));
    }
    const auto peak = std::max(
        std::abs(*std::max_element(left.begin(), left.end(), [](float a, float b) { return std::abs(a) < std::abs(b); })),
        std::abs(*std::max_element(right.begin(), right.end(), [](float a, float b) { return std::abs(a) < std::abs(b); })));
    // O gabinete é um EQ fixo (o limitador do módulo cuida dos picos): ele
    // não pode somar mais de 1 dB de pico ao acorde cheio.
    float raw = 0.0f;
    for (float value : rawLeft) raw = std::max(raw, std::abs(value));
    expect(peak < raw * 1.122f, "all nine Organ drawbars and a six-note chord keep headroom through the cabinet");
  }
}

void testIndependentOscillatorVolumes() {
  const auto render = [](float volume1, float volume2, float volume3,
                         bool enabled1, bool enabled2, bool enabled3) {
    hook_keys::AnalogSynthModule synth(48000.0);
    hook_keys::AnalogSynthConfig config;
    config.oscillator1 = 0;
    config.oscillator2 = 3;
    config.oscillator3 = 1;
    config.oscillator1Volume = volume1;
    config.oscillator2Volume = volume2;
    config.oscillator3Volume = volume3;
    config.oscillator1Enabled = enabled1;
    config.oscillator2Enabled = enabled2;
    config.oscillator3Enabled = enabled3;
    config.filterEnvelope = 0.0f;
    config.filterResonance = 0.0f;
    config.lfoDepth = 0.0f;
    expect(synth.setConfig(config), "oscillator volumes enter the realtime config queue");
    synth.beginBlock();
    synth.noteOn(69, 127);
    std::array<float, 1024> left{};
    std::array<float, 1024> right{};
    synth.renderAdd(left.data(), right.data(), left.size(), 1.0f);
    expect(left == right, "oscillator gain reaches both output channels");
    return left;
  };
  const auto energy = [](const auto& samples) {
    double sum = 0.0;
    for (const auto sample : samples) sum += std::abs(sample);
    return sum;
  };
  const auto firstOnly = render(1.0f, 0.8f, 0.7f, true, false, false);
  const auto secondOnly = render(0.8f, 1.0f, 0.7f, false, true, false);
  const auto thirdOnly = render(0.8f, 0.7f, 1.0f, false, false, true);
  expect(energy(firstOnly) > 1.0 && energy(secondOnly) > 1.0 && energy(thirdOnly) > 1.0,
      "each oscillator produces audio alone");
  expect(firstOnly == render(1.0f, 0.0f, 0.0f, true, true, true),
      "enabling a silent OSC 2 does not change OSC 1 gain");
  expect(secondOnly == render(0.0f, 1.0f, 0.0f, true, true, true),
      "enabling a silent OSC 1 does not change OSC 2 gain");
  expect(thirdOnly == render(0.0f, 0.0f, 1.0f, true, true, true),
      "silent OSC 1 and OSC 2 do not change OSC 3 gain");
  const auto firstHalf = energy(render(0.5f, 1.0f, 1.0f, true, false, false));
  const auto secondHalf = energy(render(1.0f, 0.5f, 1.0f, false, true, false));
  const auto thirdHalf = energy(render(1.0f, 1.0f, 0.5f, false, false, true));
  expect(firstHalf > energy(firstOnly) * 0.49 && firstHalf < energy(firstOnly) * 0.53,
      "OSC 1 volume works with the other oscillators switched off");
  expect(secondHalf > energy(secondOnly) * 0.49 && secondHalf < energy(secondOnly) * 0.53,
      "OSC 2 volume works with the other oscillators switched off");
  expect(thirdHalf > energy(thirdOnly) * 0.49 && thirdHalf < energy(thirdOnly) * 0.53,
      "OSC 3 volume works with the other oscillators switched off");
  expect(energy(render(0.0f, 0.0f, 0.0f, true, true, true)) == 0.0,
      "zero volume silences all oscillators");
  expect(energy(render(1.0f, 1.0f, 1.0f, false, false, false)) == 0.0,
      "ON/OFF silences independently of stored volume");
  expect(firstOnly == render(2.0f, -1.0f, -1.0f, true, true, true),
      "volume gains clamp to zero through unity");
}

void testContinuousEffectEditsWithAudio() {
  constexpr double frequency = 997.0;
  for (const double rate : {44100.0, 48000.0}) {
    hook_keys::ModuleEffects bypassed, compressed;
    bypassed.prepare(rate);
    compressed.prepare(rate);
    hook_keys::ModuleEffectsConfig idleConfig, activeConfig;
    activeConfig.compressor.enabled = true;
    activeConfig.compressor.ratio = 1.0f;
    compressed.setConfig(activeConfig, 120.0f);
    std::array<float, 128> dry{}, left{}, right{};
    float previousGain = 1.0f;
    float greatestStep = 0.0f;
    for (int block = 0; block < 40; ++block) {
      for (std::size_t frame = 0; frame < dry.size(); ++frame) {
        const auto t = (block * dry.size() + frame) / rate;
        dry[frame] = static_cast<float>(0.2 * std::cos(6.283185307179586 * frequency * t));
      }
      const float mix = block % 2 == 0 ? 1.0f : 0.0f;
      idleConfig.delay.mix = mix;
      idleConfig.chorus.depth = mix;
      idleConfig.compressor.outputGainDb = mix * 12.0f;
      idleConfig.rotary.mix = mix;
      idleConfig.autoFader.depthDb = mix * 12.0f;
      idleConfig.tranceGate.swing = mix * 0.5f;
      idleConfig.loFi.vinylEnabled = mix > 0;
      idleConfig.reverb.tail = mix > 0 ? 0.25f : 1.0f;
      bypassed.setConfig(idleConfig, 120.0f);
      left = right = dry;
      bypassed.process(left.data(), right.data(), left.size());
      expect(left == dry && right == dry, "editing bypassed controls leaves live audio unchanged");

      activeConfig.compressor.outputGainDb = mix > 0 ? 6.0f : -18.0f;
      compressed.setConfig(activeConfig, 120.0f);
      left = right = dry;
      compressed.process(left.data(), right.data(), left.size());
      for (std::size_t frame = 0; frame < left.size(); ++frame) {
        if (std::abs(dry[frame]) < 0.002f) continue;
        const auto gain = left[frame] / dry[frame];
        greatestStep = std::max(greatestStep, std::abs(gain - previousGain));
        previousGain = gain;
      }
    }
    expect(greatestStep < 0.015f, "rapid compressor gain edits are continuous on a playing tone");
  }
}

void testEffectParametersDoNotClickOnChange() {
  hook_keys::ModuleEffects effects;
  effects.prepare(48000.0);
  hook_keys::ModuleEffectsConfig config;
  effects.setConfig(config, 120.0f);
  std::array<float, 2048> left{}, right{};
  const auto render = [&] {
    left.fill(0.4f);
    right.fill(0.4f);
    effects.process(left.data(), right.data(), left.size());
    return left.back();
  };
  auto previous = render();
  config.inputGainDb = -20.0f;
  effects.setConfig(config, 120.0f);
  render();
  // A rampa de 30 ms do Gain começa já na primeira amostra: o passo é o da
  // rampa (~0,00025 aqui), sem salto.
  expect(std::abs(left.front() - previous) < 0.0005f,
      "input gain change starts continuously, without a click");
  previous = left.back();
  config.compressor = {true, -30.0f, 8.0f, 3.0f, 60.0f, 0.0f, 1.0f};
  effects.setConfig(config, 120.0f);
  render();
  expect(std::abs(left.front() - previous) < 0.0001f,
      "compressor change starts continuously, without a click");
  previous = left.back();
  config.reverb = {true, 0, 0.8f, 0.5f, 0.9f, 0.8f, 0.2f};
  effects.prepareFor(config);
  effects.setConfig(config, 120.0f);
  render();
  expect(std::abs(left.front() - previous) < 0.0001f,
      "reverb mix and size change starts continuously, without a click");
  expect(std::all_of(left.begin(), left.end(), [](float value) { return std::isfinite(value); }),
      "effect parameter smoothing keeps finite samples");
}

void testSynthPreservesLinearVelocityAndGain() {
  const auto render = [](std::uint8_t velocity, float gain = 1.0f, float depth = 0.5f,
                          std::array<std::uint8_t, 5> ampCurve = {0, 32, 64, 96, 127}) {
    hook_keys::AnalogSynthModule synth(48000.0);
    synth.setVelocityDepth(depth);
    synth.setAmpVelocityCurve(ampCurve, {0, 32, 64, 96, 127});
    hook_keys::AnalogSynthConfig config;
    config.oscillator1 = config.oscillator2 = 0;
    config.oscillator1DetuneCents = config.oscillator2DetuneCents = config.oscillator3DetuneCents = 0.0f;
    config.glideMs = config.lfoDepth = config.filterEnvelope = 0.0f;
    config.filterResonance = 0.0f;
    expect(synth.setConfig(config), "configure Synth linear-gain test");
    synth.beginBlock();
    synth.noteOn(69, velocity);
    std::array<float, 4096> left{};
    std::array<float, 4096> right{};
    synth.renderAdd(left.data(), right.data(), left.size(), gain);
    return left;
  };
  const auto soft = render(64);
  const auto hard = render(127);
  const auto halfGain = render(127, 0.5f);
  const auto peak = [](const auto& samples) {
    float result = 0.0f;
    for (const auto sample : samples) result = std::max(result, std::abs(sample));
    return result;
  };
  const auto softPeak = peak(soft);
  const auto hardPeak = peak(hard);
  // Amp no padrão (50%): resposta linear.
  expect(std::abs(hardPeak / softPeak - 127.0f / 64.0f) < 0.0001f,
      "Synth preserves velocity dynamics without automatic compression");
  expect(std::abs(peak(render(127, 1.0f, 1.0f)) / peak(render(64, 1.0f, 1.0f)) - (127.0f / 64.0f) * (127.0f / 64.0f)) < 0.001f,
      "amplifier at 100% follows the SF2 curve, velocity squared");
  expect(std::abs(peak(render(127, 1.0f, 0.0f)) / peak(render(20, 1.0f, 0.0f)) - 1.0f) < 0.001f,
      "amplifier at 0% plays every velocity at the same level");
  const std::array<std::uint8_t, 5> fixedAmp{100, 100, 100, 100, 100};
  expect(std::abs(peak(render(127, 1.0f, 1.0f, fixedAmp)) / peak(render(20, 1.0f, 1.0f, fixedAmp)) - 1.0f) < 0.001f,
      "a Fixed amplifier curve plays soft and hard keys at the same level");
  const std::array<std::uint8_t, 5> softAmp{0, 16, 44, 84, 127};
  expect(peak(render(64, 1.0f, 0.5f, softAmp)) < peak(render(64)) * 0.75f,
      "a Soft amplifier curve makes a middle key quieter than the linear grid");
  expect(hardPeak > 1.5f, "two full-level oscillators are not secretly attenuated at unity gain");
  for (std::size_t frame = 0; frame < hard.size(); ++frame) {
    expect(std::abs(halfGain[frame] - hard[frame] * 0.5f) < 0.0001f,
        "the Synth fader applies exactly its requested linear gain");
  }
}

void testSynthNoVelocitySensitivity() {
  const auto peak = [](const auto& samples) {
    float result = 0.0f;
    for (const auto sample : samples) result = std::max(result, std::abs(sample));
    return result;
  };
  const auto renderBlock = [&](hook_keys::AnalogSynthModule& synth) {
    std::array<float, 4096> left{};
    std::array<float, 4096> right{};
    synth.renderAdd(left.data(), right.data(), left.size(), 1.0f);
    return peak(left);
  };
  hook_keys::AnalogSynthConfig config;
  config.oscillator1 = config.oscillator2 = 0;
  config.oscillator1DetuneCents = config.oscillator2DetuneCents = config.oscillator3DetuneCents = 0.0f;
  config.glideMs = config.lfoDepth = config.filterEnvelope = 0.0f;
  config.filterResonance = 0.0f;

  hook_keys::AnalogSynthModule soft(48000.0);
  expect(soft.setConfig(config), "configure Synth for No Sens test (soft)");
  soft.beginBlock();
  soft.noteOn(69, 32);
  const auto softPeakBefore = renderBlock(soft);

  hook_keys::AnalogSynthModule hard(48000.0);
  expect(hard.setConfig(config), "configure Synth for No Sens test (hard)");
  hard.beginBlock();
  hard.noteOn(69, 127);
  const auto hardPeakFirstBlock = renderBlock(hard);
  expect(softPeakBefore < hardPeakFirstBlock * 0.5f,
      "a soft key press is quieter than a hard one on the Synth with No Sens off");

  // Nota já soando, sem novo Note On: ligar o No Sens tem que valer na hora.
  soft.setNoVelocitySensitivity(true);
  const auto softPeakAfter = renderBlock(soft);
  const auto hardPeakSecondBlock = renderBlock(hard);
  expect(softPeakAfter > softPeakBefore * 1.8f,
      "turning No Sens on immediately raises the gain of an already-sounding Synth note");
  expect(std::abs(softPeakAfter - hardPeakSecondBlock) < hardPeakSecondBlock * 0.05f,
      "with No Sens on, a soft Synth press sounds as loud as a hard press");
}

void testSynthPitchIsIndependentOfSampleRate() {
  const auto positiveCrossings = [](double sampleRate) {
    hook_keys::AnalogSynthModule synth(sampleRate);
    hook_keys::AnalogSynthConfig config;
    config.oscillator1 = 0;
    config.oscillator2Enabled = false;
    config.oscillator3Enabled = false;
    config.attackMs = config.glideMs = config.lfoDepth = config.filterEnvelope = 0.0f;
    config.filterResonance = 0.0f;
    expect(synth.setConfig(config), "configure Synth sample-rate test");
    synth.beginBlock();
    synth.noteOn(69, 127); // A4 = 440 Hz
    const auto frames = static_cast<std::size_t>(sampleRate);
    std::vector<float> left(frames), right(frames);
    synth.renderAdd(left.data(), right.data(), frames, 1.0f);
    std::size_t crossings = 0;
    for (std::size_t frame = 1; frame < frames; ++frame) {
      if (left[frame - 1] <= 0.0f && left[frame] > 0.0f) ++crossings;
    }
    return crossings;
  };
  const auto at44100 = positiveCrossings(44100.0);
  const auto at48000 = positiveCrossings(48000.0);
  expect(at44100 >= 439 && at44100 <= 441, "A4 stays at 440 Hz with a 44.1 kHz clock");
  expect(at48000 >= 439 && at48000 <= 441, "A4 stays at 440 Hz with a 48 kHz clock");
  expect(at44100 == at48000, "changing sample rate does not transpose the Synth");
}

void testRotarySpeakerProcessing() {
  constexpr std::size_t frames = 48000;
  const auto input = [frames]() {
    std::vector<float> samples(frames);
    for (std::size_t index = 0; index < frames; ++index) {
      const auto seconds = static_cast<double>(index) / 48000.0;
      samples[index] = static_cast<float>(0.15 * std::sin(6.283185307179586 * 220.0 * seconds)
          + 0.15 * std::sin(6.283185307179586 * 2500.0 * seconds));
    }
    return samples;
  }();
  const auto render = [&input](bool enabled, std::uint8_t speed, float depth, float mix, std::size_t blockSize,
                              bool modulationEnabled = false, int modulation = -1) {
    hook_keys::ModuleEffects effects;
    effects.prepare(48000.0);
    hook_keys::ModuleEffectsConfig config;
    config.rotary = {enabled, speed, 0.8f, 6.4f, 0.1f, depth, mix};
    config.rotary.modulationEnabled = modulationEnabled;
    effects.setConfig(config, 120.0f);
    if (modulation >= 0) effects.setModulation(static_cast<std::uint8_t>(modulation));
    auto left = input;
    auto right = input;
    for (std::size_t offset = 0; offset < input.size(); offset += blockSize) {
      effects.process(left.data() + offset, right.data() + offset, std::min(blockSize, input.size() - offset));
    }
    for (std::size_t index = 0; index < input.size(); ++index) {
      expect(std::isfinite(left[index]) && std::isfinite(right[index]), "rotary output stays finite");
      expect(std::abs(left[index]) < 1.0f && std::abs(right[index]) < 1.0f, "rotary has bounded output gain");
    }
    return std::array<std::vector<float>, 2>{left, right};
  };
  const auto bypass = render(false, 1, 0.7f, 1.0f, 128);
  expect(bypass[0] == input && bypass[1] == input, "rotary OFF preserves audio bit for bit");
  const auto dry = render(true, 1, 0.7f, 0.0f, 128);
  expect(dry[0] == input && dry[1] == input, "rotary zero Mix preserves dry audio");
  const auto slow = render(true, 1, 0.7f, 1.0f, 128);
  const auto fast = render(true, 2, 0.7f, 1.0f, 128);
  const auto brake = render(true, 0, 0.7f, 1.0f, 128);
  double stereoMotion = 0.0;
  double speedDifference = 0.0;
  double brakeDifference = 0.0;
  for (std::size_t index = 0; index < input.size(); ++index) {
    stereoMotion += std::abs(slow[0][index] - slow[1][index]);
    speedDifference += std::abs(slow[0][index] - fast[0][index]);
    brakeDifference += std::abs(slow[0][index] - brake[0][index]);
  }
  expect(stereoMotion > 1.0, "rotary creates stereo motion from a mono source");
  expect(speedDifference > 1.0 && brakeDifference > 1.0, "Slow, Fast and Brake have different rotation");
  expect(fast == render(true, 2, 0.7f, 1.0f, 127), "rotary phase and inertia stay coherent across block boundaries");
  expect(slow == render(true, 2, 0.7f, 1.0f, 128, true, 63), "Modulation ON: CC 1 below 64 selects Slow directly in DSP");
  expect(fast == render(true, 1, 0.7f, 1.0f, 128, true, 64), "Modulation ON: CC 1 from 64 selects Fast directly in DSP");
  expect(slow == render(true, 1, 0.7f, 1.0f, 128, false, 127), "Modulation OFF ignores CC 1 for rotary speed");
  expect(render(true, 1, 0.0f, 1.0f, 128) == render(true, 2, 0.0f, 1.0f, 128),
      "zero Depth removes rotation modulation independent of speed");

  const auto renderStereo = [](bool foldToMono) {
    hook_keys::ModuleEffects effects;
    effects.prepare(48000.0);
    hook_keys::ModuleEffectsConfig config;
    config.rotary = {true, 2, 0.8f, 6.4f, 0.1f, 0.85f, 1.0f};
    effects.setConfig(config, 120.0f);
    std::vector<float> left(48000), right(48000);
    for (std::size_t index = 0; index < left.size(); ++index) {
      const auto seconds = static_cast<double>(index) / 48000.0;
      left[index] = static_cast<float>(0.18 * std::sin(6.283185307179586 * 260.0 * seconds));
      right[index] = static_cast<float>(0.18 * std::sin(6.283185307179586 * 2100.0 * seconds));
      if (foldToMono) left[index] = right[index] = (left[index] + right[index]) * 0.5f;
    }
    effects.process(left.data(), right.data(), left.size());
    return std::array<std::vector<float>, 2>{std::move(left), std::move(right)};
  };
  const auto stereoSource = renderStereo(false);
  const auto foldedSource = renderStereo(true);
  double retainedStereoInformation = 0.0;
  double outputWidth = 0.0;
  for (std::size_t index = 0; index < stereoSource[0].size(); ++index) {
    retainedStereoInformation += std::abs(stereoSource[0][index] - foldedSource[0][index])
        + std::abs(stereoSource[1][index] - foldedSource[1][index]);
    outputWidth += std::abs(stereoSource[0][index] - stereoSource[1][index]);
  }
  expect(retainedStereoInformation > 100.0, "rotary does not fold an existing stereo source to mono");
  expect(outputWidth > 100.0, "rotary produces a clearly stereo horn/drum microphone image");
}

// Leslie: a corneta girando faz o volume dos agudos pulsar mesmo somando os
// dois microfones (mono), e Depth zero tira o tremolo. O timbre de Leslie em
// si (brilho direcional, reflexão, inércias) só se confirma ouvindo.
void testRotaryLeslieAmplitudeModulation() {
  const auto monoEnvelopeVariation = [](std::uint8_t speed, float depth) {
    hook_keys::ModuleEffects effects;
    effects.prepare(48000.0);
    hook_keys::ModuleEffectsConfig config;
    config.rotary = {true, speed, 0.8f, 6.4f, 0.1f, depth, 1.0f};
    effects.setConfig(config, 120.0f);
    std::vector<float> left(96000), right(96000);
    for (std::size_t index = 0; index < left.size(); ++index) {
      left[index] = right[index] = static_cast<float>(
          0.2 * std::sin(6.283185307179586 * 3000.0 * static_cast<double>(index) / 48000.0));
    }
    effects.process(left.data(), right.data(), left.size());
    // RMS em janelas de 10 ms no segundo final (rotação já estabilizada).
    std::vector<double> windows;
    for (std::size_t start = 48000; start + 480 <= left.size(); start += 480) {
      double energy = 0.0;
      for (std::size_t index = start; index < start + 480; ++index) {
        const double mono = 0.5 * (left[index] + right[index]);
        energy += mono * mono;
      }
      windows.push_back(std::sqrt(energy / 480.0));
    }
    const auto [low, high] = std::minmax_element(windows.begin(), windows.end());
    return *high > 0.0 ? (*high - *low) / *high : 0.0;
  };
  expect(monoEnvelopeVariation(2, 0.85f) > 0.25, "Leslie Fast: horn tremolo pulses the treble even in mono");
  expect(monoEnvelopeVariation(2, 0.0f) < 0.02, "Depth zero removes the Leslie tremolo");
}

// The organ radiates high harmonics through a more directional horn, while
// the broad bass rotor keeps the fundamental present throughout a turn.
void testOrganRotaryDirectivity() {
  const auto sweepDb = [](double frequency, float depth) {
    constexpr double rate = 48000.0;
    constexpr std::size_t block = 240; // Whole periods of all three test tones.
    hook_keys::ModuleEffects effects;
    effects.prepare(rate, true);
    hook_keys::ModuleEffectsConfig config;
    config.rotary = {true, 2, 0.67f, 6.2f, 0.1f, depth, 1.0f};
    config.rotary.organRotor = true;
    effects.setConfig(config, 120);
    std::array<float, block> left{}, right{};
    double lowest = 1.0, highest = 0.0;
    for (std::size_t n = 0; n < 400; ++n) {
      for (std::size_t i = 0; i < block; ++i) {
        const auto phase = (n * block + i) * frequency * 6.283185307179586 / rate;
        left[i] = right[i] = static_cast<float>(0.15 * std::sin(phase));
      }
      effects.process(left.data(), right.data(), block);
      if (n < 200) continue;
      double power = 0.0;
      for (float value : left) power += value * value;
      power /= block;
      lowest = std::min(lowest, power);
      highest = std::max(highest, power);
    }
    return 10.0 * std::log10(highest / lowest);
  };
  const auto bass = sweepDb(200, 1.0f);
  const auto body = sweepDb(800, 1.0f);
  const auto treble = sweepDb(4000, 1.0f);
  // Nas notas do Fast Rotary o grave varia ~4 dB por volta; do médio para cima, 15 a 20 dB.
  expect(bass > 2.0 && bass < 7.0, "organ drum moves the bass gently");
  expect(body > bass + 6.0 && treble > bass + 6.0,
      "organ rotation changes the colour of harmonics more than the bass fundamental");
  expect(sweepDb(4000, 0.0f) < 0.1, "depth zero leaves a steady sustained organ tone");
}

// Ligar ou editar o EQ precisa preservar o estado do Rotary. Esta é a mesma
// sequência do desktop: o Organ já está tocando, o usuário liga o EQ e o
// próximo bloco continua passando pela Leslie.
void testRotarySurvivesEqualizerActivation() {
  constexpr std::size_t blockSize = 256;
  hook_keys::ModuleEffects effects;
  effects.prepare(48000.0, true);
  hook_keys::ModuleEffectsConfig config;
  config.rotary = {true, 2, 0.672f, 7.056f, 0.1f, 0.85f, 1.0f};
  config.rotary.cabinetEnabled = false;
  effects.setConfig(config, 120.0f);

  std::size_t sampleIndex = 0;
  const auto renderBlock = [&]() {
    std::array<float, 256> left{};
    std::array<float, 256> right{};
    for (std::size_t frame = 0; frame < left.size(); ++frame, ++sampleIndex) {
      const auto seconds = static_cast<double>(sampleIndex) / 48000.0;
      left[frame] = right[frame] = static_cast<float>(
          0.15 * std::sin(6.283185307179586 * 220.0 * seconds)
          + 0.15 * std::sin(6.283185307179586 * 2500.0 * seconds));
    }
    effects.process(left.data(), right.data(), blockSize);
    return std::array<std::array<float, 256>, 2>{left, right};
  };

  for (std::size_t block = 0; block < 190; ++block) renderBlock();
  config.equalizer.enabled = true;
  config.equalizer.bands[2].gainDb = 6.0f;
  effects.setConfig(config, 120.0f);

  double stereoMotion = 0.0;
  for (std::size_t block = 0; block < 190; ++block) {
    const auto output = renderBlock();
    for (std::size_t frame = 0; frame < blockSize; ++frame) {
      expect(std::isfinite(output[0][frame]) && std::isfinite(output[1][frame]),
          "EQ plus Rotary output stays finite");
      stereoMotion += std::abs(output[0][frame] - output[1][frame]);
    }
  }
  expect(stereoMotion > 1.0, "activating EQ does not stop the Rotary stereo motion");
}

// EQ nos agudos: a banda 4 (bell 4 kHz) e a banda 5 (high shelf 12 kHz) mudam
// de fato o nível das senoides agudas, para cima e para baixo.
// Leslie, não vibrato: a rotação deve soar como giro (volume, brilho e
// espaço), sem entortar a afinação. Mede o desvio de altura, em cents, de uma
// senoide grave (vai para o tambor) e de uma aguda (vai para a corneta).
double rotaryPeakPitchDeviationCents(double frequency, float depth, std::uint8_t speed, bool organ = false) {
  constexpr double sampleRate = 48000.0;
  hook_keys::ModuleEffects effects;
  effects.prepare(sampleRate);
  hook_keys::ModuleEffectsConfig config;
  // Mede o comportamento com os valores de fábrica do OpenB3/Beatrix.
  config.rotary = {true, speed, 0.672f, 7.056f, 1.2f, depth, 1.0f};
  config.rotary.organRotor = organ;
  effects.setConfig(config, 120.0f);
  std::vector<float> left(144000), right(144000);
  for (std::size_t index = 0; index < left.size(); ++index) {
    left[index] = right[index] = static_cast<float>(0.2 * std::sin(6.283185307179586 * frequency * static_cast<double>(index) / sampleRate));
  }
  effects.process(left.data(), right.data(), left.size());
  // Cruzamentos por zero subindo (interpolados) no último segundo.
  std::vector<double> crossings;
  for (std::size_t index = 96000; index + 1 < left.size(); ++index) {
    if (left[index] <= 0.0f && left[index + 1] > 0.0f) {
      const double fraction = left[index] / static_cast<double>(left[index] - left[index + 1]);
      crossings.push_back(static_cast<double>(index) + fraction);
    }
  }
  // Frequência média a cada ~5 ms, como o ouvido percebe a altura.
  const std::size_t cycles = std::max<std::size_t>(1, static_cast<std::size_t>(frequency * 0.005));
  double peak = 0.0;
  for (std::size_t index = cycles; index < crossings.size(); ++index) {
    const double measured = sampleRate * static_cast<double>(cycles) / (crossings[index] - crossings[index - cycles]);
    peak = std::max(peak, std::abs(1200.0 * std::log2(measured / frequency)));
  }
  return peak;
}

// Uma Leslie 122 de verdade balança a afinação: a corneta gira a 19,2 cm de
// raio, e no Fast (7 Hz) isso dá ~44 cents de pico. O teste guarda essa faixa
// física e, principalmente, guarda o cruzamento: com atrasos geométricos as
// duas metades chegavam a se cancelar e o medidor acusava 200 cents.
// Auto Fader: desce o volume até -depthDb e volta. A interface calcula os
// tempos a partir do compasso atual e entrega aqui a duração em beats.
void testAutoFaderRidesTheVolume() {
  const auto envelope = [](bool enabled, float beats, float depthDb) {
    constexpr double sampleRate = 48000.0;
    hook_keys::ModuleEffects effects;
    effects.prepare(sampleRate);
    hook_keys::ModuleEffectsConfig config;
    config.autoFader = {enabled, beats, depthDb};
    effects.setConfig(config, 120.0f);  // 120 BPM: um tempo dura meio segundo.
    std::vector<float> left(48000, 0.5f), right(48000, 0.5f);
    effects.process(left.data(), right.data(), left.size());
    std::vector<float> peaks;
    for (std::size_t start = 0; start + 480 <= left.size(); start += 480) {
      float peak = 0.0f;
      for (std::size_t index = start; index < start + 480; ++index) peak = std::max(peak, std::abs(left[index]));
      peaks.push_back(peak);
    }
    return peaks;
  };
  const auto lowest = [](const std::vector<float>& peaks) {
    return *std::min_element(peaks.begin(), peaks.end());
  };
  const auto highest = [](const std::vector<float>& peaks) {
    return *std::max_element(peaks.begin(), peaks.end());
  };
  // Conta os fundos da onda: um por ciclo, e todos caem no meio da medida.
  const auto cycles = [](const std::vector<float>& peaks) {
    std::size_t count = 0;
    for (std::size_t index = 1; index + 1 < peaks.size(); ++index) {
      if (peaks[index] < peaks[index - 1] && peaks[index] <= peaks[index + 1]) count += 1;
    }
    return count;
  };

  const auto off = envelope(false, 1.0f, 6.0f);
  expect(highest(off) - lowest(off) < 0.0001f, "with the Auto Fader off nothing moves");

  const auto quarter = envelope(true, 1.0f, 6.0f);
  expect(highest(quarter) > 0.49f, "the Auto Fader never goes above the current volume");
  // -6 dB é metade da amplitude.
  expect(std::abs(lowest(quarter) - 0.25f) < 0.02f, "at 6 dB the bottom of the wave is half the level");
  expect(cycles(quarter) == 2, "at 120 BPM a 1/4 cycle happens twice per second");

  const auto half = envelope(true, 2.0f, 6.0f);
  expect(cycles(half) == 1, "a 1/2 cycle takes twice as long");

  const auto deep = envelope(true, 1.0f, 20.0f);
  expect(lowest(deep) < lowest(quarter), "more dB digs the volume deeper");

  hook_keys::ModuleEffectsConfig config;
  config.autoFader = {true, 0.25f, 99.0f};
  config.normalize();
  expect(config.autoFader.beats == 0.25f && config.autoFader.depthDb == 40.0f,
      "the Auto Fader preserves valid beat durations and caps depth at 40 dB");
}

void testRotaryPitchStaysInTune() {
  // Organ: igual às notas gravadas do Fast Rotary, onde o tambor balança 16 cents no Fast (6,9 Hz)
  // e 2 no Slow (0,8 Hz). Depth zero não mexe na afinação.
  expect(rotaryPeakPitchDeviationCents(150.0, 1.0f, 2, true) > 10.0, "Organ Fast swings the drum pitch");
  expect(rotaryPeakPitchDeviationCents(150.0, 1.0f, 2, true) < 22.0, "Organ Fast keeps the bass in tune");
  expect(rotaryPeakPitchDeviationCents(150.0, 1.0f, 1, true) < 4.0, "Organ Slow barely moves the pitch");
  for (const double frequency : {150.0, 800.0, 2500.0}) {
    expect(rotaryPeakPitchDeviationCents(frequency, 0.0f, 2, true) < 0.5, "Organ Depth zero keeps the pitch still");
  }
  expect(rotaryPeakPitchDeviationCents(2500.0, 0.7f, 2) > 30.0, "Leslie Fast really swings the horn");
  expect(rotaryPeakPitchDeviationCents(2500.0, 0.7f, 2) < 60.0, "the horn swing stays a Leslie, not a siren");
  expect(rotaryPeakPitchDeviationCents(2500.0, 1.0f, 1) < 10.0, "Leslie Slow barely moves the pitch");
  expect(rotaryPeakPitchDeviationCents(220.0, 1.0f, 1) < 6.0, "Leslie Slow keeps low notes in tune");
  // Depth é o raio do rotor: 35% dá um giro discreto, 100% a caixa inteira.
  expect(rotaryPeakPitchDeviationCents(2500.0, 0.35f, 2) < 28.0, "a low Depth keeps the horn discreet");
  expect(rotaryPeakPitchDeviationCents(2500.0, 0.35f, 2)
         < rotaryPeakPitchDeviationCents(2500.0, 1.0f, 2), "Depth opens the swing");
  // Cruzamento: 812 Hz no tambor e 300 Hz na corneta, com cortes fundos.
  for (const double frequency : {700.0, 1000.0}) {
    expect(rotaryPeakPitchDeviationCents(frequency, 1.0f, 2) < 90.0,
        "Leslie drum and horn do not cancel at the crossover");
    expect(rotaryPeakPitchDeviationCents(frequency, 0.35f, 2) < 30.0,
        "at a low Depth the crossover region stays calm");
  }
}

// Ganho em dB que o EQ aplica numa senoide, com uma banda configurada à mão.
double equalizerGainDb(double sampleRate, hook_keys::EqBandConfig band, double frequency) {
  hook_keys::ModuleEffects effects;
  effects.prepare(sampleRate);
  hook_keys::ModuleEffectsConfig config;
  config.equalizer.enabled = true;
  config.equalizer.bands[4] = band;
  effects.setConfig(config, 120.0f);
  const auto frames = static_cast<std::size_t>(sampleRate);
  std::vector<float> left(frames), right(frames);
  for (std::size_t index = 0; index < frames; ++index) {
    left[index] = right[index] = static_cast<float>(0.1 * std::sin(6.283185307179586 * frequency * static_cast<double>(index) / sampleRate));
  }
  effects.process(left.data(), right.data(), frames);
  double energy = 0.0;
  for (std::size_t index = frames / 2; index < frames; ++index) energy += static_cast<double>(left[index]) * left[index];
  const double rms = std::sqrt(energy / static_cast<double>(frames - frames / 2));
  return 20.0 * std::log10(rms / (0.1 / std::sqrt(2.0)));
}

// O EQ age de verdade até 20 kHz, em 44,1 e 48 kHz: bell e shelf no topo da
// faixa sobem o que prometem, e o High Cut corta.
void testEqualizerControlsTreble() {
  using hook_keys::EqBandType;
  for (const double rate : {44100.0, 48000.0}) {
    expect(equalizerGainDb(rate, {true, EqBandType::bell, 16000.0f, 12.0f, 1.0f, 1}, 16000.0) > 11.5,
        "bell +12 dB at 16 kHz raises 16 kHz by 12 dB");
    expect(equalizerGainDb(rate, {true, EqBandType::bell, 20000.0f, 12.0f, 1.0f, 1}, 20000.0) > 11.5,
        "bell +12 dB at 20 kHz still raises 20 kHz by 12 dB");
    expect(equalizerGainDb(rate, {true, EqBandType::bell, 18000.0f, -12.0f, 1.0f, 1}, 18000.0) < -11.5,
        "bell -12 dB at 18 kHz lowers 18 kHz by 12 dB");
    expect(equalizerGainDb(rate, {true, EqBandType::highShelf, 12000.0f, 12.0f, 1.0f, 1}, 20000.0) > 11.0,
        "high shelf +12 dB at 12 kHz holds the full boost up to 20 kHz");
    expect(equalizerGainDb(rate, {true, EqBandType::highShelf, 12000.0f, -12.0f, 1.0f, 1}, 20000.0) < -11.0,
        "high shelf -12 dB at 12 kHz holds the full cut up to 20 kHz");
    expect(equalizerGainDb(rate, {true, EqBandType::highCut, 16000.0f, 0.0f, 0.7071f, 1}, 20000.0) < -6.0,
        "high cut at 16 kHz removes 20 kHz");
    expect(std::abs(equalizerGainDb(rate, {true, EqBandType::highShelf, 12000.0f, 12.0f, 1.0f, 1}, 1000.0)) < 0.2,
        "high shelf leaves 1 kHz untouched");
  }
}

void testIndependentOscillatorOctaves() {
  hook_keys::AnalogSynthConfig defaults;
  expect(defaults.oscillator1Octave == 0 && defaults.oscillator2Octave == 0 &&
         defaults.oscillator3Octave == 0, "all oscillators default to octave zero");
  defaults.oscillator1Octave = -10;
  defaults.oscillator2Octave = 10;
  defaults.oscillator3Octave = -10;
  defaults.normalize(48000.0);
  expect(defaults.oscillator1Octave == -3 && defaults.oscillator2Octave == 3 &&
         defaults.oscillator3Octave == -3, "oscillator octave bounds are -3 to +3");
  const auto render = [](int oscillator, int octave1, int octave2, int octave3, int note) {
    hook_keys::AnalogSynthModule synth(48000.0);
    hook_keys::AnalogSynthConfig config;
    config.oscillator1 = config.oscillator2 = config.oscillator3 = 0;
    config.oscillator1Enabled = oscillator == 1;
    config.oscillator2Enabled = oscillator == 2;
    config.oscillator3Enabled = oscillator == 3;
    config.oscillator1Octave = static_cast<std::int8_t>(octave1);
    config.oscillator2Octave = static_cast<std::int8_t>(octave2);
    config.oscillator3Octave = static_cast<std::int8_t>(octave3);
    config.oscillator1DetuneCents = config.oscillator2DetuneCents = config.oscillator3DetuneCents = 0.0f;
    config.glideMs = config.lfoDepth = config.filterEnvelope = 0.0f;
    expect(synth.setConfig(config), "queue independent oscillator octaves");
    synth.beginBlock();
    synth.noteOn(static_cast<std::uint8_t>(note), 100);
    std::vector<float> left(4800), right(4800);
    synth.renderAdd(left.data(), right.data(), left.size(), 1.0f);
    return left;
  };
  for (int oscillator = 1; oscillator <= 3; ++oscillator) {
    const auto base = render(oscillator, 0, 0, 0, 60);
    expect(base == render(oscillator, oscillator == 1 ? 0 : 3,
        oscillator == 2 ? 0 : -3, oscillator == 3 ? 0 : 2, 60),
        "octave of muted oscillator does not change the audible oscillator");
    for (int octave = -3; octave <= 3; ++octave) {
      const auto shifted = render(oscillator, oscillator == 1 ? octave : 0,
          oscillator == 2 ? octave : 0, oscillator == 3 ? octave : 0, 60);
      const auto reference = render(oscillator, 0, 0, 0, 60 + octave * 12);
      for (std::size_t i = 0; i < shifted.size(); ++i) {
        expect(std::isfinite(shifted[i]), "octave transposition keeps audio finite");
        expect(std::abs(shifted[i] - reference[i]) < 0.0001f, "octave transposition matches the equivalent MIDI note");
      }
    }
  }
}

void testRotaryMidiEngineRouting() {
  class Tone final : public hook_keys::ModuleSynth {
  public:
    void noteOn(std::uint8_t, std::uint8_t) noexcept override {}
    void noteOff(std::uint8_t) noexcept override {}
    void controlChange(std::uint8_t, std::uint8_t) noexcept override {}
    void pitchBend(std::uint16_t) noexcept override {}
    void allNotesOff() noexcept override {}
    void renderAdd(float* left, float* right, std::size_t frames, float gain) noexcept override {
      for (std::size_t i = 0; i < frames; ++i, ++sample) {
        const auto value = static_cast<float>(0.2 * std::sin(6.283185307179586 * 1700.0 * sample / 48000.0)) * gain;
        left[i] += value;
        right[i] += value;
      }
    }
    std::size_t sample = 0;
  };
  const auto render = [](std::uint8_t speed, bool modulationEnabled, int controllerValue,
                         std::uint8_t inputSlot, bool moduleModulation = true, int manualSpeed = -1) {
    Tone tone;
    hook_keys::HookKeysEngine::SynthModules modules{};
    modules[4] = &tone;
    hook_keys::HookKeysEngine engine(modules);
    hook_keys::ModuleConfig config;
    config.midiInputSlot = 1;
    config.modulationInputEnabled = moduleModulation;
    config.effects.rotary = {true, speed, 0.8f, 6.4f, 0.1f, 0.7f, 1.0f, modulationEnabled};
    expect(engine.setModuleConfig(4, config), "configure module 5 rotary for MIDI test");
    if (controllerValue >= 0) {
      expect(engine.enqueueMidi(midi(0xB0, 1, static_cast<std::uint8_t>(controllerValue), inputSlot)),
          "native engine accepts physical and virtual Mod CC 1");
    }
    if (manualSpeed >= 0) {
      config.effects.rotary.speed = static_cast<std::uint8_t>(manualSpeed);
      expect(engine.setModuleConfig(4, config), "manual rotary speed remains available with Modulation ON");
    }
    std::array<std::vector<float>, 2> audio{std::vector<float>(48000), std::vector<float>(48000)};
    engine.render(audio[0].data(), audio[1].data(), audio[0].size());
    return audio;
  };
  const auto slow = render(1, false, -1, 1);
  const auto fast = render(2, false, -1, 1);
  expect(fast == render(1, true, 127, 1), "physical CC 1 changes Rotary without frontend updates");
  expect(fast == render(1, true, 64, hook_keys::kKeyboardBroadcastInput), "virtual Mod wheel reaches assigned Rotary when no MIDI is connected");
  expect(slow == render(1, true, 127, 0), "Rotary rejects CC 1 from a different assigned MIDI input");
  expect(slow == render(1, true, 127, 1, false), "module MOD OFF prevents Rotary modulation");
  expect(fast == render(2, false, 0, 1), "Rotary Modulation OFF leaves manual Fast untouched");
  expect(render(0, false, -1, 1) == render(1, true, 127, 1, true, 0), "manual Brake takes over after a Modulation message");
}

// Mono (polifonia 1): a nota tocada ligada tira a anterior, mas o Trance Gate
// segue o padrão. Só uma nota depois de silêncio recomeça do primeiro passo.
void testMonoLegatoKeepsTranceGatePattern() {
  class Constant final : public hook_keys::ModuleSynth {
  public:
    void noteOn(std::uint8_t, std::uint8_t) noexcept override {}
    void noteOff(std::uint8_t) noexcept override {}
    void controlChange(std::uint8_t, std::uint8_t) noexcept override {}
    void pitchBend(std::uint16_t) noexcept override {}
    void allNotesOff() noexcept override {}
    void renderAdd(float* left, float* right, std::size_t frames, float gain) noexcept override {
      for (std::size_t i = 0; i < frames; ++i) {
        left[i] += 0.5f * gain;
        right[i] += 0.5f * gain;
      }
    }
  };
  const auto levelAfterSecondNote = [](bool releaseFirst) {
    Constant constant;
    hook_keys::HookKeysEngine::SynthModules modules{};
    modules[6] = &constant;
    hook_keys::HookKeysEngine engine(modules);
    hook_keys::ModuleConfig config;
    config.polyphony = 1;
    // 120 BPM em semicolcheias: o passo 1 abre por 3000 amostras e o passo 2 é pausa.
    config.effects.tranceGate.enabled = true;
    config.effects.tranceGate.length = 2;
    config.effects.tranceGate.steps = 1;
    config.effects.tranceGate.gate = 0.5f;
    expect(engine.setModuleConfig(6, config), "configure mono Trance Gate module");
    std::vector<float> left(4000), right(4000);
    expect(engine.enqueueMidi(midi(0x90, 60, 100)), "first gated note");
    engine.render(left.data(), right.data(), left.size());
    if (releaseFirst) expect(engine.enqueueMidi(midi(0x80, 60, 0)), "release before the next note");
    expect(engine.enqueueMidi(midi(0x90, 62, 100)), "second note");
    engine.render(left.data(), right.data(), 1000);
    return *std::max_element(left.begin() + 500, left.begin() + 1000);
  };
  expect(levelAfterSecondNote(false) < 0.01f, "Mono legato note does not restart the Trance Gate pattern");
  expect(levelAfterSecondNote(true) > 0.2f, "a note after silence restarts the Trance Gate from the first step");
}

} // namespace

void testMetersAndNoteRelease() {
  for (const bool interleaved : {false, true}) {
    hook_keys::NativeEngineRuntime runtime(48000.0, 128);
    expect(runtime.loadSoundFont(0, "third_party/TinySoundFont/examples/florestan-subset.sf2"), "meter test loads SF2");
    hook_keys::ModuleConfig config;
    config.midiInputSlot = hook_keys::kAllMidiInputs;
    expect(runtime.setModuleConfig(0, config), "configure SF2 meter");
    expect(runtime.setModuleConfig(7, config), "configure Synth meter");
    const auto empty = runtime.consumeModulePeaks();
    expect(std::all_of(empty.begin(), empty.end(), [](float v) { return v == 0; }), "meters start silent");
    expect(runtime.sendMidi(3, 0x90, 60, 110), "virtual keyboard note on");
    std::array<float, 1024> left{}, right{};
    const auto render = [&] {
      if (interleaved) runtime.renderInterleaved(left.data(), 512, 2);
      else runtime.render(left.data(), right.data(), 512);
    };
    render();
    auto peaks = runtime.consumeModulePeaks();
    expect(peaks[0] > 0 && peaks[1] > 0 && peaks[14] > 0 && peaks[15] > 0,
        "real stereo audio reaches both SF2 and Synth meter channels");
    for (std::size_t module = 1; module < 7; ++module) {
      expect(peaks[module * 2] == 0 && peaks[module * 2 + 1] == 0,
          "unloaded stereo modules stay silent");
    }
    peaks = runtime.consumeModulePeaks();
    expect(peaks[0] == 0 && peaks[1] == 0 && peaks[14] == 0 && peaks[15] == 0,
        "stereo meter read consumes both channels");
    expect(runtime.setModuleGainDb(0, -90), "mute SF2 fader live");
    render();
    static_cast<void>(runtime.consumeModulePeaks()); // rampa anti-click de 30 ms
    render();
    static_cast<void>(runtime.consumeModulePeaks());
    render();
    static_cast<void>(runtime.consumeModulePeaks());
    render();
    expect(runtime.consumeModulePeaks()[0] == 0, "meter reacts to a live fader move while the note is held");
    expect(runtime.setModuleGainDb(0, 0), "unmute SF2 fader live");
    render();
    expect(runtime.consumeModulePeaks()[0] > 0, "held SF2 note returns to the meter without a new Note On");
    expect(runtime.sendMidi(3, 0x80, 60, 0), "virtual keyboard note off");
    for (int block = 0; block < 100; ++block) render();
    static_cast<void>(runtime.consumeModulePeaks());
    render();
    {
      const auto synthPeaks = runtime.consumeModulePeaks();
      expect(synthPeaks[14] < 0.00001f && synthPeaks[15] < 0.00001f,
          "Synth stops after release, no stuck loop");
    }
    render();
    expect(runtime.consumeModulePeaks()[0] < 0.00001f, "SF2 stops after release, no stuck loop");
  }
}

// Card Mod no SF2: o terceiro modo e o Tremolo, a roda abre o quanto o volume
// balanca no mesmo Rate do LFO de pitch.
void testSoundFontTremolo() {
  const auto render = [](std::uint8_t mode, int wheel, float intensity = 1.0f) {
    hook_keys::TinySoundFontModule sf2(48000.0, 128);
    // Mantem a nota sustentada para medir apenas o LFO, sem que o envelope
    // embutido no SF2 seja confundido com tremolo.
    sf2.setVolumeEnvelope(0.0f, 15000.0f, 25000.0f, 300.0f);
    expect(sf2.loadFromFile("third_party/TinySoundFont/examples/florestan-subset.sf2"), "load SF2 for Tremolo test");
    sf2.setModulationMode(mode, 6.0f, intensity);
    sf2.beginBlock();
    sf2.controlChange(1, static_cast<std::uint8_t>(wheel));
    sf2.noteOn(60, 127);
    std::vector<float> left(24000), right(24000);
    sf2.renderAdd(left.data(), right.data(), left.size(), 1.0f);
    return left;
  };
  // Envelope da metade final, onde o SF2 ja esta sustentado: o tremolo tem de
  // deixar o volume visivelmente mais fundo em algum ponto do ciclo.
  const auto envelopeRange = [](const std::vector<float>& samples) {
    double lowest = 1.0, highest = 0.0;
    for (std::size_t start = samples.size() / 2; start + 800 <= samples.size(); start += 800) {
      double peak = 0.0;
      for (std::size_t index = start; index < start + 800; ++index) {
        peak = std::max(peak, static_cast<double>(std::abs(samples[index])));
      }
      lowest = std::min(lowest, peak);
      highest = std::max(highest, peak);
    }
    return highest > 0.0 ? lowest / highest : 1.0;
  };
  expect(render(2, 0) == render(0, 0), "without the wheel the Tremolo sounds like User");
  expect(render(2, 127) != render(2, 0), "the wheel opens the Tremolo");
  expect(envelopeRange(render(2, 127)) < 0.45, "at full wheel the Tremolo swings the volume");
  expect(envelopeRange(render(2, 127, 0.0f)) > 0.8,
      "Tremolo intensity zero removes the audible movement");
  expect(envelopeRange(render(2, 127, 0.25f)) > envelopeRange(render(2, 127)),
      "lower Tremolo intensity makes the movement shallower");
  expect(envelopeRange(render(0, 127)) > 0.8, "in User the wheel does not swing the volume");
  // Tremolo nao pode virar vibrato: a roda fora do modo LFO nao mexe no pitch.
  expect(render(1, 127) != render(2, 127), "Tremolo and pitch LFO are different modes");

  hook_keys::NativeEngineRuntime runtime(48000, 128);
  expect(runtime.setModuleModulationMode(0, 2, 6.0f), "runtime routes the Tremolo to an SF2 module");
  expect(runtime.setModuleModulationMode(7, 2, 6.0f), "runtime accepts the Mod card mode on the Synth");
}

void testModWheelWithZeroDepth() {
  const auto render = [](int target, int wheel) {
    hook_keys::AnalogSynthModule synth(48000);
    hook_keys::AnalogSynthConfig config;
    config.lfoDepth = 0;
    config.lfoTarget = static_cast<std::uint8_t>(target);
    config.filterCutoffHz = 1500;
    config.filterEnvelope = 0;
    expect(synth.setConfig(config), "configure Mod test Synth");
    synth.setModulationMode(1, 6.85f);
    synth.beginBlock();
    synth.controlChange(1, static_cast<std::uint8_t>(wheel));
    synth.noteOn(60, 110);
    std::vector<float> left(24000), right(24000);
    synth.renderAdd(left.data(), right.data(), left.size(), 1);
    return left;
  };
  for (int target = 0; target < 3; ++target) {
    expect(render(target, 0) != render(target, 127), "Mod wheel works for every LFO destination with Depth zero");
  }
}

// Tocar a mesma nota de novo enquanto o release ainda soa era um tick: a fase
// do oscilador voltava a zero e o envelope saltava para o maximo.
// Check the waveform on both sides of an actual note event at different oscillator phases.
void testBronzeSynthFactoryPolyphony() {
  using Synth = hook_keys::CatSynth;
  Synth synth(48000);
  auto patch = Synth::factory(0);
  patch[Synth::mono] = 0;
  synth.configure(patch);
  synth.beginBlock();
  for (unsigned key = 32; key < 96; ++key) synth.midi(0x90, key, 100);
  std::array<float, 128> samples{};
  synth.render(samples.data(), nullptr, samples.size());
  for (unsigned key = 32; key < 96; ++key)
    expect(synth.keyIsActive(key), "Bronze Synth can sustain all 64 factory voices");
}

void testBronzeSynthMonoNoteChanges() {
  using Synth = hook_keys::CatSynth;
  enum class Change { legato, returnToHeld, duringRelease, stolen };
  auto patch = Synth::factory(0);
  patch[Synth::wave1] = patch[Synth::tune1] = patch[Synth::fine1] = 0;
  patch[Synth::level1] = patch[Synth::volume] = patch[Synth::sustain] = 1;
  patch[Synth::level2] = patch[Synth::level3] = patch[Synth::noise] = 0;
  patch[Synth::glide] = patch[Synth::drive] = patch[Synth::lfoPitch] = 0;
  patch[Synth::envelopeAmount] = patch[Synth::lfoFilter] = 0;
  patch[Synth::cutoff] = 5000;
  patch[Synth::attack] = .001f;
  patch[Synth::release] = .12f;
  patch[Synth::mono] = 1;
  for (const int rate : {44100, 48000, 96000}) {
    for (auto change : {Change::legato, Change::returnToHeld, Change::duringRelease, Change::stolen}) {
      for (unsigned phase = 0; phase < 140; phase += 5) {
        Synth synth(rate);
        synth.configure(patch);
        synth.beginBlock();
        synth.midi(0x90, 48, 110);
        if (change == Change::returnToHeld) synth.midi(0x90, 52, 25);
        if (change == Change::duringRelease) {
          std::array<float, 512> attack{};
          synth.render(attack.data(), nullptr, attack.size());
          synth.midi(0x80, 48, 0);
        }
        std::array<float, 544> previous{};
        const unsigned frames = 400 + phase;
        synth.render(previous.data(), nullptr, frames);
        const unsigned expectedKey = change == Change::returnToHeld ? 48 : 55;
        if (change == Change::stolen) synth.stealKey(48);
        if (change == Change::returnToHeld) synth.midi(0x80, 52, 0);
        else synth.midi(0x90, 55, 24);
        std::array<float, 512> next{};
        synth.render(next.data(), nullptr, next.size());
        expect(synth.keyIsActive(expectedKey), "mono change activates the intended key");
        expect(std::abs(next.front() - previous[frames - 1]) < .01f, "mono note change has no amplitude step");
        expect(std::any_of(next.begin() + 300, next.end(), [](float v) { return std::abs(v) > .005f; }),
               "the new mono note continues sounding after the transition");
      }
    }
  }
}

// Release em 0 ms no Bronze Synth: a nota some em ~5 ms, sem degrau.
void testBronzeSynthZeroReleaseDoesNotClick() {
  using Synth = hook_keys::CatSynth;
  auto patch = Synth::factory(0);
  patch[Synth::mono] = 0; patch[Synth::noise] = 0; patch[Synth::sustain] = 1; patch[Synth::release] = 0;
  Synth synth(48000.0);
  synth.configure(patch, 0.f, 0);
  synth.beginBlock();
  synth.midi(0x90, 60, 110);
  std::vector<float> before(4800, 0.0f), after(480, 0.0f);
  synth.render(before.data(), nullptr, static_cast<unsigned>(before.size()));
  synth.midi(0x80, 60, 0);
  synth.render(after.data(), nullptr, static_cast<unsigned>(after.size()));
  float steady = 0.0f, step = std::abs(after.front() - before.back());
  for (std::size_t i = 2400; i < before.size(); ++i) steady = std::max(steady, std::abs(before[i] - before[i - 1]));
  for (std::size_t i = 1; i < after.size(); ++i) step = std::max(step, std::abs(after[i] - after[i - 1]));
  expect(steady > 0.0f && step <= steady * 1.05f, "Release at 0 ms fades the note instead of cutting it");
  expect(!synth.hasActiveVoices(), "Release at 0 ms still ends the note within 10 ms");
}

// Poly: a voz que o motor rouba (polifonia cheia) desce em 10 ms, sem degrau.
void testBronzeSynthPolyStealFadesOut() {
  using Synth = hook_keys::CatSynth;
  auto patch = Synth::factory(0);
  patch[Synth::mono] = 0; patch[Synth::noise] = 0; patch[Synth::sustain] = 1; patch[Synth::release] = 2;
  Synth synth(48000.0);
  synth.configure(patch);
  synth.beginBlock();
  synth.midi(0x90, 48, 110);
  std::vector<float> before(4800, 0.0f), after(960, 0.0f), later(480, 0.0f);
  synth.render(before.data(), nullptr, static_cast<unsigned>(before.size()));
  synth.stealKey(48);
  synth.render(after.data(), nullptr, static_cast<unsigned>(after.size()));
  float steady = 0.0f, step = 0.0f;
  for (std::size_t i = 2400; i < before.size(); ++i) steady = std::max(steady, std::abs(before[i] - before[i - 1]));
  step = std::abs(after.front() - before.back());
  for (std::size_t i = 1; i < after.size(); ++i) step = std::max(step, std::abs(after[i] - after[i - 1]));
  expect(steady > 0.0f && step <= steady * 1.05f, "a stolen poly synth voice fades instead of being cut");
  expect(!synth.keyIsActive(48), "the stolen key no longer counts as held");
  synth.render(later.data(), nullptr, static_cast<unsigned>(later.size()));
  expect(!synth.hasActiveVoices(), "the stolen voice is gone after its 10 ms fade");
}

void testSynthRetriggerHasNoClick() {
  const auto largestStep = [](const std::vector<float>& samples, std::size_t from, std::size_t to) {
    double largest = 0.0;
    for (std::size_t index = std::max<std::size_t>(from, 2); index < to; ++index) {
      largest = std::max(largest, static_cast<double>(
          std::abs(samples[index] - 2.0f * samples[index - 1] + samples[index - 2])));
    }
    return largest;
  };
  for (std::uint8_t voiceMode = 0; voiceMode < 3; ++voiceMode) {
    hook_keys::AnalogSynthModule synth(48000.0);
    hook_keys::AnalogSynthConfig config;
    config.voiceMode = voiceMode;
    config.oscillator1 = 0;
    config.oscillator2Enabled = false;
    config.oscillator3Enabled = false;
    config.oscillator1DetuneCents = config.oscillator2DetuneCents = config.oscillator3DetuneCents = 0.0f;
    config.glideMs = config.lfoDepth = 0.0f;
    expect(synth.setConfig(config), "configure retrigger click test");
    synth.beginBlock();
    std::vector<float> left(19200, 0.0f), right(19200, 0.0f);
    synth.noteOn(60, 100);
    synth.renderAdd(left.data(), right.data(), 9600, 1.0f);
    synth.noteOff(60);
    synth.renderAdd(left.data() + 9600, right.data() + 9600, 2400, 1.0f);
    synth.noteOn(60, 100);
    synth.renderAdd(left.data() + 12000, right.data() + 12000, 7200, 1.0f);
    const auto steady = largestStep(left, 4800, 9600);
    expect(largestStep(left, 0, 480) < steady * 8.0, "Attack 0 ramps in without a click");
    // Poly soma uma segunda voz real, portanto a curvatura pode passar de 2x
    // sem ser descontinuidade. Mono continua reutilizando uma única voz.
    const auto retriggerLimit = voiceMode == 0 ? 6.0 : 3.0;
    expect(largestStep(left, 11900, 12480) < steady * retriggerLimit,
        "re-pressing a releasing note layers without an impulse click");
    double lateEnergy = 0.0;
    for (std::size_t index = 16800; index < left.size(); ++index) lateEnergy += std::abs(left[index]);
    expect(lateEnergy > 1000.0,
        "a note re-pressed during its release keeps sounding in every voice mode");
  }
}

void testPolyAutoGlide() {
  const auto render = [](float glideMs, std::initializer_list<int> notes, std::uint8_t voiceMode = 0) {
    hook_keys::AnalogSynthModule synth(48000);
    hook_keys::AnalogSynthConfig config;
    config.voiceMode = voiceMode;
    config.oscillator1 = 0;
    config.oscillator2 = 0;
    config.oscillator1Enabled = true;
    config.oscillator2Enabled = false;
    config.oscillator3Enabled = false;
    config.oscillator1Volume = 1;
    config.oscillator1DetuneCents = config.oscillator2DetuneCents = config.oscillator3DetuneCents = 0;
    config.filterCutoffHz = 20000;
    config.filterResonance = 0;
    config.filterEnvelope = 0;
    config.lfoDepth = 0;
    config.glideMs = glideMs;
    expect(synth.setConfig(config), "configure Poly Auto Glide");
    synth.beginBlock();
    for (const auto note : notes) synth.noteOn(static_cast<std::uint8_t>(note), 100);
    std::vector<float> left(512), right(512);
    synth.renderAdd(left.data(), right.data(), left.size(), 1);
    return left;
  };
  const auto distance = [](const auto& left, const auto& right) {
    double total = 0;
    for (std::size_t index = 0; index < left.size(); ++index) total += std::abs(left[index] - right[index]);
    return total;
  };

  const auto targetNote = render(0, {60});
  const auto lowerNote = render(0, {58});
  const auto glidingNote = render(500, {60});
  expect(glidingNote != targetNote, "Poly Glide also affects the first note");
  expect(distance(glidingNote, lowerNote) < distance(glidingNote, targetNote),
      "Poly Auto Glide starts one whole tone below the played note");

  const auto targetChord = render(0, {60, 64, 67});
  const auto lowerChord = render(0, {58, 62, 65});
  const auto glidingChord = render(500, {60, 64, 67});
  expect(glidingChord != targetChord, "Poly Auto Glide affects simultaneous chord voices");
  expect(distance(glidingChord, lowerChord) < distance(glidingChord, targetChord),
      "every Poly chord voice starts one whole tone below its destination");

  for (const auto voiceMode : {std::uint8_t{1}, std::uint8_t{2}}) {
    const auto monoGlide = render(500, {60}, voiceMode);
    expect(monoGlide != targetNote && distance(monoGlide, lowerNote) < distance(monoGlide, targetNote),
        "Mono and Legato Glide also start the first note one whole tone below");
  }
}

// Portamento desliza da nota anterior; o limite de velocity desliga o Glide.
void testGlidePortamentoAndVelocityGate() {
  static constexpr std::size_t window = 4800; // 100 ms
  // With a 5 s Glide the pitch barely moves inside the window, so the zero
  // crossings measure where the note started.
  const auto crossings = [](const std::vector<float>& samples, std::size_t from) {
    int count = 0;
    for (std::size_t index = from + 1; index < from + window; ++index) {
      if (samples[index - 1] < 0.0f && samples[index] >= 0.0f) ++count;
    }
    return count;
  };
  struct Step { int note; std::uint8_t velocity; bool release; };
  const auto play = [&](std::uint8_t voiceMode, hook_keys::GlideBehavior behavior,
                        std::initializer_list<Step> steps) {
    hook_keys::AnalogSynthModule synth(48000);
    hook_keys::AnalogSynthConfig config;
    config.voiceMode = voiceMode;
    config.oscillator1 = 0;
    config.oscillator2Enabled = false;
    config.oscillator3Enabled = false;
    config.oscillator1DetuneCents = config.oscillator2DetuneCents = config.oscillator3DetuneCents = 0.0f;
    config.lfoDepth = config.filterEnvelope = config.filterResonance = 0.0f;
    config.releaseMs = 5.0f;
    config.glideMs = 5000.0f;
    expect(synth.setConfig(config), "configure Portamento synth");
    synth.setGlideBehavior(behavior);
    synth.beginBlock();
    std::vector<float> left, right;
    for (const auto& step : steps) {
      if (step.release) {
        synth.noteOff(static_cast<std::uint8_t>(step.note));
        std::vector<float> tail(4800), tailRight(4800);
        synth.renderAdd(tail.data(), tailRight.data(), tail.size(), 1.0f);
        continue;
      }
      synth.noteOnWithFilterVelocity(static_cast<std::uint8_t>(step.note), 100, step.velocity);
      left.assign(window + 1, 0.0f);
      right.assign(window + 1, 0.0f);
      synth.renderAdd(left.data(), right.data(), left.size(), 1.0f);
    }
    return crossings(left, 0);
  };
  // C4 = 26 crossings in 100 ms, A#3 = 23, C3 = 13 (a continuing phase can shift one).
  const auto target = [](int count) { return count >= 25 && count <= 27; };
  const auto toneBelow = [](int count) { return count >= 22 && count <= 24; };
  hook_keys::GlideBehavior portamento;
  portamento.portamento = true;
  expect(toneBelow(play(0, {}, {{60, 100, false}})), "Auto starts one whole tone below");
  expect(target(play(0, portamento, {{60, 100, false}})), "Portamento's first note has no previous note to slide from");
  // Mono and Legato hold the previous key (one voice); Poly releases it first so
  // only the new note is measured.
  for (const auto voiceMode : {std::uint8_t{1}, std::uint8_t{2}}) {
    expect(play(voiceMode, portamento, {{48, 100, false}, {60, 100, false}}) <= 14,
        "Mono and Legato Portamento slide from the previous note");
    expect(toneBelow(play(voiceMode, {}, {{48, 100, false}, {60, 100, false}})),
        "Mono and Legato Auto ignore the previous note");
  }
  expect(play(0, portamento, {{48, 100, false}, {48, 0, true}, {60, 100, false}}) <= 14,
      "Poly Portamento slides from the previous note");
  expect(toneBelow(play(0, {}, {{48, 100, false}, {48, 0, true}, {60, 100, false}})),
      "Poly Auto ignores the previous note");

  hook_keys::GlideBehavior gate;
  gate.velocityGateEnabled = true;
  gate.velocityThreshold = 70;
  expect(target(play(0, gate, {{60, 70, false}})), "velocity at the threshold plays without Glide");
  expect(target(play(0, gate, {{60, 110, false}})), "velocity above the threshold plays without Glide");
  expect(toneBelow(play(0, gate, {{60, 69, false}})), "velocity below the threshold keeps Glide");
  gate.velocityGateInverted = true;
  expect(target(play(0, gate, {{60, 69, false}})), "inverted: velocity below the threshold plays without Glide");
  expect(toneBelow(play(0, gate, {{60, 70, false}})), "inverted: velocity from the threshold keeps Glide");

  hook_keys::GlideBehavior packed;
  packed.portamento = packed.velocityGateInverted = true;
  packed.velocityThreshold = 127;
  const auto unpacked = hook_keys::GlideBehavior::unpack(packed.pack());
  expect(unpacked.portamento && !unpacked.velocityGateEnabled && unpacked.velocityGateInverted &&
      unpacked.velocityThreshold == 127, "Glide behavior survives the atomic packing");

  // The runtime routes module 8 to the Synth and 1-7 to the SF2 modules.
  hook_keys::NativeEngineRuntime runtime(48000, 128);
  expect(runtime.setGlideBehavior(7, portamento), "runtime configures Synth Glide");
  expect(runtime.setGlideBehavior(0, gate), "runtime configures SF2 module Glide");
  expect(!runtime.setGlideBehavior(hook_keys::kModuleCount, gate), "runtime rejects an unknown module");

  // SF2: a velocity gate that closes Glide renders exactly like Glide off.
  const auto renderSf2 = [](float glideMs, hook_keys::GlideBehavior behavior, std::uint8_t velocity) {
    hook_keys::TinySoundFontModule sf2(48000.0, 128);
    expect(sf2.loadFromFile("third_party/TinySoundFont/examples/florestan-subset.sf2"), "load SF2 for Glide gate test");
    sf2.setGlide(glideMs);
    sf2.setGlideBehavior(behavior);
    sf2.beginBlock();
    sf2.noteOnWithFilterVelocity(60, 100, velocity);
    std::vector<float> left(4096), right(4096);
    sf2.renderAdd(left.data(), right.data(), 4096, 1.0f);
    return left;
  };
  hook_keys::GlideBehavior sf2Gate;
  sf2Gate.velocityGateEnabled = true;
  sf2Gate.velocityThreshold = 70;
  const auto dry = renderSf2(0.0f, {}, 100);
  expect(renderSf2(500.0f, {}, 100) != dry, "SF2 Auto Glide bends the note");
  expect(renderSf2(500.0f, sf2Gate, 100) == dry, "SF2 velocity gate turns Glide off from the threshold");
  expect(renderSf2(500.0f, sf2Gate, 50) != dry, "SF2 velocity gate keeps Glide below the threshold");
  expect(renderSf2(500.0f, portamento, 100) == dry, "SF2 Portamento's first note plays without Glide");
}

// A divisao do Delay vale sobre uma batida: o BPM com Sync, ou os ms sem ele.
void testDelayDivisionsFollowTempo() {
  const auto echoAt = [](bool sync, float beatMultiplier, float bpm) {
    hook_keys::ModuleEffects effects;
    effects.prepare(48000.0);
    hook_keys::ModuleEffectsConfig config;
    config.delay.enabled = true;
    config.delay.sync = sync;
    config.delay.delayMs = 250.0f;
    config.delay.beatMultiplier = beatMultiplier;
    config.delay.feedback = 0.0f;
    config.delay.mix = 1.0f;
    effects.prepareFor(config);
    effects.setConfig(config, bpm);
    std::vector<float> left(4 * 48000 + 4800, 0.0f), right(left.size(), 0.0f);
    left[0] = right[0] = 1.0f;
    for (std::size_t offset = 0; offset < left.size(); offset += 256) {
      effects.process(left.data() + offset, right.data() + offset, std::min<std::size_t>(256, left.size() - offset));
    }
    return static_cast<std::size_t>(std::distance(left.begin() + 1,
        std::max_element(left.begin() + 1, left.end(), [](float a, float b) { return std::abs(a) < std::abs(b); }))) + 1;
  };
  const auto near = [](std::size_t actual, std::size_t expected) {
    return actual + 48 >= expected && actual <= expected + 48;
  };
  // 120 BPM: a beat is 24000 samples at 48 kHz.
  expect(near(echoAt(true, 4.0f, 120.0f), 96000), "Delay 1/1 synced lasts four beats");
  expect(near(echoAt(true, 2.0f, 120.0f), 48000), "Delay 1/2 synced lasts two beats");
  expect(near(echoAt(true, 1.0f, 120.0f), 24000), "Delay 1/4 synced lasts one beat");
  expect(near(echoAt(true, 0.5f, 120.0f), 12000), "Delay 1/8 synced lasts half a beat");
  expect(near(echoAt(true, 1.0f, 90.0f), 32000), "Delay synced follows the BPM");
  // Without Sync the knob (250 ms = 12000 samples) is the beat the division applies to.
  expect(near(echoAt(false, 1.0f, 120.0f), 12000), "without Sync 1/4 is the knob milliseconds");
  expect(near(echoAt(false, 2.0f, 120.0f), 24000), "without Sync 1/2 doubles the knob milliseconds");
  expect(near(echoAt(false, 0.25f, 120.0f), 3000), "without Sync 1/16 is a quarter of the knob milliseconds");
  expect(near(echoAt(false, 2.0f, 60.0f), 24000), "without Sync the BPM does not change the Delay");
}

// Card Mod no Synth: LFO faz a roda acionar o LFO do editor do Synth; User deixa
// a roda sem efeito no Synth.
void testSynthModCard() {
  const auto render = [](bool lfoCard, int wheel, std::uint8_t synthLfoTarget) {
    hook_keys::AnalogSynthModule synth(48000);
    hook_keys::AnalogSynthConfig config;
    config.oscillator1 = 0;
    config.oscillator2Enabled = false;
    config.oscillator3Enabled = false;
    config.oscillator1DetuneCents = config.oscillator2DetuneCents = config.oscillator3DetuneCents = 0.0f;
    config.glideMs = config.lfoDepth = config.filterEnvelope = 0.0f;
    config.filterResonance = 0.0f;
    config.lfoTarget = synthLfoTarget;
    expect(synth.setConfig(config), "configure Synth Mod card test");
    synth.setModulationMode(lfoCard ? 1 : 0, 7.55f);
    synth.beginBlock();
    synth.controlChange(1, static_cast<std::uint8_t>(wheel));
    synth.noteOn(60, 110);
    std::vector<float> left(24000), right(24000);
    synth.renderAdd(left.data(), right.data(), left.size(), 1.0f);
    return left;
  };
  expect(render(true, 0, 2) == render(false, 0, 2), "without the wheel both Mod modes sound the same");
  expect(render(true, 127, 2) != render(true, 0, 2), "Mod LFO: the wheel drives the Synth LFO");
  expect(render(true, 127, 1) != render(true, 127, 2), "Mod LFO: the Synth LFO destination follows the editor");
  expect(render(false, 127, 2) == render(false, 0, 2), "Mod User: the wheel does nothing in the Synth");
  expect(render(false, 127, 0) == render(false, 0, 0), "Mod User: not even on the pitch destination");

  hook_keys::NativeEngineRuntime runtime(48000, 128);
  expect(runtime.setModuleModulationMode(7, 1, 6.0f), "runtime routes the Mod card to the Synth");
}

void testOutputBoost() {
  const auto render = [](float master, float click) {
    hook_keys::NativeEngineRuntime runtime(48000, 128);
    runtime.setOutputGainDb(master, true);
    runtime.setMetronome(true, 120, click, 1, false, false, 4, 4);
    std::array<float, 512> left{}, right{};
    runtime.render(left.data(), right.data(), left.size());
    left.fill(0);
    right.fill(0);
    runtime.render(left.data(), right.data(), left.size());
    return *std::max_element(left.begin(), left.end());
  };
  const auto unity = render(0, 0.1f);
  expect(std::abs(render(12, 0.1f) - unity) < 0.000001f,
      "legacy positive Master values clamp to 0dB");
  expect(std::abs(render(0, 4.0f) - render(0, 1.0f)) < 0.000001f,
      "legacy positive Click values clamp to 0dB");
  expect(render(12, 1) <= 0.977238f,
      "Master limiter holds the summed bus at -0.2dBFS");
}

void testPostEqSpectrum() {
  using hook_keys::EqSpectrum;
  constexpr double rate = 48000.0;
  constexpr double toneHz = 937.5; // FFT bin 40.
  EqSpectrum tap;
  hook_keys::ModuleEffects effects;
  effects.prepare(rate);
  hook_keys::ModuleEffectsConfig config{};
  config.equalizer.enabled = false;
  effects.setConfig(config, 120);
  std::array<float, 128> left{}, right{};
  catlive::analysis::Capture reference(rate);
  reference.addReader();
  const auto measure = [&](int module, std::size_t frames = EqSpectrum::frames, double hz = 937.5) {
    for (std::size_t first = 0; first < frames; first += left.size()) {
      expect(tap.captureModule() == module, "only the selected module is tapped");
      for (std::size_t i = 0; i < left.size(); ++i) {
        left[i] = 0.5f * std::sin((first + i) * 6.283185307179586 * hz / rate);
        right[i] = -left[i]; // Stereo channels must not cancel in the analyzer.
      }
      reference.begin(left.data(), right.data(), static_cast<int>(left.size()));
      effects.process(left.data(), right.data(), left.size(), false, &tap);
      reference.finish(left.data(), right.data());
    }
    return tap.read(module, rate);
  };
  expect(tap.captureModule() == -1, "no spectrum work before the EQ opens");
  (void)tap.read(2, rate);
  const auto levels = measure(2);
  const auto peak = std::max_element(levels.begin(), levels.begin() + EqSpectrum::bandCount);
  const double center = 20 * std::pow(1000.0, double(peak - levels.begin()) / (EqSpectrum::bandCount - 1));
  expect(std::abs(center - toneHz) < 45, "RTA locates a known frequency");
  expect(*peak > 0.4f, "opposite-phase stereo still has energy");
  catlive::analysis::Frame sample;
  expect(reference.read(sample), "CatLive reference captured the same note");
  catlive::analysis::Analyzer expectedAnalyzer;
  const auto expectedTrace = expectedAnalyzer.analyze(&sample, 1);
  const auto normalize = [](float db) { return std::clamp((db + 96.f) / 102.f, 0.f, 1.f); };
  for (std::size_t i = 0; i < EqSpectrum::bandCount; ++i) {
    expect(std::abs(levels[i] - normalize(expectedTrace.input[i])) < 0.00001f &&
           std::abs(levels[i + EqSpectrum::bandCount] - normalize(expectedTrace.output[i])) < 0.00001f,
           "every pre/post EQ bin matches the CatLive analyzer");
  }
  // A delayed UI poll still displays the FFT. Both traces decay in dB per
  // second and a new note rises on the first complete window.
  const auto beforeQuiet = std::chrono::steady_clock::now();
  expect(tap.captureModule() == 2, "next window is armed");
  tap.append(nullptr, nullptr, EqSpectrum::frames);
  std::this_thread::sleep_for(std::chrono::milliseconds(110));
  const auto quiet = tap.read(2, rate);
  const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - beforeQuiet).count();
  const auto bin = static_cast<std::size_t>(peak - levels.begin());
  // The native release operates before the two smoothing passes. Quiet bins
  // near the noise floor therefore change the displayed slope near a peak.
  const auto quietReference = expectedAnalyzer.analyze(nullptr, 0, elapsed);
  expect(quiet[bin] < levels[bin], "the displayed note falls during silence");
  for (std::size_t i = 0; i < EqSpectrum::bandCount; ++i) {
    expect(std::abs(quiet[i] - normalize(quietReference.input[i])) < 0.0065f &&
           std::abs(quiet[i + EqSpectrum::bandCount] - normalize(quietReference.output[i])) < 0.0065f,
           "RTA release matches the smoothed native EQ at 72 dB/s");
  }
  const auto attack = measure(2);
  expect(std::abs(attack[bin] - levels[bin]) < 0.001f, "RTA responds immediately to the next attack");
  const auto rolling = measure(2, 1024, toneHz * 2);
  const auto upper = static_cast<std::size_t>(std::round(std::log(toneHz * 2 / 20) /
                                    std::log(1000.0) * (EqSpectrum::bandCount - 1)));
  expect(rolling[upper] > attack[upper] + 0.15f, "the next UI tick sees new audio inside an overlapping FFT window");
  config.equalizer.enabled = true;
  for (auto& band : config.equalizer.bands) band.enabled = false;
  config.equalizer.bands[0] = {true, hook_keys::EqBandType::highCut, 120.0f, 0.0f, 0.7071f, 2};
  effects.setConfig(config, 120);
  (void)measure(2);
  (void)tap.read(-1, rate);
  (void)tap.read(2, rate);
  const auto filtered = measure(2);
  expect(std::abs(filtered[peak - levels.begin()] - *peak) < 0.001f, "pre-EQ spectrum is independent of the filter");
  expect(filtered[EqSpectrum::bandCount + (peak - levels.begin())] < *peak - 0.32f, "the spectrum follows the processed EQ band");
  expect(tap.read(7, rate) == EqSpectrum::Levels{}, "opening another module clears the previous spectrum");
  expect(tap.captureModule() == 7, "capture follows the new module");
  tap.append(nullptr, nullptr, EqSpectrum::frames);
  expect(tap.read(7, rate) == EqSpectrum::Levels{}, "silent module clears every frequency band");
  for (unsigned i = 0; i < 16; ++i) {
    expect(tap.captureModule() == 7, "capture stays active between UI ticks");
    tap.append(nullptr, nullptr, EqSpectrum::frames);
  }
  expect(tap.captureModule() == -1, "capture sleeps when the editor stops polling");
  (void)tap.read(-1, rate);
  expect(tap.captureModule() == -1, "closing the analyzer releases capture");
}

void testUnityGainAnalysisAndSmoothing() {
  class AnalysisTone final : public hook_keys::ModuleSynth {
  public:
    void noteOn(std::uint8_t, std::uint8_t) noexcept override {}
    void noteOff(std::uint8_t) noexcept override {}
    void controlChange(std::uint8_t, std::uint8_t) noexcept override {}
    void pitchBend(std::uint16_t) noexcept override {}
    void allNotesOff() noexcept override {}
    void renderAdd(float* left, float* right, std::size_t frames, float gain) noexcept override {
      for (std::size_t frame = 0; frame < frames; ++frame, ++sample) {
        const auto value = static_cast<float>(0.25 * std::sin(
            6.283185307179586 * 1000.0 * static_cast<double>(sample) / 48000.0)) * gain;
        left[frame] += value;
        right[frame] += value * 0.4f;
      }
    }
    std::size_t sample = 0;
  } tone;

  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[7] = &tone;
  hook_keys::HookKeysEngine engine(modules);
  hook_keys::ModuleConfig config;
  config.gainLinear = 1.0f;
  config.effects.compressor.enabled = true;
  config.effects.compressor.ratio = 1.0f;
  expect(engine.setModuleConfig(7, config), "configure unity-gain module");
  static_cast<void>(engine.consumeModuleAnalysis(7));
  std::array<float, 2048> left{}, right{};
  engine.render(left.data(), right.data(), left.size());
  expect(*std::max_element(left.begin(), left.end()) > 0.249f,
      "0 dB is unity and does not hide attenuation in the module mixer");
  const auto stereoMeter = engine.consumeModulePeaks();
  expect(stereoMeter[14] > 0.249f && stereoMeter[14] < 0.251f,
      "module meter reads the same post-fader signal sent to the output");
  expect(stereoMeter[15] > 0.099f && stereoMeter[15] < 0.101f,
      "module meter preserves an independent right-channel peak");
  const auto analysis = engine.consumeModuleAnalysis(7);
  expect(analysis[0] > 0.249f && analysis[1] > 0.249f,
      "compressor Input and Output meters receive real pre/post processor audio");

  // Include an unread peak: disabling must clear it, not merely stop future capture.
  engine.render(left.data(), right.data(), left.size());
  config.effects.compressor.enabled = false;
  expect(engine.setModuleConfig(7, config), "disable compressor meters");
  engine.render(left.data(), right.data(), left.size());
  const auto disabledAnalysis = engine.consumeModuleAnalysis(7);
  expect(disabledAnalysis[0] == 0 && disabledAnalysis[1] == 0, "disabled compressor clears stale input/output peaks");
  engine.render(left.data(), right.data(), left.size());
  const auto bypassAnalysis = engine.consumeModuleAnalysis(7);
  expect(bypassAnalysis[0] == 0 && bypassAnalysis[1] == 0, "disabled compressor does not capture new peaks");
  expect(engine.consumeModulePeaks()[14] > 0.249f, "module fader meter remains active with compressor off");

  config.gainLinear = 0.25f;
  expect(engine.setModuleConfig(7, config), "queue smoothed fader gain");
  left.fill(0);
  right.fill(0);
  engine.render(left.data(), right.data(), 512);
  float largestStep = 0.0f;
  for (std::size_t index = 1; index < 512; ++index) {
    largestStep = std::max(largestStep, std::abs(left[index] - left[index - 1]));
  }
  expect(largestStep < 0.04f, "mapped fader changes are ramped without zipper ticks");
}

void testSoundFontGlide() {
  const auto render = [](bool enabled, int note) {
    hook_keys::TinySoundFontModule synth(48000, 128);
    expect(synth.loadFromFile("third_party/TinySoundFont/examples/florestan-subset.sf2"), "load SF2 for Glide");
    synth.setGlide(enabled ? 500 : 0);
    synth.beginBlock();
    synth.noteOn(static_cast<std::uint8_t>(note), 110);
    std::vector<float> left(19200), right(19200);
    synth.renderAdd(left.data(), right.data(), left.size(), 1);
    synth.noteOff(static_cast<std::uint8_t>(note));
    std::vector<float> tail(48000), tailRight(48000);
    synth.renderAdd(tail.data(), tailRight.data(), tail.size(), 1);
    expect(std::all_of(tail.end() - 128, tail.end(), [](float v) { return std::abs(v) < 0.00001f; }), "Glide preserves note-off/release");
    return left;
  };
  const auto dry = render(false, 60);
  const auto wet = render(true, 60);
  expect(dry != wet, "the first SF2 note already receives Auto Glide");
  expect(dry == render(false, 60), "Glide OFF restores normal SF2 pitch");
}

void testMidiDuringLoadingIsDiscarded() {
  hook_keys::NativeEngineRuntime runtime(48000, 128);
  hook_keys::ModuleConfig config;
  config.enabled = true;
  expect(runtime.setModuleConfig(7, config), "prepare Synth before loading gate test");
  runtime.setMidiInputEnabled(false);
  for (int index = 0; index < 1000; ++index) {
    expect(runtime.sendMidi(0, 0x90, 60, 127), "blocked MIDI is discarded without filling queue");
  }
  runtime.setMidiInputEnabled(true);
  std::array<float, 512> left{}, right{};
  runtime.render(left.data(), right.data(), left.size());
  expect(std::all_of(left.begin(), left.end(), [](float sample) { return sample == 0; }),
      "opening MIDI after loading does not replay discarded notes");
  expect(runtime.sendMidi(0, 0x90, 64, 127), "new MIDI enters after loading");
  runtime.render(left.data(), right.data(), left.size());
  expect(std::any_of(left.begin(), left.end(), [](float sample) { return std::abs(sample) > 0.00001f; }),
      "new note sounds normally after loading");
}

void testTranceGateProcessing() {
  // Gate runs sample-by-sample, and does not send MIDI retriggers.
  {
    hook_keys::ModuleEffects processor;
    processor.prepare(48000);
    hook_keys::ModuleEffectsConfig config;
    config.tranceGate.enabled = true;
    config.tranceGate.length = 2;
    config.tranceGate.steps = 1;
    config.tranceGate.gate = 0.5f;
    processor.setConfig(config, 120);
    std::vector<float> left(24000, 1.0f), right(24000, 0.5f);
    processor.process(left.data(), right.data(), left.size());
    expect(left[1000] > 0.99f && left[5000] < 0.00001f, "Trance Gate opens/closes in audio callback at 120 BPM");
    expect(left[11000] < 0.00001f && left[13000] > 0.99f, "disabled gate step is a rest and pattern wraps");
    for (std::size_t index = 0; index < left.size(); ++index) {
      expect(std::abs(right[index] - left[index] * 0.5f) < 0.00001f, "gate preserves stereo balance");
      if (index) expect(std::abs(left[index] - left[index - 1]) < 0.01f, "gate transitions are smoothed, not clicks");
    }
    processor.reset();
    processor.setConfig(config, 240);
    std::fill(left.begin(), left.end(), 1.0f);
    std::fill(right.begin(), right.end(), 1.0f);
    processor.process(left.data(), right.data(), 6000);
    expect(left[1000] > 0.99f && left[2500] < 0.001f, "240 BPM doubles the pulse rate");
    config.tranceGate.steps = 0;
    config.tranceGate.depth = 0.5f;
    processor.setConfig(config, 120);
    std::fill(left.begin(), left.end(), 1.0f);
    processor.process(left.data(), right.data(), left.size());
    expect(std::abs(left.back() - 0.5f) < 0.00001f, "50 percent Depth retains half the volume when closed");
    config.tranceGate.enabled = false;
    processor.setConfig(config, 120);
    std::fill(left.begin(), left.end(), 1.0f);
    processor.process(left.data(), right.data(), left.size());
    expect(left.back() > 0.999f, "gate OFF restores unpulsed audio");

    RecordingSynth synth;
    hook_keys::HookKeysEngine::SynthModules modules{};
    modules[6] = &synth;
    hook_keys::HookKeysEngine engine(modules);
    hook_keys::ModuleConfig module;
    module.effects.tranceGate = config.tranceGate;
    module.effects.tranceGate.enabled = true;
    expect(engine.setModuleConfig(6, module), "configure native gate module");
    for (const auto note : {60, 64, 67}) expect(engine.enqueueMidi(midi(0x90, note, 100)), "gate chord input");
    for (int block = 0; block < 500; ++block) process(engine);
    expect(synth.events.size() == 3, "Trance Gate keeps the chord without generating NoteOn/Off");
    expect(synth.events[0].data1 == 60 && synth.events[1].data1 == 64 && synth.events[2].data1 == 67,
        "gate does not transpose the played chord");
    for (const auto note : {60, 64, 67}) expect(engine.enqueueMidi(midi(0x80, note, 0)), "release gate chord");
    process(engine);
    expect(synth.events.size() == 6, "gate releases only the actual played notes");
  }
}

// O banco de amostras vive em 16 bits e a escala virou ganho de voz. Um erro
// de fator 32767 para qualquer lado nao mudaria a forma de onda, so o nivel,
// entao o unico jeito de pegar isso e olhar a amplitude absoluta.
void testSoundFontSampleScale() {
  constexpr std::size_t blockFrames = 512;
  hook_keys::TinySoundFontModule soundFont(48000.0, blockFrames, 256);
  expect(soundFont.loadFromFile("third_party/TinySoundFont/examples/florestan-subset.sf2"),
      "load SF2 for sample scale regression");
  soundFont.beginBlock();
  soundFont.noteOn(60, 127);
  std::array<float, blockFrames * 8> left{}, right{};
  for (std::size_t offset = 0; offset < left.size(); offset += blockFrames) {
    soundFont.renderAdd(left.data() + offset, right.data() + offset, blockFrames, 1.0f);
  }
  float peak = 0.0f;
  for (const auto sample : left) peak = std::max(peak, std::abs(sample));
  expect(peak > 0.01f, "a full velocity note is audible, not divided by the 16 bit range");
  expect(peak < 1.0f, "a full velocity note stays below clipping, not multiplied by it");
}

// O pedal de sustain nao pode encolher nem inflar a polifonia. Contar as notas
// presas por ele fazia o motor roubar notas que ainda deviam soar, e o timbre
// inteiro parecia comprimido; ignora-las por completo deixava o teto interno
// do TinySoundFont estourar, onde a nota nova nao saia. Quem devolve lugar e
// a folga real do banco de vozes, perguntada ao proprio modulo.
void testSustainPedalDoesNotConsumeThePolyphony() {
  RecordingSynth synth;
  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[0] = &synth;
  hook_keys::HookKeysEngine engine(modules);
  hook_keys::ModuleConfig config;
  config.polyphony = 2;
  expect(engine.setModuleConfig(0, config), "configure two-voice polyphony with sustain");
  expect(engine.enqueueMidi(midi(0xb0, 64, 127)), "press the sustain pedal");
  expect(engine.enqueueMidi(midi(0x90, 60, 100)), "first sustained note");
  expect(engine.enqueueMidi(midi(0x80, 60, 0)), "release the first key, the pedal holds the voice");
  expect(engine.enqueueMidi(midi(0x90, 64, 100)), "second sustained note");
  expect(engine.enqueueMidi(midi(0x80, 64, 0)), "release the second key");
  process(engine);
  synth.events.clear();
  expect(engine.enqueueMidi(midi(0x90, 67, 100)), "third note while both keys are pedalled");
  process(engine);
  expect(synth.events.size() == 1 && synth.events[0].type == Event::Type::noteOn,
      "a pedalled note does not spend the polyphony the musician chose");

  // Com o banco interno cheio a folga vira o criterio, e o sacrificio recai
  // sobre a nota mais antiga presa pelo pedal, nunca sobre a tecla em uso.
  synth.voicePoolNearlyFull = true;
  synth.events.clear();
  expect(engine.enqueueMidi(midi(0x90, 72, 100)), "note arriving with the voice pool nearly full");
  process(engine);
  expect(synth.events.size() == 2, "a full voice pool frees room before the new note");
  expect(synth.events[0].type == Event::Type::noteOff && synth.events[0].data1 == 60,
      "the oldest pedalled note is the one released");
  expect(synth.events[1].type == Event::Type::noteOn && synth.events[1].data1 == 72,
      "the new note still sounds");

  synth.voicePoolNearlyFull = false;
  expect(engine.enqueueMidi(midi(0x80, 67, 0)), "release the third key onto the pedal");
  expect(engine.enqueueMidi(midi(0x80, 72, 0)), "release the fourth key onto the pedal");
  process(engine);
  synth.events.clear();
  expect(engine.enqueueMidi(midi(0xb0, 64, 0)), "release the sustain pedal");
  expect(engine.enqueueMidi(midi(0x90, 76, 100)), "a note after the pedal finds free polyphony");
  expect(engine.enqueueMidi(midi(0x90, 77, 100)), "and a second one fills it again");
  process(engine);
  const auto steals = std::count_if(synth.events.begin(), synth.events.end(),
      [](const Event& event) { return event.type == Event::Type::noteOff; });
  expect(steals == 0, "lifting the pedal frees the held notes instead of stealing new ones");
}

void testSixNoteSoundFontChordKeepsEveryVoice() {
  constexpr std::array<std::uint8_t, 6> notes{48, 52, 55, 60, 64, 67};
  // static: o MSVC exige captura para uma constexpr local usada dentro da
  // lambda, e capturar tiraria o valor do contexto constante.
  static constexpr std::size_t frames = 512;
  const auto render = [](const auto& playedNotes) {
    hook_keys::TinySoundFontModule soundFont(48000.0, frames, 256);
    expect(soundFont.loadFromFile("third_party/TinySoundFont/examples/florestan-subset.sf2"),
        "load SF2 for six-note chord regression");
    soundFont.beginBlock();
    for (const auto note : playedNotes) soundFont.noteOn(note, 100);
    std::array<float, frames> left{}, right{};
    soundFont.renderAdd(left.data(), right.data(), frames, 1.0f);
    return left;
  };

  const auto chord = render(notes);
  std::array<float, frames> separateSum{};
  for (const auto note : notes) {
    const std::array<std::uint8_t, 1> single{note};
    const auto voice = render(single);
    for (std::size_t frame = 0; frame < frames; ++frame) separateSum[frame] += voice[frame];
  }
  for (std::size_t frame = 0; frame < frames; ++frame) {
    expect(std::abs(chord[frame] - separateSum[frame]) < 0.0001f,
        "a six-note SF2 chord renders every requested note without internal voice loss");
  }
}

void testNewSoftNoteDoesNotFilterHeldChord() {
  for (const bool sf2 : {false, true}) {
    for (const bool interleaved : {false, true}) {
      for (const auto velocities : {std::array<std::uint8_t, 2>{127, 35}, std::array<std::uint8_t, 2>{35, 127}}) {
        for (const std::size_t frames : {64u, 256u, 512u}) {
          std::array<std::unique_ptr<hook_keys::ModuleSynth>, 3> synths;
          std::array<std::unique_ptr<hook_keys::HookKeysEngine>, 3> engines;
          for (std::size_t i = 0; i < synths.size(); ++i) {
            if (sf2) {
              auto synth = std::make_unique<hook_keys::TinySoundFontModule>(48000, 512);
              expect(synth->loadFromFile("third_party/TinySoundFont/examples/florestan-subset.sf2"), "load velocity isolation SF2");
              synths[i] = std::move(synth);
            } else {
              auto synth = std::make_unique<hook_keys::AnalogSynthModule>(48000);
              hook_keys::AnalogSynthConfig config;
              config.voiceMode = 0;
              config.glideMs = 0;
              config.filterEnvelope = 0;
              config.lfoDepth = 0;
              expect(synth->setConfig(config), "configure velocity isolation synth");
              synths[i] = std::move(synth);
            }
            hook_keys::HookKeysEngine::SynthModules modules{};
            const std::size_t module = sf2 ? 0 : 7;
            modules[module] = synths[i].get();
            engines[i] = std::make_unique<hook_keys::HookKeysEngine>(modules);
            hook_keys::ModuleConfig config;
            // Este teste mede linearidade entre vozes, não o limiter final do
            // módulo. Mantenha a soma abaixo de -0,2 dBFS para isolar o DSP
            // de velocity/filtro que ele realmente verifica.
            config.gainLinear = sf2 ? 0.10f : 0.25f;
            config.effects.cutoff.velocityCurve = {0, 32, 64, 96, 127};
            // Fixed amplitude separates filter modulation from the deliberately
            // quieter amplitude of a soft note.
            config.velocityCurve = {100, 100, 100, 100, 100};
            expect(engines[i]->setModuleConfig(module, config), "configure per-note filter regression");
          }
          expect(engines[0]->enqueueMidi(midi(0x90, 72, velocities[0])), "combined held note");
          expect(engines[1]->enqueueMidi(midi(0x90, 72, velocities[0])), "isolated held note");
          std::array<std::array<float, 512>, 3> left{}, right{};
          std::array<std::array<float, 1024>, 3> stereo{};
          double error = 0, reference = 0;
          for (int block = 0; block < 60; ++block) {
            if (block == 20) {
              expect(engines[0]->enqueueMidi(midi(0x90, 48, velocities[1])), "new note after held note");
              expect(engines[2]->enqueueMidi(midi(0x90, 48, velocities[1])), "isolated new note");
            }
            for (std::size_t i = 0; i < engines.size(); ++i) {
              if (interleaved) {
                engines[i]->renderInterleaved(stereo[i].data(), frames, 2);
                for (std::size_t j = 0; j < frames; ++j) {
                  left[i][j] = stereo[i][j * 2];
                  right[i][j] = stereo[i][j * 2 + 1];
                }
              } else {
                engines[i]->render(left[i].data(), right[i].data(), frames);
              }
            }
            if (block < 20) continue;
            for (std::size_t j = 0; j < frames; ++j) {
              const double expectedLeft = left[1][j] + left[2][j];
              const double expectedRight = right[1][j] + right[2][j];
              error += std::abs(left[0][j] - expectedLeft) + std::abs(right[0][j] - expectedRight);
              reference += std::abs(expectedLeft) + std::abs(expectedRight);
            }
          }
          if (error > reference * 0.0001) {
            std::cerr << "Velocity isolation " << (sf2 ? "SF2" : "Synth")
                      << " buffer=" << frames << " interleaved=" << interleaved
                      << " newVelocity=" << static_cast<int>(velocities[1]) << " relative error=" << error / reference << '\n';
          }
          expect(reference > 0.01 && error < reference * 0.0001,
              "a soft or hard new note must not alter or compress a held note, in either output layout");
        }
      }
    }
  }
}

void testNativeArpeggiatorScheduler() {
  hook_keys::NativeArpeggiator arp;
  hook_keys::NativeArpeggiatorConfig config;
  config.enabled = true;
  config.gate = 0.5f;
  std::vector<std::array<int, 3>> events;
  int clock = 0;
  const auto emit = [&](auto note, auto velocity) { events.push_back({clock, note, velocity}); };
  const auto render = [&](int frames, float bpm = 120.0f) {
    const auto end = clock + frames;
    while (clock < end) {
      const auto block = arp.begin(config, 48000, bpm, std::min(512, end - clock), emit);
      arp.advance(block, 48000, bpm);
      clock += static_cast<int>(block);
    }
  };
  arp.note(0, 0, 60, 100); arp.note(0, 0, 64, 80); arp.note(0, 0, 67, 90);
  render(18001);
  expect(events.size() == 7, "native arp emits three gates and the next onset, no direct chord");
  expect(events[0] == std::array<int, 3>{0, 60, 100}, "first note starts at the first sample");
  expect(events[1] == std::array<int, 3>{3000, 60, 0}, "gate note off is sample accurate");
  expect(events[2] == std::array<int, 3>{6000, 64, 80}, "second step follows exact BPM");
  expect(events[4] == std::array<int, 3>{12000, 67, 90}, "third step keeps source velocity");
  arp.sustain(0, 0, true);
  for (auto note : {60, 64, 67}) arp.note(0, 0, note, 0);
  expect(arp.active(), "sustain keeps source keys in sequence");
  render(6000);
  const auto before = events.size();
  arp.sustain(0, 0, false);
  render(24000);
  expect(events.size() <= before + 1 && !arp.active(), "pedal release ends sequence without stuck notes");
  for (int mode = 0; mode < 4; ++mode) {
    arp.reset(emit); clock = 0; events.clear(); config.mode = mode;
    arp.note(0, 0, 67, 100); arp.note(0, 0, 60, 100); arp.note(0, 0, 64, 100);
    render(18001);
    const std::array<std::array<int, 4>, 4> expected{{{60, 64, 67, 60}, {67, 64, 60, 67}, {60, 64, 67, 64}, {67, 60, 64, 67}}};
    for (std::size_t n = 0; n < 4; ++n) expect(events[n * 2][1] == expected[mode][n], "native arp mode sequence");
  }
  for (int mode : {2, 3}) {
    arp.reset(emit); clock = 0; events.clear(); config.mode = mode; config.measureBeats = 1;
    for (int key : {67, 60, 69, 64, 62}) arp.note(0, 0, key, 96);
    render(48001);
    const std::array<int, 9> expected = mode == 2
        ? std::array<int, 9>{60, 62, 64, 67, 69, 67, 64, 62, 60}
        : std::array<int, 9>{67, 60, 69, 64, 62, 67, 60, 69, 64};
    for (std::size_t n = 0; n < expected.size(); ++n)
      expect(events[n * 2][1] == expected[n], "long up/down and played sequences cross short bar lines");
  }
  arp.reset(emit); clock = 0; events.clear(); config.mode = 0;
  config.measureBeats = 3; config.octaves = 2; config.swing = 0.5f;
  arp.note(0, 0, 60, 100); arp.note(0, 0, 64, 100); arp.note(0, 0, 67, 100);
  render(72001);
  expect(events[2][0] == 9000 && events[4][0] == 12000, "swing alternates long and short while preserving pair length");
  expect(events[6][1] == 72, "octave expansion starts next octave");
  expect(events.back()[0] == 72000 && events.back()[1] == 60, "6/8 measure restarts on its exact downbeat");
  arp.reset(emit); clock = 0; events.clear(); config.swing = 0; config.octaves = 1; config.measureBeats = 0;
  arp.note(0, 0, 60, 100);
  render(480001, 132.5f);
  int onset = 0;
  for (const auto& event : events) if (event[2]) {
    const auto expected = onset++ * 48000.0 * 60.0 / 132.5 * 0.25;
    expect(std::abs(event[0] - expected) <= 1.001, "fractional BPM does not accumulate rounding drift");
  }
  arp.reset(emit);
  arp.note(0, 0, 60, 100); arp.note(1, 1, 60, 90);
  arp.sustain(0, 0, true); arp.note(0, 0, 60, 0); arp.sustain(0, 0, false);
  expect(arp.active(), "releasing one input does not release another keyboard");
  arp.note(1, 1, 60, 0); render(1);
  expect(!arp.active(), "last input releases the note");
}

void testNativeArpeggiatorEngineRouting() {
  RecordingSynth arpeggiated, normal;
  hook_keys::HookKeysEngine::SynthModules modules{};
  modules[0] = &arpeggiated; modules[1] = &normal;
  auto engine = std::make_unique<hook_keys::HookKeysEngine>(modules);
  hook_keys::ModuleConfig config;
  config.nativeArpeggiator.enabled = true;
  expect(engine->setModuleConfig(0, config), "enable native arp");
  hook_keys::ModuleConfig normalConfig;
  expect(engine->setModuleConfig(1, normalConfig), "configure normal module on same input");
  for (auto note : {60, 64, 67}) expect(engine->enqueueMidi(midi(0x90, note, 100)), "queue chord");
  process(*engine);
  const auto noteCount = [](const RecordingSynth& synth) {
    return std::count_if(synth.events.begin(), synth.events.end(), [](auto event) { return event.type == Event::Type::noteOn; });
  };
  expect(noteCount(arpeggiated) == 1, "native arp never leaks the source chord");
  expect(noteCount(normal) == 3, "other modules remain polyphonic");
  expect(engine->enqueueMidi(midi(0xb0, 64, 127)), "sustain down");
  for (auto note : {60, 64, 67}) expect(engine->enqueueMidi(midi(0x80, note, 0)), "release chord");
  std::vector<float> audio(24000 * 2);
  engine->renderInterleaved(audio.data(), 24000, 2);
  expect(noteCount(arpeggiated) > 1, "arp continues under pedal");
  expect(std::none_of(arpeggiated.events.begin(), arpeggiated.events.end(), [](auto event) {
    return event.type == Event::Type::controlChange && event.data1 == 64 && event.data2 >= 64;
  }), "sustain never reaches generated voices");
  const auto count = noteCount(arpeggiated);
  expect(engine->enqueueMidi(midi(0xb0, 64, 0)), "sustain up");
  engine->renderInterleaved(audio.data(), 24000, 2);
  expect(noteCount(arpeggiated) == count, "pedal up stops arp");
  expect(engine->enqueueMidi(midi(0xb0, 64, 127)), "pedal before disabling");
  process(*engine);
  config.nativeArpeggiator.enabled = false;
  expect(engine->setModuleConfig(0, config), "disable arp"); process(*engine);
  config.nativeArpeggiator.enabled = true;
  expect(engine->setModuleConfig(0, config), "enable with pedal held"); process(*engine);
  expect(engine->enqueueMidi(midi(0x90, 62, 100)), "new chord with held pedal"); process(*engine);
  expect(engine->enqueueMidi(midi(0x80, 62, 0)), "release key with held pedal");
  const auto held = noteCount(arpeggiated);
  engine->renderInterleaved(audio.data(), 24000, 2);
  expect(noteCount(arpeggiated) > held, "enabling arp inherits pedal without repedaling");
  expect(engine->stopAllNotes(), "panic native arp"); process(*engine);
  const auto panicked = noteCount(arpeggiated);
  engine->renderInterleaved(audio.data(), 24000, 2);
  expect(noteCount(arpeggiated) == panicked, "panic clears held arp keys and clock");
  expect(!engine->setModuleConfig(6, config), "B3 rejects arp");
  config.nativeArpeggiator.gate = std::nanf("");
  expect(!engine->setModuleConfig(0, config), "nonfinite arp settings rejected");
}

void testNativePresetArpeggiatorPreservesSustainChannel() {
  auto actual = std::make_unique<hook_keys::NativeEngineRuntime>(48000, 128);
  auto reference = std::make_unique<hook_keys::NativeEngineRuntime>(48000, 128);
  hook_keys::ModuleConfig module;
  module.gainLinear = 0.15f;
  hook_keys::NativeArpeggiatorConfig arp;
  arp.enabled = true;
  for (auto* runtime : {actual.get(), reference.get()}) {
    expect(runtime->sendMidi(0, 0xb2, 64, 127), "pedal channel 3 before switching preset");
    expect(runtime->beginPresetTransition(), "prepare native arp preset");
    expect(runtime->setModuleConfig(7, module), "enable native synth in next preset");
    expect(runtime->setNativeArpeggiator(7, arp), "configure arp before commit");
    expect(runtime->commitPresetTransition(), "commit native arp preset");
  }
  // The reference explicitly repedals. Actual must inherit the same channel.
  expect(reference->sendMidi(0, 0xb2, 64, 127), "reference pedal channel 3");
  for (auto* runtime : {actual.get(), reference.get()}) {
    expect(runtime->sendMidi(0, 0xb0, 64, 0), "other channel pedal does not release channel 3");
    expect(runtime->sendMidi(0, 0x92, 60, 100), "play channel 3 after switch");
    expect(runtime->sendMidi(0, 0x82, 60, 0), "release key; arp must remain held by inherited pedal");
  }
  std::array<float, 256> a{}, b{};
  double energy = 0;
  for (int block = 0; block < 240; ++block) {
    actual->renderInterleaved(a.data(), 128, 2);
    reference->renderInterleaved(b.data(), 128, 2);
    for (std::size_t i = 0; i < a.size(); ++i) {
      expect(std::abs(a[i] - b[i]) < 0.000001f, "preset restores sustain on its original MIDI channel");
      energy += std::abs(a[i]);
    }
  }
  expect(energy > 1, "inherited pedal keeps arpeggiator sounding after key release");
}

void testNativePerformanceAndTonePreserveEffects() {
  auto actual = std::make_unique<hook_keys::NativeEngineRuntime>(48000, 128);
  auto reference = std::make_unique<hook_keys::NativeEngineRuntime>(48000, 128);
  hook_keys::ModuleConfig module;
  module.gainLinear = 0.12f;
  module.effects.equalizer.enabled = true;
  module.effects.equalizer.bands[2].gainDb = -5;
  module.effects.delay.enabled = true;
  module.effects.delay.mix = 0.2f;
  module.effects.delay.delayMs = 80;
  hook_keys::NativeArpeggiatorConfig arp;
  arp.enabled = true;
  arp.autoFaderEnabled = true;
  for (auto* runtime : {actual.get(), reference.get()}) {
    expect(runtime->setModuleConfig(7, module), "configure performance test synth");
    expect(runtime->setModuleEffects(7, module.effects), "set EQ and Delay before performance edits");
    expect(runtime->setNativeArpeggiator(7, arp), "enable arp before performance edits");
    expect(runtime->sendMidi(0, 0x90, 60, 100), "hold source during tone edits");
  }
  module.effects.autoFader = {true, arp.autoFaderBeats, arp.autoFaderDepthDb};
  std::array<float, 256> a{}, b{};
  double energy = 0;
  for (int block = 0; block < 200; ++block) {
    if (block % 10 == 0) {
      auto performance = module;
      performance.gainLinear = 0; performance.enabled = false; performance.effects = {};
      expect(actual->setModulePerformance(7, performance), "routing edit cannot change fader, ON/OFF, FX or arp");
      auto& cutoff = module.effects.cutoff;
      cutoff.enabled = true;
      cutoff.frequencyHz = 200 + block * 60.0f;
      module.effects.inputGainDb = -12 + block * 0.05f;
      expect(actual->setModuleTone(7, cutoff, module.effects.inputGainDb), "native tone edits");
      expect(reference->setModuleEffects(7, module.effects), "equivalent reference FX config");
    }
    actual->renderInterleaved(a.data(), 128, 2);
    reference->renderInterleaved(b.data(), 128, 2);
    for (std::size_t i = 0; i < a.size(); ++i) {
      expect(std::isfinite(a[i]) && std::abs(a[i] - b[i]) < 0.000001f, "performance and tone preserve held arp, EQ, Delay, fader and Auto Fader");
      energy += std::abs(a[i]);
    }
  }
  expect(energy > 1, "tone comparison renders sounding audio");
  expect(!actual->setModuleTone(6, module.effects.cutoff, 0), "B3 rejects generic cutoff");
  expect(!actual->setModuleTone(7, {}, std::nanf("")), "tone rejects nonfinite gain");
  expect(!actual->setModulePerformance(hook_keys::kModuleCount, module), "performance rejects invalid module");
}

// Timbres da biblioteca: a batida mais antiga da mesma tecla, quando sai, desce em reta por 300 ms.
void testSameKeyOldestStrikeFadesOver300Ms() {
  const char* path = "assets/hook-b3/drawbar-0.sf2";
  const std::size_t first = 9600, second = 19200, total = 19200 + 24000;
  std::vector<float> both(total, 0.0f), bothRight(total, 0.0f), later(total, 0.0f), laterRight(total, 0.0f);
  hook_keys::TinySoundFontModule all(48000.0, 128), recent(48000.0, 128);
  expect(all.loadFromFile(path) && recent.loadFromFile(path), "load drawbar SF2 for the same-key fade test");
  all.beginBlock();
  recent.beginBlock();
  all.noteOn(48, 100);
  all.renderAdd(both.data(), bothRight.data(), first, 1.0f);
  recent.renderAdd(later.data(), laterRight.data(), first, 1.0f);
  all.keepNoteStrikes(48, 1);
  all.noteOn(48, 100);
  recent.noteOn(48, 100);
  all.renderAdd(both.data() + first, bothRight.data() + first, second - first, 1.0f);
  recent.renderAdd(later.data() + first, laterRight.data() + first, second - first, 1.0f);
  // Só a primeira batida passa do limite de uma anterior: ela sai e a diferença entre os dois é ela.
  all.keepNoteStrikes(48, 1);
  recent.keepNoteStrikes(48, 1);
  all.noteOn(48, 100);
  recent.noteOn(48, 100);
  all.renderAdd(both.data() + second, bothRight.data() + second, total - second, 1.0f);
  recent.renderAdd(later.data() + second, laterRight.data() + second, total - second, 1.0f);
  float level = 0.0f;
  for (std::size_t i = first; i < second; ++i) level = std::max(level, std::abs(both[i] - later[i]));
  std::size_t last = second;
  for (std::size_t i = second; i < total; ++i) if (std::abs(both[i] - later[i]) > level * 0.01f) last = i;
  const double fadeMs = static_cast<double>(last - second) / 48.0;
  expect(level > 0.01f && fadeMs > 285.0 && fadeMs < 305.0, "the oldest strike of a key fades over 300 ms");
}

void testDrummerKeepsFourStrikesPerNote() {
  // Bronze Drummer: FX Percussion é mono sobre a própria nota com quatro vozes (cinco batidas na mesma
  // nota soam como quatro); pratos e hihat ficam livres (soam todas); Kick, Snare e Toms são mono.
  const auto level = [](int mode, std::initializer_list<std::uint8_t> keys, int blocks = 160) {
    hook_keys::DrummerBus bus(48000.0, 128);
    std::vector<float> dc(48000 * 2, 0.05f);
    expect(bus.loadChannelSample(0, dc.data(), 48000, "dc"), "load drummer WAV for same-key test");
    bus.setChannelStrikeMode(0, mode);
    bus.beginBlock();
    for (auto key : keys) expect(bus.trigger(0, key, 127), "queue drummer hit");
    std::vector<float> left(128), right(128);
    float last = 0.0f;
    for (int block = 0; block < blocks; ++block) {
      std::fill(left.begin(), left.end(), 0.0f);
      std::fill(right.begin(), right.end(), 0.0f);
      if (block > 0) bus.beginBlock();
      bus.renderAdd(left.data(), right.data(), left.size(), 1.0f);
      last = std::abs(left.back());
    }
    return last;
  };
  using Bus = hook_keys::DrummerBus;
  const auto one = level(Bus::kStrikeFourPerNote, {36});
  expect(one > 0.001f, "the drummer WAV sounds");
  expect(std::abs(level(Bus::kStrikeFourPerNote, {36, 36, 36, 36}) - 4.0f * one) < one * 0.02f, "FX Percussion keeps four strikes per note");
  expect(std::abs(level(Bus::kStrikeFourPerNote, {36, 36, 36, 36, 36}) - 4.0f * one) < one * 0.02f, "the fifth strike takes the oldest one out");
  // A mais antiga não some na hora: desce em 300 ms (aos ~107 ms ainda soa).
  expect(level(Bus::kStrikeFourPerNote, {36, 36, 36, 36, 36}, 40) > 4.3f * one, "the oldest strike is still fading after 100 ms");
  expect(std::abs(level(Bus::kStrikeFourPerNote, {36, 38, 40}) - 3.0f * one) < one * 0.02f, "different notes keep all strikes");
  expect(std::abs(level(Bus::kStrikeFree, {36, 36, 36}) - 3.0f * one) < one * 0.02f, "cymbals and hihat stack every strike");
  expect(std::abs(level(Bus::kStrikeMono, {36, 36, 36}) - one) < one * 0.02f, "kick, snare and toms stay mono");
}

int main() {
  testDrummerKeepsFourStrikesPerNote();
  testSameKeyOldestStrikeFadesOver300Ms();
  testWahPhaserAmpProcessing();
  testVelocityCurveFreePoints();
  testPedalNoiseIsShortAndQuiet();
  testReleaseNoisePlaysPerNoteOff();
  testReleaseNoisePlaysWithTheSustainPedalDown();
  testPedalNoiseStopsWhenDisabled();
  testEffectDeclickKeepsTrebleClean();
  testOrganRotaryStaysLinearWhenHot();
  testCatSynthOscillatorSwitchAndAutoGlide();
  testCatSynthMonoRetriggerIsSmooth();
  testOrganRotaryOffIsTransparent();
  testOrganCabinetHasFixedGain();
  testSoundFontReplacementKeepsWaveformContinuous();
  testPresetTransitionKeepsSharedOrganOutputContinuous();
  testPostEqSpectrum();
  testNativePresetArpeggiatorPreservesSustainChannel();
  testNativePerformanceAndTonePreserveEffects();
  testNativeArpeggiatorScheduler();
  testNativeArpeggiatorEngineRouting();
  expect(hook_keys::ModuleConfig{}.polyphony == 128, "new modules default to 128-note polyphony");
  testVibesPitchModulationAndZeroBypass();
  testNewSoftNoteDoesNotFilterHeldChord();
  testSixNoteSoundFontChordKeepsEveryVoice();
  testSoundFontSampleScale();
  testSustainPedalDoesNotConsumeThePolyphony();
  testTranceGateProcessing();
  testEffectParametersDoNotClickOnChange();
  testContinuousEffectEditsWithAudio();
  testMidiDuringLoadingIsDiscarded();
  testSoundFontGlide();
  testMetersAndNoteRelease();
  testModWheelWithZeroDepth();
  testSoundFontTremolo();
  testPolyAutoGlide();
  testBronzeSynthFactoryPolyphony();
  testBronzeSynthMonoNoteChanges();
  testBronzeSynthPolyStealFadesOut();
  testBronzeSynthZeroReleaseDoesNotClick();
  testSynthRetriggerHasNoClick();
  testGlidePortamentoAndVelocityGate();
  testSynthModCard();
  testDelayDivisionsFollowTempo();
  testVelocityLimits();
  testMetronomeOutputRoute();
  testTrackPlayerPlaysRoutesLoopsAndEnds();
  testOutputBoost();
  testUnityGainAnalysisAndSmoothing();
  testGlobalTranspose();
  testModuleTransposeAndTuning();
  testModuleLowCut();
  testModuleDualMonoOutputRouting();
  testPerModuleOutputLimiter();
  testSampleModuleOutputTrim();
  testNewLayerStartsAtItsFaderGain();
  testFeltFollowsTheKeysTheSustainPedalAndItsOwnVolume();
  testRuntimeFeltPlaysTheBundledSoundFont();
  testRuntimeReleaseNoiseSoundFontPlaysOnKeyRelease();
  testRangeAndOctaveRouting();
  testKeyboardBroadcastRouting();
  testPatternGeneratorRouting();
  testMonoVoiceSteal();
  testRepeatedNoteLayersUntilNoteOff();
  testGmDrumHiHatChoke();
  testGmDrumPerNoteZeroRelease();
  testFifoPolyphonySteal();
  testOrganSustainedNoteDoesNotOverlap();
  testOrganRepeatedKeyUnderPedalChangesNothing();
  testOrganReleaseDoesNotCutTheCabinet();
  testOrganTwoManualsFollowTheirDevices();
  testModuleScreenKeyboardsPlayOnlyTheirModule();
  testPianoKeyIsMonoOnItself();
  testPianoKeyMonoWithRealSoundFont();
  testSustainPedalCatchesNotesStillReleasing();
  testArpeggiatorRouteClearsSustain();
  testPerModuleControllerFilters();
  testDisableAndPanic();
  testModuleEnabledMaskPreservesTailsAndSustain();
  testMidiInputRouting();
  testAllMidiInputsRouting();
  testConcurrentProducers();
  testTinySoundFontRendering();
  testSoundFontModWheelModes();
  testSameSoundFontRunsIndependentlyAcrossModules();
  testDefaultVolumeEnvelopes();
  testNativeRuntimeSignalPath();
  testNativeRuntimeStereoRecording();
  testNativeRuntimeEffectPadsAndMidiChannel10();
  testMetronomeRestartsWithRecording();
  testNativeRuntimeLiveEffectGain();
  testRuntimeSoundFontUsesConfiguredEnvelope();
  testSoundFontReleaseDuration();
  testModulesMeterUsesEveryOutput();
  testLiteModeSuspendsOrganOnly();
  testPadReleaseLeavesNoGapBeforeTheNextPad();
  testContinuousPadStreaming();
  testNativeRuntimeOrganDrawbars();
  testDryOrganPreservesItsSoundFontVoice();
  testOrganEnvelopeAndPermanentNoSens();
  testLateOrganDrawbarHonorsNoteOff();
  testIndependentPresetTails();
  testCancelledNativePresetLeavesCurrentAudioUntouched();
  testDeferredNativePresetEffectsMatchPreparedTransition();
  testProgressiveBankPlayback();
  testStandbyCoversAllPlayableKeys();
  testPresetSoundFontWarmupIsBoundedAndReused();
  testExternalMidiControllersDoNotOverrideSoundFontParameters();
  testExternalWheelAndSustainWorkWithoutLearn();
  testSharedSoundFontEnvelopeIsolation();
  testIndependentOscillatorVolumes();
  testSynthPreservesLinearVelocityAndGain();
  testSynthNoVelocitySensitivity();
  testSynthPitchIsIndependentOfSampleRate();
  testIndependentOscillatorOctaves();
  testMetronomeRunsOnTheAudioCallback();
  testMutedMetronomeKeepsPhaseWhenUnmuted();
  testVelocityCurveMapping();
  testCutoffProcessing();
  testCutoffVelocityCurve();
  testCutoffFilterTypesAndEnvelope();
  testCutoffMovesWithoutClicks();
  testSynthCutoffMovesWithoutClicks();
  testNoVelocitySensitivity();
  testMonoNoteReturnsToStillHeldKey();
  testMonoLegatoRetunePreservesEnvelope();
  testMonoStolenSoundFontNoteFadesSmoothly();
  testEqualizerProcessing();
  testNativeEqualizerEditsPreserveOtherEffects();
  testNativeReverbEditsPreserveOtherEffects();
  testNativeSoundEffectsEditsPreserveOtherEffects();
  testEqualizerCutSlope();
  testCompressorProcessing();
  testDelayProcessing();
  testReverbProcessing();
  testReverbMixMovesWithoutBoundaryJump();
  testReverbImpulseSelection();
  testReverbDecayShapesTheRealImpulse();
  testShimmerModulation();
  testReverbDecayPublicationDuringAudio();
  testRejectedReverbDecayRestoresCache();
  testTwoStageConvolverMatchesDirectConvolution();
  testReenabledEffectsDoNotReplayOldAudio();
  testEngineReverbAndDelayThroughConfig();
  testClosedOrganDrawbarDoesNotKeepReleasedVoices();
  testOrganCabinetImpulseSelection();
  testBypassedModuleEffectsAreBitTransparent();
  testGainLimiterHoldsCeiling();
  testOrganCabinetDoesNotBoostResonances();
  testOrganFullRegistrationThroughCabinet();
  testRotarySpeakerProcessing();
  testRotaryLeslieAmplitudeModulation();
  testOrganRotaryDirectivity();
  testRotarySurvivesEqualizerActivation();
  testEqualizerControlsTreble();
  testRotaryPitchStaysInTune();
  testAutoFaderRidesTheVolume();
  testRotaryMidiEngineRouting();
  testMonoLegatoKeepsTranceGatePattern();
  std::cout << "Hook Keys engine tests passed\n";
  return EXIT_SUCCESS;
}
