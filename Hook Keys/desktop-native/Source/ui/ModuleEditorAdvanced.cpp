// Telas avançadas do Settings do módulo: o filtro (BronzeNativeToneEditor, botão Envelope do Cutoff),
// Velocity e Amp (BronzeNativeVelocityEditor), Glide Settings e Mod (BronzeNativePerformanceEditor)
// e o diálogo da intensidade da modulação (BronzeModulationIntensityDialog).

#include "ui/ModuleEditor.h"
#include "ui/EditorKit.h"

#include "include/core/SkPathBuilder.h"
#include "include/effects/SkDashPathEffect.h"

#include <array>

namespace bk {

namespace {

using namespace editor;

const std::vector<int> kGrid{0, 32, 64, 96, 127};
const std::array<std::vector<int>, 3> kCurves{{{0, 16, 44, 84, 127}, {0, 32, 64, 96, 127}, {0, 52, 84, 108, 127}}};
const char* const kModeNames[] = {"Soft", "Middle", "Hard", "Fixed", "User", "Global"};
const char* const kModulationNames[] = {"User", "LFO", "Tremolo", "Pan", "Wheel Rotary"};
constexpr int kGlobalMode = 5;

// BronzeToneParameter: Cutoff, Gain, Attack, Decay, Sustain, Release e Depth (a ordem de "values").
const ParamDef kTone[7] = {{"Cutoff", 20, 20000, 20000, ParamDef::Unit::frequency}, {"Gain", -36, 12, 0, ParamDef::Unit::decibels},
                           {"Attack", 0, 15000, 5, ParamDef::Unit::milliseconds},  {"Decay", 0, 25000, 200, ParamDef::Unit::milliseconds},
                           {"Sustain", 0, 1, 1, ParamDef::Unit::percent},          {"Release", 0, 25000, 200, ParamDef::Unit::milliseconds},
                           {"Depth", 0, 8, 4, ParamDef::Unit::octaves}};
const ParamDef kRate{"Rate", 0.1, 20, 6.85, ParamDef::Unit::hertz};
const ParamDef kIntensity{"Intensity", 0, 1, 1, ParamDef::Unit::percent};

Color secondary() { return Color{235 / 255.0f, 235 / 255.0f, 245 / 255.0f, 0.6f}; }

/// Uma lista de 5 pontos do JSON (curva, posições); nada se faltar.
std::optional<std::vector<int>> points(const juce::var& object, const char* key) {
  auto* items = object.getProperty(key, juce::var()).getArray();
  if (items == nullptr || items->size() != 5) return std::nullopt;
  std::vector<int> out;
  for (const auto& item : *items) out.push_back(std::clamp(static_cast<int>(item), 0, 127));
  return out;
}

juce::var list(const std::vector<int>& values) {
  juce::Array<juce::var> items;
  for (int value : values) items.add(value);
  return juce::var(items);
}

/// Cópia funda de um valor do JSON (listas novas; número e booleano como estão).
juce::var copyOf(const juce::var& value) {
  if (auto* items = value.getArray()) {
    juce::Array<juce::var> out;
    for (const auto& item : *items) out.add(copyOf(item));
    return juce::var(out);
  }
  if (value.isObject()) return juce::JSON::parse(juce::JSON::toString(value, true));
  return value;
}

std::optional<int> storedInt(const juce::var& object, const char* key) {
  const auto value = object.getProperty(key, juce::var());
  if (value.isVoid() || value.isUndefined()) return std::nullopt;
  return static_cast<int>(value);
}

/// BronzeVelocityInputs.moving: o ponto anda entre os vizinhos, sem cruzar.
std::vector<int> moving(std::optional<std::vector<int>> inputs, int point, int value) {
  auto next = inputs.value_or(kGrid);
  const int low = point == 0 ? 0 : next[static_cast<std::size_t>(point - 1)];
  const int high = point == 4 ? 127 : next[static_cast<std::size_t>(point + 1)];
  next[static_cast<std::size_t>(point)] = std::min(high, std::max(low, value));
  return next;
}

/// O modo mostrado: o salvo, senão uma das curvas prontas, Fixed (tudo igual) ou User.
int curveMode(std::optional<int> stored, const std::vector<int>& curve) {
  if (stored) return *stored;
  for (int i = 0; i < 3; ++i) if (kCurves[static_cast<std::size_t>(i)] == curve) return i;
  return std::all_of(curve.begin(), curve.end(), [&](int v) { return v == curve.front(); }) ? 3 : 4;
}

std::vector<double> toneValues(const juce::var& tone) {
  auto values = numbers(tone, "values");
  for (std::size_t i = values.size(); i < 7; ++i) values.push_back(kTone[i].initial);
  return values;
}

/// BronzeTone() padrão.
juce::var defaultTone() {
  auto* object = new juce::DynamicObject();
  object->setProperty("enabled", false);
  object->setProperty("type", 0);
  std::vector<double> values;
  for (const auto& definition : kTone) values.push_back(definition.initial);
  object->setProperty("values", arrayOf(values));
  object->setProperty("velocity", list({127, 127, 127, 127, 127}));
  object->setProperty("envelopeEnabled", false);
  return juce::var(object);
}

/// BronzeParameterDialSize: lado do knob conforme a área da página.
float dialSide(SkSize content) {
  return std::min({176.0f, std::max(40.0f, content.height() - 90), std::max(40.0f, content.width() / 5 - 48)});
}

/// Tamanho natural do BronzeNativeValueKnob (painel com padding 8).
SkSize valueKnobSize(const ParamDef& definition, double value, float side) {
  const float width = std::max({94.0f, side, textWidth(definition.name, 16), textWidth(definition.text(value), 14)});
  return SkSize::Make(width + 16, 8 + lineHeight(16) + 4 + side + 4 + lineHeight(14) + 8);
}

/// Texto de sistema (SF) 17, a fonte padrão do Text sem .font, com o tracking do corpo (-0.43).
constexpr float kBodyTracking = -0.43f;

void bodyText(SkCanvas& c, const std::string& value, const SkRect& box, Color color, Align align = Align::leading) {
  FaceScope system(Face::system);
  TextStyle style;
  style.size = 17;
  style.tracking = kBodyTracking;
  style.color = color;
  style.align = align;
  text(c, value, box, style);
}

float bodyWidth(const std::string& value) {
  FaceScope system(Face::system);
  return textWidth(value, 17, kBodyTracking);
}

}  // namespace

void ModuleEditor::openPerformance(int section) {
  performanceSection_ = section;
  page_ = Page::performance;
  sliderGrab_.reset();
}

// MARK: gráfico das curvas

void ModuleEditor::velocityGraph(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const std::vector<int>& curve,
                                 const std::vector<int>& inputs, Color tint, std::optional<int> ceiling,
                                 std::function<void(int, int, int)> change) {
  fill(c, rounded(r, 6), black(0.4f));
  const float width = std::max(1.0f, r.width() - 28), height = std::max(1.0f, r.height() - 28);
  const float left = r.left() + 14, top = r.top() + 14;
  SkPathBuilder grid;
  for (int i = 0; i <= 4; ++i) {
    const float x = left + width * static_cast<float>(i) / 4, y = top + height * static_cast<float>(i) / 4;
    grid.moveTo(x, top);
    grid.lineTo(x, top + height);
    grid.moveTo(left, y);
    grid.lineTo(left + width, y);
  }
  stroke(c, grid.detach(), white(0.15f), 1);
  auto position = [&](int i) {
    return SkPoint::Make(left + width * static_cast<float>(inputs[static_cast<std::size_t>(i)]) / 127,
                         top + height * (1 - static_cast<float>(curve[static_cast<std::size_t>(i)]) / 127));
  };
  SkPathBuilder path;
  for (int i = 0; i < 5; ++i) {
    if (i == 0) path.moveTo(position(i));
    else path.lineTo(position(i));
  }
  stroke(c, path.detach(), tint, 3);
  if (ceiling) {
    // O Limitador: linha laranja tracejada na altura do teto.
    const float y = top + height * (1 - static_cast<float>(*ceiling) / 127);
    SkPaint dash;
    dash.setAntiAlias(true);
    dash.setStyle(SkPaint::kStroke_Style);
    dash.setStrokeWidth(1);
    dash.setColor4f(swiftui::orange());
    const SkScalar intervals[] = {5, 4};
    dash.setPathEffect(SkDashPathEffect::Make(intervals, 0));
    c.drawLine(left, y, left + width, y, dash);
  }
  for (int i = 0; i < 5; ++i) {
    const SkPoint point = position(i);
    const SkRect dot = SkRect::MakeXYWH(point.x() - 10, point.y() - 10, 20, 20);
    fill(c, SkRRect::MakeOval(dot), tint);
    stroke(c, SkRRect::MakeOval(dot), white(), 2);
    // DragGesture(minimumDistance: 0): o ponto vai aonde o ponteiro está.
    ui.drag(id + ".point." + std::to_string(i), dot, [i, left, top, width, height, change](const DragInfo& info) {
      if (info.phase == DragPhase::ended || !change) return;
      const int value = std::clamp(static_cast<int>(std::lround(127 * (1 - (info.location.y() - top) / height))), 0, 127);
      const int input = static_cast<int>(std::lround(127 * (info.location.x() - left) / width));
      change(i, input, value);
    });
  }
}

// MARK: knob com valor

float ModuleEditor::valueKnob(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const ParamDef& definition, double value, float side,
                              std::function<void(double)> change, const std::string& learn) {
  const SkSize natural = valueKnobSize(definition, value, side);
  const SkRect panel = SkRect::MakeXYWH(r.centerX() - natural.width() / 2, r.centerY() - natural.height() / 2, natural.width(), natural.height());
  // BronzePanel: padding 8, fundo da tela e cantos de 8 (recortado).
  c.save();
  c.clipRRect(rounded(panel, 8), true);
  fill(c, panel, theme::surface());
  float y = panel.top() + 8;
  TextStyle title;
  title.size = 16;
  text(c, definition.name, SkRect::MakeXYWH(panel.left(), y, panel.width(), lineHeight(16)), title);
  y += lineHeight(16) + 4;
  const SkRect dial = SkRect::MakeXYWH(panel.centerX() - side / 2, y, side, side);
  const double normalized = clamp01(definition.normalized(value));
  dialFace(c, dial, normalized, theme::bronzeLight());
  y += side + 4;
  TextStyle valueStyle;
  valueStyle.size = 14;
  text(c, definition.text(value), SkRect::MakeXYWH(panel.left(), y, panel.width(), lineHeight(14)), valueStyle);
  c.restore();
  // BronzeDial: tocar abre o modal do knob com o slider e os botões.
  ui.tap(id, dial, [this, definition, normalized, change] {
    if (!host_.openKnob) return;
    auto focus = std::make_shared<KnobFocus>();
    focus->label = definition.name;
    focus->tint = theme::bronzeLight();
    focus->definition = definition;
    focus->step = 0.01;
    focus->read = [normalized] { return normalized; };
    focus->write = change;
    cardFocus_.focus = focus;
    cardFocus_.id = "valueKnob." + definition.name;
    host_.openKnob(focus);
  }, learnHold(learn));
  // O modal aberto por este knob acompanha o valor de cada quadro.
  if (auto focus = cardFocus_.focus.lock(); focus && cardFocus_.id == "valueKnob." + definition.name) focus->read = [normalized] { return normalized; };
  return natural.height();
}

// MARK: filtro (Velocity / Env-Filter)

void ModuleEditor::tonePage(SkCanvas& c, Ui& ui, const SkRect& r) {
  const int index = module_;
  const auto tone = model_.modulePart(index, AppModel::Part::tone);
  auto edit = [this, index](std::function<void(juce::DynamicObject&)> change) { model_.editModulePart(index, AppModel::Part::tone, change); };
  const SkRect inner = effectSurface(c, r, swiftui::cyan(), 0x12343d);
  float y = inner.top();
  // HStack(spacing: 5) { Velocity; Env-Filter }.frame(height: 28)
  const float tabWidth = (inner.width() - 5) / 2;
  const SkRect velocityTab = SkRect::MakeXYWH(inner.left(), y, tabWidth, 28);
  const SkRect filterTab = SkRect::MakeXYWH(inner.left() + tabWidth + 5, y, tabWidth, 28);
  configTab(c, ui, "editor.tone.tab.velocity", velocityTab, "Velocity", Palette::purple, toneTab_ == 0);
  ui.tap("editor.tone.tab.velocity", velocityTab, [this] { toneTab_ = 0; sliderGrab_.reset(); });
  configTab(c, ui, "editor.tone.tab.filter", filterTab, "Env-Filter", Palette::cyan, toneTab_ == 1);
  ui.tap("editor.tone.tab.filter", filterTab, [this] { toneTab_ = 1; sliderGrab_.reset(); });
  y += 28 + 6;
  const auto values = toneValues(tone);
  if (toneTab_ == 1) {
    // Tipos do filtro e ON/OFF do envelope; embaixo Cutoff e o envelope (Attack…Depth).
    const int type = static_cast<int>(number(tone, "type", 0));
    const bool envelopeOn = flag(tone, "envelopeEnabled", false);
    static const char* types[] = {"Lowpass 2", "Lowpass 4", "Highpass 2", "Highpass 4"};
    const float buttonWidth = (inner.width() - 4 * 4) / 5;
    for (int t = 0; t < 4; ++t) {
      DeckStyle style;
      style.palette = type == t ? Palette::green : Palette::grey;
      style.selected = type == t;
      deckButton(c, ui, std::string("editor.tone.type.") + types[t], SkRect::MakeXYWH(inner.left() + static_cast<float>(t) * (buttonWidth + 4), y, buttonWidth, 28),
                 types[t], style, [edit, t] { edit([t](juce::DynamicObject& o) { o.setProperty("type", t); }); });
    }
    DeckStyle onOff;
    onOff.palette = envelopeOn ? Palette::green : Palette::red;
    deckButton(c, ui, "editor.tone.envelope", SkRect::MakeXYWH(inner.left() + 4 * (buttonWidth + 4), y, buttonWidth, 28), envelopeOn ? "ON" : "OFF", onOff,
               [edit, envelopeOn] { edit([envelopeOn](juce::DynamicObject& o) { o.setProperty("envelopeEnabled", !envelopeOn); }); });
    y += 28 + 6;
    const int order[] = {0, 2, 3, 4, 5, 6};
    const float cardWidth = (inner.width() - 3 * 5) / 6;
    for (int i = 0; i < 6; ++i) {
      const int k = order[i];
      const auto& definition = kTone[k];
      const double current = values[static_cast<std::size_t>(k)];
      Card card;
      card.id = "editor.tone." + definition.name;
      card.learn = "tone:" + std::to_string(module_) + ":" + std::to_string(k);
      card.title = definition.name;
      card.text = definition.text(current);
      card.value = clamp01(definition.normalized(current));
      card.tint = k == 0 ? swiftui::cyan() : swiftui::purple();
      card.definition = definition;
      card.change = [edit, k, definition](double n) {
        edit([k, definition, n](juce::DynamicObject& o) {
          auto next = toneValues(juce::var(&o));
          next[static_cast<std::size_t>(k)] = definition.value(clamp01(n));
          o.setProperty("values", arrayOf(next));
        });
      };
      parameterCard(c, ui, SkRect::MakeLTRB(inner.left() + static_cast<float>(i) * (cardWidth + 3), y,
                                            inner.left() + static_cast<float>(i) * (cardWidth + 3) + cardWidth, inner.bottom()), card);
    }
    return;
  }
  // Velocity do filtro: os modos, a curva e o Cutoff mínimo com ON/OFF.
  auto velocity = points(tone, "velocity").value_or(std::vector<int>(5, 127));
  const int mode = curveMode(storedInt(tone, "velocityMode"), velocity);
  const float modeWidth = (inner.width() - 4 * 5) / 5;
  for (int m = 0; m < 5; ++m) {
    DeckStyle style;
    style.palette = Palette::purple;
    style.selected = mode == m;
    deckButton(c, ui, std::string("editor.tone.mode.") + kModeNames[m], SkRect::MakeXYWH(inner.left() + static_cast<float>(m) * (modeWidth + 5), y, modeWidth, 30),
               kModeNames[m], style, [edit, m] {
                 edit([m](juce::DynamicObject& o) {
                   const juce::var self(&o);
                   o.setProperty("velocityMode", m);
                   if (m < 3) o.setProperty("velocity", list(kCurves[static_cast<std::size_t>(m)]));
                   else if (m == 3) o.setProperty("velocity", list(std::vector<int>(5, static_cast<int>(number(self, "velocityFixedValue", 127)))));
                   else o.setProperty("velocity", list(points(self, "velocityUserCurve").value_or(kGrid)));
                   const auto userInputs = points(self, "velocityUserInputs");
                   if (m == 4 && userInputs) o.setProperty("velocityInputs", list(*userInputs));
                   else o.removeProperty("velocityInputs");
                 });
               });
  }
  y += 30 + 6;
  const float fixedRow = mode == 3 ? 28 + 6 : 0;
  const SkRect row = SkRect::MakeLTRB(inner.left(), y, inner.right(), inner.bottom() - fixedRow);
  const float column = std::min(150.0f, row.width() / 2);
  velocityGraph(c, ui, "editor.tone.graph", SkRect::MakeLTRB(row.left(), row.top(), row.right() - column - 8, row.bottom()), velocity,
                points(tone, "velocityInputs").value_or(kGrid), swiftui::purple(), std::nullopt, [edit, mode](int point, int input, int value) {
                  edit([point, input, value, mode](juce::DynamicObject& o) {
                    const juce::var self(&o);
                    // Fixed: arrastar qualquer ponto move a linha inteira, sem sair do Fixed.
                    if (mode == 3) {
                      o.setProperty("velocityFixedValue", value);
                      o.setProperty("velocity", list(std::vector<int>(5, value)));
                      o.removeProperty("velocityInputs");
                      return;
                    }
                    auto curve = points(self, "velocity").value_or(std::vector<int>(5, 127));
                    curve[static_cast<std::size_t>(point)] = value;
                    o.setProperty("velocity", list(curve));
                    o.setProperty("velocityMode", 4);
                    o.setProperty("velocityUserCurve", list(curve));
                    const auto inputs = moving(points(self, "velocityInputs"), point, input);
                    o.setProperty("velocityInputs", list(inputs));
                    o.setProperty("velocityUserInputs", list(inputs));
                  });
                });
  // VStack(spacing: 5) { Cutoff; ON/OFF (30) }.frame(maxWidth: 150)
  const double floorHz = number(tone, "velocityCutoffHz", 100);
  Card card;
  card.id = "editor.tone.velocityCutoff";
  card.title = "Cutoff";
  card.text = kTone[0].text(floorHz);
  card.value = clamp01(kTone[0].normalized(floorHz));
  card.tint = swiftui::cyan();
  card.definition = kTone[0];
  card.change = [edit](double n) {
    edit([n](juce::DynamicObject& o) {
      o.setProperty("velocityCutoffHz", kTone[0].value(clamp01(n)));
      if (!o.hasProperty("velocityEnabled")) o.setProperty("velocityEnabled", true);
    });
  };
  parameterCard(c, ui, SkRect::MakeLTRB(row.right() - column, row.top(), row.right(), row.bottom() - 30 - 5), card);
  const bool velocityOn = flag(tone, "velocityEnabled", true);
  DeckStyle onOff;
  onOff.palette = velocityOn ? Palette::green : Palette::red;
  deckButton(c, ui, "editor.tone.velocityEnabled", SkRect::MakeLTRB(row.right() - column, row.bottom() - 30, row.right(), row.bottom()), velocityOn ? "ON" : "OFF",
             onOff, [edit, velocityOn] { edit([velocityOn](juce::DynamicObject& o) { o.setProperty("velocityEnabled", !velocityOn); }); });
  if (mode == 3) {
    // HStack { Text("Fixed: N"); Slider(0...127, step 1) }.frame(height: 28)
    const SkRect fixed = SkRect::MakeLTRB(inner.left(), inner.bottom() - 28, inner.right(), inner.bottom());
    const std::string label = "Fixed: " + std::to_string(velocity[0]);
    const float labelWidth = bodyWidth(label);
    bodyText(c, label, SkRect::MakeXYWH(fixed.left(), fixed.top(), labelWidth + 2, fixed.height()), white());
    slider(c, ui, "editor.tone.fixed", SkRect::MakeLTRB(fixed.left() + labelWidth + 8, fixed.top(), fixed.right(), fixed.bottom()), velocity[0] / 127.0,
           systemAccent(), [edit](double n) {
             const int value = static_cast<int>(std::lround(clamp01(n) * 127));
             edit([value](juce::DynamicObject& o) {
               o.setProperty("velocityFixedValue", value);
               o.setProperty("velocity", list(std::vector<int>(5, value)));
             });
           });
  }
}

// MARK: Velocity e Amp

void ModuleEditor::velocityEditor(SkCanvas& c, Ui& ui, const SkRect& r, bool amp) {
  const int index = module_;
  const auto p = model_.performanceValue(index);
  const char* curveKey = amp ? "ampCurve" : "velocityCurve";
  const char* modeKey = amp ? "ampMode" : "velocityMode";
  const char* userKey = amp ? "ampUserCurve" : "velocityUserCurve";
  const char* fixedKey = amp ? "ampFixedValue" : "velocityFixedValue";
  const char* inputsKey = amp ? "ampInputs" : "velocityInputs";
  const char* userInputsKey = amp ? "ampUserInputs" : "velocityUserInputs";
  auto edit = [this, index](std::function<void(juce::DynamicObject&)> change) { model_.editPerformance(index, change); };
  // ampCurveValues: a curva do Amp some do JSON quando é a linear.
  auto setCurve = [amp, curveKey](juce::DynamicObject& o, const std::vector<int>& curve) {
    if (amp && curve == kGrid) o.removeProperty(curveKey);
    else o.setProperty(curveKey, list(curve));
  };
  const auto global = model_.globalVelocity();
  const bool isGlobal = !amp && storedInt(p, "velocityMode").value_or(-1) == kGlobalMode;
  const auto stored = points(p, curveKey).value_or(kGrid);
  const auto curve = isGlobal ? global.curve : stored;
  const auto inputs = isGlobal ? global.inputs.value_or(kGrid) : points(p, inputsKey).value_or(kGrid);
  const Color tint = amp ? swiftui::yellow() : swiftui::purple();
  const int mode = curveMode(storedInt(p, modeKey), curve);
  // Os modos: o Velocity tem o Global à direita do Fixed; o Amp fica com os cinco.
  const std::vector<int> order = amp ? std::vector<int>{0, 1, 2, 3, 4} : std::vector<int>{0, 1, 2, 3, kGlobalMode, 4};
  const float count = static_cast<float>(order.size());
  const float modeWidth = (r.width() - 5 * (count - 1)) / count;
  for (std::size_t i = 0; i < order.size(); ++i) {
    const int m = order[i];
    DeckStyle style;
    style.palette = amp ? Palette::yellow : Palette::purple;
    style.selected = mode == m;
    deckButton(c, ui, std::string(amp ? "editor.amp.mode." : "editor.velocity.mode.") + kModeNames[m],
               SkRect::MakeXYWH(r.left() + static_cast<float>(i) * (modeWidth + 5), r.top(), modeWidth, 30), kModeNames[m], style,
               [this, edit, setCurve, m, amp, mode, curve, global, modeKey, userKey, fixedKey, inputsKey, userInputsKey] {
                 if (!amp && m == kGlobalMode) {
                   // Primeira vez: a curva Global nasce da curva User deste módulo (ou da linear).
                   if (!global.saved) {
                     const auto p = model_.performanceValue(module_);
                     AppModel::GlobalVelocity first;
                     first.curve = mode == 4 ? curve : points(p, "velocityUserCurve").value_or(kGrid);
                     first.inputs = mode == 4 ? points(p, "velocityInputs") : points(p, "velocityUserInputs");
                     model_.setGlobalVelocity(first);
                   }
                   const auto now = model_.globalVelocity();
                   edit([now](juce::DynamicObject& o) {
                     o.setProperty("velocityMode", kGlobalMode);
                     o.setProperty("velocityCurve", list(now.curve));
                     if (now.inputs) o.setProperty("velocityInputs", list(*now.inputs));
                     else o.removeProperty("velocityInputs");
                   });
                   return;
                 }
                 edit([=](juce::DynamicObject& o) {
                   const juce::var self(&o);
                   o.setProperty(modeKey, m);
                   if (m < 3) setCurve(o, kCurves[static_cast<std::size_t>(m)]);
                   else if (m == 3) setCurve(o, std::vector<int>(5, static_cast<int>(number(self, fixedKey, 100))));
                   else setCurve(o, points(self, userKey).value_or(kGrid));
                   // Os pontos livres valem só no User; os outros modos usam a grade.
                   const auto userInputs = points(self, userInputsKey);
                   if (m == 4 && userInputs) o.setProperty(inputsKey, list(*userInputs));
                   else o.removeProperty(inputsKey);
                 });
               });
  }
  float y = r.top() + 30 + 5;
  const float graphHeight = std::max(90.0f, r.height() - (mode == 3 ? 75.0f : isGlobal ? 63.0f : 40.0f));
  const SkRect row = SkRect::MakeXYWH(r.left(), y, r.width(), graphHeight);
  const float column = r.width() * 0.18f;
  const int ceiling = static_cast<int>(number(p, "velocityCeiling", 127));
  velocityGraph(c, ui, amp ? "editor.amp.graph" : "editor.velocity.graph", SkRect::MakeLTRB(row.left(), row.top(), row.right() - column - 8, row.bottom()),
                curve, inputs, tint, amp ? std::nullopt : std::optional<int>(ceiling),
                [this, edit, setCurve, mode, isGlobal, global, curveKey, modeKey, userKey, fixedKey, inputsKey, userInputsKey](int point, int input, int value) {
                  if (mode == 3) {
                    edit([=](juce::DynamicObject& o) {
                      o.setProperty(fixedKey, value);
                      setCurve(o, std::vector<int>(5, value));
                      o.removeProperty(inputsKey);
                    });
                    return;
                  }
                  if (isGlobal) {
                    // Global: o ponto anda como no User, mas muda a curva de todos os módulos em Global.
                    auto next = model_.globalVelocity();
                    next.curve[static_cast<std::size_t>(point)] = value;
                    next.inputs = moving(next.inputs, point, input);
                    model_.setGlobalVelocity(next);
                    return;
                  }
                  edit([=](juce::DynamicObject& o) {
                    const juce::var self(&o);
                    auto next = points(self, curveKey).value_or(kGrid);
                    next[static_cast<std::size_t>(point)] = value;
                    setCurve(o, next);
                    o.setProperty(modeKey, 4);
                    o.setProperty(userKey, list(next));
                    const auto moved = moving(points(self, inputsKey), point, input);
                    o.setProperty(inputsKey, list(moved));
                    o.setProperty(userInputsKey, list(moved));
                  });
                });
  // A coluna da direita (18%), no meio da altura: Limitador ou a % do amplificador.
  const SkRect side = SkRect::MakeLTRB(row.right() - column, row.top(), row.right(), row.bottom());
  TextStyle label;
  label.size = 12;
  TextStyle big;
  big.size = 16;
  constexpr float sliderHeight = 31;
  if (amp) {
    const int depth = p.hasProperty("noSensDepth") ? static_cast<int>(number(p, "noSensDepth", 50)) : (flag(p, "noSens", false) ? 0 : 50);
    const std::string note = depth == 0 ? "Volume igual em qualquer toque" : "Volume segue o velocity";
    TextStyle small;
    small.size = 9;
    small.color = secondary();
    small.lines = 3;
    const float noteHeight = textHeight(note, 9, side.width(), 3);
    const float total = lineHeight(12) + 6 + sliderHeight + 6 + lineHeight(16) + 6 + noteHeight;
    float top = side.centerY() - total / 2;
    text(c, "Amplificador", SkRect::MakeXYWH(side.left(), top, side.width(), lineHeight(12)), label);
    top += lineHeight(12) + 6;
    slider(c, ui, "editor.amp.depth", SkRect::MakeXYWH(side.left(), top, side.width(), sliderHeight), depth / 100.0, swiftui::yellow(), [edit](double n) {
      const int value = static_cast<int>(std::lround(clamp01(n) * 100));
      // setVelocityDepth: 0 liga o No Sens; 50 (o padrão) não fica salvo.
      edit([value](juce::DynamicObject& o) {
        o.setProperty("noSens", value == 0);
        if (value == 0 || value == 50) o.removeProperty("noSensDepth");
        else o.setProperty("noSensDepth", value);
      });
    });
    top += sliderHeight + 6;
    text(c, std::to_string(depth) + "%", SkRect::MakeXYWH(side.left(), top, side.width(), lineHeight(16)), big);
    top += lineHeight(16) + 6;
    text(c, note, SkRect::MakeXYWH(side.left(), top, side.width(), noteHeight), small);
  } else {
    const float total = lineHeight(12) + 6 + sliderHeight + 6 + lineHeight(16);
    float top = side.centerY() - total / 2;
    text(c, "Limitador", SkRect::MakeXYWH(side.left(), top, side.width(), lineHeight(12)), label);
    top += lineHeight(12) + 6;
    slider(c, ui, "editor.velocity.ceiling", SkRect::MakeXYWH(side.left(), top, side.width(), sliderHeight), (ceiling - 1) / 126.0, systemAccent(),
           [edit](double n) {
             const int value = 1 + static_cast<int>(std::lround(clamp01(n) * 126));
             edit([value](juce::DynamicObject& o) { o.setProperty("velocityCeiling", value); });
           });
    top += sliderHeight + 6;
    text(c, std::to_string(ceiling), SkRect::MakeXYWH(side.left(), top, side.width(), lineHeight(16)), big);
  }
  y = row.bottom() + 5;
  if (isGlobal) {
    // Quem usa a curva Global agora.
    std::vector<std::string> users;
    for (int id : layout::moduleIDs)
      if (storedInt(model_.performanceValue(id), "velocityMode").value_or(-1) == kGlobalMode) users.push_back(std::to_string(layout::moduleNumber(id)));
    std::string joined;
    for (std::size_t i = 0; i < users.size(); ++i) joined += (i ? ", " : "") + users[i];
    TextStyle note;
    note.size = 10;
    note.color = secondary();
    note.minScale = 0.7f;
    text(c, std::string("Global: a mesma curva ") + (users.size() == 1 ? "no m\xC3\xB3" "dulo " : "nos m\xC3\xB3" "dulos ") + joined,
         SkRect::MakeXYWH(r.left(), y, r.width(), 18), note);
    y += 18 + 5;
  }
  if (mode == 3) {
    const SkRect fixed = SkRect::MakeXYWH(r.left(), y, r.width(), 30);
    const std::string text = "Fixed: " + std::to_string(curve[0]);
    const float labelWidth = bodyWidth(text);
    bodyText(c, text, SkRect::MakeXYWH(fixed.left(), fixed.top(), labelWidth + 2, fixed.height()), white());
    slider(c, ui, amp ? "editor.amp.fixed" : "editor.velocity.fixed", SkRect::MakeLTRB(fixed.left() + labelWidth + 8, fixed.top(), fixed.right(), fixed.bottom()),
           curve[0] / 127.0, systemAccent(), [edit, setCurve, fixedKey](double n) {
             const int value = static_cast<int>(std::lround(clamp01(n) * 127));
             edit([=](juce::DynamicObject& o) {
               o.setProperty(fixedKey, value);
               setCurve(o, std::vector<int>(5, value));
             });
           });
  }
}

// MARK: Glide Settings

void ModuleEditor::glidePage(SkCanvas& c, Ui& ui, const SkRect& r) {
  const int index = module_;
  const auto p = model_.performanceValue(index);
  const bool gate = flag(p, "glideVelocityGate", false);
  const bool inverted = flag(p, "glideVelocityInverted", false);
  const int threshold = std::clamp(static_cast<int>(number(p, "glideVelocityThreshold", 64)), 0, 127);
  auto edit = [this, index](std::function<void(juce::DynamicObject&)> change) { model_.editPerformance(index, change); };
  const SkRect inner = effectSurface(c, inset(r, 8), swiftui::cyan(), 0x12343d);
  // VStack(spacing: 8): botões (32), a barra, 0…127, o slider e a explicação.
  const float half = (inner.width() - 8) / 2;
  DeckStyle onOff;
  onOff.palette = gate ? Palette::green : Palette::red;
  deckButton(c, ui, "editor.glide.gate", SkRect::MakeXYWH(inner.left(), inner.top(), half, 32), gate ? "ON" : "OFF", onOff,
             [edit, gate] { edit([gate](juce::DynamicObject& o) { o.setProperty("glideVelocityGate", !gate); }); });
  DeckStyle invert;
  invert.palette = inverted ? Palette::green : Palette::grey;
  invert.selected = inverted;
  deckButton(c, ui, "editor.glide.invert", SkRect::MakeXYWH(inner.left() + half + 8, inner.top(), half, 32), "Inverter", invert,
             [edit, inverted] { edit([inverted](juce::DynamicObject& o) { o.setProperty("glideVelocityInverted", !inverted); }); });
  const std::string note = !gate ? "Desligado: o Glide atua em todas as notas."
                           : inverted ? "Notas com velocity abaixo de " + std::to_string(threshold) + " tocam sem Glide."
                                      : "Notas com velocity " + std::to_string(threshold) + " ou mais tocam sem Glide.";
  const float noteHeight = textHeight(note, 11, inner.width(), 2);
  constexpr float sliderHeight = 31;
  const float rowHeight = std::max({sliderHeight, lineHeight(12), lineHeight(16)});
  const float barTop = inner.top() + 32 + 8;
  const float barBottom = inner.bottom() - noteHeight - 8 - rowHeight - 8 - lineHeight(10) - 8;
  const SkRect bar = SkRect::MakeLTRB(inner.left(), barTop, inner.right(), std::max(barTop + 1, barBottom));
  const float split = bar.width() * static_cast<float>(threshold) / 127;
  c.saveLayerAlphaf(&bar, gate ? 1.0f : 0.4f);
  c.save();
  c.clipRRect(rounded(bar, 6), true);
  fill(c, SkRect::MakeLTRB(bar.left(), bar.top(), bar.left() + split, bar.bottom()), opacity(inverted ? swiftui::red() : swiftui::green(), 0.7f));
  fill(c, SkRect::MakeLTRB(bar.left() + split, bar.top(), bar.right(), bar.bottom()), opacity(inverted ? swiftui::green() : swiftui::red(), 0.7f));
  fill(c, SkRect::MakeXYWH(bar.left() + split, bar.top(), 2, bar.height()), white());
  c.restore();
  c.restore();
  float y = bar.bottom() + 8;
  TextStyle ends;
  ends.size = 10;
  ends.align = Align::leading;
  text(c, "0", SkRect::MakeXYWH(inner.left(), y, inner.width(), lineHeight(10)), ends);
  ends.align = Align::trailing;
  text(c, "127", SkRect::MakeXYWH(inner.left(), y, inner.width(), lineHeight(10)), ends);
  y += lineHeight(10) + 8;
  // HStack(spacing: 10) { legenda 12; Slider laranja; valor 16 (32 de largura) }
  TextStyle caption;
  caption.size = 12;
  caption.align = Align::leading;
  const std::string captionText = "Limite de velocity";
  const float captionWidth = textWidth(captionText, 12);
  text(c, captionText, SkRect::MakeXYWH(inner.left(), y, captionWidth + 2, rowHeight), caption);
  slider(c, ui, "editor.glide.threshold", SkRect::MakeLTRB(inner.left() + captionWidth + 10, y, inner.right() - 32 - 10, y + rowHeight), threshold / 127.0,
         swiftui::orange(), [edit](double n) {
           const int value = static_cast<int>(std::lround(clamp01(n) * 127));
           edit([value](juce::DynamicObject& o) { o.setProperty("glideVelocityThreshold", value); });
         });
  TextStyle valueStyle;
  valueStyle.size = 16;
  text(c, std::to_string(threshold), SkRect::MakeXYWH(inner.right() - 32, y, 32, rowHeight), valueStyle);
  y += rowHeight + 8;
  TextStyle noteStyle;
  noteStyle.size = 11;
  noteStyle.lines = 2;
  text(c, note, SkRect::MakeXYWH(inner.left(), y, inner.width(), noteHeight), noteStyle);
}

// MARK: Mod (Intensity)

void ModuleEditor::modulationPage(SkCanvas& c, Ui& ui, const SkRect& r) {
  const int index = module_;
  const auto p = model_.performanceValue(index);
  const int mode = std::clamp(static_cast<int>(number(p, "modulationMode", index == 6 ? 4 : 1)), 0, 4);
  const double rate = number(p, "modulationRate", 6.85), intensity = number(p, "modulationIntensity", 1);
  auto edit = [this, index](std::function<void(juce::DynamicObject&)> change) { model_.editPerformance(index, change); };
  // HStack(spacing: 14) { Menu do modo; Rate; Intensity }.padding(8)
  const SkRect area = inset(r, 8);
  const float side = dialSide(SkSize::Make(r.width(), r.height()));
  const SkSize rateSize = valueKnobSize(kRate, rate, side), intensitySize = valueKnobSize(kIntensity, intensity, side);
  const float height = std::max(rateSize.height(), intensitySize.height());
  const std::string label = kModulationNames[mode];
  const float labelWidth = bodyWidth(label);
  const float labelHeight = 22;
  const SkRect menu = SkRect::MakeXYWH(area.left(), area.top() + height / 2 - labelHeight / 2, labelWidth, labelHeight);
  const bool pressed = ui.pressed("editor.mod.menu");
  bodyText(c, label, menu, opacity(systemAccent(), pressed ? 0.6f : 1), Align::leading);
  ui.tap("editor.mod.menu", menu, [this, menu, index, edit] {
    if (!host_.openMenu) return;
    const std::vector<int> modes = index == 6 ? std::vector<int>{4, 2, 3} : std::vector<int>{0, 1, 2, 3};
    MenuOverlay overlay;
    overlay.anchor = menu;
    for (int m : modes) overlay.items.push_back(kModulationNames[m]);
    overlay.choose = [modes, edit](int choice) {
      const int value = modes[static_cast<std::size_t>(choice)];
      edit([value](juce::DynamicObject& o) { o.setProperty("modulationMode", value); });
    };
    host_.openMenu(overlay);
  });
  float x = menu.right() + 14;
  valueKnob(c, ui, "editor.mod.rate", SkRect::MakeXYWH(x, area.top(), rateSize.width(), height), kRate, rate, side, [edit](double n) {
    edit([n](juce::DynamicObject& o) { o.setProperty("modulationRate", kRate.value(clamp01(n))); });
  }, "performance:" + std::to_string(index) + ":modRate");
  x += rateSize.width() + 14;
  valueKnob(c, ui, "editor.mod.intensity", SkRect::MakeXYWH(x, area.top(), intensitySize.width(), height), kIntensity, intensity, side, [edit](double n) {
    edit([n](juce::DynamicObject& o) { o.setProperty("modulationIntensity", kIntensity.value(clamp01(n))); });
  }, "performance:" + std::to_string(index) + ":modDepth");
}

void ModuleEditor::intensityDialog(SkCanvas& c, Ui& ui, SkSize size) {
  const int mode = std::clamp(intensityMode_.value_or(1), 0, 4);
  const auto frame = editDialog(c, ui, size, std::string("Intensidade \xC2\xB7 ") + kModulationNames[mode], 330);
  const double intensity = number(model_.performanceValue(module_), "modulationIntensity", 1);
  // VStack(spacing: 12) { knob (150 de altura); explicação 10 }: o knob passa da altura e o conteúdo
  // do diálogo recorta em cima, como no Mac.
  const SkRect& content = frame.content;
  const float side = dialSide(SkSize::Make(size.width() - 20, size.height() - 20));
  c.save();
  c.clipRect(content);
  valueKnob(c, ui, "editor.intensity.knob", SkRect::MakeXYWH(content.left(), content.top(), content.width(), 150), kIntensity, intensity, side,
            [this, index = module_](double n) {
              model_.editPerformance(index, [n](juce::DynamicObject& o) { o.setProperty("modulationIntensity", kIntensity.value(clamp01(n))); });
            });
  TextStyle note;
  note.size = 10;
  note.color = secondary();
  text(c, "LFO, Tremolo e Pan usam a mesma intensidade.", SkRect::MakeXYWH(content.left(), content.top() + 150 + 12, content.width(), lineHeight(10)), note);
  c.restore();
  DeckStyle green;
  green.palette = Palette::green;
  deckButton(c, ui, "editor.intensity.ok", frame.actions, "OK", green, [this] { intensityMode_.reset(); });
}

// MARK: Reset

void ModuleEditor::resetAdvancedPage() {
  if (page_ == Page::tone) {
    const auto tone = model_.moduleDefaults(module_).getProperty("tone", juce::var());
    model_.replaceModulePart(module_, AppModel::Part::tone, tone.isObject() ? copyOf(tone) : defaultTone());
    return;
  }
  if (page_ != Page::performance) return;
  const auto initial = model_.performanceDefaults(module_);
  std::vector<const char*> keys;
  switch (performanceSection_) {
    case 1: keys = {"velocityCurve", "velocityMode", "velocityCeiling"}; break;
    case 2: keys = {"modulationMode", "modulationRate", "modulationIntensity"}; break;
    case 4: keys = {"noSens", "noSensDepth", "ampCurve", "ampMode", "ampInputs"}; break;
    default: keys = {"glideMs", "glideSync", "portamento", "glideVelocityGate"}; break;
  }
  model_.editPerformance(module_, [initial, keys](juce::DynamicObject& o) {
    for (const char* key : keys) {
      if (initial.hasProperty(key)) o.setProperty(key, copyOf(initial.getProperty(key, juce::var())));
      else o.removeProperty(key);
    }
  });
}

void ModuleEditor::resetGeneralPage() {
  // resetModulePage(.general) do Synth: Cutoff, Gain e o limiter do Gain do tone inicial, e a
  // faixa de velocity (topo e piso) do performance inicial.
  const auto stored = model_.moduleDefaults(module_).getProperty("tone", juce::var());
  const auto initial = stored.isObject() ? stored : defaultTone();
  const auto initialValues = toneValues(initial);
  model_.editModulePart(module_, AppModel::Part::tone, [&](juce::DynamicObject& tone) {
    auto values = toneValues(juce::var(&tone));
    values[0] = initialValues[0];
    values[1] = initialValues[1];
    tone.setProperty("values", arrayOf(values));
    const auto limiter = initial.getProperty("gainLimiterEnabled", juce::var());
    if (limiter.isBool()) tone.setProperty("gainLimiterEnabled", limiter); else tone.removeProperty("gainLimiterEnabled");
  });
  const auto performance = model_.performanceDefaults(module_);
  model_.editPerformance(module_, [&](juce::DynamicObject& o) {
    for (const char* key : {"velocityIgnoreAbove", "velocityIgnoreBelow"}) {
      if (performance.hasProperty(key)) o.setProperty(key, copyOf(performance.getProperty(key, juce::var())));
      else o.removeProperty(key);
    }
  });
}

}  // namespace bk
