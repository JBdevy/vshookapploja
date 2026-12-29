#include "hook_keys/HookKeysEngine.hpp"
#include "hook_keys/EqSpectrum.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>

namespace hook_keys {

namespace {
constexpr std::uint8_t kMessageTypeMask = 0xF0;
constexpr std::uint8_t kNoteOff = 0x80;
constexpr std::uint8_t kNoteOn = 0x90;
constexpr std::uint8_t kControlChange = 0xB0;
constexpr std::uint8_t kPitchBend = 0xE0;
constexpr std::uint8_t kModulationController = 1;
constexpr std::uint8_t kSustainController = 64;
constexpr std::uint8_t kAllSoundOffController = 120;
constexpr std::uint8_t kAllNotesOffController = 123;
constexpr float kSampleModuleOutputTrim = 1.58489319f; // +4 dB on sample modules 1–4
constexpr float kModuleLimiterCeiling = 0.97723722096f; // -0.2 dBFS
constexpr float kModuleLimiterReleaseSeconds = 0.08f;

std::uint8_t applyVelocityCurve(std::uint8_t velocity, const std::array<std::uint8_t, 5>& curve,
                                const std::array<std::uint8_t, 5>& inputs) noexcept {
  const auto mapped = mapVelocityCurve(static_cast<float>(velocity), curve, inputs);
  return static_cast<std::uint8_t>(std::clamp(std::lround(mapped), 1L, 127L));
}
}

HookKeysEngine::HookKeysEngine(SynthModules modules, EngineSettings settings)
    : modules_(modules), settings_(settings) {
  settings_.normalize();
  for (auto& module : modulePeaks_) {
    for (auto& peak : module) peak.store(0.0f, std::memory_order_relaxed);
  }
  for (auto& peak : compressorInputPeaks_) peak.store(0.0f, std::memory_order_relaxed);
  for (auto& peak : compressorOutputPeaks_) peak.store(0.0f, std::memory_order_relaxed);
  for (auto& request : compressorMeterRequests_) request.store(false, std::memory_order_relaxed);
  for (auto& noise : pedalNoise_) noise.prepare(settings_.sampleRate);
  for (auto& noise : releaseNoise_) noise.prepare(settings_.sampleRate);
  currentModuleGains_.fill(1.0f);
  moduleGainSteps_.fill(0.0f);
  moduleGainRampFrames_.fill(0);
  moduleGainConfigured_.fill(false);
  moduleLimiterGains_.fill(1.0f);
  moduleLimiterRelease_ = 1.0f - std::exp(
      -1.0f / (static_cast<float>(settings_.sampleRate) * kModuleLimiterReleaseSeconds));
  scratchLeft_.resize(settings_.maximumBlockFrames);
  scratchRight_.resize(settings_.maximumBlockFrames);
  for (std::size_t index = 0; index < kModuleCount; ++index) {
    if (!playerHasModule(index)) continue;
    configs_[index].polyphony = defaultModulePolyphony(index);
    effects_[index].prepare(settings_.sampleRate, index == 6);
    effects_[index].setTempo(settings_.tempoBpm);
  }
  for (auto& moduleNotes : activeNotes_) {
    for (auto& inputNotes : moduleNotes) inputNotes.fill(-1);
  }
  for (auto& moduleOrders : activeNoteOrders_) {
    for (auto& inputOrders : moduleOrders) inputOrders.fill(0);
  }
  for (auto& moduleCounts : activeNoteCounts_) {
    for (auto& inputCounts : moduleCounts) inputCounts.fill(0);
  }
  sustainDown_.fill(false);
}

bool HookKeysEngine::enqueueMidi(MidiMessage message) noexcept {
  if (message.inputSlot >= kMidiInputCount) {
    const auto type = static_cast<std::uint8_t>(message.status & kMessageTypeMask);
    const auto virtualInput = message.inputSlot == kKeyboardBroadcastInput ||
        (message.inputSlot >= kArpeggiatorInputBase && message.inputSlot < kRoutableMidiInputCount);
    const auto virtualMessage = type == kNoteOn || type == kNoteOff ||
        (message.inputSlot == kKeyboardBroadcastInput &&
         (type == kControlChange || type == kPitchBend));
    if (!virtualInput || !virtualMessage) return false;
  }
  message.data1 = std::min<std::uint8_t>(message.data1, 127);
  message.data2 = std::min<std::uint8_t>(message.data2, 127);
  return push(EngineCommand::midiMessage(message));
}

bool HookKeysEngine::setModuleConfig(std::size_t moduleIndex, ModuleConfig config) noexcept {
  if (moduleIndex >= kModuleCount) return false;
  if (!playerHasModule(moduleIndex)) return true;
  config.normalize();
  // Linha do Delay e IR do Reverb nascem aqui, na thread de controle, antes
  // de a configuração que os liga chegar ao callback.
  effects_[moduleIndex].prepareFor(config.effects);
  return setPreparedModuleConfig(moduleIndex, config);
}

bool HookKeysEngine::setPreparedModuleConfig(std::size_t moduleIndex, ModuleConfig config) noexcept {
  if (!config.nativeArpeggiator.valid() || (moduleIndex == 6 && config.nativeArpeggiator.enabled)) return false;
  if (moduleIndex >= kModuleCount) return false;
  if (!playerHasModule(moduleIndex)) return true;
  config.normalize();
  return push(EngineCommand::configureModule(moduleIndex, config));
}

bool HookKeysEngine::setTempoBpm(float tempoBpm) noexcept {
  return push(EngineCommand::tempo(std::clamp(tempoBpm, 60.0f, 300.0f)));
}

bool HookKeysEngine::setModuleEnabledMask(std::uint16_t mask) noexcept {
  EngineCommand command;
  command.type = CommandType::setModuleEnabledMask;
  command.moduleEnabledMask = mask;
  return push(command);
}

bool HookKeysEngine::prepareModuleReverb(std::size_t moduleIndex, std::uint8_t impulse, float tail) noexcept {
  return moduleIndex < kModuleCount && (!playerHasModule(moduleIndex) || effects_[moduleIndex].prepareReverbImpulse(impulse, tail));
}

bool HookKeysEngine::prepareModuleDelay(std::size_t moduleIndex) noexcept {
  return moduleIndex < kModuleCount && (!playerHasModule(moduleIndex) || effects_[moduleIndex].prepareDelayLines());
}

bool HookKeysEngine::setGlobalTranspose(int semitones) noexcept {
  return push(EngineCommand::globalTranspose(
      static_cast<std::int8_t>(std::clamp(semitones, -60, 60))));
}

bool HookKeysEngine::stopAllNotes() noexcept {
  return push(EngineCommand::panic());
}

void HookKeysEngine::excludeSharedModuleFromTail(std::size_t moduleIndex) noexcept {
  if (moduleIndex < kModuleCount) tailExcludedModules_[moduleIndex] = true;
}

void HookKeysEngine::setNoteReceivers(const SynthModules& synths) noexcept {
  for (std::size_t index = 0; index < kModuleCount; ++index) {
    if (noteReceivers_[index] == synths[index]) continue;
    // As teclas presas eram do som anterior: o Vocoder apaga as dele sozinho, o SF2 solta aqui.
    if (noteReceivers_[index] == nullptr && modules_[index] != nullptr && modules_[index]->hasActiveVoices()) {
      if (sustainDown_[index]) modules_[index]->controlChange(kSustainController, 0);
      modules_[index]->allNotesOff();
    }
    if (moduleHasActiveNotes(index)) clearActiveNoteState(index);
    noteReceivers_[index] = synths[index];
    if (sustainDown_[index] && noteSynth(index) != nullptr) noteSynth(index)->controlChange(kSustainController, 127);
  }
}

void HookKeysEngine::keepNoteReceivers(const SynthModules& synths) noexcept {
  for (std::size_t index = 0; index < kModuleCount; ++index) {
    if (noteReceivers_[index] == nullptr || noteReceivers_[index] == synths[index]) continue;
    noteReceivers_[index] = nullptr;
    clearActiveNoteState(index);
  }
}

void HookKeysEngine::retirePedalNoise() noexcept {
  pedalNoiseRetired_ = true;
  for (auto& noise : pedalNoise_) noise.release();
}

void HookKeysEngine::clearSuspendedModule(std::size_t moduleIndex) noexcept {
  sustainDown_[moduleIndex] = false;
  clearActiveNoteState(moduleIndex);
  effects_[moduleIndex].reset();
  moduleLimiterGains_[moduleIndex] = 1.0f;
}

void HookKeysEngine::render(float* left, float* right, std::size_t frames, EqSpectrum* spectrum) noexcept {
  if (left == nullptr || right == nullptr || frames == 0) return;
  std::fill_n(left, frames, 0.0f);
  std::fill_n(right, frames, 0.0f);

  for (auto* synth : modules_) {
    if (synth != nullptr) synth->beginBlock();
  }
  for (auto* felt : feltSynths_) if (felt != nullptr) felt->beginBlock();
  for (auto* noise : releaseNoiseSynths_) if (noise != nullptr) noise->beginBlock();

  EngineCommand command;
  while (commands_.tryPop(command)) applyCommand(command);
  pedalNoiseMuted_ = false;

  std::size_t rendered = 0;
  while (rendered < frames) {
    const auto blockFrames = beginArpeggiatorSlice(std::min(settings_.maximumBlockFrames, frames - rendered));
    int spectrumChannel = -1;
    const int spectrumModule = spectrum ? spectrum->captureModule(&spectrumChannel) : -1;
    for (std::size_t index = 0; index < kModuleCount; ++index) {
      // Desligar o módulo só fecha a porta do MIDI: o que já estava soando
      // continua até acabar, então ele segue sendo renderizado.
      auto* synth = modules_[index];
      // Canal do drummer: o tap vai para dentro do DrummerBus, não para o EQ do módulo.
      auto* moduleTap = static_cast<int>(index) == spectrumModule ? spectrum : nullptr;
      auto* tap = spectrumChannel < 0 ? moduleTap : nullptr;
      auto* channelTap = spectrumChannel < 0 ? nullptr : moduleTap;
      if (synth == nullptr || synth->suspended() || tailExcludedModules_[index]) {
        if (moduleTap) moduleTap->append(nullptr, nullptr, blockFrames);
        continue;
      }
      if (synth->canSkipRenderingWhenIdle() && !synth->hasActiveVoices() &&
          !effects_[index].requiresSilentProcessing() && !pedalNoise_[index].active() &&
          !releaseNoise_[index].active() && !releaseNoiseSamplerActive(index) && !feltActive(index)) {
        // O relógio do fader pertence ao áudio, não às vozes. Se a rampa
        // congelar durante o silêncio, a primeira nota seguinte começa no
        // ganho antigo e faz um vai-e-volta antes de alcançar o valor salvo.
        if (moduleTap) moduleTap->append(nullptr, nullptr, blockFrames);
        advanceSilentModuleGain(index, blockFrames);
        moduleLimiterGains_[index] = 1.0f;
        continue;
      }
      std::fill_n(scratchLeft_.data(), blockFrames, 0.0f);
      std::fill_n(scratchRight_.data(), blockFrames, 0.0f);
      synth->renderAdd(scratchLeft_.data(), scratchRight_.data(), blockFrames, 1.0f);
      if (channelTap) channelTap->append(nullptr, nullptr, blockFrames);
      const auto processorLevels = effects_[index].process(
          scratchLeft_.data(), scratchRight_.data(), blockFrames,
          compressorMeterRequests_[index].exchange(false, std::memory_order_acq_rel), tap);
      publishProcessorLevels(index, processorLevels);
      // Pedal Noise e Release Noise entram depois dos efeitos do Settings (EQ,
      // Amp/drive, Compressor, Chorus, Reverb...): nenhum efeito mexe neles.
      pedalNoise_[index].renderAdd(scratchLeft_.data(), scratchRight_.data(), blockFrames);
      releaseNoise_[index].renderAdd(scratchLeft_.data(), scratchRight_.data(), blockFrames);
      renderReleaseNoiseSampler(index, scratchLeft_.data(), scratchRight_.data(), blockFrames);
      renderFelt(index, scratchLeft_.data(), scratchRight_.data(), blockFrames);
      float leftPeak = 0.0f;
      float rightPeak = 0.0f;
      for (std::size_t frame = 0; frame < blockFrames; ++frame) {
        const auto gain = nextModuleGain(index);
        auto sampleLeft = scratchLeft_[frame] * gain;
        auto sampleRight = scratchRight_[frame] * gain;
        applyModuleLimiter(index, sampleLeft, sampleRight);
        leftPeak = std::max(leftPeak, std::abs(sampleLeft));
        rightPeak = std::max(rightPeak, std::abs(sampleRight));
        left[rendered + frame] += sampleLeft;
        right[rendered + frame] += sampleRight;
        scratchLeft_[frame] = sampleLeft;
        scratchRight_[frame] = sampleRight;
      }
      publishModulePeak(index, leftPeak, rightPeak);
    }
    advanceArpeggiators(blockFrames);
    moduleGainRendered_.fill(true);
    rendered += blockFrames;
  }
}

void HookKeysEngine::renderInterleaved(float* output, std::size_t frames, std::size_t channels,
                                       EqSpectrum* spectrum, float* organOutput,
                                       float* organLastFrame) noexcept {
  if (output == nullptr || frames == 0 || channels == 0) return;
  channels = std::min<std::size_t>(channels, 32);
  std::fill_n(output, frames * channels, 0.0f);
  if (organOutput) std::fill_n(organOutput, frames * channels, 0.0f);
  if (organLastFrame) std::fill_n(organLastFrame, channels, 0.0f);
  for (auto* synth : modules_) if (synth != nullptr) synth->beginBlock();
  for (auto* felt : feltSynths_) if (felt != nullptr) felt->beginBlock();
  for (auto* noise : releaseNoiseSynths_) if (noise != nullptr) noise->beginBlock();
  EngineCommand command;
  while (commands_.tryPop(command)) applyCommand(command);
  pedalNoiseMuted_ = false;
  if (auxiliary_) for (std::size_t index = 0; index < kModuleCount; ++index)
    if (auto* auxiliary = (*auxiliary_)[index]) auxiliary->followModuleConfig(configs_[index]);
  std::size_t rendered = 0;
  while (rendered < frames) {
    const auto blockFrames = beginArpeggiatorSlice(std::min(settings_.maximumBlockFrames, frames - rendered));
    int spectrumChannel = -1;
    const int spectrumModule = spectrum ? spectrum->captureModule(&spectrumChannel) : -1;
    for (std::size_t index = 0; index < kModuleCount; ++index) {
      auto* synth = modules_[index];
      auto* auxiliary = auxiliary_ ? (*auxiliary_)[index] : nullptr;
      const auto& config = configs_[index];
      // Canal do drummer: o tap vai para dentro do DrummerBus, não para o EQ do módulo.
      auto* moduleTap = static_cast<int>(index) == spectrumModule ? spectrum : nullptr;
      auto* tap = spectrumChannel < 0 ? moduleTap : nullptr;
      auto* channelTap = spectrumChannel < 0 ? nullptr : moduleTap;
      const bool synthLive = synth != nullptr && !synth->suspended();
      if ((!synthLive && auxiliary == nullptr) || tailExcludedModules_[index] || config.outputChannelStart >= channels) {
        if (moduleTap) moduleTap->append(nullptr, nullptr, blockFrames);
        continue;
      }
      const bool synthIdle = !synthLive || (synth->canSkipRenderingWhenIdle() && !synth->hasActiveVoices());
      const bool auxiliaryIdle = auxiliary == nullptr || !auxiliary->hasActiveVoices();
      if (synthIdle && auxiliaryIdle &&
          !effects_[index].requiresSilentProcessing() && !pedalNoise_[index].active() &&
          !releaseNoise_[index].active() && !releaseNoiseSamplerActive(index) && !feltActive(index)) {
        if (moduleTap) moduleTap->append(nullptr, nullptr, blockFrames);
        advanceSilentModuleGain(index, blockFrames);
        moduleLimiterGains_[index] = 1.0f;
        continue;
      }
      std::fill_n(scratchLeft_.data(), blockFrames, 0.0f);
      std::fill_n(scratchRight_.data(), blockFrames, 0.0f);
      if (synthLive) synth->renderAdd(scratchLeft_.data(), scratchRight_.data(), blockFrames, 1.0f);
      if (auxiliary == nullptr && soundReplaced_[index]) {
        // Cauda de um preset com o SF2 no Vocoder: sai em 4 ms (os efeitos dele continuam caindo).
        const float step = 1.0f / (static_cast<float>(settings_.sampleRate) * 0.004f);
        for (std::size_t frame = 0; frame < blockFrames; ++frame) {
          replacedGain_[index] = std::max(0.0f, replacedGain_[index] - step);
          scratchLeft_[frame] *= replacedGain_[index];
          scratchRight_[frame] *= replacedGain_[index];
        }
      }
      if (auxiliary) {
        auxiliary->setSpectrumTap(channelTap, spectrumChannel);
        auxiliary->renderAdd(scratchLeft_.data(), scratchRight_.data(), blockFrames, 1.0f);
        auxiliary->setSpectrumTap(nullptr, -1);
        soundReplaced_[index] = auxiliary->replacesSound();
        replacedGain_[index] = 1.0f;
      } else if (channelTap) {
        channelTap->append(nullptr, nullptr, blockFrames);
      }
      const auto processorLevels = effects_[index].process(
          scratchLeft_.data(), scratchRight_.data(), blockFrames,
          compressorMeterRequests_[index].exchange(false, std::memory_order_acq_rel), tap);
      publishProcessorLevels(index, processorLevels);
      // Pedal Noise e Release Noise entram depois dos efeitos do Settings (EQ,
      // Amp/drive, Compressor, Chorus, Reverb...): nenhum efeito mexe neles.
      pedalNoise_[index].renderAdd(scratchLeft_.data(), scratchRight_.data(), blockFrames);
      releaseNoise_[index].renderAdd(scratchLeft_.data(), scratchRight_.data(), blockFrames);
      renderReleaseNoiseSampler(index, scratchLeft_.data(), scratchRight_.data(), blockFrames);
      renderFelt(index, scratchLeft_.data(), scratchRight_.data(), blockFrames);
      const auto first = static_cast<std::size_t>(config.outputChannelStart);
      const bool stereo = config.outputChannelCount == 2 && first + 1 < channels;
      auto* moduleOutput = index == 6 && organOutput ? organOutput : output;
      const auto routeSignal = [&](float* destination, float left, float right) {
        if (stereo && !config.outputDualMono) {
          destination[first] += left;
          destination[first + 1] += right;
        } else {
          // MONO uses intentional L+R, while a one-channel stereo route uses the average.
          const float mono = (left + right) * (config.outputDualMono ? 1.0f : 0.5f);
          destination[first] += mono;
          if (stereo) destination[first + 1] += mono;
        }
      };
      float leftPeak = 0.0f;
      float rightPeak = 0.0f;
      for (std::size_t frame = 0; frame < blockFrames; ++frame) {
        const auto gain = nextModuleGain(index);
        auto sampleLeft = scratchLeft_[frame] * gain;
        auto sampleRight = scratchRight_[frame] * gain;
        applyModuleLimiter(index, sampleLeft, sampleRight);
        leftPeak = std::max(leftPeak, std::abs(sampleLeft));
        rightPeak = std::max(rightPeak, std::abs(sampleRight));
        routeSignal(moduleOutput + (rendered + frame) * channels, sampleLeft, sampleRight);
        if (recordTap_) {
          recordTap_[(rendered + frame) * 2] += sampleLeft;
          recordTap_[(rendered + frame) * 2 + 1] += sampleRight;
        }
        scratchLeft_[frame] = sampleLeft;
        scratchRight_[frame] = sampleRight;
      }
      if (index == 6 && organLastFrame && rendered + blockFrames == frames)
        routeSignal(organLastFrame, scratchLeft_[blockFrames - 1], scratchRight_[blockFrames - 1]);
      publishModulePeak(index, leftPeak, rightPeak);
    }
    advanceArpeggiators(blockFrames);
    moduleGainRendered_.fill(true);
    rendered += blockFrames;
  }
}

std::uint64_t HookKeysEngine::droppedCommandCount() const noexcept {
  return droppedCommands_.load(std::memory_order_relaxed);
}

std::size_t HookKeysEngine::beginArpeggiatorSlice(std::size_t limit) noexcept {
  for (std::size_t index = 0; index < kModuleCount; ++index) {
    if (!configs_[index].nativeArpeggiator.enabled || !modules_[index] || tailExcludedModules_[index]) continue;
    const auto input = arpeggiatorInputForModule(index);
    limit = arpeggiators_[index].begin(configs_[index].nativeArpeggiator, settings_.sampleRate,
        settings_.tempoBpm, limit, [this, input, index](auto note, auto velocity) {
          // A muted module admits no new notes; its generated note-off still runs.
          if (velocity) { if (configs_[index].enabled) routeNoteOn(input, note, velocity); }
          else routeNoteOff(input, note);
        });
  }
  return limit;
}

void HookKeysEngine::advanceArpeggiators(std::size_t frames) noexcept {
  for (std::size_t index = 0; index < kModuleCount; ++index) {
    if (configs_[index].nativeArpeggiator.enabled)
      arpeggiators_[index].advance(frames, settings_.sampleRate, settings_.tempoBpm);
  }
}

bool HookKeysEngine::hasActiveVoices() const noexcept {
  for (std::size_t index = 0; index < kModuleCount; ++index) {
    if (modules_[index] == nullptr) continue;
    if (configs_[index].nativeArpeggiator.enabled && arpeggiators_[index].active()) return true;
    // Para um instrumento compartilhado, só o estado de roteamento desta
    // camada mantém a cauda viva. As vozes físicas são renderizadas uma única
    // vez pela camada atual.
    if (tailExcludedModules_[index]) {
      if (moduleHasActiveNotes(index)) return true;
      continue;
    }
    if (moduleHasActiveNotes(index) || modules_[index]->hasActiveVoices()) return true;
  }
  return false;
}

void HookKeysEngine::publishModulePeak(
    std::size_t index, float leftPeak, float rightPeak) noexcept {
  static_assert(std::atomic<float>::is_always_lock_free, "Meters must not lock the audio thread");
  const std::array<float, 2> peaks{leftPeak, rightPeak};
  for (std::size_t channel = 0; channel < peaks.size(); ++channel) {
    const auto peak = peaks[channel];
    if (!std::isfinite(peak)) continue;
    auto& destination = modulePeaks_[index][channel];
    auto previous = destination.load(std::memory_order_relaxed);
    while (peak > previous && !destination.compare_exchange_weak(
        previous, peak, std::memory_order_relaxed)) {}
  }
}

HookKeysEngine::ModulePeaks HookKeysEngine::consumeModulePeaks() noexcept {
  ModulePeaks peaks{};
  for (std::size_t index = 0; index < kModuleCount; ++index) {
    peaks[index * 2] = modulePeaks_[index][0].exchange(0.0f, std::memory_order_relaxed);
    peaks[index * 2 + 1] = modulePeaks_[index][1].exchange(0.0f, std::memory_order_relaxed);
  }
  return peaks;
}

HookKeysEngine::ModuleAnalysis HookKeysEngine::consumeModuleAnalysis(
    std::size_t moduleIndex) noexcept {
  ModuleAnalysis result{};
  if (moduleIndex >= kModuleCount) return result;
  compressorMeterRequests_[moduleIndex].store(true, std::memory_order_release);
  result[0] = compressorInputPeaks_[moduleIndex].exchange(0.0f, std::memory_order_relaxed);
  result[1] = compressorOutputPeaks_[moduleIndex].exchange(0.0f, std::memory_order_relaxed);
  return result;
}

void HookKeysEngine::publishProcessorLevels(
    std::size_t index, ModuleProcessorLevels levels) noexcept {
  const auto publish = [](std::atomic<float>& destination, float peak) {
    if (!std::isfinite(peak)) return;
    auto previous = destination.load(std::memory_order_relaxed);
    while (peak > previous && !destination.compare_exchange_weak(
        previous, peak, std::memory_order_relaxed)) {}
  };
  publish(compressorInputPeaks_[index], levels.compressorInput);
  publish(compressorOutputPeaks_[index], levels.compressorOutput);
}

float HookKeysEngine::nextModuleGain(std::size_t index) noexcept {
  if (moduleGainRampFrames_[index] > 0) {
    currentModuleGains_[index] += moduleGainSteps_[index];
    if (--moduleGainRampFrames_[index] == 0) {
      currentModuleGains_[index] = configs_[index].gainLinear;
    }
  }
  return isSampleModule(index) ? currentModuleGains_[index] * kSampleModuleOutputTrim : currentModuleGains_[index];
}

void HookKeysEngine::advanceSilentModuleGain(
    std::size_t index, std::size_t frames) noexcept {
  auto& remaining = moduleGainRampFrames_[index];
  if (remaining == 0 || frames == 0) return;
  if (frames >= remaining) {
    currentModuleGains_[index] = configs_[index].gainLinear;
    moduleGainSteps_[index] = 0.0f;
    remaining = 0;
    return;
  }
  currentModuleGains_[index] += moduleGainSteps_[index] * static_cast<float>(frames);
  remaining -= frames;
}

void HookKeysEngine::applyModuleLimiter(
    std::size_t index, float& left, float& right) noexcept {
  const auto peak = std::max(std::abs(left), std::abs(right));
  auto& limiterGain = moduleLimiterGains_[index];
  const auto requiredGain = peak > kModuleLimiterCeiling
      ? kModuleLimiterCeiling / peak
      : 1.0f;

  if (requiredGain < limiterGain) {
    // Ataque instantâneo: nenhum pico do módulo ultrapassa -0,2 dBFS.
    limiterGain = requiredGain;
  } else {
    limiterGain += (1.0f - limiterGain) * moduleLimiterRelease_;
    // Durante a soltura, um novo pico continua respeitando o teto.
    limiterGain = std::min(limiterGain, requiredGain);
  }

  left *= limiterGain;
  right *= limiterGain;
}

// O sampler tira 12 dB de folga: o Felt toca como foi gravado a 0 dB (como o Pedal Noise).
constexpr float kFeltSamplerCompensation = 3.98107171f;

void HookKeysEngine::renderFelt(std::size_t index, float* left, float* right, std::size_t frames) noexcept {
  auto* felt = feltSynths_[index];
  if (felt == nullptr || !felt->hasActiveVoices()) return;
  const float db = std::clamp(configs_[index].feltDb, -40.0f, 12.0f);
  felt->renderAdd(left, right, frames, std::pow(10.0f, db / 20.0f) * kFeltSamplerCompensation);
}

void HookKeysEngine::renderReleaseNoiseSampler(std::size_t index, float* left, float* right, std::size_t frames) noexcept {
  auto* noise = releaseNoiseSynths_[index];
  if (noise == nullptr || !noise->hasActiveVoices()) return;
  const float db = std::clamp(configs_[index].releaseNoiseDb, -40.0f, 12.0f);
  noise->renderAdd(left, right, frames, std::pow(10.0f, db / 20.0f) * kFeltSamplerCompensation);
}

void HookKeysEngine::setModuleGainTarget(std::size_t index, float target) noexcept {
  // Camada nova: nasce em 0 dB e o fader chega antes do primeiro bloco. Sem ter
  // soado ainda, vai direto ao valor (a rampa de 30 ms começava em 0 dB).
  if (!moduleGainRendered_[index]) {
    currentModuleGains_[index] = target;
    moduleGainSteps_[index] = 0.0f;
    moduleGainRampFrames_[index] = 0;
    return;
  }
  if (std::abs(target - currentModuleGains_[index]) < 0.000001f) {
    currentModuleGains_[index] = target;
    moduleGainSteps_[index] = 0.0f;
    moduleGainRampFrames_[index] = 0;
    return;
  }
  const auto frames = std::max<std::size_t>(1, static_cast<std::size_t>(settings_.sampleRate * 0.03));
  moduleGainSteps_[index] = (target - currentModuleGains_[index]) / static_cast<float>(frames);
  moduleGainRampFrames_[index] = frames;
}

void HookKeysEngine::applyCommand(const EngineCommand& command) noexcept {
  switch (command.type) {
    case CommandType::midi:
      routeMidi(command.midi);
      break;
    case CommandType::setModuleConfig:
      if (command.moduleIndex < kModuleCount) {
        const auto index = static_cast<std::size_t>(command.moduleIndex);
        const auto inputRouteChanged = configs_[index].midiInputSlot != command.moduleConfig.midiInputSlot;
        // Oct e Trs mudam a nota de destino: as vozes da altura antiga não
        // podem perder o Note Off.
        const auto octaveChanged = configs_[index].octaveShift != command.moduleConfig.octaveShift
            || configs_[index].transposeSemitones != command.moduleConfig.transposeSemitones;
        const auto arpChanged = configs_[index].nativeArpeggiator.enabled != command.moduleConfig.nativeArpeggiator.enabled;
        if (arpChanged || inputRouteChanged || octaveChanged) {
          const auto input = arpeggiatorInputForModule(index);
          arpeggiators_[index].reset([this, input](auto note, auto) { routeNoteOff(input, note); });
          if (command.moduleConfig.sustainInputEnabled) {
            for (std::uint8_t slot = 0; slot < 4; ++slot) {
              if (slot != kKeyboardBroadcastInput && command.moduleConfig.midiInputSlot != kAllMidiInputs &&
                  command.moduleConfig.midiInputSlot != slot) continue;
              for (std::uint8_t channel = 0; channel < 16; ++channel) {
                const bool pressed = physicalPedals_[slot * 16 + channel];
                arpeggiators_[index].sustain(slot, channel, pressed);
                if (pressed) arpeggiators_[index].sustain(NativeArpeggiator::kScreenInput, 0, true);
              }
            }
          }
        }
        if ((inputRouteChanged || octaveChanged || arpChanged) &&
            noteSynth(index) != nullptr) {
          // Uma voz iniciada numa oitava não pode sobreviver à troca e perder
          // seu Note Off. Limpa somente este módulo; as demais continuam.
          // Também zera CC64, pois o SF2 pode guardar uma cauda no pedal.
          if (sustainDown_[index]) {
            noteSynth(index)->controlChange(kSustainController, 0);
            if (feltSynths_[index] != nullptr) feltSynths_[index]->controlChange(kSustainController, 0);
          }
          sustainDown_[index] = false;
          if (moduleHasActiveNotes(index)) {
            noteSynth(index)->allNotesOff();
            if (feltSynths_[index] != nullptr) feltSynths_[index]->allNotesOff();
          }
          clearActiveNoteState(index);
        } else if (configs_[index].sustainInputEnabled &&
                   !command.moduleConfig.sustainInputEnabled && noteSynth(index) != nullptr) {
          arpeggiators_[index].releasePedals();
          if (sustainDown_[index]) {
            noteSynth(index)->controlChange(kSustainController, 0);
            if (feltSynths_[index] != nullptr) feltSynths_[index]->controlChange(kSustainController, 0);
          }
          sustainDown_[index] = false;
          releaseSustainedNotes(index);
        }
        if (!moduleGainConfigured_[index]) {
          // A primeira configuração vem antes de qualquer nota. Ela define o
          // ponto inicial, não é um movimento de fader a ser interpolado.
          currentModuleGains_[index] = command.moduleConfig.gainLinear;
          moduleGainSteps_[index] = 0.0f;
          moduleGainRampFrames_[index] = 0;
          moduleGainConfigured_[index] = true;
        } else if (configs_[index].gainLinear != command.moduleConfig.gainLinear) {
          setModuleGainTarget(index, command.moduleConfig.gainLinear);
        }
        if (configs_[index].modulationInputEnabled && !command.moduleConfig.modulationInputEnabled && noteSynth(index) != nullptr) {
          noteSynth(index)->controlChange(kModulationController, 0);
          effects_[index].setModulation(0);
        }
        // PITCH desligado com a roda fora do centro: o módulo volta à afinação normal.
        if (configs_[index].pitchBendInputEnabled && !command.moduleConfig.pitchBendInputEnabled && noteSynth(index) != nullptr) {
          noteSynth(index)->pitchBend(8192);
          if (feltSynths_[index] != nullptr) feltSynths_[index]->pitchBend(8192);
        }
        if (!command.moduleConfig.effects.compressor.enabled) {
          compressorInputPeaks_[index].store(0.0f, std::memory_order_relaxed);
          compressorOutputPeaks_[index].store(0.0f, std::memory_order_relaxed);
          compressorMeterRequests_[index].store(false, std::memory_order_release);
        }
        // Desligar a opção (ou o módulo) cala também o ruído que ainda soava.
        if (!command.moduleConfig.pedalNoise || !command.moduleConfig.enabled) pedalNoise_[index].release();
        if (!command.moduleConfig.releaseNoise || !command.moduleConfig.enabled) {
          releaseNoise_[index].release();
          if (releaseNoiseSynths_[index] != nullptr) releaseNoiseSynths_[index]->allNotesOff();
        }
        // Felt desligado solta o que ainda soava (o módulo desligado deixa a cauda terminar).
        if (!command.moduleConfig.felt && feltSynths_[index] != nullptr) feltSynths_[index]->allNotesOff();
        configs_[index] = command.moduleConfig;
        if (arpChanged && !configs_[index].nativeArpeggiator.enabled && configs_[index].sustainInputEnabled && noteSynth(index)) {
          bool down = false;
          for (std::size_t slot = 0; slot < 4; ++slot) {
            if (slot != kKeyboardBroadcastInput && configs_[index].midiInputSlot != kAllMidiInputs &&
                configs_[index].midiInputSlot != slot) continue;
            for (std::size_t channel = 0; channel < 16; ++channel) down = down || physicalPedals_[slot * 16 + channel];
          }
          sustainDown_[index] = down;
          noteSynth(index)->controlChange(kSustainController, down ? 127 : 0);
          if (feltSynths_[index] != nullptr) feltSynths_[index]->controlChange(kSustainController, down ? 127 : 0);
        }
        // O Organ tem dinâmica fixa de Hammond e não possui Velocity, Glide
        // ou Cutoff próprios. Presets antigos não podem reativar esses
        // controles invisíveis ao reenviar uma configuração salva.
        if (index == 6) {
          configs_[index].nativeArpeggiator.enabled = false;
          configs_[index].noVelocitySensitivity = true;
          configs_[index].velocityIgnoreAbove = 127;
          configs_[index].velocityIgnoreBelow = 0;
          configs_[index].velocityCeiling = 127;
          configs_[index].effects.cutoff.enabled = false;
        }
        while (moduleHeldNoteCount(index) > configs_[index].polyphony) {
          if (!stealOldestNote(index)) break;
        }
        if (modules_[index]) modules_[index]->setCutoffConfig(configs_[index].effects.cutoff);
        if (modules_[index]) modules_[index]->setNoVelocitySensitivity(configs_[index].noVelocitySensitivity);
        if (modules_[index]) modules_[index]->setVelocityDepth(configs_[index].velocityAmpDepth);
        if (modules_[index]) modules_[index]->setAmpVelocityCurve(configs_[index].ampVelocityCurve, configs_[index].ampVelocityInputs);
        if (modules_[index]) modules_[index]->setVoiceMode(configs_[index].mono, configs_[index].legato);
        if (modules_[index]) modules_[index]->setTuning(configs_[index].tuningSemitones);
        if (auto* noise = releaseNoiseSynths_[index]) {
          // O Release Noise segue o velocity e o Amp da nota solta; o Tuner não mexe nele.
          noise->setNoVelocitySensitivity(configs_[index].noVelocitySensitivity);
          noise->setVelocityDepth(configs_[index].velocityAmpDepth);
          noise->setAmpVelocityCurve(configs_[index].ampVelocityCurve, configs_[index].ampVelocityInputs);
        }
        if (auto* felt = feltSynths_[index]) {
          // O Felt segue o velocity, o Amp e o Tuner do piano.
          felt->setNoVelocitySensitivity(configs_[index].noVelocitySensitivity);
          felt->setVelocityDepth(configs_[index].velocityAmpDepth);
          felt->setAmpVelocityCurve(configs_[index].ampVelocityCurve, configs_[index].ampVelocityInputs);
          felt->setTuning(configs_[index].tuningSemitones);
        }
        auto sharedEffects = configs_[index].effects;
        // Cutoff belongs to each voice, never to the sum of a polyphonic chord.
        sharedEffects.cutoff.enabled = false;
        effects_[index].setConfig(sharedEffects, settings_.tempoBpm);
      }
      break;
    case CommandType::setTempo:
      settings_.tempoBpm = std::clamp(command.tempoBpm, 60.0f, 300.0f);
      for (auto& processor : effects_) processor.setTempo(settings_.tempoBpm);
      break;
    case CommandType::allNotesOff:
      applyAllNotesOff();
      break;
    case CommandType::setGlobalTranspose:
      settings_.globalTransposeSemitones = command.globalTransposeSemitones;
      break;
    case CommandType::setModuleEnabledMask:
      for (std::size_t index = 0; index < kModuleCount; ++index) {
        configs_[index].enabled = (command.moduleEnabledMask & (1u << index)) != 0;
        if (!configs_[index].enabled) {
          pedalNoise_[index].release();
          releaseNoise_[index].release();
          if (releaseNoiseSynths_[index] != nullptr) releaseNoiseSynths_[index]->allNotesOff();
        }
      }
      break;
  }
}

void HookKeysEngine::routeMidi(const MidiMessage& message) noexcept {
  const auto type = static_cast<std::uint8_t>(message.status & kMessageTypeMask);
  if (message.inputSlot < kArpeggiatorInputBase) {
    if (type == kControlChange && message.data1 == kSustainController)
      physicalPedals_[message.inputSlot * 16 + (message.status & 15)] = message.data2 >= 64;
    for (std::size_t index = 0; index < kModuleCount; ++index) {
      const auto& config = configs_[index];
      if (!config.nativeArpeggiator.enabled) continue;
      const bool accepts = config.midiInputSlot == kAllMidiInputs ||
          message.inputSlot == kKeyboardBroadcastInput || config.midiInputSlot == message.inputSlot;
      const bool on = type == kNoteOn && message.data2 != 0;
      const bool off = type == kNoteOff || (type == kNoteOn && message.data2 == 0);
      if (on && accepts && config.enabled && message.data1 >= config.lowNote &&
          message.data1 <= config.highNote && message.data2 <= config.velocityIgnoreAbove &&
          message.data2 >= config.velocityIgnoreBelow) {
        arpeggiators_[index].note(message.inputSlot, message.status & 15, message.data1, message.data2);
      } else if (off) {
        arpeggiators_[index].note(message.inputSlot, message.status & 15, message.data1, 0);
      } else if (type == kControlChange && message.data1 == kSustainController && accepts && config.sustainInputEnabled) {
        arpeggiators_[index].sustain(message.inputSlot, message.status & 15, message.data2 >= 64);
        // O pedal do teclado também segura as teclas tocadas na tela do módulo.
        arpeggiators_[index].sustain(NativeArpeggiator::kScreenInput, 0, message.data2 >= 64);
      }
    }
  }
  if (const auto screenModule = screenInputModule(message.inputSlot); screenModule >= 0) {
    // Teclado da tela do Synth com o Arpeggiator ligado: as teclas alimentam só o dele.
    const auto index = static_cast<std::size_t>(screenModule);
    const auto& config = configs_[index];
    if (config.nativeArpeggiator.enabled) {
      if (type == kNoteOff || (type == kNoteOn && message.data2 == 0)) {
        arpeggiators_[index].note(NativeArpeggiator::kScreenInput, 0, message.data1, 0);
      } else if (type == kNoteOn && config.enabled && message.data1 >= config.lowNote &&
          message.data1 <= config.highNote && message.data2 <= config.velocityIgnoreAbove &&
          message.data2 >= config.velocityIgnoreBelow) {
        arpeggiators_[index].note(NativeArpeggiator::kScreenInput, 0, message.data1, message.data2);
      }
    }
  }
  if (type == kNoteOn && message.data2 > 0) {
    routeNoteOn(message.inputSlot, message.data1, message.data2);
    return;
  }
  if (type == kNoteOff || (type == kNoteOn && message.data2 == 0)) {
    routeNoteOff(message.inputSlot, message.data1);
    return;
  }
  if (type == kControlChange) {
    if (message.data1 == kAllSoundOffController || message.data1 == kAllNotesOffController) {
      applyAllNotesOff();
      return;
    }
    for (std::size_t index = 0; index < kModuleCount; ++index) {
      auto* synth = noteSynth(index);
      const auto& config = configs_[index];
      if (synth == nullptr) continue;
      // Módulo desligado (inclusive temporariamente por Solo) fecha a porta
      // para notas e controles, mas continua acompanhando o pedal sustain.
      // Assim uma cauda pode ser sustentada/solta sem o módulo receber notas
      // novas enquanto estiver fora do Solo.
      const auto sustainMessage = message.data1 == kSustainController;
      if (!config.enabled && !sustainMessage) continue;
      // O módulo tocado pelo arpeggiator recebe as notas pela entrada gerada,
      // mas roda e expressão só existem no teclado físico. O pedal é tratado
      // pelo controlador do arpejo: repassá-lo ao synth prenderia cada nota
      // gerada e formaria um acorde por baixo da sequência.
      const auto generatedNotes = config.midiInputSlot != kAllMidiInputs && config.midiInputSlot >= kArpeggiatorInputBase;
      // Organ: o controle de qualquer um dos dispositivos dos manuais (Map Keyboard) chega ao módulo.
      const auto manuals = generatedNotes ? ModuleSynth::kNoManuals : synth->manualsForInput(message.inputSlot, config.midiInputSlot);
      const auto acceptsInput = manuals != ModuleSynth::kNoManuals ? manuals != 0
                                : config.midiInputSlot == kAllMidiInputs || generatedNotes ||
                                  message.inputSlot == kKeyboardBroadcastInput ||
                                  message.inputSlot == config.midiInputSlot;
      if (!acceptsInput) continue;
      if (sustainMessage && (generatedNotes || config.nativeArpeggiator.enabled)) continue;
      if (message.data1 == kSustainController && !config.sustainInputEnabled) continue;
      if (message.data1 == kModulationController && !config.modulationInputEnabled) continue;
      if (message.data1 == kModulationController) effects_[index].setModulation(message.data2);
      if (message.data1 == kSustainController) {
        // Ao soltar o pedal as vozes seguradas entram em release dentro do SF2.
        // Tira-las da contagem aqui devolve a polifonia as proximas notas.
        if (message.data2 < 64) releaseSustainedNotes(index);
        const bool down = message.data2 >= 64;
        if (config.pedalNoise && config.enabled && down != sustainDown_[index] &&
            !pedalNoiseRetired_ && !pedalNoiseMuted_) {
          pedalNoise_[index].setGainDb(config.pedalNoiseDb);
          pedalNoise_[index].trigger(down);
        }
        // Re-pedalada: pedal pisado com notas ainda caindo no release; elas ficam presas de onde estão.
        // Só nos módulos normais, o Organ e o Synth ficam de fora.
        if (down && !sustainDown_[index] && config.rePedaling && isSampleModule(index)) synth->catchReleasingNotes();
        if (down && !sustainDown_[index] && config.rePedaling && isSampleModule(index) && feltSynths_[index] != nullptr) feltSynths_[index]->catchReleasingNotes();
        sustainDown_[index] = down;
      }
      synth->controlChange(message.data1, message.data2);
      if (message.data1 == kSustainController && feltSynths_[index] != nullptr)
        feltSynths_[index]->controlChange(kSustainController, message.data2);
    }
    return;
  }
  if (type == kPitchBend) {
    const auto value = static_cast<std::uint16_t>(message.data1 | (message.data2 << 7));
    for (std::size_t index = 0; index < kModuleCount; ++index) {
      const auto& config = configs_[index];
      const auto generatedNotes = config.midiInputSlot != kAllMidiInputs && config.midiInputSlot >= kArpeggiatorInputBase;
      const auto manuals = noteSynth(index) == nullptr || generatedNotes ? ModuleSynth::kNoManuals
          : noteSynth(index)->manualsForInput(message.inputSlot, config.midiInputSlot);
      const auto acceptsInput = manuals != ModuleSynth::kNoManuals ? manuals != 0
          : config.midiInputSlot == kAllMidiInputs || generatedNotes ||
            message.inputSlot == kKeyboardBroadcastInput ||
            message.inputSlot == config.midiInputSlot;
      if (noteSynth(index) != nullptr && config.enabled && config.pitchBendInputEnabled && acceptsInput) {
        noteSynth(index)->pitchBend(value);
        if (feltSynths_[index] != nullptr) feltSynths_[index]->pitchBend(value);
      }
    }
  }
}

void HookKeysEngine::routeNoteOn(
    std::uint8_t inputSlot, std::uint8_t sourceNote, std::uint8_t velocity) noexcept {
  // Cada módulo escuta seu próprio slot gerado (base + índice do módulo): a
  // frase do Arpeggiator de um módulo nunca soa em outro.
  const auto generatedModule = isArpeggiatorInput(inputSlot)
      ? static_cast<int>(inputSlot - kArpeggiatorInputBase) : -1;
  // Teclado da tela do B3 ou do Synth: só o módulo dono escuta, qualquer que seja o dispositivo dele.
  const auto screenModule = screenInputModule(inputSlot);
  for (std::size_t index = 0; index < kModuleCount; ++index) {
    if (screenModule >= 0 && index != static_cast<std::size_t>(screenModule)) continue;
    auto* synth = noteSynth(index);
    const auto& config = configs_[index];
    const auto generatedForDifferentModule = generatedModule >= 0 &&
        index != static_cast<std::size_t>(generatedModule);
    if (config.nativeArpeggiator.enabled && generatedModule < 0) continue;
    const auto generatedConfig = config.midiInputSlot != kAllMidiInputs && config.midiInputSlot >= kArpeggiatorInputBase;
    // Organ: cada manual escuta o seu dispositivo (Map Keyboard); a nota toca nos manuais que aceitam a entrada.
    const auto manuals = synth == nullptr || generatedModule >= 0 || generatedConfig
        ? ModuleSynth::kNoManuals : synth->manualsForInput(inputSlot, config.midiInputSlot);
    const auto regularInputMismatch = generatedModule < 0 && (manuals != ModuleSynth::kNoManuals ? manuals == 0 : (
        ((inputSlot == kKeyboardBroadcastInput || screenModule >= 0) && generatedConfig) ||
        (inputSlot != kKeyboardBroadcastInput && screenModule < 0 && config.midiInputSlot != kAllMidiInputs &&
         inputSlot != config.midiInputSlot)));
    // Limite Velocity reads the raw key: above the top or below the floor the key plays nothing here.
    if (velocity > config.velocityIgnoreAbove || velocity < config.velocityIgnoreBelow) continue;
    if (synth == nullptr || synth->suspended() || !config.enabled ||
        generatedForDifferentModule || regularInputMismatch ||
        (generatedModule < 0 && (sourceNote < config.lowNote || sourceNote > config.highNote))) {
      continue;
    }
    // Antes de qualquer chamada ao synth nesta nota (retomada, roubo da mesma tecla ou Note On).
    synth->setNextNoteManuals(manuals == ModuleSynth::kNoManuals ? 0xff : manuals);
    const auto isGmHiHat = config.gmDrumHiHatChoke &&
        (sourceNote == 42 || sourceNote == 44 || sourceNote == 46);
    if (isGmHiHat) {
      // GM: closed (42), pedal (44) and open (46) are mutually exclusive.
      // A cauda continua depois que a tecla sobe, então não podemos depender
      // apenas de activeNotes_: o próximo chimbal corta todas as caudas do
      // grupo com a soltura rápida, inclusive sob sustain.
      for (std::size_t note = 0; note < kMidiNoteCount; ++note) {
        if (hiHatTailNotes_[index][note]) synth->stealNote(static_cast<std::uint8_t>(note));
      }
      hiHatTailNotes_[index].fill(false);
      constexpr std::array<std::uint8_t, 3> kGmHiHats{42, 44, 46};
      for (std::size_t input = 0; input < kRoutableMidiInputCount; ++input) {
        for (const auto hiHat : kGmHiHats) {
          activeNotes_[index][input][hiHat] = -1;
          activeNoteOrders_[index][input][hiHat] = 0;
          activeNoteCounts_[index][input][hiHat] = 0;
          sustainedNoteCounts_[index][input][hiHat] = 0;
        }
      }
    }
    const auto targetNote = translatedNote(sourceNote, config.octaveShift,
        static_cast<std::int8_t>(settings_.globalTransposeSemitones + config.transposeSemitones));
    if (generatedModule < 0 && config.sameKeyMode == 1 && sustainDown_[index]) {
      // Organ: com o pedal de sustain pisado, tocar de novo uma nota que já está soando não soa nada
      // (as notas não se sobrepõem). A nota volta a ser tecla pressionada.
      const auto target = static_cast<std::int16_t>(targetNote);
      const auto sameNote = [&](std::size_t input) {
        return activeNoteCounts_[index][input][sourceNote] > 0 && activeNotes_[index][input][sourceNote] == target;
      };
      // A nota pode estar presa por outro teclado (ou pelo teclado da tela), ou ter começado no preset
      // anterior: por isso, além da contagem, a própria voz diz se está soando.
      const auto sounding = synth->soundingManuals(static_cast<std::uint8_t>(targetNote));
      bool playing = sameNote(inputSlot) || (sounding != 0 && (sounding & manuals) == manuals);
      for (std::size_t other = 0; other < kRoutableMidiInputCount; ++other) {
        if (other == inputSlot || isArpeggiatorInput(static_cast<std::uint8_t>(other)) || !sameNote(other) ||
            activeNoteCounts_[index][other][sourceNote] != sustainedNoteCounts_[index][other][sourceNote] ||
            synth->manualsForInput(static_cast<std::uint8_t>(other), config.midiInputSlot) != manuals) continue;
        // Quem apertou por último passa a ser o dono: é dele que virá o Note Off.
        playing = true;
        activeNotes_[index][other][sourceNote] = -1;
        activeNoteOrders_[index][other][sourceNote] = 0;
        activeNoteCounts_[index][other][sourceNote] = 0;
        sustainedNoteCounts_[index][other][sourceNote] = 0;
      }
      if (playing) {
        if (!sameNote(inputSlot)) {
          activeNotes_[index][inputSlot][sourceNote] = target;
          activeNoteOrders_[index][inputSlot][sourceNote] = ++activeNoteOrder_;
          activeNoteCounts_[index][inputSlot][sourceNote] = 1;
          activeNoteVelocities_[index][inputSlot][sourceNote] = velocity;
        }
        sustainedNoteCounts_[index][inputSlot][sourceNote] = 0;
        synth->reholdNote(static_cast<std::uint8_t>(targetNote));
        continue;
      }
    } else if (generatedModule < 0 && config.sameKeyMode == 2) {
      // Timbres da biblioteca: polifonia de 4 por tecla. As batidas anteriores dessa tecla continuam
      // soando junto com a nova; na quinta, a mais antiga (solta, presa pelo pedal ou na cauda do
      // release) desce em 300 ms. Nunca mais de quatro camadas da mesma tecla.
      constexpr std::size_t kSameKeyPreviousStrikes = 3;
      synth->keepNoteStrikes(static_cast<std::uint8_t>(targetNote), kSameKeyPreviousStrikes);
      if (config.felt && feltSynths_[index] != nullptr) {
        feltSynths_[index]->keepNoteStrikes(static_cast<std::uint8_t>(targetNote), kSameKeyPreviousStrikes);
      }
      activeNotes_[index][inputSlot][sourceNote] = -1;
      activeNoteOrders_[index][inputSlot][sourceNote] = 0;
      activeNoteCounts_[index][inputSlot][sourceNote] = 0;
      sustainedNoteCounts_[index][inputSlot][sourceNote] = 0;
    }
    // Lido antes do roubo: no Mono a nota nova tira a anterior, e o Trance Gate
    // não pode recomeçar o padrão a cada nota tocada ligada.
    const auto startsFromSilence = !moduleHasActiveNotes(index);
    // O roubo da nota mais antiga vale para os dois manuais do Organ.
    synth->setNextNoteManuals(0xff);
    while (moduleHeldNoteCount(index) >= config.polyphony) {
      if (!stealOldestNote(index)) break;
      synth->setNextNoteManuals(0xff);
    }
    // Uma voz roubada leva 10 ms para morrer, entao a contagem interna nao
    // cai na hora: um resgate por nota basta para acompanhar quem toca, e
    // limitar aqui evita esvaziar o modulo inteiro de uma vez.
    if (synth->isVoicePoolNearlyFull()) (void)stealOldestNote(index, true);

    // Nao encerra a voz anterior ao repetir a mesma nota. Camadas repetidas
    // sao parte do som (piano, pads e retriggers); sem sustain, o Note Off
    // encerra o grupo inteiro dessa tecla.
    if (startsFromSilence) effects_[index].triggerTranceGate();
    auto& count = activeNoteCounts_[index][inputSlot][sourceNote];
    auto& sustainedCount = sustainedNoteCounts_[index][inputSlot][sourceNote];
    if (activeNotes_[index][inputSlot][sourceNote] < 0) {
      activeNotes_[index][inputSlot][sourceNote] = targetNote;
      activeNoteOrders_[index][inputSlot][sourceNote] = ++activeNoteOrder_;
    } else if (count > 0 && count == sustainedCount) {
      // Todas as camadas anteriores desta tecla estão apenas no pedal; esta é
      // uma nova tecla física e passa a ser a mais recente para o roubo FIFO.
      activeNoteOrders_[index][inputSlot][sourceNote] = ++activeNoteOrder_;
    }
    if (count < std::numeric_limits<std::uint16_t>::max()) ++count;
    const auto moduleVelocity =
        std::min(applyVelocityCurve(velocity, config.velocityCurve, config.velocityCurveInputs), config.velocityCeiling);
    activeNoteVelocities_[index][inputSlot][sourceNote] = moduleVelocity;
    synth->setNextNoteManuals(manuals == ModuleSynth::kNoManuals ? 0xff : manuals);
    synth->noteOnWithFilterVelocity(targetNote, moduleVelocity, velocity);
    if (config.felt && feltSynths_[index] != nullptr) feltSynths_[index]->noteOn(targetNote, moduleVelocity);
    if (isGmHiHat) hiHatTailNotes_[index][targetNote] = true;
  }
}

// Volume do Release Noise para uma nota: o velocity guardado já passou pela
// curva de Velocity; aqui entra o Amp da tecla (curva do Amp e, com a
// sensibilidade ligada, (v/127)^(2 x Amp%)), a mesma conta do volume da nota.
static float releaseNoiseAmp(const ModuleConfig& config, std::uint8_t velocity) noexcept {
  if (config.noVelocitySensitivity) return 1.0f;
  const float mapped = mapVelocityCurve(static_cast<float>(velocity), config.ampVelocityCurve, config.ampVelocityInputs);
  const float amp = std::max(0.0001f, mapped / 127.0f);
  return std::pow(amp, 2.0f * std::clamp(config.velocityAmpDepth, 0.0f, 1.0f));
}

void HookKeysEngine::routeNoteOff(std::uint8_t inputSlot, std::uint8_t sourceNote) noexcept {
  const auto generatedNote = isArpeggiatorInput(inputSlot);
  for (std::size_t index = 0; index < kModuleCount; ++index) {
    const auto targetNote = activeNotes_[index][inputSlot][sourceNote];
    if (targetNote < 0) continue;
    // Release Noise: a tecla solta toca o barulho do abafador, com o pedal de
    // sustain solto ou pisado (escolha do usuário). As notas geradas pelo
    // arpejador não são teclas físicas.
    if (!generatedNote && configs_[index].releaseNoise &&
        configs_[index].enabled && noteSynth(index) != nullptr) {
      if (releaseNoiseSamplerReady(index)) {
        // SF2: a amostra da nota toca AGORA, na soltura da tecla, e nunca recebe note off
        // (é um disparo único que vai até o fim). O volume do Amp vem do próprio sampler.
        releaseNoiseSynths_[index]->noteOn(
            static_cast<std::uint8_t>(targetNote), activeNoteVelocities_[index][inputSlot][sourceNote]);
      } else {
        // Sem o SF2 carregado, o barulho gravado dentro do motor continua valendo.
        releaseNoise_[index].setGainDb(configs_[index].releaseNoiseDb);
        releaseNoise_[index].trigger(releaseNoiseAmp(configs_[index], activeNoteVelocities_[index][inputSlot][sourceNote]));
      }
    }
    if (configs_[index].felt && feltSynths_[index] != nullptr) feltSynths_[index]->noteOff(static_cast<std::uint8_t>(targetNote));
    if (noteSynth(index) != nullptr) {
      // Organ: solta a nota só nos manuais que escutam esta entrada.
      const auto generatedConfig = configs_[index].midiInputSlot != kAllMidiInputs &&
          configs_[index].midiInputSlot >= kArpeggiatorInputBase;
      const auto manuals = generatedNote || generatedConfig ? ModuleSynth::kNoManuals
          : noteSynth(index)->manualsForInput(inputSlot, configs_[index].midiInputSlot);
      noteSynth(index)->setNextNoteManuals(manuals == ModuleSynth::kNoManuals || manuals == 0 ? 0xff : manuals);
      if (generatedNote || (configs_[index].gmDrumHiHatChoke && configs_[index].drumNoteUsesZeroRelease(sourceNote))) {
        // O Gate do arpejador define o comprimento real da nota. Uma soltura
        // curta anti-click evita que envelopes longos acumulem vozes e virem
        // um acorde por baixo da sequência.
        noteSynth(index)->stealNote(static_cast<std::uint8_t>(targetNote));
      } else {
        noteSynth(index)->noteOff(static_cast<std::uint8_t>(targetNote));
      }
    }
    if (generatedNote || (configs_[index].gmDrumHiHatChoke && configs_[index].drumNoteUsesZeroRelease(sourceNote))) {
      activeNotes_[index][inputSlot][sourceNote] = -1;
      activeNoteOrders_[index][inputSlot][sourceNote] = 0;
      activeNoteCounts_[index][inputSlot][sourceNote] = 0;
      sustainedNoteCounts_[index][inputSlot][sourceNote] = 0;
      hiHatTailNotes_[index][targetNote] = false;
      continue;
    }
    if (sustainDown_[index]) {
      // A voz segue soando presa pelo pedal, entao a nota continua ocupando
      // polifonia ate o CC64 descer ou o roubo FIFO alcanca-la.
      sustainedNoteCounts_[index][inputSlot][sourceNote] =
          activeNoteCounts_[index][inputSlot][sourceNote];
      continue;
    }
    activeNotes_[index][inputSlot][sourceNote] = -1;
    activeNoteOrders_[index][inputSlot][sourceNote] = 0;
    activeNoteCounts_[index][inputSlot][sourceNote] = 0;
    sustainedNoteCounts_[index][inputSlot][sourceNote] = 0;
  }
}

void HookKeysEngine::releaseSustainedNotes(std::size_t moduleIndex) noexcept {
  for (std::size_t input = 0; input < kRoutableMidiInputCount; ++input) {
    for (std::size_t note = 0; note < kMidiNoteCount; ++note) {
      auto& total = activeNoteCounts_[moduleIndex][input][note];
      auto& sustained = sustainedNoteCounts_[moduleIndex][input][note];
      if (sustained == 0) continue;
      total = total > sustained ? static_cast<std::uint16_t>(total - sustained) : 0;
      sustained = 0;
      if (total == 0) {
        activeNotes_[moduleIndex][input][note] = -1;
        activeNoteOrders_[moduleIndex][input][note] = 0;
      }
    }
  }
}

void HookKeysEngine::applyAllNotesOff() noexcept {
  physicalPedals_.fill(false);
  for (std::size_t index = 0; index < kModuleCount; ++index) {
    arpeggiators_[index].reset([](auto, auto) {});
    if (noteSynth(index) != nullptr) noteSynth(index)->allNotesOff();
    // Panic deve cortar também as caudas de delay/reverb e estados dos demais
    // processadores, em vez de apenas soltar as teclas.
    if (playerHasModule(index)) effects_[index].reset();
    pedalNoise_[index].release();
    releaseNoise_[index].release();
    if (releaseNoiseSynths_[index] != nullptr) releaseNoiseSynths_[index]->allNotesOff();
    if (feltSynths_[index] != nullptr) feltSynths_[index]->allNotesOff();
    sustainDown_[index] = false;
    clearActiveNoteState(index);
  }
}

bool HookKeysEngine::moduleHasActiveNotes(std::size_t moduleIndex) const noexcept {
  for (const auto& inputNotes : activeNotes_[moduleIndex]) {
    if (std::any_of(inputNotes.begin(), inputNotes.end(), [](std::int16_t note) { return note >= 0; })) return true;
  }
  return false;
}

// So teclas fisicamente pressionadas. O pedal de sustain prende vozes sem
// consumir a polifonia que o musico escolheu: quem devolve lugar para elas e
// a folga do banco interno, nao este limite.
std::size_t HookKeysEngine::moduleHeldNoteCount(std::size_t moduleIndex) const noexcept {
  std::size_t count = 0;
  for (std::size_t input = 0; input < kRoutableMidiInputCount; ++input) {
    for (std::size_t note = 0; note < kMidiNoteCount; ++note) {
      if (activeNotes_[moduleIndex][input][note] >= 0) {
        const auto total = activeNoteCounts_[moduleIndex][input][note];
        const auto sustained = sustainedNoteCounts_[moduleIndex][input][note];
        count += total > sustained ? total - sustained : 0;
      }
    }
  }
  return count;
}

// Uma nota presa so pelo pedal e sempre o sacrificio preferido: a tecla que o
// musico ainda segura continua soando.
bool HookKeysEngine::stealOldestNote(std::size_t moduleIndex, bool sustainedOnly) noexcept {
  for (const bool sustainedPass : {true, false}) {
    if (!sustainedPass && sustainedOnly) break;
    auto oldestOrder = std::numeric_limits<std::uint64_t>::max();
    std::size_t oldestInput = 0;
    std::size_t oldestSourceNote = 0;
    bool found = false;
    for (std::size_t input = 0; input < kRoutableMidiInputCount; ++input) {
      for (std::size_t note = 0; note < kMidiNoteCount; ++note) {
        const auto order = activeNoteOrders_[moduleIndex][input][note];
        if (activeNotes_[moduleIndex][input][note] < 0 || order == 0 || order >= oldestOrder) continue;
        const auto total = activeNoteCounts_[moduleIndex][input][note];
        const auto sustained = sustainedNoteCounts_[moduleIndex][input][note];
        const bool sustainedOnlyGroup = total > 0 && total == sustained;
        if (sustainedOnlyGroup != sustainedPass) continue;
        oldestOrder = order;
        oldestInput = input;
        oldestSourceNote = note;
        found = true;
      }
    }
    if (!found) continue;
    const auto target = activeNotes_[moduleIndex][oldestInput][oldestSourceNote];
    if (target >= 0 && noteSynth(moduleIndex) != nullptr) {
      noteSynth(moduleIndex)->stealNote(static_cast<std::uint8_t>(target));
    }
    activeNotes_[moduleIndex][oldestInput][oldestSourceNote] = -1;
    activeNoteOrders_[moduleIndex][oldestInput][oldestSourceNote] = 0;
    activeNoteCounts_[moduleIndex][oldestInput][oldestSourceNote] = 0;
    sustainedNoteCounts_[moduleIndex][oldestInput][oldestSourceNote] = 0;
    return true;
  }
  return false;
}

void HookKeysEngine::clearActiveNoteState(std::size_t moduleIndex) noexcept {
  for (auto& inputNotes : activeNotes_[moduleIndex]) inputNotes.fill(-1);
  for (auto& inputOrders : activeNoteOrders_[moduleIndex]) inputOrders.fill(0);
  for (auto& inputCounts : activeNoteCounts_[moduleIndex]) inputCounts.fill(0);
  for (auto& inputSustained : sustainedNoteCounts_[moduleIndex]) inputSustained.fill(0);
  hiHatTailNotes_[moduleIndex].fill(false);
}

bool HookKeysEngine::push(const EngineCommand& command) noexcept {
  if (commands_.tryPush(command)) return true;
  droppedCommands_.fetch_add(1, std::memory_order_relaxed);
  return false;
}

std::uint8_t HookKeysEngine::translatedNote(
    std::uint8_t sourceNote, std::int8_t octaveShift, std::int8_t globalTransposeSemitones) noexcept {
  const auto translated = static_cast<int>(sourceNote) + static_cast<int>(octaveShift) * 12
      + static_cast<int>(globalTransposeSemitones);
  return static_cast<std::uint8_t>(std::clamp(translated, 0, 127));
}

} // namespace hook_keys
