#include "platform/PickedFiles.h"
#include "ui/LibraryScreen.h"

#include "ui/EditorKit.h"

#include "include/core/SkPathBuilder.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace bk {

namespace {

constexpr std::uint32_t kUserColor = 0x7254bb;        // SF2 do User (roxo)
constexpr std::uint32_t kUserFolderColor = 0x2f7ce6;  // pasta User (azul)
constexpr std::uint32_t kFavoritesColor = 0xf2c230;   // pasta Favorites (amarelo)
constexpr float kTileHeight = 46;
constexpr float kTileSpacing = 6;
constexpr float kBandHeight = 28;

std::string gigabytes(double bytes) {
  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "%.2f GB", bytes / 1073741824.0);
  return buffer;
}

/// ByteCountFormatter(.file) em português: decimal, vírgula.
std::string fileSize(std::int64_t bytes) {
  char buffer[32];
  if (bytes < 1000) std::snprintf(buffer, sizeof(buffer), "%lld bytes", static_cast<long long>(bytes));
  else if (bytes < 1000000) std::snprintf(buffer, sizeof(buffer), "%.0f KB", static_cast<double>(bytes) / 1e3);
  else if (bytes < 1000000000) std::snprintf(buffer, sizeof(buffer), "%.1f MB", static_cast<double>(bytes) / 1e6);
  else std::snprintf(buffer, sizeof(buffer), "%.2f GB", static_cast<double>(bytes) / 1e9);
  std::string out(buffer);
  std::replace(out.begin(), out.end(), '.', ',');
  return out;
}

/// Text(date, style: .date) em português: "19 de dezembro de 2026".
std::string longDate(const std::string& iso) {
  static const char* months[] = {"janeiro", "fevereiro", "mar\xC3\xA7o", "abril", "maio", "junho", "julho",
                                 "agosto", "setembro", "outubro", "novembro", "dezembro"};
  int year = 0, month = 0, day = 0;
  if (std::sscanf(iso.c_str(), "%d-%d-%d", &year, &month, &day) != 3 || month < 1 || month > 12) return {};
  return std::to_string(day) + " de " + months[month - 1] + " de " + std::to_string(year);
}

/// BronzeCatalogSurface: degradê de luz sobre a cor, cantos de botão e contorno na cor.
void catalogSurface(SkCanvas& c, const SkRect& r, std::uint32_t color, bool pressed = false) {
  const SkRRect shape = rounded(r, theme::buttonCornerRadius);
  const Color base = brightness(hex(color), pressed ? -0.1f : 0);
  fill(c, shape, base);
  fillGradient(c, shape, {r.left(), r.top()}, {r.right(), r.bottom()}, {{white(0.24f), 0}, {white(0.04f), 0.42f}, {black(0.62f), 1}});
  stroke(c, shape, opacity(hex(color), 0.8f), 1);
}

/// BronzeLibraryListRow: escura com a faixa da cor; a escolhida fica verde com borda branca.
void listRow(SkCanvas& c, const SkRect& r, const std::string& name, std::uint32_t color, bool on, float fontSize, bool pressed) {
  if (on) {
    catalogSurface(c, r, 0x2cf604);
    strokeBorder(c, rounded(r, 6), white(), 2);
  } else {
    fill(c, rounded(r, 6), white(pressed ? 0.12f : 0.06f));
    strokeBorder(c, rounded(r, 6), white(0.08f), 1);
    fill(c, rounded(SkRect::MakeXYWH(r.left() + 8, r.top() + 6, 5, r.height() - 12), 2), hex(color));
  }
  TextStyle style;
  style.size = fontSize;
  style.lines = 2;
  style.minScale = 0.7f;
  style.align = Align::leading;
  style.color = on ? black() : white();
  text(c, name, SkRect::MakeLTRB(r.left() + 8 + 5 + 8, r.top() + 6, r.right() - 8, r.bottom() - 6), style);
}

struct TileLook {
  std::string title;
  std::uint32_t color = 0;
  std::string status;
  bool statusBadge = false;  // selo dos favoritos (Pro, Premium, User, Preset): etiqueta escura em caixa alta
  Color statusColor = white();
  bool lock = false;
  std::optional<double> progress;
  bool current = false;
  bool highlighted = false;
};

/// BronzeTileCell: vidro escuro com o LED da cor à esquerda; em uso, a cor cheia com contorno arco-íris.
void tile(SkCanvas& c, Ui& ui, const SkRect& r, const TileLook& look, bool pressed) {
  const SkRRect shape = rounded(r.makeInset(0.5f, 0.5f), theme::buttonCornerRadius);
  const Color base = hex(look.color);
  if (look.current) {
    shadow(c, rounded(r, theme::buttonCornerRadius), opacity(base, 0.5f), 8);
    fill(c, shape, base);
    fillVertical(c, shape, std::vector<Stop>{{white(0.25f), 0}, {white(0), 0.5f}, {black(0.28f), 1}});
  } else {
    fill(c, shape, hex(0x10131a));
    fillGradient(c, shape, {r.left(), r.top()}, {r.right(), r.bottom()}, {{opacity(base, 0.16f), 0}, {white(0.02f), 1}});
  }
  const SkRRect led = rounded(SkRect::MakeXYWH(r.left() + 5, r.top() + 8, 3, std::max(4.0f, r.height() - 16)), 1.5f);
  if (!look.current) shadow(c, led, base, 4);
  fill(c, led, look.current ? white(0.85f) : base);
  stroke(c, shape, look.current ? base : opacity(base, 0.28f), 1);
  if (pressed) fill(c, shape, black(0.25f));

  const SkRect inner = SkRect::MakeXYWH(r.left() + 14, r.top(), std::max(1.0f, r.width() - 20), r.height());
  TextStyle title;
  title.size = look.status.empty() ? 13 : 12;
  title.lines = 2;
  title.align = Align::leading;
  title.color = look.current ? black() : white(0.9f);
  if (look.status.empty()) {
    text(c, look.title, inner, title);
  } else {
    const bool twoLines = textWidth(look.title, title.size) > inner.width();
    const float height = std::min(lineHeight(title.size) * (twoLines ? 2 : 1), r.height() - 14);
    const float gap = look.progress ? 6.0f : 2.0f;
    const float top = std::max(1.0f, (r.height() - height - gap - 12) / 2) + r.top();
    text(c, look.title, SkRect::MakeXYWH(inner.left(), top, inner.width(), height), title);
    TextStyle status;
    status.size = 9;
    status.align = Align::leading;
    status.color = look.statusColor;
    float x = inner.left();
    if (look.lock) {
      drawIcon(c, Icon::lock, {x + 4, top + height + gap + 6}, 8, look.statusColor);
      x += 11;
    }
    if (look.statusBadge) {
      const std::string upper = juce::String(look.status).toUpperCase().toStdString();
      const float badgeWidth = std::min(inner.right() - x, textWidth(upper, 9) + 12);
      const SkRect badge = SkRect::MakeXYWH(x, top + height + gap, badgeWidth, 12);
      fill(c, rounded(badge, 4), look.current ? Color{10 / 255.0f, 8 / 255.0f, 6 / 255.0f, 0.72f} : white(0.09f));
      status.align = Align::center;
      text(c, upper, badge, status);
    } else {
      text(c, look.status, SkRect::MakeXYWH(x, top + height + gap, inner.right() - x, 12), status);
    }
    if (look.progress) {
      const SkRect bar = SkRect::MakeXYWH(inner.left(), top + height + 1, inner.width() - 3, 3);
      fill(c, bar, black(0.25f));
      fill(c, SkRect::MakeXYWH(bar.left(), bar.top(), bar.width() * static_cast<float>(std::clamp(*look.progress, 0.0, 1.0)), bar.height()), white());
    }
  }
  if (look.current) rainbowBorder(c, ui, r, theme::buttonCornerRadius);
  else if (look.highlighted) {
    // O timbre que acabou de baixar pisca em branco.
    const float alpha = static_cast<float>(0.65 + 0.35 * std::sin(ui.time() * 3.14159 / 0.41));
    strokeBorder(c, rounded(r, theme::buttonCornerRadius), white(alpha), 2);
    ui.animate(r, 2, 1);
  }
}

/// BronzeBandView: nome da categoria numa etiqueta branca no meio e pontilhado laranja dos dois lados.
void band(SkCanvas& c, const SkRect& r, const std::string& name) {
  const float padding = 12, radius = std::min(6.0f, r.height() / 2);
  const float labelWidth = std::max(0.0f, std::min(r.width() * 0.6f - 2 * padding, textWidth(name, 15)));
  const float width = labelWidth + 2 * padding;
  const float left = r.centerX() - width / 2, right = left + width;
  SkPaint dots;
  dots.setAntiAlias(true);
  dots.setStyle(SkPaint::kStroke_Style);
  dots.setStrokeWidth(2);
  dots.setStrokeCap(SkPaint::kRound_Cap);
  dots.setColor4f(hex(0xf5821f));
  for (float x = r.left() + 1; x < left - 8; x += 5) c.drawPoint(x, r.centerY(), dots);
  for (float x = right + 8; x < r.right() - 1; x += 5) c.drawPoint(x, r.centerY(), dots);
  fill(c, rounded(SkRect::MakeLTRB(left, r.top(), right, r.bottom()), radius), white());
  TextStyle style;
  style.size = 15;
  style.color = black();
  text(c, name, SkRect::MakeLTRB(left + padding, r.top(), right - padding, r.bottom()), style);
}

void backButton(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, std::function<void()> action, float fontSize = 15) {
  const bool pressed = ui.pressed(id);
  const SkRRect shape = rounded(r, theme::buttonCornerRadius);
  fillGradient(c, shape, {r.left(), r.top()}, {r.right(), r.bottom()},
               {{brightness(hex(0xaaa6b0), pressed ? 0.1f : 0), 0}, {brightness(hex(0x77737e), pressed ? 0.1f : 0), 1}});
  stroke(c, shape, white(0.3f), 1);
  TextStyle label;
  label.size = fontSize;
  label.color = black();
  text(c, "Voltar", r, label);
  ui.tap(id, r, std::move(action));
}

void progressBar(SkCanvas& c, const SkRect& r, std::optional<double> fraction, Color tint) {
  fill(c, capsule(r), white(0.12f));
  if (fraction) fill(c, capsule(SkRect::MakeXYWH(r.left(), r.top(), std::max(r.height(), r.width() * static_cast<float>(*fraction)), r.height())), tint);
}

}  // namespace

LibraryScreen::LibraryScreen(AppModel& model, juce::PropertiesFile& settings, Host host)
    : model_(model), settings_(settings), host_(std::move(host)) {}

bool LibraryScreen::split() const { return settings_.getValue("library.layout", "split") != "bands"; }

void LibraryScreen::open(int module) {
  module_ = module;
  preview_.reset();
  section_.reset();
  scroll_.clear();
  scrollToCurrent_ = true;
  // Abre na pasta que mostra o timbre do módulo; sem timbre, na primeira pasta.
  const auto& folders = model_.catalog().folders();
  if (const auto* sound = model_.catalogSound(module)) {
    category_ = sound->categoryID;
    for (const auto& folder : folders) {
      for (const auto& section : folder.sections) {
        if (std::find(section.sounds.begin(), section.sounds.end(), sound) != section.sounds.end()) {
          category_ = folder.id;
          section_ = section.id;
          break;
        }
      }
      if (section_) break;
    }
  } else {
    category_ = model_.moduleFont(module) == nullptr && !folders.empty() ? folders.front().id : "User";
  }
}

void LibraryScreen::chooseDrummer() {
  if (!model_.libraryUnlocked()) {
    if (host_.unlock) host_.unlock();
    return;
  }
  if (model_.drummerPackInstalled()) {
    openDrummer();
    return;
  }
  // Desbloqueado mas sem o pacote no aparelho: pergunta antes de baixar os SF2 e WAV.
  char size[32];
  std::snprintf(size, sizeof size, "%.0f MB", static_cast<double>(model_.drummerPackTotalBytes()) / 1048576.0);
  AlertOverlay alert;
  alert.title = "Pacote adicional";
  alert.message = std::string("O Bronze Drummer precisa baixar um pacote adicional com as pe\xC3\xA7" "as da bateria (") + size + "). Baixar agora?";
  alert.buttons.push_back({"Cancelar", AlertButton::Role::cancel, {}});
  alert.buttons.push_back({"Confirmar", AlertButton::Role::normal, [this] {
                             showingPack_ = true;
                             packView_.open();
                             model_.startDrummerPack([this] {
                               showingPack_ = false;
                               openDrummer();
                             });
                           }});
  if (host_.openAlert) host_.openAlert(alert);
}

void LibraryScreen::openDrummer() {
  model_.selectBronzeDrummer(module_);
  if (model_.isDrummer(module_) && host_.close) host_.close();
}

void LibraryScreen::openVocoder(int module) {
  module_ = module;
  vocoder_ = true;
  category_ = Vocoder::displayName;
  preview_.reset();
  section_.reset();
  scroll_.clear();
  scrollToCurrent_ = true;
}

void LibraryScreen::renderVocoder(SkCanvas& c, Ui& ui, const SkRect& r) {
  const SkRect inner = inset(editor::effectSurface(c, r, swiftui::red(), 0x3a1616), 10);
  std::vector<Section> sections;
  for (const auto* category : model_.vocoderCategories()) {
    const auto same = [category](const Section& section) { return juce::String(*section.name).equalsIgnoreCase(juce::String(category->name).trim()); };
    auto found = std::find_if(sections.begin(), sections.end(), same);
    if (found == sections.end())
      found = sections.insert(sections.end(), Section{category->id, juce::String(category->name).trim().toStdString(), category->color, {}});
    for (const auto& sound : category->sounds)
      if (visible(sound)) found->items.push_back({&sound, nullptr});
  }
  if (sections.empty()) {
    TextStyle empty;
    empty.size = 13;
    empty.color = theme::secondary();
    text(c, "N\xC3\xA3o foi poss\xC3\xADvel ler a biblioteca instalada.", inner, empty);
    return;
  }
  // A categoria escolhida; sem escolha, a do timbre que está no módulo.
  const auto* current = model_.catalogSound(module_);
  auto chosen = std::find_if(sections.begin(), sections.end(), [this](const Section& s) { return section_ && s.id == *section_; });
  if (chosen == sections.end())
    chosen = std::find_if(sections.begin(), sections.end(), [current](const Section& s) {
      return std::any_of(s.items.begin(), s.items.end(), [current](const Item& item) { return item.sound == current; });
    });
  if (chosen == sections.end()) chosen = sections.begin();
  const float listWidth = std::max(80.0f, (inner.width() - 6 * 3) / 4);
  sectionList(c, ui, SkRect::MakeXYWH(inner.left(), inner.top(), listWidth, inner.height()), sections, chosen->id);
  SkRect content = SkRect::MakeLTRB(inner.left() + listWidth + 6, inner.top(), inner.right(), inner.bottom());
  if (model_.downloadStatus()) {
    downloadStatus(c, ui, SkRect::MakeXYWH(content.left(), content.top(), content.width(), 62));
    content.fTop += 62 + 6;
  }
  grid(c, ui, content, {Section{chosen->id, std::nullopt, chosen->color, chosen->items}}, 3, category_ + "|" + chosen->id);
}

void LibraryScreen::back() {
  if (showingPack_) return;
  if (preview_) { preview_.reset(); return; }
  if (host_.close) host_.close();
}

const LibraryFolder* LibraryScreen::chosenFolder() const {
  for (const auto& folder : model_.catalog().folders()) if (folder.id == category_) return &folder;
  return nullptr;
}

bool LibraryScreen::visible(const CatalogSound& sound) const {
  // Categorias que só valem para um módulo (visibleModule) e timbres só locais que não estão no aparelho ficam de fora.
  const auto* category = model_.catalog().category(sound.categoryID);
  if (category != nullptr && category->visibleModule && *category->visibleModule != module_ + 1) return false;
  return !sound.objectKey.empty() || model_.catalogFont(sound.id) != nullptr;
}

std::vector<LibraryScreen::Section> LibraryScreen::folderSections() const {
  std::vector<Section> out;
  const auto* folder = chosenFolder();
  if (folder == nullptr) return out;
  for (const auto& section : folder->sections) {
    Section entry{section.id, section.name, section.color, {}};
    for (const auto* sound : section.sounds)
      if (visible(*sound)) entry.items.push_back({sound, nullptr});
    if (!entry.items.empty()) out.push_back(std::move(entry));
  }
  return out;
}

void LibraryScreen::backdrop(SkCanvas& c, const SkRect& window, const SkRect& area) const {
  fill(c, area, theme::surface());
  if (background_) {
    const float scale = std::max(window.width() / static_cast<float>(background_->width()), window.height() / static_cast<float>(background_->height()));
    const float width = static_cast<float>(background_->width()) * scale;
    c.save();
    c.clipRect(area);
    c.drawImageRect(background_, SkRect::MakeXYWH(window.centerX() - width / 2, window.top(), width, static_cast<float>(background_->height()) * scale),
                    SkSamplingOptions(SkFilterMode::kLinear), nullptr);
    c.restore();
  }
  fill(c, area, black(0.85f));
}

void LibraryScreen::paintTitleBar(SkCanvas& c, SkSize size, float windowTop) const {
  backdrop(c, SkRect::MakeLTRB(0, -windowTop, size.width(), size.height()), SkRect::MakeLTRB(0, -windowTop, size.width(), 0));
}

void LibraryScreen::render(SkCanvas& c, Ui& ui, SkSize size) {
  if (showingPack_) {
    // Download do pacote adicional do Bronze Drummer (fullScreenCover no Mac).
    packView_.render(c, ui, size, [this] { showingPack_ = false; });
    return;
  }
  const SkRect full = SkRect::MakeWH(size.width(), size.height());
  // Fundo: a foto do estúdio presa pelo topo da janela (no Mac ela começa atrás da barra de título).
  backdrop(c, SkRect::MakeLTRB(0, -ui.windowTop, full.width(), full.height()), full);
  ui.block(full);

  const SkRect area = inset(full, 12);
  float y = area.top();
  header(c, ui, SkRect::MakeXYWH(area.left(), y, area.width(), 48));
  y += 48 + 8;
  if (model_.downloadStatus()) {
    downloadStatus(c, ui, SkRect::MakeXYWH(area.left(), y, area.width(), 62));
    y += 62 + 8;
  }
  if (!model_.downloadError().empty()) {
    TextStyle error;
    error.size = 11;
    error.color = hex(0xff9500);
    error.align = Align::leading;
    error.lines = 3;
    const float height = lineHeight(11) * (textWidth(model_.downloadError(), 11) > area.width() ? 2 : 1);
    text(c, model_.downloadError(), SkRect::MakeXYWH(area.left(), y, area.width(), height), error);
    y += height + 8;
  }
  const SkRect body = SkRect::MakeLTRB(area.left(), y, area.right(), area.bottom() - 50 - 8);
  folderColumn(c, ui, SkRect::MakeXYWH(body.left(), body.top(), 200, body.height()));
  contentPanel(c, ui, SkRect::MakeLTRB(body.left() + 205, body.top(), body.right(), body.bottom()));
  backButton(c, ui, "library.back", SkRect::MakeLTRB(area.left(), area.bottom() - 50, area.right(), area.bottom()), [this] { back(); });

  if (preview_) preview(c, ui, size);
}

void LibraryScreen::header(SkCanvas& c, Ui& ui, const SkRect& r) {
  TextStyle title;
  title.size = 24;
  title.color = theme::bronzeLight();
  title.align = Align::leading;
  const float titleWidth = textWidth("Biblioteca", 24);
  text(c, "Biblioteca", SkRect::MakeXYWH(r.left(), r.top(), titleWidth + 2, r.height()), title);

  const bool unlocked = model_.libraryUnlocked();
  const auto all = model_.catalog().downloadable(unlocked);
  bool finished = !all.empty();
  for (const auto* sound : all) {
    if (model_.catalogFont(sound->id) == nullptr || model_.catalogNeedsUpdate(*sound)) { finished = false; break; }
  }
  const double total = static_cast<double>(model_.userOnlyBytes() + model_.catalog().downloadableBytes(unlocked));

  const SkRect download = SkRect::MakeLTRB(r.right() - 150, r.top(), r.right(), r.bottom());
  const SkRect view = SkRect::MakeLTRB(download.left() - 10 - 84, r.top(), download.left() - 10, r.bottom());
  // Sem a biblioteca desbloqueada, o lugar do Restaurar compras do Mac abre o desbloqueio por e-mail e CPF.
  SkRect unlock = SkRect::MakeEmpty();
  if (!unlocked) {
    const float width = textWidth("Desbloquear", 12) + 32;
    unlock = SkRect::MakeLTRB(view.left() - 10 - width, r.top(), view.left() - 10, r.bottom());
    DeckStyle blue;
    blue.palette = Palette::blue;
    deckButton(c, ui, "library.unlock", unlock, "Desbloquear", blue, [this] { if (host_.unlock) host_.unlock(); });
  }
  const float right = unlocked ? view.left() : unlock.left();
  const SkRect middle = SkRect::MakeLTRB(r.left() + titleWidth + 10, r.top(), right - 10, r.bottom());
  const float block = lineHeight(19) + 2 + lineHeight(13);
  TextStyle big;
  big.size = 19;
  text(c, "Total - " + gigabytes(total), SkRect::MakeXYWH(middle.left(), middle.centerY() - block / 2, middle.width(), lineHeight(19)), big);
  TextStyle small;
  small.size = 13;
  small.color = theme::bronzeLight();
  text(c, std::to_string(model_.catalog().downloadableCount()) + " timbres",
       SkRect::MakeXYWH(middle.left(), middle.centerY() + block / 2 - lineHeight(13), middle.width(), lineHeight(13)), small);

  DeckStyle viewStyle;
  viewStyle.palette = split() ? Palette::green : Palette::yellow;
  deckButton(c, ui, "library.view", view, "View", viewStyle, [this] {
    settings_.setValue("library.layout", split() ? "bands" : "split");
    settings_.saveIfNeeded();
    scrollToCurrent_ = true;
  });

  const auto status = model_.downloadStatus();
  DeckStyle downloadStyle;
  downloadStyle.palette = finished ? Palette::red : Palette::green;
  const std::string label = status ? "Baixado " + std::to_string(status->completed) + "/" + std::to_string(status->total)
                                   : finished ? "Apagar biblioteca" : "Baixar tudo";
  deckButton(c, ui, "library.downloadAll", download, label, downloadStyle, [this, finished] {
    if (finished) {
      host_.openAlert({"Apagar todos os timbres baixados?",
                       "Os timbres oficiais ser\xC3\xA3o apagados deste aparelho. M\xC3\xB3" "dulos e presets que os usam ficar\xC3\xA3o sem esses timbres. "
                       "Seus SF2 de User ser\xC3\xA3o mantidos.",
                       {{"Cancelar", AlertButton::Role::cancel, {}},
                        {"Apagar biblioteca", AlertButton::Role::destructive,
                         [this] { model_.removeCatalogSounds(model_.catalog().downloadable(model_.libraryUnlocked())); }}}});
    } else {
      confirmDownloadAll();
    }
  }, {}, !all.empty() && !status);
}

void LibraryScreen::confirmDownloadAll() {
  const bool unlocked = model_.libraryUnlocked();
  const auto all = model_.catalog().downloadable(unlocked);
  const double total = static_cast<double>(model_.userOnlyBytes() + model_.catalog().downloadableBytes(unlocked));
  host_.openAlert({"Baixar biblioteca?",
                   std::to_string(all.size()) + " timbres \xC2\xB7 Total - " + gigabytes(total) + ". Os timbres j\xC3\xA1 instalados ser\xC3\xA3o mantidos.",
                   {{"Cancelar", AlertButton::Role::cancel, {}},
                    {"Baixar tudo", AlertButton::Role::normal, [this] { model_.downloadCatalogSounds(model_.catalog().downloadable(model_.libraryUnlocked())); }}}});
}

void LibraryScreen::downloadStatus(SkCanvas& c, Ui& ui, const SkRect& r) {
  const auto status = model_.downloadStatus();
  if (!status) return;
  float y = r.top();
  TextStyle style;
  style.size = 11;
  style.align = Align::leading;
  const float row = lineHeight(11);
  const float cancelWidth = textWidth("Cancelar", 11);
  const SkRect cancel = SkRect::MakeXYWH(r.right() - cancelWidth, y, cancelWidth, row);
  const std::string percent = status->installing ? "Salvando\xE2\x80\xA6"
                              : status->fraction() ? std::to_string(static_cast<int>(*status->fraction() * 100)) + "%" : "Baixando\xE2\x80\xA6";
  const float percentWidth = textWidth(percent, 11);
  text(c, status->name, SkRect::MakeLTRB(r.left(), y, cancel.left() - 8 - percentWidth - 8, y + row), style);
  text(c, percent, SkRect::MakeXYWH(cancel.left() - 8 - percentWidth, y, percentWidth, row), style);
  TextStyle link = style;
  link.color = ui.pressed("library.cancelDownload") ? opacity(theme::bronzeLight(), 0.6f) : theme::bronzeLight();
  text(c, "Cancelar", cancel, link);
  ui.tap("library.cancelDownload", cancel.makeOutset(4, 4), [this] { model_.cancelCatalogDownload(); });
  y += row + 4;
  progressBar(c, SkRect::MakeXYWH(r.left(), y, r.width(), 4), status->fraction(), hex(0x30d158));
  y += 4 + 4;
  TextStyle small;
  small.size = 9;
  small.align = Align::leading;
  small.color = theme::secondary();
  const std::string bytes = fileSize(status->received) + (status->expected > 0 ? " / " + fileSize(status->expected) : "");
  text(c, bytes, SkRect::MakeXYWH(r.left(), y, r.width() / 2, lineHeight(9)), small);
  if (status->total > 1) {
    TextStyle trailing = small;
    trailing.align = Align::trailing;
    text(c, std::to_string(status->completed) + "/" + std::to_string(status->total) + " timbres \xC2\xB7 Total " +
                std::to_string(static_cast<int>(status->overall() * 100)) + "%",
         SkRect::MakeXYWH(r.centerX(), y, r.width() / 2, lineHeight(9)), trailing);
    y += lineHeight(9) + 4;
    progressBar(c, SkRect::MakeXYWH(r.left(), y, r.width(), 4), status->overall(), theme::bronze());
  }
}

void LibraryScreen::folderColumn(SkCanvas& c, Ui& ui, const SkRect& r) {
  const float rowHeight = 42;
  const auto& folders = model_.catalog().folders();
  float y = r.top();
  auto row = [&](const std::string& id, const std::string& name, std::uint32_t color) {
    const SkRect cell = SkRect::MakeXYWH(r.left(), y, r.width(), rowHeight);
    const std::string key = "library.folder." + id;
    listRow(c, cell, name, color, category_ == id, 12, ui.pressed(key));
    ui.tap(key, cell, [this, id] {
      if (category_ != id) section_.reset();
      category_ = id;
      scrollToCurrent_ = true;
    });
    y += rowHeight + 5;
  };
  row("User", "User", kUserFolderColor);
  row("Favorites", "Favorites", kFavoritesColor);
  fill(c, SkRect::MakeXYWH(r.left(), y, r.width(), 1), hex(0x8e8e93));
  y += 1 + 5;
  for (const auto& folder : folders) row(folder.id, folder.name, folder.color);
  if (folders.empty()) {
    TextStyle style;
    style.size = 10;
    style.color = theme::secondary();
    text(c, "N\xC3\xA3o foi poss\xC3\xADvel ler a biblioteca instalada.", SkRect::MakeXYWH(r.left(), y, r.width(), 30), style);
  } else {
    // Bronze Drummer e Vocoder: no fim da coluna, embaixo.
    const SkRect vocoder = SkRect::MakeXYWH(r.left(), r.bottom() - rowHeight, r.width(), rowHeight);
    const SkRect drummer = vocoder.makeOffset(0, -(rowHeight + 5));
    catalogSurface(c, drummer, 0xd62f2f, ui.pressed("library.drummer"));
    TextStyle style;
    style.size = 12;
    const bool locked = !model_.libraryUnlocked();
    if (locked) {
      const float width = textWidth("Bronze Drummer", 12);
      drawIcon(c, Icon::lock, {drummer.centerX() - width / 2 - 8, drummer.centerY()}, 11, white());
      text(c, "Bronze Drummer", SkRect::MakeXYWH(drummer.left() + 8, drummer.top(), drummer.width() - 8, drummer.height()), style);
    } else {
      text(c, "Bronze Drummer", drummer, style);
    }
    ui.tap("library.drummer", drummer, [this] { chooseDrummer(); });
    // Vocoder: entra no módulo no lugar do timbre; a tela dele fica no Settings, ao lado do Config.
    catalogSurface(c, vocoder, Vocoder::color, ui.pressed("library.vocoder"));
    text(c, Vocoder::displayName, vocoder, style);
    ui.tap("library.vocoder", vocoder, [this] {
      model_.selectVocoder(module_);
      if (model_.isVocoder(module_) && host_.close) host_.close();
    });
  }
}

void LibraryScreen::contentPanel(SkCanvas& c, Ui& ui, const SkRect& r) {
  const bool user = category_ == "User", favorites = category_ == "Favorites";
  const bool splitList = split() && !user;
  fill(c, rounded(r, 6), black(0.22f));
  const SkRect inner = SkRect::MakeLTRB(r.left() + (splitList ? 0 : 8), r.top() + 8, r.right() - 8, r.bottom() - 8);
  const auto* folder = chosenFolder();
  const auto sections = user || favorites ? std::vector<Section>{} : folderSections();
  int count = 0;
  for (const auto& section : sections) count += static_cast<int>(section.items.size());

  // Cabeçalho: nome da pasta, quantidade e Clean.
  const float headerHeight = std::max(lineHeight(22), 30.0f);
  const SkRect head = SkRect::MakeXYWH(inner.left(), inner.top(), inner.width(), headerHeight);
  TextStyle title;
  title.size = 22;
  title.align = Align::leading;
  text(c, user || favorites ? category_ : folder ? folder->name : "Biblioteca", SkRect::MakeLTRB(head.left(), head.top(), head.centerX(), head.bottom()), title);
  const SkRect clean = SkRect::MakeXYWH(head.right() - 70, head.centerY() - 15, 70, 30);
  DeckStyle red;
  red.palette = Palette::red;
  deckButton(c, ui, "library.clean", clean, "Clean", red, [this] {
    model_.clearSoundFont(module_);
    if (host_.close) host_.close();
  });
  TextStyle countStyle;
  countStyle.size = 11;
  countStyle.color = theme::secondary();
  countStyle.align = Align::trailing;
  const std::string countText = user ? "Total - " + gigabytes(static_cast<double>(model_.userOnlyBytes()))
                                : favorites ? (favoritesKind_ == "Presets" ? std::to_string(model_.presetFavorites().size()) + " presets"
                                                                           : std::to_string(model_.moduleFavorites().size()) + " timbres")
                                            : std::to_string(count) + " timbres";
  text(c, countText, SkRect::MakeLTRB(head.centerX(), head.top(), clean.left() - 8, head.bottom()), countStyle);
  float y = head.bottom() + 6;

  if (!user && !favorites && folder != nullptr && folder->notice) {
    TextStyle notice;
    notice.size = 13;
    notice.color = Color{1, 0.8f, 0.3f, 1};
    notice.align = Align::leading;
    const float height = lineHeight(13) + 14;
    const SkRect box = SkRect::MakeXYWH(inner.left(), y, inner.width(), height);
    fill(c, rounded(box, 6), Color{0.32f, 0.24f, 0.05f, 1});
    // Triângulo de aviso (exclamationmark.triangle.fill).
    SkPathBuilder triangle;
    const SkPoint center{box.left() + 18, box.centerY()};
    triangle.moveTo(center.x(), center.y() - 7);
    triangle.lineTo(center.x() + 8, center.y() + 6);
    triangle.lineTo(center.x() - 8, center.y() + 6);
    triangle.close();
    fill(c, triangle.detach(), notice.color);
    line(c, {center.x(), center.y() - 2}, {center.x(), center.y() + 2}, Color{0.32f, 0.24f, 0.05f, 1}, 1.8f);
    fill(c, SkRect::MakeXYWH(center.x() - 0.9f, center.y() + 3.2f, 1.8f, 1.8f), Color{0.32f, 0.24f, 0.05f, 1});
    text(c, *folder->notice, SkRect::MakeLTRB(box.left() + 34, box.top(), box.right() - 10, box.bottom()), notice);
    y += height + 6;
  }
  const SkRect content = SkRect::MakeLTRB(inner.left(), y, inner.right(), inner.bottom());
  if (user) {
    userGrid(c, ui, content);
  } else if (favorites) {
    favoritesContent(c, ui, content);
  } else if (sections.empty()) {
    TextStyle empty;
    empty.size = 13;
    empty.color = theme::secondary();
    text(c, "Nenhum timbre nesta categoria.", SkRect::MakeXYWH(content.left(), content.top() + 10, content.width(), 40), empty);
  } else if (!split()) {
    // Faixas: todas as categorias da pasta, 4 por linha.
    grid(c, ui, content, sections, 4, category_);
  } else {
    // Coluna de categorias (1/4) e os timbres da escolhida em 3 por linha.
    const auto chosen = std::find_if(sections.begin(), sections.end(), [this](const Section& s) { return section_ && s.id == *section_; });
    const Section& selected = chosen != sections.end() ? *chosen : sections.front();
    const float listWidth = std::max(80.0f, (content.width() - 6 * 3) / 4);
    sectionList(c, ui, SkRect::MakeXYWH(content.left(), content.top(), listWidth, content.height()), sections, selected.id);
    Section only{selected.id, std::nullopt, selected.color, selected.items};
    grid(c, ui, SkRect::MakeLTRB(content.left() + listWidth + 6, content.top(), content.right(), content.bottom()), {only}, 3,
         category_ + "|" + selected.id);
  }
}

// MARK: Favorites

namespace {
constexpr std::array<std::uint32_t, 16> kPresetPalette{0xff453a, 0xff850a, 0xffd60a, 0xb9ed21, 0x30e66b, 0x18e0c1, 0x24d4ff, 0x4b8dff,
                                                       0x7478ff, 0xa866ff, 0xd14dff, 0xff45ce, 0xff4f8f, 0xff6347, 0xffb51b, 0x55e268};
}

void LibraryScreen::favoritesContent(SkCanvas& c, Ui& ui, const SkRect& r) {
  const auto modules = model_.moduleFavorites();
  const auto presets = model_.presetFavorites();
  std::vector<FavoriteTile> presetTiles;
  for (const auto& favorite : presets) {
    const int color = std::clamp(static_cast<int>(favorite.data.getProperty("color", 0)), 0, 15);
    presetTiles.push_back({favorite.id, model_.presetFavoriteLabel(favorite), "Preset", kPresetPalette[static_cast<std::size_t>(color)], true});
  }
  std::vector<FavoriteBand> moduleBands;
  for (const auto& section : model_.favoriteSections()) {
    FavoriteBand band{section.name, {}};
    for (const auto& favorite : section.items)
      band.tiles.push_back({favorite.id, model_.moduleFavoriteLabel(favorite), model_.favoriteOrigin(favorite), section.color.value_or(kUserColor), false});
    moduleBands.push_back(std::move(band));
  }
  auto empty = [&](const SkRect& area, const std::string& message) {
    TextStyle style;
    style.size = 12;
    style.lines = 100;
    style.align = Align::center;
    style.color = theme::secondary();
    const float width = area.width() - 40;
    text(c, message, SkRect::MakeXYWH(area.left() + 20, area.top() + 20, width, textHeight(message, 12, width)), style);
  };
  const std::string noModules =
      "Nenhum favorito salvo. Segure o Settings de um m\xC3\xB3" "dulo (clique direito no Mac) para salvar o timbre com toda a configura\xC3\xA7\xC3\xA3o.";
  if (!split()) {
    // View amarelo: os favoritos em faixas por categoria e os presets numa faixa Presets no fim.
    if (modules.empty() && presets.empty()) { empty(r, noModules); return; }
    auto bands = moduleBands;
    if (!presetTiles.empty()) bands.push_back({std::string("Presets"), presetTiles});
    favoritesGrid(c, ui, r, bands, 4, "favorites|bands");
    return;
  }
  // Coluna Timbres/Presets (1/4) e a grade 3x da escolhida.
  const float listWidth = std::max(80.0f, (r.width() - 6 * 3) / 4);
  const float rowHeight = 40, spacing = 4;
  const char* kinds[2] = {"Timbres", "Presets"};
  for (int i = 0; i < 2; ++i) {
    const SkRect cell = SkRect::MakeXYWH(r.left(), r.top() + static_cast<float>(i) * (rowHeight + spacing), listWidth, rowHeight);
    const std::string id = std::string("library.favorites.") + kinds[i];
    listRow(c, cell, kinds[i], kFavoritesColor, favoritesKind_ == kinds[i], 13, ui.pressed(id));
    ui.tap(id, cell, [this, kind = std::string(kinds[i])] { favoritesKind_ = kind; });
  }
  const SkRect area = SkRect::MakeLTRB(r.left() + listWidth + 6, r.top(), r.right(), r.bottom());
  if (favoritesKind_ == "Presets") {
    if (presetTiles.empty())
      empty(area, "Nenhum preset favorito. Abra o menu de um preset (segure o preset, ou clique direito no Mac) e toque em Salvar nos Favoritos.");
    else
      favoritesGrid(c, ui, area, {{std::nullopt, presetTiles}}, 3, "favorites|presets");
  } else if (modules.empty()) {
    empty(area, noModules);
  } else {
    FavoriteBand all{std::nullopt, {}};
    for (const auto& band : moduleBands) all.tiles.insert(all.tiles.end(), band.tiles.begin(), band.tiles.end());
    favoritesGrid(c, ui, area, {all}, 3, "favorites|timbres");
  }
}

void LibraryScreen::favoritesGrid(SkCanvas& c, Ui& ui, const SkRect& r, const std::vector<FavoriteBand>& bands, int columns, const std::string& key) {
  const float cell = (r.width() - kTileSpacing * static_cast<float>(columns - 1)) / static_cast<float>(columns);
  std::vector<std::pair<std::string, SkRect>> labels;
  std::vector<std::pair<const FavoriteTile*, SkRect>> placed;
  float y = 0;
  for (const auto& band : bands) {
    if (band.name) {
      labels.push_back({*band.name, SkRect::MakeXYWH(0, y, r.width(), kBandHeight)});
      y += kBandHeight + 6;
    }
    const int rows = (static_cast<int>(band.tiles.size()) + columns - 1) / columns;
    for (std::size_t i = 0; i < band.tiles.size(); ++i) {
      const int row = static_cast<int>(i) / columns, column = static_cast<int>(i) % columns;
      placed.push_back({&band.tiles[i], SkRect::MakeXYWH(static_cast<float>(column) * (cell + kTileSpacing),
                                                          y + static_cast<float>(row) * (kTileHeight + kTileSpacing), cell, kTileHeight)});
    }
    y += static_cast<float>(rows) * kTileHeight + static_cast<float>(std::max(0, rows - 1)) * kTileSpacing + 6;
  }
  const float maxScroll = std::max(0.0f, y - r.height());
  float& scroll = scroll_[key];
  scroll = std::clamp(scroll, 0.0f, maxScroll);
  ui.add("library.favorites.scroll", r, Gesture{{}, {}, {}, 0, [this, key, maxScroll](float dy) {
           scroll_[key] = std::clamp(scroll_[key] - dy, 0.0f, maxScroll);
         }});
  c.save();
  c.clipRect(r);
  for (const auto& entry : labels) {
    const SkRect rect = entry.second.makeOffset(r.left(), r.top() - scroll);
    if (rect.bottom() >= r.top() && rect.top() <= r.bottom()) band(c, rect, entry.first);
  }
  for (const auto& entry : placed) {
    const SkRect rect = entry.second.makeOffset(r.left(), r.top() - scroll);
    if (rect.bottom() < r.top() || rect.top() > r.bottom()) continue;
    const FavoriteTile tileData = *entry.first;
    TileLook look;
    look.title = tileData.title;
    look.color = tileData.color;
    look.status = tileData.status;
    look.statusBadge = true;
    const std::string id = "library.favorite." + tileData.id;
    tile(c, ui, rect, look, ui.pressed(id));
    SkRect hitRect = rect;
    if (hitRect.intersect(r))
      ui.tap(id, hitRect, [this, tileData] { chooseFavorite(tileData); }, [this, tileData] { confirmRemoveFavorite(tileData); });
  }
  c.restore();
}

void LibraryScreen::chooseFavorite(const FavoriteTile& tile) {
  model_.controlError.clear();
  const bool applied = tile.preset ? model_.applyPresetFavorite(tile.id) : model_.applyModuleFavorite(tile.id, module_);
  if (applied && model_.controlError.empty()) {
    if (host_.close) host_.close();
  } else if (!model_.controlError.empty()) {
    host_.openAlert({"Biblioteca SF2", model_.controlError, {{"OK", AlertButton::Role::normal, {}}}});
    model_.controlError.clear();
  }
}

void LibraryScreen::confirmRemoveFavorite(const FavoriteTile& tile) {
  const std::string id = tile.id;
  if (tile.preset)
    host_.openAlert({"Apagar preset favorito?",
                     "O preset " + tile.title + " sai de Favorites. Os presets dos bancos continuam como est\xC3\xA3o.",
                     {{"Cancelar", AlertButton::Role::cancel, {}}, {"Apagar", AlertButton::Role::destructive, [this, id] { model_.removePresetFavorite(id); }}}});
  else
    host_.openAlert({"Apagar favorito?", "O favorito " + tile.title + " sai de Favorites. Os presets e o SF2 continuam como est\xC3\xA3o.",
                     {{"Cancelar", AlertButton::Role::cancel, {}}, {"Apagar", AlertButton::Role::destructive, [this, id] { model_.removeModuleFavorite(id); }}}});
}

void LibraryScreen::sectionList(SkCanvas& c, Ui& ui, const SkRect& r, const std::vector<Section>& sections, const std::string& selected) {
  const float rowHeight = 40, spacing = 4;
  const std::string key = "sections|" + category_;
  float& scroll = scroll_[key];
  const float contentHeight = static_cast<float>(sections.size()) * (rowHeight + spacing) - spacing;
  const float maxScroll = std::max(0.0f, contentHeight - r.height());
  scroll = std::clamp(scroll, 0.0f, maxScroll);
  ui.add("library.sections.scroll", r, Gesture{{}, {}, {}, 0, [this, key, maxScroll](float dy) {
           scroll_[key] = std::clamp(scroll_[key] - dy, 0.0f, maxScroll);
         }});
  c.save();
  c.clipRect(r);
  for (std::size_t i = 0; i < sections.size(); ++i) {
    const SkRect cell = SkRect::MakeXYWH(r.left(), r.top() + static_cast<float>(i) * (rowHeight + spacing) - scroll, r.width(), rowHeight);
    if (cell.bottom() < r.top() || cell.top() > r.bottom()) continue;
    const auto& section = sections[i];
    const std::string id = "library.section." + section.id;
    const auto* folder = chosenFolder();
    listRow(c, cell, section.name.value_or(folder ? folder->name : std::string()), section.color, section.id == selected, 13, ui.pressed(id));
    SkRect hitRect = cell;
    if (hitRect.intersect(r)) ui.tap(id, hitRect, [this, sid = section.id] { section_ = sid; scrollToCurrent_ = true; });
  }
  c.restore();
}

void LibraryScreen::grid(SkCanvas& c, Ui& ui, const SkRect& r, const std::vector<Section>& sections, int columns, const std::string& key) {
  const float cell = (r.width() - kTileSpacing * static_cast<float>(columns - 1)) / static_cast<float>(columns);
  // Posição de cada faixa e de cada timbre (só os que aparecem são desenhados: o Pro tem mais de 400).
  struct Placed { const Item* item; SkRect rect; };
  std::vector<std::pair<std::string, SkRect>> bands;
  std::vector<Placed> placed;
  float y = 0;
  const auto* current = model_.catalogSound(module_);
  std::optional<float> currentY;
  for (const auto& section : sections) {
    if (section.name) {
      // O cabeçalho (boundary supplementary) fica acima do contentInsets.top da seção.
      bands.push_back({*section.name, SkRect::MakeXYWH(0, y, r.width(), kBandHeight)});
      y += kBandHeight + 6;
    }
    const int rows = (static_cast<int>(section.items.size()) + columns - 1) / columns;
    for (std::size_t i = 0; i < section.items.size(); ++i) {
      const int row = static_cast<int>(i) / columns, column = static_cast<int>(i) % columns;
      const SkRect rect = SkRect::MakeXYWH(static_cast<float>(column) * (cell + kTileSpacing), y + static_cast<float>(row) * (kTileHeight + kTileSpacing),
                                           cell, kTileHeight);
      placed.push_back({&section.items[i], rect});
      if (current != nullptr && section.items[i].sound == current) currentY = rect.centerY();
    }
    y += static_cast<float>(rows) * kTileHeight + static_cast<float>(std::max(0, rows - 1)) * kTileSpacing + 6;
  }
  const float contentHeight = y;
  const float maxScroll = std::max(0.0f, contentHeight - r.height());
  float& scroll = scroll_[key];
  if (scrollToCurrent_) {
    // Abre já no timbre que está no módulo.
    scroll = currentY ? *currentY - r.height() / 2 : 0;
    scrollToCurrent_ = false;
  }
  scroll = std::clamp(scroll, 0.0f, maxScroll);
  ui.add("library.grid.scroll", r, Gesture{{}, {}, {}, 0, [this, key, maxScroll](float dy) {
           scroll_[key] = std::clamp(scroll_[key] - dy, 0.0f, maxScroll);
         }});

  c.save();
  c.clipRect(r);
  for (const auto& entry : bands) {
    const SkRect rect = entry.second.makeOffset(r.left(), r.top() - scroll);
    if (rect.bottom() >= r.top() && rect.top() <= r.bottom()) band(c, rect, entry.first);
  }
  const auto status = model_.downloadStatus();
  const auto* moduleFont = model_.moduleFont(module_);
  for (const auto& entry : placed) {
    const SkRect rect = entry.rect.makeOffset(r.left(), r.top() - scroll);
    if (rect.bottom() < r.top() || rect.top() > r.bottom()) continue;
    const auto& sound = *entry.item->sound;
    const auto* font = model_.catalogFont(sound.id);
    const bool locked = !model_.canAccess(sound);
    TileLook look;
    look.title = sound.name;
    look.color = sound.color;
    look.highlighted = model_.downloadedSoundID() && *model_.downloadedSoundID() == sound.id;
    if (locked) {
      look.status = "Comprar biblioteca";
      look.lock = true;
    } else if (status && status->id == sound.id) {
      look.progress = status->fraction().value_or(0);
      look.status = status->installing ? "Salvando\xE2\x80\xA6" : status->fraction() ? std::to_string(static_cast<int>(*status->fraction() * 100)) + "%" : "Baixando\xE2\x80\xA6";
    } else {
      look.status = model_.downloadQueued(sound.id) ? "Aguardando" : font == nullptr ? "Baixar" : "No dispositivo";
      look.statusColor = font == nullptr ? white(0.7f) : hex(0x8dffb4);
    }
    look.current = !locked && font != nullptr && moduleFont != nullptr && font->key == moduleFont->key;
    const std::string id = "library.sound." + sound.id;
    tile(c, ui, rect, look, ui.pressed(id));
    SkRect hitRect = rect;
    if (hitRect.intersect(r)) {
      const CatalogSound* pointer = &sound;
      ui.tap(id, hitRect, [this, pointer] { openSound(*pointer); }, [this, pointer] {
        if (model_.canAccess(*pointer)) preview_ = pointer->id;
        else if (host_.unlock) host_.unlock();
      });
    }
  }
  c.restore();
}

void LibraryScreen::openSound(const CatalogSound& sound) {
  if (!model_.canAccess(sound)) {
    if (host_.unlock) host_.unlock();
    return;
  }
  model_.clearDownloadHighlight();
  if (const auto* font = model_.catalogFont(sound.id)) {
    if (model_.selectSoundFont(module_, font->key, &sound, vocoder_)) { if (host_.close) host_.close(); }
    else if (!model_.controlError.empty()) host_.openAlert({"Biblioteca SF2", model_.controlError, {{"OK", AlertButton::Role::normal, {}}}});
  } else {
    preview_ = sound.id;
  }
}

void LibraryScreen::userGrid(SkCanvas& c, Ui& ui, const SkRect& r) {
  const float buttonHeight = 46;
  const SkRect list = SkRect::MakeLTRB(r.left(), r.top(), r.right(), r.bottom() - buttonHeight - 6);
  const auto fonts = model_.userOnlyFonts();
  const int columns = 4;
  const float cell = (list.width() - kTileSpacing * (columns - 1)) / columns;
  const int rows = (static_cast<int>(fonts.size()) + columns - 1) / columns;
  const float contentHeight = static_cast<float>(rows) * (kTileHeight + kTileSpacing);
  const float maxScroll = std::max(0.0f, contentHeight - list.height());
  float& scroll = scroll_["User"];
  scroll = std::clamp(scroll, 0.0f, maxScroll);
  ui.add("library.user.scroll", list, Gesture{{}, {}, {}, 0, [this, maxScroll](float dy) {
           scroll_["User"] = std::clamp(scroll_["User"] - dy, 0.0f, maxScroll);
         }});
  const auto* moduleFont = model_.moduleFont(module_);
  c.save();
  c.clipRect(list);
  for (std::size_t i = 0; i < fonts.size(); ++i) {
    const SkRect rect = SkRect::MakeXYWH(list.left() + static_cast<float>(i % columns) * (cell + kTileSpacing),
                                         list.top() + static_cast<float>(i / columns) * (kTileHeight + kTileSpacing) - scroll, cell, kTileHeight);
    if (rect.bottom() < list.top() || rect.top() > list.bottom()) continue;
    const auto* font = fonts[i];
    const std::string id = "library.user." + font->key;
    catalogSurface(c, rect, kUserColor, ui.pressed(id));
    TextStyle name;
    name.size = 14;
    name.lines = 2;
    name.color = black();
    text(c, font->name, rect.makeInset(6, 2), name);
    if (moduleFont != nullptr && moduleFont->key == font->key) rainbowBorder(c, ui, rect, theme::buttonCornerRadius);
    SkRect hitRect = rect;
    if (!hitRect.intersect(list)) continue;
    const std::string key = font->key, fontName = font->name;
    ui.tap(id, hitRect,
           [this, key] {
             if (model_.selectSoundFont(module_, key, nullptr)) { if (host_.close) host_.close(); }
             else if (!model_.controlError.empty()) host_.openAlert({"Biblioteca SF2", model_.controlError, {{"OK", AlertButton::Role::normal, {}}}});
           },
           [this, key, fontName] {
             host_.openAlert({"Apagar SF2?",
                              "O SF2 " + fontName + " ser\xC3\xA1 apagado deste dispositivo e retirado dos presets que o utilizam.",
                              {{"Cancelar", AlertButton::Role::cancel, {}},
                               {"Apagar", AlertButton::Role::destructive, [this, key] { model_.removeUserFont(key); }}}});
           });
  }
  c.restore();
  if (fonts.empty()) {
    TextStyle empty;
    empty.size = 13;
    empty.color = theme::secondary();
    text(c, "Nenhum SF2 adicionado.", SkRect::MakeXYWH(list.left(), list.top() + 20, list.width(), 30), empty);
  }

  // Add SF2 (com o limite de 10 sem a biblioteca desbloqueada).
  const SkRect add = SkRect::MakeLTRB(r.left(), r.bottom() - buttonHeight, r.right(), r.bottom());
  DeckStyle green;
  green.palette = Palette::green;
  deckButton(c, ui, "library.addSF2", add, {}, green, [this] {
    if (model_.userFontLimitReached()) {
      host_.openAlert({"Biblioteca SF2",
                       "Sem a biblioteca desbloqueada, User aceita at\xC3\xA9 10 SF2. Apague um SF2 (segure o bot\xC3\xA3o dele) para adicionar outro.",
                       {{"OK", AlertButton::Role::normal, {}}}});
    } else {
      chooseSoundFont();
    }
  });
  TextStyle label;
  label.size = 12;
  label.align = Align::leading;
  label.color = white();
  const SkRect labelBox = add.makeInset(14, 0);
  text(c, "Add SF2", labelBox, label);
  TextStyle plus = label;
  plus.size = 24;
  plus.align = Align::trailing;
  text(c, "+", labelBox, plus);
  if (!model_.libraryUnlocked()) {
    TextStyle limit = label;
    limit.size = 13;
    limit.align = Align::trailing;
    text(c, std::to_string(fonts.size()) + "/" + std::to_string(AppModel::lockedUserFontLimit),
         SkRect::MakeLTRB(labelBox.left(), labelBox.top(), labelBox.right() - textWidth("+", 24) - 10, labelBox.bottom()), limit);
  }
}

void LibraryScreen::chooseSoundFont() {
  chooser_ = std::make_unique<juce::FileChooser>("Add SF2", juce::File::getSpecialLocation(juce::File::userHomeDirectory), "*.sf2;*.SF2");
  chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& chooser) {
    openPicked(chooser, [this](juce::Array<juce::File> files) {
      if (files.isEmpty()) return;
      if (model_.importSoundFont(module_, files.getFirst())) { if (host_.close) host_.close(); }
      else if (!model_.controlError.empty()) host_.openAlert({"Biblioteca SF2", model_.controlError, {{"OK", AlertButton::Role::normal, {}}}});
    });
  });
}

void LibraryScreen::preview(SkCanvas& c, Ui& ui, SkSize size) {
  const auto* sound = model_.catalog().sound(*preview_);
  if (sound == nullptr) { preview_.reset(); return; }
  const SkRect full = SkRect::MakeWH(size.width(), size.height());
  ui.dropFastRedraws();
  fill(c, full, black(0.75f));
  ui.block(full);
  const auto* font = model_.catalogFont(sound->id);
  const bool installed = font != nullptr;
  const bool needsUpdate = model_.catalogNeedsUpdate(*sound);
  const auto status = model_.downloadStatus();
  const bool downloading = status && status->id == sound->id;
  const std::string date = longDate(sound->publishedAt);
  const std::string error = model_.downloadError();

  // VStack(alignment: .leading, spacing: 18) dentro de .padding(18), largura até 640.
  const float width = std::min(640.0f, full.width() - 48) - 36;
  float height = 46;
  if (!date.empty()) height += 18 + lineHeight(12);
  if (sound->byteSize > 0) height += 18 + lineHeight(14);
  height += 18 + 52;
  if (downloading) height += 18 + 62;
  if (!error.empty()) height += 18 + lineHeight(11) * 2;
  height += 18 + 36;
  const SkRect panel = SkRect::MakeXYWH(full.centerX() - (width + 36) / 2, full.centerY() - (height + 36) / 2, width + 36, height + 36);
  fill(c, rounded(panel, 10), theme::surface());
  const SkRect r = inset(panel, 18);
  float y = r.top();

  const Color color = hex(sound->color);
  const SkRRect bar = capsule(SkRect::MakeXYWH(r.left(), y, 10, 46));
  shadow(c, bar, color, 6);
  fill(c, bar, color);
  TextStyle caption;
  caption.size = 11;
  caption.align = Align::leading;
  caption.color = theme::secondary();
  const float nameTop = y + (46 - lineHeight(11) - 4 - lineHeight(22)) / 2;
  text(c, installed ? "Salvo neste dispositivo" : "Dispon\xC3\xADvel para download", SkRect::MakeXYWH(r.left() + 18, nameTop, r.width() - 18, lineHeight(11)), caption);
  TextStyle name;
  name.size = 22;
  name.align = Align::leading;
  text(c, sound->name, SkRect::MakeXYWH(r.left() + 18, nameTop + lineHeight(11) + 4, r.width() - 18, lineHeight(22)), name);
  y += 46 + 18;
  if (!date.empty()) {
    TextStyle style = caption;
    style.size = 12;
    text(c, date, SkRect::MakeXYWH(r.left(), y, r.width(), lineHeight(12)), style);
    y += lineHeight(12) + 18;
  }
  if (sound->byteSize > 0) {
    TextStyle style = caption;
    style.size = 14;
    style.color = theme::bronzeLight();
    text(c, fileSize(sound->byteSize), SkRect::MakeXYWH(r.left(), y, r.width(), lineHeight(14)), style);
    y += lineHeight(14) + 18;
  }
  // Botões lado a lado (HStack spacing 12).
  std::vector<std::function<void(const SkRect&)>> buttons;
  if (installed) {
    buttons.push_back([&, sound, font](const SkRect& cell) {
      DeckStyle green;
      green.palette = Palette::green;
      const std::string key = font->key;
      deckButton(c, ui, "library.preview.select", cell, "Selecionar", green, [this, key, sound] {
        if (model_.selectSoundFont(module_, key, sound, vocoder_)) { preview_.reset(); if (host_.close) host_.close(); }
        else if (!model_.controlError.empty()) host_.openAlert({"Biblioteca SF2", model_.controlError, {{"OK", AlertButton::Role::normal, {}}}});
      }, {}, !model_.isApplyingSnapshot());
    });
    buttons.push_back([&, sound](const SkRect& cell) {
      DeckStyle red;
      red.palette = Palette::red;
      deckButton(c, ui, "library.preview.remove", cell, "Apagar", red, [this, sound] { model_.removeCatalogSounds({sound}); }, {},
                 !model_.downloadStatus());
    });
  }
  if (!installed || needsUpdate) {
    buttons.push_back([&, sound](const SkRect& cell) {
      DeckStyle green;
      green.palette = Palette::green;
      const bool queued = model_.downloadQueued(sound->id);
      const std::string label = downloading ? "Baixando\xE2\x80\xA6" : queued ? "Na fila" : "Baixar";
      deckButton(c, ui, "library.preview.download", cell, label, green, [this, sound] { model_.downloadCatalogSounds({sound}); }, {},
                 !queued && !downloading);
    });
  }
  const float cellWidth = (r.width() - 12.0f * static_cast<float>(buttons.size() - 1)) / static_cast<float>(buttons.size());
  for (std::size_t i = 0; i < buttons.size(); ++i)
    buttons[i](SkRect::MakeXYWH(r.left() + static_cast<float>(i) * (cellWidth + 12), y, cellWidth, 52));
  y += 52 + 18;
  if (downloading) {
    downloadStatus(c, ui, SkRect::MakeXYWH(r.left(), y, r.width(), 62));
    y += 62 + 18;
  }
  if (!error.empty()) {
    TextStyle style = caption;
    style.color = hex(0xff9500);
    style.lines = 3;
    text(c, error, SkRect::MakeXYWH(r.left(), y, r.width(), lineHeight(11) * 2), style);
    y += lineHeight(11) * 2 + 18;
  }
  backButton(c, ui, "library.preview.back", SkRect::MakeXYWH(r.left(), y, r.width(), 36), [this] { preview_.reset(); });
}

}  // namespace bk
