#include "ui/TextField.h"

#include "ui/Overlay.h"
#include "ui/Widgets.h"

#include <algorithm>
#include <optional>

namespace bk {

namespace {

constexpr float kFieldText = 14;
constexpr float kFieldPadding = 12;

/// A JetBrains Mono ExtraBold do desenho, no tamanho da tela (pontos lógicos x 0,77).
juce::Font fieldFont() {
  static juce::Typeface::Ptr typeface = [] {
    juce::MemoryBlock data;
    if (!fontFile().empty() && juce::File(fontFile()).loadFileAsData(data))
      return juce::Typeface::createSystemTypefaceFor(data.getData(), data.getSize());
    return juce::Typeface::Ptr();
  }();
  auto options = typeface != nullptr ? juce::FontOptions(typeface) : juce::FontOptions();
  return juce::Font(options.withPointHeight(kFieldText * SkiaView::kUiScale));
}

/// Fonte do sistema do campo do alerta: SF Pro no Mac, Segoe UI no Windows (13 pontos da tela).
juce::Font alertFont() {
#if JUCE_MAC
  static juce::Typeface::Ptr typeface = [] {
    juce::MemoryBlock data;
    if (juce::File("/System/Library/Fonts/SFNS.ttf").loadFileAsData(data))
      return juce::Typeface::createSystemTypefaceFor(data.getData(), data.getSize());
    return juce::Typeface::Ptr();
  }();
  auto options = typeface != nullptr ? juce::FontOptions(typeface) : juce::FontOptions();
#elif JUCE_ANDROID
  auto options = juce::FontOptions(juce::Font::getDefaultSansSerifFontName(), 13.0f, juce::Font::plain);
#else
  auto options = juce::FontOptions("Segoe UI", 13.0f, juce::Font::plain);
#endif
  return juce::Font(options.withPointHeight(13.0f));
}

}  // namespace

TextField::TextField(juce::Component& parent, std::function<void()> redraw, Style style)
    : parent_(parent), redraw_(std::move(redraw)), style_(style) {
  field_.setMultiLine(false);
  field_.setReturnKeyStartsNewLine(false);
  field_.setTabKeyUsedAsCharacter(false);
  field_.setScrollbarsShown(false);
  field_.setPopupMenuEnabled(true);
  field_.setIndents(0, 0);
  field_.setBorder({});
  field_.setJustification(juce::Justification::centredLeft);
  field_.setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
  field_.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
  field_.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
  field_.setColour(juce::TextEditor::shadowColourId, juce::Colours::transparentBlack);
  // .primary do Catalyst: branco a 88%.
  field_.setColour(juce::TextEditor::textColourId, juce::Colours::white.withAlpha(0.88f));
  field_.setColour(juce::TextEditor::highlightColourId, juce::Colour(0xffbf5af2).withAlpha(0.45f));
  field_.setColour(juce::TextEditor::highlightedTextColourId, juce::Colours::white);
  field_.setColour(juce::CaretComponent::caretColourId, juce::Colours::white);
  field_.setFont(style_ == Style::alert ? alertFont() : fieldFont());
  if (style_ == Style::number) {
    field_.setFont(fieldFont().withPointHeight(24 * SkiaView::kUiScale));
    field_.setJustification(juce::Justification::centred);
    // O TextEditor guarda 2 pontos à direita do texto (rightEdgeSpace): o mesmo à esquerda deixa o número no meio.
    field_.setIndents(2, 0);
    const auto bronze = theme::bronzeLight();
    field_.setColour(juce::TextEditor::textColourId, juce::Colour::fromFloatRGBA(bronze.fR, bronze.fG, bronze.fB, 1));
    field_.setInputRestrictions(2, "0123456789");
  }
  if (style_ == Style::alert) {
    const auto accent = systemAccent();
    field_.setColour(juce::TextEditor::highlightColourId, juce::Colour::fromFloatRGBA(accent.fR, accent.fG, accent.fB, 0.35f));
  }
  field_.onTextChange = [this] {
    if (onChange) onChange();
    if (redraw_) redraw_();
  };
  field_.onReturnKey = [this] { if (onReturn) onReturn(); };
  field_.onEscapeKey = [this] { if (onEscape) onEscape(); };
  parent_.addChildComponent(field_);
  all_.push_back(this);
}

TextField::~TextField() {
  all_.erase(std::remove(all_.begin(), all_.end(), this), all_.end());
  parent_.removeChildComponent(&field_);
}

float TextField::height() { return lineHeight(kFieldText) + 2 * kFieldPadding; }

void TextField::setTextSize(float size) {
  textSize_ = size;
  field_.setFont(fieldFont().withPointHeight(size * SkiaView::kUiScale));
}

float TextField::boxHeight() const { return textSize_ > 0 ? lineHeight(textSize_) + 2 * kFieldPadding : height(); }

namespace {
constexpr float kAlertPadding = 12 / 0.77f;  // 12 pontos da tela
}

void TextField::show(const std::string& text, const std::string& placeholder, int maxLength, bool focus) {
  if (style_ == Style::number) field_.setInputRestrictions(2, "0123456789");
  else field_.setInputRestrictions(std::max(0, maxLength));
  auto value = juce::String::fromUTF8(text.c_str());
  field_.setText(maxLength > 0 ? value.substring(0, maxLength) : value, juce::dontSendNotification);
  field_.setTextToShowWhenEmpty(juce::String::fromUTF8(placeholder.c_str()), juce::Colour::fromFloatRGBA(0.92f, 0.92f, 0.96f, 0.3f));
  field_.setVisible(true);
  visible_ = true;
  focusPending_ = focus;
  if (!focus && field_.hasKeyboardFocus(false)) parent_.grabKeyboardFocus();
}

void TextField::hide() {
  if (!visible_) return;
  const bool hadFocus = field_.hasKeyboardFocus(false);
  visible_ = false;
  field_.setVisible(false);
  if (hadFocus) parent_.grabKeyboardFocus();
}

void TextField::cover(bool covered, const TextField* except) {
  covered_ = covered;
  except_ = except;
  // Campos de telas que nem são desenhadas agora (o editor por baixo do Learn) também somem.
  if (covered)
    for (auto* field : all_)
      if (field != except && field->field_.isVisible()) field->field_.setVisible(false);
}

void TextField::draw(SkCanvas& c, const SkRect& box) {
  const bool alert = style_ == Style::alert;
  const bool number = style_ == Style::number;
  if (alert) {
    fill(c, capsule(box), white(0.11f));
  } else if (number) {
    fill(c, rounded(box, 6), Color{0, 0, 0, 0.4f});
  } else {
    fill(c, rounded(box, 6), Color{0, 0, 0, 0.5f});
    // .overlay(stroke): a linha fica centrada na borda, metade para fora do campo.
    stroke(c, rounded(box, 6), opacity(swiftui::purple(), 0.35f), 1);
  }
  const float scale = SkiaView::kUiScale;
  const float padding = alert ? kAlertPadding : number ? 0.0f : kFieldPadding;
  if (covered_ && except_ != this) {
    // Coberto: o texto em Skia (escurece junto com o resto) e o TextEditor escondido.
    if (field_.isVisible()) field_.setVisible(false);
    const bool empty = field_.isEmpty();
    TextStyle style;
    style.size = alert ? 13 / scale : number ? 24 : textSize_ > 0 ? textSize_ : kFieldText;
    style.align = number ? Align::center : Align::leading;
    style.color = empty ? Color{0.92f, 0.92f, 0.96f, 0.3f} : number ? theme::bronzeLight() : alert ? white() : theme::primary();
    const std::string shown = (empty ? field_.getTextToShowWhenEmpty() : field_.getText()).toStdString();
    std::optional<FaceScope> face;
    if (alert) face.emplace(Face::system);
    ::bk::text(c, shown, SkRect::MakeLTRB(box.left() + padding, box.top(), box.right() - padding, box.bottom()), style);
    return;
  }
  if (visible_ && !field_.isVisible()) field_.setVisible(true);
  if (scale_ != scale) {
    scale_ = scale;
    if (!alert) field_.applyFontToAllText(fieldFont().withPointHeight((number ? 24 : textSize_ > 0 ? textSize_ : kFieldText) * scale));
  }
  const auto bounds = juce::Rectangle<float>((box.left() + padding) * scale, box.top() * scale,
                                             (box.width() - 2 * padding) * scale, box.height() * scale)
                          .toNearestInt();
  if (field_.getBounds() != bounds) field_.setBounds(bounds);
  if (focusPending_) {
    // Fora do desenho: dar o foco no meio da pintura atrapalharia o quadro.
    focusPending_ = false;
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<juce::TextEditor>(&field_), selectAll = alert] {
      if (!safe || !safe->isShowing()) return;
      safe->grabKeyboardFocus();
      if (selectAll) {
        safe->selectAll();
        safe->setCaretVisible(false);
      } else {
        safe->moveCaretToEnd();
      }
    });
  }
}

}  // namespace bk
