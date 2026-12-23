#pragma once

#include "hook_keys/TrackPlayer.hpp"

#include <memory>
#include <string>

// Abre uma música (mp3, m4a, wav, flac...) e entrega estéreo float na taxa do motor.
// No Windows usa o Media Foundation, no macOS o AudioToolbox; nos outros sistemas só lê WAV (usado nos testes).
std::unique_ptr<hook_keys::TrackDecoder> openDesktopTrack(const std::string& utf8Path, double renderRate);
