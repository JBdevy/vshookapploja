#include "ui/OrganScreen.h"

#include "ui/EditorKit.h"

#include "include/core/SkPathBuilder.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <vector>

namespace bk {

namespace {

constexpr float kPad = 10;
constexpr float kGap = 10;
constexpr int kFirstNote = 36;  // C1 a C6, a splitRange do teclado
constexpr int kLastNote = 96;
constexpr std::uint32_t kAmber = 0xffb45c;
const std::uint32_t kSpeedColors[3] = {0xff5a5a, 0xffd25a, 0xff8a3c};
const char* const kSpeedNames[3] = {"Brake", "Slow", "Fast"};
const char* const kFootage[9] = {"16'", "5\xE2\x85\x93'", "8'", "4'", "2\xE2\x85\x94'", "2'", "1\xE2\x85\x97'", "1\xE2\x85\x93'", "1'"};
const char* const kHarmonic[9] = {"SUB", "5TH", "FUND", "8VA", "12TH", "15TH", "17TH", "19TH", "22ND"};

constexpr float kPi = 3.14159265358979f;

void glowDot(SkCanvas& c, SkPoint center, float side, Color color, float glow) {
  const SkRRect dot = SkRRect::MakeOval(SkRect::MakeXYWH(center.x() - side / 2, center.y() - side / 2, side, side));
  if (glow > 0) shadow(c, dot, color, glow);
  fill(c, dot, color);
}

void vertical(SkCanvas& c, const SkRect& r, const std::vector<Stop>& stops) { fillVertical(c, SkRRect::MakeRect(r), stops); }

/// Text(...).font(.bronzeUI(size)).tracking(t) à esquerda, centrado na altura da faixa.
float label(SkCanvas& c, const std::string& value, float x, const SkRect& row, float size, float tracking, Color color) {
  TextStyle style;
  style.size = size;
  style.tracking = tracking;
  style.color = color;
  style.align = Align::leading;
  const float width = textWidth(value, size, tracking);
  text(c, value, SkRect::MakeXYWH(x, row.top(), width + 2, row.height()), style);
  return width;
}

bool isBlack(int note) {
  static const std::set<int> offsets{1, 3, 6, 8, 10};
  return offsets.count(note % 12) > 0;
}

}  // namespace

void OrganScreen::RotorClock::advance(double now, double target, double ramp) {
  if (!last) speed = target;
  const double dt = last ? std::clamp(now - *last, 0.0, 0.1) : 0.0;
  last = now;
  speed += (target - speed) * std::min(1.0, dt / std::max(0.05, ramp * 0.5));
  if (target == 0 && speed < 0.01) speed = 0;
  horn = std::fmod(horn + dt * speed * 0.35, 1.0);
  drum = std::fmod(drum + dt * speed * 0.22, 1.0);
}

OrganScreen::OrganScreen(AppModel& model, Host host) : model_(model), host_(std::move(host)) {}

void OrganScreen::open() {
  editingLower_ = false;
  mappingKeyboard_ = false;
  clock_ = RotorClock();
}

bool OrganScreen::escape() {
  if (!mappingKeyboard_) return false;
  mappingKeyboard_ = false;
  return true;
}

void OrganScreen::releaseNotes() {
  for (int manualIndex = 0; manualIndex < 2; ++manualIndex) {
    auto& note = mouseNotes_[static_cast<std::size_t>(manualIndex)];
    if (note) model_.setOrganManualNote(manualIndex == 1, *note, false, 0);
    note.reset();
  }
}

void OrganScreen::render(SkCanvas& c, Ui& ui, SkSize size) {
  if (mappingKeyboard_) {
    mapKeyboard(c, ui, size);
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
  text(c, "Organ \xC2\xB7 Bronze B3", SkRect::MakeLTRB(area.left(), area.top(), area.right() - 100, area.top() + headerHeight), title);
  DeckStyle grey;
  grey.palette = Palette::grey;
  deckButton(c, ui, "organ.back", SkRect::MakeXYWH(area.right() - 90, area.top() + (headerHeight - 36) / 2, 90, 36), "Voltar", grey, [this] {
    releaseNotes();
    if (host_.close) host_.close();
  });
  editor(c, ui, SkRect::MakeLTRB(area.left(), area.top() + headerHeight + 6, area.right(), area.bottom()));
}

void OrganScreen::editor(SkCanvas& c, Ui& ui, const SkRect& r) {
  // BronzeNativeOrganEditor no Mac (os manuais e a foto aparecem; o console fica com o que sobra).
  const float height = r.height();
  const float rotaryHeight = std::min(150.0f, std::max(112.0f, height * 0.19f));
  const float manualsHeight = std::max(220.0f, (height - kPad * 2) * 0.42f);
  const float consoleHeight = std::max(170.0f, height - rotaryHeight - kGap - kPad * 2 - manualsHeight - kGap);
  const float photoSide = rotaryHeight + kGap + consoleHeight;
  const float controlsWidth = std::max(1.0f, r.width() - kPad * 2 - photoSide - kGap);

  const SkRRect background = rounded(r, 18);
  fillVertical(c, background, {hex(0x171b24), hex(0x090b10)});
  stroke(c, background, white(0.06f), 1);

  const float left = r.left() + kPad, top = r.top() + kPad;
  // Rotary: o painel do Leslie e os quatro knobs.
  const float leslieWidth = std::min(340.0f, controlsWidth * 0.4f);
  lesliePanel(c, ui, SkRect::MakeXYWH(left, top, leslieWidth, rotaryHeight));
  const float knobWidth = (controlsWidth - leslieWidth - kGap * 4) / 4;
  for (int which = 0; which < 4; ++which)
    rotaryKnob(c, ui, SkRect::MakeXYWH(left + leslieWidth + kGap + static_cast<float>(which) * (knobWidth + kGap), top, knobWidth, rotaryHeight), which);
  drawbarConsole(c, ui, SkRect::MakeXYWH(left, top + rotaryHeight + kGap, controlsWidth, consoleHeight));

  // Foto do órgão à direita do Rotary e dos Drawbars (quadrada, da altura dos dois).
  const SkRect photo = SkRect::MakeXYWH(left + controlsWidth + kGap, top, photoSide, photoSide);
  const SkRRect photoShape = rounded(photo, 14);
  shadow(c, photoShape, hex(0xff8a3c, 0.25f), 10);
  c.save();
  c.clipRRect(photoShape, true);
  if (photo_) image(c, photo_, photo, false);
  else fill(c, photo, hex(0x120a06));
  c.restore();
  stroke(c, photoShape, hex(kAmber, 0.28f), 1);

  manuals(c, ui, SkRect::MakeXYWH(left, top + photoSide + kGap, r.width() - kPad * 2, manualsHeight));
}

// MARK: Rotary (Leslie)

void OrganScreen::lesliePanel(SkCanvas& c, Ui& ui, const SkRect& r) {
  const auto rotary = model_.organRotary();
  const int speed = std::clamp(rotary.speed, 0, 2);
  const Color accent = hex(kSpeedColors[speed]);
  encoderTile(c, r);
  const SkRect inner = inset(r, 10);
  // HStack(spacing: 6) { LED; ROTARY; Spacer; Gabinet }
  const SkRect header = SkRect::MakeXYWH(inner.left(), inner.top(), inner.width(), 26);
  glowDot(c, {inner.left() + 3, header.centerY()}, 6, accent, 4);
  label(c, "ROTARY", inner.left() + 12, header, 11, 1.6f, white(0.65f));
  {
    const bool on = model_.organCabinetEnabled();
    const Color green = hex(0x6de23a);
    const float width = 10 + 6 + 5 + textWidth("Gabinet", 11) + 10;
    const SkRect button = SkRect::MakeXYWH(inner.right() - width, header.top(), width, 26);
    const SkRRect shape = capsule(button);
    fill(c, shape, on ? opacity(green, 0.18f) : white(0.05f));
    stroke(c, shape, on ? opacity(green, 0.6f) : white(0.1f), 1);
    glowDot(c, {button.left() + 13, button.centerY()}, 6, on ? green : white(0.18f), on ? 4 : 0);
    label(c, "Gabinet", button.left() + 21, button, 11, 0, on ? white() : white(0.55f));
    ui.tap("organ.cabinet", button, [this] { model_.toggleOrganCabinet(); });
  }
  // HStack(spacing: 10) { rotor; HStack(spacing: 6) { Brake; Slow; Fast } }
  const float bodyTop = header.bottom() + 8;
  const float bodyHeight = std::max(1.0f, inner.bottom() - bodyTop);
  const float side = std::min(bodyHeight, inner.width() * 0.45f);
  const SkRect disc = SkRect::MakeXYWH(inner.left(), bodyTop + (bodyHeight - side) / 2, side, side);
  rotor(c, ui, disc, accent);
  const float buttonsLeft = disc.right() + 10;
  const float buttonWidth = (inner.right() - buttonsLeft - 12) / 3;
  for (int index = 0; index < 3; ++index) {
    const SkRect button = SkRect::MakeXYWH(buttonsLeft + static_cast<float>(index) * (buttonWidth + 6), bodyTop, buttonWidth, bodyHeight);
    const bool selected = speed == index;
    const Color color = hex(kSpeedColors[index]);
    const SkRRect shape = rounded(button, 10);
    if (selected) fillVertical(c, shape, {opacity(color, 0.32f), opacity(color, 0.08f)});
    else fillVertical(c, shape, {white(0.06f), white(0.02f)});
    stroke(c, shape, selected ? opacity(color, 0.7f) : white(0.08f), 1);
    // VStack(spacing: 6) { traço 22 x 3; nome 13 }
    const float stack = 3 + 6 + lineHeight(13);
    const float y = button.centerY() - stack / 2;
    const SkRRect bar = capsule(SkRect::MakeXYWH(button.centerX() - 11, y, 22, 3));
    if (selected) shadow(c, bar, color, 5);
    fill(c, bar, selected ? color : white(0.12f));
    TextStyle name;
    name.size = 13;
    name.minScale = 0.6f;
    name.color = selected ? white() : white(0.5f);
    text(c, kSpeedNames[index], SkRect::MakeXYWH(button.left() + 2, y + 9, button.width() - 4, lineHeight(13)), name);
    ui.tap("organ.speed." + std::to_string(index), button, [this, index] {
      auto next = model_.organRotary();
      next.speed = index;
      model_.setOrganRotary(next);
    });
  }
}

void OrganScreen::rotor(SkCanvas& c, Ui& ui, const SkRect& r, Color tint) {
  // BronzeLeslieRotor: corneta e tambor giram na velocidade do Leslie, com a aceleração do Organ.
  const auto rotary = model_.organRotary();
  const double target = rotary.speed == 2 ? rotary.fastHz : rotary.speed == 1 ? rotary.slowHz : 0;
  clock_.advance(ui.time(), target, rotary.rampSeconds);
  if (target != 0 || clock_.speed >= 0.01) ui.animate(r, 2, 2);
  const float radius = std::min(r.width(), r.height()) / 2;
  const SkPoint center{r.centerX(), r.centerY()};
  const SkRect discRect = SkRect::MakeXYWH(center.x() - radius, center.y() - radius, radius * 2, radius * 2);
  fillRadial(c, SkRRect::MakeOval(discRect), center, radius, {{hex(0x1c2029), 0}, {hex(0x07080c), 1}});
  stroke(c, SkRRect::MakeOval(discRect.makeInset(0.5f, 0.5f)), white(0.08f), 1);
  const bool cabinet = model_.organCabinetEnabled();
  // Tambor (gira mais devagar, em sentido contrário).
  c.save();
  c.translate(center.x(), center.y());
  c.rotate(static_cast<float>(-clock_.drum * 360.0));
  for (int k = 0; k < 2; ++k) {
    const float mid = static_cast<float>(k) * kPi;
    const float start = (mid - 0.55f) * 180 / kPi, sweep = 1.1f * 180 / kPi;
    const float outer = radius * 0.9f, innerRadius = radius * 0.66f;
    SkPathBuilder wedge;
    wedge.arcTo(SkRect::MakeLTRB(-outer, -outer, outer, outer), start, sweep, true);
    wedge.arcTo(SkRect::MakeLTRB(-innerRadius, -innerRadius, innerRadius, innerRadius), start + sweep, -sweep, false);
    wedge.close();
    fill(c, wedge.detach(), white(cabinet ? 0.13f : 0.07f));
  }
  c.restore();
  // Corneta.
  c.save();
  c.translate(center.x(), center.y());
  c.rotate(static_cast<float>(clock_.horn * 360.0));
  SkPathBuilder bellBuilder;
  bellBuilder.moveTo(-radius * 0.05f, 0);
  bellBuilder.lineTo(-radius * 0.2f, -radius * 0.56f);
  bellBuilder.quadTo(0, -radius * 0.64f, radius * 0.2f, -radius * 0.56f);
  bellBuilder.lineTo(radius * 0.05f, 0);
  bellBuilder.close();
  const SkPath bell = bellBuilder.detach();
  const SkRRect stem = SkRRect::MakeRectXY(SkRect::MakeXYWH(-radius * 0.06f, 0, radius * 0.12f, radius * 0.3f), radius * 0.04f, radius * 0.04f);
  shadow(c, bell, opacity(tint, 0.8f), radius * 0.08f);
  shadow(c, stem, opacity(tint, 0.8f), radius * 0.08f);
  fillGradient(c, bell, {0, -radius * 0.6f}, {0, 0}, {{tint, 0}, {opacity(tint, 0.35f), 1}});
  fill(c, stem, opacity(tint, 0.35f));
  c.restore();
  const SkRRect hub = SkRRect::MakeOval(SkRect::MakeXYWH(center.x() - radius * 0.1f, center.y() - radius * 0.1f, radius * 0.2f, radius * 0.2f));
  fill(c, hub, hex(0x2c303a));
  stroke(c, hub, white(0.15f), 1);
}

void OrganScreen::rotaryKnob(SkCanvas& c, Ui& ui, const SkRect& r, int which) {
  struct Knob { const char* title; ParamDef definition; Color tint; double multiplier; };
  static const Knob knobs[4] = {
      {"Slow", ParamDef("Slow", 0.2, 2, 1.12, ParamDef::Unit::hertz), hex(0xffd25a), 1},
      {"Fast", ParamDef("Fast", 2, 10, 10, ParamDef::Unit::hertz), hex(0xff8a3c), 1},
      {"Acceleration", ParamDef("Acceleration", 100, 10000, 1200, ParamDef::Unit::milliseconds), hex(0xb18cff), 1000},
      {"Depth", ParamDef("Depth", 0, 1, 1, ParamDef::Unit::percent), hex(0x5ee8c0), 1},
  };
  const Knob& knob = knobs[which];
  const auto rotary = model_.organRotary();
  const double raw = (which == 0 ? rotary.slowHz : which == 1 ? rotary.fastHz : which == 2 ? rotary.rampSeconds : rotary.depth) * knob.multiplier;
  encoderTile(c, r);
  // VStack(spacing: 6) { LED + NOME (20); Spacer; encoder; Spacer } .padding(8); o anel cabe na altura menos 38.
  const float header = 20;
  const float ring = std::max(1.0f, std::min(r.height() - header - 18, r.width() - 10));
  const float spare = (r.height() - 16) - (header + 18 + ring);
  const float headerTop = r.top() + 8 + std::min(0.0f, spare / 2);
  const std::string upper = juce::String(knob.title).toUpperCase().toStdString();
  const float titleWidth = std::min(textWidth(upper, 10, 1.2f), r.width() - 26);
  const float rowLeft = r.centerX() - (5 + 5 + titleWidth) / 2;
  const SkRect row = SkRect::MakeXYWH(rowLeft, headerTop, 10 + titleWidth, header);
  glowDot(c, {rowLeft + 2.5f, row.centerY()}, 5, knob.tint, 3);
  TextStyle title;
  title.size = 10;
  title.tracking = 1.2f;
  title.color = white(0.6f);
  title.minScale = 0.6f;
  title.align = Align::leading;
  text(c, upper, SkRect::MakeXYWH(rowLeft + 10, headerTop, titleWidth + 4, header), title);

  ParameterCard card;
  card.id = "organ.rotary." + std::to_string(which);
  card.learn = std::string("rotaryParam:0:") + knob.title;
  card.title = knob.title;
  card.text = knob.definition.text(raw);
  card.value = std::clamp(knob.definition.normalized(raw), 0.0, 1.0);
  card.tint = knob.tint;
  card.definition = knob.definition;
  const ParamDef definition = knob.definition;
  const double multiplier = knob.multiplier;
  card.change = [this, which, definition, multiplier](double n) {
    auto next = model_.organRotary();
    const double value = definition.value(n) / multiplier;
    if (which == 0) next.slowHz = value;
    else if (which == 1) next.fastHz = value;
    else if (which == 2) next.rampSeconds = value;
    else next.depth = value;
    model_.setOrganRotary(next);
  };
  const SkRect knobRect = SkRect::MakeXYWH(r.centerX() - ring / 2, r.top() + 8 + 32 + spare / 2, ring, ring);
  cardEncoder(c, ui, knobRect, card, focus_, host_.openKnob);
}

// MARK: Drawbars

void OrganScreen::drawbarConsole(SkCanvas& c, Ui& ui, const SkRect& r) {
  const Color amber = hex(kAmber);
  const SkRect inner = inset(editor::effectSurface(c, r, amber, 0x2a2116), 12);
  const auto positions = model_.organDrawbars(editingLower_);
  // Cabeçalho: DRAWBARS à esquerda, UPPER/LOWER no centro, Map Keyboard e o registro à direita.
  // Janela estreita (o mesmo tightHeader do iPad): tudo menor, e as abas saem do centro se o lado
  // direito precisar do lugar, para nada ficar um em cima do outro.
  const SkRect header = SkRect::MakeXYWH(inner.left(), inner.top(), inner.width(), 28);
  const bool tight = inner.width() < 666;
  const float edge = tight ? 8 : 12;
  const float registrationSize = tight ? 13 : 15, registrationTracking = tight ? 1 : 2;
  const float mapSize = tight ? 10 : 11;
  // O registro "88 8000 000" no mostrador âmbar.
  std::string digits;
  for (int i = 0; i < 9; ++i) {
    if (i == 2 || i == 6) digits += ' ';
    digits += static_cast<char>('0' + positions[static_cast<std::size_t>(i)]);
  }
  float registrationWidth = 0;
  {
    FaceScope mono(Face::monoSemibold);
    registrationWidth = edge * 2 + textWidth(digits, registrationSize, registrationTracking);
    const SkRect display = SkRect::MakeXYWH(header.right() - registrationWidth, header.top(), registrationWidth, 28);
    fill(c, capsule(display), black(0.55f));
    stroke(c, capsule(display), white(0.08f), 1);
    TextStyle style;
    style.size = registrationSize;
    style.tracking = registrationTracking;
    style.color = amber;
    style.shadowColor = opacity(amber, 0.6f);
    style.shadowRadius = 4;
    text(c, digits, display.makeInset(edge, 0), style);
  }
  const Color tint = hex(0x5ec8ff);
  const float mapWidth = edge + 14 + 6 + textWidth("Map Keyboard", mapSize) + edge;
  const SkRect map = SkRect::MakeXYWH(header.right() - registrationWidth - (tight ? 6 : 10) - mapWidth, header.top(), mapWidth, 28);
  fill(c, capsule(map), opacity(tint, 0.12f));
  stroke(c, capsule(map), opacity(tint, 0.55f), 1);
  drawIcon(c, Icon::pianokeys, {map.left() + edge + 7, map.centerY()}, 12, white(0.85f));
  label(c, "Map Keyboard", map.left() + edge + 14 + 6, map, mapSize, 0, white(0.85f));
  ui.tap("organ.mapKeyboard", map, [this] { mappingKeyboard_ = true; });

  glowDot(c, {inner.left() + 3, header.centerY()}, 6, amber, 4);
  label(c, "DRAWBARS", inner.left() + 14, header, tight ? 10 : 11, tight ? 1.0f : 1.6f, white(0.65f));
  const float tabWidth = tight ? 84 : 112, tabGap = tight ? 4 : 8;
  const float tabsLeft = std::min(header.centerX() - tabWidth - tabGap / 2, map.left() - 8 - tabWidth * 2 - tabGap);
  for (int tab = 0; tab < 2; ++tab) {
    const bool lower = tab == 1;
    const bool selected = editingLower_ == lower;
    const SkRect button = SkRect::MakeXYWH(tabsLeft + static_cast<float>(tab) * (tabWidth + tabGap), header.top(), tabWidth, 28);
    const SkRRect shape = capsule(button);
    fill(c, shape, selected ? opacity(amber, 0.2f) : white(0.05f));
    stroke(c, shape, selected ? opacity(amber, 0.7f) : white(0.1f), 1);
    const std::string name = lower ? "LOWER" : "UPPER";
    const float width = 6 + 6 + textWidth(name, 12, 1.4f);
    const float x = button.centerX() - width / 2;
    glowDot(c, {x + 3, button.centerY()}, 6, selected ? amber : white(0.18f), selected ? 3 : 0);
    label(c, name, x + 12, button, 12, 1.4f, selected ? white() : white(0.5f));
    ui.tap(std::string("organ.manualTab.") + name, button, [this, lower] { editingLower_ = lower; });
  }
  // HStack(spacing: 8) com os nove drawbars.
  const float top = header.bottom() + 10;
  const float width = (inner.width() - 8 * 8) / 9;
  for (int index = 0; index < 9; ++index)
    drawbar(c, ui, SkRect::MakeXYWH(inner.left() + static_cast<float>(index) * (width + 8), top, width, std::max(1.0f, inner.bottom() - top)), index,
            positions[static_cast<std::size_t>(index)]);
}

void OrganScreen::drawbar(SkCanvas& c, Ui& ui, const SkRect& r, int index, int position) {
  // Famílias do B3: marrons (subharmônicos), brancos (oitavas) e pretos (quintas e terças).
  const int family = index < 2 ? 0 : (index == 4 || index == 6 || index == 7) ? 2 : 1;
  const Color grip = hex(std::array<std::uint32_t, 3>{0x7a3424, 0xe9e1d2, 0x1d1c21}[static_cast<std::size_t>(family)]);
  const Color accent = hex(std::array<std::uint32_t, 3>{0xff8a4c, 0xffd27a, 0x7fd8ff}[static_cast<std::size_t>(family)]);
  encoderTile(c, r);
  const SkRect content = pad(r, 10, 2, 10, 2);
  // VStack(spacing: 6) { VStack(spacing: 1) { pés 15; harmônico 8 }; trilho; número 20 }
  TextStyle footage;
  footage.size = 15;
  footage.minScale = 0.6f;
  text(c, kFootage[index], SkRect::MakeXYWH(content.left(), content.top(), content.width(), lineHeight(15)), footage);
  TextStyle harmonic;
  harmonic.size = 8;
  harmonic.tracking = 1;
  harmonic.minScale = 0.6f;
  harmonic.color = opacity(accent, 0.75f);
  text(c, kHarmonic[index], SkRect::MakeXYWH(content.left(), content.top() + lineHeight(15) + 1, content.width(), lineHeight(8)), harmonic);
  const float labels = lineHeight(15) + 1 + lineHeight(8);
  const float stageHeight = lineHeight(20);
  const SkRect track = SkRect::MakeXYWH(content.left(), content.top() + labels + 6, content.width(),
                                        std::max(1.0f, content.height() - labels - stageHeight - 12));
  TextStyle stage;
  stage.size = 20;
  stage.color = position == 0 ? white(0.3f) : accent;
  if (position > 0) {
    stage.shadowColor = opacity(accent, 0.6f);
    stage.shadowRadius = 4;
  }
  text(c, std::to_string(position), SkRect::MakeXYWH(content.left(), content.bottom() - stageHeight, content.width(), stageHeight), stage);

  const float h = track.height(), w = track.width();
  const float handle = std::min(h * 0.2f, 46.0f);
  const float travel = std::max(1.0f, h - handle);
  const float amount = static_cast<float>(position) / 8;
  const float slot = std::min(w * 0.28f, 20.0f);
  const float gripWidth = std::min(w * 0.82f, slot * 3);
  const float midX = track.centerX();
  // Marcas dos oito degraus dos dois lados do trilho (acesas até a posição).
  for (int s = 0; s <= 8; ++s) {
    const float y = track.top() + handle / 2 + travel * static_cast<float>(s) / 8;
    const bool on = s > 0 && s <= position;
    const float innerOffset = slot / 2 + 4, outerOffset = innerOffset + (s % 4 == 0 ? 9 : 6);
    for (float side : {-1.0f, 1.0f})
      line(c, {midX + side * innerOffset, y}, {midX + side * outerOffset, y}, on ? accent : white(0.14f), on ? 2 : 1.2f);
  }
  const SkRRect groove = capsule(SkRect::MakeXYWH(midX - slot / 2, track.top(), slot, h));
  fill(c, groove, black(0.65f));
  stroke(c, groove, white(0.07f), 1);
  {
    const float fillWidth = slot * 0.42f;
    const SkRRect bar = capsule(SkRect::MakeXYWH(midX - fillWidth / 2, track.top() + 2, fillWidth, std::max(fillWidth, handle / 2 + amount * travel)));
    const float alpha = position > 0 ? 1.0f : 0.25f;
    if (position > 0) shadowVertical(c, bar, {{opacity(accent, 0.2f * 0.8f), 0}, {opacity(accent, 0.8f), 1}}, 5);
    fillVertical(c, bar, {opacity(accent, 0.2f * alpha), opacity(accent, alpha)});
  }
  {
    const SkRect knob = SkRect::MakeXYWH(midX - gripWidth / 2, track.top() + amount * travel, gripWidth, handle);
    const SkRRect shape = rounded(knob, 8);
    shadow(c, shape, black(0.6f), 4, 0, 3);
    fillVertical(c, shape, {grip, opacity(grip, 0.7f)});
    fill(c, SkRect::MakeXYWH(knob.left() + 4, knob.top(), knob.width() - 8, 1), white(family == 1 ? 0.7f : 0.3f));
    const SkRRect light = capsule(SkRect::MakeXYWH(knob.centerX() - gripWidth * 0.275f, knob.centerY() - 1.5f, gripWidth * 0.55f, 3));
    shadow(c, light, accent, 4);
    fill(c, light, accent);
    stroke(c, shape, black(0.6f), 1);
  }
  // Arrastar move o drawbar em oitavos (o mais perto do ponteiro).
  const bool lower = editingLower_;
  ui.drag(std::string("organ.drawbar.") + (lower ? "lower." : "upper.") + std::to_string(index), track,
          [this, lower, index, top = track.top(), handle, travel](const DragInfo& info) {
            if (info.phase == DragPhase::ended) return;
            const double normalized = std::clamp(static_cast<double>((info.location.y() - top - handle / 2) / travel), 0.0, 1.0);
            const int next = static_cast<int>(std::lround(normalized * 8));
            if (next != model_.organDrawbars(lower)[static_cast<std::size_t>(index)]) model_.setOrganDrawbar(lower, index, next);
          });
}

// MARK: Manuais

void OrganScreen::manuals(SkCanvas& c, Ui& ui, const SkRect& r) {
  // Dois teclados de cinco oitavas, um em cima do outro, num móvel de madeira com as laterais do órgão.
  const SkRRect cabinet = rounded(r, 12);
  c.save();
  c.clipRRect(cabinet, true);
  fillVertical(c, cabinet, {hex(0x3a2113), hex(0x1c0f07)});
  const SkRect inner = inset(r, 6);
  for (int side = 0; side < 2; ++side) {
    const SkRect cheek = SkRect::MakeXYWH(side == 0 ? inner.left() : inner.right() - 26, inner.top(), 26, inner.height());
    const SkRRect shape = rounded(cheek, 6);
    const SkPoint from{side == 0 ? cheek.left() : cheek.right(), cheek.centerY()};
    const SkPoint to{side == 0 ? cheek.right() : cheek.left(), cheek.centerY()};
    fillGradient(c, shape, from, to, {{hex(0x6b3c22), 0}, {hex(0x4a2814), 0.5f}, {hex(0x2b170b), 1}});
    stroke(c, shape, black(0.5f), 1);
  }
  const SkRect keys = SkRect::MakeLTRB(inner.left() + 26, inner.top(), inner.right() - 26, inner.bottom());
  const float half = keys.height() / 2;
  manual(c, ui, SkRect::MakeXYWH(keys.left(), keys.top(), keys.width(), half), false);
  manual(c, ui, SkRect::MakeXYWH(keys.left(), keys.top() + half, keys.width(), half), true);
  stroke(c, cabinet, hex(kAmber, 0.18f), 1);
  c.restore();
}

void OrganScreen::manual(SkCanvas& c, Ui& ui, const SkRect& r, bool lower) {
  // A régua de madeira com o nome e, embaixo, as teclas (tocam como o dispositivo do manual).
  const Color amber = hex(kAmber);
  const SkRect rail = SkRect::MakeXYWH(r.left(), r.top(), r.width(), 18);
  vertical(c, rail, {{hex(0x5a321b), 0}, {hex(0x2e180b), 1}});
  fill(c, SkRect::MakeXYWH(rail.left(), rail.bottom() - 1, rail.width(), 1), black(0.7f));
  glowDot(c, {rail.left() + 12.5f, rail.centerY()}, 5, amber, 3);
  label(c, lower ? "LOWER" : "UPPER", rail.left() + 21, rail, 9, 2, opacity(amber, 0.8f));

  const SkRect area = SkRect::MakeLTRB(r.left(), rail.bottom(), r.right(), r.bottom());
  int whiteCount = 0;
  for (int note = kFirstNote; note <= kLastNote; ++note) if (!isBlack(note)) ++whiteCount;
  const float whiteWidth = area.width() / static_cast<float>(whiteCount);
  const float blackWidth = whiteWidth * 0.62f, blackHeight = area.height() * 0.62f;
  std::vector<std::pair<int, SkRect>> whites, blacks;
  int whiteIndex = 0;
  for (int note = kFirstNote; note <= kLastNote; ++note) {
    if (isBlack(note)) {
      blacks.push_back({note, SkRect::MakeXYWH(area.left() + static_cast<float>(whiteIndex) * whiteWidth - blackWidth / 2, area.top(), blackWidth, blackHeight)});
    } else {
      whites.push_back({note, SkRect::MakeXYWH(area.left() + static_cast<float>(whiteIndex) * whiteWidth, area.top(), whiteWidth, area.height())});
      ++whiteIndex;
    }
  }
  const auto& mouse = mouseNotes_[lower ? 1 : 0];
  const auto& midi = model_.midiKeyboardNotes();
  auto held = [&](int note) { return (mouse && *mouse == note) || (!lower && midi.count(note) > 0); };

  // Teclas de órgão: marfim com a frente reta ("waterfall") e pretas brilhantes; tocada fica laranja fogo.
  const SkRRect board = rounded(area, 2);
  c.save();
  c.clipRRect(board, true);
  fill(c, area, hex(0x120a06));
  for (const auto& [note, key] : whites) {
    const bool down = held(note);
    const SkRect body = key.makeInset(0.6f, 0);
    if (down) vertical(c, body, {{hex(0xffd54a), 0}, {hex(0xff6a00), 0.6f}, {hex(0xff4300), 1}});
    else vertical(c, body, {{hex(0xcfc4ad), 0}, {hex(0xf3ecdc), 0.12f}, {hex(0xfbf6ea), 0.8f}, {hex(0xe2d7bf), 1}});
    const float frontHeight = std::max(4.0f, body.height() * 0.07f);
    const SkRect front = SkRect::MakeXYWH(body.left(), body.bottom() - frontHeight, body.width(), frontHeight);
    if (down) vertical(c, front, {{hex(0xd84a00), 0}, {hex(0xa83200), 1}});
    else vertical(c, front, {{hex(0xd8ccb2), 0}, {hex(0xb5a888), 1}});
    fill(c, SkRect::MakeXYWH(key.right() - 0.6f, key.top(), 1.2f, key.height()), hex(0x2a1a10, 0.85f));
    if (note % 12 == 0) {
      FaceScope mono(Face::monoBold);
      TextStyle name;
      name.size = 8;
      name.align = Align::leading;
      name.color = down ? hex(0x3a1000) : hex(0x6b5a44, 0.8f);
      const float labelTop = key.bottom() - std::max(4.0f, key.height() * 0.07f) - 12;
      text(c, "C" + std::to_string(note / 12 - 2), SkRect::MakeXYWH(key.left() + 2.5f, labelTop, key.width(), lineHeight(8)), name);
    }
  }
  // Sombra do frontal de madeira sobre as teclas.
  vertical(c, SkRect::MakeXYWH(area.left(), area.top(), area.width(), std::min(9.0f, area.height() * 0.1f)), {{black(0.6f), 0}, {black(0), 1}});
  for (const auto& [note, key] : blacks) {
    const bool down = held(note);
    const SkRect body = key.makeInset(0.4f, 0);
    const SkVector radii[4] = {{0, 0}, {0, 0}, {1.5f, 1.5f}, {1.5f, 1.5f}};
    SkRRect shape;
    shape.setRectRadii(body, radii);
    shadow(c, shape, down ? hex(0xff5a00, 0.9f) : black(0.7f), down ? 10 : 3, 0, down ? 0 : 2);
    fill(c, shape, hex(down ? 0xff6a00 : 0x0c0c0e));
    c.save();
    c.clipRRect(shape, true);
    if (down) {
      vertical(c, body, {{hex(0xffd54a), 0}, {hex(0xff6a00), 0.55f}, {hex(0xd61f0a), 1}});
    } else {
      vertical(c, body, {{hex(0x2a2a2f), 0}, {hex(0x101013), 0.75f}, {hex(0x050506), 1}});
      const SkRect front = SkRect::MakeXYWH(body.left(), body.bottom() - body.height() * 0.12f, body.width(), body.height() * 0.12f);
      vertical(c, front, {{white(0.14f), 0}, {white(0.04f), 1}});
    }
    fill(c, SkRect::MakeXYWH(body.left() + body.width() * 0.2f, body.top() + 3, std::max(1.0f, body.width() * 0.12f), body.height() * 0.7f),
         white(down ? 0.35f : 0.16f));
    c.restore();
  }
  c.restore();
  // O Upper mostra as notas do teclado MIDI: a área é refeita quando chega nota.
  if (!lower) {
    drawnMidiNotes_ = midi;
    ui.markLive(area, [this] { return model_.midiKeyboardNotes() != drawnMidiNotes_; });
  }

  // Mouse: a nota embaixo do ponteiro; arrastar passa de tecla em tecla. Velocity pela altura do toque.
  ui.drag(lower ? "organ.manual.lower" : "organ.manual.upper", area, [this, lower, whites, blacks](const DragInfo& info) {
    auto& current = mouseNotes_[lower ? 1 : 0];
    if (info.phase == DragPhase::ended) {
      if (current) model_.setOrganManualNote(lower, *current, false, 0);
      current.reset();
      return;
    }
    std::optional<std::pair<int, SkRect>> hit;
    for (const auto& entry : blacks) if (entry.second.contains(info.location.x(), info.location.y())) { hit = entry; break; }
    if (!hit) for (const auto& entry : whites) if (entry.second.contains(info.location.x(), info.location.y())) { hit = entry; break; }
    const std::optional<int> next = hit ? std::optional<int>(hit->first) : std::nullopt;
    if (next == current) return;
    if (current) model_.setOrganManualNote(lower, *current, false, 0);
    current = next;
    if (hit) {
      const float ratio = std::clamp((info.location.y() - hit->second.top()) / std::max(1.0f, hit->second.height()), 0.0f, 1.0f);
      model_.setOrganManualNote(lower, hit->first, true, std::clamp(static_cast<int>(std::lround(1 + ratio * 126)), 1, 127));
    }
  });
}

// MARK: Map Keyboard

void OrganScreen::mapKeyboard(SkCanvas& c, Ui& ui, SkSize size) {
  // BronzeOrganMapKeyboardDialog: qual dispositivo toca o Upper e qual toca o Lower (Padrão = o do módulo).
  const auto frame = editDialog(c, ui, size, "Map Keyboard", 320);
  std::vector<std::string> choices{"Padr\xC3\xA3o"};
  for (int slot = 0; slot < 3; ++slot)
    choices.push_back("MIDI " + std::to_string(slot + 1) + " \xC2\xB7 " + (host_.midiSlotName ? host_.midiSlotName(slot) : std::string("Nenhum")));
  float y = frame.content.top();
  for (int row = 0; row < 2; ++row) {
    const bool lower = row == 1;
    const int input = model_.organManualInput(lower);
    const int index = input >= 0 && input <= 2 ? input + 1 : 0;
    // VStack(alignment: .leading, spacing: 4) { legenda 12 secundária; menu (44) }.padding(6)
    const float height = 6 + lineHeight(12) + 4 + 44 + 6;
    const SkRect box = SkRect::MakeXYWH(frame.content.left(), y, frame.content.width(), height);
    fill(c, rounded(box, theme::buttonCornerRadius), hex(0x2B3142, 0.76f));
    TextStyle caption;
    caption.size = 12;
    caption.align = Align::leading;
    caption.color = theme::secondary();
    text(c, std::string("Dispositivo do ") + (lower ? "LOWER" : "UPPER"), SkRect::MakeXYWH(box.left() + 6, box.top() + 6, box.width() - 12, lineHeight(12)),
         caption);
    stableMenu(c, ui, lower ? "organ.map.lower" : "organ.map.upper", SkRect::MakeXYWH(box.left() + 6, box.top() + 6 + lineHeight(12) + 4, box.width() - 12, 44),
               choices[static_cast<std::size_t>(index)], choices, index,
               [this, lower](int selected) {
                 const int value = selected == 0 ? -2 : selected - 1;
                 if (lower) model_.setOrganManualInputs(model_.organManualInput(false), value);
                 else model_.setOrganManualInputs(value, model_.organManualInput(true));
               },
               host_.openMenu, true, false);
    y += height + 12;
  }
  configActionButton(c, ui, "organ.map.back", frame.actions, "Voltar", [this] { mappingKeyboard_ = false; }, ConfigAction::back);
}

}  // namespace bk
