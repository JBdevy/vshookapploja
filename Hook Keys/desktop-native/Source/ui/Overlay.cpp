#include "ui/Overlay.h"

#include "ui/TextField.h"

#include "include/core/SkBlendMode.h"
#include "include/core/SkBlurTypes.h"
#include "include/core/SkMaskFilter.h"
#include "include/core/SkPathBuilder.h"
#include "include/effects/SkColorMatrix.h"
#include "include/core/SkColorFilter.h"
#include "include/effects/SkImageFilters.h"

#include <algorithm>
#include <cmath>

namespace bk {

void drawMenu(SkCanvas& c, Ui& ui, SkSize size, const MenuOverlay& menu, const std::function<void()>& close) {
  ui.dropFastRedraws();
  ui.block(SkRect::MakeWH(size.width(), size.height()), close);
  // Medidas do menu do macOS em pontos da tela divididas por 0,77 (a escala do Catalyst).
  // Os itens dos menus do macOS usam a fonte do sistema (SF), não a do app.
  FaceScope system(Face::system);
  // Linhas de 24 pt da tela no menu do botão e no de contexto (macOS 27, medido no Catalyst).
  const float rowHeight = 24 / 0.77f;
  const float padding = 5 / 0.77f;
  const float verticalPadding = 5 / 0.77f;  // 5 pt da tela em cima e embaixo nos dois menus (macOS 27)
  // O SF do Skia sai 1% mais largo que o do CoreText.
  const float fontSize = 13 / 0.77f * 0.99f;
  // Com a marca de escolha o texto começa 29,5 pt da tela depois da borda; sem marca em nenhum item encosta mais
  // (16 pt da tela no clique direito).
  // O Menu { } do SwiftUI sai meio ponto mais largo de cada lado com o texto no mesmo lugar (medido no compasso).
  const float swiftUIExtra = menu.swiftUI ? 0.5f / 0.77f : 0;
  const float textInset = (menu.selected >= 0 ? 24.5f / 0.77f : (menu.atPointer ? 11 : 11.5f) / 0.77f) + swiftUIExtra;
  float widest = 0;
  for (const auto& item : menu.items) widest = std::max(widest, textWidth(item, fontSize));
  // 16,5 pt da tela depois do texto mais largo. O menu do botão sai alinhado à esquerda do botão (meio ponto para
  // fora) e no mínimo 5 pt mais estreito que ele (a borda direita 5,5 pt antes da do botão).
  const float fitted = widest + textInset + padding + 16.5f / 0.77f + swiftUIExtra;
  const float width = menu.atPointer ? fitted : std::max(menu.anchor.width() - 5 / 0.77f, fitted);
  const float height = rowHeight * static_cast<float>(menu.items.size()) + verticalPadding * 2;
  float left = std::clamp(menu.anchor.left() - 0.5f / 0.77f - swiftUIExtra, 6.0f, size.width() - width - 6);
  // O menu do botão cobre 2,5 pt da tela do pé do botão.
  const float overlap = 2.5f / 0.77f;
  float top = menu.anchor.bottom() - overlap;
  if (menu.atPointer) {
    // Perto da borda direita o menu abre para a esquerda do ponteiro, como no Mac.
    left = menu.anchor.left() + 1 / 0.77f;
    if (left + width > size.width() - 6) left = menu.anchor.left() - width;
    left = std::clamp(left, 6.0f, size.width() - width - 6);
    top = menu.anchor.top() - 6 / 0.77f;
  }
  // Sem lugar embaixo (botões no pé da tela, como os do CAM): abre para cima, como no Mac.
  if (!menu.atPointer && top + height > size.height() - 6 && menu.anchor.top() + overlap - height >= 6) top = menu.anchor.top() + overlap - height;
  if (top + height > size.height() - 6) top = std::max(6.0f, size.height() - height - 6);
  // As bordas do menu do Mac caem em pixel inteiro (o contorno e o aro saem nítidos): arredonda no pixel da tela.
  SkRect panel = SkRect::MakeXYWH(left, top, width, height);
  if (const SkMatrix& m = c.getTotalMatrix(); m.isScaleTranslate() && m.getScaleX() > 0 && m.getScaleY() > 0) {
    auto snapX = [&m](float x) { return (std::round(x * m.getScaleX() + m.getTranslateX()) - m.getTranslateX()) / m.getScaleX(); };
    auto snapY = [&m](float y) { return (std::round(y * m.getScaleY() + m.getTranslateY()) - m.getTranslateY()) / m.getScaleY(); };
    panel = SkRect::MakeLTRB(snapX(panel.left()), snapY(panel.top()), snapX(panel.right()), snapY(panel.bottom()));
  }
  // Vidro do menu do macOS 27 (ajustado nos pixels da tela): cantos de 12 pt, sem sombra, o fundo desfocado (sigma de
  // 25 px da tela), com a saturação 1,58x, 59% dele mais um cinza azulado, e o aro claro de 2 px forte em cima e embaixo.
  const SkRRect shape = rounded(panel, 12 / 0.77f);
  const float px = 1 / 1.54f;  // 1 px da tela
  if (menu.swiftUI) {
    // Menu { } do SwiftUI: sombra leve (preto 37,5%, sigma de 20 px, 6 px para baixo) e contorno preto de 1 px a 80%.
    c.save();
    c.clipRRect(shape, SkClipOp::kDifference, true);
    SkPaint shadowPaint;
    shadowPaint.setAntiAlias(true);
    shadowPaint.setColor4f(black(0.375f));
    shadowPaint.setMaskFilter(SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, 20 * px));
    c.drawRRect(shape.makeOffset(0, 6 * px), shadowPaint);
    SkRRect outline;
    shape.outset(px / 2, px / 2, &outline);
    SkPaint line;
    line.setAntiAlias(true);
    line.setStyle(SkPaint::kStroke_Style);
    line.setStrokeWidth(px);
    line.setColor4f(black(0.8f));
    c.drawRRect(outline, line);
    c.restore();
  }
  c.save();
  c.clipRRect(shape, true);
  {
    // O do Menu { } do SwiftUI deixa passar mais o fundo e sai neutro (medido no menu do compasso).
    const float alpha = menu.swiftUI ? 0.95f : 0.59f;
    constexpr float saturation = 1.58f, r = 0.2126f, g = 0.7152f, b = 0.0722f;
    const float k = alpha * (1 - saturation), d = alpha * saturation;
    const float add[3] = {(menu.swiftUI ? 30.0f : 39.2f) / 255, (menu.swiftUI ? 29.5f : 40.4f) / 255, (menu.swiftUI ? 29.0f : 44.0f) / 255};
    const float matrix[20] = {d + k * r, k * g,     k * b,     0, add[0],
                              k * r,     d + k * g, k * b,     0, add[1],
                              k * r,     k * g,     d + k * b, 0, add[2],
                              0,         0,         0,         1, 0};
    const float sigma = 25 / 1.54f;
    const auto glass = SkImageFilters::ColorFilter(SkColorFilters::Matrix(matrix), SkImageFilters::Blur(sigma, sigma, nullptr));
    c.saveLayer(SkCanvas::SaveLayerRec(&panel, nullptr, glass.get(), 0));
    c.restore();
  }
  // Brilho por dentro: uns 20 px da tela clareando no alto e 10 px no pé.
  fillVertical(c, shape, std::vector<Stop>{{white(0.05f), 0}, {white(0), 20 * px / height}, {white(0), 1 - 10 * px / height}, {white(0.035f), 1}});
  // Aro de 2 px da tela: o de fora mais forte (23% em cima, 38% embaixo) que o de dentro (13% e 15%).
  SkRRect middle, inner;
  shape.inset(px, px, &middle);
  shape.inset(2 * px, 2 * px, &inner);
  c.save();
  c.clipRRect(middle, SkClipOp::kDifference, true);
  // No do SwiftUI o aro de cima é mais forte (36% e 21%) e o dos lados fica em 9%.
  const float side = menu.swiftUI ? 0.09f : 0.04f;
  fillVertical(c, shape, std::vector<Stop>{{white(menu.swiftUI ? 0.36f : 0.23f), 0}, {white(side), 0.2f}, {white(side), 0.8f},
                                           {white(menu.swiftUI ? 0.29f : 0.38f), 1}});
  c.restore();
  c.clipRRect(middle, true);
  c.clipRRect(inner, SkClipOp::kDifference, true);
  fillVertical(c, shape, std::vector<Stop>{{white(menu.swiftUI ? 0.21f : 0.13f), 0}, {white(menu.swiftUI ? 0.09f : 0.03f), 0.2f},
                                           {white(menu.swiftUI ? 0.09f : 0.03f), 0.8f}, {white(menu.swiftUI ? 0.18f : 0.15f), 1}});
  c.restore();
  const Color ink = hex(0xE2E3E5);
  for (std::size_t i = 0; i < menu.items.size(); ++i) {
    const SkRect row = SkRect::MakeXYWH(panel.left() + padding, panel.top() + verticalPadding + rowHeight * static_cast<float>(i),
                                        panel.width() - padding * 2, rowHeight);
    const std::string id = "menu." + std::to_string(i);
    if (ui.pressed(id)) fill(c, rounded(row, 5 / 0.77f), systemAccent());
    if (static_cast<int>(i) == menu.selected) {
      // A marca do SF Symbols: 19 x 18 px da tela com o traço de 3 px, o meio 18 pt da tela depois da borda.
      const float u = 1 / 1.54f, x = panel.left() + 36 * u, y = row.centerY();
      SkPaint check;
      check.setAntiAlias(true);
      check.setStyle(SkPaint::kStroke_Style);
      check.setStrokeCap(SkPaint::kRound_Cap);
      check.setStrokeJoin(SkPaint::kRound_Join);
      check.setStrokeWidth(3 * u);
      check.setColor4f(ink);
      SkPathBuilder path;
      path.moveTo(x - 8 * u, y + 0.5f * u);
      path.lineTo(x - 2 * u, y + 7 * u);
      path.lineTo(x + 8 * u, y - 7 * u);
      c.drawPath(path.detach(), check);
    }
    TextStyle style;
    style.size = fontSize;
    style.align = Align::leading;
    // Os menus do Mac não pintam de vermelho os itens role: .destructive (medido no Catalyst).
    style.color = ink;
    text(c, menu.items[i], SkRect::MakeLTRB(row.left() + textInset, row.top(), row.right() - 8, row.bottom()), style);
    const int choice = static_cast<int>(i);
    auto choose = menu.choose;
    ui.tap(id, row, [choose, choice, close] { close(); if (choose) choose(choice); });
  }
}

DialogFrame editDialog(SkCanvas& c, Ui& ui, SkSize size, const std::string& title, float height, bool overScreen) {
  // No app do Mac o fullScreenCover tira a tela de baixo: sobra o fundo da janela escurecido (medido).
  ui.dropFastRedraws();
  const SkRect full = SkRect::MakeWH(size.width(), size.height());
  fill(c, full, overScreen ? black(0.633f) : hex(0x040406));
  ui.block(full);
  const float width = std::min(540.0f, std::max(1.0f, size.width() - 24));
  const float panelHeight = std::min(height, std::max(1.0f, size.height() - 24));
  DialogFrame frame;
  frame.panel = centered(full, width, panelHeight);
  fill(c, rounded(frame.panel, 14), theme::surface());
  // VStack(spacing: 16) { título; conteúdo; ações (44) }.padding(20)
  const SkRect inner = inset(frame.panel, 20);
  TextStyle name;
  name.size = 20;
  name.color = theme::bronzeLight();
  text(c, title, SkRect::MakeXYWH(inner.left(), inner.top(), inner.width(), lineHeight(20)), name);
  frame.actions = SkRect::MakeLTRB(inner.left(), inner.bottom() - 44, inner.right(), inner.bottom());
  frame.content = SkRect::MakeLTRB(inner.left(), inner.top() + lineHeight(20) + 16, inner.right(), frame.actions.top() - 16);
  return frame;
}

void stableMenu(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const std::string& title, std::vector<std::string> choices,
                int selected, std::function<void(int)> select, std::function<void(MenuOverlay)> open, bool enabled, bool configuration) {
  fill(c, rounded(r, 6), configuration ? hex(0x2B3142, 0.76f) : Color{0.17f, 0.17f, 0.17f, 1}  /* UIColor(white: 0.17) */);
  TextStyle style;
  style.size = 12;
  style.minScale = 0.5f;
  style.color = !enabled ? white(0.35f) : ui.pressed(id) ? white(0.55f) : white();
  text(c, title, r.makeInset(8, 0), style);
  if (!enabled) return;
  ui.tap(id, r, [r, choices = std::move(choices), selected, select = std::move(select), open = std::move(open)] {
    if (choices.empty() || !open) return;
    open({r, choices, selected, select});
  });
}

namespace {

/// .alert com TextField no Catalyst (UIAlertController do iOS 26): vidro desfocado por cima da tela, título no
/// meio, o campo em cápsula e os botões em cápsula, um embaixo do outro (medido na tela do Mac).
void drawTextAlert(SkCanvas& c, Ui& ui, SkSize size, const AlertOverlay& alert, const std::function<void()>& close, TextField* field) {
  ui.dropFastRedraws();
  const SkRect full = SkRect::MakeWH(size.width(), size.height());
  ui.block(full);
  const float px = 1 / 0.77f;  // pontos da tela do Mac em pontos do app
  const float width = 245.5f * px, inset = 27 * px;
  const float fieldHeight = 36.5f * px, buttonHeight = 36 * px, gap = 7 * px;
  const std::size_t count = std::max<std::size_t>(1, alert.buttons.size());
  const float fieldTop = 48 * px;
  const float height = fieldTop + (36.5f + 16) * px + static_cast<float>(count) * buttonHeight + static_cast<float>(count - 1) * gap + 29.5f * px;
  const SkRect panel = centered(full, width, height);
  const SkRRect shape = rounded(panel, 5 * px);
  // Sombra larga em volta e o contorno escuro fino por fora.
  shadow(c, shape, black(0.45f), 9 * px, 0, 6 * px);  // alerta do macOS: sigma medido 9 px
  stroke(c, rounded(panel.makeOutset(0.5f, 0.5f), 5 * px + 0.5f), black(0.5f), 1);
  {
    // Vidro: o que está atrás desfocado, mais saturado e escurecido, com um cinza claro somado.
    c.save();
    c.clipRRect(shape, true);
    SkColorMatrix matrix;
    matrix.setSaturation(1.5f);
    SkColorMatrix darken;
    darken.setScale(0.4f, 0.4f, 0.4f, 1);
    matrix.postConcat(darken);
    const auto blur = SkImageFilters::Blur(15 * px, 15 * px, SkTileMode::kClamp, nullptr);
    const auto glass = SkImageFilters::ColorFilter(SkColorFilters::Matrix(matrix), blur);
    const SkCanvas::SaveLayerRec rec(&panel, nullptr, glass.get(), 0);
    c.saveLayer(rec);
    c.restore();
    SkPaint plus;
    plus.setColor4f(hex(0x1c2024), nullptr);
    plus.setBlendMode(SkBlendMode::kPlus);
    c.drawRect(panel, plus);
    c.restore();
  }
  // Brilho fino na borda de cima.
  stroke(c, rounded(panel.makeInset(0.5f, 0.5f), 5 * px - 0.5f), white(0.18f), 1);
  {
    FaceScope regular(Face::system);  // o título do alerta com campo é de peso normal (medido)
    TextStyle title;
    title.size = 13 * px;
    title.color = white();
    text(c, alert.title, SkRect::MakeXYWH(panel.left() + inset / 2, panel.top() + 21 * px - lineHeight(13 * px) / 2, width - inset, lineHeight(13 * px)), title);
  }
  const SkRect fieldBox = SkRect::MakeXYWH(panel.left() + inset, panel.top() + fieldTop, width - inset * 2, fieldHeight);
  if (field) field->draw(c, fieldBox);
  float y = fieldBox.bottom() + 16 * px;
  FaceScope regular(Face::system);
  // UIAlertController com os botões um embaixo do outro: o de cancelar vai por último.
  std::vector<std::size_t> order;
  for (std::size_t i = 0; i < alert.buttons.size(); ++i)
    if (alert.buttons[i].role != AlertButton::Role::cancel) order.push_back(i);
  for (std::size_t i = 0; i < alert.buttons.size(); ++i)
    if (alert.buttons[i].role == AlertButton::Role::cancel) order.push_back(i);
  for (const std::size_t i : order) {
    const auto& button = alert.buttons[i];
    const SkRect r = SkRect::MakeXYWH(panel.left() + inset, y, width - inset * 2, buttonHeight);
    y += buttonHeight + gap;
    const std::string id = "alert." + std::to_string(i);
    fill(c, capsule(r), white(ui.pressed(id) ? 0.2f : 0.11f));
    TextStyle label;
    label.size = 13 * px;
    label.minScale = 0.6f;
    label.color = button.role == AlertButton::Role::destructive ? hex(0xff4246) : white(0.92f);
    text(c, button.label, r.makeInset(8, 0), label);
    auto action = button.action;
    auto withText = button.withText;
    ui.tap(id, r, [action, withText, close, field] {
      const std::string typed = field ? field->text() : std::string();
      close();
      if (action) action();
      if (withText) withText(typed);
    });
  }
}

}  // namespace

void drawAlert(SkCanvas& c, Ui& ui, SkSize size, const AlertOverlay& alert, [[maybe_unused]] const sk_sp<SkImage>& icon,
               const std::function<void()>& close, TextField* field) {
  if (alert.field) {
    drawTextAlert(c, ui, size, alert, close, field);
    return;
  }
  // Alerta do app Catalyst no macOS 26 (medido na tela do Mac): fundo escurecido, cartão de vidro escuro
  // com cantos grandes, título em negrito à esquerda e os botões em cápsula lado a lado.
  ui.dropFastRedraws();
  const SkRect full = SkRect::MakeWH(size.width(), size.height());
  ui.block(full);
  fill(c, full, hex(0x151515, 0.6f));
  const float px = 1 / 0.77f;  // medidas da tela do Mac em pontos do app
  const float width = 259 * px;
  const float titleInset = 22 * px, buttonInset = 15.5f * px;  // texto do Catalyst em x + 22 (medido em 2x)
  // Mensagem: o corpo de 17 pt do alerta do iOS 26 a 77% (13 pt, uma linha a cada 17 pt na tela do Mac).
  // O CoreText aperta o SF no tamanho do alerta (tracking da fonte do sistema); no Skia ele sai mais largo:
  // medido palavra por palavra no Mac, o título fica 1% e a mensagem 2% mais estreitos.
  const float titleSize = 13 * px * 0.99f, messageSize = 13 * px * 0.981f, buttonSize = 13 * px, titleSpacing = 1.5f * px;
  const float columnWidth = width - titleInset * 2;
  // Três botões ou mais: um embaixo do outro, com o título e a mensagem no meio (medido no Mac).
  const std::size_t count = std::max<std::size_t>(1, alert.buttons.size());
  const bool stacked = count > 2;
  const Align textAlign = stacked ? Align::center : Align::leading;
  float titleHeight = 0, messageHeight = 0, titleWidth = columnWidth;
  {
    FaceScope bold(Face::systemBold);
    titleWidth = pushOutWidth(alert.title, titleSize, columnWidth, 4);
    titleHeight = textHeight(alert.title, titleSize, titleWidth, 4);
    const float rows = std::round(titleHeight / lineHeight(titleSize));
    titleHeight += titleSpacing * std::max(0.0f, rows - 1);
  }
  float messageSpacing = 0;
  const float kMessageGap = 10 * px;  // do título à mensagem
  if (!alert.message.empty()) {
    FaceScope regular(Face::system);
    messageSpacing = std::max(0.0f, 17 * px - lineHeight(messageSize));
    messageHeight = textHeight(alert.message, messageSize, columnWidth, 8);
    const float rows = std::round(messageHeight / lineHeight(messageSize));
    messageHeight += messageSpacing * std::max(0.0f, rows - 1);
  }
  const float buttonHeight = 28 * px, gap = (stacked ? 6 : 8) * px;
  const float buttonsTop = (stacked ? 17 : 16) * px, bottomInset = (stacked ? 15.5f : 16.5f) * px;
  const float buttonsHeight = stacked ? buttonHeight * static_cast<float>(count) + gap * static_cast<float>(count - 1) : buttonHeight;
  const float height = 20 * px + titleHeight + (messageHeight > 0 ? kMessageGap + messageHeight : 0) + buttonsTop + buttonsHeight + bottomInset;
  // Centrado na janela inteira, com a barra de título (o alerta do Catalyst é uma janela própria).
  const SkRect window = SkRect::MakeLTRB(0, -ui.windowTop, size.width(), size.height());
  const SkRect panel = centered(window, width, height);
  const SkRRect shape = rounded(panel, 26 * px);
  shadow(c, shape, black(0.35f), 12, 0, 8);  // alerta do macOS: sigma medido 12
  fill(c, shape, hex(0x303133));
  stroke(c, shape, white(0.06f), 1);
  float y = panel.top() + 20 * px;
  {
    FaceScope bold(Face::systemBold);
    TextStyle title;
    title.size = titleSize;
    title.lines = 4;
    title.align = textAlign;
    title.color = hex(0xe8e9e9);
    title.lineSpacing = titleSpacing;
    const float titleLeft = stacked ? panel.centerX() - titleWidth / 2 : panel.left() + titleInset;
    text(c, alert.title, SkRect::MakeXYWH(titleLeft, y, titleWidth, titleHeight), title);
  }
  y += titleHeight;
  if (messageHeight > 0) {
    y += kMessageGap;
    FaceScope regular(Face::system);
    TextStyle message;
    message.size = messageSize;
    message.lines = 8;
    message.align = textAlign;
    message.color = white(0.85f);
    message.lineSpacing = messageSpacing;
    text(c, alert.message, SkRect::MakeXYWH(panel.left() + titleInset, y, columnWidth, messageHeight), message);
    y += messageHeight;
  }
  y += buttonsTop;
  const float rowWidth = width - buttonInset * 2;
  const float buttonWidth = stacked ? rowWidth : (rowWidth - gap * static_cast<float>(count - 1)) / static_cast<float>(count);
  FaceScope regular(Face::system);
  for (std::size_t i = 0; i < alert.buttons.size(); ++i) {
    const auto& button = alert.buttons[i];
    const float index = static_cast<float>(i);
    const SkRect r = stacked ? SkRect::MakeXYWH(panel.left() + buttonInset, y + index * (buttonHeight + gap), buttonWidth, buttonHeight)
                             : SkRect::MakeXYWH(panel.left() + buttonInset + index * (buttonWidth + gap), y, buttonWidth, buttonHeight);
    const std::string id = "alert." + std::to_string(i);
    const bool destructive = button.role == AlertButton::Role::destructive;
    const SkRRect buttonShape = capsule(r);
    fill(c, buttonShape, destructive ? hex(0x66373a) : hex(0x3f4044));
    if (ui.pressed(id)) fill(c, buttonShape, white(0.1f));
    TextStyle label;
    label.size = buttonSize;
    label.minScale = 0.6f;
    label.color = destructive ? hex(0xe6211a) : hex(0xe4e4e4);
    text(c, button.label, r.makeInset(8, 0), label);
    auto action = button.action;
    ui.tap(id, r, [action, close] { close(); if (action) action(); });
  }
}

}  // namespace bk

namespace bk {

// MARK: modal do knob

std::string KnobFocus::text(double value) const {
  if (format) return format(value);
  if (definition) return definition->text(definition->value(value));
  return std::to_string(static_cast<int>(std::lround(value * 100))) + "%";
}

void KnobFocus::setValue(double value) const {
  if (!std::isfinite(value) || !write) return;
  write(std::clamp(value, 0.0, 1.0));
}

void KnobFocus::adjust(int direction) const {
  const double current = read ? read() : 0;
  if (definition) setValue(definition->normalized(definition->stepped(definition->value(current), direction)));
  else setValue(current + step * direction);
}

void dialFace(SkCanvas& c, const SkRect& box, double value, Color tint) {
  const SkRect r = inset(box, 3);
  const float side = std::min(r.width(), r.height());
  const SkPoint center{r.centerX(), r.centerY()};
  const double v = std::clamp(value, 0.0, 1.0);
  SkPaint base(hex(0x282a2f));
  base.setAntiAlias(true);
  c.drawCircle(center, side / 2, base);
  // Circle().trim(0, valor * 0.75).stroke(largura 0.18).padding(0.1).rotationEffect(135°)
  if (v > 0) {
    const float radius = side / 2 - side * 0.1f;
    const SkRect oval = SkRect::MakeXYWH(center.x() - radius, center.y() - radius, radius * 2, radius * 2);
    SkPaint arc;
    arc.setAntiAlias(true);
    arc.setStyle(SkPaint::kStroke_Style);
    arc.setStrokeWidth(side * 0.18f);
    arc.setColor4f(opacity(tint, 0.55f));
    arc.setMaskFilter(SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, 3));  // .shadow(radius: 3)
    c.drawArc(oval, 135, static_cast<float>(v * 270), false, arc);
    arc.setMaskFilter(nullptr);
    arc.setColor4f(opacity(tint, 0.9f));
    c.drawArc(oval, 135, static_cast<float>(v * 270), false, arc);
  }
  const float knobRadius = side / 2 - side * 0.2f;
  const SkRect knob = SkRect::MakeXYWH(center.x() - knobRadius, center.y() - knobRadius, knobRadius * 2, knobRadius * 2);
  const SkRRect knobShape = SkRRect::MakeOval(knob);
  fillRadial(c, knobShape, {knob.left(), knob.top()}, side * 0.6f, {{hex(0x34373c), 0}, {hex(0x020304), 0.5f}, {black(), 1}});
  stroke(c, knobShape, white(0.16f), 1);
  stroke(c, SkRRect::MakeOval(knob.makeOutset(2, 2)), black(), 2);
  // Ponteiro: cápsula de 0.3 de altura, 0.18 acima do centro, girada de -135° a +135°.
  c.save();
  c.rotate(static_cast<float>(-135 + v * 270), center.x(), center.y());
  const float width = std::max(1.0f, side * 0.035f), height = side * 0.3f;
  fill(c, capsule(SkRect::MakeXYWH(center.x() - width / 2, center.y() - side * 0.18f - height / 2, width, height)), opacity(tint, 0.85f));
  c.restore();
}

SkSize knobFocusCardSize(const KnobFocus& focus, float maxWidth) {
  // VStack(spacing: 12) { nome 18; HStack(spacing: 14) { +/−; knob 118; fader 34 }; valor 16; [toggle] }
  const float row = 34 + 14 + 118 + 14 + 34;
  const float contentWidth = std::min(std::max(row, textWidth(focus.label, 18)), maxWidth - 56);
  const float labelHeight = std::min(textHeight(focus.label, 18, contentWidth), lineHeight(18) * 2);
  const float height = 22 + labelHeight + 12 + 118 + 12 + lineHeight(16) + (focus.toggle ? 12 + 34 : 0) + 18;
  return {contentWidth + 56, height};
}

bool drawKnobFocusCard(SkCanvas& c, Ui& ui, const SkRect& card, const std::shared_ptr<KnobFocus>& shared,
                       const std::function<void()>& redraw, const std::string& id) {
  KnobFocus& focus = *shared;
  const double now = ui.time();
  if (focus.repeatDirection != 0 && now >= focus.repeatAt) {
    focus.adjust(focus.repeatDirection);
    focus.repeatAt = now + 0.06;
  }
  const double value = focus.read ? std::clamp(focus.read(), 0.0, 1.0) : 0;
  const float row = 34 + 14 + 118 + 14 + 34;
  const float contentWidth = card.width() - 56;
  const float labelHeight = std::min(textHeight(focus.label, 18, contentWidth), lineHeight(18) * 2);
  const float valueHeight = lineHeight(16);
  const SkRRect shape = rounded(card, 22);
  {
    // .shadow(preta).shadow(cor): no SwiftUI a segunda sombra sai do cartão já com a primeira,
    // então o brilho da cor também nasce da sombra preta (fica mais largo e desce junto).
    ShadowLayer glow(c, card.makeOutset(25 * 1.5f + 16, 25 * 1.5f + 16), opacity(focus.tint, 0.22f), 15);
    ShadowLayer dark(c, card, black(0.7f), 25, 0, 16);
    fill(c, shape, hex(0x0d0c10, 0.96f));
    stroke(c, shape, opacity(focus.tint, 0.8f), 1.5f);
  }
  ui.block(card);

  TextStyle label;
  label.size = 18;
  label.lines = 2;
  float y = card.top() + 22;
  text(c, focus.label, SkRect::MakeXYWH(card.left() + 28, y, contentWidth, labelHeight), label);
  y += labelHeight + 12;

  const float left = card.centerX() - row / 2;
  auto stepButton = [&](const std::string& buttonId, const std::string& title, int direction, const SkRect& r) {
    const bool pressed = ui.pressed(buttonId);
    const SkRRect button = rounded(r, theme::buttonCornerRadius);
    fillVertical(c, button, {brightness(hex(0x343943), pressed ? 0.2f : 0), brightness(hex(0x121419), pressed ? 0.2f : 0)});
    stroke(c, button, opacity(focus.tint, 0.7f), 1);
    TextStyle style;
    style.size = 22;
    text(c, title, r, style);
    ui.drag(buttonId, r, [shared, direction, redraw](const DragInfo& info) {
      KnobFocus& focus = *shared;
      const double time = juce::Time::getMillisecondCounterHiRes() / 1000.0;
      if (info.phase == DragPhase::began) {
        focus.adjust(direction);
        focus.repeatDirection = direction;
        focus.repeatAt = time + 0.28;
      } else if (info.phase == DragPhase::ended) {
        focus.repeatDirection = 0;
        focus.lastTouch = time;
      }
      if (redraw) redraw();
    });
  };
  const float buttonsTop = y + (118 - 102) / 2;
  stepButton(id + ".plus", "+", 1, SkRect::MakeXYWH(left, buttonsTop, 34, 46));
  stepButton(id + ".minus", "\xE2\x88\x92", -1, SkRect::MakeXYWH(left, buttonsTop + 56, 34, 46));
  dialFace(c, SkRect::MakeXYWH(left + 48, y, 118, 118), value, focus.tint);

  // Fader: trilho de 8, alça 30 x 20 que anda 98 pontos; arrastar é relativo (tocar não pula).
  const SkRect fader = SkRect::MakeXYWH(left + 180, y, 34, 118);
  const SkRect track = SkRect::MakeXYWH(fader.centerX() - 4, fader.top(), 8, fader.height());
  fill(c, rounded(track, 3), hex(0x0b0c10));
  stroke(c, rounded(track, 3), opacity(hex(0x8e8e93), 0.6f), 1);
  const SkRect thumb = SkRect::MakeXYWH(fader.centerX() - 15, fader.top() + static_cast<float>((1 - value) * 98), 30, 20);
  shadow(c, rounded(thumb, 3), opacity(focus.tint, 0.45f), 5);
  fillVertical(c, rounded(thumb, 3), {hex(0x444b55), black(), hex(0x353b44)});
  stroke(c, rounded(thumb, 3), hex(0x8e8e93), 1);
  ui.drag(id + ".slider", fader, [shared, value, redraw](const DragInfo& info) {
    KnobFocus& focus = *shared;
    const double time = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    if (info.phase == DragPhase::began || !focus.slidingFrom) focus.slidingFrom = value;
    focus.setValue(*focus.slidingFrom - info.translation.y() / 98.0);
    if (info.phase == DragPhase::ended) {
      focus.slidingFrom.reset();
      focus.lastTouch = time;
    }
    if (redraw) redraw();
  });
  y += 118 + 12;

  TextStyle valueStyle;
  valueStyle.size = 16;
  valueStyle.color = focus.tint;
  text(c, focus.text(value), SkRect::MakeXYWH(card.left() + 28, y, contentWidth, valueHeight), valueStyle);
  y += valueHeight;
  if (focus.toggle) {
    y += 12;
    const bool on = focus.toggle->isOn && focus.toggle->isOn();
    DeckStyle style;
    style.palette = on ? Palette::purple : Palette::grey;
    style.selected = on;
    style.size = 12;
    auto toggle = focus.toggle;
    deckButton(c, ui, id + ".toggle", SkRect::MakeXYWH(card.centerX() - 85, y, 170, 34), toggle->title, style, [shared, toggle, on, redraw] {
      if (toggle->set) toggle->set(!on);
      shared->lastTouch = juce::Time::getMillisecondCounterHiRes() / 1000.0;
      if (redraw) redraw();
    });
  }
  return focus.repeatDirection != 0 || focus.slidingFrom.has_value();
}

bool drawKnobFocus(SkCanvas& c, Ui& ui, SkSize size, const std::shared_ptr<KnobFocus>& shared, const std::function<void()>& close,
                   const std::function<void()>& redraw) {
  ui.dropFastRedraws();
  KnobFocus& focus = *shared;
  const double now = ui.time();
  if (focus.lastTouch <= 0) focus.lastTouch = now;
  const bool wasInteracting = focus.repeatDirection != 0 || focus.slidingFrom.has_value();
  if (!wasInteracting && now - focus.lastTouch > 2.0) return false;

  const SkRect full = SkRect::MakeWH(size.width(), size.height());
  ui.block(full, close);
  const SkSize cardSize = knobFocusCardSize(focus, size.width() - 24);
  const SkRect card = centered(full, cardSize.width(), cardSize.height());
  const bool interacting = drawKnobFocusCard(c, ui, card, shared, redraw, "knob");
  // Repete o +/− segurado e confere os 2 s parado.
  // A margem cobre a sombra do cartão (raio 25, 16 para baixo): o quadro que o fecha apaga tudo.
  ui.animate(card, interacting ? 2 : 15, 44);
  return true;
}

}  // namespace bk
