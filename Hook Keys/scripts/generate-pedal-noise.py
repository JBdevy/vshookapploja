#!/usr/bin/env python3
"""Gera native-engine/include/hook_keys/PedalNoiseData.hpp a partir dos WAVs de
native-engine/assets/pedal (PCM 16-bit, mono ou estéreo)."""
import os, struct, wave

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# release-noise.wav: Release Noise, tocado a cada note off (pianos).
SOURCES = [("kPedalPress", "pedal-press.wav"), ("kPedalRelease", "pedal-release.wav"),
           ("kReleaseNoise", "release-noise.wav")]

def read(path):
    with wave.open(path) as w:
        assert w.getsampwidth() == 2, path + ": use PCM 16-bit"
        channels, rate, frames = w.getnchannels(), w.getframerate(), w.getnframes()
        values = struct.unpack("<%dh" % (frames * channels), w.readframes(frames))
    if channels == 1:
        values = [v for v in values for _ in (0, 1)]
    return rate, values

lines = ["// Gerado por scripts/generate-pedal-noise.py. Não edite à mão.",
         "// Ruído do pedal de sustain e Release Noise: PCM 16-bit estéreo intercalado (L, R).",
         "#pragma once", "", "#include <cstdint>", "", "namespace hook_keys::pedal_noise_data {", ""]
for name, file in SOURCES:
    rate, values = read(os.path.join(ROOT, "native-engine", "assets", "pedal", file))
    lines.append("inline constexpr unsigned %sRate = %d;" % (name, rate))
    lines.append("inline constexpr std::int16_t %s[] = {" % name)
    for start in range(0, len(values), 24):
        lines.append("  " + ",".join(str(v) for v in values[start:start + 24]) + ",")
    lines.append("};")
    lines.append("")
lines.append("} // namespace hook_keys::pedal_noise_data")
out = os.path.join(ROOT, "native-engine", "include", "hook_keys", "PedalNoiseData.hpp")
with open(out, "w") as f:
    f.write("\n".join(lines) + "\n")
print(out, os.path.getsize(out))
