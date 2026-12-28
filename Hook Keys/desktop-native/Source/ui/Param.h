#pragma once

// BronzeProcessorParameter do Mac: faixa, valor inicial e unidade de um parâmetro; converte
// para 0..1 (escala logarítmica em Hz e ms), anda um passo (+/-) e escreve o valor na tela.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace bk {

struct ParamDef {
  enum class Unit { decibels, ratio, milliseconds, hertz, frequency, percent, cents, rawCents, amplitude, octaves, semitones };
  std::string name;
  double minimum = 0, maximum = 1, initial = 0;
  Unit unit = Unit::percent;

  ParamDef() = default;
  ParamDef(std::string n, double lo, double hi, double start, Unit u)
      : name(std::move(n)), minimum(lo), maximum(hi), initial(start), unit(u) {}

  bool logarithmic() const { return minimum > 0 && (unit == Unit::hertz || unit == Unit::frequency || unit == Unit::milliseconds); }

  double normalized(double value) const {
    if (logarithmic()) return std::log(value / minimum) / std::log(maximum / minimum);
    return (value - minimum) / (maximum - minimum);
  }

  double value(double normalizedValue) const {
    if (!std::isfinite(normalizedValue)) return initial;
    const double n = std::clamp(normalizedValue, 0.0, 1.0);
    if (logarithmic()) return minimum * std::pow(maximum / minimum, n);
    return minimum + n * (maximum - minimum);
  }

  double stepped(double current, int direction) const {
    const double sign = direction < 0 ? -1.0 : 1.0;
    double increment = 0.1;
    switch (unit) {
      case Unit::milliseconds:
      case Unit::frequency: increment = (sign > 0 ? current >= 1000 : current > 1000) ? 100 : 10; break;
      case Unit::percent:
      case Unit::cents:
      case Unit::hertz:
      case Unit::amplitude: increment = 0.01; break;
      case Unit::semitones: increment = maximum <= 2 ? 0.01 : 1; break;
      case Unit::rawCents: increment = 1; break;
      case Unit::decibels:
      case Unit::ratio:
      case Unit::octaves: increment = 0.1; break;
    }
    return std::clamp(std::round((current + increment * sign) * 100) / 100, minimum, maximum);
  }

  std::string text(double v) const {
    char buffer[48];
    switch (unit) {
      case Unit::decibels: std::snprintf(buffer, sizeof buffer, "%.1f dB", v); break;
      case Unit::ratio: std::snprintf(buffer, sizeof buffer, "%.1f:1", v); break;
      case Unit::semitones: std::snprintf(buffer, sizeof buffer, "%g st", v); break;
      case Unit::octaves: std::snprintf(buffer, sizeof buffer, "%.1f oct", v); break;
      case Unit::milliseconds:
        if (v >= 1000) std::snprintf(buffer, sizeof buffer, "%.1f s", v / 1000);
        else std::snprintf(buffer, sizeof buffer, "%.0f ms", v);
        break;
      case Unit::hertz: std::snprintf(buffer, sizeof buffer, "%.2f Hz", v); break;
      case Unit::frequency:
        if (v >= 1000) std::snprintf(buffer, sizeof buffer, "%.1f kHz", v / 1000);
        else std::snprintf(buffer, sizeof buffer, "%.0f Hz", v);
        break;
      case Unit::percent: std::snprintf(buffer, sizeof buffer, "%.0f%%", v * 100); break;
      case Unit::cents: std::snprintf(buffer, sizeof buffer, "%.1f cents", v * 100); break;
      case Unit::rawCents: std::snprintf(buffer, sizeof buffer, "%.0f cents", v); break;
      case Unit::amplitude:
        if (v <= 0) return "\xE2\x88\x92\xE2\x88\x9E dB";
        std::snprintf(buffer, sizeof buffer, "%.1f dB", 20 * std::log10(v));
        break;
    }
    return buffer;
  }
};

// BronzeProcessorKind: compressor, chorus, vibes, wah, phaser, amp (a ordem do Codable).
inline const char* const kProcessorKeys[] = {"compressor", "chorus", "vibes", "wah", "phaser", "amp"};
/// Os nomes (rawValue) que vão nos alvos do MIDI Learn: "fx:<módulo>:Chorus:<parâmetro>".
inline const char* const kProcessorNames[] = {"Compressor", "Chorus", "Vibes", "Wah", "Phaser", "Amp"};

inline std::vector<ParamDef> processorParameters(int kind) {
  using U = ParamDef::Unit;
  switch (kind) {
    case 0: return {{"Threshold", -60, 0, -18, U::decibels}, {"Ratio", 1, 20, 4, U::ratio}, {"Attack", 1, 250, 10, U::milliseconds},
                    {"Release", 5, 3000, 160, U::milliseconds}, {"Gain", -24, 24, 0, U::decibels}, {"Mix", 0, 1, 1, U::percent}};
    case 1: return {{"Rate", 0.05, 8, 0.6, U::hertz}, {"Depth", 0, 1, 0.5, U::percent}, {"Mix", 0, 1, 0.35, U::percent}};
    case 2: return {{"Rate", 0.05, 8, 1, U::hertz}, {"Amount", 0, 1, 0.25, U::cents}, {"Vinyl", -36, 0, -24, U::decibels}};
    case 3: return {{"Rate", 0.05, 8, 1.5, U::hertz}, {"Depth", 0, 1, 0.7, U::percent}, {"Reso", 0, 1, 0.6, U::percent},
                    {"Env", 0, 1, 0, U::percent}, {"Mix", 0, 1, 1, U::percent}};
    case 4: return {{"Rate", 0.05, 8, 0.4, U::hertz}, {"Depth", 0, 1, 0.7, U::percent}, {"Feedback", 0, 0.9, 0.5, U::percent},
                    {"Mix", 0, 1, 0.5, U::percent}};
    default: return {{"Drive", 0, 1, 0.35, U::percent}, {"Tone", 0, 1, 0.5, U::percent}, {"Level", -24, 12, 0, U::decibels},
                     {"Mix", 0, 1, 1, U::percent}};
  }
}

/// BronzePulseParameter: Gate, Depth, Attack, Release, Swing.
struct PulseParameter { const char* key; ParamDef definition; };
inline const PulseParameter kPulseParameters[] = {
    {"gate", {"Gate", 0.05, 1, 0.5, ParamDef::Unit::percent}},
    {"depth", {"Depth", 0, 1, 1, ParamDef::Unit::percent}},
    {"attack", {"Attack", 0.1, 100, 3, ParamDef::Unit::milliseconds}},
    {"release", {"Release", 0.1, 100, 3, ParamDef::Unit::milliseconds}},
    {"swing", {"Swing", 0, 0.75, 0, ParamDef::Unit::percent}},
};

/// BronzeToneParameter (o filtro do módulo): Cutoff, Gain, Attack, Decay, Sustain, Release, Depth.
inline ParamDef toneParameter(int index) {
  using U = ParamDef::Unit;
  switch (index) {
    case 0: return {"Cutoff", 20, 20000, 20000, U::frequency};
    case 1: return {"Gain", -36, 12, 0, U::decibels};
    case 2: return {"Attack", 0, 15000, 5, U::milliseconds};
    case 3: return {"Decay", 0, 25000, 200, U::milliseconds};
    case 4: return {"Sustain", 0, 1, 1, U::percent};
    case 5: return {"Release", 0, 25000, 200, U::milliseconds};
    default: return {"Depth", 0, 8, 4, U::octaves};
  }
}
/// BronzeReverb.lowCutDefinition: Low Cut do sinal do reverb (20 Hz = desligado).
inline const ParamDef kReverbLowCut{"Low Cut", 20, 1000, 20, ParamDef::Unit::frequency};

}  // namespace bk
