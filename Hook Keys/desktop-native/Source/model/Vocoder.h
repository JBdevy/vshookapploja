#pragma once

// BronzeVocoder do Mac: os ajustes do Vocoder de um módulo, guardados em module["vocoder"] com as
// mesmas chaves do Swift (vão no preset, nos favoritos e no backup).

#include "ui/Param.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace bk {

struct Vocoder {
  /// A ordem é a do MIDI Learn salvo ("vocoder:<módulo>:<parâmetro>"): um knob novo entra no fim.
  enum Parameter { voice, gate, formant, attack, release, consonants, mix, ensemble, parameterCount };
  static constexpr std::array<const char*, parameterCount> keys{"voice", "gate", "formant", "attack", "release", "consonants", "mix", "ensemble"};
  static constexpr const char* displayName = "Vocoder";
  static constexpr std::uint32_t color = 0xd62f2f;
  static constexpr double gateOff = -80;
  static constexpr int synthCarrier = 2, libraryCarrier = 3, classicCarrier = 4, carrierCount = 14;

  /// Timbre pronto: a onda e os knobs que fazem o som dele.
  struct Timbre {
    const char* name;
    int carrier, bands;
    double formant, attack, release, consonants, ensemble;
  };
  static const std::array<Timbre, 12>& timbres() {
    static const std::array<Timbre, 12> all{{
        {"Cl\xC3\xA1ssico", 4, 32, 0, 4, 28, 0.5, 0.6},
        {"Coral", 5, 32, 0, 12, 70, 0.3, 0.9},
        {"Cordas", 6, 32, 0, 8, 90, 0.35, 1},
        {"Eletro", 7, 16, 0, 2, 22, 0.6, 0.15},
        {"Talk Box", 8, 32, 0, 2, 18, 0.4, 0},
        {"Rob\xC3\xB4", 9, 16, 0, 1, 12, 0.5, 0},
        {"Grave", 10, 32, -4, 4, 35, 0.5, 0.4},
        {"Cristal", 11, 32, 3, 4, 60, 0.6, 0.7},
        {"Sussurro", 12, 32, 0, 3, 30, 0.8, 0.5},
        {"Vintage", 13, 16, 0, 6, 40, 0.5, 0.5},
        {"Saw", 0, 32, 0, 4, 28, 0.5, 0},
        {"Pulse", 1, 32, 0, 4, 28, 0.5, 0},
    }};
    return all;
  }

  static const ParamDef& definition(int parameter) {
    using U = ParamDef::Unit;
    static const std::array<ParamDef, parameterCount> all{{
        {"Voz", -24, 24, 0, U::decibels},
        {"Gate", gateOff, 0, -52, U::decibels},
        {"Formant", -12, 12, 0, U::semitones},
        {"Attack", 1, 100, 4, U::milliseconds},
        {"Release", 5, 1000, 28, U::milliseconds},
        {"Consoantes", 0, 1, 0.5, U::percent},
        {"Mix", 0, 1, 1, U::percent},
        {"Ensemble", 0, 1, 0.6, U::percent},
    }};
    return all[static_cast<std::size_t>(std::clamp(parameter, 0, parameterCount - 1))];
  }
  static std::string text(int parameter, double value) {
    if (parameter == gate && value <= gateOff) return "OFF";
    if (parameter == formant) {
      char buffer[24];
      std::snprintf(buffer, sizeof buffer, "%+.1f st", value);
      return buffer;
    }
    return definition(parameter).text(value);
  }

  int bands = 32, carrier = classicCarrier;
  int synthPreset = 0;  // só para mostrar o nome; o som vai guardado em `synth`
  juce::var synth;
  std::array<double, parameterCount> values{};
  bool isolate = false;

  Vocoder() {
    for (int i = 0; i < parameterCount; ++i) values[static_cast<std::size_t>(i)] = definition(i).initial;
  }

  /// BronzeVocoder(from:): o que faltar ou não servir fica no valor inicial.
  explicit Vocoder(const juce::var& saved) : Vocoder() {
    const auto number = [&saved](const char* key, double fallback) {
      const auto value = saved.getProperty(key, juce::var());
      return (value.isInt() || value.isInt64() || value.isDouble()) && std::isfinite(static_cast<double>(value)) ? static_cast<double>(value) : fallback;
    };
    bands = number("bands", 32) <= 16 ? 16 : 32;
    const double wave = number("carrier", classicCarrier);
    carrier = wave >= 0 && wave < carrierCount ? static_cast<int>(wave) : classicCarrier;
    synthPreset = static_cast<int>(std::clamp(number("synthPreset", 0), 0.0, 1000.0));
    if (saved.getProperty("synth", juce::var()).isObject()) synth = saved.getProperty("synth", juce::var()).clone();
    if (carrier == synthCarrier && !synth.isObject()) carrier = classicCarrier;
    isolate = static_cast<bool>(saved.getProperty("isolate", false));
    for (int i = 0; i < parameterCount; ++i) set(i, number(keys[static_cast<std::size_t>(i)], definition(i).initial));
  }

  double operator[](int parameter) const { return values[static_cast<std::size_t>(parameter)]; }
  void set(int parameter, double value) {
    const auto& range = definition(parameter);
    values[static_cast<std::size_t>(parameter)] = std::clamp(value, range.minimum, range.maximum);
  }
  /// Voz, Gate, Mix e Isolador ficam como estão.
  void apply(const Timbre& timbre) {
    carrier = timbre.carrier;
    bands = timbre.bands;
    set(formant, timbre.formant);
    set(attack, timbre.attack);
    set(release, timbre.release);
    set(consonants, timbre.consonants);
    set(ensemble, timbre.ensemble);
  }

  juce::var toVar() const {
    auto* object = new juce::DynamicObject();
    object->setProperty("bands", bands);
    object->setProperty("carrier", carrier);
    object->setProperty("synthPreset", synthPreset);
    if (synth.isObject()) object->setProperty("synth", synth.clone());
    for (int i = 0; i < parameterCount; ++i) object->setProperty(keys[static_cast<std::size_t>(i)], values[static_cast<std::size_t>(i)]);
    object->setProperty("isolate", isolate);
    return juce::var(object);
  }
};

}  // namespace bk
