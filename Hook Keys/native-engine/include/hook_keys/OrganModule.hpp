#pragma once

#include "hook_keys/ModuleSynth.hpp"
#include "hook_keys/TinySoundFontModule.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace hook_keys {

// Bronze B3: nove drawbars, cada um o próprio SF2 tocando junto, com o volume
// dependendo de quanto aquela barra foi puxada. Uma nota do módulo 7 dispara
// as nove vozes ao mesmo tempo; renderAdd soma as nove com o ganho de cada
// drawbar aplicado por cima do ganho do módulo.
//
// Dois manuais, como num órgão de verdade: Upper e Lower têm cada um os seus
// nove drawbars (o Lower começa todo fechado) e escutam o dispositivo MIDI
// escolhido no Map Keyboard. As vozes do Lower dividem as amostras com as do
// Upper (só a reprodução é separada), então o segundo manual não dobra a RAM.
//
// Os drawbars compartilham uma única instância entre os presets.
class OrganModule final : public ModuleSynth {
public:
  static constexpr std::size_t kDrawbarCount = 9;
  static constexpr std::uint8_t kDrawbarMax = 8;
  // Cada drawbar é um SF2 no volume normal e os nove somam por cima, sempre com velocity cheia:
  // no registro de fábrica (888000000) o B3 saía uns 8 dB acima de um timbre e o acorde chegava
  // a 0 dBFS. -8 dB fixos o deixam no volume de um timbre; puxar mais drawbars continua somando.
  static constexpr float kDrawbarTrim = 0.39810717f;
  // Envelope fixo do Bronze B3 (pedido do usuário): as telas mostram os controles apagados e o motor
  // ignora qualquer outro valor, inclusive o de sessões, presets e backups antigos.
  static constexpr float kAttackMs = 0.0f;
  static constexpr float kHoldMs = 15000.0f;
  static constexpr float kDecayMs = 25000.0f;
  static constexpr float kReleaseMs = 35.0f;
  static constexpr float kSustainDb = 0.0f;
  static constexpr std::size_t kManualCount = 2;
  static constexpr std::size_t kUpperManual = 0;
  static constexpr std::size_t kLowerManual = 1;
  static constexpr std::uint8_t kBothManuals = 0b11;
  // Entrada do manual igual à do módulo (o "dispositivo padrão").
  static constexpr std::uint8_t kModuleInput = 0xfe;

  OrganModule(double sampleRate, std::size_t maximumBlockFrames);
  ~OrganModule() override = default;

  OrganModule(const OrganModule&) = delete;
  OrganModule& operator=(const OrganModule&) = delete;

  // Control/loader thread. Carrega os nove arquivos (um por drawbar, na
  // ordem 16', 5 1/3', 8', 4', 2 2/3', 2', 1 3/5', 1 1/3', 1'). Uma voz que
  // falhar em carregar fica muda, sem travar as outras oito.
  [[nodiscard]] bool loadVoice(std::size_t drawbarIndex, const char* utf8Path) noexcept;
  std::shared_ptr<ProgressiveSamples> playBankVoice(std::size_t index, TinySoundFontModule& source) noexcept;
  void unloadBankVoices() noexcept;
  void setSuspended(bool suspended) noexcept { suspended_.store(suspended, std::memory_order_release); }
  bool suspended() const noexcept override { return suspended_.load(std::memory_order_acquire); }
  void collectRetired() noexcept;
  bool sounding() const noexcept { return sounding_.load(std::memory_order_acquire); }
  // 0 (fechada) a 8 (toda puxada) — o mesmo valor que o drawbar mostra. Sem o manual, o Upper.
  void setDrawbarPosition(std::size_t drawbarIndex, std::uint8_t position) noexcept {
    setManualDrawbarPosition(kUpperManual, drawbarIndex, position);
  }
  void setManualDrawbarPosition(std::size_t manual, std::size_t drawbarIndex, std::uint8_t position) noexcept;
  // Control thread. Entrada MIDI de cada manual: kModuleInput (a do módulo), kAllMidiInputs ou o slot 0..2.
  // Trocar solta as teclas presas dos dois manuais, para nenhuma nota ficar sem Note Off.
  void setManualInputs(std::uint8_t upperInput, std::uint8_t lowerInput) noexcept;
  void setModulationMode(std::uint8_t mode, float rateHz, float intensity = 1.0f) noexcept;

  std::uint8_t manualsForInput(std::uint8_t inputSlot, std::uint8_t moduleInputSlot) const noexcept override;
  void setNextNoteManuals(std::uint8_t manuals) noexcept override { nextManuals_ = manuals & kBothManuals; }

  std::uint8_t soundingManuals(std::uint8_t note) const noexcept override;

  void beginBlock() noexcept override;
  void noteOn(std::uint8_t note, std::uint8_t velocity) noexcept override;
  void noteOnWithFilterVelocity(std::uint8_t note, std::uint8_t velocity,
      std::uint8_t filterVelocity) noexcept override;
  void setCutoffConfig(CutoffConfig config) noexcept override;
  void setNoVelocitySensitivity(bool enabled) noexcept override;
  void setVolumeEnvelope(
      float attackMs, float holdMs, float decayMs, float releaseMs, float sustainDb = 0.0f) noexcept;
  void useEmbeddedVolumeEnvelope() noexcept;
  void setVoiceMode(bool mono, bool legato) noexcept override;
  void setGlideBehavior(GlideBehavior behavior) noexcept override;
  void noteOff(std::uint8_t note) noexcept override;
  void stealNote(std::uint8_t note) noexcept override;
  void reholdNote(std::uint8_t note) noexcept override;
  void controlChange(std::uint8_t controller, std::uint8_t value) noexcept override;
  void pitchBend(std::uint16_t value) noexcept override;
  void allNotesOff() noexcept override;
  bool hasActiveVoices() const noexcept override;
  bool isVoicePoolNearlyFull() const noexcept override;
  bool canSkipRenderingWhenIdle() const noexcept override { return true; }
  void renderAdd(float* left, float* right, std::size_t frames, float gainLinear) noexcept override;

private:
  using Voices = std::array<std::unique_ptr<TinySoundFontModule>, kDrawbarCount>;
  template <typename Action> void forEachVoice(Action&& action) noexcept {
    for (auto& manual : voices_) for (auto& voice : manual) action(*voice);
  }
  // Manuais da nota atual (o motor avisa logo antes); volta para os dois depois de usada.
  std::uint8_t takeNoteManuals() noexcept {
    const auto manuals = nextManuals_;
    nextManuals_ = kBothManuals;
    return manuals;
  }
  void settleDrawbarsBeforeFirstNote() noexcept;
  void releaseHeldKeys() noexcept;

  std::array<Voices, kManualCount> voices_;
  // Only the render thread owns this state, including while a drawbar is loading.
  std::array<std::array<bool, 128>, kManualCount> heldKeys_{};
  std::uint8_t nextManuals_ = kBothManuals;
  // Ganho linear por drawbar (0..1), lido no áudio a cada bloco.
  std::array<std::array<std::atomic<float>, kDrawbarCount>, kManualCount> drawbarGain_{};
  // Suavização por amostra no callback; os buffers são pré-alocados.
  std::array<std::array<float, kDrawbarCount>, kManualCount> currentDrawbarGain_{};
  std::array<std::atomic<std::uint8_t>, kManualCount> manualInput_{};
  std::atomic<bool> manualInputsChanged_{false};
  float drawbarSmoothing_ = 0.0f;
  std::vector<float> voiceScratchLeft_;
  std::vector<float> voiceScratchRight_;
  std::atomic<bool> suspended_{false};
  mutable std::atomic<bool> sounding_{false};
};

} // namespace hook_keys
