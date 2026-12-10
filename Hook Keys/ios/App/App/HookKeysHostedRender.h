// Ponte de tempo real entre o Audio Unit e o motor hospedado.
// Todas as funções são seguras para a thread de render: não alocam nem travam.
#pragma once

#include <cstdint>

namespace hook_keys_hosted {

// `context` é HookKeysNativeEngine.hostedRenderContext: vale enquanto o motor existir.
void render(void *context, float *left, float *right, std::uint32_t frames) noexcept;
void midi(void *context, std::uint8_t status, std::uint8_t data1, std::uint8_t data2) noexcept;
// Tempo informado pela DAW; aplicado no motor e na interface pela thread principal.
void hostTempo(void *context, double bpm) noexcept;
// Para todas as notas (transporte parado, reset da DAW).
void allNotesOff(void *context) noexcept;

} // namespace hook_keys_hosted
