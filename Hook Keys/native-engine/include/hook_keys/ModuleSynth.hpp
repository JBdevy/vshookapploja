#pragma once

#include "hook_keys/DspTypes.hpp"

#include <cstddef>
#include <cstdint>

namespace hook_keys {

class EqSpectrum;
struct ModuleConfig;

class ModuleSynth {
public:
  virtual ~ModuleSynth() = default;

  // Called at the beginning of the real-time callback, before MIDI commands
  // are dispatched. Implementations may only perform bounded, lock-free work.
  virtual void beginBlock() noexcept {}
  // Audio thread. false = sampler ainda sem banco SF2 no ar (o resto dos synths não depende de SF2).
  virtual bool hasActiveSoundFont() const noexcept { return true; }
  // Bronze Drummer: o RTA do EQ de um canal do kit lê dentro do synth. Áudio só.
  virtual void setSpectrumTap(EqSpectrum* /*spectrum*/, int /*channel*/) noexcept {}

  // Vocoder: o sintetizador extra do módulo recebe as notas, o pedal e as rodas no lugar do SF2.
  virtual bool receivesNotes() const noexcept { return false; }
  // Vocoder em cima do SF2: o som que sai do módulo é o dele, não o do SF2 puro.
  virtual bool replacesSound() const noexcept { return false; }
  // Áudio, uma vez por bloco: a configuração atual do módulo (mono, Tuner, Cutoff, Amp).
  virtual void followModuleConfig(const ModuleConfig& /*config*/) noexcept {}

  virtual void noteOn(std::uint8_t note, std::uint8_t velocity) noexcept = 0;
  // Raw key velocity drives the filter independently of the amplitude curve.
  virtual void noteOnWithFilterVelocity(std::uint8_t note, std::uint8_t velocity,
      std::uint8_t /*filterVelocity*/) noexcept { noteOn(note, velocity); }
  virtual void setCutoffConfig(CutoffConfig) noexcept {}
  // No Sens: toda nota soa no ganho pleno da wave, ignorando o velocity da
  // tecla. Precisa ser retroativo, afetando as vozes ja soando na hora.
  virtual void setNoVelocitySensitivity(bool) noexcept {}
  // Quanto do velocity chega ao amplificador com o No Sens desligado (0..1).
  virtual void setVelocityDepth(float) noexcept {}
  // Curva do amplificador: velocity recebido -> velocity do volume.
  virtual void setAmpVelocityCurve(const std::array<std::uint8_t, 5>&, const std::array<std::uint8_t, 5>&) noexcept {}
  // Mono: uma nota nova substitui a que estiver soando; soltar essa nota
  // volta pra tecla anterior ainda pressionada, se houver. Legato: só a
  // primeira nota depois do silêncio reinicia o envelope — as demais so
  // deslizam o pitch da voz já soando. O Synth (AnalogSynthModule) já tem seu
  // próprio controle de voz e ignora isto.
  virtual void setVoiceMode(bool /*mono*/, bool /*legato*/) noexcept {}
  // Tuner: desafina o timbre inteiro, em semitons (-12..+12), notas soando inclusive.
  virtual void setTuning(float /*semitones*/) noexcept {}
  // Control thread; the next Note On uses it.
  virtual void setGlideBehavior(GlideBehavior) noexcept {}
  virtual void noteOff(std::uint8_t note) noexcept = 0;
  // Voice stealing must release the selected note even while sustain is down.
  // The default keeps simple/test synths source-compatible.
  virtual void stealNote(std::uint8_t note) noexcept { noteOff(note); }
  // Mesma tecla de novo (polifonia de 4 por tecla): antes da nova batida, deixa soando no máximo
  // `previous` batidas anteriores dessa tecla e tira as mais antigas numa descida de 300 ms, pedal
  // pisado ou não. O padrão (synths sem controle de batidas) tira todas as vozes dessa tecla.
  virtual void keepNoteStrikes(std::uint8_t note, std::size_t /*previous*/) noexcept { stealNote(note); }
  // A tecla desta nota foi pressionada de novo enquanto o pedal de sustain ainda
  // segurava a nota: nada novo soa, mas a nota volta a ser "tecla pressionada".
  virtual void reholdNote(std::uint8_t /*note*/) noexcept {}
  // Manuais do Organ em que esta nota está soando sem ter sido solta (tecla ou pedal). É a própria voz
  // que responde: vale mesmo depois de trocar de preset. O padrão não sabe dizer.
  virtual std::uint8_t soundingManuals(std::uint8_t /*note*/) const noexcept { return 0; }
  // O pedal de sustain foi pisado: as notas ainda caindo no release ficam presas de onde estão, no volume
  // em que estão, sem tocar de novo. O padrão não faz nada (Organ, Synth e synths de teste).
  virtual void catchReleasingNotes() noexcept {}
  // Órgão de dois manuais (Bronze B3): quais manuais escutam esta entrada MIDI (bit 0 = Upper,
  // bit 1 = Lower; 0 = nenhum). Os outros módulos não têm manuais e devolvem kNoManuals: aí vale
  // a entrada do próprio módulo.
  static constexpr std::uint8_t kNoManuals = 0xff;
  virtual std::uint8_t manualsForInput(std::uint8_t /*inputSlot*/, std::uint8_t /*moduleInputSlot*/) const noexcept {
    return kNoManuals;
  }
  // Os manuais da próxima Note On, Note Off, roubo ou retomada (o motor avisa logo antes, no áudio).
  virtual void setNextNoteManuals(std::uint8_t /*manuals*/) noexcept {}
  virtual void controlChange(std::uint8_t controller, std::uint8_t value) noexcept = 0;
  virtual void pitchBend(std::uint16_t value) noexcept = 0;
  virtual void allNotesOff() noexcept = 0;
  virtual bool suspended() const noexcept { return false; }
  virtual bool hasActiveVoices() const noexcept { return false; }
  // O banco interno de vozes esta perto de encher. Uma unica nota SF2 acende
  // varias regioes, entao o motor precisa perguntar em vez de estimar: e esse
  // aviso que faz uma nota presa so pelo pedal ceder lugar, e so quando
  // realmente falta espaco.
  virtual bool isVoicePoolNearlyFull() const noexcept { return false; }
  // Implementações reais que garantem silêncio sem vozes podem evitar todo o
  // DSP do módulo enquanto estiverem ociosas. O padrão conservador mantém
  // sintetizadores de teste/customizados renderizando.
  virtual bool canSkipRenderingWhenIdle() const noexcept { return false; }

  // Called only from the real-time audio thread. Implementations add their
  // signal to the supplied stereo buffers and must not allocate or lock.
  virtual void renderAdd(float* left, float* right, std::size_t frames, float gainLinear) noexcept = 0;
};

} // namespace hook_keys
