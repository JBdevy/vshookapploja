#pragma once

#include "hook_keys/DspTypes.hpp"
#include "hook_keys/NativeArpeggiator.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

namespace hook_keys {

// Dez posições: 0-5, 8 e 9 são módulos de timbre (SF2); 6 é o Organ e 7 o
// Synth. Celulares usam 0-3, 6 e 7; Mac, iPad e tablet usam as dez.
inline constexpr std::size_t kModuleCount = 10;
inline constexpr std::size_t kOrganModule = 6;
inline constexpr std::size_t kSynthModule = 7;
inline constexpr bool isSampleModule(std::size_t index) noexcept {
  return index < kModuleCount && index != kOrganModule && index != kSynthModule;
}
namespace detail {
#if defined(__ANDROID__) || defined(HOOK_KEYS_TEST_MOBILE) || (defined(__APPLE__) && TARGET_OS_IOS && !TARGET_OS_MACCATALYST)
inline std::atomic<bool> tenModulePlayer{false};
#else
inline std::atomic<bool> tenModulePlayer{true};
#endif
}  // namespace detail

/// Celular (false) ou aparelho de 10 módulos (true). Chame antes de criar o motor:
/// os módulos que o aparelho não mostra não reservam memória de efeitos.
inline void setTenModulePlayer(bool enabled) noexcept {
  detail::tenModulePlayer.store(enabled, std::memory_order_relaxed);
}

inline bool playerHasModule(std::size_t index) noexcept {
  if (index >= kModuleCount) return false;
  return detail::tenModulePlayer.load(std::memory_order_relaxed) ||
         index < 4 || index == kOrganModule || index == kSynthModule;
}

// Polifonia fixa: módulos de timbre 70 notas, Synth 128 e Organ 256.
inline constexpr std::uint16_t defaultModulePolyphony(std::size_t index) noexcept {
  return index == kOrganModule ? 256 : index == kSynthModule ? 128 : 70;
}

inline constexpr std::size_t kMidiInputCount = 3;
inline constexpr std::uint8_t kKeyboardBroadcastInput = 3;
// Cada módulo tem seu próprio Arpeggiator: cada um precisa de uma entrada
// virtual só sua, senão dois módulos com Arpeggiator ligado ouviriam a mesma
// frase gerada um do outro. kArpeggiatorInput continua valendo como o slot
// do módulo 0 (compatibilidade); os demais vêm em sequência a partir dele.
inline constexpr std::uint8_t kArpeggiatorInputBase = 4;
inline constexpr std::uint8_t kArpeggiatorInput = kArpeggiatorInputBase;
// Teclados de dentro das telas do Bronze B3 (dois manuais) e do Bronze Synth: cada um tem a sua
// entrada e toca SÓ o módulo dono dela, sem passar pelo caminho do teclado geral nem do MIDI.
inline constexpr std::uint8_t kModuleScreenInputBase = kArpeggiatorInputBase + kModuleCount;
inline constexpr std::uint8_t kOrganUpperScreenInput = kModuleScreenInputBase;
inline constexpr std::uint8_t kOrganLowerScreenInput = kModuleScreenInputBase + 1;
inline constexpr std::uint8_t kSynthScreenInput = kModuleScreenInputBase + 2;
inline constexpr std::size_t kRoutableMidiInputCount = kModuleScreenInputBase + 3;
// O Swift, o Java e o TypeScript usam estes números escritos direto.
static_assert(kOrganUpperScreenInput == 14 && kOrganLowerScreenInput == 15 && kSynthScreenInput == 16);
inline constexpr std::uint8_t kAllMidiInputs = 0xff;
inline constexpr std::uint8_t kMidiNoteCount = 128;

inline constexpr std::uint8_t arpeggiatorInputForModule(std::size_t moduleIndex) noexcept {
  return static_cast<std::uint8_t>(kArpeggiatorInputBase + moduleIndex);
}

// Entrada gerada pelo Arpeggiator de um módulo (não é tecla de ninguém).
inline constexpr bool isArpeggiatorInput(std::uint8_t inputSlot) noexcept {
  return inputSlot >= kArpeggiatorInputBase && inputSlot < kModuleScreenInputBase;
}

// O módulo dono do teclado da tela, ou -1 para as outras entradas.
inline constexpr int screenInputModule(std::uint8_t inputSlot) noexcept {
  return inputSlot == kOrganUpperScreenInput || inputSlot == kOrganLowerScreenInput ? static_cast<int>(kOrganModule)
      : inputSlot == kSynthScreenInput ? static_cast<int>(kSynthModule) : -1;
}

struct MidiMessage final {
  std::uint8_t status = 0;
  std::uint8_t data1 = 0;
  std::uint8_t data2 = 0;
  std::uint8_t inputSlot = 0;
  std::uint64_t timestampNanoseconds = 0;
};

struct ModuleConfig final {
  bool enabled = true;
  bool sustainInputEnabled = true;
  bool modulationInputEnabled = true;
  // PITCH do módulo (MOD segurado): desligado, o módulo ignora a roda de pitch.
  bool pitchBendInputEnabled = true;
  // GM closed/pedal/open hi-hats (42/44/46) form one exclusive choke group.
  bool gmDrumHiHatChoke = false;
  // Bit por nota MIDI. Quando ligado, o Note Off usa a soltura rápida
  // anti-click em vez do Release geral configurado para o timbre Drum.
  std::array<std::uint32_t, 4> drumZeroReleaseNoteMasks{};
  std::uint8_t lowNote = 0;
  std::uint8_t highNote = 127;
  std::uint8_t midiInputSlot = 0;
  std::int8_t octaveShift = 0;
  // Trs: transposição do módulo em semitons (-12..+12), somada ao Oct.
  std::int8_t transposeSemitones = 0;
  // Tuner: afinação do timbre em semitons (-12..+12), sem mudar a nota tocada.
  float tuningSemitones = 0.0f;
  std::uint8_t outputChannelStart = 0;
  std::uint8_t outputChannelCount = 2;
  // Quando ativo, a soma mono integral L+R, sem compensação de ganho, vai para
  // cada canal da rota. Em 1+2, os canais 1 e 2 recebem o mesmo sinal somado.
  bool outputDualMono = false;
  std::array<std::uint8_t, 5> velocityCurve{0, 32, 64, 96, 127};
  // Posição (velocity de entrada) de cada ponto. No modo User os pontos são
  // livres; o padrão reproduz a grade antiga de quartos.
  std::array<std::uint8_t, 5> velocityCurveInputs{0, 32, 64, 96, 127};
  // Pedal Noise: ruído mecânico ao pisar/soltar o sustain (só pianos).
  bool pedalNoise = false;
  float pedalNoiseDb = -21.0f; // volume do Pedal Noise, -40..+12 dB (padrão -21)
  // Release Noise: o barulho do abafador a cada note off (só pianos), no
  // volume do amplificador do timbre para aquela nota.
  bool releaseNoise = false;
  float releaseNoiseDb = -33.0f; // volume do Release Noise, -40..+12 dB (padrão -33)
  // Felt: o feltro do martelo, uma amostra fixa do app tocada junto com cada tecla
  // (só pianos), no velocity e na altura da nota. Entra depois dos efeitos.
  // Tocar de novo a mesma tecla: 0 empilha camadas (padrão); 1 (Organ) não soa nada se o pedal de
  // sustain ainda segura a nota; 2 (Grand/Upright e Especiales) cada tecla é mono sobre ela mesma:
  // a voz anterior dessa tecla para e a nova soa.
  std::uint8_t sameKeyMode = 0;
  // Re-pedalada: pedal pisado com notas ainda caindo no release as prende de onde estão (só módulos normais).
  bool rePedaling = true;
  bool felt = false;
  float feltDb = -14.0f; // volume do Felt, -40..+12 dB (padrão -14)
  // Limite Velocity: a key struck harder than this plays no note at all.
  std::uint8_t velocityIgnoreAbove = 127;
  // Piso do Limite Velocity: a tecla tocada mais fraca que isto também não toca nota.
  std::uint8_t velocityIgnoreBelow = 0;
  // Velocity limiter: the curve output never goes above this value.
  std::uint8_t velocityCeiling = 127;
  std::uint16_t polyphony = 128;
  float gainLinear = 1.0f;
  // No Sens: toda nota soa no ganho pleno da wave, ignorando o velocity da
  // tecla. É retroativo — muda o ganho de notas já soando na hora.
  bool noVelocitySensitivity = false;
  // Amp: quanto do velocity chega ao amplificador, 0..1. 0 = toda nota no
  // mesmo volume (o antigo No Sens), 0,5 = linear (padrão), 1 = curva SF2
  // (velocity 64 a -12 dB).
  float velocityAmpDepth = 0.5f;
  // Curva do amplificador (tela do No Sens): leva o velocity que chega ao
  // módulo ao velocity que decide o volume. A grade linear não muda nada.
  std::array<std::uint8_t, 5> ampVelocityCurve{0, 32, 64, 96, 127};
  std::array<std::uint8_t, 5> ampVelocityInputs{0, 32, 64, 96, 127};
  // Mono: uma nota nova substitui a que estiver soando; soltar volta pra
  // tecla anterior ainda presa. Legato: só a primeira nota depois do
  // silêncio reinicia o envelope. O Synth (módulo 8) tem seu próprio
  // controle de voz e ignora estes dois campos.
  bool mono = false;
  bool legato = false;
  ModuleEffectsConfig effects{};
  NativeArpeggiatorConfig nativeArpeggiator{};

  [[nodiscard]] bool drumNoteUsesZeroRelease(std::uint8_t note) const noexcept {
    return (drumZeroReleaseNoteMasks[note / 32] & (std::uint32_t{1} << (note % 32))) != 0;
  }

  void normalize() noexcept {
    lowNote = std::min<std::uint8_t>(lowNote, 127);
    highNote = std::min<std::uint8_t>(highNote, 127);
    if (lowNote > highNote) std::swap(lowNote, highNote);
    if (midiInputSlot != kAllMidiInputs && midiInputSlot < kArpeggiatorInputBase) {
      midiInputSlot = std::min<std::uint8_t>(midiInputSlot, static_cast<std::uint8_t>(kMidiInputCount - 1));
    }
    octaveShift = std::clamp<std::int8_t>(octaveShift, -3, 3);
    transposeSemitones = std::clamp<std::int8_t>(transposeSemitones, -12, 12);
    tuningSemitones = std::isfinite(tuningSemitones) ? std::clamp(tuningSemitones, -12.0f, 12.0f) : 0.0f;
    outputChannelStart = std::min<std::uint8_t>(outputChannelStart, 31);
    outputChannelCount = outputChannelCount == 1 ? 1 : 2;
    for (auto& point : velocityCurve) point = std::min<std::uint8_t>(point, 127);
    normalizeVelocityInputs(velocityCurveInputs);
    velocityIgnoreAbove = std::min<std::uint8_t>(velocityIgnoreAbove, 127);
    velocityIgnoreBelow = std::min<std::uint8_t>(velocityIgnoreBelow, velocityIgnoreAbove);
    velocityCeiling = std::clamp<std::uint8_t>(velocityCeiling, 1, 127);
    polyphony = std::clamp<std::uint16_t>(polyphony, 1, 256);
    sameKeyMode = std::min<std::uint8_t>(sameKeyMode, 2);
    gainLinear = std::clamp(gainLinear, 0.0f, 2.0f);
    velocityAmpDepth = std::isfinite(velocityAmpDepth) ? std::clamp(velocityAmpDepth, 0.0f, 1.0f) : 0.5f;
    for (auto& point : ampVelocityCurve) point = std::min<std::uint8_t>(point, 127);
    normalizeVelocityInputs(ampVelocityInputs);
    effects.normalize();
  }
};

struct EngineSettings final {
  double sampleRate = 48000.0;
  std::size_t maximumBlockFrames = 512;
  float tempoBpm = 120.0f;
  // Transpose geral: soma (em semitons) por cima do Oct de cada módulo, antes
  // de chegar no sintetizador. Ao contrário do Oct por módulo, este é um só
  // valor para o motor inteiro.
  std::int8_t globalTransposeSemitones = 0;

  void normalize() noexcept {
    sampleRate = std::clamp(sampleRate, 8000.0, 384000.0);
    maximumBlockFrames = std::clamp<std::size_t>(maximumBlockFrames, 16, 8192);
    tempoBpm = std::clamp(tempoBpm, 60.0f, 300.0f);
    globalTransposeSemitones = std::clamp<std::int8_t>(globalTransposeSemitones, -60, 60);
  }
};

enum class CommandType : std::uint8_t {
  midi,
  setModuleConfig,
  setTempo,
  allNotesOff,
  setGlobalTranspose,
  setModuleEnabledMask,
};

struct EngineCommand final {
  CommandType type = CommandType::midi;
  std::uint8_t moduleIndex = 0;
  std::uint16_t moduleEnabledMask = 0;
  MidiMessage midi{};
  ModuleConfig moduleConfig{};
  float tempoBpm = 120.0f;
  std::int8_t globalTransposeSemitones = 0;

  static EngineCommand midiMessage(MidiMessage message) noexcept {
    EngineCommand command;
    command.type = CommandType::midi;
    command.midi = message;
    return command;
  }

  static EngineCommand configureModule(std::size_t index, ModuleConfig config) noexcept {
    EngineCommand command;
    command.type = CommandType::setModuleConfig;
    command.moduleIndex = static_cast<std::uint8_t>(index);
    command.moduleConfig = config;
    return command;
  }

  static EngineCommand panic() noexcept {
    EngineCommand command;
    command.type = CommandType::allNotesOff;
    return command;
  }

  static EngineCommand tempo(float bpm) noexcept {
    EngineCommand command;
    command.type = CommandType::setTempo;
    command.tempoBpm = bpm;
    return command;
  }

  static EngineCommand globalTranspose(std::int8_t semitones) noexcept {
    EngineCommand command;
    command.type = CommandType::setGlobalTranspose;
    command.globalTransposeSemitones = semitones;
    return command;
  }
};

} // namespace hook_keys
