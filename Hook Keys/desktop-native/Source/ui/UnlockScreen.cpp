#include "ui/UnlockScreen.h"
#include "ui/Overlay.h"

#include <algorithm>
#include <cstdlib>

namespace bk {

namespace {

std::string trimmed(const juce::TextEditor& field) { return field.getText().trim().toStdString(); }

std::string termsText(int limit) {
  return "Para evitar compartilhamentos, a biblioteca pode ser desbloqueada em dispositivos diferentes no m\xC3\xA1ximo " +
         std::to_string(limit) + " vezes por m\xC3\xAAs.\n\n"
         "N\xC3\xA3o compartilhe sua compra: ela \xC3\xA9 \xC3\xBAnica e para o seu uso. Caso sejam feitos muitos desbloqueios em um curto "
         "espa\xC3\xA7o de tempo, seu acesso poder\xC3\xA1 ser bloqueado e voc\xC3\xAA ter\xC3\xA1 que entrar em contato com o suporte "
         "ReiVsOficial no Instagram.";
}

constexpr float kFieldText = 14;
constexpr float kFieldPadding = 12;

}  // namespace

UnlockScreen::UnlockScreen(AppModel& model, juce::Component& parent, std::function<void()> close, std::function<void()> redraw)
    : model_(model), parent_(parent), close_(std::move(close)), redraw_(std::move(redraw)) {
  // BronzeNativeFieldStyle: fundo preto 50%, borda roxa e a fonte do app; o fundo e a borda são do Skia.
  const auto placeholder = juce::Colour::fromFloatRGBA(0.92f, 0.92f, 0.96f, 0.3f);
  for (auto* field : {&email_, &cpf_}) {
    field->setMultiLine(false);
    field->setReturnKeyStartsNewLine(false);
    field->setTabKeyUsedAsCharacter(false);
    field->setScrollbarsShown(false);
    field->setPopupMenuEnabled(true);
    field->setIndents(0, 0);
    field->setBorder({});
    field->setJustification(juce::Justification::centredLeft);
    field->setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
    field->setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    field->setColour(juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    field->setColour(juce::TextEditor::shadowColourId, juce::Colours::transparentBlack);
    field->setColour(juce::TextEditor::textColourId, juce::Colours::white);
    field->setColour(juce::TextEditor::highlightColourId, juce::Colour(0xffbf5af2).withAlpha(0.45f));
    field->setColour(juce::TextEditor::highlightedTextColourId, juce::Colours::white);
    field->setColour(juce::CaretComponent::caretColourId, juce::Colours::white);
    field->setFont(fieldFont());
    field->onTextChange = [this] { if (redraw_) redraw_(); };
    parent_.addChildComponent(field);
  }
  email_.setTextToShowWhenEmpty("E-mail cadastrado", placeholder);
  cpf_.setTextToShowWhenEmpty(juce::String::fromUTF8("11 d\xC3\xADgitos"), placeholder);
  cpf_.setInputRestrictions(32);
}

juce::Font UnlockScreen::fieldFont() const {
  // A mesma JetBrains Mono ExtraBold do desenho, no tamanho da tela (pontos lógicos x 0,77).
  static juce::Typeface::Ptr typeface = [] {
    juce::MemoryBlock data;
    if (!fontFile().empty() && juce::File(fontFile()).loadFileAsData(data)) {
      return juce::Typeface::createSystemTypefaceFor(data.getData(), data.getSize());
    }
    return juce::Typeface::Ptr();
  }();
  auto options = typeface != nullptr ? juce::FontOptions(typeface) : juce::FontOptions();
  return juce::Font(options.withPointHeight(kFieldText * SkiaView::kUiScale));
}

void UnlockScreen::open() {
  email_.clear();
  cpf_.clear();
  message_.clear();
  termsLimit_.reset();
  submitting_ = model_.libraryRequestRunning();
  email_.setVisible(true);
  cpf_.setVisible(true);
}

void UnlockScreen::hide() {
  const bool hadFocus = email_.hasKeyboardFocus(false) || cpf_.hasKeyboardFocus(false);
  email_.setVisible(false);
  cpf_.setVisible(false);
  if (hadFocus) parent_.grabKeyboardFocus();
}

void UnlockScreen::placeField(juce::TextEditor& field, const SkRect& logical) {
  const float scale = SkiaView::kUiScale;
  const auto bounds = juce::Rectangle<float>((logical.left() + kFieldPadding) * scale, logical.top() * scale,
                                             (logical.width() - 2 * kFieldPadding) * scale, logical.height() * scale)
                          .toNearestInt();
  if (field.getBounds() != bounds) {
    field.setBounds(bounds);
    field.applyFontToAllText(fieldFont());
  }
  field.setEnabled(!submitting_);
}

void UnlockScreen::activate() {
  if (submitting_ || model_.libraryRequestRunning()) return;
  submitting_ = true;
  message_.clear();
  model_.unlockLibrary(trimmed(email_), trimmed(cpf_), [this](bool ok, std::string message) {
    submitting_ = false;
    if (ok) {
      termsLimit_ = message.empty() ? 6 : std::max(1, std::atoi(message.c_str()));
      hide();
    } else {
      message_ = message;
    }
    if (redraw_) redraw_();
  });
}

void UnlockScreen::render(SkCanvas& c, Ui& ui, SkSize size) {
  // BronzeNativeModal(solidBlack: true): VStack(spacing: 6) { título | Voltar; conteúdo } .padding(12)
  const SkRect full = SkRect::MakeWH(size.width(), size.height());
  fill(c, full, black());
  ui.block(full);
  const SkRect area = inset(full, 12);
  const bool terms = termsLimit_.has_value();
  const bool canDismiss = !submitting_ && !terms;

  TextStyle title;
  title.size = 20;
  title.color = theme::bronzeLight();
  title.align = Align::leading;
  const SkRect header = SkRect::MakeXYWH(area.left(), area.top(), area.width(), 36);
  text(c, terms ? "Biblioteca desbloqueada" : "Desbloquear biblioteca", SkRect::MakeLTRB(header.left(), header.top(), header.right() - 100, header.bottom()),
       title);
  DeckStyle grey;
  grey.palette = Palette::grey;
  deckButton(c, ui, "unlock.back", SkRect::MakeLTRB(header.right() - 90, header.top(), header.right(), header.bottom()), "Voltar", grey,
             [this] { hide(); if (close_) close_(); }, {}, canDismiss);

  // .frame(maxWidth: 440, maxHeight: .infinity, alignment: .top), no meio da largura.
  const float width = std::min(440.0f, area.width());
  const float left = area.centerX() - width / 2;
  float y = header.bottom() + 6;
  TextStyle body;
  body.size = 12;
  body.align = Align::leading;
  body.lines = 100;
  DeckStyle green;
  green.palette = Palette::green;

  if (terms) {
    const auto copy = termsText(*termsLimit_);
    const float height = textHeight(copy, 12, width);
    text(c, copy, SkRect::MakeXYWH(left, y, width, height), body);
    y += height + 14;
    deckButton(c, ui, "unlock.accept", SkRect::MakeXYWH(left, y, width, 42), "Aceitar os termos", green, [this] {
      hide();
      if (close_) close_();
    });
    return;
  }

  // VStack(alignment: .leading, spacing: 12)
  const std::string intro = "Use o e-mail e o CPF da sua compra ou cadastro.";
  TextStyle secondary = body;
  secondary.color = theme::secondary();
  const float introHeight = textHeight(intro, 12, width);
  text(c, intro, SkRect::MakeXYWH(left, y, width, introHeight), secondary);
  y += introHeight + 12;

  const float fieldHeight = lineHeight(kFieldText) + 2 * kFieldPadding;
  auto field = [&](const std::string& label, juce::TextEditor& editor) {
    TextStyle name = body;
    name.lines = 1;
    text(c, label, SkRect::MakeXYWH(left, y, width, lineHeight(12)), name);
    y += lineHeight(12) + 5;
    const SkRect box = SkRect::MakeXYWH(left, y, width, fieldHeight);
    fill(c, rounded(box, 6), Color{0, 0, 0, 0.5f});
    stroke(c, rounded(box, 6), opacity(swiftui::purple(), 0.35f), 1);
    placeField(editor, box);
    y += fieldHeight + 12;
  };
  field("E-mail", email_);
  field("CPF", cpf_);

  if (!message_.empty()) {
    TextStyle warning = body;
    warning.color = swiftui::orange();
    const float height = textHeight(message_, 12, width);
    text(c, message_, SkRect::MakeXYWH(left, y, width, height), warning);
    y += height + 12;
  }
  const bool enabled = !submitting_ && !trimmed(email_).empty() && !trimmed(cpf_).empty();
  deckButton(c, ui, "unlock.submit", SkRect::MakeXYWH(left, y, width, 42), submitting_ ? "Validando\xE2\x80\xA6" : "Desbloquear", green,
             [this] { activate(); }, {}, enabled);
}

}  // namespace bk
