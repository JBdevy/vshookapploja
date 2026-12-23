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
// Os nove drawbars compartilham uma única instância entre os presets.
class OrganModule final : public ModuleSynth {
public:
  static constexpr std::size_t kDrawbarCount = 9;
  static constexpr std::uint8_t kDrawbarMax = 8;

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
  // 0 (fechada) a 8 (toda puxada) — o mesmo valor que o drawbar mostra.
  void setDrawbarPosition(std::size_t drawbarIndex, std::uint8_t position) noexcept;
  void setModulationMode(std::uint8_t mode, float rateHz, float intensity = 1.0f) noexcept;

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
  void settleDrawbarsBeforeFirstNote() noexcept;

  std::array<std::unique_ptr<TinySoundFontModule>, kDrawbarCount> voices_;
  // Only the render thread owns this state, including while a drawbar is loading.
  std::array<bool, 128> heldKeys_{};
  // Ganho linear por drawbar (0..1), lido no áudio a cada bloco.
  std::array<std::atomic<float>, kDrawbarCount> drawbarGain_{};
  // Suavização por amostra no callback; os buffers são pré-alocados.
  std::array<float, kDrawbarCount> currentDrawbarGain_{};
  float drawbarSmoothing_ = 0.0f;
  std::vector<float> voiceScratchLeft_;
  std::vector<float> voiceScratchRight_;
  std::atomic<bool> suspended_{false};
  mutable std::atomic<bool> sounding_{false};
};

} // namespace hook_keys
