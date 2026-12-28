#include "hook_keys/NativeEngineRuntime.hpp"
#include "hook_keys/VoiceCaptureFeed.hpp"
#include "AndroidTrackDecoder.hpp"
#include <lame.h>

#include <aaudio/AAudio.h>
#include <android/log.h>
#include <jni.h>

#include <algorithm>
#include <initializer_list>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr const char* kLogTag = "HookKeysNative";
constexpr std::size_t kRenderChunkFrames = 512;

// Entrada de voz do Vocoder num stream próprio do AAudio, em outro aparelho se for o caso: a
// saída não é reaberta. O LiveVoiceInput acerta os dois relógios (como no iPad e no Mac).
class AndroidVoiceCapture final {
public:
  bool open(int deviceId, int channels, std::shared_ptr<hook_keys::LiveVoiceInput> voice,
            double renderRate, unsigned renderPeriod) noexcept {
    close();
    // Uma placa pode recusar a quantidade de canais anunciada: tenta também estéreo e mono.
    for (const int count : {std::clamp(channels, 1, 32), 2, 1}) {
      if (openStream(deviceId, count) == AAUDIO_OK) break;
    }
    if (stream_ == nullptr) return false;
    const auto burst = static_cast<unsigned>(std::max(16, AAudioStream_getFramesPerBurst(stream_)));
    channels_ = static_cast<unsigned>(std::max(1, AAudioStream_getChannelCount(stream_)));
    failed_.store(false);
    if (!feed_.open(std::move(voice), AAudioStream_getSampleRate(stream_), burst, renderRate, renderPeriod) ||
        AAudioStream_requestStart(stream_) != AAUDIO_OK) {
      close();
      return false;
    }
    return true;
  }
  void close() noexcept {
    if (stream_ != nullptr) {
      AAudioStream_requestStop(stream_);
      AAudioStream_close(stream_);
      stream_ = nullptr;
    }
    feed_.close();
  }
  [[nodiscard]] bool alive() const noexcept { return stream_ != nullptr && !failed_.load(); }
  hook_keys::VoiceCaptureFeed& feed() noexcept { return feed_; }

private:
  aaudio_result_t openStream(int deviceId, int channels) noexcept {
    AAudioStreamBuilder* builder = nullptr;
    if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK || builder == nullptr) return AAUDIO_ERROR_INTERNAL;
    AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_INPUT);
    AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
    // Voz ao vivo: sem o cancelamento de eco e o ganho automático das ligações.
    AAudioStreamBuilder_setInputPreset(builder, AAUDIO_INPUT_PRESET_VOICE_PERFORMANCE);
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
    AAudioStreamBuilder_setChannelCount(builder, channels);
    AAudioStreamBuilder_setDeviceId(builder, deviceId);
    AAudioStreamBuilder_setSampleRate(builder, 48000);
    AAudioStreamBuilder_setDataCallback(builder, &AndroidVoiceCapture::dataCallback, this);
    AAudioStreamBuilder_setErrorCallback(builder, &AndroidVoiceCapture::errorCallback, this);
    const auto result = AAudioStreamBuilder_openStream(builder, &stream_);
    AAudioStreamBuilder_delete(builder);
    if (result != AAUDIO_OK) stream_ = nullptr;
    else if (AAudioStream_getFormat(stream_) != AAUDIO_FORMAT_PCM_FLOAT) {
      AAudioStream_close(stream_);
      stream_ = nullptr;
      return AAUDIO_ERROR_INVALID_FORMAT;
    }
    return result;
  }
  static aaudio_data_callback_result_t dataCallback(AAudioStream*, void* self, void* data, int32_t frames) noexcept {
    auto* capture = static_cast<AndroidVoiceCapture*>(self);
    if (frames > 0) capture->feed_.deliver(static_cast<const float*>(data), static_cast<std::size_t>(frames), capture->channels_);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
  }
  // Placa desligada ou rota trocada: o app reabre a entrada em até 2 s (refreshVoiceCapture).
  static void errorCallback(AAudioStream*, void* self, aaudio_result_t error) noexcept {
    static_cast<AndroidVoiceCapture*>(self)->failed_.store(true);
    __android_log_print(ANDROID_LOG_WARN, kLogTag, "Voice input stream error: %s", AAudio_convertResultToText(error));
  }

  AAudioStream* stream_ = nullptr;
  unsigned channels_ = 1;
  std::atomic<bool> failed_{false};
  hook_keys::VoiceCaptureFeed feed_;
};

class AndroidAudioEngine final {
public:
  bool start(int requestedBufferFrames, int requestedDeviceId = AAUDIO_UNSPECIFIED,
             int requestedChannels = 2, int requestedSampleRate = 48000,
             bool forceRestart = false,
             bool preserveRuntime = false) noexcept {
    const bool ready = startOutput(requestedBufferFrames, requestedDeviceId, requestedChannels,
                                   requestedSampleRate, forceRestart, preserveRuntime);
    // O motor pode ter sido trocado: a voz precisa chegar no novo.
    if (ready) static_cast<void>(refreshVoiceCapture());
    return ready;
  }

  // ---- Vocoder ---------------------------------------------------------------

  bool setVocoder(std::size_t moduleIndex, const hook_keys::VocoderSettings& settings) noexcept {
    const auto runtime = currentRuntime();
    return runtime && runtime->setVocoder(moduleIndex, settings);
  }

  void removeVocoder(std::size_t moduleIndex) noexcept {
    if (const auto runtime = currentRuntime()) runtime->removeVocoder(moduleIndex);
  }

  // Voz, Gate aberto e as bandas; vazio sem Vocoder no módulo.
  std::vector<float> vocoderLevels(std::size_t moduleIndex) {
    std::shared_ptr<hook_keys::NativeEngineRuntime> runtime;
    {
      std::unique_lock lock(controlMutex_, std::try_to_lock);
      if (!lock.owns_lock()) return {};
      runtime = runtime_;
    }
    if (!runtime) return {};
    float voice = 0.0f;
    bool open = false;
    std::array<float, hook_keys::VocoderModule::kMaximumBands> bands{};
    const auto used = runtime->consumeVocoderLevels(moduleIndex, bands.data(), static_cast<unsigned>(bands.size()), voice, open);
    if (used == 0) return {};
    std::vector<float> values{voice, open ? 1.0f : 0.0f};
    values.insert(values.end(), bands.begin(), bands.begin() + used);
    return values;
  }

  bool setVoiceCapture(bool enabled, int deviceId, int channels, int channel) noexcept {
    std::scoped_lock lock(voiceMutex_);
    const bool sameStream = voiceWanted_ == enabled && voiceDeviceId_ == deviceId && voiceChannels_ == channels;
    voiceWanted_ = enabled;
    voiceDeviceId_ = deviceId;
    voiceChannels_ = channels;
    voiceCapture_.feed().setChannel(channel);
    if (!sameStream) closeVoice();
    return ensureVoice();
  }

  void setVoiceIsolation(bool enabled) noexcept { voiceCapture_.feed().setIsolation(enabled); }

  bool refreshVoiceCapture() noexcept {
    std::scoped_lock lock(voiceMutex_);
    return ensureVoice();
  }

private:
  std::shared_ptr<hook_keys::NativeEngineRuntime> currentRuntime() noexcept {
    std::scoped_lock lock(controlMutex_);
    return runtime_;
  }

  void closeVoice() noexcept {
    voiceCapture_.close();
    voiceTarget_.reset();
  }

  // Com voiceMutex_. Deixa a entrada aberta no motor atual, ou fechada se ninguém a usa.
  bool ensureVoice() noexcept {
    if (!voiceWanted_) {
      closeVoice();
      return true;
    }
    std::shared_ptr<hook_keys::LiveVoiceInput> target;
    double rate = 0.0;
    unsigned period = 0;
    {
      std::scoped_lock lock(controlMutex_);
      if (runtime_ && stream_ != nullptr) {
        target = runtime_->voiceInput();
        rate = sampleRate_;
        period = static_cast<unsigned>(std::clamp<int>(AAudioStream_getFramesPerBurst(stream_), 96, static_cast<int>(kRenderChunkFrames)));
      }
    }
    if (!target || !(rate > 0.0)) return false;
    if (voiceCapture_.alive() && voiceTarget_ == target && voiceRate_ == rate) return true;
    closeVoice();
    if (!voiceCapture_.open(voiceDeviceId_, voiceChannels_, target, rate, period) &&
        // Dispositivo escolhido fora do ar: usa a entrada padrão até ele voltar.
        !(voiceDeviceId_ != AAUDIO_UNSPECIFIED && voiceCapture_.open(AAUDIO_UNSPECIFIED, 1, target, rate, period))) {
      return false;
    }
    voiceTarget_ = std::move(target);
    voiceRate_ = rate;
    return true;
  }

  bool startOutput(int requestedBufferFrames, int requestedDeviceId,
                   int requestedChannels, int requestedSampleRate,
                   bool forceRestart, bool preserveRuntime) noexcept {
    std::scoped_lock lock(controlMutex_);
    if (!forceRestart && stream_ != nullptr && runtime_ != nullptr &&
        streamReady_.load(std::memory_order_acquire)) {
      return true;
    }
    // Um erro assíncrono do AAudio deixa o ponteiro do stream existente, mas
    // ele já não entrega callbacks. Descarte essa instância antes da tentativa
    // de recuperação em vez de declarar o motor pronto.
    activeRuntime_.store(nullptr, std::memory_order_release);
    streamReady_.store(false, std::memory_order_release);
    callbackSeen_.store(false, std::memory_order_release);
    if (stream_ != nullptr) {
      AAudioStream_requestStop(stream_);
      AAudioStream_close(stream_);
      stream_ = nullptr;
    }
    auto preservedRuntime = preserveRuntime ? std::move(runtime_) : nullptr;
    const auto preservedSampleRate = sampleRate_;
    if (!preserveRuntime) runtime_.reset();
    requestedChannels = std::clamp(requestedChannels, 1, 32);
    requestedSampleRate = requestedSampleRate == 44100 ? 44100 : 48000;
    lastBufferFrames_ = requestedBufferFrames;
    lastDeviceId_ = requestedDeviceId;
    lastChannels_ = requestedChannels;
    lastSampleRate_ = requestedSampleRate;
    auto result = openStream(requestedBufferFrames, requestedDeviceId, requestedChannels,
                             requestedSampleRate, AAUDIO_SHARING_MODE_EXCLUSIVE);
    if (result != AAUDIO_OK) {
      result = openStream(requestedBufferFrames, requestedDeviceId, requestedChannels,
                          requestedSampleRate, AAUDIO_SHARING_MODE_SHARED);
    }
    // Algumas placas USB recusam a contagem máxima de canais que anunciam.
    // Estéreo sempre existe; é melhor tocar em 1+2 do que ficar mudo.
    if (result != AAUDIO_OK && requestedChannels > 2) {
      result = openStream(requestedBufferFrames, requestedDeviceId, 2,
                          requestedSampleRate, AAUDIO_SHARING_MODE_SHARED);
    }
    if (result != AAUDIO_OK || stream_ == nullptr) {
      stream_ = nullptr;
      runtime_ = std::move(preservedRuntime);
      return false;
    }

    channelCount_ = std::clamp(AAudioStream_getChannelCount(stream_), 1, 32);
    const auto sampleRate = static_cast<double>(AAudioStream_getSampleRate(stream_));
    if (preservedRuntime != nullptr && std::abs(sampleRate - preservedSampleRate) >= 0.5) {
      AAudioStream_close(stream_);
      stream_ = nullptr;
      runtime_ = std::move(preservedRuntime);
      return false;
    }
    if (preservedRuntime != nullptr) {
      runtime_ = std::move(preservedRuntime);
    } else {
      runtime_ = std::make_shared<hook_keys::NativeEngineRuntime>(sampleRate, kRenderChunkFrames);
      runtime_->setLiteMode(liteMode_);
      runtime_->setMidiInputEnabled(false);
    }
    sampleRate_ = sampleRate;
    activeRuntime_.store(runtime_.get(), std::memory_order_release);
    result = AAudioStream_requestStart(stream_);
    if (result != AAUDIO_OK) {
      activeRuntime_.store(nullptr, std::memory_order_release);
      if (!preserveRuntime) runtime_.reset();
      AAudioStream_close(stream_);
      stream_ = nullptr;
      return false;
    }
    streamReady_.store(true, std::memory_order_release);
    lastError_.store(AAUDIO_OK, std::memory_order_release);
    return true;
  }

public:
  // Estado do stream para o "Diagnóstico da rota" do app.
  std::string diagnostics() noexcept {
    std::scoped_lock lock(controlMutex_);
    char text[320];
    if (stream_ == nullptr) {
      std::snprintf(text, sizeof(text), "sem stream · pedido %d · último erro %s",
                    lastDeviceId_, AAudio_convertResultToText(lastError_.load()));
      return text;
    }
    std::snprintf(
        text, sizeof(text),
        "pedido %d → aberto %d · %d ch · %d Hz · %s · %s · buffer %d · xruns %d · callback %s · último erro %s",
        lastDeviceId_, AAudioStream_getDeviceId(stream_), AAudioStream_getChannelCount(stream_),
        AAudioStream_getSampleRate(stream_),
        AAudioStream_getSharingMode(stream_) == AAUDIO_SHARING_MODE_EXCLUSIVE ? "exclusivo" : "compartilhado",
        AAudioStream_getPerformanceMode(stream_) == AAUDIO_PERFORMANCE_MODE_LOW_LATENCY ? "baixa latência" : "latência normal",
        AAudioStream_getBufferSizeInFrames(stream_), AAudioStream_getXRunCount(stream_),
        callbackSeen_.load() ? "ok" : "parado", AAudio_convertResultToText(lastError_.load()));
    return text;
  }

  void stop() noexcept {
    {
      std::scoped_lock voiceLock(voiceMutex_);
      closeVoice();
    }
    std::scoped_lock lock(controlMutex_);
    streamReady_.store(false, std::memory_order_release);
    callbackSeen_.store(false, std::memory_order_release);
    activeRuntime_.store(nullptr, std::memory_order_release);
    if (stream_ != nullptr) {
      AAudioStream_requestStop(stream_);
      AAudioStream_close(stream_);
      stream_ = nullptr;
    }
    runtime_.reset();
    sampleRate_ = 0.0;
    channelCount_ = 2;
  }

  bool audioOutputReady() const noexcept {
    return streamReady_.load(std::memory_order_acquire) &&
        callbackSeen_.load(std::memory_order_acquire) &&
        activeRuntime_.load(std::memory_order_acquire) != nullptr;
  }

  bool loadSoundFont(std::size_t moduleIndex, const char* path, bool prepareAttacksFirst = false) noexcept {
    std::shared_ptr<hook_keys::NativeEngineRuntime> engine;
    {
      std::scoped_lock lock(controlMutex_);
      engine = runtime_;
    }
    return engine != nullptr && engine->loadSoundFont(moduleIndex, path, prepareAttacksFirst);
  }

  bool loadOrganVoice(std::size_t drawbarIndex, const char* path) noexcept {
    std::shared_ptr<hook_keys::NativeEngineRuntime> engine;
    {
      std::scoped_lock lock(controlMutex_);
      engine = runtime_;
    }
    return engine != nullptr && engine->registerOrganVoice(drawbarIndex, path);
  }

  bool loadPadBank(std::size_t bankIndex, const char* path) noexcept {
    std::shared_ptr<hook_keys::NativeEngineRuntime> engine;
    {
      std::scoped_lock lock(controlMutex_);
      engine = runtime_;
    }
    return engine != nullptr && engine->loadPadBank(bankIndex, path);
  }

  // Effects: decoded once off the audio thread at the stream's rate (decodeEffectFile on iOS).
  bool loadEffect(int bankIndex, int itemIndex, const std::string& path) noexcept {
    std::shared_ptr<hook_keys::NativeEngineRuntime> engine;
    double rate = 0.0;
    {
      std::scoped_lock lock(controlMutex_);
      engine = runtime_;
      rate = sampleRate_;
    }
    if (!engine || rate <= 0.0 || path.empty() || bankIndex < 0 || bankIndex >= 8 || itemIndex < 0 || itemIndex >= 12) return false;
    auto decoder = openAndroidTrack(path, rate);
    if (!decoder) return false;
    const auto expected = decoder->frameCount();
    if (expected == 0 || expected > static_cast<std::uint64_t>(rate * 60.0 * 20.0)) return false;
    std::vector<float> stereo;
    // The duration is an estimate: leave room for a little more audio.
    const auto capacity = static_cast<std::size_t>(expected) + static_cast<std::size_t>(rate);
    try { stereo.assign(capacity * 2, 0.0f); } catch (...) { return false; }
    std::size_t decoded = 0;
    while (decoded < capacity) {
      const auto count = decoder->read(stereo.data() + decoded * 2, capacity - decoded);
      if (count == 0) break;
      decoded += count;
    }
    if (decoded == 0) return false;
    return engine->loadEffectSample(static_cast<std::size_t>(bankIndex * 12 + itemIndex), stereo.data(), decoded, rate);
  }

  bool triggerEffect(int bankIndex, int itemIndex, bool enabled, float gainDb) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    if (runtime == nullptr || bankIndex < 0 || bankIndex >= 8 || itemIndex < 0 || itemIndex >= 12) return false;
    return runtime->triggerEffectSample(static_cast<std::size_t>(bankIndex * 12 + itemIndex), enabled, gainDb);
  }

  bool setEffectGain(int bankIndex, int itemIndex, float gainDb) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    if (runtime == nullptr || bankIndex < 0 || bankIndex >= 8 || itemIndex < 0 || itemIndex >= 12) return false;
    return runtime->setEffectSampleGain(static_cast<std::size_t>(bankIndex * 12 + itemIndex), gainDb);
  }

  bool setEffectOutput(float db, bool enabled, int channelStart, int channelCount) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    if (runtime == nullptr) return false;
    runtime->setEffectOutput(db, enabled, static_cast<std::uint8_t>(std::clamp(channelStart, 0, 31)), channelCount == 1 ? 1 : 2);
    return true;
  }

  std::array<bool, 96> effectActivity() noexcept {
    std::array<bool, 96> result{};
    if (auto* runtime = activeRuntime_.load(std::memory_order_acquire)) {
      for (std::size_t index = 0; index < result.size(); ++index) result[index] = runtime->effectIsActive(index);
    }
    return result;
  }

  // Channel 10 notes learned for Pads (kind 1) and FX (kind 2); kind 0 clears every mapping first.
  void setPerformanceMapping(int note, int kind, int bankIndex, int itemIndex, int mode, float gainDb) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    if (runtime == nullptr) return;
    if (kind == 0) { runtime->clearPerformanceMappings(); return; }
    runtime->setPerformanceMapping(static_cast<std::uint8_t>(std::clamp(note, 0, 127)), static_cast<std::uint8_t>(std::clamp(kind, 0, 2)),
        static_cast<std::uint8_t>(std::clamp(bankIndex, 0, 7)), static_cast<std::uint8_t>(std::clamp(itemIndex, 0, 11)),
        static_cast<std::uint8_t>(std::clamp(mode, 0, 2)), gainDb);
  }

  std::array<float, 2> consumeEffectPeaks() noexcept {
    std::shared_ptr<hook_keys::NativeEngineRuntime> runtime;
    {
      std::unique_lock lock(controlMutex_, std::try_to_lock);
      if (!lock.owns_lock()) return {};
      runtime = runtime_;
    }
    return runtime ? runtime->consumeEffectPeaks() : std::array<float, 2>{};
  }

  bool setPadNote(int bankIndex, int note, bool enabled, int velocity) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    return runtime != nullptr && runtime->setPadNote(
        static_cast<std::size_t>(std::clamp(bankIndex, 0, 1)),
        static_cast<std::uint8_t>(std::clamp(note, 0, 127)), enabled,
        static_cast<std::uint8_t>(std::clamp(velocity, 1, 127)));
  }

  bool setPadOutput(
      float db, bool enabled, int channelStart, int channelCount,
      float lowCutHz, float highCutHz) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    if (runtime == nullptr) return false;
    runtime->setPadOutput(db, enabled,
        static_cast<std::uint8_t>(std::clamp(channelStart, 0, 31)), channelCount == 1 ? 1 : 2,
        lowCutHz, highCutHz);
    return true;
  }

  void setOrganDrawbarPosition(std::size_t drawbarIndex, std::uint8_t position) noexcept {
    if (auto* runtime = activeRuntime_.load(std::memory_order_acquire)) {
      runtime->setOrganDrawbarPosition(drawbarIndex, position);
    }
  }

  // Bronze B3: drawbars do Lower e o dispositivo de cada manual (Map Keyboard).
  void setOrganLowerDrawbarPosition(std::size_t drawbarIndex, std::uint8_t position) noexcept {
    if (auto* runtime = activeRuntime_.load(std::memory_order_acquire)) {
      runtime->setOrganManualDrawbarPosition(hook_keys::OrganModule::kLowerManual, drawbarIndex, position);
    }
  }

  void setOrganManualInputs(std::uint8_t upper, std::uint8_t lower) noexcept {
    if (auto* runtime = activeRuntime_.load(std::memory_order_acquire)) runtime->setOrganManualInputs(upper, lower);
  }

  bool setOrganRotary(int speed, float slowHz, float fastHz, float rampSeconds, float depth) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    return runtime != nullptr && runtime->setOrganRotaryParameters(
        static_cast<std::uint8_t>(std::clamp(speed, 0, 2)), slowHz, fastHz, rampSeconds, depth);
  }

  bool setOrganCabinet(bool enabled) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    return runtime != nullptr && runtime->setOrganCabinetEnabled(enabled);
  }

  bool cloneSoundFont(std::size_t sourceModuleIndex, std::size_t targetModuleIndex) noexcept {
    std::shared_ptr<hook_keys::NativeEngineRuntime> engine;
    {
      std::scoped_lock lock(controlMutex_);
      engine = runtime_;
    }
    return engine != nullptr && engine->cloneSoundFont(sourceModuleIndex, targetModuleIndex);
  }

  void unloadSoundFont(std::size_t moduleIndex) noexcept {
    std::shared_ptr<hook_keys::NativeEngineRuntime> engine;
    {
      std::scoped_lock lock(controlMutex_);
      engine = runtime_;
    }
    if (engine) engine->unloadSoundFont(moduleIndex);
  }

  hook_keys::HookKeysEngine::ModulePeaks consumeModulePeaks() noexcept {
    std::shared_ptr<hook_keys::NativeEngineRuntime> runtime;
    {
      std::unique_lock lock(controlMutex_, std::try_to_lock);
      if (!lock.owns_lock()) return {};
      runtime = runtime_;
    }
    return runtime ? runtime->consumeModulePeaks() : hook_keys::HookKeysEngine::ModulePeaks{};
  }

  std::array<float, 2> consumeMasterPeaks() noexcept {
    std::shared_ptr<hook_keys::NativeEngineRuntime> runtime;
    {
      std::unique_lock lock(controlMutex_, std::try_to_lock);
      if (!lock.owns_lock()) return {};
      runtime = runtime_;
    }
    return runtime ? runtime->consumeMasterPeaks() : std::array<float, 2>{};
  }

  bool startRecording(const std::string& path, int sources) {
    std::scoped_lock lock(controlMutex_);
    return runtime_ && sources > 0 && runtime_->startRecording(path.c_str(), static_cast<std::uint32_t>(sources));
  }

  double stopRecording() {
    std::scoped_lock lock(controlMutex_);
    return runtime_ ? runtime_->stopRecording() : -1.0;
  }

  bool recording() {
    std::scoped_lock lock(controlMutex_);
    return runtime_ && runtime_->recording();
  }

  double loadTrack(int id, const std::string& path) {
    if (id <= 0) return -1;
    std::shared_ptr<hook_keys::NativeEngineRuntime> engine;
    {
      std::scoped_lock lock(controlMutex_);
      engine = runtime_;
    }
    if (!engine) return -1;
    auto& player = engine->tracks();
    auto decoder = openAndroidTrack(path, player.sampleRate());
    if (!decoder) return -1;
    const double seconds = static_cast<double>(decoder->frameCount()) / player.sampleRate();
    std::scoped_lock lock(controlMutex_);
    return engine == runtime_ && player.load(id, std::move(decoder)) ? seconds : -1;
  }

  bool controlTrack(int id, const std::string& action, double seconds, bool flag, float rate, bool sync) {
    std::scoped_lock lock(controlMutex_);
    if (!runtime_ || id <= 0) return false;
    auto& player = runtime_->tracks();
    if (action == "unload") { player.unload(id); return true; }
    if (!player.hasSource(id)) return false;
    if (action == "play") return player.play(id, sync);
    if (action == "seek") {
      const auto frames = std::clamp(std::isfinite(seconds) ? seconds * player.sampleRate() : 0.0,
          0.0, static_cast<double>(player.frameCount(id)));
      return player.seek(id, static_cast<uint64_t>(std::llround(frames)));
    }
    if (action == "pause") player.pause(id);
    else if (action == "loop") player.setLoop(id, flag);
    else if (action == "rate") player.setPlaybackRate(id, rate);
    else if (action == "right-mono") player.setRightChannelOnly(flag);
    else return false;
    return true;
  }

  std::array<double, 4> trackStatus() {
    std::scoped_lock lock(controlMutex_);
    if (!runtime_) return {};
    auto& player = runtime_->tracks();
    const auto s = player.status();
    return {static_cast<double>(s.activeId), s.playing ? 1.0 : 0.0, s.ended ? 1.0 : 0.0,
        static_cast<double>(s.positionFrames) / player.sampleRate()};
  }

  bool setTrackOutput(int start, int count, float db, bool enabled) {
    std::scoped_lock lock(controlMutex_);
    if (!runtime_) return false;
    auto& player = runtime_->tracks();
    player.setOutput(static_cast<uint8_t>(std::clamp(start, 0, 31)), count == 1 ? 1 : 2);
    player.setGainDb(db, enabled);
    return true;
  }

  int outputChannels() {
    std::scoped_lock lock(controlMutex_);
    return streamReady_.load(std::memory_order_acquire) ? static_cast<int>(channelCount_) : 0;
  }

  std::array<float, 2> consumeTrackPeaks() noexcept {
    std::shared_ptr<hook_keys::NativeEngineRuntime> runtime;
    {
      std::unique_lock lock(controlMutex_, std::try_to_lock);
      if (!lock.owns_lock()) return {};
      runtime = runtime_;
    }
    return runtime ? runtime->consumeTrackPeaks() : std::array<float, 2>{};
  }

  std::array<float, 2> consumeMetronomePeaks() noexcept {
    std::shared_ptr<hook_keys::NativeEngineRuntime> runtime;
    {
      std::unique_lock lock(controlMutex_, std::try_to_lock);
      if (!lock.owns_lock()) return {};
      runtime = runtime_;
    }
    return runtime ? runtime->consumeMetronomePeaks() : std::array<float, 2>{};
  }

  std::array<float, 2> consumePadPeaks() noexcept {
    std::shared_ptr<hook_keys::NativeEngineRuntime> runtime;
    {
      std::unique_lock lock(controlMutex_, std::try_to_lock);
      if (!lock.owns_lock()) return {};
      runtime = runtime_;
    }
    return runtime ? runtime->consumePadPeaks() : std::array<float, 2>{};
  }

  std::optional<hook_keys::EqSpectrum::Levels> readEqSpectrum(int module) {
    std::shared_ptr<hook_keys::NativeEngineRuntime> runtime;
    {
      std::unique_lock lock(controlMutex_, std::try_to_lock);
      if (!lock.owns_lock()) return {};
      runtime = runtime_;
    }
    if (!runtime) return std::nullopt;
    return runtime->readEqSpectrum(module);
  }

  hook_keys::HookKeysEngine::ModuleAnalysis consumeModuleAnalysis(
      std::size_t moduleIndex) noexcept {
    std::shared_ptr<hook_keys::NativeEngineRuntime> runtime;
    {
      std::unique_lock lock(controlMutex_, std::try_to_lock);
      if (!lock.owns_lock()) return {};
      runtime = runtime_;
    }
    return runtime ? runtime->consumeModuleAnalysis(moduleIndex)
                   : hook_keys::HookKeysEngine::ModuleAnalysis{};
  }

  bool sendMidi(
      std::uint8_t slot,
      std::uint8_t status,
      std::uint8_t data1,
      std::uint8_t data2,
      std::uint64_t timestamp) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    return runtime != nullptr && runtime->sendMidi(slot, status, data1, data2, timestamp);
  }

  void setMidiInputEnabled(bool enabled) noexcept {
    if (auto* runtime = activeRuntime_.load(std::memory_order_acquire)) {
      runtime->setMidiInputEnabled(enabled);
    }
  }

  bool configureModule(
      std::size_t moduleIndex,
      bool enabled,
      std::uint8_t inputSlot,
      std::uint8_t lowNote,
      std::uint8_t highNote,
      std::int8_t octave,
      bool sustain,
      bool modulation,
      bool gmDrumHiHatChoke,
      std::uint32_t drumZeroReleaseMask0,
      std::uint32_t drumZeroReleaseMask1,
      std::uint32_t drumZeroReleaseMask2,
      std::uint32_t drumZeroReleaseMask3,
      float volumeDb,
      int polyphony,
      int velocityCurve0,
      int velocityCurve1,
      int velocityCurve2,
      int velocityCurve3,
      int velocityCurve4,
      bool noVelocitySensitivity,
      bool mono,
      bool legato,
      int outputChannelStart,
      int outputChannelCount,
      bool outputDualMono,
      bool pitchBend = true) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    if (runtime == nullptr) return false;
    hook_keys::ModuleConfig config;
    config.enabled = enabled;
    config.midiInputSlot = inputSlot < hook_keys::kRoutableMidiInputCount
        ? inputSlot : hook_keys::kAllMidiInputs;
    config.lowNote = lowNote;
    config.highNote = highNote;
    config.octaveShift = octave;
    config.sustainInputEnabled = sustain;
    config.modulationInputEnabled = modulation;
    config.pitchBendInputEnabled = pitchBend;
    config.gmDrumHiHatChoke = gmDrumHiHatChoke;
    config.drumZeroReleaseNoteMasks = {drumZeroReleaseMask0, drumZeroReleaseMask1,
                                      drumZeroReleaseMask2, drumZeroReleaseMask3};
    config.gainLinear = volumeDb <= -90.0f ? 0.0f : std::pow(10.0f, std::min(0.0f, volumeDb) / 20.0f);
    config.polyphony = static_cast<std::uint16_t>(std::clamp(polyphony, 1, 256));
    config.velocityCurve = {
        static_cast<std::uint8_t>(std::clamp(velocityCurve0, 0, 127)),
        static_cast<std::uint8_t>(std::clamp(velocityCurve1, 0, 127)),
        static_cast<std::uint8_t>(std::clamp(velocityCurve2, 0, 127)),
        static_cast<std::uint8_t>(std::clamp(velocityCurve3, 0, 127)),
        static_cast<std::uint8_t>(std::clamp(velocityCurve4, 0, 127))};
    config.noVelocitySensitivity = noVelocitySensitivity;
    config.mono = mono;
    config.legato = legato;
    config.outputChannelStart = static_cast<std::uint8_t>(std::clamp(outputChannelStart, 0, 31));
    config.outputChannelCount = outputChannelCount == 1 ? 1 : 2;
    config.outputDualMono = outputDualMono;
    return runtime->setModuleConfig(moduleIndex, config);
  }

  // The native Android host configures each editor page directly, through
  // the same runtime calls the iOS bridge uses.
  hook_keys::NativeEngineRuntime* activeRuntime() noexcept {
    return activeRuntime_.load(std::memory_order_acquire);
  }

  bool setModuleEnabledMask(std::uint16_t mask) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    return runtime != nullptr && runtime->setModuleEnabledMask(mask);
  }

  bool setModuleGain(std::size_t moduleIndex, float db) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    return runtime != nullptr && runtime->setModuleGainDb(moduleIndex, db);
  }

  bool configureModuleEffects(
      std::size_t moduleIndex,
      float cutoffHz,
      const std::array<int, 5>& cutoffVelocity,
      int cutoffFilterType,
      bool cutoffEnvelopeEnabled,
      float cutoffEnvelopeAttackMs,
      float cutoffEnvelopeDecayMs,
      float cutoffEnvelopeSustain,
      float cutoffEnvelopeReleaseMs,
      float cutoffEnvelopeDepthOctaves,
      const std::array<int, 5>& eqTypes,
      const std::array<float, 5>& eqFrequencies,
      const std::array<float, 5>& eqGains,
      const std::array<float, 5>& eqQualities,
      const std::array<int, 5>& eqCutStages,
      float compressorThresholdDb,
      float compressorRatio,
      float compressorAttackMs,
      float compressorReleaseMs,
      float compressorGainDb,
      float compressorMix,
      bool delaySync,
      float delayMs,
      float delayBeatMultiplier,
      float delayFeedback,
      float delayMix,
      float reverbDecay,
      float reverbDampen,
      float reverbMod,
      float reverbLowCut,
      float reverbSize,
      float reverbMix, int reverbImpulse, bool rotaryEnabled, int rotarySpeed,
      float rotarySlowHz, float rotaryFastHz, float rotaryRampSeconds,
      float rotaryDepth, float rotaryMix, bool rotaryModulationEnabled,
      bool rotaryCabinetEnabled,
      bool chorusEnabled, float chorusRateHz, float chorusDepth, float chorusMix,
      bool loFiEnabled, float loFiBitDepth, float loFiSampleRateHz, float loFiMix,
      bool loFiVinylEnabled, float loFiNoise,
      bool autoFaderEnabled, float autoFaderBeats, float autoFaderDepthDb,
      float inputGainDb) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    if (runtime == nullptr) return false;
    hook_keys::ModuleEffectsConfig effects;
    effects.cutoff.enabled = true;
    effects.cutoff.frequencyHz = cutoffHz;
    effects.cutoff.type = static_cast<hook_keys::FilterKind>(std::clamp(cutoffFilterType, 0, 3));
    effects.cutoff.envelope.enabled = cutoffEnvelopeEnabled;
    effects.cutoff.envelope.attackMs = cutoffEnvelopeAttackMs;
    effects.cutoff.envelope.decayMs = cutoffEnvelopeDecayMs;
    effects.cutoff.envelope.sustain = cutoffEnvelopeSustain;
    effects.cutoff.envelope.releaseMs = cutoffEnvelopeReleaseMs;
    effects.cutoff.envelope.depthOctaves = cutoffEnvelopeDepthOctaves;
    for (std::size_t index = 0; index < effects.cutoff.velocityCurve.size(); ++index) {
      effects.cutoff.velocityCurve[index] = static_cast<std::uint8_t>(
          std::clamp(cutoffVelocity[index], 0, 127));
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
    effects.delay = {delayMix > 0.0001f, delaySync, delayMs, delayBeatMultiplier, delayFeedback, delayMix};
    effects.reverb = {reverbMix > 0.0001f,
                      static_cast<std::uint8_t>(std::clamp<int>(reverbImpulse, 0, hook_keys::ReverbConfig::kImpulseCount - 1)),
                      reverbDecay, reverbDampen, reverbSize, reverbMix, reverbMod};
    effects.reverb.lowCutHz = std::isfinite(reverbLowCut) ? std::max(20.0f, reverbLowCut) : 20.0f;
  // Web Decay is the retained fraction of the selected convolution impulse.
  effects.reverb.tail = std::isfinite(reverbDecay) ? std::clamp(reverbDecay, 0.1f, 1.0f) : 1.0f;
    effects.rotary = {rotaryEnabled, static_cast<std::uint8_t>(std::clamp(rotarySpeed, 0, 2)),
                      rotarySlowHz, rotaryFastHz, rotaryRampSeconds, rotaryDepth, rotaryMix,
                      rotaryModulationEnabled};
    effects.rotary.cabinetEnabled = moduleIndex == 6 && rotaryCabinetEnabled;
    effects.chorus = {chorusEnabled, chorusRateHz, chorusDepth, chorusMix};
    // ABI legado: BitDepth transporta Amount (semitons), SampleRate transporta Rate (Hz).
    (void)loFiMix;
    effects.loFi = {loFiEnabled, loFiSampleRateHz, loFiBitDepth, loFiVinylEnabled, loFiNoise};
    effects.autoFader = {autoFaderEnabled, autoFaderBeats, autoFaderDepthDb};
    effects.inputGainDb = inputGainDb;
    return runtime->setModuleEffects(moduleIndex, effects);
  }

  bool configureModuleEnvelope(
      std::size_t moduleIndex, float attackMs, float holdMs,
      float decayMs, float releaseMs, float glideMs, float sustainDb) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    return runtime != nullptr && runtime->setModuleEnvelope(
        moduleIndex, attackMs, holdMs, decayMs, releaseMs, glideMs, sustainDb);
  }

  // Tuner (-12..+12 st), Trs (-12..+12) e Low Cut dos módulos 1-4.
  bool configureModulePitch(
      std::size_t moduleIndex, float tuning, int transpose, float lowCutHz) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    return runtime != nullptr && runtime->setModulePitch(moduleIndex, tuning, transpose, lowCutHz);
  }

  bool configureModuleAmp(std::size_t moduleIndex, float depth, const std::array<std::uint8_t, 5>& curve) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    return runtime != nullptr && runtime->setModuleAmp(moduleIndex, depth, curve);
  }

  bool configureModuleVelocityInputs(std::size_t moduleIndex, const std::array<std::uint8_t, 5>& velocity,
                                     const std::array<std::uint8_t, 5>& amp) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    return runtime != nullptr && runtime->setModuleVelocityInputs(moduleIndex, velocity, amp);
  }

  bool configureModuleNoise(std::size_t moduleIndex, bool pedal, float pedalDb, bool release, float releaseDb,
                            bool felt, float feltDb, std::uint8_t sameKeyMode, bool rePedaling) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    return runtime != nullptr && runtime->setModuleNoise(moduleIndex, pedal, pedalDb, release, releaseDb, felt, feltDb,
                                                         sameKeyMode, rePedaling);
  }

  bool loadFeltSoundFont(const char* path) noexcept {
    std::shared_ptr<hook_keys::NativeEngineRuntime> engine;
    {
      std::scoped_lock lock(controlMutex_);
      engine = runtime_;
    }
    return engine != nullptr && engine->loadFeltSoundFont(path);
  }

  bool configureVelocityLimits(std::size_t moduleIndex, std::uint8_t ignoreAbove, std::uint8_t ceiling,
      std::uint8_t oscillator1Limit, std::uint8_t oscillator2Limit, std::uint8_t oscillator3Limit,
      std::uint8_t ignoreBelow) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    return runtime != nullptr && runtime->setVelocityLimits(
        moduleIndex, ignoreAbove, ceiling, oscillator1Limit, oscillator2Limit, oscillator3Limit, ignoreBelow);
  }

  bool configureGlide(std::size_t moduleIndex, hook_keys::GlideBehavior behavior) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    return runtime != nullptr && runtime->setGlideBehavior(moduleIndex, behavior);
  }

  // mode: 0 User, 1 LFO de pitch, 2 Tremolo.
  bool configureModuleModulation(
      std::size_t moduleIndex, std::uint8_t mode, float rateHz, float intensity) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    return runtime != nullptr && runtime->setModuleModulationMode(moduleIndex, mode, rateHz, intensity);
  }

  bool beginPresetTransition() noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    return runtime != nullptr && runtime->beginPresetTransition();
  }

  bool commitPresetTransition() noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    return runtime != nullptr && runtime->commitPresetTransition();
  }

  // Native host: the whole snapshot, every reverb and delay included, is sent
  // before commit, so the fresh layer starts from the current config.
  bool beginNativePresetTransition() noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    return runtime != nullptr && runtime->beginPresetTransition(true, true);
  }

  void cancelPresetTransition() noexcept {
    if (auto* runtime = activeRuntime_.load(std::memory_order_acquire)) runtime->cancelPresetTransition();
  }

  void setLiteMode(bool enabled) noexcept {
    std::scoped_lock lock(controlMutex_);
    liteMode_ = enabled;
    if (runtime_) runtime_->setLiteMode(enabled);
  }

  void setCompatibilityMode(bool enabled) noexcept {
    if (auto* runtime = activeRuntime_.load(std::memory_order_acquire)) runtime->setCompatibilityMode(enabled);
  }

  void setPresetBankSounds(std::vector<std::string> paths, bool usesOrgan) {
    std::shared_ptr<hook_keys::NativeEngineRuntime> engine;
    { std::scoped_lock lock(controlMutex_); engine = runtime_; }
    if (engine) engine->setPresetBankSounds(std::move(paths), usesOrgan);
  }

  void setSeamlessPresetSwitching(bool enabled) noexcept {
    if (auto* runtime = activeRuntime_.load(std::memory_order_acquire)) runtime->setSeamlessPresetSwitching(enabled);
  }

  bool configureTranceGate(std::size_t moduleIndex, bool enabled, int steps, int length,
      float beatMultiplier, float measureBeats, float gate, float depth, float attackMs, float releaseMs, float swing) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    if (runtime == nullptr) return false;
    hook_keys::ModuleEffectsConfig::TranceGateConfig config;
    config.enabled = enabled;
    config.steps = static_cast<std::uint16_t>(steps);
    config.length = static_cast<std::uint8_t>(std::clamp(length, 1, 16));
    config.beatMultiplier = beatMultiplier;
    config.measureBeats = measureBeats;
    config.gate = gate;
    config.depth = depth;
    config.attackMs = attackMs;
    config.releaseMs = releaseMs;
    config.swing = swing;
    return runtime->setTranceGate(moduleIndex, config);
  }

  bool configureSynth(const hook_keys::CatSynthSettings& config) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    return runtime && runtime->setSynthConfig(config);
  }

  bool setTempo(float bpm) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    return runtime != nullptr && runtime->setTempo(bpm);
  }

  bool setGlobalTranspose(int semitones) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    return runtime != nullptr && runtime->setGlobalTranspose(semitones);
  }

  bool setMetronomeOutput(int channelStart, int channelCount) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    if (runtime == nullptr) return false;
    runtime->setMetronomeOutput(
        static_cast<std::uint8_t>(std::clamp(channelStart, 0, 31)), channelCount == 1 ? 1 : 2);
    return true;
  }

  bool configureMetronome(
      bool enabled, float bpm, float volume, int clickSound,
      bool accentEnabled, bool doubleTimeEnabled, int numerator, int denominator, bool restart) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    if (runtime == nullptr) return false;
    runtime->setMetronome(
        enabled, bpm, volume,
        static_cast<std::uint8_t>(std::clamp(clickSound, 1, 5)),
        accentEnabled, doubleTimeEnabled,
        static_cast<std::uint8_t>(std::clamp(numerator, 1, 16)),
        static_cast<std::uint8_t>(denominator), restart);
    return true;
  }

  bool setOutputGain(float db, bool enabled, int channelStart, int channelCount) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    if (runtime == nullptr) return false;
    runtime->setOutputGainDb(db, enabled,
        static_cast<std::uint8_t>(std::clamp(channelStart, 0, 31)), channelCount == 1 ? 1 : 2);
    return true;
  }

  void stopAllNotes() noexcept {
    if (auto* runtime = activeRuntime_.load(std::memory_order_acquire); runtime != nullptr) {
      runtime->stopAllNotes();
    }
  }

private:
  aaudio_result_t openStream(int requestedBufferFrames, int requestedDeviceId,
                             int requestedChannels, int requestedSampleRate,
                             aaudio_sharing_mode_t sharingMode) noexcept {
    requestedBufferFrames = std::clamp(requestedBufferFrames, 64, 512);
    if (stream_ != nullptr) {
      AAudioStream_close(stream_);
      stream_ = nullptr;
    }
    AAudioStreamBuilder* builder = nullptr;
    if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK || builder == nullptr) {
      return AAUDIO_ERROR_INTERNAL;
    }
    AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setSharingMode(builder, sharingMode);
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
    AAudioStreamBuilder_setChannelCount(builder, requestedChannels);
    AAudioStreamBuilder_setDeviceId(builder, requestedDeviceId);
    AAudioStreamBuilder_setSampleRate(builder, requestedSampleRate);
    AAudioStreamBuilder_setDataCallback(builder, &AndroidAudioEngine::dataCallback, this);
    AAudioStreamBuilder_setErrorCallback(builder, &AndroidAudioEngine::errorCallback, this);
    auto result = AAudioStreamBuilder_openStream(builder, &stream_);
    AAudioStreamBuilder_delete(builder);
    // No modo exclusivo (MMAP) vários aparelhos ignoram o dispositivo pedido e
    // abrem no alto-falante interno, que fica mudo com a placa USB conectada:
    // a placa aparece selecionada e o som não sai em lugar nenhum. Se o stream
    // não abriu na placa escolhida, desista do exclusivo para o compartilhado.
    if (result == AAUDIO_OK && stream_ != nullptr && sharingMode == AAUDIO_SHARING_MODE_EXCLUSIVE &&
        requestedDeviceId != AAUDIO_UNSPECIFIED && AAudioStream_getDeviceId(stream_) != requestedDeviceId) {
      __android_log_print(ANDROID_LOG_WARN, kLogTag, "Exclusive stream opened on device %d instead of %d",
                          AAudioStream_getDeviceId(stream_), requestedDeviceId);
      AAudioStream_close(stream_);
      stream_ = nullptr;
      result = AAUDIO_ERROR_UNAVAILABLE;
    }
    if (result == AAUDIO_OK && stream_ != nullptr) {
      // O tamanho do callback pertence ao AAudio. Ajustamos apenas a capacidade
      // em multiplos do burst nativo para nao provocar underrun em celulares.
      const auto burst = std::max(1, AAudioStream_getFramesPerBurst(stream_));
      const auto capacity = std::max(burst, AAudioStream_getBufferCapacityInFrames(stream_));
      const auto requested = std::max(requestedBufferFrames, burst * 2);
      const auto wholeBursts = ((requested + burst - 1) / burst) * burst;
      static_cast<void>(AAudioStream_setBufferSizeInFrames(
          stream_, std::min(capacity, wholeBursts)));
    }
    return result;
  }

  static aaudio_data_callback_result_t dataCallback(
      AAudioStream*, void* userData, void* audioData, int32_t frames) noexcept {
    return static_cast<AndroidAudioEngine*>(userData)->render(static_cast<float*>(audioData), frames);
  }

  static void errorCallback(AAudioStream*, void* userData, aaudio_result_t error) noexcept {
    auto* engine = static_cast<AndroidAudioEngine*>(userData);
    engine->streamReady_.store(false, std::memory_order_release);
    engine->callbackSeen_.store(false, std::memory_order_release);
    engine->activeRuntime_.store(nullptr, std::memory_order_release);
    engine->lastError_.store(error, std::memory_order_release);
    __android_log_print(ANDROID_LOG_ERROR, kLogTag, "AAudio stream error: %s", AAudio_convertResultToText(error));
    // Plugar/desplugar a placa (ou o Android trocar a rota) desconecta o stream.
    // O AAudio pede para reabrir fora deste callback; mantém os SF2 carregados.
    if (error != AAUDIO_ERROR_DISCONNECTED || engine->recovering_.exchange(true)) return;
    std::thread([engine] {
      std::this_thread::sleep_for(std::chrono::milliseconds(250));
      static_cast<void>(engine->start(engine->lastBufferFrames_, engine->lastDeviceId_,
                                      engine->lastChannels_, engine->lastSampleRate_, true, true));
      engine->recovering_.store(false, std::memory_order_release);
    }).detach();
  }

  aaudio_data_callback_result_t render(float* interleaved, int32_t frameCount) noexcept {
    auto* runtime = activeRuntime_.load(std::memory_order_acquire);
    if (interleaved == nullptr || frameCount <= 0) return AAUDIO_CALLBACK_RESULT_CONTINUE;
    if (runtime == nullptr) {
      std::fill_n(interleaved, static_cast<std::size_t>(frameCount) * channelCount_, 0.0f);
      return AAUDIO_CALLBACK_RESULT_CONTINUE;
    }
    callbackSeen_.store(true, std::memory_order_release);
    std::size_t offset = 0;
    while (offset < static_cast<std::size_t>(frameCount)) {
      const auto frames = std::min(kRenderChunkFrames, static_cast<std::size_t>(frameCount) - offset);
      runtime->renderInterleaved(interleaved + offset * channelCount_, frames, channelCount_);
      offset += frames;
    }
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
  }

  // Ordem das travas: voiceMutex_ antes de controlMutex_.
  std::mutex voiceMutex_;
  AndroidVoiceCapture voiceCapture_;
  std::shared_ptr<hook_keys::LiveVoiceInput> voiceTarget_;
  double voiceRate_ = 0.0;
  bool voiceWanted_ = false;
  int voiceDeviceId_ = AAUDIO_UNSPECIFIED;
  int voiceChannels_ = 1;
  std::mutex controlMutex_;
  bool liteMode_ = false;
  AAudioStream* stream_ = nullptr;
  std::shared_ptr<hook_keys::NativeEngineRuntime> runtime_;
  std::atomic<hook_keys::NativeEngineRuntime*> activeRuntime_{nullptr};
  std::atomic<bool> streamReady_{false};
  std::atomic<bool> callbackSeen_{false};
  std::size_t channelCount_ = 2;
  double sampleRate_ = 0.0;
  std::atomic<aaudio_result_t> lastError_{AAUDIO_OK};
  std::atomic<bool> recovering_{false};
  int lastBufferFrames_ = 128;
  int lastDeviceId_ = AAUDIO_UNSPECIFIED;
  int lastChannels_ = 2;
  int lastSampleRate_ = 48000;
};

AndroidAudioEngine gEngine;

std::string javaString(JNIEnv* environment, jstring value) {
  if (value == nullptr) return {};
  const auto* characters = environment->GetStringUTFChars(value, nullptr);
  if (characters == nullptr) return {};
  std::string result(characters);
  environment->ReleaseStringUTFChars(value, characters);
  return result;
}

template <typename JavaArray, typename Value, std::size_t Size, typename Reader>
std::array<Value, Size> javaArray(
    JNIEnv* environment, JavaArray source, Value fallback, Reader reader) {
  std::array<Value, Size> result{};
  result.fill(fallback);
  if (source == nullptr) return result;
  const auto count = std::min<jsize>(static_cast<jsize>(Size), environment->GetArrayLength(source));
  reader(environment, source, 0, count, result.data());
  return result;
}

} // namespace

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeStart(
    JNIEnv*, jclass, jint bufferFrames, jint sampleRate) {
  return gEngine.start(bufferFrames, AAUDIO_UNSPECIFIED, 2, sampleRate) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeRestart(
    JNIEnv*, jclass, jint bufferFrames, jint deviceId, jint channels, jint sampleRate,
    jboolean preserveRuntime) {
  const bool preserve = preserveRuntime == JNI_TRUE;
  if (gEngine.start(bufferFrames, deviceId, channels, sampleRate, true, preserve)) return JNI_TRUE;
  static_cast<void>(gEngine.start(
      bufferFrames, AAUDIO_UNSPECIFIED, 2, sampleRate, true, preserve));
  return JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeStop(JNIEnv*, jclass) {
  gEngine.stop();
}

extern "C" JNIEXPORT void JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetMidiInputEnabled(
    JNIEnv*, jclass, jboolean enabled) {
  gEngine.setMidiInputEnabled(enabled == JNI_TRUE);
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeAudioDiagnostics(JNIEnv* env, jclass) {
  return env->NewStringUTF(gEngine.diagnostics().c_str());
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeAudioOutputReady(JNIEnv*, jclass) {
  return gEngine.audioOutputReady() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeStartRecording(JNIEnv* env, jclass, jstring path, jint sources) {
  return gEngine.startRecording(javaString(env, path), sources);
}

extern "C" JNIEXPORT jdouble JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeStopRecording(JNIEnv*, jclass) {
  return gEngine.stopRecording();
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeIsRecording(JNIEnv*, jclass) {
  return gEngine.recording();
}

// O WAV do Rec é sempre PCM 24-bit estéreo com cabeçalho de 44 bytes.
extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeEncodeMp3(JNIEnv* env, jclass, jstring wavPath, jstring mp3Path) {
  const auto source = javaString(env, wavPath), destination = javaString(env, mp3Path);
  std::FILE* input = std::fopen(source.c_str(), "rb");
  if (!input) return false;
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
    ok = lame_init_params(encoder) >= 0 && (output = std::fopen(destination.c_str(), "wb")) != nullptr;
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
  if (!ok) std::remove(destination.c_str());
  return ok;
}

extern "C" JNIEXPORT jdouble JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeLoadTrack(JNIEnv* env, jclass, jint id, jstring path) {
  return gEngine.loadTrack(id, javaString(env, path));
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeControlTrack(JNIEnv* env, jclass, jint id,
    jstring action, jdouble seconds, jboolean flag, jfloat rate, jboolean sync) {
  return gEngine.controlTrack(id, javaString(env, action), seconds, flag, rate, sync);
}

extern "C" JNIEXPORT jdoubleArray JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeTrackStatus(JNIEnv* env, jclass) {
  const auto status = gEngine.trackStatus();
  const auto result = env->NewDoubleArray(status.size());
  if (result) env->SetDoubleArrayRegion(result, 0, status.size(), status.data());
  return result;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetTrackOutput(JNIEnv*, jclass,
    jint start, jint count, jfloat db, jboolean enabled) {
  return gEngine.setTrackOutput(start, count, db, enabled);
}

extern "C" JNIEXPORT jint JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeOutputChannels(JNIEnv*, jclass) {
  return gEngine.outputChannels();
}

extern "C" JNIEXPORT jfloatArray JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeModuleMeterLevels(JNIEnv* env, jclass) {
  // O Android usa os módulos 0-7: o formato do array (16 valores de módulo
  // antes do master) continua o mesmo mesmo com o motor de 10 posições.
  const auto allPeaks = gEngine.consumeModulePeaks();
  std::array<float, 16> peaks{};
  std::copy_n(allPeaks.begin(), peaks.size(), peaks.begin());
  const auto master = gEngine.consumeMasterPeaks();
  const auto tracks = gEngine.consumeTrackPeaks();
  const auto click = gEngine.consumeMetronomePeaks();
  const auto pads = gEngine.consumePadPeaks();
  const auto effects = gEngine.consumeEffectPeaks();
  auto result = env->NewFloatArray(static_cast<jsize>(
      peaks.size() + master.size() + tracks.size() + click.size() + pads.size() + effects.size()));
  if (result) {
    env->SetFloatArrayRegion(result, 0, static_cast<jsize>(peaks.size()), peaks.data());
    env->SetFloatArrayRegion(result, static_cast<jsize>(peaks.size()),
        static_cast<jsize>(master.size()), master.data());
    env->SetFloatArrayRegion(result, static_cast<jsize>(peaks.size() + master.size()),
        static_cast<jsize>(tracks.size()), tracks.data());
    env->SetFloatArrayRegion(result, static_cast<jsize>(peaks.size() + master.size() + tracks.size()),
        static_cast<jsize>(click.size()), click.data());
    env->SetFloatArrayRegion(result,
        static_cast<jsize>(peaks.size() + master.size() + tracks.size() + click.size()),
        static_cast<jsize>(pads.size()), pads.data());
    env->SetFloatArrayRegion(result,
        static_cast<jsize>(peaks.size() + master.size() + tracks.size() + click.size() + pads.size()),
        static_cast<jsize>(effects.size()), effects.data());
  }
  return result;
}

extern "C" JNIEXPORT jfloatArray JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeEqSpectrum(
    JNIEnv* env, jclass, jint moduleIndex) {
  const auto levels = gEngine.readEqSpectrum(moduleIndex);
  if (!levels) return env->NewFloatArray(0);
  const auto count = static_cast<jsize>(levels->size());
  auto result = env->NewFloatArray(count);
  if (result) env->SetFloatArrayRegion(result, 0, count, levels->data());
  return result;
}

extern "C" JNIEXPORT jfloatArray JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeModuleAnalysis(
    JNIEnv* env, jclass, jint moduleIndex) {
  const auto analysis = gEngine.consumeModuleAnalysis(static_cast<std::size_t>(moduleIndex));
  auto result = env->NewFloatArray(static_cast<jsize>(analysis.size()));
  if (result) env->SetFloatArrayRegion(
      result, 0, static_cast<jsize>(analysis.size()), analysis.data());
  return result;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeLoadSoundFont(
    JNIEnv* environment, jclass, jint moduleIndex, jstring path) {
  const auto nativePath = javaString(environment, path);
  return gEngine.loadSoundFont(static_cast<std::size_t>(moduleIndex), nativePath.c_str()) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeLoadOrganVoice(
    JNIEnv* environment, jclass, jint drawbarIndex, jstring path) {
  const auto nativePath = javaString(environment, path);
  return gEngine.loadOrganVoice(static_cast<std::size_t>(drawbarIndex), nativePath.c_str())
      ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeLoadPadBank(
    JNIEnv* environment, jclass, jint bankIndex, jstring path) {
  const auto nativePath = javaString(environment, path);
  return gEngine.loadPadBank(static_cast<std::size_t>(bankIndex), nativePath.c_str()) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetPadNote(
    JNIEnv*, jclass, jint bankIndex, jint note, jboolean enabled, jint velocity) {
  return gEngine.setPadNote(bankIndex, note, enabled == JNI_TRUE, velocity) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetPadOutput(
    JNIEnv*, jclass, jfloat db, jboolean enabled, jint channelStart, jint channelCount,
    jfloat lowCutHz, jfloat highCutHz) {
  return gEngine.setPadOutput(
      db, enabled == JNI_TRUE, channelStart, channelCount, lowCutHz, highCutHz)
      ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetOrganDrawbarPosition(
    JNIEnv*, jclass, jint drawbarIndex, jint position) {
  gEngine.setOrganDrawbarPosition(
      static_cast<std::size_t>(drawbarIndex),
      static_cast<std::uint8_t>(std::clamp(position, 0, 8)));
}

extern "C" JNIEXPORT void JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetOrganLowerDrawbarPosition(
    JNIEnv*, jclass, jint drawbarIndex, jint position) {
  gEngine.setOrganLowerDrawbarPosition(
      static_cast<std::size_t>(drawbarIndex),
      static_cast<std::uint8_t>(std::clamp(position, 0, 8)));
}

// -2 = a entrada do módulo, -1 = todos os dispositivos, 0..2 = MIDI 1 a 3.
static std::uint8_t organManualInputSlot(jint value) {
  if (value == -1) return hook_keys::kAllMidiInputs;
  if (value >= 0 && value <= 2) return static_cast<std::uint8_t>(value);
  return hook_keys::OrganModule::kModuleInput;
}

extern "C" JNIEXPORT void JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetOrganManualInputs(
    JNIEnv*, jclass, jint upper, jint lower) {
  gEngine.setOrganManualInputs(organManualInputSlot(upper), organManualInputSlot(lower));
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetOrganRotary(
    JNIEnv*, jclass, jint speed, jfloat slowHz, jfloat fastHz, jfloat rampSeconds, jfloat depth) {
  return gEngine.setOrganRotary(speed, slowHz, fastHz, rampSeconds, depth) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetOrganCabinet(JNIEnv*, jclass, jboolean enabled) {
  return gEngine.setOrganCabinet(enabled == JNI_TRUE) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeCloneSoundFont(
    JNIEnv*, jclass, jint sourceModuleIndex, jint targetModuleIndex) {
  return gEngine.cloneSoundFont(
      static_cast<std::size_t>(sourceModuleIndex), static_cast<std::size_t>(targetModuleIndex))
      ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeUnloadSoundFont(
    JNIEnv*, jclass, jint moduleIndex) {
  gEngine.unloadSoundFont(static_cast<std::size_t>(moduleIndex));
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSendMidi(
    JNIEnv*, jclass, jint slot, jint status, jint data1, jint data2, jlong timestamp) {
  return gEngine.sendMidi(
             static_cast<std::uint8_t>(slot),
             static_cast<std::uint8_t>(status),
             static_cast<std::uint8_t>(data1),
             static_cast<std::uint8_t>(data2),
             static_cast<std::uint64_t>(timestamp))
             ? JNI_TRUE
             : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigureModule(
    JNIEnv*,
    jclass,
    jint moduleIndex,
    jboolean enabled,
    jint inputSlot,
    jint lowNote,
    jint highNote,
    jint octave,
    jboolean sustain,
    jboolean modulation,
    jboolean gmDrumHiHatChoke,
    jint drumZeroReleaseMask0,
    jint drumZeroReleaseMask1,
    jint drumZeroReleaseMask2,
    jint drumZeroReleaseMask3,
    jfloat volumeDb,
    jint polyphony,
    jint velocityCurve0,
    jint velocityCurve1,
    jint velocityCurve2,
    jint velocityCurve3,
    jint velocityCurve4,
    jboolean noVelocitySensitivity,
    jboolean mono,
    jboolean legato,
    jint outputChannelStart,
    jint outputChannelCount,
    jboolean outputDualMono,
    jboolean pitchBend) {
  return gEngine.configureModule(
             static_cast<std::size_t>(moduleIndex),
             enabled == JNI_TRUE,
             static_cast<std::uint8_t>(inputSlot),
             static_cast<std::uint8_t>(lowNote),
             static_cast<std::uint8_t>(highNote),
             static_cast<std::int8_t>(octave),
             sustain == JNI_TRUE,
             modulation == JNI_TRUE,
             gmDrumHiHatChoke == JNI_TRUE,
             static_cast<std::uint32_t>(drumZeroReleaseMask0),
             static_cast<std::uint32_t>(drumZeroReleaseMask1),
             static_cast<std::uint32_t>(drumZeroReleaseMask2),
             static_cast<std::uint32_t>(drumZeroReleaseMask3),
             volumeDb,
             static_cast<int>(polyphony),
             static_cast<int>(velocityCurve0),
             static_cast<int>(velocityCurve1),
             static_cast<int>(velocityCurve2),
             static_cast<int>(velocityCurve3),
             static_cast<int>(velocityCurve4),
             noVelocitySensitivity == JNI_TRUE,
             mono == JNI_TRUE,
             legato == JNI_TRUE,
             static_cast<int>(outputChannelStart),
             static_cast<int>(outputChannelCount),
             outputDualMono == JNI_TRUE,
             pitchBend == JNI_TRUE)
             ? JNI_TRUE
             : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetModuleGain(
    JNIEnv*, jclass, jint moduleIndex, jfloat db) {
  return gEngine.setModuleGain(static_cast<std::size_t>(moduleIndex), db)
      ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigureTranceGate(
    JNIEnv*, jclass, jint moduleIndex, jboolean enabled, jint steps, jint length,
    jfloat beatMultiplier, jfloat measureBeats, jfloat gate, jfloat depth, jfloat attackMs, jfloat releaseMs, jfloat swing) {
  return gEngine.configureTranceGate(static_cast<std::size_t>(moduleIndex), enabled == JNI_TRUE,
      steps, length, beatMultiplier, measureBeats, gate, depth, attackMs, releaseMs, swing) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeBeginPresetTransition(JNIEnv*, jclass) {
  return gEngine.beginPresetTransition() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeCommitPresetTransition(JNIEnv*, jclass) {
  return gEngine.commitPresetTransition() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeBeginNativePresetTransition(JNIEnv*, jclass) {
  return gEngine.beginNativePresetTransition() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeCancelPresetTransition(JNIEnv*, jclass) {
  gEngine.cancelPresetTransition();
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeLoadEffect(
    JNIEnv* env, jclass, jint bankIndex, jint itemIndex, jstring path) {
  return gEngine.loadEffect(bankIndex, itemIndex, javaString(env, path)) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeTriggerEffect(
    JNIEnv*, jclass, jint bankIndex, jint itemIndex, jboolean enabled, jfloat gainDb) {
  return gEngine.triggerEffect(bankIndex, itemIndex, enabled == JNI_TRUE, gainDb) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetEffectGain(
    JNIEnv*, jclass, jint bankIndex, jint itemIndex, jfloat gainDb) {
  return gEngine.setEffectGain(bankIndex, itemIndex, gainDb) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetEffectOutput(
    JNIEnv*, jclass, jfloat db, jboolean enabled, jint channelStart, jint channelCount) {
  return gEngine.setEffectOutput(db, enabled == JNI_TRUE, channelStart, channelCount) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jbooleanArray JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeEffectActivity(JNIEnv* env, jclass) {
  const auto activity = gEngine.effectActivity();
  std::array<jboolean, 96> values{};
  for (std::size_t index = 0; index < values.size(); ++index) values[index] = activity[index] ? JNI_TRUE : JNI_FALSE;
  auto result = env->NewBooleanArray(static_cast<jsize>(values.size()));
  if (result) env->SetBooleanArrayRegion(result, 0, static_cast<jsize>(values.size()), values.data());
  return result;
}

extern "C" JNIEXPORT void JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetPerformanceMapping(
    JNIEnv*, jclass, jint note, jint kind, jint bankIndex, jint itemIndex, jint mode, jfloat gainDb) {
  gEngine.setPerformanceMapping(note, kind, bankIndex, itemIndex, mode, gainDb);
}

extern "C" JNIEXPORT void JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetCompatibilityMode(JNIEnv*, jclass, jboolean enabled) {
  gEngine.setCompatibilityMode(enabled == JNI_TRUE);
}

extern "C" JNIEXPORT void JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetPresetBankSounds(
    JNIEnv* env, jclass, jobjectArray names, jboolean organ) {
  std::vector<std::string> paths;
  for (jsize i = 0; i < env->GetArrayLength(names); ++i) {
    auto name = static_cast<jstring>(env->GetObjectArrayElement(names, i));
    paths.push_back(javaString(env, name));
    env->DeleteLocalRef(name);
  }
  gEngine.setPresetBankSounds(std::move(paths), organ == JNI_TRUE);
}

extern "C" JNIEXPORT void JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetLiteMode(JNIEnv*, jclass, jboolean enabled) {
  gEngine.setLiteMode(enabled == JNI_TRUE);
}

extern "C" JNIEXPORT void JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetSeamlessPresetSwitching(JNIEnv*, jclass, jboolean enabled) {
  gEngine.setSeamlessPresetSwitching(enabled == JNI_TRUE);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigureModuleEffects(
    JNIEnv* environment,
    jclass,
    jint moduleIndex,
    jfloat cutoffHz,
    jintArray cutoffVelocity,
    jint cutoffFilterType,
    jboolean cutoffEnvelopeEnabled,
    jfloat cutoffEnvelopeAttackMs,
    jfloat cutoffEnvelopeDecayMs,
    jfloat cutoffEnvelopeSustain,
    jfloat cutoffEnvelopeReleaseMs,
    jfloat cutoffEnvelopeDepthOctaves,
    jintArray eqTypes,
    jfloatArray eqFrequencies,
    jfloatArray eqGains,
    jfloatArray eqQualities,
    jintArray eqCutStages,
    jfloat compressorThresholdDb,
    jfloat compressorRatio,
    jfloat compressorAttackMs,
    jfloat compressorReleaseMs,
    jfloat compressorGainDb,
    jfloat compressorMix,
    jboolean delaySync,
    jfloat delayMs,
    jfloat delayBeatMultiplier,
    jfloat delayFeedback,
    jfloat delayMix,
    jfloat reverbDecay,
    jfloat reverbDampen,
    jfloat reverbMod,
    jfloat reverbLowCut,
    jfloat reverbSize,
    jfloat reverbMix, jint reverbImpulse, jboolean rotaryEnabled, jint rotarySpeed,
    jfloat rotarySlowHz, jfloat rotaryFastHz, jfloat rotaryRampSeconds,
    jfloat rotaryDepth, jfloat rotaryMix, jboolean rotaryModulationEnabled,
    jboolean rotaryCabinetEnabled,
    jboolean chorusEnabled, jfloat chorusRateHz, jfloat chorusDepth, jfloat chorusMix,
    jboolean loFiEnabled, jfloat loFiBitDepth, jfloat loFiSampleRateHz, jfloat loFiMix,
    jboolean loFiVinylEnabled, jfloat loFiNoise,
    jboolean autoFaderEnabled, jfloat autoFaderBeats, jfloat autoFaderDepthDb,
    jfloat inputGainDb) {
  const auto readInts = [](JNIEnv* env, jintArray source, jsize start, jsize count, int* target) {
    env->GetIntArrayRegion(source, start, count, reinterpret_cast<jint*>(target));
  };
  const auto readFloats = [](JNIEnv* env, jfloatArray source, jsize start, jsize count, float* target) {
    env->GetFloatArrayRegion(source, start, count, reinterpret_cast<jfloat*>(target));
  };
  const auto types = javaArray<jintArray, int, 5>(environment, eqTypes, 2, readInts);
  const auto velocity = javaArray<jintArray, int, 5>(environment, cutoffVelocity, 127, readInts);
  const auto frequencies = javaArray<jfloatArray, float, 5>(
      environment, eqFrequencies, 1000.0f, readFloats);
  const auto gains = javaArray<jfloatArray, float, 5>(environment, eqGains, 0.0f, readFloats);
  const auto qualities = javaArray<jfloatArray, float, 5>(
      environment, eqQualities, 0.7071f, readFloats);
  const auto cutStages = javaArray<jintArray, int, 5>(environment, eqCutStages, 1, readInts);
  return gEngine.configureModuleEffects(
             static_cast<std::size_t>(moduleIndex), cutoffHz, velocity,
             cutoffFilterType, cutoffEnvelopeEnabled == JNI_TRUE, cutoffEnvelopeAttackMs,
             cutoffEnvelopeDecayMs, cutoffEnvelopeSustain, cutoffEnvelopeReleaseMs, cutoffEnvelopeDepthOctaves,
             types, frequencies, gains, qualities,
             cutStages, compressorThresholdDb, compressorRatio, compressorAttackMs,
             compressorReleaseMs, compressorGainDb, compressorMix, delaySync == JNI_TRUE,
             delayMs, delayBeatMultiplier, delayFeedback, delayMix, reverbDecay, reverbDampen,
             reverbMod, reverbLowCut, reverbSize, reverbMix, reverbImpulse,
             rotaryEnabled == JNI_TRUE, rotarySpeed,
             rotarySlowHz, rotaryFastHz, rotaryRampSeconds, rotaryDepth, rotaryMix,
             rotaryModulationEnabled == JNI_TRUE, rotaryCabinetEnabled == JNI_TRUE,
             chorusEnabled == JNI_TRUE, chorusRateHz, chorusDepth, chorusMix,
             loFiEnabled == JNI_TRUE, loFiBitDepth, loFiSampleRateHz, loFiMix,
             loFiVinylEnabled == JNI_TRUE, loFiNoise,
             autoFaderEnabled == JNI_TRUE, autoFaderBeats, autoFaderDepthDb, inputGainDb)
             ? JNI_TRUE
             : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigureModuleEnvelope(
    JNIEnv*, jclass, jint moduleIndex, jfloat attackMs, jfloat holdMs,
    jfloat decayMs, jfloat releaseMs, jfloat glideMs, jfloat sustainDb) {
  return gEngine.configureModuleEnvelope(
             static_cast<std::size_t>(moduleIndex), attackMs, holdMs, decayMs, releaseMs, glideMs,
             sustainDb)
             ? JNI_TRUE
             : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigureModulePitch(
    JNIEnv*, jclass, jint moduleIndex, jfloat tuning, jint transpose, jfloat lowCutHz) {
  if (moduleIndex < 0) return JNI_FALSE;
  return gEngine.configureModulePitch(static_cast<std::size_t>(moduleIndex), tuning,
             static_cast<int>(transpose), lowCutHz) ? JNI_TRUE : JNI_FALSE;
}

// Amp: % do amplificador (0..100) e as 5 alturas da curva dele (0..127).
extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigureModuleAmp(
    JNIEnv* env, jclass, jint moduleIndex, jfloat depthPercent, jintArray curve) {
  if (moduleIndex < 0 || curve == nullptr || env->GetArrayLength(curve) != 5) return JNI_FALSE;
  jint values[5] = {};
  env->GetIntArrayRegion(curve, 0, 5, values);
  std::array<std::uint8_t, 5> points{};
  for (std::size_t index = 0; index < points.size(); ++index) {
    points[index] = static_cast<std::uint8_t>(std::clamp<jint>(values[index], 0, 127));
  }
  return gEngine.configureModuleAmp(static_cast<std::size_t>(moduleIndex),
             std::clamp(depthPercent, 0.0f, 100.0f) / 100.0f, points) ? JNI_TRUE : JNI_FALSE;
}

// Pontos livres: as 5 posições de entrada da curva de velocity e as 5 da curva do Amp (0..127).
extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigureModuleVelocityInputs(
    JNIEnv* env, jclass, jint moduleIndex, jintArray velocity, jintArray amp) {
  if (moduleIndex < 0 || velocity == nullptr || amp == nullptr
      || env->GetArrayLength(velocity) != 5 || env->GetArrayLength(amp) != 5) return JNI_FALSE;
  jint velocityValues[5] = {}, ampValues[5] = {};
  env->GetIntArrayRegion(velocity, 0, 5, velocityValues);
  env->GetIntArrayRegion(amp, 0, 5, ampValues);
  std::array<std::uint8_t, 5> velocityInputs{}, ampInputs{};
  for (std::size_t index = 0; index < 5; ++index) {
    velocityInputs[index] = static_cast<std::uint8_t>(std::clamp<jint>(velocityValues[index], 0, 127));
    ampInputs[index] = static_cast<std::uint8_t>(std::clamp<jint>(ampValues[index], 0, 127));
  }
  return gEngine.configureModuleVelocityInputs(static_cast<std::size_t>(moduleIndex), velocityInputs, ampInputs)
      ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigureModuleNoise(
    JNIEnv*, jclass, jint moduleIndex, jboolean pedal, jfloat pedalDb, jboolean release, jfloat releaseDb,
    jboolean felt, jfloat feltDb, jint sameKeyMode, jboolean rePedaling) {
  if (moduleIndex < 0) return JNI_FALSE;
  return gEngine.configureModuleNoise(static_cast<std::size_t>(moduleIndex), pedal == JNI_TRUE, pedalDb,
             release == JNI_TRUE, releaseDb, felt == JNI_TRUE, feltDb, static_cast<std::uint8_t>(std::clamp<jint>(sameKeyMode, 0, 2)), rePedaling == JNI_TRUE) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeLoadFeltSoundFont(
    JNIEnv* environment, jclass, jstring path) {
  const auto nativePath = javaString(environment, path);
  return gEngine.loadFeltSoundFont(nativePath.c_str()) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigureVelocityLimits(
    JNIEnv*, jclass, jint moduleIndex, jint ignoreAbove, jint ceiling,
    jint oscillator1Limit, jint oscillator2Limit, jint oscillator3Limit, jint ignoreBelow) {
  if (moduleIndex < 0) return JNI_FALSE;
  const auto limit = [](jint value) { return static_cast<std::uint8_t>(std::clamp(static_cast<int>(value), 0, 127)); };
  return gEngine.configureVelocityLimits(static_cast<std::size_t>(moduleIndex), limit(ignoreAbove),
             limit(ceiling), limit(oscillator1Limit), limit(oscillator2Limit), limit(oscillator3Limit),
             limit(ignoreBelow)) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigureGlide(
    JNIEnv*, jclass, jint moduleIndex, jboolean portamento, jboolean velocityGateEnabled,
    jboolean velocityGateInverted, jint velocityThreshold) {
  if (moduleIndex < 0) return JNI_FALSE;
  hook_keys::GlideBehavior behavior;
  behavior.portamento = portamento == JNI_TRUE;
  behavior.velocityGateEnabled = velocityGateEnabled == JNI_TRUE;
  behavior.velocityGateInverted = velocityGateInverted == JNI_TRUE;
  behavior.velocityThreshold = static_cast<std::uint8_t>(std::clamp(static_cast<int>(velocityThreshold), 0, 127));
  return gEngine.configureGlide(static_cast<std::size_t>(moduleIndex), behavior) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigureModuleModulation(
    JNIEnv*, jclass, jint moduleIndex, jint mode, jfloat rateHz, jfloat intensity) {
  return gEngine.configureModuleModulation(
             static_cast<std::size_t>(moduleIndex),
             static_cast<std::uint8_t>(std::clamp(static_cast<int>(mode), 0, 4)), rateHz, intensity)
             ? JNI_TRUE
             : JNI_FALSE;
}

// Vocoder: `values` = voz, formant, attack, release, consoantes, mix, gate, ensemble.
extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetVocoder(
    JNIEnv* environment, jclass, jint moduleIndex, jint bands, jint carrier, jfloatArray patch, jfloat holdMs,
    jint options, jfloatArray values) {
  if (moduleIndex < 0 || values == nullptr || environment->GetArrayLength(values) != 8) return JNI_FALSE;
  std::array<jfloat, 8> knobs{};
  environment->GetFloatArrayRegion(values, 0, 8, knobs.data());
  hook_keys::VocoderSettings settings;
  settings.bands = static_cast<std::uint8_t>(bands <= 16 ? 16 : 32);
  settings.carrier = static_cast<std::uint8_t>(std::clamp<jint>(carrier, 0, hook_keys::VocoderSettings::carrierCount - 1));
  const auto size = static_cast<jsize>(settings.synthPatch.patch.size());
  if (patch != nullptr && environment->GetArrayLength(patch) == size) {
    environment->GetFloatArrayRegion(patch, 0, size, settings.synthPatch.patch.data());
    settings.synthPatch.holdMs = holdMs;
    settings.synthPatch.options = static_cast<unsigned>(options) & 15u;
  }
  settings.voiceGainDb = knobs[0];
  settings.formant = knobs[1];
  settings.attackMs = knobs[2];
  settings.releaseMs = knobs[3];
  settings.consonants = knobs[4];
  settings.mix = knobs[5];
  settings.gateDb = knobs[6];
  settings.ensemble = knobs[7];
  return gEngine.setVocoder(static_cast<std::size_t>(moduleIndex), settings) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeRemoveVocoder(JNIEnv*, jclass, jint moduleIndex) {
  if (moduleIndex >= 0) gEngine.removeVocoder(static_cast<std::size_t>(moduleIndex));
}

extern "C" JNIEXPORT jfloatArray JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeVocoderLevels(JNIEnv* environment, jclass, jint moduleIndex) {
  const auto levels = moduleIndex >= 0 ? gEngine.vocoderLevels(static_cast<std::size_t>(moduleIndex)) : std::vector<float>{};
  auto result = environment->NewFloatArray(static_cast<jsize>(levels.size()));
  if (result != nullptr) environment->SetFloatArrayRegion(result, 0, static_cast<jsize>(levels.size()), levels.data());
  return result;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetVoiceCapture(
    JNIEnv*, jclass, jboolean enabled, jint deviceId, jint channels, jint channel) {
  return gEngine.setVoiceCapture(enabled == JNI_TRUE, deviceId, channels, channel) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeRefreshVoiceCapture(JNIEnv*, jclass) {
  return gEngine.refreshVoiceCapture() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetVoiceIsolation(JNIEnv*, jclass, jboolean enabled) {
  gEngine.setVoiceIsolation(enabled == JNI_TRUE);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigureSynth(
    JNIEnv* env, jclass, jfloatArray patch, jfloat holdMs) {
  hook_keys::CatSynthSettings config;
  if (!patch || env->GetArrayLength(patch) != static_cast<jsize>(config.patch.size())) return JNI_FALSE;
  env->GetFloatArrayRegion(patch, 0, static_cast<jsize>(config.patch.size()), config.patch.data());
  if (env->ExceptionCheck()) return JNI_FALSE;
  config.holdMs = holdMs;
  return gEngine.configureSynth(config) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigureSynthOptions(
    JNIEnv* env, jclass, jfloatArray patch, jfloat holdMs, jint options) {
  hook_keys::CatSynthSettings config;
  if (!patch || env->GetArrayLength(patch) != static_cast<jsize>(config.patch.size())) return JNI_FALSE;
  env->GetFloatArrayRegion(patch, 0, static_cast<jsize>(config.patch.size()), config.patch.data());
  if (env->ExceptionCheck()) return JNI_FALSE;
  config.holdMs = holdMs;
  config.options = static_cast<unsigned>(options) & 15u;
  return gEngine.configureSynth(config) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetTempo(JNIEnv*, jclass, jfloat bpm) {
  return gEngine.setTempo(bpm) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetGlobalTranspose(JNIEnv*, jclass, jint semitones) {
  return gEngine.setGlobalTranspose(static_cast<int>(semitones)) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetMetronomeOutput(
    JNIEnv*, jclass, jint channelStart, jint channelCount) {
  return gEngine.setMetronomeOutput(static_cast<int>(channelStart), static_cast<int>(channelCount)) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigureMetronome(
    JNIEnv*, jclass, jboolean enabled, jfloat bpm, jfloat volume, jint clickSound,
    jboolean accentEnabled, jboolean doubleTimeEnabled, jint numerator, jint denominator, jboolean restart) {
  return gEngine.configureMetronome(
             enabled == JNI_TRUE, bpm, volume, clickSound,
             accentEnabled == JNI_TRUE, doubleTimeEnabled == JNI_TRUE, numerator, denominator,
             restart == JNI_TRUE)
             ? JNI_TRUE
             : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetOutputGain(
    JNIEnv*, jclass, jfloat db, jboolean enabled, jint channelStart, jint channelCount) {
  return gEngine.setOutputGain(db, enabled == JNI_TRUE, channelStart, channelCount)
      ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeStopAllNotes(JNIEnv*, jclass) {
  gEngine.stopAllNotes();
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeSetModuleEnabledMask(JNIEnv*, jclass, jint mask) {
  return gEngine.setModuleEnabledMask(static_cast<std::uint8_t>(mask)) ? JNI_TRUE : JNI_FALSE;
}

// ---- Native host editor pages (same contract as HookKeysNativeEngine.mm) ----
namespace {
template <typename T, std::size_t N>
bool readArray(JNIEnv* env, jfloatArray array, std::array<T, N>& out) {
  if (array == nullptr || env->GetArrayLength(array) != static_cast<jsize>(N)) return false;
  jfloat values[N];
  env->GetFloatArrayRegion(array, 0, static_cast<jsize>(N), values);
  for (std::size_t index = 0; index < N; ++index) {
    if (!std::isfinite(values[index])) return false;
    out[index] = static_cast<T>(values[index]);
  }
  return true;
}

// Lista de tamanho variável: aceita só os tamanhos em `sizes` (até N).
template <typename T, std::size_t N>
bool readArrayOf(JNIEnv* env, jfloatArray array, std::array<T, N>& out, std::size_t& count,
                 std::initializer_list<std::size_t> sizes) {
  if (array == nullptr) return false;
  count = static_cast<std::size_t>(env->GetArrayLength(array));
  if (std::find(sizes.begin(), sizes.end(), count) == sizes.end() || count > N) return false;
  jfloat values[N];
  env->GetFloatArrayRegion(array, 0, static_cast<jsize>(count), values);
  for (std::size_t index = 0; index < count; ++index) {
    if (!std::isfinite(values[index])) return false;
    out[index] = static_cast<T>(values[index]);
  }
  return true;
}
}  // namespace

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigureEqualizer(
    JNIEnv* env, jclass, jint moduleIndex, jboolean enabled, jfloatArray types, jfloatArray frequencies,
    jfloatArray gains, jfloatArray qualities, jfloatArray cutStages) {
  auto* runtime = gEngine.activeRuntime();
  std::array<float, 5> type{}, frequency{}, gain{}, quality{}, stage{};
  if (runtime == nullptr || moduleIndex < 0 || moduleIndex >= 8 || !readArray(env, types, type) ||
      !readArray(env, frequencies, frequency) || !readArray(env, gains, gain) ||
      !readArray(env, qualities, quality) || !readArray(env, cutStages, stage)) return JNI_FALSE;
  hook_keys::EqConfig eq;
  eq.enabled = enabled == JNI_TRUE;
  for (std::size_t index = 0; index < 5; ++index) {
    const int kind = static_cast<int>(type[index]), stages = static_cast<int>(stage[index]);
    if (kind < 0 || kind > 4 || stages < 1 || stages > 8) return JNI_FALSE;
    eq.bands[index] = {true, static_cast<hook_keys::EqBandType>(kind), frequency[index], gain[index],
        quality[index], static_cast<std::uint8_t>(stages)};
  }
  return runtime->setModuleEqualizer(static_cast<std::size_t>(moduleIndex), eq) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigureReverb(
    JNIEnv*, jclass, jint moduleIndex, jboolean enabled, jint impulse, jfloat mix, jfloat decay, jfloat lowCut, jfloat mod) {
  auto* runtime = gEngine.activeRuntime();
  // lowCut: passa-altas do sinal do reverb em Hz (20 = desligado). mod: Shimmer.
  return runtime != nullptr && moduleIndex >= 0 && moduleIndex < 8 && impulse >= 0 && impulse < hook_keys::ReverbConfig::kImpulseCount && std::isfinite(lowCut) && std::isfinite(mod) &&
      runtime->setModuleReverb(static_cast<std::size_t>(moduleIndex), enabled == JNI_TRUE,
          static_cast<std::uint8_t>(impulse), mix, decay, std::max(20.0f, lowCut), std::max(0.0f, mod)) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigureDelay(
    JNIEnv*, jclass, jint moduleIndex, jboolean enabled, jboolean sync, jfloat milliseconds,
    jfloat beatMultiplier, jfloat feedback, jfloat mix) {
  auto* runtime = gEngine.activeRuntime();
  if (runtime == nullptr || moduleIndex < 0 || moduleIndex >= 8) return JNI_FALSE;
  hook_keys::DelayConfig delay;
  delay.enabled = enabled == JNI_TRUE; delay.sync = sync == JNI_TRUE;
  delay.delayMs = milliseconds; delay.beatMultiplier = beatMultiplier;
  delay.feedback = feedback; delay.mix = mix;
  return runtime->setModuleDelay(static_cast<std::size_t>(moduleIndex), delay) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigureSoundEffects(
    JNIEnv* env, jclass, jint moduleIndex, jboolean compressorEnabled, jfloatArray compressor,
    jboolean chorusEnabled, jfloatArray chorus, jboolean vibesEnabled, jfloatArray vibes, jboolean vinylEnabled) {
  auto* runtime = gEngine.activeRuntime();
  std::array<float, 6> c{}; std::array<float, 3> h{}, v{};
  if (runtime == nullptr || moduleIndex < 0 || moduleIndex >= 8 || !readArray(env, compressor, c) ||
      !readArray(env, chorus, h) || !readArray(env, vibes, v)) return JNI_FALSE;
  return runtime->setModuleSoundEffects(static_cast<std::size_t>(moduleIndex),
      {compressorEnabled == JNI_TRUE, c[0], c[1], c[2], c[3], c[4], c[5]},
      {chorusEnabled == JNI_TRUE, h[0], h[1], h[2]},
      {vibesEnabled == JNI_TRUE, v[0], v[1], vinylEnabled == JNI_TRUE, v[2]}) ? JNI_TRUE : JNI_FALSE;
}

// Wah [rate, depth, resonance, envelope, mix], Phaser [rate, depth, feedback, mix],
// Amp [drive, tone, levelDb, mix].
extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigureStompEffects(
    JNIEnv* env, jclass, jint moduleIndex, jboolean wahEnabled, jfloatArray wah,
    jboolean phaserEnabled, jfloatArray phaser, jboolean ampEnabled, jfloatArray amp) {
  auto* runtime = gEngine.activeRuntime();
  std::array<float, 5> w{}; std::array<float, 4> p{}, a{};
  if (runtime == nullptr || moduleIndex < 0 || moduleIndex >= 8 || !readArray(env, wah, w) ||
      !readArray(env, phaser, p) || !readArray(env, amp, a)) return JNI_FALSE;
  return runtime->setModuleStompEffects(static_cast<std::size_t>(moduleIndex),
      {wahEnabled == JNI_TRUE, w[0], w[1], w[2], w[3], w[4]},
      {phaserEnabled == JNI_TRUE, p[0], p[1], p[2], p[3]},
      {ampEnabled == JNI_TRUE, a[0], a[1], a[2], a[3]}) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigureGainLimiter(
    JNIEnv*, jclass, jint moduleIndex, jboolean enabled) {
  auto* runtime = gEngine.activeRuntime();
  return runtime != nullptr && moduleIndex >= 0 && moduleIndex < 8 &&
      runtime->setModuleGainLimiter(static_cast<std::size_t>(moduleIndex), enabled == JNI_TRUE)
      ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigureTone(
    JNIEnv* env, jclass, jint moduleIndex, jboolean enabled, jint type, jfloatArray values,
    jfloatArray velocity, jboolean envelopeEnabled) {
  auto* runtime = gEngine.activeRuntime();
  // velocity: 5 alturas, ou 5 alturas + 5 posições (pontos livres do modo User).
  std::array<float, 7> value{}; std::array<float, 10> curve{}; std::size_t curveCount = 0;
  if (runtime == nullptr || moduleIndex < 0 || moduleIndex >= 8 || type < 0 || type > 3 ||
      !readArray(env, values, value) || !readArrayOf(env, velocity, curve, curveCount, {5, 10})) return JNI_FALSE;
  hook_keys::CutoffConfig filter;
  filter.enabled = enabled == JNI_TRUE; filter.type = static_cast<hook_keys::FilterKind>(type);
  filter.frequencyHz = value[0];
  for (std::size_t index = 0; index < 5; ++index) {
    if (curve[index] < 0 || curve[index] > 127 || std::floor(curve[index]) != curve[index]) return JNI_FALSE;
    filter.velocityCurve[index] = static_cast<std::uint8_t>(curve[index]);
  }
  for (std::size_t index = 5; index < curveCount; ++index) {
    if (curve[index] < 0 || curve[index] > 127 || std::floor(curve[index]) != curve[index]) return JNI_FALSE;
    filter.velocityInputs[index - 5] = static_cast<std::uint8_t>(curve[index]);
  }
  filter.envelope = {envelopeEnabled == JNI_TRUE, value[2], value[3], value[4], value[5], value[6]};
  return runtime->setModuleTone(static_cast<std::size_t>(moduleIndex), filter, value[1]) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigurePerformance(
    JNIEnv* env, jclass, jint moduleIndex, jfloatArray routing, jfloatArray velocity, jboolean sustain,
    jboolean modulation, jboolean noSens, jboolean dualMono) {
  auto* runtime = gEngine.activeRuntime();
  // velocity: 5 alturas, Limite, Teto; opcionais: 5 posições livres, Pedal Noise, o volume dele (dB + 60)
  // e a % do amplificador que segue o velocity com o No Sens desligado.
  // Depois, a curva do amplificador (5 alturas e 5 posições) e por fim o Release
  // Noise e o volume dele (dB + 60).
  std::array<float, 8> route{}; std::array<float, 31> curve{}; std::size_t curveCount = 0;
  if (runtime == nullptr || moduleIndex < 0 || moduleIndex >= 8 || !readArray(env, routing, route) ||
      !readArrayOf(env, velocity, curve, curveCount, {7, 12, 13, 14, 15, 25, 27, 29, 30, 31})) return JNI_FALSE;
  const std::array<int, 8> lower{-1, 0, 0, -3, 1, 0, 1, 0}, upper{2, 127, 127, 3, 128, 31, 2, 2};
  for (std::size_t index = 0; index < lower.size(); ++index) {
    if (route[index] < lower[index] || route[index] > upper[index] || std::floor(route[index]) != route[index]) return JNI_FALSE;
  }
  for (std::size_t index = 0; index < curveCount; ++index) {
    if (curve[index] < 0 || curve[index] > 127 || std::floor(curve[index]) != curve[index]) return JNI_FALSE;
  }
  const auto r = [&](std::size_t index) { return static_cast<int>(route[index]); };
  if (r(1) > r(2) || curve[6] == 0 || r(5) + r(6) > 32) return JNI_FALSE;
  hook_keys::ModuleConfig config;
  config.midiInputSlot = r(0) < 0 ? hook_keys::kAllMidiInputs : static_cast<std::uint8_t>(r(0));
  config.lowNote = static_cast<std::uint8_t>(r(1)); config.highNote = static_cast<std::uint8_t>(r(2));
  config.octaveShift = static_cast<std::int8_t>(r(3)); config.polyphony = static_cast<std::uint16_t>(r(4));
  config.outputChannelStart = static_cast<std::uint8_t>(r(5)); config.outputChannelCount = static_cast<std::uint8_t>(r(6));
  config.mono = r(7) > 0; config.legato = r(7) == 2;
  config.sustainInputEnabled = sustain == JNI_TRUE; config.modulationInputEnabled = modulation == JNI_TRUE;
  config.noVelocitySensitivity = noSens == JNI_TRUE; config.outputDualMono = dualMono == JNI_TRUE;
  for (std::size_t index = 0; index < 5; ++index) config.velocityCurve[index] = static_cast<std::uint8_t>(curve[index]);
  config.velocityIgnoreAbove = static_cast<std::uint8_t>(curve[5]); config.velocityCeiling = static_cast<std::uint8_t>(curve[6]);
  if (curveCount >= 12) for (std::size_t index = 0; index < 5; ++index) config.velocityCurveInputs[index] = static_cast<std::uint8_t>(curve[7 + index]);
  config.pedalNoise = curveCount >= 13 && curve[12] > 0;
  if (curveCount >= 14) config.pedalNoiseDb = std::min(72.0f, curve[13]) - 60.0f;
  if (curveCount >= 15) config.velocityAmpDepth = std::min(100.0f, curve[14]) / 100.0f;
  if (curveCount >= 25) for (std::size_t index = 0; index < 5; ++index) {
    config.ampVelocityCurve[index] = static_cast<std::uint8_t>(curve[15 + index]);
    config.ampVelocityInputs[index] = static_cast<std::uint8_t>(curve[20 + index]);
  }
  config.releaseNoise = curveCount >= 27 && curve[25] > 0;
  if (curveCount >= 27) config.releaseNoiseDb = std::min(72.0f, curve[26]) - 60.0f;
  config.felt = curveCount >= 29 && curve[27] > 0;
  config.sameKeyMode = curveCount >= 30 ? static_cast<std::uint8_t>(std::clamp(static_cast<int>(curve[29]), 0, 2)) : 0;
  config.rePedaling = curveCount >= 31 ? curve[30] > 0.5f : true;
  if (curveCount >= 29) config.feltDb = std::min(72.0f, curve[28]) - 60.0f;
  return runtime->setModulePerformance(static_cast<std::size_t>(moduleIndex), config) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_hookdeveloper_hookkeys_BronzeEngine_nativeConfigureArpeggiator(
    JNIEnv*, jclass, jint moduleIndex, jboolean enabled, jint mode, jint octaves, jfloat beatMultiplier,
    jfloat measureBeats, jfloat gate, jfloat swing, jboolean autoFaderEnabled, jfloat autoFaderBeats,
    jfloat autoFaderDepthDb) {
  auto* runtime = gEngine.activeRuntime();
  if (runtime == nullptr || moduleIndex < 0 || moduleIndex >= 8 || mode < 0 || mode > 4 || octaves < 1 || octaves > 4) return JNI_FALSE;
  hook_keys::NativeArpeggiatorConfig config;
  config.enabled = enabled == JNI_TRUE; config.mode = static_cast<std::uint8_t>(mode);
  config.octaves = static_cast<std::uint8_t>(octaves); config.beatMultiplier = beatMultiplier;
  config.measureBeats = measureBeats; config.gate = gate; config.swing = swing;
  config.autoFaderEnabled = autoFaderEnabled == JNI_TRUE; config.autoFaderBeats = autoFaderBeats;
  config.autoFaderDepthDb = autoFaderDepthDb;
  return runtime->setNativeArpeggiator(static_cast<std::size_t>(moduleIndex), config) ? JNI_TRUE : JNI_FALSE;
}
