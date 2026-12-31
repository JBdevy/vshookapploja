#include "hook_keys/NativeEngineRuntime.hpp"
#include "hook_keys/MetronomeClickData.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <bitset>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <system_error>
#include <thread>
#include "ProgressiveSamples.hpp"

#if defined(_MSC_VER) && (defined(_M_IX86) || defined(_M_X64))
#include <xmmintrin.h>
#endif

namespace hook_keys {

namespace {
// Posição com TinySoundFontModule próprio: todas menos o Synth.
constexpr bool hasSoundFontSlot(std::size_t index) noexcept {
  return index < kModuleCount && index != kSynthModule && playerHasModule(index);
}
} // namespace


namespace {
constexpr float kMasterLimiterCeiling = 0.97723722096f; // -0.2 dBFS
constexpr float kMasterLimiterReleaseSeconds = 0.08f;
// Os pads contínuos tocam uma única nota por vez. Reservar as mesmas 1024
// vozes dos módulos de timbre aumenta o custo e a memória de trabalho sem
// benefício, especialmente no Android/iOS.
constexpr int kPadMaximumVoices = 128;
// Tempo para o pad anterior desaparecer ao trocar ou parar o pad contínuo.
constexpr float kPadReleaseMs = 12000.0f;

void prepareRealtimeFloatingPoint() noexcept {
#if defined(_MSC_VER) && (defined(_M_IX86) || defined(_M_X64))
  // Recursive filters and long releases eventually reach denormal values.
  // Processing those values in hardware can suddenly become hundreds of times
  // slower and cause exactly the chord-dependent ticks heard at small buffers.
  thread_local const bool prepared = [] {
    _mm_setcsr(_mm_getcsr() | 0x8040u); // Flush-to-zero + denormals-are-zero.
    return true;
  }();
  static_cast<void>(prepared);
#elif defined(__i386__) || defined(__x86_64__)
  // Clang's Apple cross-target headers do not always expose _mm_getcsr and
  // _mm_setcsr even on x86_64. Read/write MXCSR directly so Intel macOS keeps
  // the realtime denormal protection without depending on those declarations.
  thread_local const bool prepared = [] {
    unsigned int control = 0;
    __asm__ __volatile__("stmxcsr %0" : "=m"(control));
    control |= 0x8040u;
    __asm__ __volatile__("ldmxcsr %0" : : "m"(control));
    return true;
  }();
  static_cast<void>(prepared);
#endif
}
} // namespace

#include "PresetSampleLoader.inc"

NativeEngineRuntime::NativeEngineRuntime(double sampleRate, std::size_t maximumBlockFrames)
    : sampleRate_(std::clamp(sampleRate, 8000.0, 384000.0)),
      maximumBlockFrames_(std::clamp<std::size_t>(maximumBlockFrames, 16, 8192)),
      organModule_(std::make_unique<OrganModule>(sampleRate_, maximumBlockFrames_)),
      layerScratch_(maximumBlockFrames_ * 32, 0.0f),
      stereoScratch_(maximumBlockFrames_ * 2, 0.0f),
      padLeftScratch_(maximumBlockFrames_, 0.0f),
      padRightScratch_(maximumBlockFrames_, 0.0f),
      tracks_(std::make_unique<TrackPlayer>(sampleRate_)) {
  const auto prepareClick = [this](const auto& sourceLeft, const auto& sourceRight,
                                   std::uint32_t sourceRate,
                                   std::vector<float>& outputLeft,
                                   std::vector<float>& outputRight) {
    const auto sourceFrames = sourceLeft.size();
    const auto outputFrames = static_cast<std::size_t>(std::ceil(
        static_cast<double>(sourceFrames) * sampleRate_ / static_cast<double>(sourceRate)));
    outputLeft.resize(outputFrames);
    outputRight.resize(outputFrames);
    const auto sourceStep = static_cast<double>(sourceRate) / sampleRate_;
    for (std::size_t frame = 0; frame < outputFrames; ++frame) {
      const auto position = std::min(static_cast<double>(sourceFrames - 1), frame * sourceStep);
      const auto first = static_cast<std::size_t>(position);
      const auto second = std::min(first + 1, sourceFrames - 1);
      const auto fraction = static_cast<float>(position - static_cast<double>(first));
      const auto interpolate = [first, second, fraction](const auto& samples) {
        const auto a = static_cast<float>(samples[first]) / 32768.0f;
        const auto b = static_cast<float>(samples[second]) / 32768.0f;
        return a + (b - a) * fraction;
      };
      outputLeft[frame] = interpolate(sourceLeft);
      outputRight[frame] = interpolate(sourceRight);
    }
  };
  prepareClick(embedded_metronome_click::kClick4Left, embedded_metronome_click::kClick4Right,
      embedded_metronome_click::kClick4SampleRate, metronomeClick4Left_, metronomeClick4Right_);
  prepareClick(embedded_metronome_click::kClick5Left, embedded_metronome_click::kClick5Right,
      embedded_metronome_click::kClick5SampleRate, metronomeClick5Left_, metronomeClick5Right_);
  masterLimiterRelease_ = 1.0f - std::exp(
      -1.0f / (static_cast<float>(sampleRate_) * kMasterLimiterReleaseSeconds));
  layers_.reserve(kMaximumPresetLayers);
  for (auto& pad : padModules_) {
    pad = std::make_unique<TinySoundFontModule>(
        sampleRate_, maximumBlockFrames_, kPadMaximumVoices);
  }
  layers_.push_back(createPresetLayer());
  controlLayer_ = renderLayer_ = layers_.back().get();
  sampleLoader_ = std::make_unique<SampleLoader>(*this);
}

bool NativeEngineRuntime::loadOrganVoice(std::size_t drawbarIndex, const char* utf8Path) noexcept {
  std::scoped_lock lock(soundFontMutex_);
  return !organModule_->suspended() && organModule_->loadVoice(drawbarIndex, utf8Path);
}

void NativeEngineRuntime::setOrganDrawbarPosition(std::size_t drawbarIndex, std::uint8_t position) noexcept {
  organModule_->setDrawbarPosition(drawbarIndex, position);
}

void NativeEngineRuntime::setOrganManualDrawbarPosition(
    std::size_t manual, std::size_t drawbarIndex, std::uint8_t position) noexcept {
  organModule_->setManualDrawbarPosition(manual, drawbarIndex, position);
}

void NativeEngineRuntime::setOrganManualInputs(std::uint8_t upperInput, std::uint8_t lowerInput) noexcept {
  organModule_->setManualInputs(upperInput, lowerInput);
}

bool NativeEngineRuntime::loadPadBank(std::size_t bankIndex, const char* utf8Path) noexcept {
  std::scoped_lock lock(soundFontMutex_);
  if (bankIndex >= padModules_.size() || utf8Path == nullptr || *utf8Path == '\0') return false;
  if (!padModules_[bankIndex]->loadStreamedPadBank(utf8Path)) return false;
  // Pads contínuos: ao parar ou trocar, a voz anterior some devagar enquanto o
  // próximo já entra. A queda do release é exponencial (cai rápido no começo),
  // então 5 s deixava um buraco entre um pad e o outro; com 12 s ela perde só
  // ~7 dB no 1º segundo e ~23 dB aos 3 s, tempo de sobra para o novo pad crescer.
  padModules_[bankIndex]->setReleaseOverride(kPadReleaseMs);
  return true;
}

bool NativeEngineRuntime::setPadNote(
    std::size_t bankIndex, std::uint8_t note, bool enabled, std::uint8_t velocity) noexcept {
  if (bankIndex >= padModules_.size() || note < 60 || note > 71) return false;
  RuntimeCommand command;
  command.kind = RuntimeCommand::Kind::padNote;
  command.midi.data1 = note;
  command.midi.data2 = enabled ? std::clamp<std::uint8_t>(velocity, 1, 127) : 0;
  command.midi.inputSlot = static_cast<std::uint8_t>(bankIndex);
  return runtimeCommands_.tryPush(command);
}

void NativeEngineRuntime::clearPerformanceMappings() noexcept {
  for (auto& mapping : performanceMappings_) mapping.store(0, std::memory_order_release);
}

void NativeEngineRuntime::setPerformanceMapping(
    std::uint8_t midiNote, std::uint8_t kind, std::uint8_t bankIndex,
    std::uint8_t itemIndex, std::uint8_t mode, float gainDb) noexcept {
  if (midiNote > 127) return;
  if (kind == 0 || kind > 2) {
    performanceMappings_[midiNote].store(0, std::memory_order_release);
    return;
  }
  const auto gainTenths = static_cast<std::uint32_t>(std::lround(
      std::clamp(std::isfinite(gainDb) ? gainDb : 0.0f, -90.0f, 6.0f) * 10.0f) + 900.0f);
  const auto packed = static_cast<std::uint32_t>(kind)
      | (static_cast<std::uint32_t>(bankIndex & 7u) << 2)
      | (static_cast<std::uint32_t>(itemIndex & 15u) << 5)
      | (static_cast<std::uint32_t>(mode & 3u) << 9)
      | (gainTenths << 11);
  performanceMappings_[midiNote].store(packed, std::memory_order_release);
}

bool NativeEngineRuntime::loadEffectSample(
    std::size_t sampleIndex, const float* stereoInterleaved,
    std::size_t frames, double sourceSampleRate) noexcept {
  if (sampleIndex >= effectSamples_.size() || stereoInterleaved == nullptr ||
      frames == 0 || !std::isfinite(sourceSampleRate) || sourceSampleRate <= 0.0) return false;
  try {
    auto sample = std::make_unique<EffectSample>();
    const auto outputFrames = std::max<std::size_t>(1, static_cast<std::size_t>(std::llround(
        static_cast<double>(frames) * sampleRate_ / sourceSampleRate)));
    sample->stereo.resize(outputFrames * 2);
    const auto step = sourceSampleRate / sampleRate_;
    for (std::size_t frame = 0; frame < outputFrames; ++frame) {
      const auto position = std::min(static_cast<double>(frames - 1), frame * step);
      const auto first = static_cast<std::size_t>(position);
      const auto second = std::min(first + 1, frames - 1);
      const auto fraction = static_cast<float>(position - static_cast<double>(first));
      for (std::size_t channel = 0; channel < 2; ++channel) {
        const auto a = stereoInterleaved[first * 2 + channel];
        const auto b = stereoInterleaved[second * 2 + channel];
        sample->stereo[frame * 2 + channel] = std::isfinite(a) && std::isfinite(b)
            ? a + (b - a) * fraction : 0.0f;
      }
    }
    auto* published = sample.get();
    std::scoped_lock lock(effectSampleMutex_);
    effectSampleOwners_.push_back(std::move(sample));
    effectSamples_[sampleIndex].store(published, std::memory_order_release);
    return true;
  } catch (...) {
    return false;
  }
}

void NativeEngineRuntime::clearEffectSample(std::size_t sampleIndex) noexcept {
  if (sampleIndex < effectSamples_.size()) {
    effectSamples_[sampleIndex].store(nullptr, std::memory_order_release);
    (void)triggerEffectSample(sampleIndex, false);
  }
}

bool NativeEngineRuntime::triggerEffectSample(
    std::size_t sampleIndex, bool enabled, float gainDb) noexcept {
  if (sampleIndex >= effectSamples_.size()) return false;
  RuntimeCommand command;
  command.kind = RuntimeCommand::Kind::effect;
  command.midi.data1 = static_cast<std::uint8_t>(sampleIndex);
  command.midi.data2 = enabled ? 127 : 0;
  command.value = std::clamp(std::isfinite(gainDb) ? gainDb : 0.0f, -90.0f, 6.0f);
  return runtimeCommands_.tryPush(command);
}

bool NativeEngineRuntime::setEffectSampleGain(std::size_t sampleIndex, float gainDb) noexcept {
  if (sampleIndex >= effectSamples_.size() || !std::isfinite(gainDb)) return false;
  RuntimeCommand command;
  command.kind = RuntimeCommand::Kind::effectGain;
  command.midi.data1 = static_cast<std::uint8_t>(sampleIndex);
  command.value = std::clamp(gainDb, -90.0f, 6.0f);
  return runtimeCommands_.tryPush(command);
}

void NativeEngineRuntime::setEffectOutput(
    float db, bool enabled, std::uint8_t channelStart, std::uint8_t channelCount) noexcept {
  effectOutputRoute_.store(static_cast<std::uint16_t>(
      static_cast<std::uint16_t>(std::min<std::uint8_t>(channelStart, 31))
      | (static_cast<std::uint16_t>(channelCount == 1 ? 1 : 2) << 8)), std::memory_order_release);
  effectGainLinear_.store(enabled && db > -90.0f
      ? std::pow(10.0f, std::clamp(db, -90.0f, 0.0f) / 20.0f) : 0.0f,
      std::memory_order_release);
}

void NativeEngineRuntime::setPadOutput(
    float db, bool enabled, std::uint8_t channelStart, std::uint8_t channelCount,
    float lowCutHz, float highCutHz) noexcept {
  const auto route = static_cast<std::uint16_t>(
      static_cast<std::uint16_t>(std::min<std::uint8_t>(channelStart, 31))
      | (static_cast<std::uint16_t>(channelCount == 1 ? 1 : 2) << 8));
  if (padOutputRoute_.exchange(route, std::memory_order_acq_rel) != route) {
    for (auto& peak : padPeaks_) peak.store(0.0f, std::memory_order_relaxed);
  }
  padGainLinear_.store(
      enabled && db > -90.0f ? std::pow(10.0f, std::clamp(db, -90.0f, 0.0f) / 20.0f) : 0.0f,
      std::memory_order_release);
  padLowCutHz_.store(std::clamp(lowCutHz, 20.0f, 20000.0f), std::memory_order_release);
  padHighCutHz_.store(std::clamp(highCutHz, 20.0f, 20000.0f), std::memory_order_release);
}

std::unique_ptr<NativeEngineRuntime::PresetLayer> NativeEngineRuntime::createPresetLayer() {
  auto layer = std::make_unique<PresetLayer>();
  for (std::size_t index = 0; index < layer->modules.size(); ++index) {
    if (!hasSoundFontSlot(index)) continue;
    // O limite publico de polifonia conta notas musicais, enquanto uma nota SF2
    // em camadas acende varias vozes de regiao la dentro. A folga interna e o
    // que mantem o roubo FIFO do motor como autoridade.
    layer->modules[index] = std::make_unique<TinySoundFontModule>(
        sampleRate_, maximumBlockFrames_, kHookKeysMaximumVoices);
  }
  // Felt: 128 vozes dão 64 notas (cada nota usa as duas amostras L/R) dentro dos 2 s da gravação.
  HookKeysEngine::SynthModules feltPointers{};
  for (std::size_t index = 0; index < layer->felts.size(); ++index) {
    if (!isSampleModule(index) || !playerHasModule(index)) continue;
    layer->felts[index] = std::make_unique<TinySoundFontModule>(sampleRate_, maximumBlockFrames_, 128);
    if (feltSource_ && feltSource_->hasShareableSoundFont()) (void)layer->felts[index]->copySoundFontFrom(*feltSource_);
    feltPointers[index] = layer->felts[index].get();
  }
  // Release Noise: cada nota solta usa duas amostras (L/R) de ~3 s; 128 vozes dão folga para acordes rápidos.
  HookKeysEngine::SynthModules releaseNoisePointers{};
  for (std::size_t index = 0; index < layer->releaseNoises.size(); ++index) {
    if (index >= 4 || !playerHasModule(index)) continue;
    layer->releaseNoises[index] = std::make_unique<TinySoundFontModule>(sampleRate_, maximumBlockFrames_, 128);
    if (releaseNoiseSource_ && releaseNoiseSource_->hasShareableSoundFont()) {
      (void)layer->releaseNoises[index]->copySoundFontFrom(*releaseNoiseSource_);
    }
    releaseNoisePointers[index] = layer->releaseNoises[index].get();
  }
  layer->synth = std::make_unique<CatSynthModule>(sampleRate_);
  EngineSettings settings;
  settings.sampleRate = sampleRate_;
  settings.maximumBlockFrames = maximumBlockFrames_;
  layer->engine = std::make_unique<HookKeysEngine>(modulePointers(layer->modules, layer->synth.get()), settings);
  layer->engine->setFeltSynths(feltPointers);
  layer->engine->setReleaseNoiseSynths(releaseNoisePointers);
  // O Synth não depende de SF2 e portanto já consegue produzir áudio assim
  // que o runtime nasce. Mantenha-o mudo até a interface enviar o estado do
  // módulo 8, como já acontece naturalmente com os módulos sem timbre.
  for (std::size_t index = 0; index < kModuleCount; ++index) {
    layer->configs[index].enabled = false;
    if (index == 6) layer->configs[index].effects.rotary.organRotor = true;
    layer->configs[index].polyphony = defaultModulePolyphony(index);
    (void)layer->engine->setModuleConfig(index, layer->configs[index]);
  }
  return layer;
}

NativeEngineRuntime::~NativeEngineRuntime() {
  recorder_.stop();
  sampleLoader_.reset();
  layers_.clear(); // caller has already stopped the audio callback
}

bool NativeEngineRuntime::beginPresetTransition(bool preserveConfig, bool deferEffects) noexcept {
  std::scoped_lock lock(configMutex_, soundFontMutex_);
  if (pendingTransitionLayer_ != nullptr) return true;
  collectLayersLocked();
  // Never steal/cut an audible older preset to make room. Fail safely if the
  // user holds voices across sixteen overlapping presets at once.
  if (layers_.size() >= kMaximumPresetLayers) return false;
  try {
    auto layer = createPresetLayer();
    for (std::size_t index = 0; index < layer->modules.size(); ++index) {
      if (layer->modules[index] && controlLayer_->modules[index]->hasShareableSoundFont() &&
          !layer->modules[index]->copySoundFontFrom(*controlLayer_->modules[index])) return false;
    }
    layer->pendingSamples = controlLayer_->pendingSamples;
    auto* next = layer.get();
    if (preserveConfig) {
      next->configs = controlLayer_->configs;
      next->synthConfig = controlLayer_->synthConfig;
      if (!next->synth->setConfig(next->synthConfig)) return false;
      for (std::size_t index = 0; index < kModuleCount; ++index) {
        const bool configured = deferEffects
            ? next->engine->setPreparedModuleConfig(index, next->configs[index])
            : next->engine->setModuleConfig(index, next->configs[index]);
        if (!configured) return false;
      }
    }
    previousSoundFontPaths_ = currentSoundFontPaths_;
    layers_.push_back(std::move(layer));
    previousControlLayer_ = controlLayer_;
    controlLayer_ = pendingTransitionLayer_ = next;
    return true;
  } catch (...) {
    return false;
  }
}

bool NativeEngineRuntime::commitPresetTransition() noexcept {
  std::scoped_lock lock(configMutex_);
  if (pendingTransitionLayer_ == nullptr) return true;
  RuntimeCommand command;
  command.kind = RuntimeCommand::Kind::transition;
  command.layer = pendingTransitionLayer_;
  if (!runtimeCommands_.tryPush(command)) return false;
  pendingTransitionLayer_ = nullptr;
  previousControlLayer_ = nullptr;
  updateSampleDemandLocked();
  return true;
}

void NativeEngineRuntime::cancelPresetTransition() noexcept {
  std::scoped_lock lock(configMutex_, soundFontMutex_);
  if (pendingTransitionLayer_ == nullptr) return;
  // A pending layer has never been published to the audio callback.
  const auto* discarded = pendingTransitionLayer_;
  controlLayer_ = previousControlLayer_;
  currentSoundFontPaths_.swap(previousSoundFontPaths_);
  pendingTransitionLayer_ = previousControlLayer_ = nullptr;
  layers_.erase(std::remove_if(layers_.begin(), layers_.end(),
      [discarded](const auto& layer) { return layer.get() == discarded; }), layers_.end());
}

bool NativeEngineRuntime::loadSoundFont(
    std::size_t moduleIndex, const char* utf8Path, bool prepareAttacksFirst) noexcept {
  // Parsing must never own configMutex_: mapped faders/OFF still respond while
  // a large SF2 loads. soundFontMutex_ pins the layer against reclamation.
  std::scoped_lock soundLock(soundFontMutex_);
  PresetLayer* layer;
  { std::scoped_lock configLock(configMutex_); layer = controlLayer_; }
  if (!hasSoundFontSlot(moduleIndex) || utf8Path == nullptr || *utf8Path == '\0') return false;
  const std::string path(utf8Path);
  try {
    std::shared_ptr<ProgressiveSamples> pages;
    if (seamlessPresetSwitching_ || prepareAttacksFirst) {
      const auto cached = sampleLoader_->sources.find(path);
      std::unique_ptr<TinySoundFontModule> cold;
      if (cached == sampleLoader_->sources.end()) cold = sampleLoader_->open(path);
      auto* source = cached == sampleLoader_->sources.end() ? cold.get() : cached->second.get();
      if (source) {
        pages = layer->modules[moduleIndex]->playBankSource(*source);
        if (!pages) return false;
      } else if (seamlessPresetSwitching_ || !layer->modules[moduleIndex]->loadFromFile(utf8Path)) {
        return false;
      }
    } else if (!layer->modules[moduleIndex]->loadFromFile(utf8Path)) return false;
    {
      std::scoped_lock configLock(configMutex_);
      layer->pendingSamples[moduleIndex] = std::move(pages);
      updateSampleDemandLocked();
    }
    currentSoundFontPaths_[moduleIndex] = path;
    enqueueCurrentExpression(layer);
    return true;
  } catch (...) { return false; }
}

bool NativeEngineRuntime::preloadSoundFont(const char* path) noexcept {
  try { return path && *path && sampleLoader_->prepare(path, 0, true); }
  catch (...) { return false; }
}

void NativeEngineRuntime::setPresetBankSounds(std::vector<std::string> paths, bool usesOrgan) {
  std::sort(paths.begin(), paths.end());
  paths.erase(std::unique(paths.begin(), paths.end()), paths.end());
  std::scoped_lock lock(soundFontMutex_);
  if (paths == sampleLoader_->bank && usesOrgan == sampleLoader_->bankUsesOrgan) return;
  sampleLoader_->bank = std::move(paths);
  sampleLoader_->bankUsesOrgan = usesOrgan;
  sampleLoader_->refreshLocked();
}

bool NativeEngineRuntime::registerOrganVoice(std::size_t index, const char* path) {
  if (index >= OrganModule::kDrawbarCount || !path || !*path) return false;
  std::scoped_lock lock(soundFontMutex_);
  sampleLoader_->organPaths[index] = path;
  sampleLoader_->refreshLocked();
  return true;
}

void NativeEngineRuntime::setLiteMode(bool enabled) noexcept {
  if (organModule_->suspended() == enabled) return;
  try {
    std::scoped_lock lock(configMutex_, soundFontMutex_);
    if (organModule_->suspended() == enabled) return;
    organModule_->setSuspended(enabled);
    if (enabled) {
      sampleLoader_->forgetOrganVoices();
      organModule_->unloadBankVoices();
    }
    sampleLoader_->refreshLocked();
    sampleLoader_->setOrganEnabled(!enabled && (pendingTransitionLayer_ ? previousControlLayer_ : controlLayer_)->configs[6].enabled);
  } catch (...) {}
}

void NativeEngineRuntime::updateSampleDemandLocked() noexcept {
  if (pendingTransitionLayer_) return;
  sampleLoader_->setOrganEnabled(!organModule_->suspended() && controlLayer_->configs[6].enabled);
  for (std::size_t i = 0; i < controlLayer_->pendingSamples.size(); ++i) {
    auto& pending = controlLayer_->pendingSamples[i];
    if (pending && controlLayer_->configs[i].enabled) sampleLoader_->finish(std::move(pending));
  }
}

bool NativeEngineRuntime::cloneSoundFont(
    std::size_t sourceModuleIndex, std::size_t targetModuleIndex) noexcept {
  std::scoped_lock lock(configMutex_, soundFontMutex_);
  const auto copied = hasSoundFontSlot(sourceModuleIndex) && hasSoundFontSlot(targetModuleIndex) &&
      sourceModuleIndex != targetModuleIndex &&
      controlLayer_->modules[targetModuleIndex]->copySoundFontFrom(*controlLayer_->modules[sourceModuleIndex]);
  if (copied) {
    currentSoundFontPaths_[targetModuleIndex] = currentSoundFontPaths_[sourceModuleIndex];
    controlLayer_->pendingSamples[targetModuleIndex] = controlLayer_->pendingSamples[sourceModuleIndex];
    updateSampleDemandLocked();
    enqueueCurrentExpression(controlLayer_);
  }
  return copied;
}

void NativeEngineRuntime::enqueueCurrentExpression(PresetLayer* layer) noexcept {
  if (layer == nullptr) return;
  for (std::size_t slot = 0; slot < currentExpression_.size(); ++slot) {
    const auto input = static_cast<std::uint8_t>(slot);
    const auto modulation = currentExpression_[slot].modulation.load(std::memory_order_acquire);
    const auto pitch = currentExpression_[slot].pitch.load(std::memory_order_acquire);
    for (std::uint8_t channel = 0; channel < 16; ++channel) {
      const auto sustain = currentExpression_[slot].sustain[channel].load(std::memory_order_acquire);
      if (sustain >= 0) (void)layer->engine->enqueueMidi(
          {static_cast<std::uint8_t>(0xb0 | channel), 64, static_cast<std::uint8_t>(sustain), input, 0});
    }
    if (modulation >= 0) (void)layer->engine->enqueueMidi(
        {0xb0, 1, static_cast<std::uint8_t>(modulation), input, 0});
    if (pitch >= 0) (void)layer->engine->enqueueMidi(
        {0xe0, static_cast<std::uint8_t>(pitch & 127), static_cast<std::uint8_t>(pitch >> 7), input, 0});
  }
}

void NativeEngineRuntime::unloadSoundFont(std::size_t moduleIndex) noexcept {
  std::scoped_lock lock(configMutex_, soundFontMutex_);
  if (hasSoundFontSlot(moduleIndex)) {
    controlLayer_->modules[moduleIndex]->unload();
    currentSoundFontPaths_[moduleIndex].clear();
    controlLayer_->pendingSamples[moduleIndex].reset();
  }
}

void NativeEngineRuntime::setSeamlessPresetSwitching(
    bool enabled, std::size_t cacheBudgetBytes) noexcept {
  try {
    std::scoped_lock lock(soundFontMutex_);
    const auto budget = cacheBudgetBytes ? std::min(cacheBudgetBytes, kDefaultSoundFontCacheBytes) : kDefaultSoundFontCacheBytes;
    if (seamlessPresetSwitching_ == enabled && sampleLoader_->budget == budget) return;
    sampleLoader_->budget = budget;
    seamlessPresetSwitching_ = enabled;
    sampleLoader_->refreshLocked();
  } catch (...) {}
}

void NativeEngineRuntime::collectRetiredSoundFonts() noexcept {
  std::scoped_lock lock(configMutex_, soundFontMutex_);
  collectLayersLocked();
  organModule_->collectRetired();
  for (auto& pad : padModules_) pad->collectRetiredSoundFonts();
  for (const auto& layer : layers_) {
    for (auto& module : layer->modules) {
      if (module) module->collectRetiredSoundFonts();
    }
  }
}

void NativeEngineRuntime::collectLayersLocked() noexcept {
  PresetLayer* retired = nullptr;
  while (retiredLayers_.tryPop(retired)) {
    layers_.erase(std::remove_if(layers_.begin(), layers_.end(),
        [retired](const auto& layer) { return layer.get() == retired; }), layers_.end());
  }
}

bool NativeEngineRuntime::sendMidi(
    std::uint8_t inputSlot,
    std::uint8_t status,
    std::uint8_t data1,
    std::uint8_t data2,
    std::uint64_t timestampNanoseconds) noexcept {
  if (!midiInputEnabled_.load(std::memory_order_acquire)) return true;
  const auto messageType = status & 0xf0;
  // Canal 10 pertence exclusivamente a Pads/FX. A decisão é feita aqui, na
  // thread MIDI nativa; a WebView recebe depois apenas a cópia para desenhar.
  if ((status & 0x0f) == 9 && (messageType == 0x80 || messageType == 0x90)) {
    if (data1 > 127 || data2 > 127) return false;
    const auto mapping = performanceMappings_[data1].load(std::memory_order_acquire);
    if (mapping == 0) return true;
    RuntimeCommand command;
    command.kind = RuntimeCommand::Kind::performance;
    command.midi = {status, data1, data2, inputSlot, timestampNanoseconds};
    command.packed = mapping;
    return runtimeCommands_.tryPush(command);
  }
  if (inputSlot >= kRoutableMidiInputCount || data1 > 127 || data2 > 127) return false;
  if (messageType == 0xc0 && compatibilityMode_.load(std::memory_order_acquire)) return true;
  // MIDI Learn applies mapped controls through parameter setters. Only the
  // modulation wheel and sustain pedal also go directly to the instruments.
  if (messageType == 0xb0 && data1 != 1 && data1 != 64) return true;
  if (messageType == 0xb0 && data1 == 64) {
    currentExpression_[inputSlot].sustain[status & 15].store(data2, std::memory_order_release);
  } else if (messageType == 0xb0 && data1 == 1) {
    currentExpression_[inputSlot].modulation.store(data2, std::memory_order_release);
  } else if (messageType == 0xe0) {
    currentExpression_[inputSlot].pitch.store(data1 | (data2 << 7), std::memory_order_release);
  }
  RuntimeCommand command;
  command.midi = {status, data1, data2, inputSlot, timestampNanoseconds};
  return runtimeCommands_.tryPush(command);
}

void NativeEngineRuntime::setMidiInputEnabled(bool enabled) noexcept {
  midiInputEnabled_.store(false, std::memory_order_release);
  stopAllNotes();
  midiInputEnabled_.store(enabled, std::memory_order_release);
}

bool NativeEngineRuntime::setModuleConfig(std::size_t moduleIndex, ModuleConfig config) noexcept {
  if (moduleIndex >= kModuleCount) return false;
  std::scoped_lock lock(configMutex_);
  // Effects and the velocity limits arrive through their own commands.
  config.effects = controlLayer_->configs[moduleIndex].effects;
  config.nativeArpeggiator = controlLayer_->configs[moduleIndex].nativeArpeggiator;
  // Pontos livres, Pedal Noise e Release Noise chegam pela performance.
  config.velocityCurveInputs = controlLayer_->configs[moduleIndex].velocityCurveInputs;
  config.pedalNoise = controlLayer_->configs[moduleIndex].pedalNoise;
  config.pedalNoiseDb = controlLayer_->configs[moduleIndex].pedalNoiseDb;
  config.releaseNoise = controlLayer_->configs[moduleIndex].releaseNoise;
  config.releaseNoiseDb = controlLayer_->configs[moduleIndex].releaseNoiseDb;
  config.felt = controlLayer_->configs[moduleIndex].felt;
  config.feltDb = controlLayer_->configs[moduleIndex].feltDb;
  config.sameKeyMode = controlLayer_->configs[moduleIndex].sameKeyMode;
  config.rePedaling = controlLayer_->configs[moduleIndex].rePedaling;
  // O Amp (% e curva do amplificador) também chega pela performance ou por setModuleAmp.
  config.velocityAmpDepth = controlLayer_->configs[moduleIndex].velocityAmpDepth;
  config.ampVelocityCurve = controlLayer_->configs[moduleIndex].ampVelocityCurve;
  config.ampVelocityInputs = controlLayer_->configs[moduleIndex].ampVelocityInputs;
  config.velocityIgnoreAbove = controlLayer_->configs[moduleIndex].velocityIgnoreAbove;
  config.velocityIgnoreBelow = controlLayer_->configs[moduleIndex].velocityIgnoreBelow;
  config.velocityCeiling = controlLayer_->configs[moduleIndex].velocityCeiling;
  // Tuner e Trs chegam por setModulePitch.
  config.tuningSemitones = controlLayer_->configs[moduleIndex].tuningSemitones;
  config.transposeSemitones = controlLayer_->configs[moduleIndex].transposeSemitones;
  if (moduleIndex == 6) {
    config.noVelocitySensitivity = true;
    config.velocityIgnoreAbove = 127;
    config.velocityIgnoreBelow = 0;
    config.velocityCeiling = 127;
  }
  config.normalize();
  if (!controlLayer_->engine->setPreparedModuleConfig(moduleIndex, config)) return false;
  controlLayer_->configs[moduleIndex] = config;
  updateSampleDemandLocked();
  return true;
}

bool NativeEngineRuntime::setModuleGainDb(std::size_t moduleIndex, float db) noexcept {
  if (moduleIndex >= kModuleCount) return false;
  std::scoped_lock lock(configMutex_);
  // O fader dos módulos vai até 0 dB.
  const float safeDb = std::isfinite(db) ? std::clamp(db, -90.0f, 0.0f) : 0.0f;
  controlLayer_->configs[moduleIndex].gainLinear = safeDb <= -90.0f
      ? 0.0f : std::pow(10.0f, safeDb / 20.0f);
  return controlLayer_->engine->setPreparedModuleConfig(moduleIndex, controlLayer_->configs[moduleIndex]);
}

bool NativeEngineRuntime::setTranceGate(std::size_t moduleIndex, ModuleEffectsConfig::TranceGateConfig config) noexcept {
  if (moduleIndex >= kModuleCount) return false;
  for (float value : {config.beatMultiplier, config.measureBeats, config.gate,
      config.depth, config.attackMs, config.releaseMs, config.swing}) {
    if (!std::isfinite(value)) return false;
  }
  std::scoped_lock lock(configMutex_);
  config.normalize();
  auto next = controlLayer_->configs[moduleIndex];
  next.effects.tranceGate = config;
  if (!controlLayer_->engine->setPreparedModuleConfig(moduleIndex, next)) return false;
  controlLayer_->configs[moduleIndex] = next;
  return true;
}

bool NativeEngineRuntime::setModuleEffects(
    std::size_t moduleIndex, ModuleEffectsConfig effects) noexcept {
  if (moduleIndex >= kModuleCount) return false;
  std::scoped_lock lock(configMutex_);
  effects.normalize();
  if (moduleIndex == 6) {
    effects.cutoff.enabled = false;
    effects.loFi.enabled = false;
    effects.rotary.organRotor = true;
  }
  effects.tranceGate = controlLayer_->configs[moduleIndex].effects.tranceGate;
  // O Limiter do Gain chega pelo seu próprio comando.
  effects.gainLimiterEnabled = controlLayer_->configs[moduleIndex].effects.gainLimiterEnabled;
  // O Low Cut do módulo chega por setModulePitch.
  effects.lowCutHz = controlLayer_->configs[moduleIndex].effects.lowCutHz;
  // Wah, Phaser e Amp chegam por setModuleStompEffects.
  effects.wah = controlLayer_->configs[moduleIndex].effects.wah;
  effects.phaser = controlLayer_->configs[moduleIndex].effects.phaser;
  effects.amp = controlLayer_->configs[moduleIndex].effects.amp;
  controlLayer_->configs[moduleIndex].effects = effects;
  return controlLayer_->engine->setModuleConfig(moduleIndex, controlLayer_->configs[moduleIndex]);
}

bool NativeEngineRuntime::setModulePerformance(std::size_t moduleIndex, ModuleConfig config) noexcept {
  if (moduleIndex >= kModuleCount) return false;
  std::scoped_lock lock(configMutex_);
  const auto& previous = controlLayer_->configs[moduleIndex];
  config.effects = previous.effects;
  config.nativeArpeggiator = previous.nativeArpeggiator;
  config.enabled = previous.enabled;
  config.gainLinear = previous.gainLinear;
  config.tuningSemitones = previous.tuningSemitones;
  config.transposeSemitones = previous.transposeSemitones;
  if (moduleIndex == 6) {
    config.noVelocitySensitivity = true;
    config.velocityIgnoreAbove = 127; config.velocityIgnoreBelow = 0; config.velocityCeiling = 127;
    config.mono = false; config.legato = false;
    config.pedalNoise = false;
  }
  // Release Noise só existe nos quatro primeiros módulos.
  if (moduleIndex >= 4) config.releaseNoise = false;
  // Felt: só nos módulos de timbre (SF2).
  if (!isSampleModule(moduleIndex)) config.felt = false;
  config.feltDb = std::isfinite(config.feltDb) ? std::clamp(config.feltDb, -40.0f, 12.0f) : -14.0f;
  config.normalize();
  if (!controlLayer_->engine->setPreparedModuleConfig(moduleIndex, config)) return false;
  controlLayer_->configs[moduleIndex] = config;
  return true;
}

bool NativeEngineRuntime::setNativeArpeggiator(std::size_t moduleIndex, NativeArpeggiatorConfig config) noexcept {
  if (moduleIndex >= kModuleCount || (moduleIndex == 6 && config.enabled) || !config.valid()) return false;
  std::scoped_lock lock(configMutex_);
  auto next = controlLayer_->configs[moduleIndex];
  next.nativeArpeggiator = config;
  next.effects.autoFader = {config.enabled && config.autoFaderEnabled, config.autoFaderBeats, config.autoFaderDepthDb};
  if (!controlLayer_->engine->setPreparedModuleConfig(moduleIndex, next)) return false;
  controlLayer_->configs[moduleIndex] = next;
  return true;
}

bool NativeEngineRuntime::setModuleEqualizer(std::size_t moduleIndex, EqConfig equalizer) noexcept {
  if (moduleIndex >= kModuleCount) return false;
  for (const auto& band : equalizer.bands) {
    if (!std::isfinite(band.frequencyHz) || !std::isfinite(band.gainDb) ||
        !std::isfinite(band.quality) || static_cast<unsigned>(band.type) > 4) return false;
  }
  equalizer.normalize();
  std::scoped_lock lock(configMutex_);
  auto next = controlLayer_->configs[moduleIndex];
  // A band edit must not reconstruct/reset Rotary, Reverb, Pulse or routing.
  next.effects.equalizer = equalizer;
  if (!controlLayer_->engine->setPreparedModuleConfig(moduleIndex, next)) return false;
  controlLayer_->configs[moduleIndex] = next;
  return true;
}

bool NativeEngineRuntime::setModuleTone(std::size_t moduleIndex, CutoffConfig cutoff, float inputGainDb) noexcept {
  if (moduleIndex >= kModuleCount || (moduleIndex == 6 && cutoff.enabled) ||
      static_cast<unsigned>(cutoff.type) > 3 || !std::isfinite(inputGainDb)) return false;
  for (const auto value : {cutoff.frequencyHz, cutoff.envelope.attackMs, cutoff.envelope.decayMs,
      cutoff.envelope.sustain, cutoff.envelope.releaseMs, cutoff.envelope.depthOctaves}) {
    if (!std::isfinite(value)) return false;
  }
  cutoff.normalize();
  std::scoped_lock lock(configMutex_);
  auto next = controlLayer_->configs[moduleIndex];
  next.effects.cutoff = cutoff;
  next.effects.inputGainDb = std::clamp(inputGainDb, -36.0f, 12.0f);
  if (!controlLayer_->engine->setPreparedModuleConfig(moduleIndex, next)) return false;
  controlLayer_->configs[moduleIndex] = next;
  return true;
}

bool NativeEngineRuntime::setModuleGainLimiter(std::size_t moduleIndex, bool enabled) noexcept {
  if (moduleIndex >= kModuleCount) return false;
  std::scoped_lock lock(configMutex_);
  auto next = controlLayer_->configs[moduleIndex];
  if (next.effects.gainLimiterEnabled == enabled) return true;
  next.effects.gainLimiterEnabled = enabled;
  if (!controlLayer_->engine->setPreparedModuleConfig(moduleIndex, next)) return false;
  controlLayer_->configs[moduleIndex] = next;
  return true;
}

bool NativeEngineRuntime::setModuleAmp(std::size_t moduleIndex, float velocityAmpDepth,
    const std::array<std::uint8_t, 5>& curve) noexcept {
  if (moduleIndex >= kModuleCount || !std::isfinite(velocityAmpDepth)) return false;
  std::scoped_lock lock(configMutex_);
  auto next = controlLayer_->configs[moduleIndex];
  next.velocityAmpDepth = std::clamp(velocityAmpDepth, 0.0f, 1.0f);
  for (std::size_t index = 0; index < curve.size(); ++index) {
    next.ampVelocityCurve[index] = std::min<std::uint8_t>(127, curve[index]);
  }
  // Os pontos livres do Amp chegam por setModuleVelocityInputs (ou pela performance).
  next.normalize();
  if (!controlLayer_->engine->setPreparedModuleConfig(moduleIndex, next)) return false;
  controlLayer_->configs[moduleIndex] = next;
  return true;
}

bool NativeEngineRuntime::setModuleVelocityInputs(std::size_t moduleIndex,
    const std::array<std::uint8_t, 5>& velocityInputs, const std::array<std::uint8_t, 5>& ampInputs) noexcept {
  if (moduleIndex >= kModuleCount) return false;
  std::scoped_lock lock(configMutex_);
  auto next = controlLayer_->configs[moduleIndex];
  next.velocityCurveInputs = velocityInputs;
  next.ampVelocityInputs = ampInputs;
  next.normalize();
  if (next.velocityCurveInputs == controlLayer_->configs[moduleIndex].velocityCurveInputs
      && next.ampVelocityInputs == controlLayer_->configs[moduleIndex].ampVelocityInputs) return true;
  if (!controlLayer_->engine->setPreparedModuleConfig(moduleIndex, next)) return false;
  controlLayer_->configs[moduleIndex] = next;
  return true;
}

bool NativeEngineRuntime::loadFeltSoundFont(const char* utf8Path) noexcept {
  if (utf8Path == nullptr || *utf8Path == '\0') return false;
  try {
    {
      std::scoped_lock lock(soundFontMutex_);
      auto source = std::make_unique<TinySoundFontModule>(sampleRate_, maximumBlockFrames_, 128);
      if (!source->loadFromFile(utf8Path)) return false;
      feltSource_ = std::move(source);
      // As camadas já criadas (a atual e as que ainda tocam) ganham o mesmo banco.
      for (auto& layer : layers_) {
        for (auto& felt : layer->felts) {
          if (felt) (void)felt->copySoundFontFrom(*feltSource_);
        }
      }
    }
    // O Release Noise mora na mesma pasta (fora do lock acima); sem ele o motor usa o barulho gravado interno.
    namespace fs = std::filesystem;
    const auto sibling = fs::u8path(utf8Path).parent_path() / "ReleaseNoise.sf2";
    std::error_code error;
    if (fs::is_regular_file(sibling, error)) (void)loadReleaseNoiseSoundFont(sibling.u8string().c_str());
    return true;
  } catch (...) { return false; }
}

bool NativeEngineRuntime::loadReleaseNoiseSoundFont(const char* utf8Path) noexcept {
  if (utf8Path == nullptr || *utf8Path == '\0') return false;
  try {
    std::scoped_lock lock(soundFontMutex_);
    auto source = std::make_unique<TinySoundFontModule>(sampleRate_, maximumBlockFrames_, 128);
    if (!source->loadFromFile(utf8Path)) return false;
    releaseNoiseSource_ = std::move(source);
    for (auto& layer : layers_) {
      for (auto& noise : layer->releaseNoises) {
        if (noise) (void)noise->copySoundFontFrom(*releaseNoiseSource_);
      }
    }
    return true;
  } catch (...) { return false; }
}

bool NativeEngineRuntime::setModuleNoise(std::size_t moduleIndex, bool pedalNoise, float pedalNoiseDb,
    bool releaseNoise, float releaseNoiseDb, bool felt, float feltDb, std::uint8_t sameKeyMode, bool rePedaling) noexcept {
  if (moduleIndex >= kModuleCount || !std::isfinite(pedalNoiseDb) || !std::isfinite(releaseNoiseDb) ||
      !std::isfinite(feltDb)) return false;
  std::scoped_lock lock(configMutex_);
  auto next = controlLayer_->configs[moduleIndex];
  // Organ e Synth não têm pedal; o Release Noise é só dos quatro primeiros módulos.
  next.pedalNoise = pedalNoise && isSampleModule(moduleIndex);
  next.pedalNoiseDb = std::clamp(pedalNoiseDb, -40.0f, 12.0f);
  next.releaseNoise = releaseNoise && moduleIndex < 4;
  next.releaseNoiseDb = std::clamp(releaseNoiseDb, -40.0f, 12.0f);
  next.felt = felt && isSampleModule(moduleIndex);
  next.feltDb = std::clamp(feltDb, -40.0f, 12.0f);
  next.sameKeyMode = std::min<std::uint8_t>(sameKeyMode, 2);
  next.rePedaling = rePedaling;
  next.normalize();
  if (!controlLayer_->engine->setPreparedModuleConfig(moduleIndex, next)) return false;
  controlLayer_->configs[moduleIndex] = next;
  return true;
}

bool NativeEngineRuntime::setModulePitch(std::size_t moduleIndex, float tuningSemitones, int transposeSemitones,
    float lowCutHz) noexcept {
  if (moduleIndex >= kModuleCount || !std::isfinite(tuningSemitones) || !std::isfinite(lowCutHz)) return false;
  std::scoped_lock lock(configMutex_);
  auto next = controlLayer_->configs[moduleIndex];
  next.tuningSemitones = std::clamp(tuningSemitones, -12.0f, 12.0f);
  next.transposeSemitones = static_cast<std::int8_t>(std::clamp(transposeSemitones, -12, 12));
  next.effects.lowCutHz = std::clamp(lowCutHz, ModuleEffectsConfig::kLowCutOffHz, ModuleEffectsConfig::kLowCutMaxHz);
  if (next.tuningSemitones == controlLayer_->configs[moduleIndex].tuningSemitones
      && next.transposeSemitones == controlLayer_->configs[moduleIndex].transposeSemitones
      && next.effects.lowCutHz == controlLayer_->configs[moduleIndex].effects.lowCutHz) return true;
  if (!controlLayer_->engine->setPreparedModuleConfig(moduleIndex, next)) return false;
  controlLayer_->configs[moduleIndex] = next;
  return true;
}

bool NativeEngineRuntime::setModuleEnabledMask(std::uint16_t mask) noexcept {
  std::scoped_lock lock(configMutex_);
  if (!controlLayer_->engine->setModuleEnabledMask(mask)) return false;
  for (std::size_t index = 0; index < kModuleCount; ++index) {
    controlLayer_->configs[index].enabled = (mask & (1u << index)) != 0;
  }
  updateSampleDemandLocked();
  return true;
}

bool NativeEngineRuntime::setModuleReverb(std::size_t moduleIndex, bool enabled,
    std::uint8_t impulse, float mix, float tail, float lowCutHz, float mod) noexcept {
  if (moduleIndex >= kModuleCount || impulse >= ReverbConfig::kImpulseCount || !std::isfinite(mix) || !std::isfinite(tail)) return false;
  tail = std::clamp(tail, 0.1f, 1.0f);
  // Pin the layer on the control thread, but release configMutex_ while the
  // FFT/IR is built. Faders, EQ and meters need not wait for that preparation.
  std::scoped_lock soundLock(soundFontMutex_);
  PresetLayer* layer;
  { std::scoped_lock configLock(configMutex_); layer = controlLayer_; }
  if (enabled && !layer->engine->prepareModuleReverb(moduleIndex, impulse, tail)) return false;
  ReverbConfig previous;
  {
    std::scoped_lock configLock(configMutex_);
    auto next = layer->configs[moduleIndex];
    previous = next.effects.reverb;
    next.effects.reverb.enabled = enabled;
    next.effects.reverb.impulse = impulse;
    next.effects.reverb.mix = std::clamp(mix, 0.0f, 1.0f);
    next.effects.reverb.tail = tail;
    // lowCutHz < 0 mantém o Low Cut atual (chamadas antigas não o enviam).
    if (lowCutHz >= 0.0f) next.effects.reverb.lowCutHz = lowCutHz;
    if (mod >= 0.0f) next.effects.reverb.mod = mod; // < 0 mantém o atual
    next.effects.reverb.normalize();
    if (layer->engine->setPreparedModuleConfig(moduleIndex, next)) {
      layer->configs[moduleIndex] = next;
      return true;
    }
  }
  // A full command queue must not leave only the rejected IR in the cache.
  // Restore the accepted version on this worker, outside the UI config lock.
  if (previous.enabled) (void)layer->engine->prepareModuleReverb(moduleIndex, previous.impulse, previous.tail);
  return false;
}

bool NativeEngineRuntime::setModuleDelay(std::size_t moduleIndex, DelayConfig delay) noexcept {
  if (moduleIndex >= kModuleCount || !std::isfinite(delay.delayMs) ||
      !std::isfinite(delay.beatMultiplier) || !std::isfinite(delay.feedback) ||
      !std::isfinite(delay.mix)) return false;
  delay.normalize();
  // Allocate on the control worker, without holding the UI configuration lock.
  std::scoped_lock soundLock(soundFontMutex_);
  PresetLayer* layer;
  { std::scoped_lock configLock(configMutex_); layer = controlLayer_; }
  if (delay.enabled && !layer->engine->prepareModuleDelay(moduleIndex)) return false;
  std::scoped_lock configLock(configMutex_);
  auto next = layer->configs[moduleIndex];
  next.effects.delay = delay;
  if (!layer->engine->setPreparedModuleConfig(moduleIndex, next)) return false;
  layer->configs[moduleIndex] = next;
  return true;
}

bool NativeEngineRuntime::setModuleSoundEffects(std::size_t moduleIndex,
    CompressorConfig compressor, ChorusConfig chorus, LoFiConfig vibes) noexcept {
  if (moduleIndex >= kModuleCount || (moduleIndex == 6 && (compressor.enabled || vibes.enabled))) return false;
  for (float value : {compressor.thresholdDb, compressor.ratio, compressor.attackMs,
      compressor.releaseMs, compressor.outputGainDb, compressor.mix, chorus.rateHz,
      chorus.depth, chorus.mix, vibes.rateHz, vibes.amountSemitones, vibes.noiseGainDb}) {
    if (!std::isfinite(value)) return false;
  }
  compressor.normalize();
  chorus.normalize();
  vibes.normalize();
  std::scoped_lock lock(configMutex_);
  auto next = controlLayer_->configs[moduleIndex];
  next.effects.compressor = compressor;
  next.effects.chorus = chorus;
  next.effects.loFi = vibes;
  // These processors are prepared at engine creation. No IR rebuilding,
  // delay allocation, or overwrite of Rotary/EQ/Pulse while dragging a knob.
  if (!controlLayer_->engine->setPreparedModuleConfig(moduleIndex, next)) return false;
  controlLayer_->configs[moduleIndex] = next;
  return true;
}

bool NativeEngineRuntime::setModuleStompEffects(std::size_t moduleIndex,
    WahConfig wah, PhaserConfig phaser, AmpConfig amp) noexcept {
  if (moduleIndex >= kModuleCount) return false;
  for (float value : {wah.rateHz, wah.depth, wah.resonance, wah.envelope, wah.mix,
      phaser.rateHz, phaser.depth, phaser.feedback, phaser.mix,
      amp.drive, amp.tone, amp.levelDb, amp.mix}) {
    if (!std::isfinite(value)) return false;
  }
  wah.normalize();
  phaser.normalize();
  amp.normalize();
  std::scoped_lock lock(configMutex_);
  auto next = controlLayer_->configs[moduleIndex];
  next.effects.wah = wah;
  next.effects.phaser = phaser;
  next.effects.amp = amp;
  // Prepared at engine creation, like Chorus: nothing to allocate here.
  if (!controlLayer_->engine->setPreparedModuleConfig(moduleIndex, next)) return false;
  controlLayer_->configs[moduleIndex] = next;
  return true;
}

bool NativeEngineRuntime::setOrganRotaryParameters(std::uint8_t speed, float slowHz,
    float fastHz, float rampSeconds, float depth) noexcept {
  if (speed > 2 || !std::isfinite(slowHz) || !std::isfinite(fastHz) ||
      !std::isfinite(rampSeconds) || !std::isfinite(depth)) return false;
  std::scoped_lock lock(configMutex_);
  auto next = controlLayer_->configs[6];
  auto &rotary = next.effects.rotary;
  rotary.enabled = true;
  rotary.speed = speed;
  rotary.slowHz = slowHz;
  rotary.fastHz = fastHz;
  rotary.rampSeconds = rampSeconds;
  rotary.depth = depth;
  rotary.normalize();
  if (!controlLayer_->engine->setPreparedModuleConfig(6, next)) return false;
  controlLayer_->configs[6] = next;
  return true;
}

bool NativeEngineRuntime::setOrganRotaryFast(bool fast) noexcept {
  std::scoped_lock lock(configMutex_);
  auto &config = controlLayer_->configs[6];
  config.effects.rotary.enabled = true;
  config.effects.rotary.speed = fast ? 2 : 1;
  return controlLayer_->engine->setPreparedModuleConfig(6, config);
}

bool NativeEngineRuntime::setOrganCabinetEnabled(bool enabled) noexcept {
  std::scoped_lock lock(configMutex_);
  auto &config = controlLayer_->configs[6];
  config.effects.rotary.cabinetEnabled = enabled;
  return controlLayer_->engine->setPreparedModuleConfig(6, config);
}

bool NativeEngineRuntime::setModuleEnvelope(
    std::size_t moduleIndex, float attackMs, float holdMs,
    float decayMs, float releaseMs, float glideMs, float sustainDb) noexcept {
  if (isSampleModule(moduleIndex)) {
    std::scoped_lock vocoderLock(vocoderMutex_);
    moduleEnvelopes_[moduleIndex] = {attackMs, holdMs, decayMs, releaseMs, sustainDb, true};
    if (auto& vocoder = vocoders_[moduleIndex]) vocoder->setEnvelope(attackMs, holdMs, decayMs, releaseMs, sustainDb);
  }
  std::scoped_lock lock(configMutex_);
  if (moduleIndex == 7) {
    auto config = controlLayer_->synthConfig;
    config.patch[CatSynth::attack] = attackMs * .001f;
    config.holdMs = holdMs;
    config.patch[CatSynth::decay] = decayMs * .001f;
    config.patch[CatSynth::sustain] = sustainDb <= -60.f ? 0.f : std::pow(10.f, sustainDb / 20.f);
    config.patch[CatSynth::release] = releaseMs * .001f;
    if (!controlLayer_->synth->setConfig(config)) return false;
    controlLayer_->synthConfig = config;
    return true;
  }
  if (!hasSoundFontSlot(moduleIndex)) return false;
  // A configured release is a duration, including the 300 ms shown by the UI.
  if (moduleIndex == 6) {
    organModule_->setVolumeEnvelope(OrganModule::kAttackMs, OrganModule::kHoldMs, OrganModule::kDecayMs,
                                    OrganModule::kReleaseMs, OrganModule::kSustainDb);
    return true;
  }
  controlLayer_->modules[moduleIndex]->setVolumeEnvelope(
      attackMs, holdMs, decayMs, releaseMs, sustainDb);
  controlLayer_->modules[moduleIndex]->setGlide(std::isfinite(glideMs) ? std::clamp(glideMs, 0.0f, 5000.0f) : 0.0f);
  return true;
}

bool NativeEngineRuntime::setSynthConfig(CatSynthSettings config) noexcept {
  std::scoped_lock lock(configMutex_);
  if (!controlLayer_->synth->setConfig(config)) return false;
  controlLayer_->synthConfig = config;
  return true;
}

bool NativeEngineRuntime::setModuleModulationMode(
    std::size_t moduleIndex, std::uint8_t mode, float rateHz, float intensity) noexcept {
  std::scoped_lock lock(configMutex_);
  if (moduleIndex == kSynthModule) {
    // CatSynth routes the modulation wheel to vibrato internally.
    return true;
  }
  if (moduleIndex == 6) {
    auto next = controlLayer_->configs[moduleIndex];
    const bool wheelControlsRotary = mode == 4;
    if (next.effects.rotary.modulationEnabled != wheelControlsRotary) {
      next.effects.rotary.modulationEnabled = wheelControlsRotary;
      if (!controlLayer_->engine->setPreparedModuleConfig(moduleIndex, next)) return false;
      controlLayer_->configs[moduleIndex] = next;
    }
    organModule_->setModulationMode(mode, rateHz, intensity);
    return true;
  }
  if (!hasSoundFontSlot(moduleIndex)) return false;
  controlLayer_->modules[moduleIndex]->setModulationMode(mode, rateHz, intensity);
  return true;
}

bool NativeEngineRuntime::setGlideBehavior(std::size_t moduleIndex, GlideBehavior behavior) noexcept {
  std::scoped_lock lock(configMutex_);
  behavior.velocityThreshold = std::min<std::uint8_t>(behavior.velocityThreshold, 127);
  if (moduleIndex == kSynthModule) {
    controlLayer_->synth->setGlideBehavior(behavior);
    return true;
  }
  if (moduleIndex == 6) {
    organModule_->setGlideBehavior({});
    return true;
  }
  if (!hasSoundFontSlot(moduleIndex)) return false;
  controlLayer_->modules[moduleIndex]->setGlideBehavior(behavior);
  return true;
}

bool NativeEngineRuntime::setVelocityLimits(
    std::size_t moduleIndex, std::uint8_t ignoreAbove, std::uint8_t ceiling,
    std::uint8_t oscillator1Limit, std::uint8_t oscillator2Limit,
    std::uint8_t oscillator3Limit, std::uint8_t ignoreBelow) noexcept {
  if (moduleIndex >= kModuleCount) return false;
  std::scoped_lock lock(configMutex_);
  (void)oscillator1Limit; (void)oscillator2Limit; (void)oscillator3Limit;
  auto& config = controlLayer_->configs[moduleIndex];
  config.velocityIgnoreAbove = moduleIndex == 6 ? 127 : ignoreAbove;
  config.velocityIgnoreBelow = moduleIndex == 6 ? 0 : ignoreBelow;
  config.velocityCeiling = moduleIndex == 6 ? 127 : ceiling;
  config.normalize();
  return controlLayer_->engine->setPreparedModuleConfig(moduleIndex, config);
}

bool NativeEngineRuntime::setTempo(float bpm) noexcept {
  {
    std::scoped_lock drummerLock(drummerMutex_);
    for (auto& drummer : drummers_) if (drummer) drummer->setTempo(bpm);
  }
  std::scoped_lock lock(configMutex_);
  return controlLayer_->engine->setTempoBpm(bpm);
}

DrummerBus* NativeEngineRuntime::drummer(std::size_t moduleIndex) noexcept {
  if (!isSampleModule(moduleIndex)) return nullptr;
  std::scoped_lock lock(drummerMutex_);
  try {
    if (!drummers_[moduleIndex]) drummers_[moduleIndex] = std::make_unique<DrummerBus>(sampleRate_, maximumBlockFrames_);
  } catch (...) {
    return nullptr;
  }
  auto* bus = drummers_[moduleIndex].get();
  if (activeDrummers_[moduleIndex].load(std::memory_order_acquire) != bus) {
    (void)bus->panic();
    activeDrummers_[moduleIndex].store(bus, std::memory_order_release);
  }
  return bus;
}

void NativeEngineRuntime::removeDrummer(std::size_t moduleIndex) noexcept {
  if (moduleIndex >= kModuleCount) return;
  activeDrummers_[moduleIndex].store(nullptr, std::memory_order_release);
}

bool NativeEngineRuntime::triggerDrummer(std::size_t moduleIndex, std::size_t channel, std::uint8_t key,
                                         std::uint8_t velocity) noexcept {
  if (moduleIndex >= kModuleCount) return false;
  auto* bus = activeDrummers_[moduleIndex].load(std::memory_order_acquire);
  return bus != nullptr && bus->trigger(channel, key, velocity);
}

bool NativeEngineRuntime::consumeDrummerPeaks(std::size_t moduleIndex, float* destination, std::size_t count) noexcept {
  if (moduleIndex >= kModuleCount || destination == nullptr) return false;
  auto* bus = activeDrummers_[moduleIndex].load(std::memory_order_acquire);
  if (bus == nullptr) return false;
  bus->consumePeaks(destination, count);
  return true;
}

bool NativeEngineRuntime::chokeDrummer(std::size_t moduleIndex, std::size_t channel, std::uint8_t key) noexcept {
  if (moduleIndex >= kModuleCount) return false;
  auto* bus = activeDrummers_[moduleIndex].load(std::memory_order_acquire);
  return bus != nullptr && bus->choke(channel, key);
}

bool NativeEngineRuntime::setVocoder(std::size_t moduleIndex, const VocoderSettings& settings) noexcept {
  if (!isSampleModule(moduleIndex)) return false;
  std::scoped_lock lock(vocoderMutex_);
  auto& vocoder = vocoders_[moduleIndex];
  try {
    if (!vocoder) {
      vocoder = std::make_unique<VocoderModule>(sampleRate_, maximumBlockFrames_);
      const auto& envelope = moduleEnvelopes_[moduleIndex];
      if (envelope.set) vocoder->setEnvelope(envelope.attackMs, envelope.holdMs, envelope.decayMs, envelope.releaseMs, envelope.sustainDb);
    }
  } catch (...) {
    return false;
  }
  vocoder->configure(settings);
  if (publishedVocoders_[moduleIndex].load(std::memory_order_acquire) == nullptr || !vocoder->receivesNotes()) {
    vocoder->activate();
    publishedVocoders_[moduleIndex].store(vocoder.get(), std::memory_order_release);
  }
  return true;
}

void NativeEngineRuntime::removeVocoder(std::size_t moduleIndex) noexcept {
  if (moduleIndex >= kModuleCount) return;
  std::scoped_lock lock(vocoderMutex_);
  if (vocoders_[moduleIndex]) vocoders_[moduleIndex]->retire();
}

unsigned NativeEngineRuntime::consumeVocoderLevels(std::size_t moduleIndex, float* bands, unsigned count,
                                                   float& voicePeak, bool& gateOpen) noexcept {
  voicePeak = 0.0f;
  gateOpen = false;
  if (moduleIndex >= kModuleCount || bands == nullptr) return 0;
  auto* vocoder = publishedVocoders_[moduleIndex].load(std::memory_order_acquire);
  return vocoder && vocoder->receivesNotes() ? vocoder->consumeLevels(bands, count, voicePeak, gateOpen) : 0;
}

bool NativeEngineRuntime::setGlobalTranspose(int semitones) noexcept {
  std::scoped_lock lock(configMutex_);
  return controlLayer_->engine->setGlobalTranspose(semitones);
}

void NativeEngineRuntime::setMetronome(
    bool enabled, float bpm, float volume, std::uint8_t clickSound,
    bool accentEnabled, bool doubleTimeEnabled,
    std::uint8_t timeSignatureNumerator, std::uint8_t timeSignatureDenominator,
    bool restart) noexcept {
  metronomeBpm_.store(std::clamp(bpm, 60.0f, 300.0f), std::memory_order_release);
  metronomeVolume_.store(std::clamp(volume, 0.0f, 1.0f), std::memory_order_release);
  metronomeClickSound_.store(
      static_cast<std::uint8_t>(std::clamp<int>(clickSound, 1, 5)),
      std::memory_order_release);
  metronomeAccentEnabled_.store(accentEnabled, std::memory_order_release);
  metronomeDoubleTimeEnabled_.store(doubleTimeEnabled, std::memory_order_release);
  metronomeNumerator_.store(
      static_cast<std::uint8_t>(std::clamp<int>(timeSignatureNumerator, 1, 16)),
      std::memory_order_release);
  // Denominador de 1 a 16, como na lista do compasso; fora disso volta para 4.
  const auto denominator = timeSignatureDenominator >= 1 && timeSignatureDenominator <= 16
      ? timeSignatureDenominator : 4;
  metronomeDenominator_.store(static_cast<std::uint8_t>(denominator), std::memory_order_release);
  if (restart) metronomeResetRequested_.store(true, std::memory_order_release);
  metronomeEnabled_.store(enabled, std::memory_order_release);
}

void NativeEngineRuntime::setOutputGainDb(
    float db, bool enabled, std::uint8_t channelStart, std::uint8_t channelCount) noexcept {
  const auto route = static_cast<std::uint16_t>(
      static_cast<std::uint16_t>(std::min<std::uint8_t>(channelStart, 31))
      | (static_cast<std::uint16_t>(channelCount == 1 ? 1 : 2) << 8));
  if (masterOutputRoute_.exchange(route, std::memory_order_acq_rel) != route) {
    for (auto& peak : masterPeaks_) peak.store(0.0f, std::memory_order_relaxed);
  }
  outputGainLinear_.store(
      enabled && db > -90.0f ? std::pow(10.0f, std::clamp(db, -90.0f, 0.0f) / 20.0f) : 0.0f,
      std::memory_order_release);
}

void NativeEngineRuntime::stopAllNotes() noexcept {
  for (auto& active : activeDrummers_) if (auto* bus = active.load(std::memory_order_acquire)) (void)bus->panic();
  RuntimeCommand command;
  command.kind = RuntimeCommand::Kind::panic;
  (void)runtimeCommands_.tryPush(command);
}

void NativeEngineRuntime::processRuntimeCommands() noexcept {
  RuntimeCommand command;
  while (runtimeCommands_.tryPop(command)) {
    if (command.kind == RuntimeCommand::Kind::transition) {
      if (renderLayer_ != nullptr) {
        // O Organ é uma instância compartilhada entre as camadas. Renderizá-lo
        // na camada antiga e na nova avançava as mesmas nove vozes duas vezes
        // por callback, dobrando o custo e produzindo som picotado na troca.
        renderLayer_->engine->excludeSharedModuleFromTail(6);
        // O preset antigo ainda recebe o pedal para soltar as notas presas,
        // mas o ruído do pedal é só do preset atual.
        renderLayer_->engine->retirePedalNoise();
        organHandoffPending_ = organModule_->sounding() || std::any_of(organLastFrame_.begin(), organLastFrame_.end(),
            [](float sample) { return std::abs(sample) > 0.000001f; });
        organHandoffRemaining_ = 0;
        tailLayers_[tailLayerCount_++] = renderLayer_;
      }
      renderLayer_ = command.layer;
      // Repetir o estado do pedal abaixo não é uma pisada: não faz ruído.
      renderLayer_->engine->muteNextPedalNoise();
      // A physically held pedal/wheel also applies to NEW notes, without
      // copying voices or synth parameters from the previous preset.
      for (std::size_t slot = 0; slot < liveExpression_.size(); ++slot) {
        const auto& expression = liveExpression_[slot];
        const auto input = static_cast<std::uint8_t>(slot);
        for (std::uint8_t channel = 0; channel < 16; ++channel) {
          if (expression.sustain[channel] >= 0) (void)renderLayer_->engine->enqueueMidi(
              {static_cast<std::uint8_t>(0xb0 | channel), 64, static_cast<std::uint8_t>(expression.sustain[channel]), input, 0});
        }
        if (expression.modulation >= 0) (void)renderLayer_->engine->enqueueMidi(
            {0xb0, 1, static_cast<std::uint8_t>(expression.modulation), input, 0});
        if (expression.pitch >= 0) (void)renderLayer_->engine->enqueueMidi(
            {0xe0, static_cast<std::uint8_t>(expression.pitch & 127), static_cast<std::uint8_t>(expression.pitch >> 7), input, 0});
      }
    } else if (command.kind == RuntimeCommand::Kind::panic) {
      (void)renderLayer_->engine->stopAllNotes();
      for (std::size_t index = 0; index < tailLayerCount_; ++index) {
        (void)tailLayers_[index]->engine->stopAllNotes();
      }
      for (auto& pad : padModules_) pad->allNotesOff();
      activePadBank_ = -1;
      activePadNote_ = -1;
      for (auto& voice : effectVoices_) voice.releasing = true;
      effectToggleActive_.fill(false);
    } else if (command.kind == RuntimeCommand::Kind::padNote) {
      auto& pad = padModules_[std::min<std::size_t>(command.midi.inputSlot, padModules_.size() - 1)];
      if (command.midi.data2 == 0) {
        pad->noteOff(command.midi.data1);
        if (activePadBank_ == command.midi.inputSlot && activePadNote_ == command.midi.data1) {
          activePadBank_ = activePadNote_ = -1;
        }
      } else {
        pad->noteOn(command.midi.data1, command.midi.data2);
        activePadBank_ = command.midi.inputSlot;
        activePadNote_ = command.midi.data1;
      }
    } else if (command.kind == RuntimeCommand::Kind::effectGain) {
      const auto gain = std::pow(10.0f, command.value / 20.0f);
      for (auto& voice : effectVoices_) {
        if (voice.sample && voice.sampleIndex == command.midi.data1) voice.targetGain = gain;
      }
    } else if (command.kind == RuntimeCommand::Kind::effect) {
      const auto sampleIndex = command.midi.data1;
      if (command.midi.data2 == 0) releaseEffectVoices(sampleIndex);
      else startEffectVoice(sampleIndex, std::pow(10.0f, command.value / 20.0f));
    } else if (command.kind == RuntimeCommand::Kind::performance) {
      const auto kind = static_cast<std::uint8_t>(command.packed & 3u);
      const auto bank = static_cast<std::uint8_t>((command.packed >> 2) & 7u);
      const auto item = static_cast<std::uint8_t>((command.packed >> 5) & 15u);
      const auto mode = static_cast<std::uint8_t>((command.packed >> 9) & 3u);
      const auto gainDb = (static_cast<int>((command.packed >> 11) & 1023u) - 900) / 10.0f;
      const auto type = command.midi.status & 0xf0;
      const bool pressed = type == 0x90 && command.midi.data2 > 0;
      if (kind == 1 && bank < padModules_.size() && item < 12 && pressed) {
        const auto note = static_cast<std::uint8_t>(60 + item);
        if (activePadBank_ >= 0 && activePadNote_ >= 0) {
          padModules_[static_cast<std::size_t>(activePadBank_)]->noteOff(
              static_cast<std::uint8_t>(activePadNote_));
          if (activePadBank_ == bank && activePadNote_ == note) {
            activePadBank_ = activePadNote_ = -1;
            continue;
          }
        }
        padModules_[bank]->noteOn(note, std::max<std::uint8_t>(1, command.midi.data2));
        activePadBank_ = bank;
        activePadNote_ = note;
      } else if (kind == 2 && bank < 8 && item < 12) {
        const auto sampleIndex = static_cast<std::uint8_t>(bank * 12 + item);
        if (pressed) {
          if (mode == 1 && effectToggleActive_[sampleIndex]) {
            releaseEffectVoices(sampleIndex);
            effectToggleActive_[sampleIndex] = false;
          } else {
            startEffectVoice(sampleIndex, std::pow(10.0f, gainDb / 20.0f));
            effectToggleActive_[sampleIndex] = mode == 1 || mode == 2;
          }
        } else if (mode == 2) {
          releaseEffectVoices(sampleIndex);
          effectToggleActive_[sampleIndex] = false;
        }
      }
    } else {
      (void)renderLayer_->engine->enqueueMidi(command.midi);
      const auto type = command.midi.status & 0xf0;
      auto& expression = liveExpression_[command.midi.inputSlot];
      if (type == 0xb0 && command.midi.data1 == 64) expression.sustain[command.midi.status & 15] = command.midi.data2;
      if (type == 0xb0 && command.midi.data1 == 1) expression.modulation = command.midi.data2;
      if (type == 0xe0) expression.pitch = command.midi.data1 | (command.midi.data2 << 7);
      // Old layers never receive fresh note-ons. Key releases and live MIDI
      // expression keep their ORIGINAL ranges, octaves and input routes.
      const bool releasesOrExpression = type == 0x80 || (type == 0x90 && command.midi.data2 == 0) ||
          type == 0xe0 || (type == 0xb0 && (command.midi.data1 == 1 || command.midi.data1 == 64));
      if (releasesOrExpression) {
        for (std::size_t index = 0; index < tailLayerCount_; ++index) {
          (void)tailLayers_[index]->engine->enqueueMidi(command.midi);
        }
      }
    }
  }
}

HookKeysEngine::ModulePeaks NativeEngineRuntime::consumeModulePeaks() noexcept {
  // Meter é telemetria descartável: nunca faça a interface esperar uma troca
  // de preset/configuração. Os picos atômicos ficam para a próxima leitura.
  std::unique_lock configLock(configMutex_, std::try_to_lock);
  if (!configLock.owns_lock()) return {};
  // UI polling reclaims silent layers off the audio thread, but never waits
  // for a file parser that currently owns the sample-sharing mutex.
  std::unique_lock soundLock(soundFontMutex_, std::try_to_lock);
  if (soundLock.owns_lock()) collectLayersLocked();
  HookKeysEngine::ModulePeaks result{};
  for (const auto& layer : layers_) {
    const auto peaks = layer->engine->consumeModulePeaks();
    // Cada valor já é o maior pico de todo o intervalo desde a leitura
    // anterior. Somar picos que podem ter ocorrido em instantes diferentes
    // nas caudas de presets antigos inventava um nível que nunca existiu.
    // O maior pico entre as camadas mantém a cauda visível sem esse exagero.
    for (std::size_t index = 0; index < result.size(); ++index) {
      result[index] = std::max(result[index], peaks[index]);
    }
  }
  return result;
}

HookKeysEngine::ModuleAnalysis NativeEngineRuntime::consumeModuleAnalysis(std::size_t moduleIndex) noexcept {
  std::unique_lock configLock(configMutex_, std::try_to_lock);
  if (!configLock.owns_lock()) return {};
  HookKeysEngine::ModuleAnalysis result{};
  for (const auto& layer : layers_) {
    const auto values = layer->engine->consumeModuleAnalysis(moduleIndex);
    for (std::size_t index = 0; index < result.size(); ++index) result[index] += values[index];
  }
  return result;
}

std::array<float, 2> NativeEngineRuntime::consumeMasterPeaks() noexcept {
  return {
      masterPeaks_[0].exchange(0.0f, std::memory_order_acq_rel),
      masterPeaks_[1].exchange(0.0f, std::memory_order_acq_rel),
  };
}

std::array<float, 2> NativeEngineRuntime::consumeMetronomePeaks() noexcept {
  return {
      metronomePeaks_[0].exchange(0.0f, std::memory_order_acq_rel),
      metronomePeaks_[1].exchange(0.0f, std::memory_order_acq_rel),
  };
}

std::array<float, 2> NativeEngineRuntime::consumePadPeaks() noexcept {
  return {
      padPeaks_[0].exchange(0.0f, std::memory_order_acq_rel),
      padPeaks_[1].exchange(0.0f, std::memory_order_acq_rel),
  };
}

std::array<float, 2> NativeEngineRuntime::consumeEffectPeaks() noexcept {
  return {
      effectPeaks_[0].exchange(0.0f, std::memory_order_acq_rel),
      effectPeaks_[1].exchange(0.0f, std::memory_order_acq_rel),
  };
}

void NativeEngineRuntime::render(float* left, float* right, std::size_t frames) noexcept {
  if (left == nullptr || right == nullptr) return;
  for (std::size_t rendered = 0; rendered < frames;) {
    const auto count = std::min(maximumBlockFrames_, frames - rendered);
    renderInterleaved(stereoScratch_.data(), count, 2);
    for (std::size_t frame = 0; frame < count; ++frame) {
      left[rendered + frame] = stereoScratch_[frame * 2];
      right[rendered + frame] = stereoScratch_[frame * 2 + 1];
    }
    rendered += count;
  }
}

void NativeEngineRuntime::renderInterleaved(float* output, std::size_t frames, std::size_t channels) noexcept {
  if (output == nullptr || channels == 0 || channels > 32) return;
  const auto started = std::chrono::steady_clock::now();
  prepareRealtimeFloatingPoint();
  for (auto& pad : padModules_) pad->beginBlock();
  processRuntimeCommands();
  const bool organSuspended = organModule_->suspended();
  if (organSuspended && !organWasSuspended_) {
    renderLayer_->engine->clearSuspendedModule(6);
    for (std::size_t i = 0; i < tailLayerCount_; ++i) tailLayers_[i]->engine->clearSuspendedModule(6);
    organHandoffPending_ = std::any_of(organLastFrame_.begin(), organLastFrame_.end(),
        [](float sample) { return std::abs(sample) > 0.000001f; });
    organHandoffRemaining_ = 0;
  }
  organWasSuspended_ = organSuspended;
  // Rec: cada fonte escolhida soma aqui o seu L/R antes da rota de saída.
  const auto recordSources = frames <= kRecordBlockFrames ? recorder_.activeSources() : 0u;
  // REC com o metrônomo ligado: o tempo 1 cai no primeiro bloco gravado.
  if (recordSources != 0 && !recordingSeen_) metronomeResetRequested_.store(true, std::memory_order_release);
  recordingSeen_ = recordSources != 0;
  float* recordModules = (recordSources & StereoRecorder::kModules) ? recordModules_.data() : nullptr;
  if (recordSources != 0) {
    std::fill_n(recordMix_.data(), frames * 2, 0.0f);
    if (recordModules) std::fill_n(recordModules, frames * 2, 0.0f);
  }
  // Bronze Drummer: entra só na camada que está tocando, dentro do módulo dele.
  bool drummersActive = false;
  for (std::size_t index = 0; index < kModuleCount; ++index) {
    auto* bus = activeDrummers_[index].load(std::memory_order_acquire);
    auxiliarySynths_[index] = bus;
    if (bus) { bus->beginBlock(); drummersActive = true; }
  }
  // Vocoder: a voz é lida uma vez por bloco e dividida entre os módulos que o usam.
  // Um módulo tem Drummer ou Vocoder, nunca os dois.
  bool vocodersActive = false;
  const bool voiceFits = frames <= voiceBlock_.size();
  const bool voiceLive = voiceFits && voiceInput_->pull(voiceBlock_.data(), static_cast<unsigned>(frames));
  if (voiceLive) {
    float peak = voiceInputPeak_.load(std::memory_order_relaxed);
    for (std::size_t frame = 0; frame < frames; ++frame) peak = std::max(peak, std::abs(voiceBlock_[frame]));
    voiceInputPeak_.store(peak, std::memory_order_relaxed);
  }
  for (std::size_t index = 0; index < kModuleCount; ++index) {
    noteReceivers_[index] = nullptr;
    auto* vocoder = publishedVocoders_[index].load(std::memory_order_acquire);
    if (vocoder == nullptr || auxiliarySynths_[index] != nullptr || vocoder->silentAfterRetire()) continue;
    vocoder->setVoice(voiceLive ? voiceBlock_.data() : nullptr, voiceLive ? frames : 0);
    vocoder->beginBlock();
    auxiliarySynths_[index] = vocoder;
    if (vocoder->receivesNotes()) noteReceivers_[index] = vocoder;
    vocodersActive = true;
  }
  renderLayer_->engine->setNoteReceivers(noteReceivers_);
  for (std::size_t index = 0; index < tailLayerCount_; ++index) tailLayers_[index]->engine->keepNoteReceivers(noteReceivers_);
  for (std::size_t rendered = 0; rendered < frames;) {
    const auto count = std::min(maximumBlockFrames_, frames - rendered);
    auto* destination = output + rendered * channels;
    const bool organHandoff = organHandoffPending_ || organHandoffRemaining_ != 0;
    renderLayer_->engine->setRecordTap(recordModules ? recordModules + rendered * 2 : nullptr);
    renderLayer_->engine->setAuxiliarySynths(drummersActive || vocodersActive ? &auxiliarySynths_ : nullptr);
    renderLayer_->engine->renderInterleaved(destination, count, channels, &eqSpectrum_,
        organHandoff ? layerScratch_.data() : nullptr, organHandoff ? nullptr : organLastFrame_.data());
    renderLayer_->engine->setAuxiliarySynths(nullptr);
    renderLayer_->engine->setRecordTap(nullptr);
    if (organHandoff) {
      const auto duration = static_cast<std::size_t>(sampleRate_ * 0.006);
      if (organHandoffPending_) {
        // The shared Organ is rendered once. Its new effects and output route
        // may change on this frame, so bridge only its old output into the new.
        for (std::size_t channel = 0; channel < channels; ++channel)
          organHandoffOffset_[channel] = organLastFrame_[channel] - layerScratch_[channel];
        organHandoffPending_ = false;
        organHandoffRemaining_ = duration;
      }
      for (std::size_t frame = 0; frame < count; ++frame) {
        const float t = organHandoffRemaining_ == 0 ? 0.0f
            : static_cast<float>(--organHandoffRemaining_) / static_cast<float>(duration - 1);
        const auto gain = t * t * (3.0f - 2.0f * t);
        for (std::size_t channel = 0; channel < channels; ++channel) {
          const auto sample = frame * channels + channel;
          organLastFrame_[channel] = layerScratch_[sample] + organHandoffOffset_[channel] * gain;
          destination[sample] += organLastFrame_[channel];
        }
      }
    }
    for (std::size_t index = 0; index < tailLayerCount_;) {
      auto* tail = tailLayers_[index];
      tail->engine->setRecordTap(recordModules ? recordModules + rendered * 2 : nullptr);
      tail->engine->renderInterleaved(layerScratch_.data(), count, channels);
      tail->engine->setRecordTap(nullptr);
      float peak = 0.0f;
      for (std::size_t sample = 0; sample < count * channels; ++sample) {
        destination[sample] += layerScratch_[sample];
        peak = std::max(peak, std::abs(layerScratch_[sample]));
      }
      tail->silentFrames = !tail->engine->hasActiveVoices() && peak < 0.000001f
          ? tail->silentFrames + count : 0;
      if (tail->silentFrames >= static_cast<std::size_t>(sampleRate_ * 2.0) && retiredLayers_.tryPush(tail)) {
        tailLayers_[index] = tailLayers_[--tailLayerCount_];
      } else ++index;
    }
    rendered += count;
  }
  const auto masterRoute = masterOutputRoute_.load(std::memory_order_acquire);
  if (masterRoute != masterOutputRouteSeen_) {
    masterOutputRouteSeen_ = masterRoute;
    masterLimiterGain_ = 1.0f;
  }
  std::array<float, 2> masterBlockPeaks{};
  for (std::size_t frame = 0; frame < frames; ++frame) {
    const auto gain = nextOutputGain();
    for (std::size_t channel = 0; channel < channels; ++channel) {
      output[frame * channels + channel] *= gain;
    }
    if (recordModules) {
      recordMix_[frame * 2] += recordModules[frame * 2] * gain;
      recordMix_[frame * 2 + 1] += recordModules[frame * 2 + 1] * gain;
    }
    applyMasterLimiter(output + frame * channels, channels);
    for (std::size_t channel = 0; channel < channels; ++channel) {
      const auto side = channel & 1u;
      masterBlockPeaks[side] = std::max(masterBlockPeaks[side],
          std::abs(output[frame * channels + channel]));
    }
  }
  for (std::size_t channel = 0; channel < masterBlockPeaks.size(); ++channel) {
    auto previous = masterPeaks_[channel].load(std::memory_order_relaxed);
    while (masterBlockPeaks[channel] > previous && !masterPeaks_[channel].compare_exchange_weak(
        previous, masterBlockPeaks[channel], std::memory_order_release, std::memory_order_relaxed)) {}
  }
  // Pads, FX, Click e Playlist têm volumes/rotas próprios; não passam por Módulos.
  float* recordMix = recordSources != 0 ? recordMix_.data() : nullptr;
  addPadsInterleaved(output, frames, channels, (recordSources & StereoRecorder::kPads) ? recordMix : nullptr);
  addEffectsInterleaved(output, frames, channels, (recordSources & StereoRecorder::kEffects) ? recordMix : nullptr);
  // O Play do loop e o primeiro tempo do Click são consumidos pelo mesmo
  // callback de áudio. Assim não existe diferença variável entre duas calls
  // vindas do JavaScript/Capacitor.
  if (tracks_->consumeMetronomeSyncStart()) {
    metronomeResetRequested_.store(true, std::memory_order_release);
  }
  addMetronomeInterleaved(output, frames, channels, (recordSources & StereoRecorder::kClick) ? recordMix : nullptr);
  tracks_->render(output, frames, channels, (recordSources & StereoRecorder::kPlaylist) ? recordMix : nullptr);
  if (recordMix) {
    // Limitador da gravação: picos acima de -0,3 dBFS descem na hora e o
    // ganho volta em ~150 ms. O arquivo nunca satura.
    constexpr float kCeiling = 0.966f;
    const auto release = 1.0f / static_cast<float>(std::max(1.0, sampleRate_ * 0.15));
    for (std::size_t frame = 0; frame < frames; ++frame) {
      auto& left = recordMix_[frame * 2];
      auto& right = recordMix_[frame * 2 + 1];
      const auto peak = std::max(std::abs(left), std::abs(right));
      if (std::isfinite(peak) && peak * recordLimiterGain_ > kCeiling) recordLimiterGain_ = kCeiling / peak;
      left *= recordLimiterGain_;
      right *= recordLimiterGain_;
      recordLimiterGain_ = std::min(1.0f, recordLimiterGain_ + release);
    }
    recorder_.push(recordMix_.data(), frames);
  } else {
    recordLimiterGain_ = 1.0f;
  }
  const auto budgetSeconds = static_cast<double>(frames) / sampleRate_;
  if (budgetSeconds > 0.0) {
    const std::chrono::duration<double> spent = std::chrono::steady_clock::now() - started;
    publishAudioLoad(static_cast<float>(spent.count() / budgetSeconds));
  }
}

// Duas leituras de relogio por bloco, na casa de dezenas de nanossegundos.
// E o preco de ter o unico numero que denuncia um estouro de prazo: uma
// thread de audio saturada aparece como 8% no gerenciador de tarefas de uma
// maquina de doze processadores logicos, e como 0% quando ela esta travada
// esperando uma pagina voltar do disco.
void NativeEngineRuntime::publishAudioLoad(float load) noexcept {
  if (!std::isfinite(load) || load < 0.0f) return;
  // Ataque rapido e queda lenta: o numero na tela denuncia o bloco ruim sem
  // piscar a cada callback.
  audioLoadAverage_ += (load - audioLoadAverage_) * (load > audioLoadAverage_ ? 0.30f : 0.03f);
  audioLoadSmoothed_.store(audioLoadAverage_, std::memory_order_relaxed);
  auto previous = audioLoadPeak_.load(std::memory_order_relaxed);
  while (load > previous && !audioLoadPeak_.compare_exchange_weak(
      previous, load, std::memory_order_relaxed)) {}
  if (load >= 1.0f) audioLoadOverruns_.fetch_add(1, std::memory_order_relaxed);
}

NativeEngineRuntime::AudioLoad NativeEngineRuntime::consumeAudioLoad() noexcept {
  AudioLoad result;
  result.peak = audioLoadPeak_.exchange(0.0f, std::memory_order_relaxed);
  result.smoothed = audioLoadSmoothed_.load(std::memory_order_relaxed);
  result.overruns = audioLoadOverruns_.exchange(0, std::memory_order_relaxed);
  return result;
}

float NativeEngineRuntime::nextOutputGain() noexcept {
  const auto target = outputGainLinear_.load(std::memory_order_acquire);
  if (target != outputGainTargetSeen_) {
    outputGainTargetSeen_ = target;
    outputGainRampFrames_ = std::max<std::size_t>(
        1, static_cast<std::size_t>(sampleRate_ * 0.005));
    outputGainStep_ = (target - currentOutputGain_) /
        static_cast<float>(outputGainRampFrames_);
  }
  if (outputGainRampFrames_ > 0) {
    currentOutputGain_ += outputGainStep_;
    if (--outputGainRampFrames_ == 0) currentOutputGain_ = outputGainTargetSeen_;
  }
  return currentOutputGain_;
}

float NativeEngineRuntime::nextPadGain() noexcept {
  const auto target = padGainLinear_.load(std::memory_order_acquire);
  if (target != padGainTargetSeen_) {
    padGainTargetSeen_ = target;
    padGainRampFrames_ = std::max<std::size_t>(
        1, static_cast<std::size_t>(sampleRate_ * 0.005));
    padGainStep_ = (target - currentPadGain_) / static_cast<float>(padGainRampFrames_);
  }
  if (padGainRampFrames_ > 0) {
    currentPadGain_ += padGainStep_;
    if (--padGainRampFrames_ == 0) currentPadGain_ = padGainTargetSeen_;
  }
  return currentPadGain_;
}

float NativeEngineRuntime::nextEffectGain() noexcept {
  const auto target = effectGainLinear_.load(std::memory_order_acquire);
  if (target != effectGainTargetSeen_) {
    effectGainTargetSeen_ = target;
    effectGainRampFrames_ = std::max<std::size_t>(
        1, static_cast<std::size_t>(sampleRate_ * 0.005));
    effectGainStep_ = (target - currentEffectGain_) / static_cast<float>(effectGainRampFrames_);
  }
  if (effectGainRampFrames_ > 0) {
    currentEffectGain_ += effectGainStep_;
    if (--effectGainRampFrames_ == 0) currentEffectGain_ = effectGainTargetSeen_;
  }
  return currentEffectGain_;
}

void NativeEngineRuntime::startEffectVoice(std::uint8_t sampleIndex, float gain) noexcept {
  if (sampleIndex >= effectSamples_.size()) return;
  const auto* sample = effectSamples_[sampleIndex].load(std::memory_order_acquire);
  if (sample == nullptr || sample->stereo.empty()) return;
  auto* selected = &effectVoices_[0];
  for (auto& voice : effectVoices_) {
    if (voice.sample == nullptr) { selected = &voice; break; }
    if (voice.serial < selected->serial) selected = &voice;
  }
  *selected = {sample, 0, std::clamp(gain, 0.0f, 2.0f), std::clamp(gain, 0.0f, 2.0f), 1.0f, false,
      sampleIndex, ++effectVoiceSerial_};
}

void NativeEngineRuntime::releaseEffectVoices(std::uint8_t sampleIndex) noexcept {
  for (auto& voice : effectVoices_) {
    if (voice.sample != nullptr && voice.sampleIndex == sampleIndex) voice.releasing = true;
  }
}

void NativeEngineRuntime::addEffectsInterleaved(
    float* output, std::size_t frames, std::size_t channels, float* record) noexcept {
  if (output == nullptr || frames == 0 || channels == 0) return;
  const auto route = effectOutputRoute_.load(std::memory_order_acquire);
  const auto requested = static_cast<std::size_t>(route & 0xffu);
  const auto first = requested < channels ? requested : 0;
  const bool stereo = ((route >> 8) & 0xffu) == 2 && first + 1 < channels;
  const auto releaseStep = 1.0f / static_cast<float>(std::max(1.0, sampleRate_ * 0.012));
  std::array<EffectVoice*, kEffectVoiceCount> active;
  std::size_t activeCount = 0;
  for (auto& voice : effectVoices_) {
    if (voice.sample != nullptr) active[activeCount++] = &voice;
  }
  std::array<float, 2> peaks{};
  for (std::size_t frame = 0; frame < frames; ++frame) {
    float left = 0.0f;
    float right = 0.0f;
    for (std::size_t i = 0; i < activeCount; ++i) {
      auto& voice = *active[i];
      if (voice.sample == nullptr) continue;
      const auto sampleFrames = voice.sample->stereo.size() / 2;
      if (voice.frame >= sampleFrames || voice.fade <= 0.0f) {
        voice = {};
        continue;
      }
      if (voice.releasing) voice.fade = std::max(0.0f, voice.fade - releaseStep);
      voice.gain += (voice.targetGain - voice.gain) * releaseStep;
      const auto amount = voice.gain * voice.fade;
      left += voice.sample->stereo[voice.frame * 2] * amount;
      right += voice.sample->stereo[voice.frame * 2 + 1] * amount;
      ++voice.frame;
    }
    const auto outputGain = nextEffectGain();
    left *= outputGain;
    right *= outputGain;
    if (record) {
      record[frame * 2] += left;
      record[frame * 2 + 1] += right;
    }
    auto* destination = output + frame * channels;
    if (stereo) {
      destination[first] += left;
      destination[first + 1] += right;
      peaks[0] = std::max(peaks[0], std::abs(left));
      peaks[1] = std::max(peaks[1], std::abs(right));
    } else {
      const auto mono = (left + right) * 0.5f;
      destination[first] += mono;
      peaks[0] = peaks[1] = std::max(peaks[0], std::abs(mono));
    }
  }
  for (std::size_t channel = 0; channel < peaks.size(); ++channel) {
    auto previous = effectPeaks_[channel].load(std::memory_order_relaxed);
    while (peaks[channel] > previous && !effectPeaks_[channel].compare_exchange_weak(
        previous, peaks[channel], std::memory_order_release, std::memory_order_relaxed)) {}
  }
  std::array<std::uint64_t, 2> activity{};
  for (const auto& voice : effectVoices_) if (voice.sample != nullptr)
    activity[voice.sampleIndex / 64] |= std::uint64_t{1} << (voice.sampleIndex % 64);
  for (std::size_t i = 0; i < activity.size(); ++i) effectActivity_[i].store(activity[i], std::memory_order_release);
}

void NativeEngineRuntime::addPadsInterleaved(
    float* output, std::size_t frames, std::size_t channels, float* record) noexcept {
  if (output == nullptr || frames == 0 || channels == 0) return;
  const auto route = padOutputRoute_.load(std::memory_order_acquire);
  const auto requested = static_cast<std::size_t>(route & 0xffu);
  const auto first = requested < channels ? requested : 0;
  const bool stereo = ((route >> 8) & 0xffu) == 2 && first + 1 < channels;
  std::array<float, 2> blockPeaks{};
  for (std::size_t rendered = 0; rendered < frames;) {
    const auto count = std::min(maximumBlockFrames_, frames - rendered);
    std::fill_n(padLeftScratch_.data(), count, 0.0f);
    std::fill_n(padRightScratch_.data(), count, 0.0f);
    for (auto& pad : padModules_) {
      if (!pad->hasActiveVoices()) continue;
      pad->renderAdd(padLeftScratch_.data(), padRightScratch_.data(), count, 1.0f);
    }
    for (std::size_t frame = 0; frame < count; ++frame) {
      const auto gain = nextPadGain();
      const auto targetLowCut = padLowCutHz_.load(std::memory_order_relaxed);
      const auto targetHighCut = padHighCutHz_.load(std::memory_order_relaxed);
      currentPadLowCutHz_ += (targetLowCut - currentPadLowCutHz_) * 0.0025f;
      currentPadHighCutHz_ += (targetHighCut - currentPadHighCutHz_) * 0.0025f;
      float left = padLeftScratch_[frame];
      float right = padRightScratch_[frame];
      constexpr float kTwoPi = 6.28318530718f;
      if (currentPadLowCutHz_ > 20.05f) {
        const auto alpha = 1.0f - std::exp(
            -kTwoPi * currentPadLowCutHz_ / static_cast<float>(sampleRate_));
        padHighPassLowState_[0] += alpha * (left - padHighPassLowState_[0]);
        padHighPassLowState_[1] += alpha * (right - padHighPassLowState_[1]);
        left -= padHighPassLowState_[0];
        right -= padHighPassLowState_[1];
      } else {
        padHighPassLowState_[0] = 0.0f;
        padHighPassLowState_[1] = 0.0f;
      }
      if (currentPadHighCutHz_ < 19950.0f) {
        const auto cutoff = std::min(currentPadHighCutHz_, static_cast<float>(sampleRate_ * 0.45));
        const auto alpha = 1.0f - std::exp(-kTwoPi * cutoff / static_cast<float>(sampleRate_));
        padLowPassState_[0] += alpha * (left - padLowPassState_[0]);
        padLowPassState_[1] += alpha * (right - padLowPassState_[1]);
        left = padLowPassState_[0];
        right = padLowPassState_[1];
      } else {
        padLowPassState_[0] = left;
        padLowPassState_[1] = right;
      }
      left *= gain;
      right *= gain;
      if (record) {
        record[(rendered + frame) * 2] += left;
        record[(rendered + frame) * 2 + 1] += right;
      }
      auto* destination = output + (rendered + frame) * channels;
      if (stereo) {
        destination[first] += left;
        destination[first + 1] += right;
        blockPeaks[0] = std::max(blockPeaks[0], std::abs(left));
        blockPeaks[1] = std::max(blockPeaks[1], std::abs(right));
      } else {
        // Saída mono soma L+R, igual ao modo Mono dos módulos.
        const auto mono = left + right;
        destination[first] += mono;
        blockPeaks[0] = blockPeaks[1] = std::max(blockPeaks[0], std::abs(mono));
      }
    }
    rendered += count;
  }
  for (std::size_t channel = 0; channel < blockPeaks.size(); ++channel) {
    auto previous = padPeaks_[channel].load(std::memory_order_relaxed);
    while (blockPeaks[channel] > previous && !padPeaks_[channel].compare_exchange_weak(
        previous, blockPeaks[channel], std::memory_order_release, std::memory_order_relaxed)) {}
  }
}

void NativeEngineRuntime::applyMasterLimiter(float* frame, std::size_t channels) noexcept {
  if (frame == nullptr || channels == 0) return;
  float peak = 0.0f;
  for (std::size_t channel = 0; channel < channels; ++channel) {
    peak = std::max(peak, std::abs(frame[channel]));
  }
  const auto requiredGain = peak > kMasterLimiterCeiling
      ? kMasterLimiterCeiling / peak
      : 1.0f;
  if (requiredGain < masterLimiterGain_) {
    masterLimiterGain_ = requiredGain;
  } else {
    masterLimiterGain_ += (1.0f - masterLimiterGain_) * masterLimiterRelease_;
    masterLimiterGain_ = std::min(masterLimiterGain_, requiredGain);
  }
  for (std::size_t channel = 0; channel < channels; ++channel) {
    frame[channel] *= masterLimiterGain_;
  }
}

// Reads the control-thread state once per block: the click keeps its own frame
// clock, so its timing never depends on how often the interface calls back.
bool NativeEngineRuntime::beginMetronomeBlock() noexcept {
  // Volume is a gate on the running waveform, not part of the beat trigger.
  // This also mutes long sampled clicks without waiting for the next beat.
  metronomeBlockVolume_ = metronomeVolume_.load(std::memory_order_acquire);
  if (!metronomeEnabled_.load(std::memory_order_acquire)) {
    metronomeWasEnabled_ = false;
    metronomeClickFrame_ = 0;
    metronomeClickLength_ = 0;
    return false;
  }
  const auto resetRequested = metronomeResetRequested_.exchange(false, std::memory_order_acq_rel);
  if (!metronomeWasEnabled_ || resetRequested) {
    metronomeWasEnabled_ = true;
    metronomeFramesUntilBeat_ = 0.0;
    metronomeBeatIndex_ = 0;
    metronomeClickFrame_ = 0;
    metronomeClickLength_ = 0;
  }
  return true;
}

void NativeEngineRuntime::addMetronome(
    float* left, float* right, std::size_t frames) noexcept {
  if (left == nullptr || right == nullptr || frames == 0) return;
  if (!beginMetronomeBlock()) return;
  for (std::size_t frame = 0; frame < frames; ++frame) {
    const auto sample = renderMetronomeSample();
    left[frame] += sample[0];
    right[frame] += sample[1];
  }
}

void NativeEngineRuntime::addMetronomeInterleaved(
    float* output, std::size_t frames, std::size_t channels, float* record) noexcept {
  if (output == nullptr || frames == 0 || channels == 0) return;
  if (!beginMetronomeBlock()) return;
  // Uma saída que a interface atual não tem cai de volta em 1+2 em vez de sumir.
  const auto requested = static_cast<std::size_t>(metronomeOutputStart_.load(std::memory_order_acquire));
  const auto first = requested < channels ? requested : 0;
  const bool stereo = metronomeOutputCount_.load(std::memory_order_acquire) == 2 && first + 1 < channels;
  std::array<float, 2> blockPeaks{};
  for (std::size_t frame = 0; frame < frames; ++frame) {
    const auto sample = renderMetronomeSample();
    if (record) {
      record[frame * 2] += sample[0];
      record[frame * 2 + 1] += sample[1];
    }
    auto* destination = output + frame * channels;
    if (stereo) {
      destination[first] += sample[0];
      destination[first + 1] += sample[1];
      blockPeaks[0] = std::max(blockPeaks[0], std::abs(sample[0]));
      blockPeaks[1] = std::max(blockPeaks[1], std::abs(sample[1]));
    } else {
      const auto mono = (sample[0] + sample[1]) * 0.5f;
      destination[first] += mono;
      blockPeaks[0] = std::max(blockPeaks[0], std::abs(mono));
    }
  }
  const auto sides = stereo ? 2u : 1u;
  for (std::size_t channel = 0; channel < sides; ++channel) {
    auto previous = metronomePeaks_[channel].load(std::memory_order_relaxed);
    while (blockPeaks[channel] > previous && !metronomePeaks_[channel].compare_exchange_weak(
        previous, blockPeaks[channel], std::memory_order_release, std::memory_order_relaxed)) {}
  }
}

std::array<float, 2> NativeEngineRuntime::renderMetronomeSample() noexcept {
  constexpr double kPi = 3.14159265358979323846;
  if (metronomeFramesUntilBeat_ <= 0.0) {
    const auto sound = metronomeClickSound_.load(std::memory_order_acquire);
    const auto accented = metronomeAccentEnabled_.load(std::memory_order_acquire) &&
                          metronomeBeatIndex_ == 0;
    const float baseFrequency = sound == 2 ? 1900.0f : sound == 3 ? 760.0f : 1350.0f;
    const float duration = sound == 2 ? 0.032f : sound == 3 ? 0.072f : 0.045f;
    metronomeClickFrequency_ = baseFrequency * (accented ? 1.28f : 1.0f);
    metronomeClickAmplitude_ = accented ? 1.33f : 1.0f;
    metronomeClickWaveform_ = sound;
    metronomeClickFrame_ = 0;
    metronomeClickLength_ = sound == 5 && !metronomeClick5Left_.empty()
        ? metronomeClick5Left_.size()
        : sound == 4 && !metronomeClick4Left_.empty() ? metronomeClick4Left_.size()
        : std::max<std::size_t>(1, static_cast<std::size_t>(sampleRate_ * duration));

    const auto bpm = static_cast<double>(
        metronomeBpm_.load(std::memory_order_acquire));
    const auto speed = metronomeDoubleTimeEnabled_.load(std::memory_order_acquire) ? 2.0 : 1.0;
    const auto denominator = static_cast<double>(
        metronomeDenominator_.load(std::memory_order_acquire));
    metronomeFramesUntilBeat_ += sampleRate_ * 60.0 / bpm * (4.0 / denominator) / speed;
    const auto beatsPerMeasure = static_cast<std::size_t>(
        metronomeNumerator_.load(std::memory_order_acquire)) *
        (speed > 1.0 ? 2u : 1u);
    metronomeBeatIndex_ = (metronomeBeatIndex_ + 1) %
        std::max<std::size_t>(1, beatsPerMeasure);
  }
  metronomeFramesUntilBeat_ -= 1.0;

  if (metronomeClickFrame_ >= metronomeClickLength_) return {0.0f, 0.0f};
  if (metronomeClickWaveform_ == 4 && metronomeClickFrame_ < metronomeClick4Left_.size()) {
    const auto frame = metronomeClickFrame_++;
    return {
      metronomeClick4Left_[frame] * metronomeClickAmplitude_ * metronomeBlockVolume_,
      metronomeClick4Right_[frame] * metronomeClickAmplitude_ * metronomeBlockVolume_,
    };
  }
  if (metronomeClickWaveform_ == 5 && metronomeClickFrame_ < metronomeClick5Left_.size()) {
    const auto frame = metronomeClickFrame_++;
    return {
      metronomeClick5Left_[frame] * metronomeClickAmplitude_ * metronomeBlockVolume_,
      metronomeClick5Right_[frame] * metronomeClickAmplitude_ * metronomeBlockVolume_,
    };
  }
  const auto frame = static_cast<double>(metronomeClickFrame_++);
  const auto length = static_cast<double>(metronomeClickLength_);
  const auto time = frame / sampleRate_;
  const auto phase = 2.0 * kPi * static_cast<double>(metronomeClickFrequency_) * time;
  const auto attackFrames = std::max(1.0, sampleRate_ * 0.0015);
  const auto attack = std::min(1.0, frame / attackFrames);
  const auto decay = std::exp(-7.0 * frame / length);
  const auto oscillator = metronomeClickWaveform_ == 2
      ? (std::sin(phase) >= 0.0 ? 1.0 : -1.0)
      : metronomeClickWaveform_ == 3
          ? (2.0 / kPi) * std::asin(std::sin(phase))
          : std::sin(phase);
  const auto sample = static_cast<float>(oscillator * attack * decay) * metronomeClickAmplitude_ * metronomeBlockVolume_;
  return {sample, sample};
}

HookKeysEngine::SynthModules NativeEngineRuntime::modulePointers(
    const std::array<std::unique_ptr<TinySoundFontModule>, kModuleCount>& modules,
    CatSynthModule* synth) noexcept {
  HookKeysEngine::SynthModules pointers{};
  for (std::size_t index = 0; index < modules.size(); ++index) pointers[index] = modules[index].get();
  // Módulo 7 (índice 6) é o Organ, não o TinySoundFontModule avulso do
  // array: uma instância só, compartilhada por todas as camadas de preset.
  pointers[6] = organModule_.get();
  pointers[kSynthModule] = synth;
  return pointers;
}

bool NativeEngineRuntime::startRecording(const char* utf8Path, std::uint32_t sources) noexcept {
  try {
    return recorder_.start(utf8Path, sampleRate_, sources);
  } catch (...) {
    return false;
  }
}

double NativeEngineRuntime::stopRecording() noexcept {
  try {
    return recorder_.stop();
  } catch (...) {
    return -1.0;
  }
}

} // namespace hook_keys
