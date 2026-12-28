#include "ui/SynthScreen.h"

#include "include/core/SkPathBuilder.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace bk {

namespace {

constexpr int kAmpAttack = 18;
constexpr int kFilterAttack = 22;
constexpr int kHold = -1;  // o Hold fica fora do patch, entre Attack e Decay

Color accent() { return swiftui::purple(); }

std::string formatted(const char* pattern, double value) {
  char buffer[48];
  std::snprintf(buffer, sizeof buffer, pattern, value);
  return buffer;
}

std::string milliseconds(double value) { return value >= 1000 ? formatted("%.1f s", value / 1000) : formatted("%.0f ms", value); }

ParamDef::Unit unitOf(const std::string& unit) {
  if (unit == "frequency") return ParamDef::Unit::frequency;
  if (unit == "hertz") return ParamDef::Unit::hertz;
  if (unit == "milliseconds") return ParamDef::Unit::milliseconds;
  if (unit == "rawCents") return ParamDef::Unit::rawCents;
  if (unit == "amplitude") return ParamDef::Unit::amplitude;
  if (unit == "semitones" || unit == "bend") return ParamDef::Unit::semitones;
  return ParamDef::Unit::percent;
}

/// Control.definition(default:): a faixa do controle já na escala da tela (s -> ms).
ParamDef definitionOf(const AppModel::SynthCatalog::Control& control, double initial) {
  return ParamDef(control.name, control.minimum * control.scale, control.maximum * control.scale, initial * control.scale, unitOf(control.unit));
}

/// BronzeSynthPresetFace: vidro escuro com o número, o nome e o LED da cor na lateral; o selecionado
/// acende com a cor cheia e o texto escuro.
void presetFace(SkCanvas& c, const SkRect& r, const std::string& name, Color tint, bool selected, float size, std::optional<int> number) {
  const bool tight = size < 12;
  const SkRRect shape = rounded(r, theme::buttonCornerRadius);
  if (selected) shadow(c, shape, opacity(tint, 0.5f), 8);
  c.save();
  c.clipRRect(shape, true);
  if (selected) {
    fillGradient(c, SkRRect::MakeRect(r), {r.centerX(), r.top()}, {r.centerX(), r.bottom()}, {{tint, 0}, {opacity(tint, 0.72f), 1}});
    fillGradient(c, SkRRect::MakeRect(r), {r.centerX(), r.top()}, {r.centerX(), r.centerY()}, {{white(0.25f), 0}, {clear(), 1}});
  } else {
    fill(c, r, hex(0x10131a));
    fillGradient(c, SkRRect::MakeRect(r), {r.left(), r.top()}, {r.right(), r.bottom()}, {{opacity(tint, 0.16f), 0}, {white(0.02f), 1}});
  }
  // Capsule().frame(width: 3).padding(.vertical, 8).padding(.leading, 5)
  const float inset = tight ? 5 : 8;
  const SkRect led = SkRect::MakeXYWH(r.left() + (tight ? 3 : 5), r.top() + inset, 3, std::max(0.0f, r.height() - 2 * inset));
  const SkRRect capsule = SkRRect::MakeRectXY(led, 1.5f, 1.5f);
  if (!selected) shadow(c, capsule, tint, 4);
  fill(c, capsule, selected ? white(0.85f) : tint);
  c.restore();
  stroke(c, shape, selected ? tint : opacity(tint, 0.28f), 1);
  // HStack(spacing: 8) { número 11; nome 13 } .padding(.leading, 13).padding(.trailing, 6)
  float x = r.left() + (tight ? 9 : 13);
  if (number) {
    const std::string digits = formatted("%02.0f", *number);
    const float numberSize = tight ? 9 : 11;
    TextStyle style;
    style.size = numberSize;
    style.align = Align::leading;
    style.color = selected ? black(0.65f) : opacity(tint, 0.9f);
    const float width = textWidth(digits, numberSize);
    text(c, digits, SkRect::MakeXYWH(x, r.top(), width + 1, r.height()), style);
    x += width + (tight ? 6 : 8);
  }
  TextStyle label;
  label.size = tight ? 10 : 13;
  label.align = Align::leading;
  label.minScale = 0.6f;
  label.color = selected ? black() : white(0.88f);
  text(c, name, SkRect::MakeLTRB(x, r.top(), r.right() - 6, r.bottom()), label);
}

}  // namespace

SynthScreen::SynthScreen(AppModel& model, juce::Component& parent, std::function<void()> redraw, Host host)
    : model_(model), redraw_(redraw), host_(std::move(host)), field_(parent, std::move(redraw)) {
  field_.onEscape = [this] { closePresetEditor(); };
}

void SynthScreen::open() {
  oscillator_ = 0;
  closePresetEditor();
}

bool SynthScreen::escape() {
  if (!editing_) return false;
  closePresetEditor();
  return true;
}

void SynthScreen::render(SkCanvas& c, Ui& ui, SkSize size) {
  if (editing_) {
    presetEditor(c, ui, size);
    return;
  }
  // BronzeNativeModal(scrollable: false): VStack(spacing: 6) { título | Voltar; conteúdo } .padding(12)
  const SkRect full = SkRect::MakeWH(size.width(), size.height());
  fill(c, full, theme::surface());
  ui.block(full);
  const SkRect area = inset(full, 12);
  const float headerHeight = std::max(36.0f, lineHeight(20));
  TextStyle title;
  title.size = 20;
  title.color = theme::bronzeLight();
  title.align = Align::leading;
  text(c, "Bronze Synth", SkRect::MakeLTRB(area.left(), area.top(), area.right() - 100, area.top() + headerHeight), title);
  DeckStyle grey;
  grey.palette = Palette::grey;
  deckButton(c, ui, "synth.back", SkRect::MakeXYWH(area.right() - 90, area.top() + (headerHeight - 36) / 2, 90, 36), "Voltar", grey, [this] {
    if (host_.close) host_.close();
  });
  editor(c, ui, SkRect::MakeLTRB(area.left(), area.top() + headerHeight + 6, area.right(), area.bottom()));
}

void SynthScreen::editor(SkCanvas& c, Ui& ui, const SkRect& r) {
  const auto& catalog = model_.synthCatalog();
  const bool compact = r.height() < 400;
  const float gap = compact ? 4 : 8;
  const float height = compact ? 32 : 44;
  const int columns = r.width() < 540 ? 4 : 8;
  float y = r.top();
  // LazyVGrid dos presets (spacing 4): tocar abre o preset, segurar edita o nome e a cor.
  {
    const int count = static_cast<int>(catalog.presets.size());
    const int rows = (count + columns - 1) / columns;
    const float width = (r.width() - 4 * static_cast<float>(columns - 1)) / static_cast<float>(columns);
    const int active = model_.activeSynthPreset();
    for (int index = 0; index < count; ++index) {
      const SkRect cell = SkRect::MakeXYWH(r.left() + static_cast<float>(index % columns) * (width + 4),
                                           y + static_cast<float>(index / columns) * (height + 4), width, height);
      presetFace(c, cell, model_.synthPresetName(index), hex(model_.synthColor(model_.synthPresetColor(index))), active == index,
                 compact ? 11 : 14, index + 1);
      ui.tap("synth.preset." + std::to_string(index), cell, [this, index] { model_.recallSynthPreset(index); },
             [this, index] { openPresetEditor(index); });
    }
    y += static_cast<float>(rows) * height + static_cast<float>(std::max(0, rows - 1)) * 4 + gap;
  }
  const float keyboard = std::min(130.0f, std::max(96.0f, r.height() * 0.17f));
  const float boardBottom = r.bottom() - keyboard - gap - height - gap;
  const SkRect board = SkRect::MakeLTRB(r.left(), y, r.right(), std::max(y + 1, boardBottom));
  if (oscillator_ >= 0 && oscillator_ < static_cast<int>(catalog.sections.size())) {
    // A aba do OSC aberto e as seções fixas (Filter, Amplifier Env, Filter Env, Modulation, Output).
    const int boardColumns = board.width() >= 640 || board.width() > board.height() ? 3 : 2;
    std::vector<int> cards{oscillator_};
    for (int index = 3; index < static_cast<int>(catalog.sections.size()); ++index) cards.push_back(index);
    const int rows = (static_cast<int>(cards.size()) + boardColumns - 1) / boardColumns;
    const float cardHeight = std::max(1.0f, (board.height() - static_cast<float>(rows - 1) * gap) / static_cast<float>(rows));
    const float cardWidth = (board.width() - gap * static_cast<float>(boardColumns - 1)) / static_cast<float>(boardColumns);
    for (std::size_t i = 0; i < cards.size(); ++i) {
      const int column = static_cast<int>(i) % boardColumns, row = static_cast<int>(i) / boardColumns;
      section(c, ui, SkRect::MakeXYWH(board.left() + static_cast<float>(column) * (cardWidth + gap), board.top() + static_cast<float>(row) * (cardHeight + gap),
                                      cardWidth, cardHeight),
              cards[i], i == 0);
    }
  } else {
    TextStyle missing;
    missing.size = 12;
    text(c, "Controles indispon\xC3\xADveis", board, missing);
  }
  // HStack { ON/OFF do OSC aberto (135); Spacer; Reset Preset (135) }
  const float actionsTop = board.bottom() + gap;
  if (oscillator_ >= 0 && oscillator_ < 3) {
    const auto synth = model_.synth();
    const bool on = !synth.oscillatorsOff[static_cast<std::size_t>(oscillator_)];
    configActionButton(c, ui, "synth.power", SkRect::MakeXYWH(r.left(), actionsTop, 135, height), on ? "ON" : "OFF",
                       [this, on] {
                         auto next = model_.synth();
                         next.oscillatorsOff[static_cast<std::size_t>(oscillator_)] = on;
                         model_.setSynth(next);
                       },
                       on ? ConfigAction::on : ConfigAction::off);
  }
  DeckStyle reset;
  reset.palette = Palette::grey;
  reset.size = compact ? 12 : 15;
  deckButton(c, ui, "synth.reset", SkRect::MakeXYWH(r.right() - 135, actionsTop, 135, height), "Reset Preset", reset, [this] {
    const int index = model_.activeSynthPreset();
    AlertOverlay alert;
    alert.title = "Restaurar o preset \xE2\x80\x9C" + model_.synthPresetName(index) + "\xE2\x80\x9D?";
    alert.message = "O som, o nome e a cor deste preset voltar\xC3\xA3o aos valores de f\xC3\xA1" "brica.";
    alert.buttons.push_back({"Cancelar", AlertButton::Role::cancel, {}});
    alert.buttons.push_back({"Restaurar", AlertButton::Role::destructive, [this, index] { model_.resetSynthPreset(index); }});
    if (host_.openAlert) host_.openAlert(alert);
  });
  // Teclado do Synth: cinco oitavas (C1 a C6), toca como o teclado da tela.
  const SkRect keys = SkRect::MakeLTRB(r.left(), r.bottom() - keyboard, r.right(), r.bottom());
  if (host_.keyboard) host_.keyboard(c, ui, keys, 36, 96);
  stroke(c, rounded(keys, 6), opacity(hex(0xc04dff), 0.45f), 1);
}

void SynthScreen::section(SkCanvas& c, Ui& ui, const SkRect& r, int index, bool oscillator) {
  const auto& catalog = model_.synthCatalog();
  const auto& data = catalog.sections[static_cast<std::size_t>(index)];
  const auto synth = model_.synth();
  const bool compact = r.height() < 168;
  const float spacing = compact ? 3 : 6;
  const SkRRect shape = rounded(r, 8);
  fill(c, shape, hex(0x2B3142, 0.76f));
  stroke(c, rounded(r.makeInset(0.5f, 0.5f), 7.5f), opacity(accent(), 0.45f), 1);
  const SkRect inner = inset(r, compact ? 3 : 7);
  float y = inner.top();
  if (oscillator) {
    // As três abas OSC (roxa a aberta).
    const float tabHeight = compact ? 23 : 32;
    const float width = (inner.width() - 6) / 3;
    for (int tab = 0; tab < 3 && tab < static_cast<int>(catalog.sections.size()); ++tab) {
      const auto& group = catalog.sections[static_cast<std::size_t>(tab)];
      DeckStyle style;
      style.palette = tab == oscillator_ ? Palette::purple : Palette::grey;
      style.selected = tab == oscillator_;
      style.size = compact ? 10 : 14;
      deckButton(c, ui, "synth.page." + std::to_string(tab), SkRect::MakeXYWH(inner.left() + static_cast<float>(tab) * (width + 3), y, width, tabHeight),
                 group.tab.empty() ? group.name : group.tab, style, [this, tab] { oscillator_ = tab; });
    }
    y += tabHeight + spacing;
  } else {
    const float size = compact ? 10 : 15;
    TextStyle name;
    name.size = size;
    name.align = Align::leading;
    text(c, data.name, SkRect::MakeXYWH(inner.left(), y, inner.width(), lineHeight(size)), name);
    y += lineHeight(size) + spacing;
  }
  if (!data.indices.empty() && (data.indices.front() == kAmpAttack || data.indices.front() == kFilterAttack)) {
    const float graph = std::min(84.0f, r.height() * 0.19f);
    envelopeGraph(c, SkRect::MakeXYWH(inner.left(), y, inner.width(), graph), data.indices.front());
    y += graph + spacing;
  }
  for (int control : data.indices) {
    const auto& definition = catalog.controls[static_cast<std::size_t>(control)];
    if (definition.choices.empty()) continue;
    // Uma fileira de botões por escolha (Wave, Mode, LFO wave, Voice mode).
    const float rowHeight = compact ? 22 : 32;
    const float count = static_cast<float>(definition.choices.size());
    const float width = (inner.width() - 4 * (count - 1)) / count;
    const int current = static_cast<int>(synth.patch[static_cast<std::size_t>(control)]);
    for (std::size_t choice = 0; choice < definition.choices.size(); ++choice) {
      DeckStyle style;
      style.palette = Palette::grey;
      style.selected = current == static_cast<int>(choice);
      style.size = compact ? 10 : 14;
      deckButton(c, ui, "synth.choice." + std::to_string(control) + "." + std::to_string(choice),
                 SkRect::MakeXYWH(inner.left() + static_cast<float>(choice) * (width + 4), y, width, rowHeight), definition.choices[choice], style,
                 [this, control, choice] { setControl(control, static_cast<double>(choice)); });
    }
    y += rowHeight + spacing;
  }
  parameterGrid(c, ui, SkRect::MakeLTRB(inner.left(), y, inner.right(), std::max(y + 1, inner.bottom())), index);
}

void SynthScreen::parameterGrid(SkCanvas& c, Ui& ui, const SkRect& r, int sectionIndex) {
  const auto& catalog = model_.synthCatalog();
  std::vector<int> parameters;
  for (int control : catalog.sections[static_cast<std::size_t>(sectionIndex)].indices)
    if (catalog.controls[static_cast<std::size_t>(control)].choices.empty()) parameters.push_back(control);
  // O Hold fica guardado fora do patch, entre o Attack e o Decay.
  if (auto decay = std::find(parameters.begin(), parameters.end(), kAmpAttack + 1); decay != parameters.end()) parameters.insert(decay, kHold);
  if (parameters.empty()) return;
  const int count = static_cast<int>(parameters.size());
  const int columns = std::max(1, r.width() < 450 && r.height() > r.width() * 0.7f ? std::min(3, count) : count);
  const int rows = std::max(1, (count + columns - 1) / columns);
  const float gap = 4;
  const float height = std::max(1.0f, (r.height() - static_cast<float>(rows - 1) * gap) / static_cast<float>(rows));
  const float width = (r.width() - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns);
  for (int i = 0; i < count; ++i) {
    const SkRect cell = SkRect::MakeXYWH(r.left() + static_cast<float>(i % columns) * (width + gap), r.top() + static_cast<float>(i / columns) * (height + gap),
                                         width, height);
    const int control = parameters[static_cast<std::size_t>(i)];
    if (control == kHold) envelopeControl(c, ui, cell, 1);
    else if (control >= kAmpAttack && control <= kAmpAttack + 3) envelopeControl(c, ui, cell, std::array<int, 4>{0, 2, 3, 4}[static_cast<std::size_t>(control - kAmpAttack)]);
    else parameter(c, ui, cell, control);
  }
}

void SynthScreen::parameter(SkCanvas& c, Ui& ui, const SkRect& r, int index) {
  const auto& catalog = model_.synthCatalog();
  const auto& control = catalog.controls[static_cast<std::size_t>(index)];
  const auto synth = model_.synth();
  const auto& factory = catalog.presets.front().values;
  const ParamDef definition = definitionOf(control, static_cast<std::size_t>(index) < factory.size() ? factory[static_cast<std::size_t>(index)] : 0);
  const double value = synth.patch[static_cast<std::size_t>(index)] * control.scale;
  ParameterCard card;
  card.id = "synth.control." + std::to_string(index);
  card.learn = "catsynth:" + std::to_string(index);
  card.title = control.name;
  card.text = definition.text(value);
  card.value = std::clamp(definition.normalized(value), 0.0, 1.0);
  card.tint = accent();
  card.definition = definition;
  card.expanded = true;
  const double scale = control.scale;
  card.change = [this, index, definition, scale](double n) { setControl(index, definition.value(n) / scale); };
  if (index == 30) {
    // Glide Auto: só desliza quando a nota nova entra em legato.
    card.topAction = "Auto";
    card.topSelected = synth.glideAuto;
    card.action = [this] {
      auto next = model_.synth();
      next.glideAuto = !next.glideAuto;
      model_.setSynth(next);
    };
  }
  parameterCard(c, ui, r, card, focus_, host_.openKnob);
}

void SynthScreen::envelopeControl(SkCanvas& c, Ui& ui, const SkRect& r, int parameter) {
  // BronzeEnvelopeControl(index: 7): o Amp Env do patch como o envelope do módulo (0 Attack, 1 Hold,
  // 2 Decay, 3 Sustain, 4 Release).
  static const char* names[5] = {"Attack", "Hold", "Decay", "Sustain", "Release"};
  const auto synth = model_.synth();
  const std::array<double, 5> envelope{synth.patch[18] * 1000, synth.holdMs, synth.patch[19] * 1000,
                                       std::max(-60.0, 20 * std::log10(std::max(synth.patch[20], 0.001))), synth.patch[21] * 1000};
  const bool sustain = parameter == 3;
  const double maximum = parameter <= 1 ? 15000 : 25000;
  const double raw = envelope[static_cast<std::size_t>(parameter)];
  ParameterCard card;
  card.id = std::string("synth.env.") + names[parameter];
  card.title = names[parameter];
  card.tint = accent();
  card.expanded = true;
  card.value = sustain ? std::clamp((raw + 60) / 60, 0.0, 1.0) : std::clamp(raw / maximum, 0.0, 1.0);
  card.text = sustain ? (raw <= -60 ? "\xE2\x88\x92\xE2\x88\x9E dB" : formatted("%.1f dB", raw)) : milliseconds(raw);
  card.definition = sustain ? ParamDef(names[parameter], -60, 0, 0, ParamDef::Unit::decibels)
                            : ParamDef(names[parameter], 0, maximum, 0, ParamDef::Unit::milliseconds);
  card.change = [this, parameter, sustain, maximum, envelope](double n) {
    auto next = envelope;
    const double clamped = std::clamp(n, 0.0, 1.0);
    next[static_cast<std::size_t>(parameter)] = sustain ? -60 + clamped * 60 : clamped * maximum;
    model_.setSynthEnvelope(next[0], next[1], next[2], next[3], next[4]);
  };
  parameterCard(c, ui, r, card, focus_, host_.openKnob);
}

void SynthScreen::envelopeGraph(SkCanvas& c, const SkRect& r, int i) {
  // A curva do envelope (Amp com o Hold), em segundos, na largura do quadro.
  const auto synth = model_.synth();
  const auto& v = synth.patch;
  const auto at = [&](int k) { return v[static_cast<std::size_t>(k)]; };
  const double hold = i == kAmpAttack ? synth.holdMs / 1000 : 0;
  const double duration = std::max(0.001, at(i) + hold + at(i + 1) + at(i + 3) + 0.3);
  const double sx = r.width() / duration;
  const std::array<std::pair<double, double>, 6> points{{{0, 0},
                                                          {at(i), 1},
                                                          {at(i) + hold, 1},
                                                          {at(i) + hold + at(i + 1), at(i + 2)},
                                                          {duration - at(i + 3), at(i + 2)},
                                                          {duration, 0}}};
  SkPathBuilder path;
  for (std::size_t j = 0; j < points.size(); ++j) {
    const SkPoint point{r.left() + static_cast<float>(points[j].first * sx),
                        r.top() + static_cast<float>((1 - points[j].second) * (r.height() - 2) + 1)};
    if (j == 0) path.moveTo(point); else path.lineTo(point);
  }
  stroke(c, path.detach(), accent(), 2);
}

void SynthScreen::setControl(int control, double value) {
  const auto& catalog = model_.synthCatalog();
  if (control < 0 || control >= static_cast<int>(catalog.controls.size())) return;
  auto next = model_.synth();
  next.patch[static_cast<std::size_t>(control)] = catalog.controls[static_cast<std::size_t>(control)].quantize(value);
  model_.setSynth(next);
}

// MARK: editor do preset

void SynthScreen::openPresetEditor(int index) {
  editing_ = index;
  editingColor_ = model_.synthPresetColor(index);
  field_.show(model_.synthPresetName(index), "Nome do preset");
  if (redraw_) redraw_();
}

void SynthScreen::closePresetEditor() {
  if (!editing_) return;
  editing_.reset();
  field_.hide();
  if (redraw_) redraw_();
}

void SynthScreen::presetEditor(SkCanvas& c, Ui& ui, SkSize size) {
  // BronzeNativeSynthPresetEditor: BronzeEditDialog(height: 368) com o nome, a prévia e as 8 cores.
  const int index = *editing_;
  const auto frame = editDialog(c, ui, size, "Bronze Synth \xC2\xB7 Preset " + std::to_string(index + 1), 368);
  const SkRect& content = frame.content;
  // HStack(alignment: .bottom, spacing: 12) { VStack(spacing: 5) { legenda 13; campo }; prévia (até 165 x 42) }
  const float faceWidth = std::min(165.0f, (content.width() - 12) / 2);
  const float rowHeight = lineHeight(13) + 5 + TextField::height();
  const float left = content.width() - 12 - faceWidth;
  TextStyle label;
  label.size = 13;
  label.align = Align::leading;
  text(c, "Nome do preset", SkRect::MakeXYWH(content.left(), content.top(), left, lineHeight(13)), label);
  field_.draw(c, SkRect::MakeXYWH(content.left(), content.top() + lineHeight(13) + 5, left, TextField::height()));
  const std::string typed = juce::String(field_.text()).toStdString();
  const std::string preview = typed.empty() ? model_.synthPresetName(index) : typed;
  presetFace(c, SkRect::MakeXYWH(content.right() - faceWidth, content.top() + rowHeight - 42, faceWidth, 42), preview,
             hex(model_.synthColor(editingColor_)), false, 14, std::nullopt);
  float y = content.top() + rowHeight + 13;
  // HStack { "Cor do preset" 13; Spacer; nome da cor 12 (secundário) }
  const float line = std::max(lineHeight(13), lineHeight(12));
  text(c, "Cor do preset", SkRect::MakeXYWH(content.left(), y, content.width() / 2, line), label);
  TextStyle colorName;
  colorName.size = 12;
  colorName.align = Align::trailing;
  colorName.color = Color{235.0f / 255, 235.0f / 255, 245.0f / 255, 0.6f};
  text(c, model_.synthColorName(editingColor_), SkRect::MakeXYWH(content.centerX(), y, content.width() / 2, line), colorName);
  y += line + 13;
  // LazyVGrid(.adaptive(minimum: 43, maximum: 90), spacing: 6): amostras de 42 de altura.
  const int columns = std::max(1, static_cast<int>(std::floor((content.width() + 6) / (43 + 6))));
  const float width = std::min(90.0f, (content.width() - 6 * static_cast<float>(columns - 1)) / static_cast<float>(columns));
  const int colors = static_cast<int>(model_.synthCatalog().colors.size());
  for (int i = 0; i < colors; ++i) {
    const SkRect swatch = SkRect::MakeXYWH(content.left() + static_cast<float>(i % columns) * (width + 6), y + static_cast<float>(i / columns) * (42 + 6), width, 42);
    fill(c, rounded(swatch, 7), hex(model_.synthColor(i)));
    if (i == editingColor_) {
      stroke(c, rounded(swatch.makeInset(1, 1), 6), white(), 2);
      drawIcon(c, Icon::checkmark, {swatch.centerX(), swatch.centerY()}, 16, black());
    }
    ui.tap("synth.color." + std::to_string(i), swatch, [this, i] { editingColor_ = i; });
  }
  // HStack(spacing: 8) { Cancelar; OK }
  const SkRect& actions = frame.actions;
  const float half = (actions.width() - 8) / 2;
  configActionButton(c, ui, "synth.preset.cancel", SkRect::MakeXYWH(actions.left(), actions.top(), half, actions.height()), "Cancelar",
                     [this] { closePresetEditor(); });
  DeckStyle green;
  green.palette = Palette::green;
  deckButton(c, ui, "synth.preset.save", SkRect::MakeXYWH(actions.left() + half + 8, actions.top(), half, actions.height()), "OK", green,
             [this, index] {
               const std::string name = field_.text();
               const int color = editingColor_;
               closePresetEditor();
               model_.renameSynthPreset(index, name, color);
             },
             {}, model_.persistenceAvailable() && !model_.isApplyingSnapshot());
}

}  // namespace bk
