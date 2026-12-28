#include "ui/ParameterCard.h"

#include <algorithm>

namespace bk {

namespace {
std::function<void(const std::string&)>& learnHandler() {
  static std::function<void(const std::string&)> handler;
  return handler;
}
}  // namespace

void setLearnHandler(std::function<void(const std::string&)> handler) { learnHandler() = std::move(handler); }

std::function<void()> learnHold(const std::string& target) {
  if (target.empty() || !learnHandler()) return {};
  return [target] { if (learnHandler()) learnHandler()(target); };
}

void encoderTile(SkCanvas& c, const SkRect& r) {
  const SkRRect shape = rounded(r, 14);
  fillVertical(c, shape, {white(0.055f), white(0.015f)});
  stroke(c, shape, white(0.07f), 1);
}

void parameterCard(SkCanvas& c, Ui& ui, const SkRect& r, const ParameterCard& card, CardFocus& focus,
                   const std::function<void(std::shared_ptr<KnobFocus>)>& openKnob) {
  // GeometryReader { VStack(spacing: 6) { LED + NOME (ou o botão do topo); Spacer; encoder; Spacer } .padding(8) }
  if (!card.plain) encoderTile(c, r);
  const bool small = r.height() < 120;
  const float labelSize = card.expanded ? std::min(18.0f, std::max(10.0f, r.width() / 10)) : (small ? 8.0f : 10.0f);
  const bool hasAction = !card.topAction.empty() && card.action;
  const float header = hasAction ? (small ? 22.0f : 28.0f) : labelSize + 6;
  const float spacing = small ? 2 : 6;
  const float padding = small ? 4 : 8;
  const SkRect inner = inset(r, padding);
  const float ring = std::max(1.0f, std::min({card.expanded ? 260.0f : 170.0f, r.height() - header - (small ? 6.0f : 14.0f), r.width() - 10}));
  if (hasAction) {
    DeckStyle style;
    style.palette = card.topSelected ? (*card.topSelected ? Palette::purple : Palette::grey) : Palette::cyan;
    style.selected = card.topSelected.value_or(false);
    style.size = 10;
    deckButton(c, ui, card.id + ".top", SkRect::MakeXYWH(inner.left(), inner.top(), inner.width(), header), card.topAction, style, card.action);
  } else {
    // Título: LED de 5 com brilho e o nome em caixa alta.
    if (card.locked) c.saveLayerAlphaf(&inner, 0.4f);
    TextStyle title;
    title.size = labelSize;
    title.tracking = 1.2f;
    title.color = white(0.6f);
    title.minScale = 0.6f;
    const std::string upper = juce::String(card.title).toUpperCase().toStdString();
    const float titleWidth = std::min(textWidth(upper, labelSize, 1.2f), inner.width() - 12);
    const float rowWidth = 5 + 5 + titleWidth;
    const float left = inner.centerX() - rowWidth / 2;
    const SkRect led = SkRect::MakeXYWH(left, inner.top() + header / 2 - 2.5f, 5, 5);
    shadow(c, SkRRect::MakeOval(led), card.tint, 3);
    fill(c, SkRRect::MakeOval(led), card.tint);
    title.align = Align::leading;
    text(c, upper, SkRect::MakeXYWH(left + 10, inner.top(), titleWidth + 4, header), title);
    if (card.locked) c.restore();
  }
  const float spare = std::max(0.0f, inner.height() - header - ring - spacing * 3);
  const SkRect knob = SkRect::MakeXYWH(inner.centerX() - ring / 2, inner.top() + header + spacing + spare / 2 + spacing, ring, ring);
  cardEncoder(c, ui, knob, card, focus, openKnob);
}

void cardEncoder(SkCanvas& c, Ui& ui, const SkRect& knob, const ParameterCard& card, CardFocus& focus,
                 const std::function<void(std::shared_ptr<KnobFocus>)>& openKnob) {
  // O modal aberto por este cartão lê o valor e o texto de cada quadro desenhado.
  if (auto open = focus.focus.lock(); open && focus.id == card.id) {
    open->read = [value = card.value] { return value; };
    open->format = [text = card.text](double) { return text; };
  }
  auto tap = [&focus, openKnob, card] {
    if (!openKnob) return;
    auto knobFocus = std::make_shared<KnobFocus>();
    knobFocus->label = card.title;
    knobFocus->tint = card.tint;
    knobFocus->read = [value = card.value] { return value; };
    knobFocus->write = card.change;
    knobFocus->definition = card.definition;
    knobFocus->step = card.step;
    knobFocus->format = [text = card.text](double) { return text; };
    focus.focus = knobFocus;
    focus.id = card.id;
    openKnob(knobFocus);
  };
  // BronzeEncoder: com faixa de - a +, o anel acende a partir do zero.
  double origin = card.origin;
  if (origin == 0 && card.definition && card.definition->minimum < 0 && card.definition->maximum > 0)
    origin = std::clamp(card.definition->normalized(0), 0.0, 1.0);
  encoder(c, ui, card.id, knob, card.value, card.tint, card.step, card.change, tap, learnHold(card.learn), origin, true, card.text,
          card.enabled);
}

}  // namespace bk
