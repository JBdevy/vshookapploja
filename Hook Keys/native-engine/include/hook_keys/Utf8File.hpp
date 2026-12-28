#pragma once

// fopen com caminho UTF-8 também no Windows: lá o fopen lê o caminho na página de código do
// sistema, e uma pasta de usuário com acento ("João") não abriria os SF2 nem a gravação.

#include <cstdio>

namespace hook_keys {

#if defined(_WIN32)
std::FILE* openUtf8File(const char* utf8Path, const char* mode) noexcept; // Utf8File.cpp
#else
inline std::FILE* openUtf8File(const char* utf8Path, const char* mode) noexcept {
  return utf8Path == nullptr || mode == nullptr ? nullptr : std::fopen(utf8Path, mode);
}
#endif

} // namespace hook_keys
