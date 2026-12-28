// Só no Windows. Fica fora do cabeçalho para o <windows.h> não entrar em quem o inclui.
#include "hook_keys/Utf8File.hpp"

#if defined(_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <io.h>
#include <string>

namespace hook_keys {
namespace {

std::wstring wide(const char* text) {
  const auto size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, nullptr, 0);
  if (size <= 0) return {};
  std::wstring result(static_cast<std::size_t>(size), L'\0');
  MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, result.data(), size);
  result.resize(static_cast<std::size_t>(size) - 1);
  return result;
}

} // namespace

std::FILE* openUtf8File(const char* utf8Path, const char* mode) noexcept {
  if (utf8Path == nullptr || mode == nullptr) return nullptr;
  try {
    const auto path = wide(utf8Path);
    if (path.empty()) return nullptr;
    if (std::strcmp(mode, "rb") != 0) return _wfopen(path.c_str(), wide(mode).c_str());
    // O timbre em uso fica aberto para o streaming. Sem FILE_SHARE_DELETE o Windows recusa
    // apagar ou substituir esse arquivo; com ele funciona como no Mac.
    const auto handle = CreateFileW(path.c_str(), GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return nullptr;
    const auto descriptor = _open_osfhandle(reinterpret_cast<std::intptr_t>(handle), _O_RDONLY | _O_BINARY);
    if (descriptor == -1) {
      CloseHandle(handle);
      return nullptr;
    }
    auto* file = _fdopen(descriptor, "rb");
    if (file == nullptr) _close(descriptor);
    return file;
  } catch (...) {
    return nullptr;
  }
}

} // namespace hook_keys

#endif
