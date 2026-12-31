#pragma once

// Peças comuns das telas do Settings do módulo (ModuleEditor*.cpp): leitura do JSON da sessão,
// o fundo dos efeitos (BronzeEffectSurface) e as abas (BronzeConfigTabStyle).

#include "ui/Gfx.h"
#include "ui/SkiaView.h"
#include "ui/Widgets.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace bk::editor {

inline double number(const juce::var& object, const char* key, double fallback) {
  const auto value = object.getProperty(key, juce::var());
  if (value.isVoid() || value.isUndefined()) return fallback;
  const double result = static_cast<double>(value);
  return std::isfinite(result) ? result : fallback;
}

inline bool flag(const juce::var& object, const char* key, bool fallback) {
  const auto value = object.getProperty(key, juce::var());
  return value.isVoid() || value.isUndefined() ? fallback : static_cast<bool>(value);
}

inline std::vector<double> numbers(const juce::var& object, const char* key) {
  std::vector<double> out;
  if (auto* items = object.getProperty(key, juce::var()).getArray())
    for (const auto& item : *items) out.push_back(static_cast<double>(item));
  return out;
}

inline juce::var arrayOf(const std::vector<double>& values) {
  juce::Array<juce::var> items;
  for (double value : values) items.add(value);
  return juce::var(items);
}

inline std::string format(const char* pattern, double value) {
  char buffer[48];
  std::snprintf(buffer, sizeof buffer, pattern, value);
  return buffer;
}

inline double clamp01(double value) { return std::clamp(std::isfinite(value) ? value : 0.0, 0.0, 1.0); }

/// BronzeEffectSurface: degradê da cor do efeito, a faixa acesa em cima e a borda fina. Devolve o miolo.
inline SkRect effectSurface(SkCanvas& c, const SkRect& r, Color accent, std::uint32_t fillColor) {
  const SkRRect shape = rounded(r, 18);
  c.save();
  c.clipRRect(shape, true);
  fillVertical(c, SkRRect::MakeRect(r), {hex(fillColor, 0.5f), hex(0x0a0c11)});
  const SkRect bar = SkRect::MakeLTRB(r.left() + 60, r.top() + 5, r.right() - 60, r.top() + 8);
  shadow(c, capsule(bar), accent, 6);
  fill(c, capsule(bar), accent);
  c.restore();
  stroke(c, shape, white(0.07f), 1);
  return pad(r, 14, 10, 10, 10);
}

/// BronzeConfigTabStyle: a cor da aba.
inline Color tabColor(Palette palette) {
  switch (palette) {
    case Palette::cyan: return hex(0x2fb8e6);
    case Palette::yellow: return hex(0xd8a33a);
    case Palette::purple: return hex(0x9a6bf0);
    case Palette::green: return hex(0x3fd07a);
    case Palette::pink: return hex(0xef5da8);
    case Palette::red: return hex(0xff5f45);
    case Palette::blue: return hex(0x2f7ce6);
    default: return hex(0xcd8836);
  }
}

/// Uma aba do BronzeConfigTabStyle (só o desenho; quem chama registra o toque).
inline void configTab(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& cell, const std::string& label, Palette palette, bool selected, float textSize = 10) {
  const Color color = tabColor(palette);
  const float glow = ui.pressed(id) ? 0.12f : 0;
  const SkRRect shape = rounded(cell, theme::buttonCornerRadius);
  if (selected) fillVertical(c, shape, {brightness(opacity(color, 0.85f), glow), brightness(color, glow)});
  else fillVertical(c, shape, {brightness(opacity(color, 0.32f), glow), brightness(hex(0x0c090e), glow)});
  stroke(c, shape, selected ? white() : opacity(color, 0.7f), selected ? 2.0f : 1.0f);
  TextStyle style;
  style.size = textSize;
  style.minScale = 0.65f;
  text(c, label, inset(cell, 3, 0), style);
}

}  // namespace bk::editor
