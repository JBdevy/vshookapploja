// TinySoundFont's standard 64-sample control block avoids recalculating every
// envelope, filter and LFO for every voice on every sample. Hook Keys linearly
// interpolates the envelope gain inside that block (see tsf.h), so this keeps
// Note Off smooth without overrunning the audio callback on layered chords.
#define TSF_RENDER_EFFECTSAMPLEBLOCK 64
#include "ProgressiveSamples.hpp"
#define HOOK_KEYS_PROGRESSIVE_SF2
#define TSF_IMPLEMENTATION
#include "tsf.h"
#include "hook_keys/TinySoundFontExtensions.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include "hook_keys/Utf8File.hpp"

// LP4/HP4 rodam o mesmo estagio duas vezes (24 dB/oitava); LP2/HP2 usam um.
// Lowpass some perto do teto (nada a cortar acima); Highpass some perto do piso
// (nada a cortar abaixo). O filtro desliza ate a frequencia nova (tsf.h), e
// snap so vale no Note On, quando a voz ainda nao soou.
static void applyCutoffStages(tsf_voice& voice, const hook_keys::CutoffConfig& config,
    float frequency, float sampleRate, bool snap) noexcept {
  auto& cutoff = voice.hookCutoff;
  const bool highpass = hook_keys::filterKindIsHighpass(config.type);
  const float lowest = 20.0f / sampleRate;
  const float highest = std::min(19999.0f / sampleRate, 0.45f);
  const bool bypass = highpass ? frequency <= 20.5f : frequency >= 19999.0f;
  if (highpass != static_cast<bool>(cutoff.highpass) && cutoff.active) {
    cutoff.ic1[0] = cutoff.ic1[1] = cutoff.ic2[0] = cutoff.ic2[1] = 0;
    cutoff.primed = 0;
  }
  cutoff.highpass = highpass ? 1 : 0;
  cutoff.stages = hook_keys::filterKindIsFourPole(config.type) ? 2 : 1;
  cutoff.bypassAt = highpass ? lowest : highest;
  cutoff.wantBypass = bypass ? 1 : 0;
  cutoff.target = bypass ? cutoff.bypassAt : std::clamp(frequency / sampleRate, lowest, highest);
  if (snap) {
    cutoff.snap = 1;
    cutoff.active = bypass ? 0 : 1;
    cutoff.ic1[0] = cutoff.ic1[1] = cutoff.ic2[0] = cutoff.ic2[1] = 0;
  }
}

// level 0..1: 0 é o ponto mais fechado que o Depth permite, 1 é o Cutoff
// configurado (o comportamento de sempre quando o envelope está desligado).
static float filterEnvelopeFrequency(
    const hook_keys::CutoffConfig& config, float baseFrequency, float level) noexcept {
  const auto& envelope = config.envelope;
  if (!envelope.enabled || envelope.depthOctaves <= 0.0f) return baseFrequency;
  return baseFrequency * std::pow(2.0f, envelope.depthOctaves * (level - 1.0f));
}

static void configureVoiceCutoff(tsf_voice& voice, const hook_keys::CutoffConfig& config,
    float sampleRate, bool resetEnvelope) noexcept {
  if (resetEnvelope) {
    voice.hookFilterEnvLevel = 0.0f;
    voice.hookFilterEnvReachedPeak = 0;
  }
  const auto baseFrequency = config.frequencyForVelocity(voice.hookFilterVelocity);
  const auto frequency = filterEnvelopeFrequency(config, baseFrequency, voice.hookFilterEnvLevel);
  applyCutoffStages(voice, config, frequency, sampleRate, resetEnvelope);
}

void hook_keys_tsf_set_cutoff(tsf* synth, const hook_keys::CutoffConfig& config) noexcept {
  if (!synth) return;
  for (int i = 0; i < synth->voiceNum; ++i) {
    auto& voice = synth->voices[i];
    // false: uma mudança no Cutoff/Velocity não reinicia o envelope de quem
    // já está soando — só o Note On seguinte começa do zero.
    if (voice.playingPreset >= 0) configureVoiceCutoff(voice, config, synth->outSampleRate, false);
  }
}

void hook_keys_tsf_advance_filter_envelope(
    tsf* synth, const hook_keys::CutoffConfig& config, std::size_t frames, float sampleRate) noexcept {
  if (!synth || !config.envelope.enabled || config.envelope.depthOctaves <= 0.0f) return;
  const auto& envelope = config.envelope;
  const auto blockSeconds = static_cast<float>(frames) / sampleRate;
  const auto attackCoefficient = std::exp(-blockSeconds / std::max(envelope.attackMs * 0.001f, 0.001f));
  const auto decayCoefficient = std::exp(-blockSeconds / std::max(envelope.decayMs * 0.001f, 0.001f));
  const auto releaseCoefficient = std::exp(-blockSeconds / std::max(envelope.releaseMs * 0.001f, 0.001f));
  for (int i = 0; i < synth->voiceNum; ++i) {
    auto& voice = synth->voices[i];
    if (voice.playingPreset < 0) continue;
    const bool released = voice.ampenv.segment >= TSF_SEGMENT_RELEASE;
    float target = 0.0f;
    float coefficient = releaseCoefficient;
    if (!released) {
      if (!voice.hookFilterEnvReachedPeak) { target = 1.0f; coefficient = attackCoefficient; }
      else { target = envelope.sustain; coefficient = decayCoefficient; }
    }
    voice.hookFilterEnvLevel = target + (voice.hookFilterEnvLevel - target) * coefficient;
    if (!released && !voice.hookFilterEnvReachedPeak && voice.hookFilterEnvLevel >= 0.999f) {
      voice.hookFilterEnvLevel = 1.0f;
      voice.hookFilterEnvReachedPeak = 1;
    }
    const auto baseFrequency = config.frequencyForVelocity(voice.hookFilterVelocity);
    const auto frequency = baseFrequency * std::pow(2.0f, envelope.depthOctaves * (voice.hookFilterEnvLevel - 1.0f));
    applyCutoffStages(voice, config, frequency, sampleRate, false);
  }
}

bool hook_keys_tsf_note_on_with_auto_glide(tsf* synth, HookKeysGlideState& state,
    int channel, std::uint8_t note, float velocity, float milliseconds,
    const hook_keys::CutoffConfig* cutoff, std::uint8_t filterVelocity,
    hook_keys::GlideBehavior behavior) noexcept {
  if (!synth) return false;
  // Capture this Note On's generation before TinySoundFont increments it. This
  // lets every region/voice spawned by this exact note receive its own Auto
  // Glide without looking at any previously played note.
  const auto playIndex = synth->voicePlayIndex;
  if (!tsf_channel_note_on(synth, channel, note, velocity)) return false;
  // Auto starts one whole tone below; Portamento starts at the previous note
  // and has nothing to slide from on the first note.
  const bool glides = milliseconds > 0 && behavior.glidesAt(filterVelocity);
  const float startSemitones = !behavior.portamento ? -2.0f
      : state.lastNote >= 0 ? static_cast<float>(state.lastNote - note) : 0.0f;
  state.lastNote = note;
  const auto count = std::min(synth->voiceNum, static_cast<int>(state.voices.size()));
  for (int i = 0; i < count; ++i) {
    auto& voice = synth->voices[i];
    if (voice.playingPreset < 0 || voice.playingChannel != channel ||
        voice.playingKey != note || voice.playIndex != playIndex) continue;
    voice.hookFilterVelocity = filterVelocity;
    if (cutoff) configureVoiceCutoff(voice, *cutoff, synth->outSampleRate, true);
    auto& glide = state.voices[i];
    if (!glides || startSemitones == 0.0f) {
      glide = {};
      continue;
    }
    glide.playIndex = voice.playIndex;
    glide.startSemitones = startSemitones;
    glide.remaining = glide.total = std::max<std::uint32_t>(1,
        static_cast<std::uint32_t>(milliseconds * synth->outSampleRate / 1000.0f));
  }
  return true;
}

void hook_keys_tsf_set_min_attack(tsf* synth, float seconds) noexcept {
  if (synth) synth->hookMinAttackSeconds = seconds > 0.0f ? seconds : 0.0f;
}

void hook_keys_tsf_fade_note(tsf* synth, HookKeysGlideState& state,
    int channel, std::uint8_t note, float seconds) noexcept {
  if (!synth) return;
  const int samples = std::max(1, static_cast<int>(seconds * synth->outSampleRate));
  const auto count = std::min(synth->voiceNum, static_cast<int>(state.voices.size()));
  for (int i = 0; i < count; ++i) {
    auto& voice = synth->voices[i];
    if (voice.playingPreset < 0 || voice.playingChannel != channel || voice.playingKey != note) continue;
    voice.heldSustain = 0;
    auto& envelope = voice.ampenv;
    if (envelope.segment == TSF_SEGMENT_DONE) continue;
    // Já soltando mais rápido que isso: deixa como está.
    if (envelope.segment == TSF_SEGMENT_RELEASE && envelope.samplesUntilNextSegment <= samples) continue;
    envelope.segment = TSF_SEGMENT_RELEASE;
    envelope.segmentIsExponential = TSF_FALSE;
    envelope.samplesUntilNextSegment = samples;
    envelope.slope = -envelope.level / static_cast<float>(samples);
    state.voices[i] = {};
  }
}

void hook_keys_tsf_fade_channel(tsf* synth, HookKeysGlideState& state, int channel, float seconds) noexcept {
  if (!synth) return;
  const int samples = std::max(1, static_cast<int>(seconds * synth->outSampleRate));
  const auto count = std::min(synth->voiceNum, static_cast<int>(state.voices.size()));
  for (int i = 0; i < count; ++i) {
    auto& voice = synth->voices[i];
    if (voice.playingPreset < 0 || voice.playingChannel != channel) continue;
    voice.heldSustain = 0;
    auto& envelope = voice.ampenv;
    if (envelope.segment == TSF_SEGMENT_DONE) continue;
    if (envelope.segment == TSF_SEGMENT_RELEASE && envelope.samplesUntilNextSegment <= samples) continue;
    envelope.segment = TSF_SEGMENT_RELEASE;
    envelope.segmentIsExponential = TSF_FALSE;
    envelope.samplesUntilNextSegment = samples;
    envelope.slope = -envelope.level / static_cast<float>(samples);
    state.voices[i] = {};
  }
}

bool hook_keys_tsf_steal_oldest(tsf* synth, HookKeysGlideState& state, int channel) noexcept {
  if (!synth) return false;
  const auto count = std::min(synth->voiceNum, static_cast<int>(state.voices.size()));
  bool found = false;
  unsigned int oldest = 0;
  for (int i = 0; i < count; ++i) {
    const auto& voice = synth->voices[i];
    if (voice.playingPreset < 0 || voice.playingChannel != channel) continue;
    if (!found || voice.playIndex < oldest) { oldest = voice.playIndex; found = true; }
  }
  if (!found) return false;
  for (int i = 0; i < count; ++i) {
    auto& voice = synth->voices[i];
    if (voice.playingPreset < 0 || voice.playingChannel != channel || voice.playIndex != oldest) continue;
    voice.heldSustain = 0;
    tsf_voice_endquick(synth, &voice);
    state.voices[i] = {};
  }
  return true;
}

unsigned int hook_keys_tsf_next_play_index(const tsf* synth) noexcept {
  return synth ? synth->voicePlayIndex : 0;
}

void hook_keys_tsf_release_play_index(tsf* synth, int channel, unsigned int playIndex) noexcept {
  if (!synth) return;
  for (int i = 0; i < synth->voiceNum; ++i) {
    auto& voice = synth->voices[i];
    if (voice.playingPreset < 0 || voice.playingChannel != channel || voice.playIndex != playIndex ||
        voice.ampenv.segment >= TSF_SEGMENT_RELEASE) continue;
    voice.heldSustain = 0;
    tsf_voice_end(synth, &voice);
  }
}

void hook_keys_tsf_steal_note(tsf* synth, HookKeysGlideState& state,
    int channel, std::uint8_t note) noexcept {
  if (!synth) return;
  const auto count = std::min(synth->voiceNum, static_cast<int>(state.voices.size()));
  for (int i = 0; i < count; ++i) {
    auto& voice = synth->voices[i];
    if (voice.playingPreset < 0 || voice.playingChannel != channel || voice.playingKey != note) continue;
    // TinySoundFont's quick end is a 10 ms anti-click release and explicitly
    // bypasses a held sustain pedal for this stolen voice.
    voice.heldSustain = 0;
    tsf_voice_endquick(synth, &voice);
    state.voices[i] = {};
  }
}

void hook_keys_tsf_keep_key_strikes(tsf* synth, HookKeysGlideState& state,
    int channel, std::uint8_t note, std::size_t previous) noexcept {
  if (!synth) return;
  const auto count = std::min(synth->voiceNum, static_cast<int>(state.voices.size()));
  constexpr float kStrikeFadeSeconds = 0.3f;
  const int fadeSamples = std::max(1, static_cast<int>(kStrikeFadeSeconds * synth->outSampleRate));
  // Cada Note On do TSF dá o mesmo playIndex a todas as suas vozes: uma batida = um playIndex.
  // Voz já cortada (fim rápido ou a descida de 300 ms) não conta mais como batida.
  const auto alive = [&](const tsf_voice& voice) {
    return voice.playingPreset >= 0 && voice.playingChannel == channel && voice.playingKey == note &&
        !(voice.ampenv.segment == TSF_SEGMENT_RELEASE && voice.ampenv.parameters.release <= TSF_FASTRELEASETIME);
  };
  for (;;) {
    std::array<unsigned int, 32> strikes{};
    std::size_t strikeCount = 0;
    for (int i = 0; i < count; ++i) {
      const auto& voice = synth->voices[i];
      if (!alive(voice)) continue;
      const auto end = strikes.begin() + static_cast<std::ptrdiff_t>(strikeCount);
      if (std::find(strikes.begin(), end, voice.playIndex) == end && strikeCount < strikes.size()) {
        strikes[strikeCount++] = voice.playIndex;
      }
    }
    if (strikeCount <= previous) return;
    const auto oldest = *std::min_element(strikes.begin(), strikes.begin() + static_cast<std::ptrdiff_t>(strikeCount));
    for (int i = 0; i < count; ++i) {
      auto& voice = synth->voices[i];
      if (!alive(voice) || voice.playIndex != oldest) continue;
      // A batida mais antiga desce em reta por 300 ms, mesmo com o pedal pisado.
      voice.heldSustain = 0;
      auto& envelope = voice.ampenv;
      if (!(envelope.segment == TSF_SEGMENT_RELEASE && envelope.samplesUntilNextSegment <= fadeSamples)) {
        envelope.segment = TSF_SEGMENT_RELEASE;
        envelope.segmentIsExponential = TSF_FALSE;
        envelope.samplesUntilNextSegment = fadeSamples;
        envelope.slope = -envelope.level / static_cast<float>(fadeSamples);
      }
      // Marca de batida já cortada: sai da contagem e o pedal não a segura de volta. Release
      // 0 faria o TSF tratar a voz como livre e reaproveitá-la no meio da descida.
      envelope.parameters.release = TSF_FASTRELEASETIME;
      state.voices[i] = {};
    }
  }
}

void hook_keys_tsf_kill_released_voices(tsf* synth, HookKeysGlideState& state) noexcept {
  if (!synth) return;
  const auto count = std::min(synth->voiceNum, static_cast<int>(state.voices.size()));
  for (int i = 0; i < count; ++i) {
    auto& voice = synth->voices[i];
    if (voice.playingPreset < 0 || voice.ampenv.segment < TSF_SEGMENT_RELEASE) continue;
    tsf_voice_kill(&voice);
    state.voices[i] = {};
  }
}

bool hook_keys_tsf_legato_retune(tsf* synth, HookKeysGlideState& state,
    int channel, std::uint8_t oldNote, std::uint8_t newNote, float milliseconds,
    const hook_keys::CutoffConfig* cutoff, std::uint8_t filterVelocity,
    hook_keys::GlideBehavior behavior) noexcept {
  if (!synth) return false;
  bool found = false;
  const bool glides = milliseconds > 0.0f && behavior.glidesAt(filterVelocity);
  const auto count = std::min(synth->voiceNum, static_cast<int>(state.voices.size()));
  for (int i = 0; i < count; ++i) {
    auto& voice = synth->voices[i];
    if (voice.playingPreset < 0 || voice.playingChannel != channel || voice.playingKey != oldNote) continue;
    found = true;
    voice.playingKey = newNote;
    voice.hookFilterVelocity = filterVelocity;
    // false: legato não reinicia o envelope do Cutoff, só reaponta o alvo.
    if (cutoff) configureVoiceCutoff(voice, *cutoff, synth->outSampleRate, false);
    auto& glide = state.voices[i];
    if (!glides) {
      glide = {};
      tsf_voice_calcpitchratio(&voice, 0, synth->outSampleRate);
      continue;
    }
    glide.playIndex = voice.playIndex;
    glide.startSemitones = static_cast<float>(oldNote) - static_cast<float>(newNote);
    glide.remaining = glide.total = std::max<std::uint32_t>(1,
        static_cast<std::uint32_t>(milliseconds * synth->outSampleRate / 1000.0f));
  }
  if (found) state.lastNote = newNote;
  return found;
}

void hook_keys_tsf_render_glide(tsf* synth, HookKeysGlideState& state,
    float* output, int frames, bool enabled) noexcept {
  // Small fixed chunks keep portamento smooth without allocation in render.
  const auto count = std::min(synth->voiceNum, static_cast<int>(state.voices.size()));
  for (int offset = 0; offset < frames;) {
    const auto chunk = std::min(32, frames - offset);
    for (int i = 0; i < count; ++i) {
      auto& voice = synth->voices[i];
      auto& glide = state.voices[i];
      if (!glide.total) continue;
      if (voice.playingPreset < 0 || glide.playIndex != voice.playIndex) {
        glide = {};
        continue;
      }
      // Recompute base pitch every chunk so MIDI pitch bend remains additive.
      const auto& channel = synth->channels->channels[voice.playingChannel];
      const auto bend = channel.pitchWheel == 8192 ? channel.tuning
          : channel.pitchWheel / 16383.0f * channel.pitchRange * 2 - channel.pitchRange + channel.tuning;
      const auto shift = enabled ? glide.startSemitones * glide.remaining / glide.total : 0.0f;
      tsf_voice_calcpitchratio(&voice, bend + shift, synth->outSampleRate);
      if (!enabled || glide.remaining == 0) glide = {};
      else glide.remaining -= std::min(glide.remaining, static_cast<std::uint32_t>(chunk));
    }
    tsf_render_float(synth, output + offset * 2, chunk, 0);
    offset += chunk;
  }
}

extern "C" void hook_keys_tsf_set_volume_envelope(
    tsf* synth, float attackSeconds, float holdSeconds,
    float decaySeconds, float releaseSeconds, float sustain) noexcept {
  if (synth == nullptr || synth->presetNum <= 0) return;
  const auto safeSustain = sustain < 0.0f ? -1.0f : sustain > 1.0f ? 1.0f : sustain;
  synth->hookVolumeEnvelopeOverride = 1;
  synth->hookAttackSeconds = attackSeconds;
  synth->hookHoldSeconds = holdSeconds;
  synth->hookDecaySeconds = decaySeconds;
  synth->hookReleaseSeconds = releaseSeconds;
  synth->hookSustain = safeSustain;
  for (int index = 0; index < synth->voiceNum; ++index) {
    auto& voice = synth->voices[index];
    if (voice.playingPreset != 0) continue;
    if (safeSustain >= 0.0f) voice.ampenv.parameters.sustain = safeSustain;
    if (attackSeconds >= 0.0f) voice.ampenv.parameters.attack = attackSeconds;
    if (holdSeconds >= 0.0f) {
      voice.ampenv.parameters.hold = holdSeconds;
      voice.ampenv.parameters.keynumToHold = 0.0f;
    }
    if (decaySeconds >= 0.0f) {
      voice.ampenv.parameters.decay = decaySeconds;
      voice.ampenv.parameters.keynumToDecay = 0.0f;
    }
    if (releaseSeconds >= 0.0f) voice.ampenv.parameters.release = releaseSeconds;
  }
}

extern "C" void hook_keys_tsf_use_embedded_volume_envelope(tsf* synth) noexcept {
  if (synth == nullptr) return;
  // Nao reescrevemos vozes em andamento: cada uma ja esta no seu estagio de
  // envelope. O SF2 volta a comandar integralmente todo Note On seguinte.
  synth->hookVolumeEnvelopeOverride = 0;
}

extern "C" std::size_t hook_keys_tsf_sample_bytes(const tsf* synth) noexcept {
  if (synth == nullptr) return 0;
  if (synth->samplePages) return (*synth->samplePages)->sampleBytes();
  return static_cast<std::size_t>(synth->fontSampleCount) * sizeof(TSF_SAMPLE_TYPE);
}

tsf* hook_keys_tsf_open_partial(const char* path, bool warmAttacks, bool streamPads) noexcept {
  tsf* font = nullptr;
  try {
    using Samples = hook_keys::ProgressiveSamples;
    auto file = std::make_shared<Samples::File>(nullptr);
    file->handle = hook_keys::openUtf8File(path, "rb");
    if (!file->handle) return nullptr;
    tsf_stream stream{file->handle,
      [](void* f, void* dst, unsigned n) { return tsf_stream_stdio_read(static_cast<FILE*>(f), dst, n); },
      [](void* f, unsigned n) { return Samples::File::seek(static_cast<FILE*>(f), n, SEEK_CUR) == 0 ? 1 : 0; }};
    long long offset = -1;
    font = tsf_load_internal(&stream, &offset);
    if (!font) return nullptr;
    if (Samples::File::seek(file->handle, 0, SEEK_END) || Samples::File::position(file->handle) < offset + 2LL * font->fontSampleCount) {
      tsf_close(font); return nullptr;
    }
    auto samples = std::make_shared<Samples>(file, offset, font->fontSampleCount);
    if (streamPads) {
      std::vector<Samples::PadRegion> regions;
      if (font->presetNum > 0) {
        const auto& preset = font->presets[0];
        for (int i = 0; i < preset.regionNum; ++i) {
          const auto& region = preset.regions[i];
          if (region.offset >= region.end || region.end > font->fontSampleCount) continue;
          const bool loops = region.loop_mode != TSF_LOOPMODE_NONE && region.loop_start < region.loop_end;
          regions.push_back({region.offset, region.end, loops ? region.loop_start : 0u,
              loops ? region.loop_end : 0u});
        }
      }
      if (!samples->startPadStream(regions)) { tsf_close(font); return nullptr; }
      font->samplePages = new std::shared_ptr<Samples>(std::move(samples));
      return font;
    }
    std::vector<Samples::Attack> attacks;
    if (font->presetNum > 0) {
      // Every region of the program played by the module, across all keys
      // and velocity layers, contributes the beginning of its sample.
      const auto& preset = font->presets[0];
      for (int i = 0; i < preset.regionNum; ++i) {
        const auto& region = preset.regions[i];
        if (region.offset < region.end && region.end <= font->fontSampleCount)
          attacks.push_back({region.offset, region.end, region.loop_start,
              region.loop_mode == TSF_LOOPMODE_NONE ? 0u : region.loop_end});
      }
    }
    samples->prioritizeAttacks(attacks);
    if (warmAttacks && !samples->warmAttacks()) { tsf_close(font); return nullptr; }
    font->samplePages = new std::shared_ptr<Samples>(std::move(samples));
    return font;
  } catch (...) { tsf_close(font); return nullptr; }
}

std::shared_ptr<hook_keys::ProgressiveSamples> hook_keys_tsf_promote(tsf* synth) {
  if (!synth || !synth->samplePages) return {};
  auto pages = hook_keys::ProgressiveSamples::forPlayback(*synth->samplePages);
  *synth->samplePages = pages;
  return pages;
}
