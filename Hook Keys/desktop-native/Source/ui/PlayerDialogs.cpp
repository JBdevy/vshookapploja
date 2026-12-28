#include "ui/PlayerDialogs.h"

#include "ui/Widgets.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace bk {

namespace {

constexpr std::array<std::uint32_t, 16> kPresetHex{0xff453a, 0xff850a, 0xffd60a, 0xb9ed21, 0x30e66b, 0x18e0c1, 0x24d4ff, 0x4b8dff,
                                                    0x7478ff, 0xa866ff, 0xd14dff, 0xff45ce, 0xff4f8f, 0xff6347, 0xffb51b, 0x55e268};
constexpr std::array<int, 16> kPresetOrder{2, 7, 4, 12, 0, 9, 5, 14, 3, 11, 6, 15, 1, 10, 8, 13};
const char* const kBankLetters[] = {"A", "B", "C", "D", "E", "F"};
const char* const kDot = " \xC2\xB7 ";

Color presetColor(int index) { return hex(kPresetHex[static_cast<std::size_t>(std::clamp(index, 0, 15))]); }

/// O sheet do Catalyst: 620 x 680 no meio da janela inteira (com a barra de título), cantos de 16 pontos da tela.
SkRect sheetRect(SkSize size, float windowTop) {
  const SkRect window = SkRect::MakeLTRB(0, -windowTop, size.width(), size.height());
  return centered(window, std::min(620.0f, size.width() - 24), std::min(680.5f, size.height() - 24));
}
constexpr float kSheetRadius = 16 / 0.77f;

/// BronzeEditDialog dentro de `area` (a janela toda, ou o sheet quando o Learn abre de dentro dele).
DialogFrame dialogIn(SkCanvas& c, Ui& ui, const SkRect& area, const std::string& title, float height, bool inSheet) {
  ui.dropFastRedraws();
  if (inSheet) fill(c, rounded(area, kSheetRadius), hex(0x030406));
  else fill(c, area, hex(0x040406));
  ui.block(area);
  const float width = std::min(540.0f, std::max(1.0f, area.width() - 24));
  const float panelHeight = std::min(height, std::max(1.0f, area.height() - 24));
  DialogFrame frame;
  frame.panel = centered(area, width, panelHeight);
  fill(c, rounded(frame.panel, 14), theme::surface());
  const SkRect inner = inset(frame.panel, 20);
  TextStyle name;
  name.size = 20;
  name.color = theme::bronzeLight();
  text(c, title, SkRect::MakeXYWH(inner.left(), inner.top(), inner.width(), lineHeight(20)), name);
  frame.actions = SkRect::MakeLTRB(inner.left(), inner.bottom() - 44, inner.right(), inner.bottom());
  frame.content = SkRect::MakeLTRB(inner.left(), inner.top() + lineHeight(20) + 16, inner.right(), frame.actions.top() - 16);
  return frame;
}

/// Botão do deck com duas linhas (VStack(spacing: 3 ou 4) { título; detalhe 10 }).
void twoLineButton(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const std::string& title, const std::string& detail,
                   Palette palette, float spacing, std::function<void()> tap, bool enabled, bool selected = false,
                   std::optional<Color> detailColor = std::nullopt) {
  DeckStyle style;
  style.palette = palette;
  style.selected = selected;
  deckButton(c, ui, id, r, "", style, std::move(tap), {}, enabled);
  const bool dark = palette == Palette::grey || palette == Palette::dark || palette == Palette::red;
  const float total = lineHeight(12) + spacing + lineHeight(10);
  TextStyle top;
  top.size = 12;
  top.color = dark ? white() : black();
  top.minScale = 0.65f;
  if (!enabled) top.color = opacity(top.color, 0.45f);
  const SkRect area = inset(r, 6, 0);
  text(c, title, SkRect::MakeXYWH(area.left(), r.centerY() - total / 2, area.width(), lineHeight(12)), top);
  TextStyle bottom = top;
  bottom.size = 10;
  if (detailColor) bottom.color = *detailColor;
  text(c, detail, SkRect::MakeXYWH(area.left(), r.centerY() - total / 2 + lineHeight(12) + spacing, area.width(), lineHeight(10)), bottom);
}

/// Picker(.segmented) do Catalyst: trilho em cápsula e a pílula cinza no escolhido (medido no Mac).
void segmented(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const std::vector<std::string>& items, int selected,
               std::function<void(int)> choose) {
  fill(c, capsule(r), hex(0x24252d));
  const float segment = r.width() / static_cast<float>(items.size());
  const float pad = 2 / 0.77f;
  FaceScope face(Face::system);
  for (std::size_t i = 0; i < items.size(); ++i) {
    const SkRect cell = SkRect::MakeXYWH(r.left() + segment * static_cast<float>(i), r.top(), segment, r.height());
    if (static_cast<int>(i) == selected) fill(c, capsule(inset(cell, pad, pad)), hex(0x606069));
    TextStyle label;
    label.size = 13;
    label.color = static_cast<int>(i) == selected ? hex(0xe8e8e9) : white(ui.pressed(id + "." + std::to_string(i)) ? 0.6f : 0.885f);
    text(c, items[i], cell, label);
    ui.tap(id + "." + std::to_string(i), cell, [choose, i] { choose(static_cast<int>(i)); });
  }
}

}  // namespace

PlayerDialogs::PlayerDialogs(AppModel& model, juce::Component& parent, Host host)
    : model_(model),
      host_(std::move(host)),
      field_(parent, [this] { if (host_.redraw) host_.redraw(); }),
      numerator_(parent, [this] { if (host_.redraw) host_.redraw(); }, TextField::Style::number),
      denominator_(parent, [this] { if (host_.redraw) host_.redraw(); }, TextField::Style::number),
      favoriteField_(parent, [this] { if (host_.redraw) host_.redraw(); }),
      recordingField_(parent, [this] { if (host_.redraw) host_.redraw(); }) {
  recordingField_.onReturn = [this] { saveRecordingName(); };
  favoriteField_.onReturn = [this] { saveFavorite(); };
  favoriteField_.onEscape = [this] { closeFavorite(); };
  const auto commitSignature = [this] {
    const auto top = juce::String(numerator_.text()).trim(), bottom = juce::String(denominator_.text()).trim();
    if (top.isEmpty() || bottom.isEmpty()) return;
    const int numerator = top.getIntValue(), denominator = bottom.getIntValue();
    if (numerator < 1 || denominator < 1) return;
    model_.setTimeSignature(numerator, denominator <= 16 ? denominator : 4);
  };
  numerator_.onChange = commitSignature;
  denominator_.onChange = commitSignature;
  numerator_.onReturn = [this] { numerator_.show(std::to_string(model_.numerator()), "Numerador", 0, false); };
  denominator_.onReturn = [this] { denominator_.show(std::to_string(model_.denominator()), "Denominador", 0, false); };
}

bool PlayerDialogs::coverOpen() const {
  return preset_.has_value() || solo_ || metronome_ || favorite_.has_value() || (learn_ && !learn_->inSheet) ||
         model_.recordingToName().has_value() || recordingField_.visible();
}

bool PlayerDialogs::sheetOpen() const { return bank_.has_value() || tempo_ || name_.has_value(); }

std::string PlayerDialogs::mappingLabel(const std::string& target, const char* empty) const {
  const auto mapping = model_.controlMapping(target);
  return mapping ? mapping->label() + kDot + "CH " + std::to_string(mapping->channel) : empty;
}

void PlayerDialogs::confirmClear(const std::string& target, bool closeLearnAfter) {
  AlertOverlay alert;
  alert.title = "Limpar mapeamento?";
  if (closeLearnAfter) alert.message = "O mapeamento deste controle ser\xC3\xA1 removido.";
  alert.buttons.push_back({"Cancelar", AlertButton::Role::cancel, {}});
  alert.buttons.push_back({"Limpar", AlertButton::Role::destructive, [this, target, closeLearnAfter] {
                             model_.clearMidiMapping(target);
                             if (closeLearnAfter) closeLearn();
                           }});
  if (host_.openAlert) host_.openAlert(alert);
}

// MARK: abrir e fechar

void PlayerDialogs::openPresetEditor(int index) {
  if (index < 0 || index >= layout::bankCount * layout::slotsPerBank) return;
  const auto slot = model_.preset(index);
  preset_ = index;
  scroll_ = 0;
  presetNameShown_ = slot.name;
  presetColorShown_ = slot.color;
  presetColor_ = !slot.hasModules && slot.name == "Empty" ? kPresetOrder[static_cast<std::size_t>(index % 16)] : slot.color;
  if (!model_.presetTransferBusy()) model_.presetTransferMessage.clear();
  field_.show(slot.name == "Empty" ? "Preset" : slot.name, "Nome do preset", 20, false);
  field_.onReturn = nullptr;
  field_.onEscape = nullptr;
  if (host_.redraw) host_.redraw();
}

void PlayerDialogs::closePresetEditor() {
  preset_.reset();
  field_.hide();
  if (!model_.presetTransferBusy()) model_.presetTransferMessage.clear();
  if (host_.redraw) host_.redraw();
}

void PlayerDialogs::openBankEditor(int bank) {
  if (bank < 0 || bank >= layout::bankCount) return;
  bank_ = bank;
  bankAdvanced_ = false;
  bankNameShown_ = model_.presetBankName(bank);
  if (!model_.presetTransferBusy()) model_.presetTransferMessage.clear();
  field_.show(bankNameShown_, "Nome", 0, false);
  field_.onReturn = nullptr;
  field_.onEscape = [this] { closeBankEditor(); };
  if (host_.redraw) host_.redraw();
}

void PlayerDialogs::closeBankEditor() {
  bank_.reset();
  field_.hide();
  if (!model_.presetTransferBusy()) model_.presetTransferMessage.clear();
  if (host_.redraw) host_.redraw();
}

void PlayerDialogs::openTempo() {
  tempo_ = true;
  char value[16];
  std::snprintf(value, sizeof value, "%.1f", model_.tempo());
  field_.show(value, "BPM", 0, false);
  field_.onReturn = nullptr;
  field_.onEscape = [this] { closeTempo(); };
  // No Catalyst o Salvar abre apagado e só acende depois que o texto muda (medido no Mac).
  tempoEdited_ = false;
  field_.onChange = [this] { tempoEdited_ = true; };
  if (host_.redraw) host_.redraw();
}

void PlayerDialogs::closeTempo() {
  tempo_ = false;
  field_.onChange = nullptr;
  field_.hide();
  if (host_.redraw) host_.redraw();
}

void PlayerDialogs::openFavorite(int module) {
  favorite_ = module;
  scroll_ = 0;
  // O nome nasce com o nome original do timbre (até 40 letras).
  const auto sound = model_.moduleSoundName(module);
  favoriteField_.show(sound == "+" ? std::string() : juce::String(sound).substring(0, 40).toStdString(), "Nome do favorito", 40, false);
  if (host_.redraw) host_.redraw();
}

void PlayerDialogs::closeFavorite() {
  favorite_.reset();
  favoriteField_.hide();
  if (host_.redraw) host_.redraw();
}

void PlayerDialogs::saveFavorite() {
  if (!favorite_) return;
  if (model_.saveModuleFavorite(*favorite_, favoriteField_.text())) closeFavorite();
  else if (host_.redraw) host_.redraw();
}

void PlayerDialogs::openMetronome() {
  metronome_ = true;
  numerator_.show(std::to_string(model_.numerator()), "Numerador", 0, false);
  denominator_.show(std::to_string(model_.denominator()), "Denominador", 0, false);
  if (host_.redraw) host_.redraw();
}

void PlayerDialogs::closeMetronome() {
  metronome_ = false;
  numerator_.hide();
  denominator_.hide();
  if (host_.redraw) host_.redraw();
}

void PlayerDialogs::openSoloLearn() {
  solo_ = true;
  scroll_ = 0;
  if (host_.redraw) host_.redraw();
}

void PlayerDialogs::openLearn(const std::string& target) {
  Learn learn;
  learn.target = target;
  learn.inSheet = sheetOpen() && !coverOpen();
  if (const auto mapping = model_.controlMapping(target)) {
    learn.minimum = mapping->minimum;
    learn.maximum = mapping->maximum;
    learn.inverted = mapping->inverted;
  }
  learn_ = learn;
  model_.beginMidiLearn(target);
  if (host_.redraw) host_.redraw();
}

void PlayerDialogs::closeLearn() {
  if (!learn_) return;
  learn_.reset();
  model_.cancelMidiLearn();
  if (host_.redraw) host_.redraw();
}

bool PlayerDialogs::escape() {
  if (learn_) { closeLearn(); return true; }
  if (bank_) { closeBankEditor(); return true; }
  if (tempo_) { closeTempo(); return true; }
  if (name_) { closeName(); return true; }
  if (favorite_) { closeFavorite(); return true; }
  return false;
}

void PlayerDialogs::openName(const std::string& title, const std::string& value, std::function<void(const std::string&)> save) {
  name_ = NameSheet{title, std::move(save)};
  field_.show(value, "Nome", 0, false);
  field_.onReturn = nullptr;
  field_.onEscape = [this] { closeName(); };
  if (host_.redraw) host_.redraw();
}

void PlayerDialogs::closeName() {
  name_.reset();
  field_.hide();
  if (host_.redraw) host_.redraw();
}

void PlayerDialogs::nameSheet(SkCanvas& c, Ui& ui, const SkRect& sheet) {
  // BronzeNativeModal(title:) { TextField("Nome"); Button("Salvar") (verde, 44) }: o conteúdo rola (scrollable).
  const SkRect area = inset(sheet, 12);
  const float headerHeight = std::max(36.0f, lineHeight(20));
  TextStyle title;
  title.size = 20;
  title.color = theme::bronzeLight();
  title.align = Align::leading;
  text(c, name_->title, SkRect::MakeLTRB(area.left(), area.top(), area.right() - 100, area.top() + headerHeight), title);
  DeckStyle grey;
  grey.palette = Palette::grey;
  deckButton(c, ui, "name.sheet.back", SkRect::MakeXYWH(area.right() - 90, area.top() + (headerHeight - 36) / 2, 90, 36), "Voltar", grey,
             [this] { closeName(); });
  float y = area.top() + headerHeight + 6;
  field_.draw(c, SkRect::MakeXYWH(area.left(), y, area.width(), TextField::height()));
  y += TextField::height() + 8;
  DeckStyle green;
  green.palette = Palette::green;
  deckButton(c, ui, "name.sheet.save", SkRect::MakeXYWH(area.left(), y, area.width(), 44), "Salvar", green, [this] {
    auto save = name_->save;
    const auto value = field_.text();
    closeName();
    if (save) save(value);
  });
}

// MARK: desenho

float PlayerDialogs::beginScroll(Ui& ui, const SkRect& content) {
  // ScrollView do BronzeEditDialog: embaixo dos controles, só a roda.
  Gesture wheel;
  wheel.wheel = [this](float dy) {
    scroll_ = std::clamp(scroll_ - dy, 0.0f, overflow_);
    if (host_.redraw) host_.redraw();
  };
  ui.add("dialog.scroll", content, std::move(wheel));
  return content.top() - scroll_;
}

void PlayerDialogs::endScroll(Ui& ui, const DialogFrame& frame, float start, float bottom) {
  overflow_ = std::max(0.0f, bottom - start - frame.content.height());
  scroll_ = std::clamp(scroll_, 0.0f, overflow_);
  // O que ficou cortado fora da área não recebe clique.
  ui.block(SkRect::MakeLTRB(frame.panel.left(), frame.panel.top(), frame.panel.right(), frame.content.top()));
  ui.block(SkRect::MakeLTRB(frame.panel.left(), frame.content.bottom(), frame.panel.right(), frame.actions.top()));
}

void PlayerDialogs::renderCover(SkCanvas& c, Ui& ui, SkSize size) {
  if (model_.recordingToName() || recordingField_.visible()) {
    recordingNameDialog(c, ui, size);
    return;
  }
  if (preset_) presetEditor(c, ui, size);
  else if (solo_) soloDialog(c, ui, size);
  else if (metronome_) metronomeDialog(c, ui, size);
  else if (favorite_) favoriteDialog(c, ui, size);
  if (learn_ && !learn_->inSheet) learnDialog(c, ui, SkRect::MakeWH(size.width(), size.height()));
}

void PlayerDialogs::renderSheet(SkCanvas& c, Ui& ui, SkSize size) {
  ui.dropFastRedraws();
  const SkRect full = SkRect::MakeWH(size.width(), size.height());
  // O player atrás escurecido (medido no Mac: ~62% de um cinza bem escuro).
  fill(c, full, Color{0.078f, 0.078f, 0.086f, 0.62f});
  ui.block(full);
  const SkRect sheet = sheetRect(size, ui.windowTop);
  fill(c, rounded(sheet, kSheetRadius), hex(0x090c12));
  if (bank_) bankSheet(c, ui, sheet);
  else if (tempo_) tempoSheet(c, ui, sheet);
  else if (name_) nameSheet(c, ui, sheet);
  if (learn_ && learn_->inSheet) learnDialog(c, ui, sheet);
}

float PlayerDialogs::transferControls(SkCanvas& c, Ui& ui, const SkRect& row, std::optional<int> preset, std::optional<int> bank) {
  // BronzePresetTransferControls: HStack(spacing: 8) cinza; a mensagem embaixo (VStack(spacing: 4)).
  const bool enabled = !model_.presetTransferBusy() && !transferChooser_ && model_.persistenceAvailable() && !model_.isApplyingSnapshot();
  const int count = preset ? 3 : 2;
  const float width = (row.width() - 8 * static_cast<float>(count - 1)) / static_cast<float>(count);
  const bool isBank = !preset;
  const int index = preset ? *preset : bank.value_or(0);
  DeckStyle grey;
  grey.palette = Palette::grey;
  deckButton(c, ui, "transfer.export", SkRect::MakeXYWH(row.left(), row.top(), width, row.height()), isBank ? "Exportar banco" : "Export preset", grey,
             [this, isBank, index] {
               model_.presetTransferMessage.clear();
               // Mac, iPad e o desktop guardam os 10 módulos: o aviso dos celulares vem antes.
               if (host_.openAlert)
                 host_.openAlert({isBank ? "Exportar banco" : "Exportar preset", AppModel::kExportNotice,
                                  {{"Cancelar", AlertButton::Role::cancel, {}},
                                   {"Exportar", AlertButton::Role::normal, [this, isBank, index] { model_.exportPresetTransfer(isBank, index); }}}});
             }, {}, enabled);
  deckButton(c, ui, "transfer.import", SkRect::MakeXYWH(row.left() + width + 8, row.top(), width, row.height()), isBank ? "Importar banco" : "Import preset", grey,
             [this, isBank, index] {
               model_.presetTransferMessage.clear();
               transferChooser_ = std::make_unique<juce::FileChooser>(isBank ? "Importar banco" : "Import preset",
                                                                       juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.zip;*.ZIP");
               transferChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                             [this, isBank, index](const juce::FileChooser& chooser) {
                 const auto file = chooser.getResult();
                 juce::MessageManager::callAsync([this, isBank, index, file] {
                   transferChooser_.reset();
                   if (file != juce::File()) {
                     if (const auto answer = model_.inspectPresetTransfer(file, isBank, index)) {
                       if (answer->second) {
                         if (host_.openAlert)
                           host_.openAlert({isBank ? "Importar banco?" : "Importar preset?", answer->first,
                                            {{"Cancelar", AlertButton::Role::cancel, {}},
                                             {"Importar", AlertButton::Role::normal,
                                              [this, isBank, index, file] { model_.importPresetTransfer(file, isBank, index); }}}});
                       } else {
                         model_.presetTransferMessage = answer->first;
                       }
                     }
                   }
                   if (host_.redraw) host_.redraw();
                 });
               });
               if (host_.redraw) host_.redraw();
             }, {}, enabled);
  if (preset)
    deckButton(c, ui, "transfer.favorite", SkRect::MakeXYWH(row.left() + 2 * (width + 8), row.top(), width, row.height()), "Salvar nos Favoritos",
               grey, [this, index] { model_.presetTransferMessage = model_.savePresetFavorite(index); }, {}, enabled);
  float bottom = row.bottom();
  const auto& shown = model_.presetTransferMessage;
  if (!shown.empty()) {
    TextStyle message;
    message.size = 11;
    message.color = theme::secondary();
    message.lines = 10;
    const float height = textHeight(shown, 11, row.width());
    text(c, shown, SkRect::MakeXYWH(row.left(), bottom + 4, row.width(), height), message);
    bottom += 4 + height;
  }
  return bottom;
}

void PlayerDialogs::presetEditor(SkCanvas& c, Ui& ui, SkSize size) {
  const int index = *preset_;
  const auto slot = model_.preset(index);
  // Import preset troca o nome e a cor: o editor acompanha (o OK guarda os importados).
  if (slot.name != presetNameShown_) {
    presetNameShown_ = slot.name;
    field_.show(slot.name == "Empty" ? "Preset" : slot.name, "Nome do preset", 20, false);
  }
  if (slot.color != presetColorShown_) {
    presetColorShown_ = slot.color;
    presetColor_ = slot.color;
  }
  const auto frame = dialogIn(c, ui, SkRect::MakeWH(size.width(), size.height()),
                              "Preset " + std::to_string(index % 16 + 1) + kDot + "Banco " + kBankLetters[index / 16], 540, false);
  const SkRect& content = frame.content;
  c.save();
  c.clipRect(content, true);
  const float start = beginScroll(ui, content);
  float y = start;
  // VStack(alignment: .leading, spacing: 14)
  TextStyle label;
  label.size = 13;
  label.align = Align::leading;
  label.color = theme::primary();
  text(c, "Nome do preset", SkRect::MakeXYWH(content.left(), y, content.width(), lineHeight(13)), label);
  y += lineHeight(13) + 14;
  field_.draw(c, SkRect::MakeXYWH(content.left(), y, content.width(), TextField::height()));
  y += TextField::height() + 14;
  // Prévia: HStack { "02"; nome } preto 16 no degradê da cor (cantos 6).
  const Color color = presetColor(presetColor_);
  const SkRect preview = SkRect::MakeXYWH(content.left(), y, content.width(), 48);
  fillGradient(c, rounded(preview, 6), {preview.left(), preview.top()}, {preview.right(), preview.bottom()},
               {{color, 0}, {opacity(color, 0.68f), 1}});
  {
    char number[8];
    std::snprintf(number, sizeof number, "%02d", index % 16 + 1);
    const std::string name = field_.text();
    const float numberWidth = textWidth(number, 16);
    const float nameWidth = std::min(textWidth(name, 16), preview.width() - numberWidth - 8 - 16);
    const float left = preview.centerX() - (numberWidth + 8 + nameWidth) / 2;
    TextStyle style;
    style.size = 16;
    style.color = black();
    style.align = Align::leading;
    text(c, number, SkRect::MakeXYWH(left, preview.top(), numberWidth + 1, preview.height()), style);
    text(c, name, SkRect::MakeXYWH(left + numberWidth + 8, preview.top(), nameWidth + 1, preview.height()), style);
  }
  y += 48 + 14;
  // LazyVGrid de 8 colunas (espaço 8): as 16 cores, contorno branco 2 na escolhida.
  const float swatchWidth = (content.width() - 7 * 8) / 8;
  for (int value = 0; value < 16; ++value) {
    const SkRect swatch = SkRect::MakeXYWH(content.left() + static_cast<float>(value % 8) * (swatchWidth + 8),
                                           y + static_cast<float>(value / 8) * (30 + 8), swatchWidth, 30);
    fill(c, rounded(swatch, theme::buttonCornerRadius), presetColor(value));
    if (value == presetColor_) strokeBorder(c, rounded(swatch, theme::buttonCornerRadius), white(), 2);
    ui.tap("preset.editor.color." + std::to_string(value), swatch, [this, value] { presetColor_ = value; });
  }
  y += 30 * 2 + 8 + 14;
  // HStack(spacing: 8) { Learn (bronze, 2 linhas); Clean 90 (vermelho) } com 48; travado no Modo 1 · CC 91.
  const int mode = model_.compatibilityMode();
  const bool learnEnabled = mode != 1;
  const std::string target = "preset-slot:" + std::to_string(index % 16);
  const SkRect learn = SkRect::MakeXYWH(content.left(), y, content.width() - 8 - 90, 48);
  const auto mapping = model_.controlMapping(target);
  twoLineButton(c, ui, "preset.editor.learn", learn, mode == 2 ? "Learn PC" : mode == 3 ? "Learn Note" : "Learn CC",
                mapping ? mapping->label() : "Ainda n\xC3\xA3o mapeado", Palette::bronze, 3, [this, target] { openLearn(target); }, learnEnabled);
  DeckStyle red;
  red.palette = Palette::red;
  deckButton(c, ui, "preset.editor.clean", SkRect::MakeXYWH(learn.right() + 8, y, 90, 48), "Clean", red,
             [this, target] { confirmClear(target, false); }, {}, learnEnabled);
  y += 48 + 14;
  if (mode == 1) {
    TextStyle warning;
    warning.size = 11;
    warning.align = Align::leading;
    warning.color = swiftui::orange();
    text(c, "Desative o modo compatibilidade para mapear presets.", SkRect::MakeXYWH(content.left(), y, content.width(), lineHeight(11)), warning);
    y += lineHeight(11) + 14;
  }
  y = transferControls(c, ui, SkRect::MakeXYWH(content.left(), y, content.width(), 44), index, std::nullopt);
  endScroll(ui, frame, start, y);
  c.restore();
  // HStack(spacing: 8) { Voltar; OK }
  const SkRect& actions = frame.actions;
  const float half = (actions.width() - 8) / 2;
  configActionButton(c, ui, "preset.editor.back", SkRect::MakeXYWH(actions.left(), actions.top(), half, actions.height()), "Voltar",
                     [this] { closePresetEditor(); });
  DeckStyle green;
  green.palette = Palette::green;
  deckButton(c, ui, "preset.editor.ok", SkRect::MakeXYWH(actions.left() + half + 8, actions.top(), half, actions.height()), "OK", green,
             [this, index] {
               const std::string name = field_.text();
               const int color = presetColor_;
               const bool empty = !model_.preset(index).hasModules;
               closePresetEditor();
               if (empty) model_.savePreset(index, name, color);
               else model_.renamePreset(index, name, color);
             },
             {}, model_.persistenceAvailable() && !model_.isApplyingSnapshot());
}

void PlayerDialogs::learnDialog(SkCanvas& c, Ui& ui, const SkRect& area) {
  auto& learn = *learn_;
  const bool note = learn.target.rfind("note:", 0) == 0;
  const bool continuous = AppModel::midiTargetContinuous(learn.target);
  const std::string name = model_.midiTargetName(learn.target);
  const auto frame = dialogIn(c, ui, area, name.empty() ? "Mapeamento MIDI" : name, continuous ? 480 : 310, learn.inSheet);
  const SkRect& content = frame.content;
  c.save();
  c.clipRect(content, true);
  float y = content.top();
  // VStack(spacing: 12)
  {
    const std::string badge = note ? "NOTE" : "CC";
    const float width = textWidth(badge, 25) + 24, height = lineHeight(25) + 24;
    const SkRect box = SkRect::MakeXYWH(content.centerX() - width / 2, y, width, height);
    fill(c, rounded(box, 8), opacity(theme::bronze(), 0.2f));
    TextStyle style;
    style.size = 25;
    style.color = theme::primary();
    text(c, badge, box, style);
    y += height + 12;
  }
  TextStyle title;
  title.size = 18;
  title.color = theme::primary();
  text(c, note ? "Learn Note" : "Learn CC", SkRect::MakeXYWH(content.left(), y, content.width(), lineHeight(18)), title);
  y += lineHeight(18) + 12;
  const std::string message = model_.midiLearnMessage();
  TextStyle messageStyle;
  messageStyle.size = 12;
  messageStyle.lines = 6;
  messageStyle.color = theme::primary();
  const float messageHeight = message.empty() ? 0 : textHeight(message, 12, content.width());
  if (!message.empty()) text(c, message, SkRect::MakeXYWH(content.left(), y, content.width(), messageHeight), messageStyle);
  y += messageHeight + 12;
  std::string current = "Ainda n\xC3\xA3o mapeado";
  if (note && model_.learnNoteCandidate()) current = "Mapeamento: Nota " + std::to_string(*model_.learnNoteCandidate()) + kDot + "CH 10";
  if (!note && model_.learnCandidate())
    current = "Mapeamento: " + model_.learnCandidate()->label() + kDot + "CH " + std::to_string(model_.learnCandidate()->channel);
  TextStyle mappingStyle;
  mappingStyle.size = 11;
  mappingStyle.color = theme::bronzeLight();
  text(c, current, SkRect::MakeXYWH(content.left(), y, content.width(), lineHeight(11)), mappingStyle);
  y += lineHeight(11) + 12;
  if (continuous) {
    DeckStyle invert;
    invert.palette = learn.inverted ? Palette::green : Palette::grey;
    invert.selected = learn.inverted;
    deckButton(c, ui, "learn.invert", SkRect::MakeXYWH(content.left(), y, content.width(), 34), "Inverter", invert,
               [this] { learn_->inverted = !learn_->inverted; });
    y += 34 + 12;
    const float half = (content.width() - 8) / 2;
    for (int low = 1; low >= 0; --low) {
      const bool chosen = learn.minimumEnd == static_cast<bool>(low);
      DeckStyle style;
      style.palette = chosen ? Palette::bronze : Palette::grey;
      style.selected = chosen;
      const double value = low ? learn.minimum : learn.maximum;
      deckButton(c, ui, low ? "learn.minimum" : "learn.maximum",
                 SkRect::MakeXYWH(content.left() + (low ? 0 : half + 8), y, half, 38),
                 std::string(low ? "M\xC3\xADnimo  " : "M\xC3\xA1ximo  ") + model_.mappedControlText(learn.target, value), style,
                 [this, low] { learn_->minimumEnd = static_cast<bool>(low); });
    }
    y += 38 + 12;
    // As duas alças: trilho cinza, o trecho entre elas em bronze claro.
    const SkRect track = SkRect::MakeXYWH(content.left(), y, content.width(), 32);
    const float width = std::max(1.0f, track.width() - 24);
    const float mid = track.centerY();
    fill(c, capsule(SkRect::MakeXYWH(track.left() + 12, mid - 3, width, 6)), opacity(hex(0x8e8e93), 0.35f));
    fill(c, capsule(SkRect::MakeXYWH(track.left() + 12 + width * static_cast<float>(learn.minimum), mid - 3,
                                     std::max(1.0f, width * static_cast<float>(learn.maximum - learn.minimum)), 6)),
         theme::bronzeLight());
    for (int pass = 0; pass < 2; ++pass) {
      // A alça escolhida fica por cima.
      const bool low = (pass == 0) != learn.minimumEnd;
      const double value = low ? learn.minimum : learn.maximum;
      const SkPoint center{track.left() + 12 + width * static_cast<float>(value), mid};
      fill(c, capsule(SkRect::MakeXYWH(center.x() - 12, center.y() - 12, 24, 24)), learn.minimumEnd == low ? theme::bronzeLight() : white());
    }
    for (int pass = 0; pass < 2; ++pass) {
      const bool low = (pass == 0) != learn.minimumEnd;
      const double value = low ? learn.minimum : learn.maximum;
      const SkRect knob = SkRect::MakeXYWH(track.left() + width * static_cast<float>(value), mid - 16, 24, 32);
      ui.drag(low ? "learn.low" : "learn.high", knob, [this, low, left = track.left(), width](const DragInfo& drag) {
        learn_->minimumEnd = low;
        const double n = std::clamp((drag.location.x() - left - 12) / width, 0.0f, 1.0f);
        if (low) learn_->minimum = std::min(learn_->maximum, n);
        else learn_->maximum = std::max(learn_->minimum, n);
        if (host_.redraw) host_.redraw();
      });
    }
    y += 32 + 12;
    TextStyle caption;
    caption.size = 10;
    caption.color = theme::secondary();
    caption.lines = 3;
    const std::string hint = "Arraste as duas al\xC3\xA7" "as para definir o m\xC3\xADnimo e o m\xC3\xA1ximo do curso do CC.";
    text(c, hint, SkRect::MakeXYWH(content.left(), y, content.width(), textHeight(hint, 10, content.width())), caption);
  }
  c.restore();
  // HStack(spacing: 8) { Voltar; Clean; OK }
  const SkRect& actions = frame.actions;
  const float third = (actions.width() - 16) / 3;
  configActionButton(c, ui, "learn.back", SkRect::MakeXYWH(actions.left(), actions.top(), third, actions.height()), "Voltar", [this] { closeLearn(); });
  DeckStyle red;
  red.palette = Palette::red;
  deckButton(c, ui, "learn.clean", SkRect::MakeXYWH(actions.left() + third + 8, actions.top(), third, actions.height()), "Clean", red,
             [this, target = learn.target] { confirmClear(target, true); });
  DeckStyle green;
  green.palette = Palette::green;
  const bool canConfirm = note ? model_.learnNoteCandidate().has_value() : model_.learnCandidate().has_value();
  deckButton(c, ui, "learn.ok", SkRect::MakeXYWH(actions.left() + 2 * (third + 8), actions.top(), third, actions.height()), "OK", green,
             [this] {
               const auto value = *learn_;
               model_.commitMidiLearn(value.target, value.minimum, value.maximum, value.inverted);
               closeLearn();
             },
             {}, canConfirm);
}

void PlayerDialogs::bankSheet(SkCanvas& c, Ui& ui, const SkRect& sheet) {
  const int bank = *bank_;
  // Importar banco: o campo mostra o nome importado (o Salvar guarda ele).
  if (model_.presetBankName(bank) != bankNameShown_) {
    bankNameShown_ = model_.presetBankName(bank);
    field_.show(bankNameShown_, "Nome", 0, false);
  }
  // BronzeNativeModal: VStack(spacing: 6) { título + Voltar 90x36; conteúdo }.padding(12)
  const SkRect area = inset(sheet, 12);
  const float headerHeight = std::max(36.0f, lineHeight(20));
  TextStyle title;
  title.size = 20;
  title.color = theme::bronzeLight();
  title.align = Align::leading;
  text(c, "Banco " + model_.presetBankName(bank), SkRect::MakeLTRB(area.left(), area.top(), area.right() - 100, area.top() + headerHeight), title);
  DeckStyle grey;
  grey.palette = Palette::grey;
  deckButton(c, ui, "bank.editor.back", SkRect::MakeXYWH(area.right() - 90, area.top() + (headerHeight - 36) / 2, 90, 36), "Voltar", grey,
             [this] { closeBankEditor(); });
  // ScrollView { VStack(spacing: 10) {...}.padding(12) }
  const SkRect content = SkRect::MakeLTRB(area.left() + 12, area.top() + headerHeight + 6 + 12, area.right() - 12, area.bottom() - 12);
  float y = content.top();
  field_.draw(c, SkRect::MakeXYWH(content.left(), y, content.width(), TextField::height()));
  y += TextField::height() + 10;
  const float half = (content.width() - 8) / 2;
  DeckStyle bronze;
  bronze.palette = Palette::bronze;
  deckButton(c, ui, "bank.editor.learn", SkRect::MakeXYWH(content.left(), y, half, 38), "Learn CC", bronze,
             [this, bank] { openLearn("bank:" + std::to_string(bank)); });
  deckButton(c, ui, "bank.editor.advanced", SkRect::MakeXYWH(content.left() + half + 8, y, half, 38), "Advanced", bronze,
             [this] { bankAdvanced_ = !bankAdvanced_; });
  y += 38 + 10;
  if (bankAdvanced_) {
    segmented(c, ui, "bank.editor.mode", SkRect::MakeXYWH(content.left(), y, content.width(), 32.5f), {"Default", "Master", "Remap"},
              model_.bankFaderMode(bank), [this, bank](int mode) { model_.setBankFaderMode(bank, mode); });
    y += 32.5f + 8.7f;  // o Picker do Catalyst fica 1 ponto mais perto do que vem embaixo (medido)
  }
  deckButton(c, ui, "bank.editor.copy", SkRect::MakeXYWH(content.left(), y, half, 38), "Copiar banco", grey, [this, bank] {
    auto copy = model_.copyBank(bank);
    if (copy.isObject()) {
      copiedBank_ = copy;
      copiedBankSource_ = bank;
      closeBankEditor();
    }
  });
  deckButton(c, ui, "bank.editor.paste", SkRect::MakeXYWH(content.left() + half + 8, y, half, 38), "Colar banco", grey,
             [this, bank] {
               AlertOverlay alert;
               alert.title = "Substituir os presets do banco " + model_.presetBankName(bank) + "?";
               alert.buttons.push_back({"Cancelar", AlertButton::Role::cancel, {}});
               alert.buttons.push_back({"Colar banco", AlertButton::Role::destructive, [this, bank] {
                                          if (copiedBank_.isObject()) model_.pasteBank(copiedBank_, bank);
                                          closeBankEditor();
                                        }});
               if (host_.openAlert) host_.openAlert(alert);
             },
             {}, copiedBank_.isObject() && copiedBankSource_ != bank);
  y += 38 + 10;
  y = transferControls(c, ui, SkRect::MakeXYWH(content.left(), y, content.width(), 38), std::nullopt, bank) + 10;
  DeckStyle green;
  green.palette = Palette::green;
  deckButton(c, ui, "bank.editor.save", SkRect::MakeXYWH(content.left(), y, content.width(), 38), "Salvar", green, [this, bank] {
    const std::string name = field_.text();
    closeBankEditor();
    model_.renamePresetBank(bank, name);
  });
}

void PlayerDialogs::tempoSheet(SkCanvas& c, Ui& ui, const SkRect& sheet) {
  const SkRect area = inset(sheet, 12);
  const float headerHeight = std::max(36.0f, lineHeight(20));
  TextStyle title;
  title.size = 20;
  title.color = theme::bronzeLight();
  title.align = Align::leading;
  text(c, "BPM", SkRect::MakeLTRB(area.left(), area.top(), area.right() - 100, area.top() + headerHeight), title);
  DeckStyle grey;
  grey.palette = Palette::grey;
  deckButton(c, ui, "tempo.editor.back", SkRect::MakeXYWH(area.right() - 90, area.top() + (headerHeight - 36) / 2, 90, 36), "Voltar", grey,
             [this] { closeTempo(); });
  // ScrollView { VStack(spacing: 12) {...}.padding(20) }
  const SkRect content = SkRect::MakeLTRB(area.left() + 20, area.top() + headerHeight + 6 + 20, area.right() - 20, area.bottom() - 20);
  float y = content.top();
  field_.draw(c, SkRect::MakeXYWH(content.left(), y, content.width(), TextField::height()));
  y += TextField::height() + 12;
  TextStyle range;
  range.size = 12;
  range.color = theme::primary();
  text(c, "60 a 300 BPM", SkRect::MakeXYWH(content.left(), y, content.width(), lineHeight(12)), range);
  y += lineHeight(12) + 12;
  const float half = (content.width() - 8) / 2;
  deckButton(c, ui, "tempo.editor.learn", SkRect::MakeXYWH(content.left(), y, half, 44), "Learn CC \xC2\xB7 Tap Tempo", grey,
             [this] { openLearn("tap"); });
  deckButton(c, ui, "tempo.editor.clean", SkRect::MakeXYWH(content.left() + half + 8, y, half, 44), "Clean", grey,
             [this] { confirmClear("tap", false); });
  y += 44 + 12;
  const std::string typed = juce::String(field_.text()).trim().replace(",", ".").toStdString();
  std::optional<double> value;
  if (!typed.empty()) {
    char* end = nullptr;
    const double parsed = std::strtod(typed.c_str(), &end);
    if (end != nullptr && *end == '\0' && parsed >= 60 && parsed <= 300) value = parsed;
  }
  DeckStyle green;
  green.palette = Palette::green;
  deckButton(c, ui, "tempo.editor.save", SkRect::MakeXYWH(content.left(), y, content.width(), 44), "Salvar", green,
             [this, value] {
               if (!value) return;
               closeTempo();
               model_.setTempo(*value);
             },
             {}, tempoEdited_ && value.has_value());
}

void PlayerDialogs::soloDialog(SkCanvas& c, Ui& ui, SkSize size) {
  const auto frame = dialogIn(c, ui, SkRect::MakeWH(size.width(), size.height()), "SOLO dos m\xC3\xB3" "dulos", 350, false);
  const SkRect& content = frame.content;
  c.save();
  c.clipRect(content, true);
  const float start = beginScroll(ui, content);
  float y = start;
  const std::string intro = "Escolha o m\xC3\xB3" "dulo e mova o controle MIDI que vai ligar e desligar o SOLO dele.";
  TextStyle introStyle;
  introStyle.size = 12;
  introStyle.lines = 4;
  introStyle.color = theme::primary();
  const float introHeight = textHeight(intro, 12, content.width());
  text(c, intro, SkRect::MakeXYWH(content.left(), y, content.width(), introHeight), introStyle);
  y += introHeight + 12;
  // LazyVGrid de 3 colunas (6 de espaço), botões de 52.
  const float width = (content.width() - 2 * 6) / 3;
  for (int position = 0; position < layout::moduleCount; ++position) {
    const int module = layout::moduleIDs[static_cast<std::size_t>(position)];
    const SkRect cell = SkRect::MakeXYWH(content.left() + static_cast<float>(position % 3) * (width + 6),
                                         y + static_cast<float>(position / 3) * (52 + 6), width, 52);
    const auto mapping = model_.controlMapping("solo:" + std::to_string(module));
    twoLineButton(c, ui, "solo.learn." + std::to_string(module), cell,
                  "M\xC3\xB3" "dulo " + std::to_string(layout::moduleNumber(module)) + kDot + "SOLO",
                  mapping ? "CC " + std::to_string(mapping->controller) + kDot + "CH " + std::to_string(mapping->channel) : "Ainda n\xC3\xA3o mapeado",
                  Palette::bronze, 4, [this, module] { openLearn("solo:" + std::to_string(module)); }, true,
                  model_.soloModule() == module, theme::bronzeLight());
  }
  y += 4 * 52 + 3 * 6;
  endScroll(ui, frame, start, y);
  c.restore();
  configActionButton(c, ui, "solo.back", frame.actions, "Voltar", [this] {
    solo_ = false;
    if (host_.redraw) host_.redraw();
  });
}

void PlayerDialogs::metronomeDialog(SkCanvas& c, Ui& ui, SkSize size) {
  const auto frame = dialogIn(c, ui, SkRect::MakeWH(size.width(), size.height()), "Metr\xC3\xB4nomo", 330, false);
  const SkRect& content = frame.content;
  float y = content.top();
  // HStack(spacing: 10) { A-B; compasso; 2x } com 54, .padding(10) no painel (cantos 15, borda).
  const SkRect panel = SkRect::MakeXYWH(content.left(), y, content.width(), 54 + 20);
  fill(c, rounded(panel, 15), theme::playerPanel());
  strokeBorder(c, rounded(panel, 15), theme::panelBorder(), 1);
  const SkRect row = inset(panel, 10);
  const float third = (row.width() - 20) / 3;
  const bool accent = model_.metronomeAccent(), doubleTime = model_.metronomeDoubleTime();
  DeckStyle accentStyle;
  accentStyle.palette = accent ? Palette::bronze : Palette::grey;
  accentStyle.selected = accent;
  accentStyle.size = 15;
  deckButton(c, ui, "metronome.accent", SkRect::MakeXYWH(row.left(), row.top(), third, row.height()), "A-B", accentStyle,
             [this, accent, doubleTime] { model_.setMetronomeOptions(!accent, doubleTime); });
  {
    // HStack(spacing: 6) { numerador; "/"; denominador } no meio.
    const SkRect middle = SkRect::MakeXYWH(row.left() + third + 10, row.top(), third, row.height());
    const float slash = textWidth("/", 24);
    const float fieldWidth = std::max(38.0f, (middle.width() - slash - 12) / 2);
    const float fieldHeight = std::max(44.0f, lineHeight(24));
    const float top = middle.centerY() - fieldHeight / 2;
    numerator_.draw(c, SkRect::MakeXYWH(middle.left(), top, fieldWidth, fieldHeight));
    TextStyle slashStyle;
    slashStyle.size = 24;
    slashStyle.color = theme::bronzeLight();
    text(c, "/", SkRect::MakeXYWH(middle.left() + fieldWidth + 6, middle.top(), slash, middle.height()), slashStyle);
    denominator_.draw(c, SkRect::MakeXYWH(middle.left() + fieldWidth + 12 + slash, top, fieldWidth, fieldHeight));
  }
  DeckStyle doubleStyle;
  doubleStyle.palette = doubleTime ? Palette::bronze : Palette::grey;
  doubleStyle.selected = doubleTime;
  doubleStyle.size = 15;
  deckButton(c, ui, "metronome.double", SkRect::MakeXYWH(row.right() - third, row.top(), third, row.height()), "2x", doubleStyle,
             [this, accent, doubleTime] { model_.setMetronomeOptions(accent, !doubleTime); });
  y = panel.bottom() + 12;
  // HStack(spacing: 4): Click 1 a 5 (42).
  const float clickWidth = (content.width() - 4 * 4) / 5;
  for (int sound = 1; sound <= 5; ++sound) {
    DeckStyle style;
    const bool chosen = model_.metronomeClickSound() == sound;
    style.palette = chosen ? Palette::bronze : Palette::grey;
    style.selected = chosen;
    deckButton(c, ui, "metronome.click." + std::to_string(sound),
               SkRect::MakeXYWH(content.left() + static_cast<float>(sound - 1) * (clickWidth + 4), y, clickWidth, 42),
               "Click " + std::to_string(sound), style, [this, sound] { model_.selectMetronomeClick(sound); });
  }
  y += 42 + 12;
  // HStack(spacing: 8) { Learn CC · ON / OFF (2 linhas); Clean 76 } com 46.
  const SkRect learn = SkRect::MakeXYWH(content.left(), y, content.width() - 8 - 76, 46);
  twoLineButton(c, ui, "metronome.learn", learn, "Learn CC \xC2\xB7 ON / OFF", mappingLabel("click", "N\xC3\xA3o mapeado"), Palette::grey, 4,
                [this] { openLearn("click"); }, true);
  DeckStyle grey;
  grey.palette = Palette::grey;
  deckButton(c, ui, "metronome.clean", SkRect::MakeXYWH(learn.right() + 8, y, 76, 46), "Clean", grey, [this] { confirmClear("click", false); });
  configActionButton(c, ui, "metronome.back", frame.actions, "Voltar", [this] { closeMetronome(); });
}

void PlayerDialogs::favoriteDialog(SkCanvas& c, Ui& ui, SkSize size) {
  // BronzeEditDialog("Salvar favorito", 400): VStack(spacing: 12) { pergunta 13; nome 18; "Ele entra como" 15; nota 10 }
  const int module = *favorite_;
  const auto frame = dialogIn(c, ui, SkRect::MakeWH(size.width(), size.height()), "Salvar favorito", 400, false);
  const SkRect& content = frame.content;
  const auto sound = model_.moduleSoundName(module);
  const bool hasSound = layout::isSampleModule(module) && sound != "+";
  c.save();
  c.clipRect(content, true);
  const float start = beginScroll(ui, content);
  float y = start;
  auto paragraph = [&](const std::string& value, float textSize, Color color) {
    const float height = textHeight(value, textSize, content.width());
    TextStyle style;
    style.size = textSize;
    style.lines = 100;
    style.color = color;
    text(c, value, SkRect::MakeXYWH(content.left(), y, content.width(), height), style);
    y += height + 12;
  };
  if (hasSound) {
    paragraph("Salvar o timbre " + sound + " com toda a configura\xC3\xA7\xC3\xA3o do m\xC3\xB3" "dulo " + std::to_string(layout::moduleNumber(module)) +
                  " em Favorites?",
              13, theme::primary());
    favoriteField_.draw(c, SkRect::MakeXYWH(content.left(), y, content.width(), favoriteField_.boxHeight()));
    y += favoriteField_.boxHeight() + 12;
    const auto typed = juce::String(favoriteField_.text()).trim().toStdString();
    const auto finalName = juce::String(cleanName(typed.empty() ? sound : typed, "Favorito")).substring(0, 40).toStdString();
    paragraph("Ele entra como " + AppModel::favoriteLabel(static_cast<int>(model_.moduleFavorites().size()), finalName), 15, theme::primary());
    paragraph("Ao escolher o favorito na biblioteca, o timbre e os ajustes voltam para o m\xC3\xB3" "dulo. O volume e o ON/OFF do m\xC3\xB3" "dulo n\xC3\xA3o mudam.",
              10, theme::secondary());
  } else {
    paragraph("Escolha um timbre neste m\xC3\xB3" "dulo antes de salvar um favorito.", 13, theme::primary());
  }
  c.restore();
  endScroll(ui, frame, start, y - 12);
  // HStack(spacing: 8) { Voltar; Salvar (verde) }
  const float half = (frame.actions.width() - 8) / 2;
  configActionButton(c, ui, "favorite.back", SkRect::MakeXYWH(frame.actions.left(), frame.actions.top(), half, frame.actions.height()), "Voltar",
                     [this] { closeFavorite(); });
  DeckStyle green;
  green.palette = Palette::green;
  deckButton(c, ui, "favorite.save", SkRect::MakeXYWH(frame.actions.right() - half, frame.actions.top(), half, frame.actions.height()), "Salvar", green,
             [this] { saveFavorite(); }, {}, hasSound);
}

void PlayerDialogs::recordingNameDialog(SkCanvas& c, Ui& ui, SkSize size) {
  const auto& pending = model_.recordingToName();
  if (!pending) {
    recordingField_.hide();
    recordingShown_.clear();
    return;
  }
  if (recordingShown_ != *pending) {
    // A gravação parou com outra tela aberta por cima do player: ela fecha (o nome vem primeiro).
    if (preset_) closePresetEditor();
    if (bank_) closeBankEditor();
    if (tempo_) closeTempo();
    if (name_) closeName();
    if (metronome_) closeMetronome();
    if (favorite_) closeFavorite();
    if (learn_) closeLearn();
    solo_ = false;
    recordingShown_ = *pending;
    recordingField_.show(model_.nextRecordingName(), "Nome da grava\xC3\xA7\xC3\xA3o", 0, false);
  }
  // BronzeEditDialog("Salvar gravação", 260): VStack(spacing: 10) { nome; "Fica na playlist My Record." 11 } .padding(.top, 8)
  const auto frame = dialogIn(c, ui, SkRect::MakeWH(size.width(), size.height()), "Salvar grava\xC3\xA7\xC3\xA3o", 260, false);
  const SkRect& content = frame.content;
  float y = content.top() + 8;
  recordingField_.draw(c, SkRect::MakeXYWH(content.left(), y, content.width(), recordingField_.boxHeight()));
  y += recordingField_.boxHeight() + 10;
  TextStyle note;
  note.size = 11;
  note.color = theme::secondary();
  text(c, "Fica na playlist My Record.", SkRect::MakeXYWH(content.left(), y, content.width(), lineHeight(11)), note);
  DeckStyle green;
  green.palette = Palette::green;
  const bool named = juce::String(recordingField_.text()).trim().isNotEmpty();
  deckButton(c, ui, "recording.save", frame.actions, "Salvar", green, [this] { saveRecordingName(); }, {}, named);
}

void PlayerDialogs::saveRecordingName() {
  const auto pending = model_.recordingToName();
  const auto name = recordingField_.text();
  if (!pending || juce::String(name).trim().isEmpty()) return;
  recordingField_.hide();
  recordingShown_.clear();
  model_.saveRecording(*pending, name);
  if (host_.redraw) host_.redraw();
}

}  // namespace bk
