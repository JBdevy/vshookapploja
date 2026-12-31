#include "platform/PickedFiles.h"
#include "ui/PadsScreen.h"

#include "ui/Widgets.h"

#include "include/core/SkPathBuilder.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace bk {

namespace {

// BronzePadsLook: Pads 1 em âmbar, Pads 2 em violeta; Filter, canetinha e FX.
Color bankTint(int bank) { return hex(bank == 0 ? 0xffb45c : 0xb18cff); }
Color filterTint() { return hex(0xffb02e); }
Color editTint() { return hex(0xffd60a); }
Color fxTint() { return hex(0x5ee8c0); }
// BronzePresetPalette: os efeitos usam as 8 primeiras cores.
constexpr std::array<std::uint32_t, 8> kFXColors{0xff453a, 0xff850a, 0xffd60a, 0xb9ed21, 0x30e66b, 0x18e0c1, 0x24d4ff, 0x4b8dff};
Color fxColor(int color) { return hex(kFXColors[static_cast<std::size_t>(std::clamp(color, 0, 7))]); }

const std::array<const char*, 12> kNoteNames{"C", "C\xE2\x99\xAF", "D", "E\xE2\x99\xAD", "E", "F",
                                             "F\xE2\x99\xAF", "G", "A\xE2\x99\xAD", "A", "B\xE2\x99\xAD", "B"};
const std::array<const char*, 12> kRelatives{"Am", "B\xE2\x99\xAD" "m", "Bm", "Cm", "C\xE2\x99\xAF" "m", "Dm",
                                             "E\xE2\x99\xAD" "m", "Em", "Fm", "F\xE2\x99\xAF" "m", "Gm", "A\xE2\x99\xAD" "m"};

/// BronzePlayerLayout.performanceButtonFontSize: no Mac as letras dos pads e efeitos crescem 6 pontos.
float performanceSize(float size) { return size + 6; }

/// BronzeSectionTitle: LED na cor da seção e o nome em caixa alta espaçada. Devolve a largura.
float sectionTitle(SkCanvas& c, float left, float centerY, const std::string& title, Color tint, float size) {
  const SkRect dot = SkRect::MakeXYWH(left, centerY - 3, 6, 6);
  shadow(c, capsule(dot), tint, 4);
  fill(c, capsule(dot), tint);
  TextStyle style;
  style.size = size;
  style.tracking = 1.6f;
  style.color = white(0.65f);
  style.align = Align::leading;
  const std::string upper = juce::String(title).toUpperCase().toStdString();
  const float width = textWidth(upper, size, 1.6f);
  text(c, upper, SkRect::MakeXYWH(left + 12, centerY - lineHeight(size) / 2, width + 2, lineHeight(size)), style);
  return 12 + width;
}

/// BronzeEditBadge: "✎ EDIT" amarelo em cápsula, centrado em `centerX` a partir de `top`.
void editBadge(SkCanvas& c, float centerX, float top) {
  const float textW = textWidth("EDIT", 8);
  const float width = 6 + 8 + 3 + textW + 6;
  const float height = std::max(lineHeight(8), 9.0f) + 3;
  const SkRect r = SkRect::MakeXYWH(centerX - width / 2, top, width, height);
  shadow(c, capsule(r), opacity(editTint(), 0.6f), 4);
  fill(c, capsule(r), editTint());
  const Color ink = hex(0x2a1800);
  drawIcon(c, Icon::pencil, {r.left() + 6 + 4, r.centerY()}, 7, ink);
  TextStyle style;
  style.size = 8;
  style.color = ink;
  style.align = Align::leading;
  text(c, "EDIT", SkRect::MakeXYWH(r.left() + 6 + 8 + 3, r.top(), textW + 2, r.height()), style);
}

/// .saturation(1.3).brightness(0.06) do SwiftUI numa cor.
Color vivid(Color color) { return brightness(saturation(color, 1.3f), 0.06f); }

}  // namespace

PadsScreen::PadsScreen(AppModel& model, juce::Component& parent, Host host)
    : model_(model), host_(std::move(host)), field_(parent, [this] { if (host_.redraw) host_.redraw(); }) {
  auto filter = [this](bool low) {
    auto focus = std::make_shared<KnobFocus>();
    focus->label = low ? "Low Cut" : "High Cut";
    focus->tint = filterTint();
    focus->step = 0.01;
    focus->read = [this, low] { return model_.padFilter(low); };
    focus->write = [this, low](double value) { model_.setPadFilter(low, value); };
    focus->format = [](double value) { return AppModel::padFilterText(value); };
    return focus;
  };
  lowFocus_ = filter(true);
  highFocus_ = filter(false);
}

void PadsScreen::hidden() {
  model_.setPadsPageVisible(false);
  editMode_ = false;
  ledStart_.reset();
}

bool PadsScreen::escape() {
  if (editing_) { closeEditor(); return true; }
  if (showFilter_) { showFilter_ = false; return true; }
  return false;
}

void PadsScreen::toggleEditMode() {
  model_.endEffectTouches();
  editMode_ = !editMode_;
}

// MARK: página

void PadsScreen::render(SkCanvas& c, Ui& ui, const SkRect& area) {
  model_.setPadsPageVisible(true);
  // VStack(spacing: 8) { pads (max(168, 32%)); efeitos (o resto) }
  const float padsHeight = std::max(168.0f, area.height() * 0.32f);
  padsSection(c, ui, SkRect::MakeLTRB(area.left(), area.top(), area.right(), area.top() + padsHeight));
  effectsSection(c, ui, SkRect::MakeLTRB(area.left(), area.top() + padsHeight + 8, area.right(), area.bottom()));
}

void PadsScreen::padsSection(SkCanvas& c, Ui& ui, const SkRect& r) {
  studioPanel(c, r, 16);
  const SkRect inner = inset(r, 10);
  const int bank = model_.selectedPadBank();
  const Color tint = bankTint(bank);
  // HStack(spacing: 12) { coluna 150 { título; Pads 1; Pads 2; Filter }; grade 6x2 }
  const SkRect column = SkRect::MakeXYWH(inner.left(), inner.top(), 150, inner.height());
  const float titleHeight = lineHeight(11);
  sectionTitle(c, column.left(), column.top() + titleHeight / 2, "Pads", tint, 11);
  const float buttonHeight = (column.height() - titleHeight - 3 * 8) / 3;
  for (int item = 0; item < 2; ++item) {
    GlassStyle style;
    style.tint = bankTint(item);
    style.active = bank == item;
    style.size = performanceSize(13);
    style.led = true;
    const float top = column.top() + titleHeight + 8 + static_cast<float>(item) * (buttonHeight + 8);
    glassButton(c, ui, "pads.bank." + std::to_string(item), SkRect::MakeXYWH(column.left(), top, column.width(), buttonHeight),
                "Pads " + std::to_string(item + 1), style, [this, item] { model_.selectPadBank(item); });
  }
  padFilterButton(c, ui, SkRect::MakeXYWH(column.left(), column.bottom() - buttonHeight, column.width(), buttonHeight));

  const SkRect grid = SkRect::MakeLTRB(column.right() + 12, inner.top(), inner.right(), inner.bottom());
  const float width = (grid.width() - 5 * 8) / 6, height = (grid.height() - 8) / 2;
  for (int index = 0; index < 12; ++index) {
    const float left = grid.left() + static_cast<float>(index % 6) * (width + 8);
    const float top = grid.top() + static_cast<float>(index / 6) * (height + 8);
    padKey(c, ui, index, SkRect::MakeXYWH(left, top, width, height), tint, performanceSize(28), performanceSize(13), 12, "pads.pad.");
  }
}

void PadsScreen::padFilterButton(SkCanvas& c, Ui& ui, const SkRect& r) {
  // Verde quando o filtro está ativo; embaixo, Low Cut · High Cut.
  const double low = model_.padFilter(true), high = model_.padFilter(false);
  const bool active = low > 0.001 || high < 0.999;
  const Color tint = active ? hex(0x6de23a) : filterTint();
  GlassStyle style;
  style.tint = tint;
  style.active = active;
  style.size = performanceSize(13);
  ShadowLayer glow(c, r, active ? opacity(tint, 0.35f) : clear(), 6);
  const Color ink = glassBackground(c, r, style, ui.pressed("pads.filter"));
  // VStack(spacing: 2) { HStack(spacing: 5) { LED 6; "Filter" }; "20 Hz · 20.0 kHz" 9 }
  const float titleWidth = textWidth("Filter", style.size);
  const float detailHeight = lineHeight(9);
  const float total = lineHeight(style.size) + 2 + detailHeight;
  const float top = r.centerY() - total / 2;
  const float rowWidth = 6 + 5 + titleWidth;
  const float left = r.centerX() - rowWidth / 2;
  const SkRect dot = SkRect::MakeXYWH(left, top + lineHeight(style.size) / 2 - 3, 6, 6);
  if (active) shadow(c, capsule(dot), tint, 4);
  fill(c, capsule(dot), active ? tint : white(0.2f));
  TextStyle title;
  title.size = style.size;
  title.color = ink;
  title.align = Align::leading;
  text(c, "Filter", SkRect::MakeXYWH(left + 11, top, titleWidth + 2, lineHeight(style.size)), title);
  TextStyle detail;
  detail.size = 9;
  detail.color = opacity(tint, 0.9f);
  detail.minScale = 0.5f;
  text(c, AppModel::padFilterText(low) + " \xC2\xB7 " + AppModel::padFilterText(high),
       SkRect::MakeXYWH(r.left() + 4, top + lineHeight(style.size) + 2, r.width() - 8, detailHeight), detail);
  ui.tap("pads.filter", r, [this] { showFilter_ = true; });
}

void PadsScreen::padKey(SkCanvas& c, Ui& ui, int index, const SkRect& r, Color tint, float noteSize, float relativeSize, float radius,
                        const std::string& prefix) {
  // BronzePadKey: vidro escuro com a nota e a relativa; tocando, acende na cor do banco e respira.
  const bool active = model_.isPadActive(index);
  const SkRRect shape = rounded(r, radius);
  if (active) shadow(c, shape, opacity(tint, 0.45f), 8);
  c.save();
  c.clipRRect(shape, true);
  fillVertical(c, SkRRect::MakeRect(r), {white(0.07f), white(0.02f)});
  if (active) {
    if (glowPad_ != index) { glowPad_ = index; glowStart_ = ui.time(); }
    // BronzePadGlow: easeInOut de 1,4 s indo e voltando entre 55% e 100%.
    const double phase = std::fmod(std::max(0.0, ui.time() - glowStart_), 2.8) / 1.4;
    const double t = phase <= 1 ? phase : 2 - phase;
    const float glow = static_cast<float>(0.55 + 0.45 * t * t * (3 - 2 * t));
    fillVertical(c, SkRRect::MakeRect(r), {opacity(tint, 0.55f * glow), opacity(tint, 0.16f * glow)});
    ui.animate(r, 2, 10);
  }
  c.restore();
  stroke(c, shape, active ? opacity(tint, 0.85f) : white(0.08f), active ? 1.5f : 1);
  // Faixa embaixo: cápsula de 3 com as margens do raio.
  const SkRect bar = SkRect::MakeLTRB(r.left() + radius, r.bottom() - radius * 0.5f - 3, r.right() - radius, r.bottom() - radius * 0.5f);
  if (active) shadow(c, capsule(bar), tint, 5);
  fill(c, capsule(bar), active ? tint : white(0.1f));
  const std::string id = prefix + std::to_string(index);
  if (ui.pressed(id)) fill(c, shape, white(0.06f));
  // VStack(spacing: 1) { nota; relativa }
  const float total = lineHeight(noteSize) + 1 + lineHeight(relativeSize);
  const float top = r.centerY() - total / 2;
  TextStyle note;
  note.size = noteSize;
  note.minScale = 0.6f;
  note.color = white(active ? 1 : 0.9f);
  text(c, kNoteNames[static_cast<std::size_t>(index)], SkRect::MakeXYWH(r.left(), top, r.width(), lineHeight(noteSize)), note);
  TextStyle relative;
  relative.size = relativeSize;
  relative.minScale = 0.6f;
  relative.color = active ? white(0.85f) : opacity(tint, 0.85f);
  text(c, kRelatives[static_cast<std::size_t>(index)], SkRect::MakeXYWH(r.left(), top + lineHeight(noteSize) + 1, r.width(), lineHeight(relativeSize)),
       relative);
  // Segurar = Learn da nota do pad (canal 10), como o BronzeLearnOnHold do Mac.
  ui.tap(id, r, [this, index] { model_.togglePad(index); }, [this, index] {
    if (host_.openLearn) host_.openLearn("note:1:" + std::to_string(model_.selectedPadBank()) + ":" + std::to_string(index));
  });
}

void PadsScreen::effectsSection(SkCanvas& c, Ui& ui, const SkRect& r) {
  studioPanel(c, r, 16);
  const SkRect inner = inset(r, 10);
  const int selected = model_.fxBank();
  const bool tabsEnabled = !model_.loadingFXBank() && !model_.importingMedia();
  // HStack(spacing: 8) { título FX (+4); 8 bancos; canetinha 46 } com 40 de altura.
  const SkRect tabs = SkRect::MakeXYWH(inner.left(), inner.top(), inner.width(), 40);
  const float titleWidth = sectionTitle(c, tabs.left(), tabs.centerY(), "FX", fxTint(), 11) + 4;
  const float pencilWidth = 46;
  const float tabsLeft = tabs.left() + titleWidth + 8;
  const float tabWidth = (tabs.right() - pencilWidth - 8 - tabsLeft - 7 * 8) / 8;
  for (int bank = 0; bank < AppModel::fxBankCount; ++bank) {
    const SkRect tab = SkRect::MakeXYWH(tabsLeft + static_cast<float>(bank) * (tabWidth + 8), tabs.top(), tabWidth, tabs.height());
    GlassStyle style;
    style.tint = fxTint();
    style.active = bank == selected;
    style.size = performanceSize(12);
    style.led = true;
    glassButton(c, ui, "fx.bank." + std::to_string(bank), tab, model_.fxBankName(bank), style, [this, bank] { model_.selectFXBank(bank); },
                [this, bank] {
                  model_.endEffectTouches();
                  model_.selectFXBank(bank);
                  editMode_ = !editMode_;
                },
                tabsEnabled);
    if (editMode_ && bank == selected) editBadge(c, tab.centerX(), tab.top() - 5 - 1.5f);
  }
  GlassStyle pencil;
  pencil.tint = editTint();
  pencil.active = editMode_;
  pencil.size = 15;
  pencil.filled = true;
  glassButton(c, ui, "fx.edit", SkRect::MakeXYWH(tabs.right() - pencilWidth, tabs.top(), pencilWidth, tabs.height()), "", pencil,
              [this] { toggleEditMode(); }, {}, tabsEnabled, Icon::pencil, 15);

  // Grade 6x2: cada célula = VStack(spacing: 5) { efeito; volume (34) }.
  const SkRect grid = SkRect::MakeLTRB(inner.left(), tabs.bottom() + 8, inner.right(), inner.bottom());
  const float width = (grid.width() - 5 * 8) / 6, height = (grid.height() - 8) / 2;
  for (int index = 0; index < 12; ++index) {
    const float left = grid.left() + static_cast<float>(index % 6) * (width + 8);
    const float top = grid.top() + static_cast<float>(index / 6) * (height + 8);
    effectPad(c, ui, index, SkRect::MakeXYWH(left, top, width, height - 5 - 34), performanceSize(16), editMode_, "fx.pad.");
    effectVolume(c, ui, index, SkRect::MakeXYWH(left, top + height - 34, width, 34));
  }
  for (int index = 0; index < 12; ++index) drawnActive_[static_cast<std::size_t>(index)] = model_.effectActive(index);
  // O som do efeito acaba sozinho: a grade é refeita quando algum acende ou apaga.
  ui.markLive(grid, [this] {
    for (int index = 0; index < 12; ++index)
      if (model_.effectActive(index) != drawnActive_[static_cast<std::size_t>(index)]) return true;
    return false;
  });
}

void PadsScreen::effectPad(SkCanvas& c, Ui& ui, int index, const SkRect& r, float fontSize, bool editing, const std::string& prefix) {
  // BronzeFXPadFace: a cor do efeito em vidro e o nome em preto; tocando ou soando, a cor cheia e o contorno arco-íris.
  const int bank = model_.fxBank();
  const auto pad = model_.fxPad(bank, index);
  const Color color = fxColor(pad.color);
  const bool lit = model_.effectPressed(index) || model_.effectActive(index);
  const SkRRect shape = rounded(r, theme::buttonCornerRadius);
  c.save();
  c.clipRRect(shape, true);
  fillVertical(c, SkRRect::MakeRect(r), {opacity(color, 0.82f), opacity(color, 0.42f)});
  fillGradient(c, SkRRect::MakeRect(r), {r.centerX(), r.top()}, {r.centerX(), r.centerY()}, {{white(0.22f), 0}, {white(0), 1}});
  if (lit) {
    const Color bright = vivid(color);
    shadow(c, SkRRect::MakeRect(r), opacity(bright, 0.8f), 10);
    fillGradient(c, SkRRect::MakeRect(r), {r.left(), r.top()}, {r.right(), r.bottom()}, {{bright, 0}, {vivid(opacity(color, 0.85f)), 1}});
    rainbowBorder(c, ui, r, theme::buttonCornerRadius);
  }
  c.restore();
  stroke(c, shape, opacity(color, 0.75f), 1);
  if (editing) editBadge(c, r.centerX(), r.top() + 3);
  TextStyle name;
  name.size = fontSize;
  name.lines = 2;
  name.minScale = 0.75f;
  name.color = black();
  text(c, pad.name, SkRect::MakeLTRB(r.left() + 4, r.top(), r.right() - 4, r.bottom()), name);
  const std::string id = prefix + std::to_string(index);
  if (editing) {
    // Na edição tocar ou segurar abre o editor do efeito (nome, cor, arquivo e o Learn).
    ui.tap(id, r, [this, index] { openEditor(index); }, [this, index] { openEditor(index); });
  } else if (model_.isFXReady(index) && !model_.loadingFXBank()) {
    // Tocando: o gate segura enquanto o botão está apertado.
    ui.drag(id, r, [this, index](const DragInfo& info) {
      if (info.phase == DragPhase::began) model_.triggerEffect(index, true);
      else if (info.phase == DragPhase::ended) model_.triggerEffect(index, false);
    });
  } else {
    ui.block(r);
  }
}

void PadsScreen::effectVolume(SkCanvas& c, Ui& ui, int index, const SkRect& r) {
  // BronzeLEDFader (Mac: thick): LEDs de 16 na cor do efeito e o dB à direita; arrastar de lado ajusta a partir de onde está.
  const int bank = model_.fxBank();
  const auto pad = model_.fxPad(bank, index);
  const Color tint = fxColor(pad.color);
  const bool enabled = !model_.importingMedia() && !model_.loadingFXBank();
  const double value = std::clamp((pad.gainDb + 36) / 36, 0.0, 1.0);
  const SkRect layer = r.makeOutset(8, 8);
  if (!enabled) c.saveLayerAlphaf(&layer, 0.45f);
  const SkRect bar = SkRect::MakeLTRB(r.left(), r.top(), r.right() - 4 - 30, r.bottom());
  const int count = std::max(6, static_cast<int>(bar.width() / 8));
  const int lit = static_cast<int>(std::lround(value * count));
  const float spacing = 2.5f;
  const float segment = (bar.width() - spacing * static_cast<float>(count - 1)) / static_cast<float>(count);
  const float top = bar.centerY() - 8;
  // .shadow(tint 45%, raio 3) sobre a fileira inteira.
  SkPathBuilder row;
  for (int i = 0; i < count; ++i) row.addRRect(rounded(SkRect::MakeXYWH(bar.left() + static_cast<float>(i) * (segment + spacing), top, segment, 16), 2));
  shadow(c, row.detach(), opacity(tint, 0.45f), 3);
  for (int i = 0; i < count; ++i)
    fill(c, rounded(SkRect::MakeXYWH(bar.left() + static_cast<float>(i) * (segment + spacing), top, segment, 16), 2), i < lit ? tint : white(0.09f));
  char buffer[16];
  std::snprintf(buffer, sizeof buffer, "%.0f", pad.gainDb);
  TextStyle label;
  label.size = 13;
  label.color = tint;
  label.align = Align::trailing;
  text(c, buffer, SkRect::MakeLTRB(r.right() - 30, r.top(), r.right(), r.bottom()), label);
  if (!enabled) {
    c.restore();
    ui.block(r);
    return;
  }
  ui.drag("fx.volume." + std::to_string(index), bar, [this, bank, index, value](const DragInfo& info) {
    if (info.phase == DragPhase::began) ledStart_ = value;
    if (!ledStart_) ledStart_ = value;
    const double next = std::clamp(*ledStart_ + info.translation.x() / std::max(1.0f, info.rect.width()), 0.0, 1.0);
    model_.setEffectPadGain(bank, index, next * 36 - 36);
    if (info.phase == DragPhase::ended) ledStart_.reset();
  }, 3);
}

// MARK: lateral Pads + FX

void PadsScreen::sidebarHidden() {
  if (!sidebarShown_) return;
  sidebarShown_ = false;
  sidebarEdit_ = false;
  model_.endEffectTouches();
  model_.setPadsPageVisible(false);
}

void PadsScreen::renderSidebar(SkCanvas& c, Ui& ui, const SkRect& r) {
  sidebarShown_ = true;
  model_.setPadsPageVisible(true);
  studioPanel(c, r, 12);
  // VStack(spacing: 8) { abas 42; pads 6x2; filtro 86; banco 42; efeitos 4x3 }.padding(10)
  const bool compact = r.height() < 560;
  const float spacing = compact ? 5 : 8;
  const SkRect inner = inset(r, compact ? 6 : 10);
  const int bank = model_.selectedPadBank();
  const Color tint = bankTint(bank);
  float y = inner.top();
  const float tabsHeight = compact ? 32 : 42;
  const float tabWidth = (inner.width() - spacing) / 2;
  for (int item = 0; item < 2; ++item) {
    GlassStyle style;
    style.tint = bankTint(item);
    style.active = bank == item;
    style.size = compact ? 11 : 13;
    style.led = true;
    glassButton(c, ui, "side.pads.bank." + std::to_string(item),
                SkRect::MakeXYWH(inner.left() + static_cast<float>(item) * (tabWidth + spacing), y, tabWidth, tabsHeight),
                "Pad " + std::to_string(item + 1), style, [this, item] { model_.selectPadBank(item); });
  }
  y += tabsHeight + spacing;

  const float padsHeight = std::max(compact ? 84.0f : 110.0f, r.height() * 0.24f);
  const float padWidth = (inner.width() - 5 * spacing) / 6, padHeight = (padsHeight - spacing) / 2;
  for (int index = 0; index < 12; ++index) {
    const float left = inner.left() + static_cast<float>(index % 6) * (padWidth + spacing);
    const float top = y + static_cast<float>(index / 6) * (padHeight + spacing);
    padKey(c, ui, index, SkRect::MakeXYWH(left, top, padWidth, padHeight), tint, compact ? 15.0f : 20.0f, compact ? 8.0f : 10.0f, 9,
           "side.pads.pad.");
  }
  y += padsHeight + spacing;

  const float filterHeight = compact ? 62 : 86;
  const float filterWidth = (inner.width() - spacing) / 2;
  sidebarFilter(c, ui, true, SkRect::MakeXYWH(inner.left(), y, filterWidth, filterHeight));
  sidebarFilter(c, ui, false, SkRect::MakeXYWH(inner.left() + filterWidth + spacing, y, filterWidth, filterHeight));
  y += filterHeight + spacing;

  const float barHeight = compact ? 30 : 42;
  sidebarBankBar(c, ui, SkRect::MakeXYWH(inner.left(), y, inner.width(), barHeight));
  y += barHeight + spacing;

  const SkRect grid = SkRect::MakeLTRB(inner.left(), y, inner.right(), inner.bottom());
  const float width = (grid.width() - 3 * spacing) / 4, height = (grid.height() - 2 * spacing) / 3;
  const bool loading = model_.loadingFXBank();
  for (int index = 0; index < 12; ++index) {
    const float left = grid.left() + static_cast<float>(index % 4) * (width + spacing);
    const float top = grid.top() + static_cast<float>(index / 4) * (height + spacing);
    const SkRect cell = SkRect::MakeXYWH(left, top, width, height);
    effectPad(c, ui, index, cell, compact ? 10.0f : 13.0f, sidebarEdit_, "side.fx.pad.");
    if (loading) ui.block(cell);
  }
  for (int index = 0; index < 12; ++index) drawnActive_[static_cast<std::size_t>(index)] = model_.effectActive(index);
  ui.markLive(grid, [this] {
    for (int index = 0; index < 12; ++index)
      if (model_.effectActive(index) != drawnActive_[static_cast<std::size_t>(index)]) return true;
    return false;
  });
}

void PadsScreen::sidebarFilter(SkCanvas& c, Ui& ui, bool low, const SkRect& r) {
  // BronzeEncoderTile: HStack(spacing: 10) { encoder 66; VStack(leading, 2) { "LOW CUT"; valor } }.padding(.horizontal, 10)
  const bool compact = r.height() < 80;
  const SkRRect tile = rounded(r, 14);
  fillVertical(c, tile, {white(0.055f), white(0.015f)});
  stroke(c, tile, white(0.07f), 1);
  const double value = model_.padFilter(low);
  const float dial = compact ? 46 : 66;
  const float padding = compact ? 6 : 10;
  const SkRect knob = SkRect::MakeXYWH(r.left() + padding, r.centerY() - dial / 2, dial, dial);
  const auto focus = low ? lowFocus_ : highFocus_;
  const std::string target = low ? "padLow" : "padHigh";
  encoder(c, ui, std::string("side.pads.") + (low ? "low" : "high"), knob, value, filterTint(), 0.01,
          [this, low](double next) { model_.setPadFilter(low, next); },
          [this, focus] { if (host_.openKnob) host_.openKnob(focus); },
          [this, target] { if (host_.openLearn) host_.openLearn(target); });
  const float left = knob.right() + (compact ? 6 : 10);
  const SkRect labels = SkRect::MakeLTRB(left, r.top(), r.right() - padding, r.bottom());
  const float titleSize = compact ? 8 : 10, valueSize = compact ? 12 : 16;
  const float total = lineHeight(titleSize) + 2 + lineHeight(valueSize);
  const float top = r.centerY() - total / 2;
  TextStyle title;
  title.size = titleSize;
  title.tracking = 1.2f;
  title.color = white(0.6f);
  title.align = Align::leading;
  title.minScale = 0.7f;
  text(c, low ? "LOW CUT" : "HIGH CUT", SkRect::MakeXYWH(labels.left(), top, labels.width(), lineHeight(titleSize)), title);
  TextStyle number;
  number.size = valueSize;
  number.color = filterTint();
  number.align = Align::leading;
  number.minScale = 0.7f;
  text(c, AppModel::padFilterText(value), SkRect::MakeXYWH(labels.left(), top + lineHeight(titleSize) + 2, labels.width(), lineHeight(valueSize)),
       number);
}

void PadsScreen::sidebarBankBar(SkCanvas& c, Ui& ui, const SkRect& r) {
  // HStack(spacing: 8) { ◀ 42; visor (nome + um ponto por banco); ▶ 42; canetinha 42 }
  const bool compact = r.height() < 40;
  const float spacing = compact ? 5 : 8, button = compact ? 34 : 42, iconSize = compact ? 13 : 15;
  const bool enabled = !model_.loadingFXBank() && !model_.importingMedia();
  const int count = AppModel::fxBankCount, current = model_.fxBank();
  auto step = [this, count](int delta) { model_.selectFXBank(((model_.fxBank() + delta) % count + count) % count); };
  GlassStyle chevron;
  chevron.size = iconSize;
  glassButton(c, ui, "side.fx.prev", SkRect::MakeXYWH(r.left(), r.top(), button, r.height()), "", chevron, [step] { step(-1); }, {}, enabled,
              Icon::chevronLeft, iconSize);
  const SkRect pencilRect = SkRect::MakeXYWH(r.right() - button, r.top(), button, r.height());
  const SkRect nextRect = SkRect::MakeXYWH(pencilRect.left() - spacing - button, r.top(), button, r.height());
  glassButton(c, ui, "side.fx.next", nextRect, "", chevron, [step] { step(1); }, {}, enabled, Icon::chevronRight, iconSize);
  GlassStyle pencil;
  pencil.tint = editTint();
  pencil.active = sidebarEdit_;
  pencil.size = iconSize;
  pencil.filled = true;
  glassButton(c, ui, "side.fx.edit", pencilRect, "", pencil,
              [this] {
                model_.endEffectTouches();
                sidebarEdit_ = !sidebarEdit_;
              },
              {}, enabled, Icon::pencil, iconSize);
  // Visor: fundo preto 55% com a borda fina.
  const SkRect display = SkRect::MakeLTRB(r.left() + button + spacing, r.top(), nextRect.left() - spacing, r.bottom());
  const SkRect layer = display.makeOutset(6, 6);
  if (!enabled) c.saveLayerAlphaf(&layer, 0.45f);
  fill(c, rounded(display, 10), black(0.55f));
  stroke(c, rounded(display, 10), white(0.08f), 1);
  const float nameSize = compact ? 12 : 15;
  const float total = lineHeight(nameSize) + (compact ? 0.0f : 4 + 4);
  const float top = display.centerY() - total / 2;
  const std::string name = model_.fxBankName(current);
  const float room = display.width() - 12 - 5 - 6;
  const float nameWidth = std::min(room, textWidth(name, nameSize));
  const float rowWidth = 5 + 6 + nameWidth;
  const float left = display.centerX() - rowWidth / 2;
  const SkRect dot = SkRect::MakeXYWH(left, top + lineHeight(nameSize) / 2 - 2.5f, 5, 5);
  shadow(c, capsule(dot), fxTint(), 3);
  fill(c, capsule(dot), fxTint());
  TextStyle style;
  style.size = nameSize;
  style.minScale = 0.6f;
  style.color = white();
  style.align = Align::leading;
  text(c, name, SkRect::MakeXYWH(left + 11, top, nameWidth + 1, lineHeight(nameSize)), style);
  if (!compact) {
    const float dotsWidth = static_cast<float>(count) * 4 + static_cast<float>(count - 1) * 4;
    const float dotsLeft = display.centerX() - dotsWidth / 2;
    for (int bank = 0; bank < count; ++bank)
      fill(c, capsule(SkRect::MakeXYWH(dotsLeft + static_cast<float>(bank) * 8, top + lineHeight(nameSize) + 4, 4, 4)),
           bank == current ? fxTint() : white(0.15f));
  }
  if (!enabled) c.restore();
}

// MARK: Filter · Pads

void PadsScreen::renderModal(SkCanvas& c, Ui& ui, SkSize size) {
  if (editing_) fxEditor(c, ui, size);
  else if (showFilter_) filterDialog(c, ui, size);
}

void PadsScreen::filterDialog(SkCanvas& c, Ui& ui, SkSize size) {
  // BronzeNativeModal(title: "Filter · Pads", scrollable: false): os dois cartões do knob lado a lado.
  ui.dropFastRedraws();
  const SkRect full = SkRect::MakeWH(size.width(), size.height());
  fill(c, full, theme::surface());
  ui.block(full);
  const SkRect area = inset(full, 12);
  const float headerHeight = std::max(36.0f, lineHeight(20));
  TextStyle title;
  title.size = 20;
  title.color = theme::bronzeLight();
  title.align = Align::leading;
  text(c, "Filter \xC2\xB7 Pads", SkRect::MakeLTRB(area.left(), area.top(), area.right() - 100, area.top() + headerHeight), title);
  DeckStyle grey;
  grey.palette = Palette::grey;
  deckButton(c, ui, "pads.filter.back", SkRect::MakeXYWH(area.right() - 90, area.top() + (headerHeight - 36) / 2, 90, 36), "Voltar", grey,
             [this] { showFilter_ = false; });
  // HStack(spacing: 18) { Low Cut; High Cut }.padding(12), no meio do conteúdo.
  const SkRect content = SkRect::MakeLTRB(area.left() + 12, area.top() + headerHeight + 6 + 12, area.right() - 12, area.bottom() - 12);
  const SkSize lowSize = knobFocusCardSize(*lowFocus_, content.width());
  const SkSize highSize = knobFocusCardSize(*highFocus_, content.width());
  const float total = lowSize.width() + 18 + highSize.width();
  const float left = content.centerX() - total / 2;
  const auto redraw = host_.redraw;
  const bool lowBusy = drawKnobFocusCard(c, ui, SkRect::MakeXYWH(left, content.centerY() - lowSize.height() / 2, lowSize.width(), lowSize.height()),
                                         lowFocus_, redraw, "pads.low");
  const SkRect highCard = SkRect::MakeXYWH(left + lowSize.width() + 18, content.centerY() - highSize.height() / 2, highSize.width(), highSize.height());
  const bool highBusy = drawKnobFocusCard(c, ui, highCard, highFocus_, redraw, "pads.high");
  // O +/− segurado repete: só então a tela pede quadros.
  if (lowBusy || highBusy) ui.animate(content, 2, 0);
}

// MARK: editor do efeito

void PadsScreen::openEditor(int index) {
  const int bank = model_.fxBank();
  const auto pad = model_.fxPad(bank, index);
  editing_ = index;
  editBank_ = bank;
  editColor_ = pad.color;
  editTrigger_ = pad.triggerMode.value_or("toggle");
  editRelease_ = pad.gateRelease.value_or("infinite");
  showMode_ = false;
  editScroll_ = 0;
  editKey_ = pad.key.value_or("");
  if (bank != 0) field_.show(pad.name, "Nome do efeito", 12, false);
  if (host_.redraw) host_.redraw();
}

void PadsScreen::closeEditor() {
  if (!editing_) return;
  editing_.reset();
  field_.hide();
  chooser_.reset();
  if (host_.redraw) host_.redraw();
}

void PadsScreen::chooseEffect() {
  const int bank = editBank_, index = *editing_;
  chooser_ = std::make_unique<juce::FileChooser>("Escolher FX", juce::File::getSpecialLocation(juce::File::userHomeDirectory),
                                                 "*.mp3;*.wav;*.wave;*.m4a;*.aif;*.aiff;*.caf;*.flac;*.aac;*.ogg;*.opus");
  chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, bank, index](const juce::FileChooser& chooser) {
    openPicked(chooser, [this, bank, index](juce::Array<juce::File> files) {
      if (files.isEmpty()) return;
      model_.importFX(files.getFirst(), bank, index);
      if (host_.redraw) host_.redraw();
    });
  });
}

void PadsScreen::fxEditor(SkCanvas& c, Ui& ui, SkSize size) {
  const int index = *editing_, bank = editBank_;
  const auto pad = model_.fxPad(bank, index);
  // Um arquivo importado troca o nome do efeito: o campo acompanha (o OK não grava o nome antigo).
  if (bank != 0 && pad.key.value_or("") != editKey_) {
    editKey_ = pad.key.value_or("");
    field_.show(pad.name, "Nome do efeito", 12, false);
  }
  const bool busy = model_.importingMedia();
  const float height = bank == 0 ? 360.0f : showMode_ ? 570.0f : 460.0f;
  const auto frame = editDialog(c, ui, size, model_.fxBankName(bank) + " \xC2\xB7 Efeito " + std::to_string(index + 1), height);
  const SkRect& content = frame.content;
  // ScrollView: o que passa da área fica cortado (o "Renomear banco" no de 460) e a roda rola.
  c.save();
  c.clipRect(content, true);
  {
    // Embaixo dos controles (a última área registrada é a que recebe o clique): só a roda.
    Gesture scroll;
    scroll.wheel = [this](float dy) { editScroll_ = std::clamp(editScroll_ - dy, 0.0f, editOverflow_); };
    ui.add("fx.editor.scroll", content, std::move(scroll));
  }
  const SkRect layer = content.makeOutset(4, 4);
  if (busy) c.saveLayerAlphaf(&layer, 0.45f);
  const float start = content.top() - editScroll_;
  float y = start;
  // VStack(spacing: 12)
  if (bank != 0) {
    field_.draw(c, SkRect::MakeXYWH(content.left(), y, content.width(), TextField::height()));
    y += TextField::height() + 12;
  }
  const Color color = fxColor(editColor_);
  const SkRect preview = SkRect::MakeXYWH(content.left(), y, content.width(), 65);
  fillGradient(c, rounded(preview, 8), {preview.left(), preview.top()}, {preview.right(), preview.bottom()},
               {{color, 0}, {opacity(color, 0.35f), 1}});
  TextStyle previewText;
  previewText.size = 19;
  previewText.minScale = 0.5f;
  text(c, bank == 0 ? pad.name : field_.text(), inset(preview, 6, 0), previewText);
  y += 65 + 12;
  // HStack(spacing: 6): as 8 cores (30 de altura, contorno branco na escolhida).
  const float swatchWidth = (content.width() - 7 * 6) / 8;
  for (int item = 0; item < 8; ++item) {
    const SkRect swatch = SkRect::MakeXYWH(content.left() + static_cast<float>(item) * (swatchWidth + 6), y, swatchWidth, 30);
    fill(c, rounded(swatch, theme::buttonCornerRadius), fxColor(item));
    if (item == editColor_) strokeBorder(c, rounded(swatch, theme::buttonCornerRadius), white(), 2);
    if (!busy) ui.tap("fx.editor.color." + std::to_string(item), swatch, [this, item] { editColor_ = item; });
  }
  y += 30 + 12;
  // HStack(spacing: 8) { Learn Note (bronze, 2 linhas); Clean 90 (vermelho) } com 46.
  const SkRect learn = SkRect::MakeXYWH(content.left(), y, content.width() - 8 - 90, 46);
  DeckStyle bronze;
  bronze.palette = Palette::bronze;
  deckButton(c, ui, "fx.editor.learn", learn, "", bronze, [this, bank, index] {
    if (host_.openLearn) host_.openLearn("note:2:" + std::to_string(bank) + ":" + std::to_string(index));
  }, {}, !busy);
  {
    const auto mapping = model_.fxNoteMapping(bank, index);
    const std::string detail = mapping ? "Nota " + std::to_string(*mapping) + " \xC2\xB7 CH 10" : "Ainda n\xC3\xA3o mapeado";
    const float total = lineHeight(12) + 3 + lineHeight(10);
    TextStyle top;
    top.size = 12;
    top.color = black();
    top.minScale = 0.65f;
    text(c, "Learn Note", SkRect::MakeXYWH(learn.left() + 3, learn.centerY() - total / 2, learn.width() - 6, lineHeight(12)), top);
    TextStyle bottom = top;
    bottom.size = 10;
    text(c, detail, SkRect::MakeXYWH(learn.left() + 3, learn.centerY() - total / 2 + lineHeight(12) + 3, learn.width() - 6, lineHeight(10)), bottom);
  }
  DeckStyle red;
  red.palette = Palette::red;
  deckButton(c, ui, "fx.editor.clean", SkRect::MakeXYWH(learn.right() + 8, y, 90, 46), "Clean", red, [this, bank, index] {
    AlertOverlay alert;
    alert.title = "Limpar mapeamento?";
    alert.buttons.push_back({"Cancelar", AlertButton::Role::cancel, {}});
    alert.buttons.push_back({"Limpar", AlertButton::Role::destructive, [this, bank, index] { model_.clearFXMapping(bank, index); }});
    if (host_.openAlert) host_.openAlert(alert);
  }, {}, !busy);
  y += 46 + 12;
  if (bank != 0) {
    // HStack { Modo · Toggle/Gate; Escolher FX } (cinza, 40).
    DeckStyle grey;
    grey.palette = Palette::grey;
    const float half = (content.width() - 8) / 2;
    deckButton(c, ui, "fx.editor.mode", SkRect::MakeXYWH(content.left(), y, half, 40),
               std::string("Modo \xC2\xB7 ") + (editTrigger_ == "gate" ? "Gate" : "Toggle"), grey, [this] { showMode_ = !showMode_; }, {}, !busy);
    deckButton(c, ui, "fx.editor.choose", SkRect::MakeXYWH(content.left() + half + 8, y, half, 40), "Escolher FX", grey,
               [this] { chooseEffect(); }, {}, !busy);
    y += 40 + 12;
    if (showMode_) {
      const std::array<std::pair<const char*, const char*>, 2> triggers{{{"toggle", "Toggle"}, {"gate", "Gate"}}};
      for (std::size_t i = 0; i < 2; ++i) {
        const bool on = editTrigger_ == triggers[i].first;
        DeckStyle style;
        style.palette = on ? Palette::green : Palette::grey;
        style.selected = on;
        const std::string value = triggers[i].first;
        deckButton(c, ui, std::string("fx.editor.trigger.") + value, SkRect::MakeXYWH(content.left() + static_cast<float>(i) * (half + 8), y, half, 36),
                   triggers[i].second, style, [this, value] { editTrigger_ = value; }, {}, !busy);
      }
      y += 36 + 12;
      if (editTrigger_ == "gate") {
        const std::array<std::pair<const char*, const char*>, 2> releases{{{"infinite", "Infinite Release"}, {"continue-press", "Continue Press"}}};
        for (std::size_t i = 0; i < 2; ++i) {
          const bool on = editRelease_ == releases[i].first;
          DeckStyle style;
          style.palette = on ? Palette::green : Palette::grey;
          style.selected = on;
          style.size = 10;
          const std::string value = releases[i].first;
          deckButton(c, ui, std::string("fx.editor.release.") + value, SkRect::MakeXYWH(content.left() + static_cast<float>(i) * (half + 8), y, half, 36),
                     releases[i].second, style, [this, value] { editRelease_ = value; }, {}, !busy);
        }
        y += 36 + 12;
      }
    }
    TextStyle file;
    file.size = 10;
    file.color = theme::secondary();
    text(c, pad.key ? "Arquivo importado" : "Nenhum arquivo", SkRect::MakeXYWH(content.left(), y, content.width(), lineHeight(10)), file);
    y += lineHeight(10) + 12;
    // Button("Renomear banco"): texto na cor de destaque do sistema.
    TextStyle rename;
    rename.size = 10;
    rename.color = ui.pressed("fx.editor.rename") ? opacity(systemAccent(), 0.6f) : systemAccent();
    const float renameWidth = textWidth("Renomear banco", 10) + 8;
    const SkRect renameRect = SkRect::MakeXYWH(content.centerX() - renameWidth / 2, y, renameWidth, lineHeight(10));
    text(c, "Renomear banco", renameRect, rename);
    if (!busy) ui.tap("fx.editor.rename", renameRect.makeOutset(4, 6), [this, bank] { if (host_.renameBank) host_.renameBank(bank); });
    y += lineHeight(10) + 12;
  }
  editOverflow_ = std::max(0.0f, (y - 12) - start - content.height());
  editScroll_ = std::clamp(editScroll_, 0.0f, editOverflow_);
  // Fora da área rolável os controles cortados não recebem clique.
  ui.block(SkRect::MakeLTRB(frame.panel.left(), frame.panel.top(), frame.panel.right(), content.top()));
  ui.block(SkRect::MakeLTRB(frame.panel.left(), content.bottom(), frame.panel.right(), frame.actions.top()));
  if (busy) {
    c.restore();
    TextStyle progress;
    progress.size = 13;
    progress.color = theme::secondary();
    text(c, "Importando\xE2\x80\xA6", SkRect::MakeXYWH(content.left(), std::min(y, content.bottom() - lineHeight(13)), content.width(), lineHeight(13)), progress);
    ui.animate(content, 6, 0);
  }
  c.restore();
  // HStack(spacing: 8) { Voltar; OK }
  const SkRect& actions = frame.actions;
  const float half = (actions.width() - 8) / 2;
  if (busy) c.saveLayerAlphaf(&actions, 0.45f);
  configActionButton(c, ui, "fx.editor.back", SkRect::MakeXYWH(actions.left(), actions.top(), half, actions.height()), "Voltar",
                     [this, busy] { if (!busy) closeEditor(); });
  DeckStyle green;
  green.palette = Palette::green;
  deckButton(c, ui, "fx.editor.ok", SkRect::MakeXYWH(actions.left() + half + 8, actions.top(), half, actions.height()), "OK", green,
             [this, bank, index] {
               const auto current = model_.fxPad(bank, index);
               const std::string name = bank == 0 ? current.name : field_.text();
               const int color = editColor_;
               const std::string trigger = editTrigger_, release = editRelease_;
               closeEditor();
               model_.editFX(bank, index, name, current.gainDb, color, trigger, release);
             },
             {}, !busy);
  if (busy) {
    c.restore();
    ui.block(actions);
  }
}

}  // namespace bk
