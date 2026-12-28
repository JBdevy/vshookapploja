// Página Vocoder do Settings do módulo (BronzeNativeVocoderEditor do Mac): a voz e as bandas em cima, a
// fileira do som (timbres, Bronze Synth, Biblioteca, Bandas e Isolador) e os oito knobs embaixo.

#include "ui/ModuleEditor.h"
#include "ui/EditorKit.h"
#include "ui/LibraryScreen.h"

#include "include/core/SkColor.h"

#include <algorithm>
#include <cmath>

namespace bk {

using namespace editor;

namespace {

Color parameterColor(int parameter) {
  switch (parameter) {
    case Vocoder::voice: return swiftui::green();
    case Vocoder::gate: return swiftui::yellow();
    case Vocoder::formant: return swiftui::pink();
    case Vocoder::attack: return swiftui::cyan();
    case Vocoder::release: return swiftui::orange();
    case Vocoder::consonants: return swiftui::purple();
    case Vocoder::mix: return swiftui::red();
    default: return swiftui::blue();
  }
}

/// BronzeVocoderDisplay: a voz que entra no lado e as barras das bandas (grave à esquerda), de -48 a 0 dB.
void display(SkCanvas& c, const SkRect& r, const AppModel::VocoderLevels& levels, int count) {
  fill(c, rounded(r, 12), hex(0x0c0a0d));
  const SkRect inner = inset(r, 8);
  miniMeter(c, SkRect::MakeLTRB(inner.left(), inner.top(), inner.left() + 14, inner.bottom() - 10), levels.voice, levels.voice);
  fill(c, capsule(SkRect::MakeXYWH(inner.left() + 3.5f, inner.bottom() - 7, 7, 7)), levels.open ? swiftui::green() : white(0.18f));
  const SkRect bars = SkRect::MakeLTRB(inner.left() + 22, inner.top(), inner.right(), inner.bottom());
  const float gap = count > 16 ? 2 : 4;
  const float width = std::max(1.0f, (bars.width() - static_cast<float>(count - 1) * gap) / static_cast<float>(count));
  for (int i = 0; i < count; ++i) {
    const double level = levels.bands[static_cast<std::size_t>(i)];
    const float height = level > 0 ? static_cast<float>(clamp01(1 + 20 * std::log10(level) / 48)) : 0;
    const SkRect track = SkRect::MakeXYWH(bars.left() + static_cast<float>(i) * (width + gap), bars.top(), width, bars.height());
    fill(c, rounded(track, 2), white(0.05f));
    if (height <= 0) continue;
    const float hue = 0.98f - 0.36f * static_cast<float>(i) / static_cast<float>(std::max(1, count - 1));
    const SkScalar hsv[3] = {hue * 360, 0.75f, 1};
    fill(c, rounded(SkRect::MakeLTRB(track.left(), track.bottom() - track.height() * height, track.right(), track.bottom()), 2),
         SkColor4f::FromColor(SkHSVToColor(hsv)));
  }
}

}  // namespace

void ModuleEditor::vocoderPage(SkCanvas& c, Ui& ui, const SkRect& r) {
  const auto vocoder = model_.vocoder(module_);
  const SkRect inner = effectSurface(c, r, swiftui::red(), 0x3a1616);
  // VStack(spacing: 10) { medidores; fileira de 44; knobs (40% da página, no mínimo 84) }
  const float knobs = std::max(84.0f, r.height() * 0.4f);
  const SkRect cards = SkRect::MakeLTRB(inner.left(), inner.bottom() - knobs, inner.right(), inner.bottom());
  const SkRect row = SkRect::MakeXYWH(inner.left(), cards.top() - 10 - 44, inner.width(), 44);
  const SkRect meters = SkRect::MakeLTRB(inner.left(), inner.top(), inner.right(), row.top() - 10);
  display(c, meters, model_.vocoderLevels(), vocoder.bands);
  ui.markLive(meters);
  if (model_.voiceInputDenied()) {
    fill(c, rounded(meters, 12), black(0.75f));
    TextStyle style;
    style.size = 16;
    const float height = lineHeight(16) + 8 + 36, top = meters.centerY() - height / 2;
    text(c, "O Vocoder precisa do microfone", SkRect::MakeXYWH(meters.left(), top, meters.width(), lineHeight(16)), style);
    DeckStyle green;
    green.palette = Palette::green;
    deckButton(c, ui, "editor.vocoder.permission", SkRect::MakeXYWH(meters.centerX() - 85, top + lineHeight(16) + 8, 170, 36), "Abrir Ajustes", green,
               [] { AppModel::openMicrophoneSettings(); });
  }

  auto choice = [&](const std::string& id, const SkRect& cell, const std::string& title, bool on, std::function<void()> tap) {
    DeckStyle style;
    style.palette = on ? Palette::green : Palette::grey;
    style.selected = on;
    style.size = 13;
    deckButton(c, ui, id, cell, title, style, std::move(tap));
  };
  auto highlight = [&](const SkRect& cell, bool on) { if (on) stroke(c, rounded(cell, 6), swiftui::green(), 1.5f); };
  // Três fontes de som que dividem a sobra; Bandas, 16, 32 e Isolador têm largura fixa (HStack spacing 8).
  const float bandsLabel = textWidth("Bandas", 12) + 1;
  const float source = (row.width() - 8 * 6 - bandsLabel - 54 * 2 - 130) / 3;
  float x = row.left();
  auto next = [&](float width) {
    const SkRect cell = SkRect::MakeXYWH(x, row.top(), width, row.height());
    x += width + 8;
    return cell;
  };

  const auto& timbres = Vocoder::timbres();
  std::vector<std::string> names;
  int timbre = -1;
  for (std::size_t i = 0; i < timbres.size(); ++i) {
    names.emplace_back(timbres[i].name);
    if (timbres[i].carrier == vocoder.carrier) timbre = static_cast<int>(i);
  }
  SkRect cell = next(source);
  stableMenu(c, ui, "editor.vocoder.timbre", cell, timbre >= 0 ? names[static_cast<std::size_t>(timbre)] : "Timbres", names, timbre,
             [this](int index) { model_.editVocoder(module_, [index](Vocoder& v) { v.apply(Vocoder::timbres()[static_cast<std::size_t>(index)]); }); },
             host_.openMenu);
  highlight(cell, timbre >= 0);

  const bool synth = vocoder.carrier == Vocoder::synthCarrier;
  std::vector<std::string> presets;
  for (std::size_t i = 0; i < model_.synthCatalog().presets.size(); ++i) presets.push_back(model_.synthPresetName(static_cast<int>(i)));
  cell = next(source);
  stableMenu(c, ui, "editor.vocoder.synth", cell, synth ? "Synth: " + model_.synthPresetName(vocoder.synthPreset) : "Bronze Synth", presets,
             synth ? vocoder.synthPreset : -1, [this](int index) { model_.setVocoderSynth(module_, index); }, host_.openMenu);
  highlight(cell, synth);

  const auto* font = model_.moduleFont(module_);
  const bool library = vocoder.carrier == Vocoder::libraryCarrier;
  choice("editor.vocoder.library", next(source), font != nullptr ? font->name : "Biblioteca", font != nullptr && library, [this, library, loaded = font != nullptr] {
    if (!loaded || library) showVocoderLibrary();
    else model_.editVocoder(module_, [](Vocoder& v) { v.carrier = Vocoder::libraryCarrier; });
  });

  TextStyle label;
  label.size = 12;
  label.color = white(0.6f);
  text(c, "Bandas", next(bandsLabel), label);
  for (int bands : {16, 32})
    choice("editor.vocoder.bands." + std::to_string(bands), next(54), std::to_string(bands), vocoder.bands == bands,
           [this, bands] { model_.editVocoder(module_, [bands](Vocoder& v) { v.bands = bands; }); });
  choice("editor.vocoder.isolate", next(130), vocoder.isolate ? "Isolador ON" : "Isolador OFF", vocoder.isolate,
         [this] { model_.editVocoder(module_, [](Vocoder& v) { v.isolate = !v.isolate; }); });

  const float width = (cards.width() - 6 * static_cast<float>(Vocoder::parameterCount - 1)) / static_cast<float>(Vocoder::parameterCount);
  for (int i = 0; i < Vocoder::parameterCount; ++i) {
    const auto& definition = Vocoder::definition(i);
    Card card;
    card.id = std::string("editor.vocoder.") + Vocoder::keys[static_cast<std::size_t>(i)];
    card.learn = "vocoder:" + std::to_string(module_) + ":" + std::to_string(i);
    card.title = definition.name;
    card.text = Vocoder::text(i, vocoder[i]);
    card.value = clamp01(definition.normalized(vocoder[i]));
    card.tint = parameterColor(i);
    card.definition = definition;
    card.origin = definition.minimum < 0 && definition.maximum > 0 ? clamp01(definition.normalized(0)) : 0;
    card.change = [this, i](double n) {
      model_.editVocoder(module_, [i, n](Vocoder& v) { v.set(i, Vocoder::definition(i).value(n)); });
    };
    parameterCard(c, ui, SkRect::MakeXYWH(cards.left() + static_cast<float>(i) * (width + 6), cards.top(), width, cards.height()), card);
  }
}

bool ModuleEditor::previewOpen() const {
  return page_ == Page::vocoderLibrary && host_.vocoderLibrary != nullptr && host_.vocoderLibrary->previewOpen();
}

void ModuleEditor::showVocoderLibrary() {
  page_ = Page::vocoderLibrary;
  if (host_.vocoderLibrary) host_.vocoderLibrary->openVocoder(module_);
}

}  // namespace bk
