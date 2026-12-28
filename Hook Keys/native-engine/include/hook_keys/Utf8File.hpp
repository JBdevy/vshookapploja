#pragma once

// fopen com caminho UTF-8 também no Windows: lá o fopen lê o caminho na página de código do
// sistema, e uma pasta de usuário com acento ("João") não abriria os SF2 nem a gravação.

#include <cstdio>

#if defined(_WIN32)
#include <filesystem>
#include <string>
#endif

namespace hook_keys {

inline std::FILE* openUtf8File(const char* utf8Path, const char* mode) noexcept {
  if (utf8Path == nullptr || mode == nullptr) return nullptr;
#if defined(_WIN32)
  try {
    const auto path = std::filesystem::u8path(utf8Path);
    const std::wstring flags(mode, mode + std::char_traits<char>::length(mode));
    return _wfopen(path.c_str(), flags.c_str());
  } catch (...) {
    return nullptr;
  }
#else
  return std::fopen(utf8Path, mode);
#endif
}

} // namespace hook_keys
