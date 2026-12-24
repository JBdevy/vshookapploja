#pragma once

#include "hook_keys/EqSpectrum.hpp"
#include "hook_keys/ModuleEffects.hpp"
#include "hook_keys/ModuleSynth.hpp"
#include "hook_keys/RealtimeCommandQueue.hpp"
#include "hook_keys/TinySoundFontModule.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace hook_keys {

// Bronze Drummer (iPad e Mac): os 13 canais do kit dentro de um módulo de timbre.
// Cada canal toca o seu SF2 (TinySoundFont, uma instância por canal; canais com o
// mesmo SF2 dividem as amostras) ou o seu WAV, com volume, Pan, Tuner, envelope e
// EQ/Compressor/Reverb/Delay próprios. A soma passa pelo Master (EQ/Compressor/Reverb
// e volume) e entra no módulo, antes dos efeitos e do fader do módulo.
//
// Threads: load*/set* são do controle (uma fila serial, como os SF2 dos módulos);
// trigger/choke podem vir de qualquer thread (fila sem trava); o resto é do áudio.
class DrummerBus final : public ModuleSynth {
public:
  static constexpr std::size_t kChannels = 13;
  static constexpr std::size_t kMasterIndex = kChannels;
  static constexpr std::size_t kVoicesPerChannel = 128;
  // Nível real da wave: velocity 127, Amp e faders em 0 dB tocam a amostra no pico em que foi gravada
  // (SF2 normalizado em -0,4 dBFS sai em -0,4 dBFS). O sampler reserva -12 dB de folga para acordes
  // (cancelado aqui com +12 dB) e o módulo de sample soma +4 dB na saída (kSampleModuleOutputTrim do
  // HookKeysEngine, cancelado com -4 dB na saída do Drummer).
  static constexpr float kSoundFontGain = 3.98107171f;
  static constexpr float kModuleTrimCompensation = 0.630957344f;

  DrummerBus(double sampleRate, std::size_t maximumBlockFrames)
      : sampleRate_(std::clamp(sampleRate, 8000.0, 384000.0)),
        maximumBlockFrames_(std::max<std::size_t>(16, maximumBlockFrames)) {
    for (std::size_t index = 0; index < kChannels; ++index) {
      auto& channel = channels_[index];
      // 128 vozes: prato e hihat têm cauda longa e várias camadas por batida.
      channel.synth = std::make_unique<TinySoundFontModule>(sampleRate_, maximumBlockFrames_, kVoicesPerChannel);
      channel.synth->useEmbeddedVolumeEnvelope();
      channel.synth->setVelocityDepth(0.5f);
    }
    for (std::size_t index = 0; index <= kChannels; ++index) {
      effects_[index].prepare(sampleRate_);
      effects_[index].setConfig(neutralEffects(), tempo_);
    }
    left_.assign(maximumBlockFrames_, 0.0f);
    right_.assign(maximumBlockFrames_, 0.0f);
    channelLeft_.assign(maximumBlockFrames_, 0.0f);
    channelRight_.assign(maximumBlockFrames_, 0.0f);
  }

  static ModuleEffectsConfig neutralEffects() noexcept {
    ModuleEffectsConfig effects;
    effects.cutoff.enabled = false;
    effects.equalizer.enabled = false;
    effects.compressor.enabled = false;
    effects.reverb.enabled = false;
    effects.delay.enabled = false;
    effects.rotary.enabled = false;
    effects.chorus.enabled = false;
    effects.wah.enabled = false;
    effects.phaser.enabled = false;
    effects.amp.enabled = false;
    effects.loFi.enabled = false;
    effects.autoFader.enabled = false;
    effects.tranceGate.enabled = false;
    return effects;
  }

  // ---- Controle -------------------------------------------------------------

  // SF2 da peça. O mesmo arquivo em outro canal (Tom 1, 2 e 3) divide as amostras.
  bool loadChannelSoundFont(std::size_t index, const char* utf8Path) noexcept {
    if (index >= kChannels || utf8Path == nullptr || *utf8Path == '\0') return false;
    std::scoped_lock lock(controlMutex_);
    auto& channel = channels_[index];
    try {
      const std::string path(utf8Path);
      if (channel.path == path && channel.synth->hasShareableSoundFont()) {
        clearSampleLocked(index);
        return true;
      }
      bool loaded = false;
      for (std::size_t other = 0; other < kChannels && !loaded; ++other) {
        if (other != index && channels_[other].path == path && channels_[other].synth->hasShareableSoundFont())
          loaded = channel.synth->copySoundFontFrom(*channels_[other].synth);
      }
      if (!loaded) loaded = channel.synth->loadFromFile(utf8Path);
      if (!loaded) return false;
      channel.path = path;
      clearSampleLocked(index);
      return true;
    } catch (...) {
      return false;
    }
  }

  // WAV da peça, já convertido para a taxa do motor (L/R intercalado).
  bool loadChannelSample(std::size_t index, const float* stereo, std::size_t frames, const char* key) noexcept {
    if (index >= kChannels || stereo == nullptr || frames == 0) return false;
    std::scoped_lock lock(controlMutex_);
    try {
      auto sample = std::make_unique<Sample>();
      sample->stereo.assign(stereo, stereo + frames * 2);
      sample->frames = frames;
      channels_[index].sample.store(sample.get(), std::memory_order_release);
      sampleOwners_.push_back(std::move(sample));
      auto& channel = channels_[index];
      channel.path = key ? std::string(key) : std::string();
      channel.synth->unload();
      return true;
    } catch (...) {
      return false;
    }
  }

  void clearChannel(std::size_t index) noexcept {
    if (index >= kChannels) return;
    std::scoped_lock lock(controlMutex_);
    clearSampleLocked(index);
    channels_[index].synth->unload();
    channels_[index].path.clear();
  }

  // gain linear (0 = mudo), pan -1 (L) … +1 (R), tuning em semitons.
  void setChannelMix(std::size_t index, float gain, float pan, float tuning) noexcept {
    if (index > kChannels) return;
    auto& mix = mix_[index];
    mix.gain.store(std::isfinite(gain) ? std::clamp(gain, 0.0f, 4.0f) : 0.0f, std::memory_order_relaxed);
    mix.pan.store(std::isfinite(pan) ? std::clamp(pan, -1.0f, 1.0f) : 0.0f, std::memory_order_relaxed);
    if (index < kChannels) {
      const auto semitones = std::isfinite(tuning) ? std::clamp(tuning, -12.0f, 12.0f) : 0.0f;
      mix.tuning.store(semitones, std::memory_order_relaxed);
      mix.tuningGeneration.fetch_add(1, std::memory_order_release);
    }
  }

  // Envelope do canal: Attack, Decay até o Sus.Lev, segura o Sus.Time e faz o Release.
  // Desligado, a peça toca como foi gravada.
  void setChannelEnvelope(std::size_t index, bool enabled, float attackMs, float decayMs,
                          float sustainDb, float sustainMs, float releaseMs) noexcept {
    if (index >= kChannels) return;
    auto& envelope = envelopes_[index];
    envelope.enabled.store(enabled, std::memory_order_relaxed);
    envelope.attackMs.store(clampMs(attackMs, 0.0f, 1000.0f), std::memory_order_relaxed);
    envelope.decayMs.store(clampMs(decayMs, 1.0f, 5000.0f), std::memory_order_relaxed);
    envelope.sustainDb.store(std::isfinite(sustainDb) ? std::clamp(sustainDb, -60.0f, 0.0f) : 0.0f, std::memory_order_relaxed);
    envelope.sustainMs.store(clampMs(sustainMs, 0.0f, 5000.0f), std::memory_order_relaxed);
    envelope.releaseMs.store(clampMs(releaseMs, 1.0f, 10000.0f), std::memory_order_relaxed);
    auto& synth = *channels_[index].synth;
    if (enabled) {
      synth.setVolumeEnvelope(envelope.attackMs.load(), 0.0f, envelope.decayMs.load(),
                              envelope.releaseMs.load(), envelope.sustainDb.load());
    } else {
      synth.useEmbeddedVolumeEnvelope();
    }
  }

  // Como as batidas da mesma peça se somam. Livre: pratos e hihat soam todas por cima.
  // Quatro por nota: FX Percussion (na quinta batida da mesma nota a mais antiga desce em 300 ms).
  // Mono: Kick, Snare e Toms (a batida nova tira a anterior da mesma peça em 30 ms).
  static constexpr int kStrikeFree = 0;
  static constexpr int kStrikeFourPerNote = 1;
  static constexpr int kStrikeMono = 2;
  void setChannelStrikeMode(std::size_t index, int mode) noexcept {
    if (index >= kChannels) return;
    const int bounded = mode < kStrikeFree ? kStrikeFree : mode > kStrikeMono ? kStrikeMono : mode;
    strikeMode_[index].store(static_cast<std::uint8_t>(bounded), std::memory_order_relaxed);
  }

  // Quanto do velocity chega ao volume (0..1; 0,5 = linear), para todos os canais.
  void setKitVelocityDepth(float depth) noexcept {
    const auto value = std::isfinite(depth) ? std::clamp(depth, 0.0f, 1.0f) : 0.5f;
    velocityDepth_.store(value, std::memory_order_relaxed);
    velocityGeneration_.fetch_add(1, std::memory_order_release);
  }

  // index 0-12: canais; 13: Master. Prepara Reverb/Delay aqui, fora do áudio.
  bool setEffects(std::size_t index, ModuleEffectsConfig config) noexcept {
    if (index > kChannels) return false;
    config.normalize();
    std::scoped_lock lock(controlMutex_);
    effects_[index].prepareFor(config);
    EffectsUpdate update;
    update.index = static_cast<std::uint8_t>(index);
    update.config = config;
    return effectUpdates_.tryPush(update);
  }

  void setTempo(float bpm) noexcept {
    if (std::isfinite(bpm)) tempoTarget_.store(std::clamp(bpm, 20.0f, 400.0f), std::memory_order_relaxed);
  }

  // ---- Qualquer thread ------------------------------------------------------

  bool trigger(std::size_t index, std::uint8_t key, std::uint8_t velocity) noexcept {
    if (index >= kChannels || key > 127 || velocity == 0) return false;
    return events_.tryPush({Event::note, static_cast<std::uint8_t>(index), key, std::min<std::uint8_t>(velocity, 127)});
  }

  // Corta a tecla (o hihat aberto quando o pedal fecha ou toca o fechado).
  bool choke(std::size_t index, std::uint8_t key) noexcept {
    if (index >= kChannels || key > 127) return false;
    return events_.tryPush({Event::choke, static_cast<std::uint8_t>(index), key, 0});
  }

  bool panic() noexcept { return events_.tryPush({Event::panic, 0, 0, 0}); }

  // Picos desde a última leitura: L/R dos canais 0-12 e do Master (13), depois do volume e do Pan;
  // a partir de kCompressorPeakOffset, entrada/saída do compressor de cada um (índice * 2).
  void consumePeaks(float* destination, std::size_t count) noexcept {
    for (std::size_t index = 0; index < count && index < peaks_.size(); ++index)
      destination[index] = peaks_[index].exchange(0.0f, std::memory_order_acq_rel);
  }
  static constexpr std::size_t kCompressorPeakOffset = (kChannels + 1) * 2;
  static constexpr std::size_t kPeakCount = kCompressorPeakOffset * 2;

  // ---- Áudio ----------------------------------------------------------------

  void beginBlock() noexcept override {
    for (auto& channel : channels_) channel.synth->beginBlock();
    EffectsUpdate update;
    const auto tempo = tempoTarget_.load(std::memory_order_relaxed);
    if (tempo != tempo_) {
      tempo_ = tempo;
      for (auto& effects : effects_) effects.setTempo(tempo_);
    }
    while (effectUpdates_.tryPop(update)) {
      effects_[update.index].setConfig(update.config, tempo_);
      effectsActive_[update.index] = effectsInUse(update.config);
    }
    const auto velocity = velocityGeneration_.load(std::memory_order_acquire);
    if (velocity != appliedVelocityGeneration_) {
      appliedVelocityGeneration_ = velocity;
      const auto depth = velocityDepth_.load(std::memory_order_relaxed);
      for (auto& channel : channels_) channel.synth->setVelocityDepth(depth);
    }
    for (std::size_t index = 0; index < kChannels; ++index) {
      auto& mix = mix_[index];
      const auto generation = mix.tuningGeneration.load(std::memory_order_acquire);
      if (generation != mix.appliedTuningGeneration) {
        mix.appliedTuningGeneration = generation;
        channels_[index].synth->setTuning(mix.tuning.load(std::memory_order_relaxed));
      }
    }
    Event event;
    while (events_.tryPop(event)) apply(event);
  }

  void noteOn(std::uint8_t, std::uint8_t) noexcept override {}
  void noteOff(std::uint8_t) noexcept override {}
  void controlChange(std::uint8_t, std::uint8_t) noexcept override {}
  void pitchBend(std::uint16_t) noexcept override {}

  void allNotesOff() noexcept override {
    for (std::size_t index = 0; index < kChannels; ++index) {
      channels_[index].synth->allNotesOff();
      for (auto& voice : channels_[index].voices) voice = {};
      channels_[index].pendingCount = 0;
    }
  }

  bool hasActiveVoices() const noexcept override {
    for (std::size_t index = 0; index < kChannels; ++index) {
      if (channelSounding(index) || effects_[index].requiresSilentProcessing()) return true;
    }
    return effects_[kMasterIndex].requiresSilentProcessing();
  }

  bool canSkipRenderingWhenIdle() const noexcept override { return true; }

  void setSpectrumTap(EqSpectrum* spectrum, int channel) noexcept override {
    spectrumTap_ = channel >= 0 && channel <= static_cast<int>(kMasterIndex) ? spectrum : nullptr;
    spectrumChannel_ = spectrumTap_ ? static_cast<std::size_t>(channel) : kChannels + 1;
  }

  void renderAdd(float* left, float* right, std::size_t frames, float gainLinear) noexcept override {
    for (std::size_t offset = 0; offset < frames;) {
      const auto count = std::min(maximumBlockFrames_, frames - offset);
      renderSlice(left + offset, right + offset, count, gainLinear);
      offset += count;
    }
  }

private:
  struct Sample final {
    std::vector<float> stereo;
    std::size_t frames = 0;
  };
  struct SampleVoice final {
    const Sample* sample = nullptr;
    double position = 0.0;
    float velocityGain = 1.0f;
    float envelope = 0.0f;
    std::uint8_t stage = 0; // 0 livre, 1 attack, 2 decay, 3 sustain, 4 release, 5 sem envelope
    std::uint32_t stageFrames = 0;
    std::uint8_t key = 0;
    std::uint64_t serial = 0;
  };
  struct PendingRelease final {
    unsigned int playIndex = 0;
    std::int64_t frames = 0;
  };
  struct Channel final {
    std::unique_ptr<TinySoundFontModule> synth;
    std::atomic<const Sample*> sample{nullptr};
    std::string path; // controle
    std::array<SampleVoice, 32> voices{};
    std::array<PendingRelease, kVoicesPerChannel> pending{};
    std::size_t pendingCount = 0;
  };
  struct Mix final {
    std::atomic<float> gain{1.0f};
    std::atomic<float> pan{0.0f};
    std::atomic<float> tuning{0.0f};
    std::atomic<std::uint32_t> tuningGeneration{0};
    std::uint32_t appliedTuningGeneration = 0;
    float currentLeft = 1.0f;
    float currentRight = 1.0f;
  };
  struct Envelope final {
    std::atomic<bool> enabled{false};
    std::atomic<float> attackMs{0.0f};
    std::atomic<float> decayMs{320.0f};
    std::atomic<float> sustainDb{-5.0f};
    std::atomic<float> sustainMs{30.0f};
    std::atomic<float> releaseMs{2000.0f};
  };
  struct Event final {
    enum Kind : std::uint8_t { note, choke, panic };
    std::uint8_t kind = note;
    std::uint8_t channel = 0;
    std::uint8_t key = 0;
    std::uint8_t velocity = 0;
  };
  struct EffectsUpdate final {
    std::uint8_t index = 0;
    ModuleEffectsConfig config{};
  };

  static float clampMs(float value, float low, float high) noexcept {
    return std::isfinite(value) ? std::clamp(value, low, high) : low;
  }

  static bool effectsInUse(const ModuleEffectsConfig& config) noexcept {
    return config.equalizer.enabled || config.compressor.enabled || config.reverb.enabled || config.delay.enabled;
  }

  void clearSampleLocked(std::size_t index) noexcept {
    channels_[index].sample.store(nullptr, std::memory_order_release);
  }

  std::int64_t framesFor(float milliseconds) const noexcept {
    return static_cast<std::int64_t>(std::max(0.0, sampleRate_ * milliseconds / 1000.0));
  }

  bool channelSounding(std::size_t index) const noexcept {
    const auto& channel = channels_[index];
    if (channel.synth->hasActiveVoices()) return true;
    for (const auto& voice : channel.voices) if (voice.sample != nullptr) return true;
    return false;
  }

  float velocityGain(std::uint8_t velocity) const noexcept {
    // 0 = sem dinâmica, 0,5 = linear, 1 = quadrática (mesma resposta do Amp dos SF2).
    const auto exponent = velocityDepth_.load(std::memory_order_relaxed) * 2.0f;
    return std::pow(static_cast<float>(velocity) / 127.0f, exponent);
  }

  void apply(const Event& event) noexcept {
    if (event.kind == Event::panic) { allNotesOff(); return; }
    if (event.channel >= kChannels) return;
    auto& channel = channels_[event.channel];
    if (event.kind == Event::choke) {
      channel.synth->stealNote(event.key);
      for (auto& voice : channel.voices) {
        if (voice.sample != nullptr && voice.key == event.key) startRelease(voice, 12.0f);
      }
      return;
    }
    const auto& envelope = envelopes_[event.channel];
    const bool shaped = envelope.enabled.load(std::memory_order_relaxed);
    const int strikeMode = strikeMode_[event.channel].load(std::memory_order_relaxed);
    if (strikeMode == kStrikeMono) {
      // Sem corte seco: o que soava desce em 30 ms enquanto a batida nova entra.
      channel.synth->fadeAllNotes(kMonoFadeMs / 1000.0f);
      channel.pendingCount = 0;
      const auto fade = framesFor(kMonoFadeMs);
      for (auto& voice : channel.voices) {
        if (voice.sample == nullptr || (voice.stage == 4 && voice.stageFrames <= fade)) continue;
        startRelease(voice, kMonoFadeMs);
      }
    } else if (strikeMode == kStrikeFourPerNote) {
      // Mono sobre a própria nota com quatro vozes (como os timbres da biblioteca): as batidas anteriores
      // dessa nota seguem soando junto com a nova; na quinta, a mais antiga desce em 300 ms.
      keepSampleStrikes(channel, event.key, kSameKeyPreviousStrikes);
      channel.synth->keepNoteStrikes(event.key, kSameKeyPreviousStrikes);
    }
    if (const auto* sample = channel.sample.load(std::memory_order_acquire)) {
      auto* selected = &channel.voices[0];
      for (auto& voice : channel.voices) {
        if (voice.sample == nullptr) { selected = &voice; break; }
        if (voice.serial < selected->serial) selected = &voice;
      }
      *selected = {};
      selected->sample = sample;
      selected->velocityGain = velocityGain(event.velocity);
      selected->key = event.key;
      selected->serial = ++voiceSerial_;
      if (shaped) {
        selected->stage = 1;
        selected->envelope = 0.0f;
      } else {
        selected->stage = 5;
        selected->envelope = 1.0f;
      }
      return;
    }
    if (!channel.synth->hasActiveSoundFont()) return;
    // Sem espaço: sai só a batida mais antiga do canal (as recentes continuam soando).
    for (int attempt = 0; attempt < 8 && channel.synth->isVoicePoolNearlyFull(); ++attempt) {
      if (!channel.synth->stealOldestNote()) break;
    }
    const auto playIndex = channel.synth->nextPlayIndex();
    channel.synth->noteOn(event.key, event.velocity);
    // Com envelope: o Release começa depois de Attack + Decay + Sus.Time, só nesta batida
    // (soltar pela tecla cortava junto as batidas novas da mesma peça).
    if (shaped) {
      if (channel.pendingCount == channel.pending.size()) {
        std::size_t oldest = 0;
        for (std::size_t index = 1; index < channel.pendingCount; ++index) {
          if (channel.pending[index].frames < channel.pending[oldest].frames) oldest = index;
        }
        channel.synth->releasePlayIndex(channel.pending[oldest].playIndex);
        channel.pending[oldest] = channel.pending[--channel.pendingCount];
      }
      const auto hold = envelope.attackMs.load(std::memory_order_relaxed) + envelope.decayMs.load(std::memory_order_relaxed)
          + envelope.sustainMs.load(std::memory_order_relaxed);
      channel.pending[channel.pendingCount++] = {playIndex, framesFor(hold)};
    }
  }

  // WAV: deixa só as `previous` batidas mais novas da nota; as outras descem em 300 ms.
  void keepSampleStrikes(Channel& channel, std::uint8_t key, std::size_t previous) noexcept {
    const auto fade = framesFor(kSameKeyFadeMs);
    const auto alive = [&](const SampleVoice& voice) {
      return voice.sample != nullptr && voice.key == key && !(voice.stage == 4 && voice.stageFrames <= fade);
    };
    for (;;) {
      std::size_t count = 0;
      SampleVoice* oldest = nullptr;
      for (auto& voice : channel.voices) {
        if (!alive(voice)) continue;
        ++count;
        if (oldest == nullptr || voice.serial < oldest->serial) oldest = &voice;
      }
      if (count <= previous || oldest == nullptr) return;
      startRelease(*oldest, kSameKeyFadeMs);
    }
  }

  void startRelease(SampleVoice& voice, float milliseconds) noexcept {
    voice.stage = 4;
    voice.stageFrames = static_cast<std::uint32_t>(std::max<std::int64_t>(1, framesFor(milliseconds)));
  }

  void advancePending(Channel& channel, std::size_t frames) noexcept {
    for (std::size_t index = 0; index < channel.pendingCount;) {
      auto& item = channel.pending[index];
      item.frames -= static_cast<std::int64_t>(frames);
      if (item.frames <= 0) {
        channel.synth->releasePlayIndex(item.playIndex);
        channel.pending[index] = channel.pending[--channel.pendingCount];
      } else {
        ++index;
      }
    }
  }

  void renderSamples(std::size_t index, float* left, float* right, std::size_t frames) noexcept {
    auto& channel = channels_[index];
    const auto& envelope = envelopes_[index];
    const auto rate = std::pow(2.0, mix_[index].tuning.load(std::memory_order_relaxed) / 12.0);
    const auto attack = std::max<std::int64_t>(1, framesFor(envelope.attackMs.load(std::memory_order_relaxed)));
    const auto decay = std::max<std::int64_t>(1, framesFor(envelope.decayMs.load(std::memory_order_relaxed)));
    const auto sustainLevel = std::pow(10.0f, envelope.sustainDb.load(std::memory_order_relaxed) / 20.0f);
    const auto sustain = framesFor(envelope.sustainMs.load(std::memory_order_relaxed));
    const auto release = std::max<std::int64_t>(1, framesFor(envelope.releaseMs.load(std::memory_order_relaxed)));
    for (auto& voice : channel.voices) {
      if (voice.sample == nullptr) continue;
      const auto* data = voice.sample->stereo.data();
      const auto last = voice.sample->frames - 1;
      for (std::size_t frame = 0; frame < frames; ++frame) {
        if (voice.position >= static_cast<double>(last) || voice.stage == 0) { voice = {}; break; }
        switch (voice.stage) {
          case 1:
            voice.envelope = std::min(1.0f, voice.envelope + 1.0f / static_cast<float>(attack));
            if (voice.envelope >= 1.0f) { voice.stage = 2; voice.stageFrames = 0; }
            break;
          case 2:
            voice.envelope = std::max(sustainLevel, voice.envelope - (1.0f - sustainLevel) / static_cast<float>(decay));
            if (++voice.stageFrames >= decay) { voice.stage = 3; voice.stageFrames = 0; voice.envelope = sustainLevel; }
            break;
          case 3:
            if (static_cast<std::int64_t>(++voice.stageFrames) >= sustain) {
              voice.stage = 4;
              voice.stageFrames = static_cast<std::uint32_t>(release);
            }
            break;
          case 4:
            voice.envelope -= voice.envelope / static_cast<float>(std::max<std::uint32_t>(1, voice.stageFrames));
            if (voice.stageFrames <= 1 || voice.envelope <= 0.00001f) { voice.stage = 0; continue; }
            --voice.stageFrames;
            break;
          default:
            break;
        }
        const auto position = static_cast<std::size_t>(voice.position);
        const auto fraction = static_cast<float>(voice.position - static_cast<double>(position));
        const auto amount = voice.velocityGain * voice.envelope;
        left[frame] += (data[position * 2] + (data[position * 2 + 2] - data[position * 2]) * fraction) * amount;
        right[frame] += (data[position * 2 + 1] + (data[position * 2 + 3] - data[position * 2 + 1]) * fraction) * amount;
        voice.position += rate;
      }
    }
  }

  void addPanned(std::size_t index, const float* inLeft, const float* inRight, float* outLeft, float* outRight,
                 std::size_t frames) noexcept {
    auto& mix = mix_[index];
    const auto gain = mix.gain.load(std::memory_order_relaxed);
    const auto pan = mix.pan.load(std::memory_order_relaxed);
    // Balanço: no centro os dois lados ficam inteiros; para um lado, o outro abaixa.
    const auto targetLeft = gain * std::min(1.0f, 1.0f - pan);
    const auto targetRight = gain * std::min(1.0f, 1.0f + pan);
    const auto stepLeft = (targetLeft - mix.currentLeft) / static_cast<float>(frames);
    const auto stepRight = (targetRight - mix.currentRight) / static_cast<float>(frames);
    for (std::size_t frame = 0; frame < frames; ++frame) {
      mix.currentLeft += stepLeft;
      mix.currentRight += stepRight;
      outLeft[frame] += inLeft[frame] * mix.currentLeft;
      outRight[frame] += inRight[frame] * mix.currentRight;
    }
    mix.currentLeft = targetLeft;
    mix.currentRight = targetRight;
    float peakLeft = 0.0f, peakRight = 0.0f;
    for (std::size_t frame = 0; frame < frames; ++frame) {
      peakLeft = std::max(peakLeft, std::abs(inLeft[frame]) * targetLeft);
      peakRight = std::max(peakRight, std::abs(inRight[frame]) * targetRight);
    }
    publishPeak(index * 2, peakLeft);
    publishPeak(index * 2 + 1, peakRight);
  }

  void publishCompressor(std::size_t index, const ModuleProcessorLevels& levels) noexcept {
    publishPeak(kCompressorPeakOffset + index * 2, levels.compressorInput);
    publishPeak(kCompressorPeakOffset + index * 2 + 1, levels.compressorOutput);
  }

  void publishPeak(std::size_t slot, float value) noexcept {
    auto previous = peaks_[slot].load(std::memory_order_relaxed);
    while (value > previous && !peaks_[slot].compare_exchange_weak(previous, value, std::memory_order_release,
                                                                   std::memory_order_relaxed)) {}
  }

  EqSpectrum* spectrumFor(std::size_t index) const noexcept {
    return index == spectrumChannel_ ? spectrumTap_ : nullptr;
  }

  // Efeitos do canal (ou do Master); o RTA do EQ aberto lê antes e depois do EQ dele.
  void processChannel(std::size_t index, float* left, float* right, std::size_t frames) noexcept {
    auto* tap = spectrumFor(index);
    if (effectsActive_[index]) {
      publishCompressor(index, effects_[index].process(left, right, frames, true, tap));
    } else if (tap) {
      tap->captureInput(left, right, frames);
      tap->append(left, right, frames);
    }
  }

  void renderSlice(float* left, float* right, std::size_t frames, float gainLinear) noexcept {
    std::fill_n(left_.data(), frames, 0.0f);
    std::fill_n(right_.data(), frames, 0.0f);
    bool any = false;
    for (std::size_t index = 0; index < kChannels; ++index) {
      auto& channel = channels_[index];
      advancePending(channel, frames);
      const bool tail = effectsActive_[index] && effects_[index].requiresSilentProcessing();
      if (!channelSounding(index) && !tail) {
        if (auto* tap = spectrumFor(index)) tap->append(nullptr, nullptr, frames);
        continue;
      }
      std::fill_n(channelLeft_.data(), frames, 0.0f);
      std::fill_n(channelRight_.data(), frames, 0.0f);
      if (channel.synth->hasActiveVoices()) channel.synth->renderAdd(channelLeft_.data(), channelRight_.data(), frames, kSoundFontGain);
      renderSamples(index, channelLeft_.data(), channelRight_.data(), frames);
      processChannel(index, channelLeft_.data(), channelRight_.data(), frames);
      addPanned(index, channelLeft_.data(), channelRight_.data(), left_.data(), right_.data(), frames);
      any = true;
    }
    const bool masterTail = effectsActive_[kMasterIndex] && effects_[kMasterIndex].requiresSilentProcessing();
    if (!any && !masterTail) {
      if (auto* tap = spectrumFor(kMasterIndex)) tap->append(nullptr, nullptr, frames);
      return;
    }
    processChannel(kMasterIndex, left_.data(), right_.data(), frames);
    std::fill_n(channelLeft_.data(), frames, 0.0f);
    std::fill_n(channelRight_.data(), frames, 0.0f);
    addPanned(kMasterIndex, left_.data(), right_.data(), channelLeft_.data(), channelRight_.data(), frames);
    for (std::size_t frame = 0; frame < frames; ++frame) {
      left[frame] += channelLeft_[frame] * gainLinear * kModuleTrimCompensation;
      right[frame] += channelRight_[frame] * gainLinear * kModuleTrimCompensation;
    }
  }

  double sampleRate_ = 48000.0;
  std::size_t maximumBlockFrames_ = 512;
  std::array<Channel, kChannels> channels_{};
  std::array<Mix, kChannels + 1> mix_{};
  std::array<Envelope, kChannels> envelopes_{};
  std::array<ModuleEffects, kChannels + 1> effects_{};
  std::array<bool, kChannels + 1> effectsActive_{};
  std::array<std::atomic<std::uint8_t>, kChannels> strikeMode_{};
  static constexpr float kMonoFadeMs = 30.0f;
  // Batidas anteriores da mesma nota que continuam soando junto com a nova (4 vozes por nota).
  static constexpr std::size_t kSameKeyPreviousStrikes = 3;
  static constexpr float kSameKeyFadeMs = 300.0f;
  EqSpectrum* spectrumTap_ = nullptr;
  std::size_t spectrumChannel_ = kChannels + 1;
  std::array<std::atomic<float>, kPeakCount> peaks_{};
  std::vector<std::unique_ptr<Sample>> sampleOwners_;
  std::mutex controlMutex_;
  RealtimeCommandQueue<Event, 512> events_{};
  RealtimeCommandQueue<EffectsUpdate, 64> effectUpdates_{};
  std::atomic<float> velocityDepth_{0.5f};
  std::atomic<std::uint32_t> velocityGeneration_{1};
  std::uint32_t appliedVelocityGeneration_ = 0;
  std::atomic<float> tempoTarget_{120.0f};
  float tempo_ = 120.0f;
  std::uint64_t voiceSerial_ = 0;
  std::vector<float> left_;
  std::vector<float> right_;
  std::vector<float> channelLeft_;
  std::vector<float> channelRight_;
};

} // namespace hook_keys
