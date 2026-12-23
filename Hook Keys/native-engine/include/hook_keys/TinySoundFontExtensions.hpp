#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include "hook_keys/DspTypes.hpp"

struct HookKeysGlideVoice {
  unsigned playIndex = 0;
  float startSemitones = 0;
  std::uint32_t remaining = 0;
  std::uint32_t total = 0;
};
// Uma nota SF2 acende uma regiao por camada e por canal do timbre. Um piano
// grande multi-amostrado passa de oito regioes por tecla, e a 256 vozes o
// banco enchia com menos de quarenta notas soando. Dali em diante ou a nota
// nova nao saia, ou uma voz viva era sacrificada para abrir espaco - e o
// resultado soava como pouca polifonia, com o nivel caindo de repente.
inline constexpr std::size_t kHookKeysMaximumVoices = 1024;

struct HookKeysGlideState {
  std::array<HookKeysGlideVoice, kHookKeysMaximumVoices> voices{};
  // Last Note On, the Portamento source; -1 until a note is played.
  int lastNote = -1;
};

struct tsf;
#include <memory>
namespace hook_keys { class ProgressiveSamples; }
tsf* hook_keys_tsf_open_partial(const char* path, bool warmAttacks, bool streamPads = false) noexcept;
std::shared_ptr<hook_keys::ProgressiveSamples> hook_keys_tsf_promote(tsf* synth);
bool hook_keys_tsf_note_on_with_auto_glide(tsf* synth, HookKeysGlideState& state,
    int channel, std::uint8_t note, float velocity, float milliseconds,
    const hook_keys::CutoffConfig* cutoff = nullptr, std::uint8_t filterVelocity = 127,
    hook_keys::GlideBehavior behavior = {}) noexcept;
void hook_keys_tsf_set_cutoff(tsf* synth, const hook_keys::CutoffConfig& config) noexcept;
// Avança o envelope do Cutoff de cada voz ativa por `frames` amostras e
// reaplica o(s) estágio(s) do filtro com a frequência já modulada. Chamado
// pelo módulo uma vez por bloco de renderização (fora do laço interno do
// TinySoundFont): o envelope não precisa de resolução de amostra a amostra.
void hook_keys_tsf_advance_filter_envelope(
    tsf* synth, const hook_keys::CutoffConfig& config, std::size_t frames, float sampleRate) noexcept;
// Ataque mínimo da próxima nota (0 desliga). Usado pelo Mono ao trocar de nota.
void hook_keys_tsf_set_min_attack(tsf* synth, float seconds) noexcept;
// Tira a nota com uma descida reta de `seconds`, ignorando o pedal. O Mono usa
// para a nota antiga cruzar com a nova em vez de sumir em 10 ms.
void hook_keys_tsf_fade_note(tsf* synth, HookKeysGlideState& state,
    int channel, std::uint8_t note, float seconds) noexcept;
// Deixa no máximo `previous` batidas dessa tecla soando; as mais antigas saem com o fim rápido.
void hook_keys_tsf_keep_key_strikes(tsf* synth, HookKeysGlideState& state,
    int channel, std::uint8_t note, std::size_t previous) noexcept;
void hook_keys_tsf_steal_note(tsf* synth, HookKeysGlideState& state,
    int channel, std::uint8_t note) noexcept;
// Encerra na hora as vozes que ja estao em release. Para um timbre que esta
// mudo e por isso nao e renderizado (drawbar fechado do Organ): sem render a
// voz nao anda, nunca terminaria e voltaria a soar quando o drawbar abrisse.
void hook_keys_tsf_kill_released_voices(tsf* synth, HookKeysGlideState& state) noexcept;
// Bronze Drummer: encerra (fade de 10 ms) só a nota mais antiga ainda soando no canal,
// para abrir espaço sem cortar as batidas recentes da mesma tecla.
bool hook_keys_tsf_steal_oldest(tsf* synth, HookKeysGlideState& state, int channel) noexcept;
// Bronze Drummer (peça mono): todas as vozes do canal descem em reta por `seconds`.
void hook_keys_tsf_fade_channel(tsf* synth, HookKeysGlideState& state, int channel, float seconds) noexcept;
// Bronze Drummer: número que o próximo Note On vai receber (identifica a batida).
unsigned int hook_keys_tsf_next_play_index(const tsf* synth) noexcept;
// Bronze Drummer: solta (Release) só as vozes de uma batida; as outras da mesma tecla seguem.
void hook_keys_tsf_release_play_index(tsf* synth, int channel, unsigned int playIndex) noexcept;
// Legato mono: reafina a(s) voz(es) já soando de oldNote para newNote sem
// reiniciar o envelope nem a posição da amostra, só o pitch desliza (ou
// pula na hora, sem milliseconds). Retorna false se não havia voz ativa
// para oldNote — quem chamou cai pro Note On normal (retrigger completo).
bool hook_keys_tsf_legato_retune(tsf* synth, HookKeysGlideState& state,
    int channel, std::uint8_t oldNote, std::uint8_t newNote, float milliseconds,
    const hook_keys::CutoffConfig* cutoff, std::uint8_t filterVelocity,
    hook_keys::GlideBehavior behavior) noexcept;
void hook_keys_tsf_render_glide(tsf* synth, HookKeysGlideState& state,
    float* output, int frames, bool enabled) noexcept;

// Overrides stay on each playback instance; shared SF2 regions are immutable.
// Must only be called from the audio thread.
// sustain: nível em que a nota segura depois do Decay, de 0 a 1.
extern "C" void hook_keys_tsf_set_volume_envelope(
    tsf* synth, float attackSeconds, float holdSeconds,
    float decaySeconds, float releaseSeconds, float sustain) noexcept;
// Volta a usar exatamente a envoltoria gravada dentro do SF2 para as proximas
// notas. As vozes que ja estao soando terminam sem uma troca abrupta.
extern "C" void hook_keys_tsf_use_embedded_volume_envelope(tsf* synth) noexcept;

// Bytes ocupados pelo banco de amostras imutavel deste SoundFont. Instancias
// criadas por tsf_copy compartilham o mesmo banco e relatam o mesmo valor,
// entao um cache que retem instancias conta cada banco uma vez so.
extern "C" std::size_t hook_keys_tsf_sample_bytes(const tsf* synth) noexcept;
