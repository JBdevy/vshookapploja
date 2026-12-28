#include "ui/Prompt.h"

namespace bk {

PromptDialog::PromptDialog(juce::Component& parent, std::function<void()> redraw)
    : redraw_(redraw), field_(parent, std::move(redraw)) {
  field_.onReturn = [this] { submit(); };
  field_.onEscape = [this] { close(); };
}

void PromptDialog::open(PromptRequest request) {
  request_ = std::move(request);
  open_ = true;
  field_.show(request_.text, request_.placeholder);
  if (redraw_) redraw_();
}

void PromptDialog::close() {
  if (!open_) return;
  open_ = false;
  field_.hide();
  if (redraw_) redraw_();
}

bool PromptDialog::valid() const {
  return !request_.valid || request_.valid(juce::String(field_.text()).trim().toStdString());
}

void PromptDialog::submit() {
  if (!open_ || !valid()) return;
  const auto value = juce::String(field_.text()).trim().toStdString();
  auto accept = request_.accept;
  close();
  if (accept) accept(value);
}

void PromptDialog::render(SkCanvas& c, Ui& ui, SkSize size) {
  if (!open_) return;
  const auto frame = editDialog(c, ui, size, request_.title, request_.height);
  // VStack(alignment: .leading, spacing: 14) { legenda 13; campo; explicação 12 }
  const SkRect& content = frame.content;
  float y = content.top();
  TextStyle label;
  label.size = 13;
  label.align = Align::leading;
  label.lines = 3;
  if (!request_.label.empty()) {
    const float height = textHeight(request_.label, 13, content.width(), 3);
    text(c, request_.label, SkRect::MakeXYWH(content.left(), y, content.width(), height), label);
    y += height + 14;
  }
  const SkRect box = SkRect::MakeXYWH(content.left(), y, content.width(), TextField::height());
  field_.draw(c, box);
  y = box.bottom() + 14;
  if (!request_.note.empty()) {
    TextStyle note;
    note.size = 12;
    note.align = Align::leading;
    note.lines = 6;
    // Quebra padrão do Mac: não deixa uma palavra sozinha na última linha.
    const float width = pushOutWidth(request_.note, 12, content.width(), 6);
    const float height = textHeight(request_.note, 12, width, 6);
    text(c, request_.note, SkRect::MakeXYWH(content.left(), y, width, height), note);
  }
  // HStack(spacing: 8) { Voltar; OK }
  const SkRect& actions = frame.actions;
  const float width = (actions.width() - 8) / 2;
  configActionButton(c, ui, "prompt.back", SkRect::MakeXYWH(actions.left(), actions.top(), width, actions.height()), "Voltar", [this] { close(); });
  DeckStyle green;
  green.palette = Palette::green;
  deckButton(c, ui, "prompt.ok", SkRect::MakeXYWH(actions.left() + width + 8, actions.top(), width, actions.height()), "OK", green,
             [this] { submit(); }, {}, valid());
}

}  // namespace bk
