#include "hook_keys/OrganModule.hpp"

#include "hook_keys/EngineTypes.hpp"

#include <algorithm>
#include <cmath>

namespace hook_keys {

OrganModule::OrganModule(double sampleRate, std::size_t maximumBlockFrames)
    : voiceScratchLeft_(maximumBlockFrames, 0.0f),
      voiceScratchRight_(maximumBlockFrames, 0.0f) {
  drawbarSmoothing_ = 1.0f - std::exp(-1.0f / (static_cast<float>(sampleRate) * 0.03f));
  for (auto& manual : voices_) {
    for (auto& voice : manual) {
      voice = std::make_unique<TinySoundFontModule>(sampleRate, maximumBlockFrames);
      // O estado neutro do Organ precisa reproduzir o SF2 sem reescrever o seu
      // ataque, sustain ou release. A envoltoria do app so entra quando o
      // usuario realmente altera algum desses controles.
      voice->useEmbeddedVolumeEnvelope();
      voice->setNoVelocitySensitivity(true);
      CutoffConfig cutoff;
      cutoff.enabled = false;
      voice->setCutoffConfig(cutoff);
    }
  }
  for (auto& manual : drawbarGain_) for (auto& gain : manual) gain.store(0.0f, std::memory_order_relaxed);
  for (auto& input : manualInput_) input.store(kModuleInput, std::memory_order_relaxed);
}

bool OrganModule::loadVoice(std::size_t drawbarIndex, const char* utf8Path) noexcept {
  if (drawbarIndex >= kDrawbarCount) return false;
  auto& upper = *voices_[kUpperManual][drawbarIndex];
  if (!upper.loadFromFile(utf8Path)) return false;
  // O Lower toca as mesmas amostras do Upper; só as vozes são dele.
  (void)voices_[kLowerManual][drawbarIndex]->copySoundFontFrom(upper);
  return true;
}

std::shared_ptr<ProgressiveSamples> OrganModule::playBankVoice(
    std::size_t index, TinySoundFontModule& source) noexcept {
  auto& upper = *voices_[kUpperManual][index];
  auto pages = upper.playBankSource(source);
  if (pages) (void)voices_[kLowerManual][index]->copySoundFontFrom(upper);
  return pages;
}

void OrganModule::unloadBankVoices() noexcept {
  forEachVoice([](TinySoundFontModule& voice) { voice.unload(); });
}

void OrganModule::collectRetired() noexcept {
  forEachVoice([](TinySoundFontModule& voice) { voice.collectRetiredSoundFonts(); });
}

void OrganModule::setManualDrawbarPosition(
    std::size_t manual, std::size_t drawbarIndex, std::uint8_t position) noexcept {
  if (manual >= kManualCount || drawbarIndex >= kDrawbarCount) return;
  const auto clamped = std::min<std::uint8_t>(position, kDrawbarMax);
  drawbarGain_[manual][drawbarIndex].store(
      static_cast<float>(clamped) / static_cast<float>(kDrawbarMax), std::memory_order_release);
}

void OrganModule::setManualInputs(std::uint8_t upperInput, std::uint8_t lowerInput) noexcept {
  const bool changed = manualInput_[kUpperManual].exchange(upperInput, std::memory_order_acq_rel) != upperInput;
  const bool lowerChanged = manualInput_[kLowerManual].exchange(lowerInput, std::memory_order_acq_rel) != lowerInput;
  if (changed || lowerChanged) manualInputsChanged_.store(true, std::memory_order_release);
}

std::uint8_t OrganModule::manualsForInput(std::uint8_t inputSlot, std::uint8_t moduleInputSlot) const noexcept {
  const auto inputOf = [&](std::size_t manual) {
    const auto slot = manualInput_[manual].load(std::memory_order_acquire);
    return slot == kModuleInput ? moduleInputSlot : slot;
  };
  if (screenInputModule(inputSlot) == static_cast<int>(kOrganModule)) {
    // Manual tocado na tela do B3: soa o próprio e, como no teclado físico, o outro quando os dois
    // estão no mesmo dispositivo (de fábrica o Lower acompanha o Upper).
    const auto touched = inputSlot == kOrganLowerScreenInput ? kLowerManual : kUpperManual;
    const auto other = touched == kLowerManual ? kUpperManual : kLowerManual;
    const auto otherInput = inputOf(other);
    return otherInput == inputOf(touched) || otherInput == kAllMidiInputs
        ? kBothManuals : static_cast<std::uint8_t>(1u << touched);
  }
  std::uint8_t manuals = 0;
  for (std::size_t manual = 0; manual < kManualCount; ++manual) {
    const auto slot = inputOf(manual);
    if (slot == kAllMidiInputs || inputSlot == kKeyboardBroadcastInput || slot == inputSlot) {
      manuals = static_cast<std::uint8_t>(manuals | (1u << manual));
    }
  }
  return manuals;
}

void OrganModule::setModulationMode(std::uint8_t mode, float rateHz, float intensity) noexcept {
  forEachVoice([&](TinySoundFontModule& voice) { voice.setModulationMode(mode, rateHz, intensity); });
}

void OrganModule::releaseHeldKeys() noexcept {
  for (std::size_t manual = 0; manual < kManualCount; ++manual) {
    for (std::size_t key = 0; key < heldKeys_[manual].size(); ++key) {
      if (!heldKeys_[manual][key]) continue;
      heldKeys_[manual][key] = false;
      for (auto& voice : voices_[manual]) voice->noteOff(static_cast<std::uint8_t>(key));
    }
  }
}

void OrganModule::beginBlock() noexcept {
  if (suspended()) {
    for (auto& manual : heldKeys_) manual.fill(false);
    forEachVoice([](TinySoundFontModule& voice) {
      voice.discardAudioSoundFont();
      voice.beginBlock();
    });
    sounding_.store(false, std::memory_order_release);
    return;
  }
  if (manualInputsChanged_.exchange(false, std::memory_order_acq_rel)) releaseHeldKeys();
  for (std::size_t manual = 0; manual < kManualCount; ++manual) {
    for (auto& voice : voices_[manual]) {
      const bool wasReady = voice->hasActiveSoundFont();
      voice->beginBlock();
      if (!wasReady && voice->hasActiveSoundFont()) {
        for (std::size_t key = 0; key < heldKeys_[manual].size(); ++key) {
          if (heldKeys_[manual][key]) voice->noteOn(static_cast<std::uint8_t>(key), 127);
        }
      }
    }
  }
}

void OrganModule::noteOn(std::uint8_t note, std::uint8_t velocity) noexcept {
  noteOnWithFilterVelocity(note, velocity, 127);
}

void OrganModule::noteOnWithFilterVelocity(
    std::uint8_t note, std::uint8_t velocity, std::uint8_t) noexcept {
  static_cast<void>(velocity);
  const auto manuals = takeNoteManuals();
  if (suspended() || note >= 128) return;
  settleDrawbarsBeforeFirstNote();
  for (std::size_t manual = 0; manual < kManualCount; ++manual) {
    if ((manuals & (1u << manual)) == 0) continue;
    heldKeys_[manual][note] = true;
    for (auto& voice : voices_[manual]) voice->noteOnWithFilterVelocity(note, 127, 127);
  }
}

void OrganModule::settleDrawbarsBeforeFirstNote() noexcept {
  for (const auto& manual : voices_) {
    for (const auto& voice : manual) {
      if (voice->hasActiveVoices()) return;
    }
  }
  // Em silencio nao existe sinal para fazer de-click. Comecar a primeira nota
  // numa rampa de 30 ms mudava o ataque original do sample sem o usuario ter
  // ligado efeito nenhum.
  for (std::size_t manual = 0; manual < kManualCount; ++manual) {
    for (std::size_t index = 0; index < kDrawbarCount; ++index) {
      currentDrawbarGain_[manual][index] = drawbarGain_[manual][index].load(std::memory_order_acquire);
    }
  }
}

void OrganModule::setCutoffConfig(CutoffConfig) noexcept {
  CutoffConfig bypass;
  bypass.enabled = false;
  forEachVoice([&](TinySoundFontModule& voice) { voice.setCutoffConfig(bypass); });
}

void OrganModule::setNoVelocitySensitivity(bool) noexcept {
  forEachVoice([](TinySoundFontModule& voice) { voice.setNoVelocitySensitivity(true); });
}

void OrganModule::setVolumeEnvelope(
    float attackMs, float holdMs, float decayMs, float releaseMs, float sustainDb) noexcept {
  forEachVoice([&](TinySoundFontModule& voice) {
    voice.setVolumeEnvelope(attackMs, holdMs, decayMs, releaseMs, sustainDb);
  });
}

void OrganModule::useEmbeddedVolumeEnvelope() noexcept {
  forEachVoice([](TinySoundFontModule& voice) { voice.useEmbeddedVolumeEnvelope(); });
}

void OrganModule::setVoiceMode(bool mono, bool legato) noexcept {
  forEachVoice([&](TinySoundFontModule& voice) { voice.setVoiceMode(mono, legato); });
}

void OrganModule::setGlideBehavior(GlideBehavior) noexcept {
  forEachVoice([](TinySoundFontModule& voice) { voice.setGlideBehavior({}); });
}

void OrganModule::noteOff(std::uint8_t note) noexcept {
  const auto manuals = takeNoteManuals();
  if (note >= 128) return;
  for (std::size_t manual = 0; manual < kManualCount; ++manual) {
    if ((manuals & (1u << manual)) == 0) continue;
    heldKeys_[manual][note] = false;
    for (auto& voice : voices_[manual]) voice->noteOff(note);
  }
}

void OrganModule::stealNote(std::uint8_t note) noexcept {
  const auto manuals = takeNoteManuals();
  if (note >= 128) return;
  for (std::size_t manual = 0; manual < kManualCount; ++manual) {
    if ((manuals & (1u << manual)) == 0) continue;
    heldKeys_[manual][note] = false;
    for (auto& voice : voices_[manual]) voice->stealNote(note);
  }
}

std::uint8_t OrganModule::soundingManuals(std::uint8_t note) const noexcept {
  std::uint8_t manuals = 0;
  for (std::size_t manual = 0; manual < kManualCount; ++manual) {
    for (const auto& voice : voices_[manual]) {
      if (!voice->isNoteSounding(note)) continue;
      manuals = static_cast<std::uint8_t>(manuals | (1u << manual));
      break;
    }
  }
  return manuals;
}

void OrganModule::reholdNote(std::uint8_t note) noexcept {
  const auto manuals = takeNoteManuals();
  if (note >= 128) return;
  for (std::size_t manual = 0; manual < kManualCount; ++manual) {
    if ((manuals & (1u << manual)) == 0) continue;
    heldKeys_[manual][note] = true;
    for (auto& voice : voices_[manual]) voice->reholdNote(note);
  }
}

void OrganModule::controlChange(std::uint8_t controller, std::uint8_t value) noexcept {
  if (controller == 120 || controller == 123) for (auto& manual : heldKeys_) manual.fill(false);
  forEachVoice([&](TinySoundFontModule& voice) { voice.controlChange(controller, value); });
}

void OrganModule::pitchBend(std::uint16_t value) noexcept {
  forEachVoice([&](TinySoundFontModule& voice) { voice.pitchBend(value); });
}

void OrganModule::allNotesOff() noexcept {
  for (auto& manual : heldKeys_) manual.fill(false);
  nextManuals_ = kBothManuals;
  forEachVoice([](TinySoundFontModule& voice) { voice.allNotesOff(); });
}

bool OrganModule::hasActiveVoices() const noexcept {
  bool active = false;
  if (!suspended()) {
    for (const auto& manual : voices_) {
      for (const auto& voice : manual) {
        if (voice->hasActiveVoices()) { active = true; break; }
      }
      if (active) break;
    }
  }
  sounding_.store(active, std::memory_order_release);
  return active;
}

bool OrganModule::isVoicePoolNearlyFull() const noexcept {
  for (const auto& manual : voices_) {
    for (const auto& voice : manual) if (voice->isVoicePoolNearlyFull()) return true;
  }
  return false;
}

void OrganModule::renderAdd(float* left, float* right, std::size_t frames, float gainLinear) noexcept {
  if (suspended()) return;
  gainLinear *= kDrawbarTrim;
  for (std::size_t manual = 0; manual < kManualCount; ++manual) {
    for (std::size_t index = 0; index < kDrawbarCount; ++index) {
      const auto target = drawbarGain_[manual][index].load(std::memory_order_acquire);
      auto& current = currentDrawbarGain_[manual][index];
      auto& voice = *voices_[manual][index];
      if (target <= 0.0f && current <= 0.00001f) {
        current = 0.0f;
        // Fechado, o drawbar não é renderizado e suas vozes não andam. As já
        // soltas terminariam nunca: o Organ não ficava ocioso (gabinete e
        // Rotary rodando no silêncio) e a nota antiga voltava ao abrir o drawbar.
        // As teclas presas continuam, para o drawbar entrar nelas ao ser aberto.
        voice.killReleasedVoices();
        continue;
      }
      std::fill_n(voiceScratchLeft_.data(), frames, 0.0f);
      std::fill_n(voiceScratchRight_.data(), frames, 0.0f);
      voice.renderAdd(voiceScratchLeft_.data(), voiceScratchRight_.data(), frames, 1.0f);
      for (std::size_t frame = 0; frame < frames; ++frame) {
        current += (target - current) * drawbarSmoothing_;
        const auto gain = gainLinear * current;
        left[frame] += voiceScratchLeft_[frame] * gain;
        right[frame] += voiceScratchRight_[frame] * gain;
      }
    }
  }
}

} // namespace hook_keys
