#pragma once

#include "ModuleSynth.hpp"
#include "catsynth/CatSynth.hpp"

namespace hook_keys {

using CatSynth = jaras::audio::CatSynth;
struct CatSynthSettings {
  CatSynth::Patch patch = CatSynth::factory(0);
  float holdMs = CatSynth::factoryHoldMilliseconds(0);
  unsigned options = 0; // CatSynth::oscillatorOff << n, CatSynth::glideAuto
};

class CatSynthModule final : public ModuleSynth {
public:
  explicit CatSynthModule(double rate) noexcept : synth_(rate) {}
  bool setConfig(const CatSynthSettings& config) noexcept {
    if (!std::isfinite(config.holdMs) || !std::all_of(config.patch.begin(), config.patch.end(),
        [](float value) { return std::isfinite(value); })) return false;
    synth_.configure(config.patch, config.holdMs * .001f, config.options);
    return true;
  }
  void beginBlock() noexcept override { synth_.beginBlock(); }
  void noteOn(std::uint8_t key, std::uint8_t velocity) noexcept override {
    synth_.midi(0x90, key, velocity);
  }
  void noteOff(std::uint8_t key) noexcept override { synth_.midi(0x80, key, 0); }
  void stealNote(std::uint8_t key) noexcept override { synth_.stealKey(key); }
  void controlChange(std::uint8_t cc, std::uint8_t value) noexcept override {
    synth_.midi(0xb0, cc, value);
  }
  void pitchBend(std::uint16_t value) noexcept override {
    synth_.midi(0xe0, value & 127, (value >> 7) & 127);
  }
  void allNotesOff() noexcept override { synth_.midi(0xb0, 120, 0); }
  bool hasActiveVoices() const noexcept override { return synth_.hasActiveVoices(); }
  bool canSkipRenderingWhenIdle() const noexcept override { return true; }
  void renderAdd(float* left, float* right, std::size_t frames, float gain) noexcept override {
    synth_.render(left, right, static_cast<unsigned>(frames), gain);
  }
private:
  CatSynth synth_;
};

} // namespace hook_keys
