#pragma once

#include "hook_keys/DspTypes.hpp"
#include "../../third_party/FFTConvolver/TwoStageFFTConvolver.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <memory>
#include <mutex>
#include <vector>

namespace hook_keys {

class EqSpectrum;

struct ModuleProcessorLevels final {
  float compressorInput = 0.0f;
  float compressorOutput = 0.0f;
};

class ModuleEffects final {
public:
  ModuleEffects() = default;

  // Call before starting audio. Rotary, Chorus, Wah, Phaser, Amp, Vibes and the Organ cabinet are
  // allocated here; Delay and Reverb wait for prepareFor().
  void prepare(double sampleRate, bool organModule = false);
  // Control thread, before a configuration reaches setConfig(): allocates the
  // Delay line and the selected Reverb IR the first time they are used. Four
  // IRs and 4 s of Delay in every module cost ~16 MB per module even with both
  // effects off; now a module pays only for what it plays. Safe while the audio
  // thread runs; HookKeysEngine::setModuleConfig calls it for every module.
  void prepareFor(const ModuleEffectsConfig& config) noexcept;
  [[nodiscard]] bool prepareReverbImpulse(std::uint8_t impulse, float tail = 1.0f) noexcept;
  // Duração do IR inteiro (Time 100%) em segundos; a tela mostra o Time em ms.
  [[nodiscard]] static double reverbImpulseSeconds(std::uint8_t impulse) noexcept;
  [[nodiscard]] bool prepareDelayLines() noexcept;
  void reset() noexcept;

  // Audio thread only. These operations are bounded and never allocate.
  void setConfig(ModuleEffectsConfig config, float tempoBpm) noexcept;
  void setTempo(float tempoBpm) noexcept;
  void setModulation(std::uint8_t value) noexcept;
  void triggerTranceGate() noexcept;
  ModuleProcessorLevels process(
      float* left, float* right, std::size_t frames,
      bool captureCompressorLevels = false, EqSpectrum* spectrum = nullptr) noexcept;
  [[nodiscard]] bool requiresSilentProcessing() const noexcept {
    // Delay e Reverb continuam para renderizar a cauda. Vibes continua para
    // manter o ruído de superfície do vinil mesmo entre uma nota e outra.
    // Um efeito apenas configurado, mas que ainda não recebeu áudio, não deve
    // manter convoluções silenciosas rodando em todos os módulos/presets.
    return effectTailActive_ ||
        (config_.loFi.enabled && config_.loFi.vinylEnabled);
  }

private:
  struct Biquad final {
    float b0 = 1.0f;
    float b1 = 0.0f;
    float b2 = 0.0f;
    float a1 = 0.0f;
    float a2 = 0.0f;
    float targetB0 = 1.0f;
    float targetB1 = 0.0f;
    float targetB2 = 0.0f;
    float targetA1 = 0.0f;
    float targetA2 = 0.0f;
    float stepB0 = 0.0f;
    float stepB1 = 0.0f;
    float stepB2 = 0.0f;
    float stepA1 = 0.0f;
    float stepA2 = 0.0f;
    float z1Left = 0.0f;
    float z2Left = 0.0f;
    float z1Right = 0.0f;
    float z2Right = 0.0f;
    bool enabled = false;
    bool targetEnabled = false;
    bool coefficientsInitialized = false;
    std::uint32_t smoothingSamplesRemaining = 0;

    void configure(const EqBandConfig& config, double sampleRate) noexcept;
    void reset() noexcept;
    void process(float& left, float& right) noexcept;
    void advanceCoefficients() noexcept;
  };

  struct Equalizer final {
    static constexpr std::size_t maximumCutStages = 8;
    std::array<std::array<Biquad, maximumCutStages>, 5> bands{};
    bool enabled = false;

    void configure(const EqConfig& config, double sampleRate) noexcept;
    void reset() noexcept;
    void process(float* left, float* right, std::size_t frames) noexcept;
  };

  struct Compressor final {
    CompressorConfig config{};
    double sampleRate = 48000.0;
    float envelope = 0.0f;
    float attackCoefficient = 0.0f;
    float releaseCoefficient = 0.0f;
    float outputGain = 1.0f;
    float currentOutputGain = 1.0f;
    float currentMix = 1.0f;
    float currentThresholdDb = 0.0f;
    float currentSlope = 0.0f;
    float controlSmoothing = 0.0f;
    // Abaixo do threshold o ganho e so o de saida: pula log10/pow por amostra.
    float thresholdLinear = 1.0f;

    void configure(CompressorConfig next, double nextSampleRate) noexcept;
    void reset() noexcept;
    void process(float* left, float* right, std::size_t frames) noexcept;
  };

  struct StereoDelay final {
    struct Lines final {
      std::vector<float> left;
      std::vector<float> right;
    };

    DelayConfig config{};
    double sampleRate = 48000.0;
    float tempoBpm = 120.0f;
    // 4 s estéreo (1,5 MB) por módulo: a linha nasce na thread de controle na
    // primeira configuração que liga o Delay; o callback só lê o ponteiro.
    std::atomic<Lines*> lines{nullptr};
    std::unique_ptr<Lines> ownedLines;
    std::mutex preparation;
    std::size_t writeIndex = 0;
    // Amostras escritas desde que o Delay (re)começou. O que é mais antigo é
    // som de antes (ligar de novo, panic): lê como silêncio, sem zerar 1,5 MB
    // dentro do callback e sem repetir ecos velhos.
    std::size_t freshSamples = 0;
    float currentDelaySamples = 1.0f;
    float currentMix = 0.0f;
    float currentFeedback = 0.0f;

    void prepare(double nextSampleRate);
    bool prepareLines() noexcept;
    void configure(DelayConfig next, float nextTempoBpm) noexcept;
    void setTempo(float nextTempoBpm) noexcept;
    void reset() noexcept;
    void process(float* left, float* right, std::size_t frames) noexcept;
    [[nodiscard]] std::size_t capacity() const noexcept;
    [[nodiscard]] float targetDelaySamples() const noexcept;
  };

  struct Reverb final {
    struct ConvolutionPair final {
      fftconvolver::TwoStageFFTConvolver left;
      fftconvolver::TwoStageFFTConvolver right;
      bool ready = false;
      float tail = 1.0f;
    };
    static constexpr std::uint8_t kNoImpulse = 0xff;

    Reverb() noexcept {
      for (auto& convolver : convolvers) convolver.store(nullptr, std::memory_order_relaxed);
    }

    ReverbConfig config{};
    double sampleRate = 48000.0;
    // O Mix é automatizado enquanto o áudio toca. O valor corrente segue o
    // alvo por uma rampa curta para não criar degraus/estalos no dry/wet.
    float currentMix = config.mix;
    // One cached Decay version per IR. Control workers replace it if Decay
    // changes; the playing version stays pinned until audio adopts the new IR.
    // Mix-only edits and selecting an unchanged cached profile never rebuild it.
    std::array<std::atomic<ConvolutionPair*>, ReverbConfig::kImpulseCount> convolvers{};
    std::array<std::unique_ptr<ConvolutionPair>, ReverbConfig::kImpulseCount> ownedConvolvers{};
    // Two hazard slots: one pins the playing IR, one protects acquisition.
    // Retired versions are deleted only by the control worker, never in audio.
    std::atomic<ConvolutionPair*> playing{nullptr};
    std::atomic<ConvolutionPair*> acquiring{nullptr};
    std::vector<std::unique_ptr<ConvolutionPair>> retiredConvolvers;
    ConvolutionPair* activePair = nullptr; // audio thread only
    std::mutex preparation;
    // Perfil que está soando. Ligar de novo, trocar de IR ou o panic começam
    // do silêncio: o histórico do perfil é limpo antes do primeiro bloco, em
    // vez de a cauda de antes voltar a tocar.
    std::uint8_t activeImpulse = kNoImpulse;
    std::array<float, 256> wetLeft{};
    std::array<float, 256> wetRight{};
    // Low Cut do sinal molhado (biquad passa-altas, Butterworth). A frequência
    // segue o knob por bloco, sem degrau; o estado zera junto com o histórico.
    float currentLowCutHz = ReverbConfig::kLowCutMinHz;
    std::array<float, 5> lowCutCoefficients{{1.0f, 0.0f, 0.0f, 0.0f, 0.0f}};
    std::array<std::array<float, 4>, 2> lowCutState{};
    void updateLowCut(std::size_t frames) noexcept;
    // Mod do Shimmer: o sinal molhado passa por um atraso curto que oscila
    // devagar, com os lados em quadratura. Com o Mod em 0 o atraso é zero e o
    // som sai idêntico ao do IR.
    std::array<std::vector<float>, 2> modBuffers;
    std::size_t modWriteIndex = 0;
    float currentModDepth = 0.0f;
    double modSlowPhase = 0.0;
    double modFastPhase = 0.0;
    void resetModulation() noexcept;
    void modulate(std::size_t frames) noexcept;

    void prepare(double nextSampleRate);
    bool prepareImpulse(std::uint8_t impulse, float tail = 1.0f) noexcept;
    void configure(ReverbConfig next) noexcept;
    void reset() noexcept;
    void process(float* left, float* right, std::size_t frames) noexcept;
  };

  struct Cabinet final {
    struct ConvolutionPair final {
      fftconvolver::TwoStageFFTConvolver left;
      fftconvolver::TwoStageFFTConvolver right;
      bool ready = false;
    };

    double sampleRate = 48000.0;
    std::array<ConvolutionPair, 2> convolvers{}; // Rotary Off, Rotary On
    std::array<std::array<float, 256>, 2> wetLeft{};
    std::array<std::array<float, 256>, 2> wetRight{};
    // Ganho fixo de cada IR, medido uma vez no prepare com um acorde de órgão.
    // Fixo de propósito: um ganho que segue o sinal comprime e "respira".
    std::array<float, 2> loudnessGain{{4.0f, 4.0f}};
    std::size_t activeImpulse = 0;
    bool wasEnabled = false;
    // Troca de IR (rotor girando/parado) em crossfade, sem estalo.
    std::size_t fadeFrames = 0;
    std::size_t fadeRemaining = 0;

    void prepare(double nextSampleRate);
    void reset() noexcept;
    void process(float* left, float* right, std::size_t frames, bool enabled, bool rotaryOn) noexcept;
  };

  // Caixa Leslie de dois rotores (corneta e tambor), captada por dois microfones.
  // A geometria segue o OpenB3 (que incorpora o b_whirl do setBfree): o atraso de cada rotor é a distância
  // real até o microfone, sqrt((d - r·cos v)² + (r·sin v)²), o que dá ao Doppler
  // a curva torta de verdade (a chegada é mais rápida que a saída). Em cima
  // disso vêm a modulação de volume e de brilho pela direção, a reflexão do
  // gabinete, um vazamento seco, inércias diferentes e um drive leve.
  struct RotarySpeaker final {
    // Distâncias usadas no OpenB3/Beatrix (b_whirl): microfone a 42 cm,
    // corneta de raio 19,2 cm e tambor de 22 cm, ar a 340 m/s.
    static constexpr float kMicDistanceCm = 42.0f;
    static constexpr float kHornRadiusCm = 19.2f;
    static constexpr float kDrumRadiusCm = 22.0f;
    static constexpr float kAirSpeedMetersPerSecond = 340.0f;
    // Primeira reflexão no gabinete: 81,5 cm na corneta e 121,5 cm no tambor.
    static constexpr float kHornReflectionCm = 81.5f;
    static constexpr float kDrumReflectionCm = 121.5f;
    static constexpr std::size_t kDisplacementSize = 1024;

    RotaryConfig config{};
    std::uint8_t effectiveSpeed = 1;
    double sampleRate = 48000.0;
    std::array<std::vector<float>, 2> hornBuffers;
    std::array<std::vector<float>, 2> drumBuffers;
    // Distância corneta→microfone e tambor→microfone, em samples, por ângulo.
    std::array<float, kDisplacementSize> hornDisplacement{};
    std::array<float, kDisplacementSize> drumDisplacement{};
    float micDistanceSamples = 0.0f;

    // Organ: caminhos do som de cada rotor até os dois microfones, medidos nas notas gravadas do
    // timbre Fast Rotary (direto, boca oposta da corneta e reflexos da caixa).
    struct OrganPath final {
      float delay = 0.0f;       // samples, neste instante
      float delayStep = 0.0f;
      float gain = 0.0f;
      float gainStep = 0.0f;
      float tone = 0.0f;        // estado do abafamento do caminho
    };
    static constexpr std::size_t kOrganHornPaths = 5;
    static constexpr std::size_t kOrganDrumPaths = 3;
    static constexpr std::size_t kOrganControlFrames = 16;
    std::array<std::array<OrganPath, kOrganHornPaths>, 2> organHorn{};
    std::array<std::array<OrganPath, kOrganDrumPaths>, 2> organDrum{};
    std::array<float, kOrganHornPaths> organHornTone{};
    std::array<float, kOrganDrumPaths> organDrumTone{};
    float organCrossoverCoefficient = 0.0f;
    std::array<float, 2> organCrossoverState{};
    std::array<Biquad, 2> organCrossover{}; // grave, agudo
    Biquad organHornMouth{}; // a corneta abafa o agudo
    Biquad organDrumBody{};  // corpo das notas altas
    std::size_t organControlFrame = 0;
    bool organPathsReady = false;
    float organAmount = 1.0f; // Depth x presença do giro
    float organSamplesPerCm = 0.0f;
    float organGlide = 1.0f;
    float hornReflectionSamples = 0.0f;
    float drumReflectionSamples = 0.0f;
    std::size_t writeIndex = 0;
    double hornPhase = 0.0;
    double drumPhase = 0.25;
    float hornHz = 0.0f;
    float drumHz = 0.0f;
    // A corneta é leve e acelera rápido, mas leva o dobro para parar; o tambor
    // é pesado e faz o contrário (setBfree: 0,161/0,321 s e 4,127/1,371 s).
    float hornAccSmoothing = 0.0f;
    float hornDecSmoothing = 0.0f;
    float hornBrakeSmoothing = 0.0f;
    // Organ: quanto do giro está no som. Off freia os rotores e, junto com a
    // frenagem, o som volta a ser o sinal sem coloração nenhuma.
    float presence = 1.0f;
    float presenceRise = 0.0f;
    float presenceFall = 0.0f;
    float drumAccSmoothing = 0.0f;
    float drumDecSmoothing = 0.0f;
    // Crossover Linkwitz-Riley de 4ª ordem em 800 Hz (dois Butterworth em série).
    std::array<Biquad, 2> drumLowPass{};
    std::array<Biquad, 2> hornHighPass{};
    std::array<float, 2> hornTone{};

    void prepare(double nextSampleRate);
    void configure(RotaryConfig next) noexcept;
    void setModulation(std::uint8_t value) noexcept;
    void reset() noexcept;
    void process(float* left, float* right, std::size_t frames) noexcept;
    void processOrgan(float* left, float* right, std::size_t frames) noexcept;
    void updateOrganPaths() noexcept;
    [[nodiscard]] float read(const std::vector<float>& buffer, float delaySamples) const noexcept;
    // Atraso em samples de um rotor visto em `turns` voltas (0..1), já com o
    // Depth encolhendo o raio em volta da distância do microfone.
    [[nodiscard]] float displacementAt(
        const std::array<float, kDisplacementSize>& table, float turns, float depth) const noexcept;
  };

  // Chorus: uma linha de atraso por lado, com os dois LFOs em quadratura para
  // o som abrir no estéreo.
  struct Chorus final {
    bool initialized = false;
    float currentMix = 0.0f;
    float currentDepth = 0.0f;
    float controlSmoothing = 0.0f;
    double sampleRate = 48000.0;
    std::array<std::vector<float>, 2> buffers;
    std::size_t writeIndex = 0;
    double phase = 0.0;

    void prepare(double nextSampleRate);
    void reset() noexcept;
    void process(const ChorusConfig& config, float* left, float* right, std::size_t frames) noexcept;
  };

  struct Wah final {
    double sampleRate = 48000.0;
    float controlSmoothing = 0.0f;
    float envelopeAttack = 0.0f;
    float envelopeRelease = 0.0f;
    bool initialized = false;
    float currentDepth = 0.0f;
    float currentResonance = 0.0f;
    float currentEnvelope = 0.0f;
    float currentMix = 0.0f;
    float follower = 0.0f;
    float position = 0.5f;
    float g = 0.0f;
    float k = 1.0f;
    std::size_t coefficientCountdown = 0;
    double phase = 0.0;
    std::array<float, 2> ic1{};
    std::array<float, 2> ic2{};

    void prepare(double nextSampleRate);
    void reset() noexcept;
    void process(const WahConfig& config, float* left, float* right, std::size_t frames) noexcept;
  };

  struct Phaser final {
    static constexpr std::size_t kStages = 6;
    double sampleRate = 48000.0;
    float controlSmoothing = 0.0f;
    bool initialized = false;
    float currentDepth = 0.0f;
    float currentFeedback = 0.0f;
    float currentMix = 0.0f;
    std::array<float, 2> coefficient{};
    std::array<float, 2> feedbackSample{};
    std::array<std::array<float, kStages>, 2> state{};
    std::size_t coefficientCountdown = 0;
    double phase = 0.0;

    void prepare(double nextSampleRate);
    void reset() noexcept;
    void process(const PhaserConfig& config, float* left, float* right, std::size_t frames) noexcept;
  };

  struct Amp final {
    double sampleRate = 48000.0;
    float controlSmoothing = 0.0f;
    bool initialized = false;
    float currentDrive = 0.0f;
    float currentTone = 0.0f;
    float currentLevel = 1.0f;
    float currentMix = 0.0f;
    float gain = 1.0f;
    float makeup = 1.0f;
    float toneCoefficient = 1.0f;
    std::size_t coefficientCountdown = 0;
    std::array<float, 2> inputHighPass{};
    std::array<float, 2> inputPrevious{};
    std::array<float, 2> toneLowPass{};
    std::array<float, 2> dcInput{};
    std::array<float, 2> dcOutput{};

    void prepare(double nextSampleRate);
    void reset() noexcept;
    void process(const AmpConfig& config, float* left, float* right, std::size_t frames) noexcept;
  };

  struct LoFi final {
    double sampleRate = 48000.0;
    std::array<std::vector<float>, 2> buffers;
    std::size_t writeIndex = 0;
    // Amostras escritas desde o último reset: o panic não zera a linha inteira.
    std::size_t freshSamples = 0;
    double phase = 0.0;
    float currentRateHz = 1.0f;
    float currentAmountSemitones = 0.0f;
    float currentVinylGain = 0.0f;
    float currentNoiseGain = 0.0f;
    double noisePosition = 0.0;
    std::array<float, 2> toneLowPass{};
    std::array<float, 2> toneHighPassInput{};
    std::array<float, 2> toneHighPassOutput{};

    void prepare(double nextSampleRate);
    void reset() noexcept;
    void process(const LoFiConfig& config, float* left, float* right, std::size_t frames) noexcept;
    [[nodiscard]] float read(const std::vector<float>& buffer, float delaySamples) const noexcept;
    [[nodiscard]] float readNoise(std::size_t channel) const noexcept;
  };

  double sampleRate_ = 48000.0;
  float tempoBpm_ = 120.0f;
  ModuleEffectsConfig config_{};
  Biquad cutoff_{};
  Equalizer equalizer_{};
  Compressor compressor_{};
  StereoDelay delay_{};
  Reverb reverb_{};
  Cabinet cabinet_{};
  RotarySpeaker rotary_{};
  Chorus chorus_{};
  Wah wah_{};
  Phaser phaser_{};
  Amp amp_{};
  LoFi loFi_{};
  // Auto Fader: fase da onda que abaixa e devolve o volume no tempo do BPM.
  double autoFaderPhase_ = 0.0;
  double gatePhaseSamples_ = 0.0;
  double gateMeasurePhaseSamples_ = 0.0;
  std::uint8_t gateStep_ = 0;
  float gateGain_ = 1.0f;
  float gateAttackCoefficient_ = 0.01f;
  float gateReleaseCoefficient_ = 0.01f;
  float currentInputGain_ = 1.0f;
  float gainLimiterGain_ = 1.0f;
  // Low Cut do módulo: biquad passa-altas com rampa logarítmica de ~30 ms.
  float currentLowCutHz_ = ModuleEffectsConfig::kLowCutOffHz;
  std::array<float, 5> lowCutCoefficients_{{1.0f, 0.0f, 0.0f, 0.0f, 0.0f}};
  std::array<std::array<float, 4>, 2> lowCutState_{};
  void processLowCut(float* left, float* right, std::size_t frames) noexcept;
  float lastOutputLeft_ = 0.0f;
  float lastOutputRight_ = 0.0f;
  float previousOutputLeft_ = 0.0f;
  float previousOutputRight_ = 0.0f;
  // Maior passo entre amostras vizinhas nos últimos ~10 ms, por canal.
  float recentStepLeft_ = 0.0f;
  float recentStepRight_ = 0.0f;
  float transitionOffsetLeft_ = 0.0f;
  float transitionOffsetRight_ = 0.0f;
  bool hasProcessedOutput_ = false;
  bool effectTransitionPending_ = false;
  bool effectTailActive_ = false;
  std::size_t effectTailSilentFrames_ = 0;
  void processTranceGate(float* left, float* right, std::size_t frames) noexcept;
  void processAutoFader(float* left, float* right, std::size_t frames) noexcept;
  void configureCutoff() noexcept;
};

} // namespace hook_keys
