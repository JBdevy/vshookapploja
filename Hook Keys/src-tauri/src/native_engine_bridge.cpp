#include "desktop_track_decoder.hpp"
#include "hook_keys/CatSynthModule.hpp"
#include "hook_keys/NativeEngineRuntime.hpp"
#include "hook_keys/VoiceCaptureFeed.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <new>
#include <string>
#include <vector>

#include <lame.h>

namespace {
hook_keys::NativeEngineRuntime* runtime(void* handle) noexcept {
  return static_cast<hook_keys::NativeEngineRuntime*>(handle);
}

std::mutex& drummerControlMutex() {
  static std::mutex mutex;
  return mutex;
}

hook_keys::DrummerBus* drummerBus(void* handle, int moduleIndex) noexcept {
  if (!handle || moduleIndex < 0 || moduleIndex >= static_cast<int>(hook_keys::kModuleCount)) return nullptr;
  return runtime(handle)->drummer(static_cast<std::size_t>(moduleIndex));
}
}

extern "C" {

void* hk_runtime_create(double sampleRate, std::size_t maximumBlockFrames) noexcept {
  try { return new hook_keys::NativeEngineRuntime(sampleRate, maximumBlockFrames); }
  catch (...) { return nullptr; }
}

void hk_runtime_destroy(void* handle) noexcept { delete runtime(handle); }

int hk_runtime_begin_preset_transition(void* handle) noexcept {
  return handle && runtime(handle)->beginPresetTransition() ? 1 : 0;
}

int hk_runtime_commit_preset_transition(void* handle) noexcept {
  return handle && runtime(handle)->commitPresetTransition() ? 1 : 0;
}

void hk_runtime_set_compatibility_mode(void* handle, int enabled) noexcept {
  if (handle) runtime(handle)->setCompatibilityMode(enabled != 0);
}

void hk_runtime_set_seamless_preset_switching(
    void* handle, int enabled, std::size_t cacheBudgetBytes) noexcept {
  if (handle) runtime(handle)->setSeamlessPresetSwitching(enabled != 0, cacheBudgetBytes);
}

void hk_runtime_set_midi_input_enabled(void* handle, int enabled) noexcept {
  if (handle) runtime(handle)->setMidiInputEnabled(enabled != 0);
}

int hk_runtime_set_trance_gate(void* handle, std::size_t moduleIndex, int enabled, int steps,
    int length, float beatMultiplier, float measureBeats, float gate, float depth, float attackMs, float releaseMs, float swing) noexcept {
  if (!handle || moduleIndex >= hook_keys::kModuleCount) return 0;
  hook_keys::ModuleEffectsConfig::TranceGateConfig config;
  config.enabled = enabled != 0;
  config.steps = static_cast<std::uint16_t>(steps);
  config.length = static_cast<std::uint8_t>(std::clamp(length, 1, 16));
  config.beatMultiplier = beatMultiplier;
  config.measureBeats = measureBeats;
  config.gate = gate;
  config.depth = depth;
  config.attackMs = attackMs;
  config.releaseMs = releaseMs;
  config.swing = swing;
  return runtime(handle)->setTranceGate(moduleIndex, config) ? 1 : 0;
}

int hk_runtime_load_soundfont(void* handle, std::size_t moduleIndex, const char* path) noexcept {
  return handle && path && runtime(handle)->loadSoundFont(moduleIndex, path) ? 1 : 0;
}

int hk_runtime_load_organ_voice(
    void* handle, std::size_t drawbarIndex, const char* path) noexcept {
  return handle && path && runtime(handle)->loadOrganVoice(drawbarIndex, path) ? 1 : 0;
}

int hk_runtime_load_pad_bank(void* handle, std::size_t bankIndex, const char* path) noexcept {
  return handle && runtime(handle)->loadPadBank(bankIndex, path) ? 1 : 0;
}

int hk_runtime_set_pad_note(
    void* handle, std::size_t bankIndex, int note, int enabled, int velocity) noexcept {
  if (!handle) return 0;
  return runtime(handle)->setPadNote(bankIndex,
      static_cast<std::uint8_t>(std::clamp(note, 0, 127)), enabled != 0,
      static_cast<std::uint8_t>(std::clamp(velocity, 1, 127))) ? 1 : 0;
}

void hk_runtime_set_pad_output(
    void* handle, float db, int enabled, int channelStart, int channelCount,
    float lowCutHz, float highCutHz) noexcept {
  if (!handle) return;
  runtime(handle)->setPadOutput(db, enabled != 0,
      static_cast<std::uint8_t>(std::clamp(channelStart, 0, 31)), channelCount == 1 ? 1 : 2,
      lowCutHz, highCutHz);
}

void hk_runtime_set_organ_drawbar(
    void* handle, std::size_t drawbarIndex, int position) noexcept {
  if (handle) {
    runtime(handle)->setOrganDrawbarPosition(
        drawbarIndex, static_cast<std::uint8_t>(std::clamp(position, 0, 8)));
  }
}

// Bronze B3: drawbars de cada manual (0 Upper, 1 Lower) e o dispositivo de cada um (Map Keyboard):
// -2 = a entrada do módulo, -1 = todos os dispositivos, 0..2 = MIDI 1 a 3.
void hk_runtime_set_organ_manual_drawbar(
    void* handle, std::size_t manual, std::size_t drawbarIndex, int position) noexcept {
  if (handle) {
    runtime(handle)->setOrganManualDrawbarPosition(
        manual, drawbarIndex, static_cast<std::uint8_t>(std::clamp(position, 0, 8)));
  }
}

static std::uint8_t organManualInputSlot(int value) noexcept {
  if (value == -1) return hook_keys::kAllMidiInputs;
  if (value >= 0 && value <= 2) return static_cast<std::uint8_t>(value);
  return hook_keys::OrganModule::kModuleInput;
}

void hk_runtime_set_organ_manual_inputs(void* handle, int upper, int lower) noexcept {
  if (handle) runtime(handle)->setOrganManualInputs(organManualInputSlot(upper), organManualInputSlot(lower));
}

int hk_runtime_clone_soundfont(
    void* handle, std::size_t sourceModuleIndex, std::size_t targetModuleIndex) noexcept {
  return handle && runtime(handle)->cloneSoundFont(sourceModuleIndex, targetModuleIndex) ? 1 : 0;
}

void hk_runtime_unload_soundfont(void* handle, std::size_t moduleIndex) noexcept {
  if (handle) runtime(handle)->unloadSoundFont(moduleIndex);
}

int hk_runtime_send_midi(void* handle, std::uint8_t inputSlot, std::uint8_t status,
                         std::uint8_t data1, std::uint8_t data2) noexcept {
  return handle && runtime(handle)->sendMidi(inputSlot, status, data1, data2) ? 1 : 0;
}

int hk_runtime_configure_module(
    void* handle, std::size_t moduleIndex, int enabled, int inputSlot, int lowNote,
    int highNote, int octave, int sustain, int modulation, float volumeDb,
    int gmDrumHiHatChoke, int drumZeroReleaseMask0, int drumZeroReleaseMask1,
    int drumZeroReleaseMask2, int drumZeroReleaseMask3,
    int polyphony, int velocityCurve0, int velocityCurve1, int velocityCurve2,
    int velocityCurve3, int velocityCurve4, int noVelocitySensitivity, int mono, int legato,
    int outputChannelStart, int outputChannelCount, int outputDualMono, int pitchBend) noexcept {
  if (!handle || moduleIndex >= hook_keys::kModuleCount) return 0;
  hook_keys::ModuleConfig config;
  config.enabled = enabled != 0;
  config.midiInputSlot = inputSlot >= 0 &&
      inputSlot < static_cast<int>(hook_keys::kRoutableMidiInputCount)
          ? static_cast<std::uint8_t>(inputSlot) : hook_keys::kAllMidiInputs;
  config.lowNote = static_cast<std::uint8_t>(std::clamp(lowNote, 0, 127));
  config.highNote = static_cast<std::uint8_t>(std::clamp(highNote, 0, 127));
  config.octaveShift = static_cast<std::int8_t>(std::clamp(octave, -3, 3));
  config.sustainInputEnabled = sustain != 0;
  config.modulationInputEnabled = modulation != 0;
  // BEND do módulo (segurar o MOD): desligado, o módulo ignora a roda de pitch.
  config.pitchBendInputEnabled = pitchBend != 0;
  config.gmDrumHiHatChoke = gmDrumHiHatChoke != 0;
  config.drumZeroReleaseNoteMasks = {
      static_cast<std::uint32_t>(drumZeroReleaseMask0),
      static_cast<std::uint32_t>(drumZeroReleaseMask1),
      static_cast<std::uint32_t>(drumZeroReleaseMask2),
      static_cast<std::uint32_t>(drumZeroReleaseMask3)};
  config.gainLinear = volumeDb <= -90.0f ? 0.0f : std::pow(10.0f, volumeDb / 20.0f);
  config.polyphony = static_cast<std::uint16_t>(std::clamp(polyphony, 1, 128));
  config.velocityCurve = {
      static_cast<std::uint8_t>(std::clamp(velocityCurve0, 0, 127)),
      static_cast<std::uint8_t>(std::clamp(velocityCurve1, 0, 127)),
      static_cast<std::uint8_t>(std::clamp(velocityCurve2, 0, 127)),
      static_cast<std::uint8_t>(std::clamp(velocityCurve3, 0, 127)),
      static_cast<std::uint8_t>(std::clamp(velocityCurve4, 0, 127))};
  config.noVelocitySensitivity = noVelocitySensitivity != 0;
  config.mono = mono != 0;
  config.legato = legato != 0;
  config.outputChannelStart = static_cast<std::uint8_t>(std::clamp(outputChannelStart, 0, 31));
  config.outputChannelCount = outputChannelCount == 1 ? 1 : 2;
  config.outputDualMono = outputDualMono != 0;
  return runtime(handle)->setModuleConfig(moduleIndex, config) ? 1 : 0;
}

int hk_runtime_set_module_gain(
    void* handle, std::size_t moduleIndex, float db) noexcept {
  return handle && runtime(handle)->setModuleGainDb(moduleIndex, db) ? 1 : 0;
}

int hk_runtime_configure_velocity_limits(
    void* handle, std::size_t moduleIndex, int ignoreAbove, int ceiling,
    int oscillator1Limit, int oscillator2Limit, int oscillator3Limit, int ignoreBelow) noexcept {
  return handle && runtime(handle)->setVelocityLimits(moduleIndex,
      static_cast<std::uint8_t>(std::clamp(ignoreAbove, 0, 127)), static_cast<std::uint8_t>(std::clamp(ceiling, 0, 127)),
      static_cast<std::uint8_t>(std::clamp(oscillator1Limit, 0, 127)), static_cast<std::uint8_t>(std::clamp(oscillator2Limit, 0, 127)),
      static_cast<std::uint8_t>(std::clamp(oscillator3Limit, 0, 127)),
      static_cast<std::uint8_t>(std::clamp(ignoreBelow, 0, 127))) ? 1 : 0;
}

int hk_runtime_configure_glide(
    void* handle, std::size_t moduleIndex, int portamento, int velocityGateEnabled,
    int velocityGateInverted, int velocityThreshold) noexcept {
  if (!handle) return 0;
  hook_keys::GlideBehavior behavior;
  behavior.portamento = portamento != 0;
  behavior.velocityGateEnabled = velocityGateEnabled != 0;
  behavior.velocityGateInverted = velocityGateInverted != 0;
  behavior.velocityThreshold = static_cast<std::uint8_t>(std::clamp(velocityThreshold, 0, 127));
  return runtime(handle)->setGlideBehavior(moduleIndex, behavior) ? 1 : 0;
}

// mode: 0 User, 1 LFO de pitch, 2 Tremolo.
int hk_runtime_configure_module_modulation(
    void* handle, std::size_t moduleIndex, int mode, float rateHz, float intensity) noexcept {
  return handle && runtime(handle)->setModuleModulationMode(
      moduleIndex, static_cast<std::uint8_t>(std::clamp(mode, 0, 4)), rateHz, intensity) ? 1 : 0;
}

int hk_runtime_configure_effects(
    void* handle, std::size_t moduleIndex, float cutoffHz, const int* cutoffVelocity,
    int cutoffFilterType, int cutoffEnvelopeEnabled, float cutoffEnvelopeAttackMs,
    float cutoffEnvelopeDecayMs, float cutoffEnvelopeSustain, float cutoffEnvelopeReleaseMs,
    float cutoffEnvelopeDepthOctaves,
    const int* eqTypes,
    const float* eqFrequencies, const float* eqGains, const float* eqQualities,
    const int* eqCutStages, float compressorThresholdDb, float compressorRatio,
    float compressorAttackMs, float compressorReleaseMs, float compressorGainDb,
    float compressorMix, int delaySync, float delayMs, float delayBeatMultiplier,
    float delayFeedback, float delayMix, float reverbDecay, float reverbDampen,
    float reverbMod, float reverbLowCut, float reverbSize, float reverbMix, int reverbImpulse,
    int rotaryEnabled, int rotarySpeed,
    float rotarySlowHz, float rotaryFastHz, float rotaryRampSeconds,
    float rotaryDepth, float rotaryMix, int rotaryModulationEnabled,
    int rotaryCabinetEnabled,
    int chorusEnabled, float chorusRateHz, float chorusDepth, float chorusMix,
    int loFiEnabled, float loFiBitDepth, float loFiSampleRateHz, float loFiMix,
    int loFiVinylEnabled, float loFiNoise,
    int autoFaderEnabled, float autoFaderBeats, float autoFaderDepthDb,
    float inputGainDb) noexcept {
  if (!handle || moduleIndex >= hook_keys::kModuleCount || !cutoffVelocity || !eqTypes || !eqFrequencies ||
      !eqGains || !eqQualities || !eqCutStages) return 0;
  hook_keys::ModuleEffectsConfig effects;
  effects.cutoff.enabled = true;
  effects.cutoff.frequencyHz = cutoffHz;
  effects.cutoff.type = static_cast<hook_keys::FilterKind>(std::clamp(cutoffFilterType, 0, 3));
  effects.cutoff.envelope.enabled = cutoffEnvelopeEnabled != 0;
  effects.cutoff.envelope.attackMs = cutoffEnvelopeAttackMs;
  effects.cutoff.envelope.decayMs = cutoffEnvelopeDecayMs;
  effects.cutoff.envelope.sustain = cutoffEnvelopeSustain;
  effects.cutoff.envelope.releaseMs = cutoffEnvelopeReleaseMs;
  effects.cutoff.envelope.depthOctaves = cutoffEnvelopeDepthOctaves;
  for (std::size_t index = 0; index < effects.cutoff.velocityCurve.size(); ++index) {
    effects.cutoff.velocityCurve[index] = static_cast<std::uint8_t>(std::clamp(cutoffVelocity[index], 0, 127));
  }
  effects.equalizer.enabled = false;
  for (std::size_t index = 0; index < effects.equalizer.bands.size(); ++index) {
    auto& band = effects.equalizer.bands[index];
    band.enabled = true;
    band.type = static_cast<hook_keys::EqBandType>(std::clamp(eqTypes[index], 0, 4));
    band.frequencyHz = eqFrequencies[index];
    band.gainDb = eqGains[index];
    band.quality = eqQualities[index];
    band.cutStages = static_cast<std::uint8_t>(std::clamp(eqCutStages[index], 1, 8));
    const auto cut = band.type == hook_keys::EqBandType::lowCut ||
        band.type == hook_keys::EqBandType::highCut;
    effects.equalizer.enabled = effects.equalizer.enabled || cut || std::abs(band.gainDb) > 0.0001f;
  }
  effects.compressor = {compressorMix > 0.0001f, compressorThresholdDb, compressorRatio, compressorAttackMs,
                        compressorReleaseMs, compressorGainDb, compressorMix};
  effects.delay = {delayMix > 0.0001f, delaySync != 0, delayMs, delayBeatMultiplier, delayFeedback, delayMix};
  // 0 Room 1 … 4 Shimmer: o Shimmer também chega ao motor.
  effects.reverb = {reverbMix > 0.0001f,
                    static_cast<std::uint8_t>(std::clamp(reverbImpulse, 0,
                        hook_keys::ReverbConfig::kImpulseCount - 1)),
                    reverbDecay, reverbDampen, reverbSize, reverbMix, reverbMod};
  effects.reverb.lowCutHz = std::isfinite(reverbLowCut) ? std::max(20.0f, reverbLowCut) : 20.0f;
  // Web Decay is the retained fraction of the selected convolution impulse.
  effects.reverb.tail = std::isfinite(reverbDecay) ? std::clamp(reverbDecay, 0.1f, 1.0f) : 1.0f;
  effects.rotary = {rotaryEnabled != 0, static_cast<std::uint8_t>(std::clamp(rotarySpeed, 0, 2)),
                    rotarySlowHz, rotaryFastHz, rotaryRampSeconds, rotaryDepth, rotaryMix,
                    rotaryModulationEnabled != 0};
  effects.rotary.cabinetEnabled = moduleIndex == 6 && rotaryCabinetEnabled != 0;
  effects.chorus = {chorusEnabled != 0, chorusRateHz, chorusDepth, chorusMix};
  // ABI legado: BitDepth transporta Amount (semitons), SampleRate transporta Rate (Hz).
  (void)loFiMix;
  effects.loFi = {loFiEnabled != 0, loFiSampleRateHz, loFiBitDepth,
                  loFiVinylEnabled != 0, loFiNoise};
  effects.autoFader = {autoFaderEnabled != 0, autoFaderBeats, autoFaderDepthDb};
  effects.inputGainDb = inputGainDb;
  return runtime(handle)->setModuleEffects(moduleIndex, effects) ? 1 : 0;
}

int hk_runtime_configure_envelope(void* handle, std::size_t moduleIndex, float attackMs,
                                  float holdMs, float decayMs, float releaseMs, float glideMs,
                                  float sustainDb) noexcept {
  return handle && runtime(handle)->setModuleEnvelope(
      moduleIndex, attackMs, holdMs, decayMs, releaseMs, glideMs, sustainDb) ? 1 : 0;
}

// Bronze Synth (CatSynth): 34 valores de patch, o Hold em ms e as opções (osciladores desligados, glide).
int hk_runtime_configure_synth(void* handle, const float* patch, std::size_t patchLength, float holdMs,
                               int options) noexcept {
  if (!handle || patch == nullptr) return 0;
  hook_keys::CatSynthSettings config;
  if (patchLength != config.patch.size()) return 0;
  std::copy_n(patch, patchLength, config.patch.begin());
  config.holdMs = holdMs;
  config.options = static_cast<unsigned>(options) & 15u;
  return runtime(handle)->setSynthConfig(config) ? 1 : 0;
}

// Vocoder: `values` = voz, formant, attack, release, consoantes, mix, gate, ensemble (como no Android).
int hk_runtime_set_vocoder(void* handle, std::size_t moduleIndex, int bands, int carrier, const float* patch,
                           std::size_t patchLength, float holdMs, int options, const float* values) noexcept {
  if (!handle || values == nullptr || moduleIndex >= hook_keys::kModuleCount) return 0;
  hook_keys::VocoderSettings settings;
  settings.bands = static_cast<std::uint8_t>(bands <= 16 ? 16 : 32);
  settings.carrier = static_cast<std::uint8_t>(
      std::clamp(carrier, 0, static_cast<int>(hook_keys::VocoderSettings::carrierCount) - 1));
  if (patch != nullptr && patchLength == settings.synthPatch.patch.size()) {
    std::copy_n(patch, patchLength, settings.synthPatch.patch.begin());
    settings.synthPatch.holdMs = holdMs;
    settings.synthPatch.options = static_cast<unsigned>(options) & 15u;
  }
  settings.voiceGainDb = values[0];
  settings.formant = values[1];
  settings.attackMs = values[2];
  settings.releaseMs = values[3];
  settings.consonants = values[4];
  settings.mix = values[5];
  settings.gateDb = values[6];
  settings.ensemble = values[7];
  return runtime(handle)->setVocoder(moduleIndex, settings) ? 1 : 0;
}

void hk_runtime_remove_vocoder(void* handle, std::size_t moduleIndex) noexcept {
  if (handle && moduleIndex < hook_keys::kModuleCount) runtime(handle)->removeVocoder(moduleIndex);
}

// Voz, Gate aberto (1/0) e as bandas em `output` (34 valores). Devolve quantos foram escritos; 0 sem Vocoder.
std::size_t hk_runtime_vocoder_levels(void* handle, std::size_t moduleIndex, float* output) noexcept {
  if (!handle || output == nullptr || moduleIndex >= hook_keys::kModuleCount) return 0;
  static_assert(hook_keys::VocoderModule::kMaximumBands == 32);
  float voice = 0.0f;
  bool open = false;
  const auto used = runtime(handle)->consumeVocoderLevels(
      moduleIndex, output + 2, hook_keys::VocoderModule::kMaximumBands, voice, open);
  if (used == 0) return 0;
  output[0] = voice;
  output[1] = open ? 1.0f : 0.0f;
  return used + 2;
}

// Entrada de voz do Vocoder: do bloco da captura (voice.rs) até o motor, com o isolador no meio.
void* hk_voice_feed_create() noexcept { return new (std::nothrow) hook_keys::VoiceCaptureFeed(); }

void hk_voice_feed_destroy(void* feed) noexcept { delete static_cast<hook_keys::VoiceCaptureFeed*>(feed); }

int hk_voice_feed_open(void* feed, void* handle, double captureRate, unsigned capturePeriod,
                       double renderRate, unsigned renderPeriod) noexcept {
  return feed && handle && static_cast<hook_keys::VoiceCaptureFeed*>(feed)->open(
      runtime(handle)->voiceInput(), captureRate, capturePeriod, renderRate, renderPeriod) ? 1 : 0;
}

void hk_voice_feed_close(void* feed) noexcept {
  if (feed) static_cast<hook_keys::VoiceCaptureFeed*>(feed)->close();
}

void hk_voice_feed_set_channel(void* feed, int channel) noexcept {
  if (feed) static_cast<hook_keys::VoiceCaptureFeed*>(feed)->setChannel(channel);
}

void hk_voice_feed_set_isolation(void* feed, int enabled) noexcept {
  if (feed) static_cast<hook_keys::VoiceCaptureFeed*>(feed)->setIsolation(enabled != 0);
}

void hk_voice_feed_deliver(void* feed, const float* interleaved, std::size_t frames, unsigned channels) noexcept {
  if (feed && interleaved) static_cast<hook_keys::VoiceCaptureFeed*>(feed)->deliver(interleaved, frames, channels);
}

// Afinação, transposição e Low Cut de cada módulo (mesma conta do iOS e do Android).
int hk_runtime_configure_module_pitch(void* handle, std::size_t moduleIndex, float tuning, int transpose,
                                      float lowCutHz) noexcept {
  return handle && runtime(handle)->setModulePitch(moduleIndex, tuning, transpose, lowCutHz) ? 1 : 0;
}

// Amp: % do amplificador (0..100) e as 5 alturas da curva dele (0..127).
int hk_runtime_configure_module_amp(void* handle, std::size_t moduleIndex, float depthPercent,
                                    const int* curve) noexcept {
  if (!handle || curve == nullptr) return 0;
  std::array<std::uint8_t, 5> points{};
  for (std::size_t index = 0; index < points.size(); ++index) {
    points[index] = static_cast<std::uint8_t>(std::clamp(curve[index], 0, 127));
  }
  return runtime(handle)->setModuleAmp(moduleIndex, std::clamp(depthPercent, 0.0f, 100.0f) / 100.0f, points) ? 1 : 0;
}

// Pontos livres: as 5 posições de entrada da curva de velocity e as 5 da curva do Amp (0..127).
int hk_runtime_configure_module_velocity_inputs(void* handle, std::size_t moduleIndex, const int* velocity,
                                                const int* amp) noexcept {
  if (!handle || velocity == nullptr || amp == nullptr) return 0;
  std::array<std::uint8_t, 5> velocityInputs{}, ampInputs{};
  for (std::size_t index = 0; index < 5; ++index) {
    velocityInputs[index] = static_cast<std::uint8_t>(std::clamp(velocity[index], 0, 127));
    ampInputs[index] = static_cast<std::uint8_t>(std::clamp(amp[index], 0, 127));
  }
  return runtime(handle)->setModuleVelocityInputs(moduleIndex, velocityInputs, ampInputs) ? 1 : 0;
}

// Pedal Noise, Release Noise, Felt, mesma tecla (0 empilha, 1 Organ, 2 mono sobre ela) e Re-Pedaling.
int hk_runtime_configure_module_noise(void* handle, std::size_t moduleIndex, int pedal, float pedalDb, int release,
                                      float releaseDb, int felt, float feltDb, int sameKeyMode,
                                      int rePedaling) noexcept {
  return handle && runtime(handle)->setModuleNoise(moduleIndex, pedal != 0, pedalDb, release != 0, releaseDb,
                                                   felt != 0, feltDb,
                                                   static_cast<std::uint8_t>(std::clamp(sameKeyMode, 0, 2)),
                                                   rePedaling != 0) ? 1 : 0;
}

// Felt: o SF2 fixo do app (feltro do martelo), carregado uma vez.
int hk_runtime_load_felt_soundfont(void* handle, const char* path) noexcept {
  return handle && path && runtime(handle)->loadFeltSoundFont(path) ? 1 : 0;
}

// Espectro do EQ do módulo: devolve quantos valores gravou em `output` (no máximo `capacity`).
std::size_t hk_runtime_eq_spectrum(void* handle, int moduleIndex, float* output, std::size_t capacity) noexcept {
  if (!handle || output == nullptr) return 0;
  try {
    const auto levels = runtime(handle)->readEqSpectrum(moduleIndex);
    const auto count = std::min(capacity, levels.size());
    std::copy_n(levels.begin(), count, output);
    return count;
  } catch (...) { return 0; }
}

int hk_runtime_set_tempo(void* handle, float bpm) noexcept {
  return handle && runtime(handle)->setTempo(bpm) ? 1 : 0;
}

int hk_runtime_set_global_transpose(void* handle, int semitones) noexcept {
  return handle && runtime(handle)->setGlobalTranspose(semitones) ? 1 : 0;
}

void hk_runtime_set_metronome_output(void* handle, int channelStart, int channelCount) noexcept {
  if (!handle) return;
  runtime(handle)->setMetronomeOutput(
      static_cast<std::uint8_t>(std::clamp(channelStart, 0, 31)), channelCount == 1 ? 1 : 2);
}

void hk_runtime_configure_metronome(
    void* handle, int enabled, float bpm, float volume, int clickSound,
    int accentEnabled, int doubleTimeEnabled, int numerator, int denominator, int restart) noexcept {
  if (!handle) return;
  runtime(handle)->setMetronome(
      enabled != 0, bpm, volume,
      static_cast<std::uint8_t>(std::clamp(clickSound, 1, 5)),
      accentEnabled != 0, doubleTimeEnabled != 0,
      static_cast<std::uint8_t>(std::clamp(numerator, 1, 16)),
      static_cast<std::uint8_t>(denominator), restart != 0);
}

void hk_runtime_set_output_gain(
    void* handle, float db, int enabled, int channelStart, int channelCount) noexcept {
  if (handle) runtime(handle)->setOutputGainDb(db, enabled != 0,
      static_cast<std::uint8_t>(std::clamp(channelStart, 0, 31)), channelCount == 1 ? 1 : 2);
}

void hk_runtime_stop_all_notes(void* handle) noexcept {
  if (handle) runtime(handle)->stopAllNotes();
}

void hk_runtime_render(void* handle, float* output, std::size_t frames,
                       std::size_t channels) noexcept {
  if (handle) runtime(handle)->renderInterleaved(output, frames, channels);
}

// [0] pior bloco desde a ultima leitura, [1] media suavizada, [2] estouros.
// 1.0 significa que o callback consumiu o prazo inteiro do bloco.
void hk_runtime_audio_load(void* handle, float* output) noexcept {
  if (!handle || !output) return;
  const auto load = runtime(handle)->consumeAudioLoad();
  output[0] = load.peak;
  output[1] = load.smoothed;
  output[2] = static_cast<float>(load.overruns);
}

void hk_runtime_module_peaks(void* handle, float* output) noexcept {
  if (!handle || !output) return;
  // A interface usa os módulos 0-7 (16 valores) e depois soma, Playlist, Click e Pads: 24 valores no total,
  // mesmo com o motor de 10 posições.
  constexpr std::size_t kUiModuleValues = 16;
  const auto allPeaks = runtime(handle)->consumeModulePeaks();
  std::copy_n(allPeaks.begin(), kUiModuleValues, output);
  const auto master = runtime(handle)->consumeMasterPeaks();
  std::copy(master.begin(), master.end(), output + kUiModuleValues);
  const auto tracks = runtime(handle)->consumeTrackPeaks();
  std::copy(tracks.begin(), tracks.end(), output + kUiModuleValues + master.size());
  const auto click = runtime(handle)->consumeMetronomePeaks();
  std::copy(click.begin(), click.end(), output + kUiModuleValues + master.size() + tracks.size());
  const auto pads = runtime(handle)->consumePadPeaks();
  std::copy(pads.begin(), pads.end(),
      output + kUiModuleValues + master.size() + tracks.size() + click.size());
  // Posições 8 e 9 (módulos 9 e 10 do desktop) ficam depois, para não mudar os 24 de antes.
  constexpr std::size_t kExtraStart = 24;
  for (std::size_t index = 8; index < 10; ++index) {
    output[kExtraStart + (index - 8) * 2] = allPeaks[index * 2];
    output[kExtraStart + (index - 8) * 2 + 1] = allPeaks[index * 2 + 1];
  }
}

void hk_runtime_module_analysis(
    void* handle, std::size_t module_index, float* output) noexcept {
  if (!handle || !output) return;
  const auto analysis = runtime(handle)->consumeModuleAnalysis(module_index);
  std::copy(analysis.begin(), analysis.end(), output);
}

void hk_runtime_set_preset_bank_sounds(
    void* handle, const char* const* paths, std::size_t count, int usesOrgan) noexcept {
  if (!handle) return;
  try {
    std::vector<std::string> list;
    for (std::size_t index = 0; index < count; ++index) if (paths && paths[index]) list.emplace_back(paths[index]);
    runtime(handle)->setPresetBankSounds(std::move(list), usesOrgan != 0);
  } catch (...) {}
}

void hk_runtime_set_lite_mode(void* handle, int enabled) noexcept {
  if (handle) runtime(handle)->setLiteMode(enabled != 0);
}

// Músicas da Playlist. Devolve a duração em segundos, ou -1.
double hk_runtime_load_track(void* handle, int id, const char* path) noexcept {
  if (!handle || id <= 0 || !path) return -1;
  try {
    auto& player = runtime(handle)->tracks();
    auto decoder = openDesktopTrack(path, player.sampleRate());
    if (!decoder) return -1;
    const double seconds = static_cast<double>(decoder->frameCount()) / player.sampleRate();
    return player.load(static_cast<std::uint32_t>(id), std::move(decoder)) ? seconds : -1;
  } catch (...) { return -1; }
}

int hk_runtime_control_track(void* handle, int id, const char* action, double seconds,
                             int flag, float rate, int sync) noexcept {
  if (!handle || id <= 0 || !action) return 0;
  try {
    auto& player = runtime(handle)->tracks();
    const std::string name(action);
    const auto source = static_cast<std::uint32_t>(id);
    if (name == "unload") { player.unload(source); return 1; }
    if (!player.hasSource(source)) return 0;
    if (name == "play") return player.play(source, sync != 0) ? 1 : 0;
    if (name == "seek") {
      const auto frames = std::clamp(std::isfinite(seconds) ? seconds * player.sampleRate() : 0.0,
          0.0, static_cast<double>(player.frameCount(source)));
      return player.seek(source, static_cast<std::uint64_t>(std::llround(frames))) ? 1 : 0;
    }
    if (name == "pause") player.pause(source);
    else if (name == "loop") player.setLoop(source, flag != 0);
    else if (name == "rate") player.setPlaybackRate(source, rate);
    else if (name == "right-mono") player.setRightChannelOnly(flag != 0);
    else return 0;
    return 1;
  } catch (...) { return 0; }
}

// [0] id ativo, [1] tocando, [2] terminou, [3] posição em segundos.
void hk_runtime_track_status(void* handle, double* output) noexcept {
  if (!output) return;
  std::fill_n(output, 4, 0.0);
  if (!handle) return;
  auto& player = runtime(handle)->tracks();
  const auto status = player.status();
  output[0] = static_cast<double>(status.activeId);
  output[1] = status.playing ? 1.0 : 0.0;
  output[2] = status.ended ? 1.0 : 0.0;
  output[3] = static_cast<double>(status.positionFrames) / player.sampleRate();
}

void hk_runtime_set_track_output(void* handle, int start, int count, float db, int enabled) noexcept {
  if (!handle) return;
  auto& player = runtime(handle)->tracks();
  player.setOutput(static_cast<std::uint8_t>(std::clamp(start, 0, 31)), count == 1 ? 1 : 2);
  player.setGainDb(db, enabled != 0);
}

// Rec.
int hk_runtime_start_recording(void* handle, const char* path, std::uint32_t sources) noexcept {
  return handle && path && runtime(handle)->startRecording(path, sources) ? 1 : 0;
}

double hk_runtime_stop_recording(void* handle) noexcept {
  return handle ? runtime(handle)->stopRecording() : -1.0;
}

int hk_runtime_is_recording(void* handle) noexcept {
  return handle && runtime(handle)->recording() ? 1 : 0;
}

// WAV 24-bit estéreo (o formato do Rec) para MP3 320 kbps.
int hk_encode_mp3(const char* wavPath, const char* mp3Path) noexcept {
  if (!wavPath || !mp3Path) return 0;
  std::FILE* input = std::fopen(wavPath, "rb");
  if (!input) return 0;
  unsigned char header[44];
  bool ok = std::fread(header, 1, sizeof(header), input) == sizeof(header) &&
      std::memcmp(header, "RIFF", 4) == 0 && std::memcmp(header + 8, "WAVE", 4) == 0 &&
      header[22] == 2 && header[34] == 24;
  const int rate = ok ? static_cast<int>(header[24] | (header[25] << 8) | (header[26] << 16) | (header[27] << 24)) : 0;
  lame_t encoder = ok ? lame_init() : nullptr;
  std::FILE* output = nullptr;
  if (encoder) {
    lame_set_in_samplerate(encoder, rate);
    lame_set_out_samplerate(encoder, rate == 32000 || rate == 44100 ? rate : 48000);
    lame_set_num_channels(encoder, 2);
    lame_set_VBR(encoder, vbr_off);
    lame_set_brate(encoder, 320);
    lame_set_quality(encoder, 0);
    lame_set_mode(encoder, JOINT_STEREO);
    lame_set_bWriteVbrTag(encoder, 1);
    lame_set_write_id3tag_automatic(encoder, 0);
    ok = lame_init_params(encoder) >= 0 && (output = std::fopen(mp3Path, "wb")) != nullptr;
  } else ok = false;
  constexpr std::size_t kFrames = 4096;
  std::vector<unsigned char> pcm(kFrames * 6);
  std::vector<float> left(kFrames), right(kFrames);
  std::vector<unsigned char> encoded(16384 + kFrames * 2);
  const auto sample = [](const unsigned char* p) {
    std::int32_t value = p[0] | (p[1] << 8) | (p[2] << 16);
    if (value & 0x800000) value -= 0x1000000;
    return static_cast<float>(value) / 8388608.0f;
  };
  while (ok) {
    const auto frames = std::fread(pcm.data(), 6, kFrames, input);
    if (frames == 0) break;
    for (std::size_t i = 0; i < frames; ++i) {
      left[i] = sample(&pcm[i * 6]);
      right[i] = sample(&pcm[i * 6 + 3]);
    }
    const int bytes = lame_encode_buffer_ieee_float(encoder, left.data(), right.data(), static_cast<int>(frames),
        encoded.data(), static_cast<int>(encoded.size()));
    ok = bytes >= 0 && std::fwrite(encoded.data(), 1, bytes, output) == static_cast<std::size_t>(bytes);
  }
  if (ok) {
    const int bytes = lame_encode_flush(encoder, encoded.data(), static_cast<int>(encoded.size()));
    ok = bytes >= 0 && std::fwrite(encoded.data(), 1, bytes, output) == static_cast<std::size_t>(bytes);
  }
  if (ok) {
    const auto bytes = lame_get_lametag_frame(encoder, encoded.data(), encoded.size());
    ok = bytes > 0 && bytes <= encoded.size() && std::fseek(output, 0, SEEK_SET) == 0 &&
        std::fwrite(encoded.data(), 1, bytes, output) == bytes;
  }
  if (output && std::fclose(output) != 0) ok = false;
  if (encoder) lame_close(encoder);
  std::fclose(input);
  if (!ok) std::remove(mp3Path);
  return ok ? 1 : 0;
}

// Bronze Drummer: as mesmas chamadas do HookKeysNativeEngine.mm (Mac/iPad). Carregar peça e mudar
// efeitos passam por uma trava só, como a fila do motor no Mac; tocar, cortar e medir não travam.
int hk_drummer_enable(void* handle, int moduleIndex) noexcept {
  std::scoped_lock lock(drummerControlMutex());
  return drummerBus(handle, moduleIndex) ? 1 : 0;
}

void hk_drummer_disable(void* handle, int moduleIndex) noexcept {
  if (handle && moduleIndex >= 0) runtime(handle)->removeDrummer(static_cast<std::size_t>(moduleIndex));
}

int hk_drummer_load_soundfont(void* handle, int moduleIndex, int channel, const char* path) noexcept {
  std::scoped_lock lock(drummerControlMutex());
  auto* bus = drummerBus(handle, moduleIndex);
  return bus && channel >= 0 && path && *path && bus->loadChannelSoundFont(static_cast<std::size_t>(channel), path) ? 1 : 0;
}

// WAV da FX Percussion: decodifica inteiro, em estéreo, na taxa do motor.
int hk_drummer_load_sample(void* handle, int moduleIndex, int channel, const char* path) noexcept {
  std::scoped_lock lock(drummerControlMutex());
  auto* bus = drummerBus(handle, moduleIndex);
  if (!bus || channel < 0 || !path || !*path) return 0;
  try {
    auto decoder = openDesktopTrack(path, runtime(handle)->sampleRate());
    if (!decoder) return 0;
    std::vector<float> stereo;
    stereo.reserve(static_cast<std::size_t>(std::min<std::uint64_t>(decoder->frameCount(), 48000ull * 60)) * 2);
    std::array<float, 4096 * 2> block{};
    while (stereo.size() < 48000ull * 60 * 2) {
      const auto frames = decoder->read(block.data(), 4096);
      if (frames == 0) break;
      stereo.insert(stereo.end(), block.begin(), block.begin() + static_cast<std::ptrdiff_t>(frames * 2));
    }
    if (stereo.size() < 4) return 0;
    return bus->loadChannelSample(static_cast<std::size_t>(channel), stereo.data(), stereo.size() / 2, path) ? 1 : 0;
  } catch (...) { return 0; }
}

void hk_drummer_clear_channel(void* handle, int moduleIndex, int channel) noexcept {
  std::scoped_lock lock(drummerControlMutex());
  if (auto* bus = drummerBus(handle, moduleIndex); bus && channel >= 0) bus->clearChannel(static_cast<std::size_t>(channel));
}

int hk_drummer_configure_mix(void* handle, int moduleIndex, int channel, float gain, float pan, float tuning) noexcept {
  auto* bus = drummerBus(handle, moduleIndex);
  if (!bus || channel < 0 || channel > static_cast<int>(hook_keys::DrummerBus::kMasterIndex)) return 0;
  bus->setChannelMix(static_cast<std::size_t>(channel), gain, pan, tuning);
  return 1;
}

int hk_drummer_configure_envelope(void* handle, int moduleIndex, int channel, int enabled, float attackMs,
                                  float decayMs, float sustainDb, float sustainMs, float releaseMs) noexcept {
  auto* bus = drummerBus(handle, moduleIndex);
  if (!bus || channel < 0 || channel >= static_cast<int>(hook_keys::DrummerBus::kChannels)) return 0;
  bus->setChannelEnvelope(static_cast<std::size_t>(channel), enabled != 0, attackMs, decayMs, sustainDb, sustainMs, releaseMs);
  return 1;
}

int hk_drummer_configure_strike_mode(void* handle, int moduleIndex, int channel, int mode) noexcept {
  auto* bus = drummerBus(handle, moduleIndex);
  if (!bus || channel < 0 || channel >= static_cast<int>(hook_keys::DrummerBus::kChannels)) return 0;
  bus->setChannelStrikeMode(static_cast<std::size_t>(channel), mode);
  return 1;
}

int hk_drummer_configure_velocity_depth(void* handle, int moduleIndex, float depth) noexcept {
  auto* bus = drummerBus(handle, moduleIndex);
  if (!bus) return 0;
  bus->setKitVelocityDepth(depth);
  return 1;
}

// eq: 5 bandas (type, frequency, gain, quality, cutStages); compressor: 6 valores.
int hk_drummer_configure_effects(void* handle, int moduleIndex, int channel, int eqEnabled, const int* types,
                                 const float* frequencies, const float* gains, const float* qualities,
                                 const int* cutStages, int compressorEnabled, const float* compressor,
                                 int reverbEnabled, int impulse, float reverbMix, float reverbDecay,
                                 float reverbLowCut, float reverbMod, int delayEnabled, int delaySync,
                                 float delayMs, float beatMultiplier, float feedback, float delayMix) noexcept {
  std::scoped_lock lock(drummerControlMutex());
  auto* bus = drummerBus(handle, moduleIndex);
  if (!bus || channel < 0 || channel > static_cast<int>(hook_keys::DrummerBus::kMasterIndex) || !types ||
      !frequencies || !gains || !qualities || !cutStages || !compressor || impulse < 0 ||
      impulse >= hook_keys::ReverbConfig::kImpulseCount) return 0;
  auto effects = hook_keys::DrummerBus::neutralEffects();
  effects.equalizer.enabled = eqEnabled != 0;
  for (std::size_t index = 0; index < 5; ++index) {
    if (types[index] < 0 || types[index] > 4 || cutStages[index] < 1 || cutStages[index] > 8) return 0;
    effects.equalizer.bands[index] = {true, static_cast<hook_keys::EqBandType>(types[index]), frequencies[index],
        gains[index], qualities[index], static_cast<std::uint8_t>(cutStages[index])};
  }
  effects.compressor = {compressorEnabled != 0, compressor[0], compressor[1], compressor[2], compressor[3],
      compressor[4], compressor[5]};
  effects.reverb.enabled = reverbEnabled != 0;
  effects.reverb.impulse = static_cast<std::uint8_t>(impulse);
  effects.reverb.mix = reverbMix;
  effects.reverb.tail = reverbDecay;
  effects.reverb.lowCutHz = std::max(20.0f, reverbLowCut);
  effects.reverb.mod = std::max(0.0f, reverbMod);
  effects.delay.enabled = delayEnabled != 0;
  effects.delay.sync = delaySync != 0;
  effects.delay.delayMs = delayMs;
  effects.delay.beatMultiplier = beatMultiplier;
  effects.delay.feedback = feedback;
  effects.delay.mix = delayMix;
  return bus->setEffects(static_cast<std::size_t>(channel), effects) ? 1 : 0;
}

int hk_drummer_trigger(void* handle, int moduleIndex, int channel, int key, int velocity) noexcept {
  if (!handle || moduleIndex < 0 || channel < 0 || key < 0 || key > 127 || velocity <= 0) return 0;
  return runtime(handle)->triggerDrummer(static_cast<std::size_t>(moduleIndex), static_cast<std::size_t>(channel),
      static_cast<std::uint8_t>(key), static_cast<std::uint8_t>(std::min(velocity, 127))) ? 1 : 0;
}

int hk_drummer_choke(void* handle, int moduleIndex, int channel, int key) noexcept {
  if (!handle || moduleIndex < 0 || channel < 0 || key < 0 || key > 127) return 0;
  return runtime(handle)->chokeDrummer(static_cast<std::size_t>(moduleIndex), static_cast<std::size_t>(channel),
      static_cast<std::uint8_t>(key)) ? 1 : 0;
}

// Medidores: canais 0-12 e Master (L/R), depois a redução do compressor de cada um. Devolve quantos valores.
std::size_t hk_drummer_peaks(void* handle, int moduleIndex, float* output, std::size_t capacity) noexcept {
  if (!handle || moduleIndex < 0 || !output) return 0;
  std::array<float, hook_keys::DrummerBus::kPeakCount> peaks{};
  if (!runtime(handle)->consumeDrummerPeaks(static_cast<std::size_t>(moduleIndex), peaks.data(), peaks.size())) return 0;
  const auto count = std::min(capacity, peaks.size());
  std::copy_n(peaks.begin(), count, output);
  return count;
}

// Espectro do EQ de um canal do Drummer (0-12, Master 13).
std::size_t hk_drummer_eq_spectrum(void* handle, int moduleIndex, int channel, float* output, std::size_t capacity) noexcept {
  if (!handle || output == nullptr) return 0;
  try {
    const auto levels = runtime(handle)->readEqSpectrum(moduleIndex, channel);
    const auto count = std::min(capacity, levels.size());
    std::copy_n(levels.begin(), count, output);
    return count;
  } catch (...) { return 0; }
}

}
