#include "ui/PlaylistScreen.h"

#include "include/core/SkPathBuilder.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace bk {

namespace {

// BronzePlaylistLook: cada set na sua cor e a música escolhida no neon do transporte.
Color neon() { return hex(0xc04dff); }
Color pink() { return hex(0xff4fd8); }
Color green() { return hex(0x3ee07a); }
Color red() { return hex(0xff5a5a); }
constexpr std::uint32_t kAllTint = 0x5ec8ff;
constexpr std::uint32_t kLoopsTint = 0xffb02e;
constexpr std::uint32_t kListTints[] = {0x5ee8c0, 0xff8a5c, 0xb18cff, 0x7fd8ff, 0xff7aa8, 0x9be15d, 0xffd25a, 0x8f9bff};

// Medidas do layout não compacto (a janela do Mac tem sempre mais de 500 de altura).
constexpr float kGap = 10;
constexpr float kTileHeight = 56;
constexpr float kTileFont = 13;
constexpr float kPlayGap = 5;
constexpr float kGridSpacing = 7;
constexpr float kSetHeight = 44;

Color setTint(const std::string& id, const std::vector<AppModel::Playlist>& lists) {
  if (id == AppModel::libraryPlaylistID) return hex(kAllTint);
  if (id == AppModel::myRecordPlaylistID) return red();
  if (id == AppModel::loopsPlaylistID) return hex(kLoopsTint);
  int index = 0;
  for (const auto& list : lists) {
    if (AppModel::isFixedPlaylist(list.id)) continue;
    if (list.id == id) break;
    ++index;
  }
  bool found = std::any_of(lists.begin(), lists.end(), [&](const AppModel::Playlist& list) { return list.id == id; });
  return hex(kListTints[(found ? index : 0) % 8]);
}

Icon setIcon(const std::string& id) {
  if (id == AppModel::libraryPlaylistID) return Icon::musicNoteHouse;
  if (id == AppModel::myRecordPlaylistID) return Icon::recordCircle;
  if (id == AppModel::loopsPlaylistID) return Icon::loopArrows;
  return Icon::musicNoteList;
}

std::string setCount(const std::string& id, const AppModel& model) {
  if (id == AppModel::libraryPlaylistID) return std::to_string(model.allLibraryTracks().size());
  const auto list = model.playlist(id);
  if (!list) return {};
  if (id == AppModel::loopsPlaylistID)
    return std::to_string(list->tracks.size()) + "/" + std::to_string(list->tracks.size() + model.pendingCatalogLoops().size());
  return std::to_string(list->tracks.size());
}

/// Largura do SF Symbol na fonte `size` (o quadro que ele ocupa numa HStack).
float symbolWidth(float size, Icon icon = Icon::musicNoteList) {
  if (icon == Icon::musicNoteHouse) return size * 1.6f;
  if (icon == Icon::chevronLeft) return size * 0.77f;
  if (icon == Icon::musicNoteList) return size * 1.32f;
  return size * 1.2f;
}

/// BronzePlaylistBackdrop: grafite escuro com o brilho neon no canto de cima à direita. No Mac ele passa por
/// baixo da barra de título (.ignoresSafeArea): o degradê e o brilho começam 30 pontos da tela acima.
/// `area` é o que pintar (a tela ou a faixa da barra de título acima dela).
void backdrop(SkCanvas& c, const SkRect& r, float titleBar, const SkRect& area) {
  const SkRect window = SkRect::MakeLTRB(r.left(), r.top() - titleBar, r.right(), r.bottom());
  fillGradient(c, SkRRect::MakeRect(area), {r.left(), window.top()}, {r.left(), window.bottom()}, {{hex(0x11141c), 0}, {hex(0x07080c), 1}});
  fillRadial(c, SkRRect::MakeRect(area), {window.right(), window.top()}, 460, {{opacity(neon(), 0.16f), 0}, {clear(), 1}});
}

void backdrop(SkCanvas& c, const SkRect& r, const Ui& ui) {
  backdrop(c, r, ui.windowTop > 0 ? ui.windowTop : 30 / SkiaView::kUiScale, r);
}

/// BronzeSectionTitle: LED na cor e o título em caixa alta espaçada. Devolve a largura.
float sectionTitle(SkCanvas& c, float left, float centerY, const std::string& title, Color tint, float size) {
  const SkRect led = SkRect::MakeXYWH(left, centerY - 3, 6, 6);
  shadow(c, capsule(led), tint, 4);
  fill(c, capsule(led), tint);
  const std::string upper = juce::String::fromUTF8(title.c_str()).toUpperCase().toStdString();
  const float tracking = 1.6f;
  const float width = textWidth(upper, size, tracking);
  TextStyle style;
  style.size = size;
  style.tracking = tracking;
  style.color = white(0.65f);
  style.align = Align::leading;
  text(c, upper, SkRect::MakeXYWH(left + 12, centerY - lineHeight(size) / 2, width + 2, lineHeight(size)), style);
  return 12 + width;
}

/// BronzeNowPlayingBars: três barras que dançam enquanto toca.
void nowPlayingBars(SkCanvas& c, Ui& ui, const SkRect& r, bool playing, Color color) {
  const float gap = r.width() * 0.18f;
  const float width = (r.width() - gap * 2) / 3;
  const double rest[] = {0.45, 0.85, 0.6};
  const double time = ui.time();
  for (int bar = 0; bar < 3; ++bar) {
    const double level = playing ? 0.25 + 0.75 * std::abs(std::sin(time * (4.6 + bar * 1.7) + bar * 1.9)) : rest[bar];
    const float height = r.height() * static_cast<float>(level);
    fill(c, rounded(SkRect::MakeXYWH(r.left() + static_cast<float>(bar) * (width + gap), r.bottom() - height, width, height), width / 2), color);
  }
  if (playing) ui.animate(r, 3, 2);
}

/// ProgressView circular: oito traços que giram.
void spinner(SkCanvas& c, Ui& ui, SkPoint center, float radius, Color color) {
  const int step = static_cast<int>(std::fmod(ui.time() * 10.0, 8.0));
  for (int i = 0; i < 8; ++i) {
    const float angle = static_cast<float>(i) * 45.0f * 3.14159265f / 180.0f;
    const float alpha = 0.25f + 0.75f * static_cast<float>((i - step + 8) % 8) / 7.0f;
    line(c, {center.x() + std::sin(angle) * radius * 0.45f, center.y() - std::cos(angle) * radius * 0.45f},
         {center.x() + std::sin(angle) * radius, center.y() - std::cos(angle) * radius}, opacity(color, alpha), std::max(1.5f, radius * 0.22f));
  }
  ui.animate(SkRect::MakeXYWH(center.x() - radius, center.y() - radius, radius * 2, radius * 2), 6, 2);
}

/// BronzePlaylistSetFace.
void setFace(SkCanvas& c, const SkRect& r, const std::string& name, Icon icon, Color tint, const std::string& count, bool selected, float size,
             bool pressed, bool chevron = false, bool open = false) {
  const SkRRect shape = rounded(r, 10);
  if (selected) {
    // .shadow(tint 0.3) do conjunto meio transparente: por dentro ela segue o degradê (0,3 → 0,08) e
    // na borda a linha de 0,8.
    shadowVertical(c, shape, {{opacity(tint, 0.3f * 0.3f), 0}, {opacity(tint, 0.3f * 0.08f), 1}}, 6);
    strokeShadow(c, shape, opacity(tint, 0.3f * 0.8f), 1, 6);
  }
  c.save();
  c.clipRRect(shape, true);
  if (selected) fillVertical(c, SkRRect::MakeRect(r), {opacity(tint, 0.3f), opacity(tint, 0.08f)});
  else fillVertical(c, SkRRect::MakeRect(r), {white(0.06f), white(0.015f)});
  const SkRRect led = capsule(SkRect::MakeXYWH(r.left() + 4, r.top() + 7, 3, r.height() - 14));
  if (selected) shadow(c, led, tint, 5);
  fill(c, led, selected ? tint : opacity(tint, 0.35f));
  c.restore();
  stroke(c, shape, selected ? opacity(tint, 0.8f) : white(0.08f), 1);
  // HStack(spacing: 7) { ícone (largura size + 8); nome; contagem }.padding(.leading, 12).padding(.trailing, 9)
  float x = r.left() + 12;
  drawIcon(c, icon, {x + (size + 8) / 2, r.centerY()}, size, selected ? tint : opacity(tint, 0.7f));
  x += size + 8 + 7;
  float right = r.right() - 9;
  if (chevron) {
    // chevron.down (vira para cima com a lista aberta).
    const float side = std::max(8.0f, size - 2);
    const float width = side * 1.1f;
    const SkPoint center{right - width / 2, r.centerY()};
    c.save();
    if (open) c.rotate(180, center.x(), center.y());
    drawIcon(c, Icon::chevronDown, center, side, white(0.55f));
    c.restore();
    right -= width + 7;
  }
  if (!count.empty()) {
    const float countSize = std::max(8.0f, size - 2);
    TextStyle style;
    style.size = countSize;
    style.align = Align::trailing;
    style.color = selected ? tint : white(0.4f);
    const float width = textWidth(count, countSize);
    text(c, count, SkRect::MakeLTRB(right - width - 1, r.top(), right, r.bottom()), style);
    right -= width + 7;
  }
  TextStyle style;
  style.size = size;
  style.align = Align::leading;
  style.minScale = 0.6f;
  style.color = selected ? white() : white(0.72f);
  text(c, name, SkRect::MakeLTRB(x, r.top(), right, r.bottom()), style);
  if (pressed) fill(c, shape, white(0.08f));
}

struct TileLook {
  std::optional<int> number;
  Color tint = hex(kAllTint);
  bool selected = false, playing = false, check = false, pending = false, grip = false;
  int lines = 2;
  float size = 12;
};

/// BronzePlaylistMusicStyle: vidro escuro com o LED na cor do set; a escolhida acende no neon.
/// Devolve a área do texto (o rótulo é desenhado por quem chama quando há ícone).
SkRect musicTile(SkCanvas& c, Ui& ui, const SkRect& r, const std::string& label, const TileLook& look, bool pressed, bool drawLabel = true) {
  const SkRRect shape = rounded(r, theme::buttonCornerRadius);
  if (look.selected) shadow(c, shape, opacity(neon(), 0.55f), 8);
  c.save();
  c.clipRRect(shape, true);
  if (look.selected) {
    fillGradient(c, SkRRect::MakeRect(r), {r.left(), r.centerY()}, {r.right(), r.centerY()}, {{neon(), 0}, {pink(), 1}});
    fillVertical(c, SkRRect::MakeRect(r), std::vector<Stop>{{white(0.25f), 0}, {clear(), 0.5f}, {clear(), 1}});
  } else {
    fill(c, r, hex(0x10131a));
    fillGradient(c, SkRRect::MakeRect(r), {r.left(), r.top()}, {r.right(), r.bottom()},
                 {{opacity(look.tint, look.pending ? 0.07f : 0.16f), 0}, {white(0.02f), 1}});
  }
  const SkRRect led = capsule(SkRect::MakeXYWH(r.left() + 5, r.top() + 8, 3, std::max(2.0f, r.height() - 16)));
  if (!look.selected && !look.pending) shadow(c, led, look.tint, 4);
  fill(c, led, look.selected ? white(0.85f) : opacity(look.tint, look.pending ? 0.45f : 1.0f));
  c.restore();
  if (look.pending) dashedStroke(c, shape, opacity(look.tint, 0.4f), 1, 4, 3);
  else stroke(c, shape, look.selected ? pink() : opacity(look.tint, 0.28f), 1);
  // HStack(spacing: 7) { número; nome; barras ou check }.padding(.leading, 13).padding(.trailing, 8)
  float x = r.left() + 13;
  float right = r.right() - 8;
  if (look.number) {
    char number[8];
    std::snprintf(number, sizeof number, "%02d", *look.number);
    const float size = std::max(8.0f, look.size - 2);
    TextStyle style;
    style.size = size;
    style.align = Align::leading;
    style.color = look.selected ? black(0.6f) : opacity(look.tint, 0.9f);
    const float width = textWidth(number, size);
    text(c, number, SkRect::MakeXYWH(x, r.top(), width + 1, r.height()), style);
    x += width + 7;
  }
  if (look.grip) {
    // line.3.horizontal no fim da linha (Edit da lateral).
    const float gripWidth = look.size * 1.1f;
    drawIcon(c, Icon::grip, {right - gripWidth / 2, r.centerY()}, look.size, look.selected ? black(0.55f) : white(0.4f));
    right -= gripWidth + 7;
  }
  if (look.selected) {
    const float side = look.size + 2;
    if (look.check) {
      drawIcon(c, Icon::checkmarkCircle, {right - side / 2, r.centerY()}, look.size + 2, black(0.7f));
    } else {
      nowPlayingBars(c, ui, SkRect::MakeXYWH(right - side, r.centerY() - look.size / 2, side, look.size), look.playing, black(0.7f));
    }
    right -= side + 7;
  }
  const SkRect area = SkRect::MakeLTRB(x, r.top() + 2, right, r.bottom() - 2);
  if (drawLabel) {
    TextStyle style;
    style.size = look.size;
    style.lines = look.lines;
    style.minScale = 0.75f;
    style.align = Align::leading;
    style.color = look.selected ? black() : white(look.pending ? 0.62f : 0.88f);
    text(c, label, area, style);
  }
  if (pressed) fill(c, shape, white(0.1f));
  return area;
}

/// BronzePlaylistEmpty: ícone na cor do set e a mensagem. Desenha a partir de `top`.
void emptyMessage(SkCanvas& c, const SkRect& column, float top, Icon icon, Color tint, const std::string& message) {
  // VStack(spacing: 8) { ícone 26; texto 12 }.padding(.vertical, 28).padding(.horizontal, 16)
  const float iconHeight = lineHeight(26);
  const float y = top + 28;
  const SkPoint center{column.centerX(), y + iconHeight / 2};
  {
    ShadowLayer glow(c, SkRect::MakeXYWH(center.x() - 20, center.y() - 20, 40, 40), opacity(tint, 0.5f), 6);
    drawIcon(c, icon, center, 26, opacity(tint, 0.7f));
  }
  TextStyle style;
  style.size = 12;
  style.lines = 4;
  style.color = white(0.55f);
  const float width = column.width() - 32;
  const float height = textHeight(message, 12, width, 4);
  // O quadro do SF Symbol é um pouco mais baixo que a linha da fonte do app.
  text(c, message, SkRect::MakeXYWH(column.left() + 16, y + iconHeight + 8 - 2, width, height), style);
}

/// Botão de vidro com Label (ícone + texto), como Label("Voltar", systemImage: "chevron.left").
void labelButton(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const std::string& label, std::optional<Icon> icon, const GlassStyle& style,
                 std::function<void()> tap, bool enabled = true) {
  const SkRect layer = r.makeOutset(24, 24);
  if (!enabled) c.saveLayerAlphaf(&layer, 0.45f);
  {
    ShadowLayer glow(c, r, style.active ? opacity(style.tint, 0.35f) : clear(), 6);
    const Color color = glassBackground(c, r, style, enabled && ui.pressed(id));
    // Espaço do Label entre o símbolo e o texto (o chevron, estreito, fica mais afastado).
    const float spacing = icon ? style.size * (*icon == Icon::chevronLeft ? 0.75f : 0.45f) : 0;
    const float iconWidth = icon ? symbolWidth(style.size, *icon) : 0;
    const float labelWidth = std::min(textWidth(label, style.size), r.width() - 8 - iconWidth - spacing);
    const float left = r.centerX() - (iconWidth + spacing + labelWidth) / 2;
    if (icon) drawIcon(c, *icon, {left + iconWidth / 2, r.centerY()}, style.size, color);
    TextStyle text;
    text.size = style.size;
    text.color = color;
    text.minScale = 0.5f;
    text.align = Align::leading;
    bk::text(c, label, SkRect::MakeXYWH(left + iconWidth + spacing, r.top(), labelWidth + 1, r.height()), text);
  }
  if (!enabled) c.restore();
  if (enabled) ui.tap(id, r, std::move(tap));
  else ui.block(r);
}

/// BronzeCatalogLoopButton: loop do R2 ainda não baixado (tracejado, baixar ou cadeado; girando enquanto baixa).
void pendingLoopTile(SkCanvas& c, Ui& ui, AppModel& model, const SkRect& tile, const AppModel::CatalogLoop& item, int lines, const std::string& tileID) {
  const bool unlocked = model.libraryUnlocked();
  const bool downloading = model.loopDownloading(item.key);
  TileLook look;
  look.tint = hex(kLoopsTint);
  look.pending = true;
  look.size = 12;
  look.lines = lines;
  const SkRect layer = tile.makeOutset(10, 10);
  if (downloading) c.saveLayerAlphaf(&layer, 0.5f);
  const SkRect area = musicTile(c, ui, tile, item.name, look, !downloading && ui.pressed(tileID), false);
  // HStack(spacing: 7) { ícone 18; nome } com opacidade 0,55 (bloqueado) ou 0,9.
  const SkRect content = SkRect::MakeLTRB(area.left(), tile.top(), area.right(), tile.bottom());
  const SkRect fade = content.makeOutset(4, 4);
  c.saveLayerAlphaf(&fade, unlocked ? 0.9f : 0.55f);
  const SkPoint iconCenter{content.left() + 9, content.centerY()};
  if (downloading) spinner(c, ui, iconCenter, 6, hex(kLoopsTint));
  else drawIcon(c, unlocked ? Icon::downloadCircle : Icon::lock, iconCenter, 12, hex(kLoopsTint));
  TextStyle style;
  style.size = 12;
  style.lines = lines;
  style.minScale = 0.75f;
  style.align = Align::leading;
  style.color = white(0.62f);
  text(c, item.name, SkRect::MakeLTRB(content.left() + 18 + 7, content.top() + 2, content.right(), content.bottom() - 2), style);
  c.restore();
  if (downloading) {
    c.restore();
    ui.block(tile);
  } else {
    ui.tap(tileID, tile, [&model, item] { model.downloadCatalogLoop(item); });
  }
}

/// BronzeRecordingMenu: Exportar (WAV ou MP3 · 320 kbps) e Deletar de uma gravação de My Record.
/// `origin` diz onde o menu abriu (a grade ou a barra lateral): só ali aparece o ProgressView da exportação.
MenuOverlay recordingMenu(AppModel& model, const AppModel::Track& track, SkPoint pointer, std::function<void(AlertOverlay)> openAlert,
                          const std::string& origin) {
  MenuOverlay menu;
  menu.anchor = SkRect::MakeXYWH(pointer.x(), pointer.y(), 0, 0);
  menu.atPointer = true;
  menu.items = {"Exportar", "Deletar"};
  menu.choose = [&model, track, openAlert, origin](int index) {
    AlertOverlay alert;
    if (index == 0) {
      alert.title = "Exportar grava\xC3\xA7\xC3\xA3o";
      alert.message = "Escolha o formato de \"" + track.name + "\".";
      alert.buttons.push_back({"WAV", AlertButton::Role::normal, [&model, id = track.id, origin] { model.exportRecording(id, false, origin); }});
      alert.buttons.push_back({"MP3 \xC2\xB7 320 kbps", AlertButton::Role::normal, [&model, id = track.id, origin] { model.exportRecording(id, true, origin); }});
      alert.buttons.push_back({"Cancelar", AlertButton::Role::cancel, {}});
    } else {
      alert.title = "Deletar grava\xC3\xA7\xC3\xA3o?";
      alert.message = "\"" + track.name + "\" ser\xC3\xA1 apagada deste aparelho.";
      alert.buttons.push_back({"Cancelar", AlertButton::Role::cancel, {}});
      alert.buttons.push_back({"Deletar", AlertButton::Role::destructive, [&model, id = track.id] { model.deleteRecording(id); }});
    }
    if (openAlert) openAlert(alert);
  };
  return menu;
}

}  // namespace

PlaylistScreen::PlaylistScreen(AppModel& model, juce::Component& parent, Host host)
    : model_(model), host_(std::move(host)), nameField_(parent, [this] { if (host_.redraw) host_.redraw(); }) {}

void PlaylistScreen::open() {
  editorStage_ = 0;
  nameField_.hide();
  scroll_.clear();
}

void PlaylistScreen::back() {
  if (editorStage_ == 3) { editorStage_ = 2; nameField_.show(editorName_, "Nome da playlist", 0, false); return; }
  if (editorStage_ > 0) { editorStage_ = 0; nameField_.hide(); return; }
  if (model_.importingMedia() || model_.loadingLoop()) return;
  nameField_.hide();
  if (host_.close) host_.close();
}

void PlaylistScreen::showError() {
  if (model_.playlistError.empty() || !host_.openAlert) return;
  host_.openAlert({"Playlist", model_.playlistError, {{"OK", AlertButton::Role::normal, {}}}});
  model_.playlistError.clear();
}

void PlaylistScreen::paintTitleBar(SkCanvas& c, SkSize size, float windowTop) {
  const SkRect full = SkRect::MakeWH(size.width(), size.height());
  backdrop(c, full, windowTop, SkRect::MakeLTRB(0, -windowTop, size.width(), 0));
}

void PlaylistScreen::render(SkCanvas& c, Ui& ui, SkSize size) {
  const SkRect full = SkRect::MakeWH(size.width(), size.height());
  backdrop(c, full, ui);
  ui.block(full);
  showError();
  const bool busy = model_.importingMedia() || model_.loadingLoop();
  const SkRect area = inset(full, 12);
  header(c, SkRect::MakeXYWH(area.left(), area.top(), area.width(), 30));
  const SkRect bar = SkRect::MakeLTRB(area.left(), area.bottom() - 50, area.right(), area.bottom());
  float bottom = bar.top() - kGap;
  if (busy) {
    // ProgressView("Adicionando músicas…") entre as músicas e a barra.
    const float label = lineHeight(11);
    const float height = 20 + 6 + label;
    const SkRect progress = SkRect::MakeLTRB(area.left(), bottom - height, area.right(), bottom);
    spinner(c, ui, {progress.centerX(), progress.top() + 10}, 9, neon());
    TextStyle style;
    style.size = 11;
    style.color = theme::primary();
    text(c, "Adicionando m\xC3\xBAsicas\xE2\x80\xA6", SkRect::MakeXYWH(progress.left(), progress.bottom() - label, progress.width(), label), style);
    bottom = progress.top() - kGap;
  }
  const SkRect body = SkRect::MakeLTRB(area.left(), area.top() + 30 + kGap, area.right(), bottom);
  const SkRect sets = SkRect::MakeXYWH(body.left(), body.top(), 214, body.height());
  const SkRect tracks = SkRect::MakeLTRB(sets.right() + kGap, body.top(), body.right(), body.bottom());
  if (busy) c.saveLayerAlphaf(&body, 0.5f);
  setColumn(c, ui, sets);
  trackGrid(c, ui, tracks);
  if (busy) {
    c.restore();
    ui.block(body);
  }
  bottomBar(c, ui, bar);
  if (editorStage_ > 0) editor(c, ui, size);
  else nameField_.hide();
}

void PlaylistScreen::header(SkCanvas& c, const SkRect& r) {
  // HStack(spacing: 10) { título PLAYLIST; Spacer; cápsula do set aberto }
  sectionTitle(c, r.left(), r.centerY(), "Playlist", neon(), 15);
  const auto lists = model_.playlists();
  const std::string id = model_.selectedPlaylistID();
  const auto list = model_.selectedUserPlaylist();
  const Color tint = setTint(id, lists);
  const std::string name = list ? list->name : "All";
  const std::string count = setCount(id, model_);
  // HStack(spacing: 6) { ícone 12; nome; contagem }.font(12).padding(.horizontal, 10).frame(height: 28)
  const float iconWidth = symbolWidth(12, setIcon(id));
  const float nameWidth = std::min(textWidth(name, 12), r.width() * 0.6f);
  const float countWidth = count.empty() ? 0 : textWidth(count, 12);
  const float width = 10 + iconWidth + 6 + nameWidth + (count.empty() ? 0 : 6 + countWidth) + 10;
  const SkRect pill = SkRect::MakeXYWH(r.right() - width, r.centerY() - 14, width, 28);
  fill(c, capsule(pill), opacity(tint, 0.12f));
  stroke(c, capsule(pill), opacity(tint, 0.45f), 1);
  float x = pill.left() + 10;
  drawIcon(c, setIcon(id), {x + iconWidth / 2, pill.centerY()}, 12, tint);
  x += iconWidth + 6;
  TextStyle style;
  style.size = 12;
  style.align = Align::leading;
  style.color = white(0.88f);
  text(c, name, SkRect::MakeXYWH(x, pill.top(), nameWidth + 1, pill.height()), style);
  x += nameWidth + 6;
  if (!count.empty()) {
    style.color = white(0.45f);
    text(c, count, SkRect::MakeXYWH(x, pill.top(), countWidth + 1, pill.height()), style);
  }
}

void PlaylistScreen::setButton(SkCanvas& c, Ui& ui, const SkRect& r, const AppModel::Playlist& list, bool editable) {
  const std::string selected = model_.selectedPlaylistID();
  const std::string id = "playlist.set." + list.id;
  setFace(c, r, list.name, setIcon(list.id), setTint(list.id, model_.playlists()), setCount(list.id, model_), selected == list.id, 13, ui.pressed(id));
  const std::string listID = list.id;
  std::function<void()> hold;
  if (editable) hold = [this, list] { edit(list); };
  ui.tap(id, r, [this, listID] { model_.selectPlaylist(listID); }, hold);
}

void PlaylistScreen::setColumn(SkCanvas& c, Ui& ui, const SkRect& r) {
  studioPanel(c, r, 14);
  // ScrollView { LazyVStack(spacing: 6) { All; divisória; as playlists } .padding(7) }
  const auto lists = model_.playlists();
  const float content = 7 + kSetHeight + 6 + 5 + static_cast<float>(lists.size()) * (kSetHeight + 6) + 7 - (lists.empty() ? 6 : 0);
  const float maxScroll = std::max(0.0f, content - r.height());
  float& scroll = scroll_["sets"];
  scroll = std::clamp(scroll, 0.0f, maxScroll);
  ui.add("playlist.sets.scroll", r, Gesture{{}, {}, {}, 0, [this, maxScroll](float dy) {
           scroll_["sets"] = std::clamp(scroll_["sets"] - dy, 0.0f, maxScroll);
         }});
  c.save();
  c.clipRRect(rounded(r, 14), true);
  float y = r.top() + 7 - scroll;
  const float left = r.left() + 7, width = r.width() - 14;
  AppModel::Playlist all;
  all.id = AppModel::libraryPlaylistID;
  all.name = "All";
  setButton(c, ui, SkRect::MakeXYWH(left, y, width, kSetHeight), all, false);
  y += kSetHeight + 6;
  // BronzePlaylistLook.divider: linha clara no meio que some nas pontas.
  const SkRect divider = SkRect::MakeXYWH(left, y + 2, width, 1);
  fillGradient(c, SkRRect::MakeRect(divider), {divider.left(), divider.centerY()}, {divider.right(), divider.centerY()},
               {{clear(), 0}, {white(0.16f), 0.5f}, {clear(), 1}});
  y += 5 + 6;
  for (const auto& list : lists) {
    const SkRect row = SkRect::MakeXYWH(left, y, width, kSetHeight);
    if (row.bottom() >= r.top() && row.top() <= r.bottom()) setButton(c, ui, row, list, !AppModel::isFixedPlaylist(list.id));
    y += kSetHeight + 6;
  }
  c.restore();
}

void PlaylistScreen::playButton(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, bool selected, bool enabled, std::function<void()> tap) {
  // Play/Stop de cada música: o mesmo vidro verde/vermelho do Play do transporte.
  const bool playing = selected && model_.loopPlaying();
  GlassStyle style;
  style.tint = hex(playing ? 0xff4d5e : 0x3ee07a);
  style.active = true;
  style.size = 16;
  style.radius = 9;
  glassButton(c, ui, id, r, {}, style, std::move(tap), {}, enabled && !model_.loadingLoop(), playing ? Icon::stop : Icon::play);
}

void PlaylistScreen::trackGrid(SkCanvas& c, Ui& ui, const SkRect& r) {
  studioPanel(c, r, 14);
  const std::string id = model_.selectedPlaylistID();
  const auto list = model_.selectedUserPlaylist();
  const bool isAll = id == AppModel::libraryPlaylistID;
  const bool isRecords = id == AppModel::myRecordPlaylistID;
  const bool isLoops = id == AppModel::loopsPlaylistID;
  const Color tint = setTint(id, model_.playlists());
  const auto tracks = list ? list->tracks : std::vector<AppModel::Track>{};
  const auto pending = isLoops ? model_.pendingCatalogLoops() : std::vector<AppModel::CatalogLoop>{};
  // ScrollView { LazyVGrid(4 colunas, 7) { músicas; loops a baixar }; vazio }.padding(8)
  const SkRect inner = inset(r, 8);
  const float cell = (inner.width() - kGridSpacing * 3) / 4;
  const std::size_t count = tracks.size() + pending.size();
  const int rows = static_cast<int>((count + 3) / 4);
  const bool empty = !isLoops && tracks.empty();
  float content = 8 + static_cast<float>(rows) * kTileHeight + static_cast<float>(std::max(0, rows - 1)) * kGridSpacing + 8;
  if (empty) content += 8 + 28 + lineHeight(26) + 8 + lineHeight(12) * 2 + 28;
  const float maxScroll = std::max(0.0f, content - r.height());
  float& scroll = scroll_["grid." + id];
  scroll = std::clamp(scroll, 0.0f, maxScroll);
  const std::string key = "grid." + id;
  ui.add("playlist.grid.scroll", r, Gesture{{}, {}, {}, 0, [this, key, maxScroll](float dy) {
           scroll_[key] = std::clamp(scroll_[key] - dy, 0.0f, maxScroll);
         }});
  c.save();
  c.clipRRect(rounded(r, 14), true);
  const bool unlocked = model_.libraryUnlocked();
  for (std::size_t index = 0; index < count; ++index) {
    const int row = static_cast<int>(index / 4), column = static_cast<int>(index % 4);
    const SkRect slot = SkRect::MakeXYWH(inner.left() + static_cast<float>(column) * (cell + kGridSpacing),
                                         inner.top() - scroll + static_cast<float>(row) * (kTileHeight + kGridSpacing), cell, kTileHeight);
    if (slot.bottom() < r.top() || slot.top() > r.bottom()) continue;
    const SkRect play = SkRect::MakeXYWH(slot.left(), slot.top(), kTileHeight, kTileHeight);
    const SkRect tile = SkRect::MakeLTRB(play.right() + kPlayGap, slot.top(), slot.right(), slot.bottom());
    if (index < tracks.size()) {
      const auto& track = tracks[index];
      const bool selected = model_.selectedTrackID() && *model_.selectedTrackID() == track.id;
      const std::string trackID = track.id;
      playButton(c, ui, "playlist.play." + trackID, play, selected, true, [this, selected, trackID] {
        if (selected) model_.toggleLoopPlayback();
        else model_.selectUserTrack(trackID, true);
      });
      TileLook look;
      look.number = static_cast<int>(index) + 1;
      look.tint = tint;
      look.selected = selected;
      look.playing = model_.loopPlaying();
      look.size = kTileFont;
      const std::string tileID = "playlist.track." + trackID;
      musicTile(c, ui, tile, track.name, look, ui.pressed(tileID));
      if (isLoops && !unlocked) drawIcon(c, Icon::lock, {tile.right() - 10 - 7, tile.centerY()}, 14, white());
      // .overlay { ProgressView().tint(.white) } enquanto a gravação exporta.
      if (isRecords && model_.recordingExportBusy() == "grid:" + trackID) spinner(c, ui, {tile.centerX(), tile.centerY()}, 10, white());
      std::function<void()> menu;
      if (isRecords)
        menu = [this, track, &ui] {
          if (host_.openMenu) host_.openMenu(recordingMenu(model_, track, ui.pointer, host_.openAlert, "grid:" + track.id));
        };
      else
        menu = [this, track, &ui] { trackMenu(track, ui.pointer); };
      ui.tap(tileID, tile, [this, trackID] { model_.selectUserTrack(trackID); }, menu);
    } else {
      // Loop do R2 ainda não baixado: o Play apagado e o botão de baixar (cadeado sem a biblioteca).
      const auto& item = pending[index - tracks.size()];
      playButton(c, ui, "playlist.play.pending." + item.key, play, false, false, {});
      pendingLoopTile(c, ui, model_, tile, item, 2, "playlist.loop." + item.key);
    }
  }
  if (empty) {
    const std::string message = isAll ? "Nenhuma m\xC3\xBAsica adicionada."
                                : isRecords ? "Nenhuma grava\xC3\xA7\xC3\xA3o ainda. Use o bot\xC3\xA3o REC ao lado do tempo da m\xC3\xBAsica."
                                            : "Esta playlist ainda n\xC3\xA3o possui m\xC3\xBAsicas.";
    emptyMessage(c, inner, inner.top() - scroll + 8, isRecords ? Icon::recordCircle : Icon::musicNote, tint, message);
  }
  c.restore();
}

void PlaylistScreen::trackMenu(const AppModel::Track& track, SkPoint pointer) {
  if (!host_.openMenu) return;
  const std::string id = model_.selectedPlaylistID();
  const bool isAll = id == AppModel::libraryPlaylistID;
  const bool isLoops = id == AppModel::loopsPlaylistID;
  MenuOverlay menu;
  menu.anchor = SkRect::MakeXYWH(pointer.x(), pointer.y(), 0, 0);
  menu.atPointer = true;
  if (isLoops) {
    // BronzeLoopTrackMenu: apagar o loop baixado (volta para a lista de download).
    menu.items = {"Apagar loop baixado"};
    menu.choose = [this, track](int) {
      AlertOverlay alert;
      alert.title = "Apagar loop baixado?";
      alert.message = "\"" + track.name + "\" sai deste aparelho e pode ser baixado de novo.";
      alert.buttons.push_back({"Cancelar", AlertButton::Role::cancel, {}});
      alert.buttons.push_back({"Apagar", AlertButton::Role::destructive, [this, id = track.id] { model_.deleteCatalogLoop(id); }});
      if (host_.openAlert) host_.openAlert(alert);
    };
  } else {
    menu.items = {isAll ? "Apagar m\xC3\xBAsica da biblioteca" : "Retirar da playlist"};
    menu.choose = [this, isAll, id, trackID = track.id](int) {
      if (isAll) model_.removeLibraryTrack(trackID);
      else model_.removeTrack(trackID, id);
    };
  }
  host_.openMenu(std::move(menu));
}

void PlaylistScreen::bottomBar(SkCanvas& c, Ui& ui, const SkRect& r) {
  const std::string id = model_.selectedPlaylistID();
  const auto list = model_.selectedUserPlaylist();
  const bool isRecords = id == AppModel::myRecordPlaylistID;
  const bool isLoops = id == AppModel::loopsPlaylistID;
  const bool busy = model_.importingMedia() || model_.loadingLoop();
  const float width = (r.width() - kGap * 3) / 4;
  auto cell = [&](int index) { return SkRect::MakeXYWH(r.left() + static_cast<float>(index) * (width + kGap), r.top(), width, r.height()); };
  GlassStyle backStyle;
  backStyle.size = 15;
  labelButton(c, ui, "playlist.back", cell(0), "Voltar", Icon::chevronLeft, backStyle, [this] { back(); }, !busy);
  GlassStyle remove;
  remove.tint = red();
  remove.size = 15;
  remove.idleTint = true;
  labelButton(c, ui, "playlist.deleteAll", cell(1), "Delete All", Icon::trash, remove, [this] { confirmDeleteAll(); },
              !busy && !isRecords && !isLoops && list && !list->tracks.empty());
  GlassStyle add;
  add.tint = green();
  add.active = true;
  add.size = 15;
  labelButton(c, ui, "playlist.add", cell(2), "Add m\xC3\xBAsica", Icon::plus, add, [this] { chooseTracks(); }, !busy && !isRecords && !isLoops);
  GlassStyle create;
  create.tint = neon();
  create.size = 15;
  create.idleTint = true;
  labelButton(c, ui, "playlist.create", cell(3), "Create playlist", Icon::musicNoteList, create, [this] {
    editorID_.clear();
    editorName_.clear();
    selectedTracks_.clear();
    editorStage_ = 2;
    nameField_.show("", "Nome da playlist", 0, false);
  }, !busy);
}

void PlaylistScreen::confirmDeleteAll() {
  const std::string id = model_.selectedPlaylistID();
  const bool isAll = id == AppModel::libraryPlaylistID;
  AlertOverlay alert;
  alert.title = isAll ? "Apagar todas as m\xC3\xBAsicas da biblioteca e das playlists?" : "Retirar todas as m\xC3\xBAsicas desta playlist?";
  alert.buttons.push_back({"Confirmar", AlertButton::Role::destructive, [this, id, isAll] {
                             const auto list = model_.playlist(id);
                             if (!list) return;
                             for (const auto& track : list->tracks) {
                               if (isAll) model_.removeLibraryTrack(track.id);
                               else model_.removeTrack(track.id, id);
                             }
                           }});
  alert.buttons.push_back({"Cancelar", AlertButton::Role::cancel, {}});
  if (host_.openAlert) host_.openAlert(alert);
}

void PlaylistScreen::chooseTracks() {
  // .fileImporter(allowedContentTypes: [.audio], allowsMultipleSelection: true)
  const std::string target = model_.selectedPlaylistID();
  chooser_ = std::make_unique<juce::FileChooser>(juce::String::fromUTF8("Add m\xC3\xBAsica"), juce::File::getSpecialLocation(juce::File::userMusicDirectory),
                                                 "*.mp3;*.wav;*.wave;*.m4a;*.aif;*.aiff;*.caf;*.flac;*.aac;*.ogg;*.opus");
  chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles |
                            juce::FileBrowserComponent::canSelectMultipleItems,
                        [this, target](const juce::FileChooser& chooser) {
                          const auto files = chooser.getResults();
                          if (!files.isEmpty()) model_.importTracks(files, target);
                          if (host_.redraw) host_.redraw();
                        });
}

void PlaylistScreen::edit(const AppModel::Playlist& list) {
  editorID_ = list.id;
  editorName_ = list.name;
  std::set<std::string> keys;
  for (const auto& track : list.tracks) keys.insert(track.key);
  selectedTracks_.clear();
  for (const auto& track : model_.allLibraryTracks())
    if (keys.count(track.key) > 0) selectedTracks_.insert(track.id);
  editorStage_ = 2;
  nameField_.show(editorName_, "Nome da playlist", 0, false);
  if (host_.redraw) host_.redraw();
}

void PlaylistScreen::editor(SkCanvas& c, Ui& ui, SkSize size) {
  ui.dropFastRedraws();
  const SkRect full = SkRect::MakeWH(size.width(), size.height());
  backdrop(c, full, ui);
  ui.block(full);
  // VStack(spacing: 14) { título; conteúdo; botões (48) }.padding(30)
  const SkRect area = inset(full, 30);
  sectionTitle(c, area.centerX() - (12 + textWidth(editorID_.empty() ? "NOVA PLAYLIST" : "EDITAR PLAYLIST", 17, 1.6f)) / 2, area.top() + lineHeight(17) / 2,
               editorID_.empty() ? "Nova playlist" : "Editar playlist", neon(), 17);
  const SkRect actions = SkRect::MakeLTRB(area.left(), area.bottom() - 48, area.right(), area.bottom());
  const SkRect content = SkRect::MakeLTRB(area.left(), area.top() + lineHeight(17) + 14, area.right(), actions.top() - 14);
  if (editorStage_ == 2) {
    nameField_.onChange = [this] { editorName_ = nameField_.text(); };
    nameField_.onReturn = [this] {
      editorName_ = nameField_.text();
      if (juce::String(editorName_).trim().isNotEmpty()) { editorStage_ = 3; nameField_.hide(); if (host_.redraw) host_.redraw(); }
    };
    // VStack(alignment: .leading, spacing: 6) { "NOME DA PLAYLIST"; campo }.padding(16), no meio da altura.
    const float label = lineHeight(10);
    const float height = 16 + label + 6 + TextField::height() + 16;
    const SkRect panel = SkRect::MakeXYWH(content.left(), content.centerY() - height / 2, content.width(), height);
    studioPanel(c, panel, 14);
    TextStyle style;
    style.size = 10;
    style.tracking = 1.4f;
    style.color = white(0.5f);
    style.align = Align::leading;
    text(c, "NOME DA PLAYLIST", SkRect::MakeXYWH(panel.left() + 16, panel.top() + 16, panel.width() - 32, label), style);
    nameField_.draw(c, SkRect::MakeXYWH(panel.left() + 16, panel.top() + 16 + label + 6, panel.width() - 32, TextField::height()));
  } else {
    nameField_.hide();
    const Color tint = hex(kAllTint);
    // HStack(spacing: 8) { ícone 16; nome 18; Spacer; "N músicas" 11 }
    const float headerHeight = lineHeight(18);
    float x = content.left();
    drawIcon(c, Icon::musicNoteList, {x + symbolWidth(16) / 2, content.top() + headerHeight / 2}, 16, tint);
    x += symbolWidth(16) + 8;
    const std::string count = std::to_string(selectedTracks_.size()) + " m\xC3\xBAsicas";
    const float countWidth = textWidth(count, 11);
    TextStyle name;
    name.size = 18;
    name.align = Align::leading;
    name.color = white(0.9f);
    text(c, editorName_, SkRect::MakeLTRB(x, content.top(), content.right() - countWidth - 8, content.top() + headerHeight), name);
    TextStyle countStyle;
    countStyle.size = 11;
    countStyle.align = Align::trailing;
    countStyle.color = white(0.5f);
    text(c, count, SkRect::MakeLTRB(content.right() - countWidth - 1, content.top(), content.right(), content.top() + headerHeight), countStyle);
    const SkRect panel = SkRect::MakeLTRB(content.left(), content.top() + headerHeight + 14, content.right(), content.bottom());
    studioPanel(c, panel, 14);
    const auto library = model_.allLibraryTracks();
    const SkRect inner = inset(panel, 8);
    const float cell = (inner.width() - 5 * 3) / 4;
    const int rows = static_cast<int>((library.size() + 3) / 4);
    float total = 16 + static_cast<float>(rows) * kTileHeight + static_cast<float>(std::max(0, rows - 1)) * 5;
    if (library.empty()) total += 8 + 28 + lineHeight(26) + 8 + lineHeight(12) * 2 + 28;
    const float maxScroll = std::max(0.0f, total - panel.height());
    float& scroll = scroll_["editor"];
    scroll = std::clamp(scroll, 0.0f, maxScroll);
    ui.add("playlist.editor.scroll", panel, Gesture{{}, {}, {}, 0, [this, maxScroll](float dy) {
             scroll_["editor"] = std::clamp(scroll_["editor"] - dy, 0.0f, maxScroll);
           }});
    c.save();
    c.clipRRect(rounded(panel, 14), true);
    for (std::size_t index = 0; index < library.size(); ++index) {
      const int row = static_cast<int>(index / 4), column = static_cast<int>(index % 4);
      const SkRect tile = SkRect::MakeXYWH(inner.left() + static_cast<float>(column) * (cell + 5), inner.top() - scroll + static_cast<float>(row) * (kTileHeight + 5),
                                           cell, kTileHeight);
      if (tile.bottom() < panel.top() || tile.top() > panel.bottom()) continue;
      const std::string trackID = library[index].id;
      TileLook look;
      look.number = static_cast<int>(index) + 1;
      look.tint = tint;
      look.selected = selectedTracks_.count(trackID) > 0;
      look.check = true;
      look.size = 13;
      const std::string id = "playlist.editor.track." + trackID;
      musicTile(c, ui, tile, library[index].name, look, ui.pressed(id));
      ui.tap(id, tile, [this, trackID] {
        if (selectedTracks_.count(trackID) > 0) selectedTracks_.erase(trackID);
        else selectedTracks_.insert(trackID);
      });
    }
    if (library.empty())
      emptyMessage(c, inner, inner.top() - scroll + 8, Icon::musicNote, tint,
                   "Nenhuma m\xC3\xBAsica adicionada. Voc\xC3\xAA pode criar a playlist vazia.");
    c.restore();
  }
  // HStack(spacing: 10) { Cancelar/Voltar; Apagar playlist; Continuar/Salvar }
  std::vector<int> buttons{0};
  if (editorStage_ == 2 && !editorID_.empty()) buttons.push_back(1);
  buttons.push_back(2);
  const float width = (actions.width() - 10 * static_cast<float>(buttons.size() - 1)) / static_cast<float>(buttons.size());
  float x = actions.left();
  for (const int kind : buttons) {
    const SkRect button = SkRect::MakeXYWH(x, actions.top(), width, actions.height());
    x += width + 10;
    GlassStyle style;
    style.size = 15;
    if (kind == 0) {
      glassButton(c, ui, "playlist.editor.cancel", button, editorStage_ == 3 ? "Voltar" : "Cancelar", style, [this] {
        if (editorStage_ == 3) { editorStage_ = 2; nameField_.show(editorName_, "Nome da playlist", 0, false); }
        else { editorStage_ = 0; nameField_.hide(); }
      });
    } else if (kind == 1) {
      style.tint = red();
      style.idleTint = true;
      glassButton(c, ui, "playlist.editor.delete", button, "Apagar playlist", style, [this] {
        AlertOverlay alert;
        alert.title = "Apagar esta playlist? As m\xC3\xBAsicas continuam na biblioteca All.";
        alert.buttons.push_back({"Apagar playlist", AlertButton::Role::destructive, [this] {
                                   if (!editorID_.empty()) model_.deletePlaylist(editorID_);
                                   editorStage_ = 0;
                                   nameField_.hide();
                                   model_.selectPlaylist(AppModel::libraryPlaylistID);
                                 }});
        alert.buttons.push_back({"Cancelar", AlertButton::Role::cancel, {}});
        if (host_.openAlert) host_.openAlert(alert);
      });
    } else {
      style.tint = green();
      style.active = true;
      const bool named = juce::String::fromUTF8(editorName_.c_str()).trim().isNotEmpty();
      glassButton(c, ui, "playlist.editor.save", button, editorStage_ == 3 ? "Salvar" : "Continuar", style, [this] {
        if (editorStage_ == 2) {
          editorName_ = nameField_.text();
          editorStage_ = 3;
          nameField_.hide();
        } else {
          model_.savePlaylist(editorID_, editorName_, false, selectedTracks_);
          editorStage_ = 0;
        }
      }, {}, named);
    }
  }
}

// MARK: lateral (BronzeNativePlaylistSidebar)

namespace {

constexpr float kSidebarRow = 46;
constexpr float kSidebarBlock = 40;
const Color kBlockTint = hex(0xb18cff);

/// BronzeNativePlaylistSidebar.blockRow: faixa roxa com o nome em caixa alta separando as músicas.
void blockRow(SkCanvas& c, const SkRect& r, const std::string& name, bool editing, bool pressed) {
  const SkRRect shape = rounded(r, theme::buttonCornerRadius);
  c.save();
  c.clipRRect(shape, true);
  fillGradient(c, SkRRect::MakeRect(r), {r.left(), r.centerY()}, {r.right(), r.centerY()}, {{opacity(kBlockTint, 0.2f), 0}, {opacity(kBlockTint, 0.04f), 1}});
  c.restore();
  stroke(c, shape, opacity(kBlockTint, 0.35f), 1);
  // HStack(spacing: 7) { LED 6; NOME 11 (tracking 1,2); linha que some; grip no Edit }.padding(.horizontal, 11)
  float x = r.left() + 11;
  float right = r.right() - 11;
  const SkRect led = SkRect::MakeXYWH(x, r.centerY() - 3, 6, 6);
  shadow(c, capsule(led), kBlockTint, 4);
  fill(c, capsule(led), kBlockTint);
  x += 6 + 7;
  if (editing) {
    const float gripWidth = 12 * 1.1f;
    drawIcon(c, Icon::grip, {right - gripWidth / 2, r.centerY()}, 12, white(0.4f));
    right -= gripWidth + 7;
  }
  const std::string upperName = juce::String::fromUTF8(name.c_str()).toUpperCase().toStdString();
  const float textW = std::min(textWidth(upperName, 11, 1.2f), std::max(0.0f, right - x));
  TextStyle style;
  style.size = 11;
  style.tracking = 1.2f;
  style.color = kBlockTint;
  style.align = Align::leading;
  text(c, upperName, SkRect::MakeXYWH(x, r.top(), textW + 1, r.height()), style);
  x += textW + 7;
  if (right > x) {
    const SkRect line = SkRect::MakeLTRB(x, r.centerY() - 0.5f, right, r.centerY() + 0.5f);
    fillGradient(c, SkRRect::MakeRect(line), {line.left(), line.centerY()}, {line.right(), line.centerY()},
                 {{opacity(kBlockTint, 0.45f), 0}, {opacity(kBlockTint, 0), 1}});
  }
  if (pressed) fill(c, shape, white(0.08f));
}

}  // namespace

PlaylistSidebar::PlaylistSidebar(AppModel& model, Host host) : model_(model), host_(std::move(host)) {}

void PlaylistSidebar::open() {
  // A lateral é criada de novo a cada vez que abre no Mac: a lista dos sets e o Edit começam fechados.
  model_.preparePlaylistSidebar();
  setsOpen_ = false;
  editing_ = false;
  dragged_.clear();
}

void PlaylistSidebar::render(SkCanvas& c, Ui& ui, const SkRect& r) {
  studioPanel(c, r, 12);
  const auto sidebar = model_.playlistSidebar();
  const std::string scope = sidebar.scope;
  const auto list = model_.sidebarPlaylist(scope);
  const bool isLoops = list && list->id == AppModel::loopsPlaylistID;
  const std::string setID = list ? list->id : std::string(AppModel::libraryPlaylistID);
  const Color tint = setTint(setID, model_.playlists());
  // VStack(spacing: 8) { seletor 42; botões 46; lista; carregando }.padding(8)
  const SkRect inner = inset(r, 8);
  const SkRect selector = SkRect::MakeXYWH(inner.left(), inner.top(), inner.width(), 42);
  setFace(c, selector, list ? list->name : "All", setIcon(setID), tint, setCount(setID, model_), true, 12, ui.pressed("sidebar.sets"), true, setsOpen_);
  ui.tap("sidebar.sets", selector, [this] { setsOpen_ = !setsOpen_; });

  // HStack(spacing: 5) { repeat 48 (58 com o cadeado na Loops); Auto; Add-BL; Edit }
  const SkRect row = SkRect::MakeXYWH(inner.left(), selector.bottom() + 8, inner.width(), 46);
  const bool repeat = list ? list->repeatEnabled : sidebar.repeatEnabled;
  const bool autoAdvance = list ? list->autoAdvance : sidebar.autoAdvance;
  const float repeatWidth = isLoops ? 58 : 48;
  {
    GlassStyle style;
    style.tint = green();
    style.active = repeat;
    style.size = 14;
    style.led = true;
    const SkRect button = SkRect::MakeXYWH(row.left(), row.top(), repeatWidth, row.height());
    std::optional<ShadowLayer> glow;
    glow.emplace(c, button, style.active ? opacity(style.tint, 0.35f) : clear(), 6);
    const Color color = glassBackground(c, button, style, ui.pressed("sidebar.repeat"));
    const float total = 3 + 3 + lineHeight(style.size);
    const float top = button.centerY() - total / 2;
    const SkRect led = SkRect::MakeXYWH(button.centerX() - 8, top, 16, 3);
    if (style.active) shadow(c, capsule(led), style.tint, 5);
    fill(c, capsule(led), style.active ? style.tint : white(0.12f));
    const float iconY = top + 6 + lineHeight(style.size) / 2;
    if (isLoops) {
      // HStack(spacing: 2) { repeat; cadeado 9 }
      const float repeatW = 14 * 1.15f, lockW = 9 * 0.8f;
      const float left = button.centerX() - (repeatW + 2 + lockW) / 2;
      drawIcon(c, Icon::repeatArrows, {left + repeatW / 2, iconY}, 14, color);
      drawIcon(c, Icon::lock, {left + repeatW + 2 + lockW / 2, iconY}, 9, color);
    } else {
      drawIcon(c, Icon::repeatArrows, {button.centerX(), iconY}, 14, color);
    }
    glow.reset();
    ui.tap("sidebar.repeat", button, [this] { model_.toggleSidebarRepeat(); });
  }
  {
    const int count = isLoops ? 1 : 3;
    const float width = (row.width() - repeatWidth - 5 * static_cast<float>(count)) / static_cast<float>(count);
    float x = row.left() + repeatWidth + 5;
    if (!isLoops) {
      GlassStyle automatic;
      automatic.tint = hex(0xffd25a);
      automatic.active = autoAdvance;
      automatic.size = 12;
      automatic.led = true;
      glassButton(c, ui, "sidebar.auto", SkRect::MakeXYWH(x, row.top(), width, row.height()), "Auto", automatic, [this] { model_.toggleSidebarAuto(); });
      x += width + 5;
      GlassStyle block;
      block.tint = kBlockTint;
      block.size = 12;
      block.led = true;
      block.idleTint = true;
      glassButton(c, ui, "sidebar.block", SkRect::MakeXYWH(x, row.top(), width, row.height()), "Add-BL", block, [this] { model_.addSidebarBlock(); });
      x += width + 5;
    }
    GlassStyle edit;
    edit.tint = green();
    edit.active = editing_;
    edit.size = 12;
    edit.led = true;
    glassButton(c, ui, "sidebar.edit", SkRect::MakeXYWH(x, row.top(), width, row.height()), "Edit", edit, [this] {
      editing_ = !editing_;
      dragged_.clear();
    });
  }

  // ProgressView("Carregando…") embaixo enquanto uma música abre ou chega.
  float bottom = inner.bottom();
  if (model_.loadingLoop() || model_.importingMedia()) {
    const float height = 20 + 6 + lineHeight(12);
    const SkRect progress = SkRect::MakeLTRB(inner.left(), bottom - height, inner.right(), bottom);
    spinner(c, ui, {progress.centerX(), progress.top() + 10}, 8, neon());
    TextStyle label;
    label.size = 12;
    label.color = white(0.6f);
    text(c, "Carregando\xE2\x80\xA6", SkRect::MakeLTRB(progress.left(), progress.top() + 26, progress.right(), progress.bottom()), label);
    bottom = progress.top() - 8;
  }
  const SkRect area = SkRect::MakeLTRB(inner.left(), row.bottom() + 8, inner.right(), bottom);

  // ScrollView { LazyVStack(spacing: 5) { músicas e blocos; loops a baixar; vazio } }
  const auto tracks = model_.sidebarTracks(scope);
  const auto blocks = model_.sidebarBlocks(scope);
  const auto items = model_.sidebarItems(scope);
  const auto pending = isLoops ? model_.pendingCatalogLoops() : std::vector<AppModel::CatalogLoop>{};
  auto findTrack = [&](const std::string& id) -> const AppModel::SidebarTrack* {
    for (const auto& entry : tracks) if (entry.track.id == id) return &entry;
    return nullptr;
  };
  auto findBlock = [&](const std::string& id) -> const AppModel::SidebarBlock* {
    for (const auto& block : blocks) if (block.id == id) return &block;
    return nullptr;
  };
  float total = 0;
  for (const auto& id : items) total += (findBlock(id) ? kSidebarBlock : kSidebarRow) + 5;
  total += static_cast<float>(pending.size()) * (kSidebarRow + 5);
  const bool empty = items.empty() && !isLoops;
  if (empty) total += 28 + lineHeight(26) + 8 + lineHeight(12) * 2 + 28;
  else if (total > 0) total -= 5;
  const float maxScroll = std::max(0.0f, total - area.height());
  scroll_ = std::clamp(scroll_, 0.0f, maxScroll);
  ui.add("sidebar.scroll", area, Gesture{{}, {}, {}, 0, [this, maxScroll](float dy) {
           scroll_ = std::clamp(scroll_ - dy, 0.0f, maxScroll);
           if (host_.redraw) host_.redraw();
         }});
  const auto selectedTrack = model_.selectedTrackID();
  const bool unlocked = model_.libraryUnlocked();
  // Uma linha (música ou bloco); `preview` é a cópia que segue o ponteiro no arrastar.
  auto drawItem = [&](const std::string& id, const SkRect& rect, int number, bool preview) {
    if (const auto* block = findBlock(id)) {
      blockRow(c, rect, block->name, editing_, !preview && ui.pressed("sidebar.item." + id));
      return;
    }
    const auto* entry = findTrack(id);
    if (entry == nullptr) return;
    TileLook look;
    look.number = number;
    look.tint = tint;
    look.selected = selectedTrack && *selectedTrack == id;
    look.playing = model_.loopPlaying();
    look.grip = editing_;
    look.lines = 1;
    musicTile(c, ui, rect, entry->track.name, look, !preview && ui.pressed("sidebar.item." + id));
    if (isLoops && !unlocked) drawIcon(c, Icon::lock, {rect.right() - 10 - 6, rect.centerY()}, 12, white());
    if (entry->playlistID == AppModel::myRecordPlaylistID && model_.recordingExportBusy() == "sidebar:" + id)
      spinner(c, ui, {rect.centerX(), rect.centerY()}, 10, white());
  };
  rows_.clear();
  c.save();
  c.clipRect(area, true);
  float y = area.top() - scroll_;
  int number = 0;
  for (const auto& id : items) {
    const bool isBlock = findBlock(id) != nullptr;
    const float height = isBlock ? kSidebarBlock : kSidebarRow;
    const SkRect rect = SkRect::MakeXYWH(area.left(), y, area.width(), height);
    y += height + 5;
    if (!isBlock) ++number;
    rows_.push_back({id, rect});
    if (rect.bottom() < area.top() || rect.top() > area.bottom()) continue;
    const SkRect visible = SkRect::MakeLTRB(rect.left(), std::max(rect.top(), area.top()), rect.right(), std::min(rect.bottom(), area.bottom()));
    if (id == dragged_) {
      // O lugar da linha que está sendo arrastada fica marcado (a cópia segue o ponteiro).
      const SkRect layer = rect.makeOutset(8, 8);
      c.saveLayerAlphaf(&layer, 0.35f);
      drawItem(id, rect, number, true);
      c.restore();
    } else {
      drawItem(id, rect, number, false);
    }
    Gesture gesture;
    if (const auto* block = findBlock(id)) {
      const auto copy = *block;
      gesture.tap = [this, copy] {
        if (host_.openName) host_.openName("Nome do bloco", copy.name, [this, id = copy.id](const std::string& name) { model_.renameSidebarBlock(id, name); });
      };
      gesture.hold = [this, copy, &ui] { blockMenu(copy, ui.pointer); };
    } else if (const auto* entry = findTrack(id)) {
      const auto copy = *entry;
      gesture.tap = [this, copy] {
        if (editing_) return;
        model_.selectPlaylist(copy.playlistID, true);
        model_.selectUserTrack(copy.track.id);
      };
      gesture.hold = [this, copy, scope, &ui] { trackMenu(copy, scope, ui.pointer); };
    }
    if (editing_) {
      // onDrag / onDrop do Mac: passar por cima de outra linha já troca a ordem.
      gesture.minimumDistance = 3;
      gesture.drag = [this, id](const DragInfo& info) {
        if (info.phase == DragPhase::ended) {
          dragged_.clear();
        } else {
          dragged_ = id;
          dragPoint_ = info.location;
          for (const auto& [other, rect] : rows_)
            if (other != id && rect.contains(info.location.x(), info.location.y())) {
              model_.moveSidebarItem(id, other);
              break;
            }
        }
        if (host_.redraw) host_.redraw();
      };
    }
    ui.add("sidebar.item." + id, visible, gesture);
  }
  for (const auto& item : pending) {
    const SkRect rect = SkRect::MakeXYWH(area.left(), y, area.width(), kSidebarRow);
    y += kSidebarRow + 5;
    if (rect.bottom() < area.top() || rect.top() > area.bottom()) continue;
    pendingLoopTile(c, ui, model_, rect, item, 1, "sidebar.loop." + item.key);
  }
  if (empty) emptyMessage(c, area, area.top() - scroll_, Icon::musicNote, tint, "Nenhuma m\xC3\xBAsica adicionada.");
  c.restore();

  if (!dragged_.empty()) {
    for (const auto& [id, rect] : rows_) {
      if (id != dragged_) continue;
      const SkRect floating = rect.makeOffset(0, dragPoint_.y() - rect.centerY());
      const SkRect layer = floating.makeOutset(12, 12);
      c.saveLayerAlphaf(&layer, 0.85f);
      int index = 0, position = 0;
      for (const auto& other : items) {
        if (!findBlock(other)) ++position;
        if (other == id) { index = position; break; }
      }
      drawItem(id, floating, index, true);
      c.restore();
    }
  }
  if (setsOpen_) setsList(c, ui, area, scope, tint);
}

void PlaylistSidebar::setsList(SkCanvas& c, Ui& ui, const SkRect& r, const std::string& scope, Color tint) {
  // Por cima da lista: ScrollView { VStack(spacing: 5) { All; divisória; as playlists }.padding(7) }
  ui.block(r);
  const SkRRect shape = rounded(r, 12);
  shadow(c, shape, black(0.6f), 14, 0, 6);
  fillVertical(c, shape, {hex(0x1b2030), hex(0x0d0f15)});
  const auto lists = model_.playlists();
  const float total = 7 + 40 + 5 + 5 + 5 + static_cast<float>(lists.size()) * 45 - (lists.empty() ? 5 : 0) + 7;
  const float maxScroll = std::max(0.0f, total - r.height());
  setsScroll_ = std::clamp(setsScroll_, 0.0f, maxScroll);
  ui.add("sidebar.sets.scroll", r, Gesture{{}, {}, {}, 0, [this, maxScroll](float dy) {
           setsScroll_ = std::clamp(setsScroll_ - dy, 0.0f, maxScroll);
           if (host_.redraw) host_.redraw();
         }});
  c.save();
  c.clipRRect(shape, true);
  const float left = r.left() + 7, width = r.width() - 14;
  float y = r.top() + 7 - setsScroll_;
  auto button = [&](const std::string& name, const std::string& id, const std::string& playlistID) {
    const SkRect rect = SkRect::MakeXYWH(left, y, width, 40);
    y += 40 + 5;
    const std::string key = "sidebar.set." + id;
    setFace(c, rect, name, setIcon(playlistID), setTint(playlistID, model_.playlists()), setCount(playlistID, model_), scope == id, 12, ui.pressed(key));
    const SkRect visible = SkRect::MakeLTRB(rect.left(), std::max(rect.top(), r.top()), rect.right(), std::min(rect.bottom(), r.bottom()));
    if (visible.height() > 0)
      ui.tap(key, visible, [this, id] {
        model_.setSidebarScope(id);
        setsOpen_ = false;
        editing_ = false;
        scroll_ = 0;
      });
  };
  button("All", "all", AppModel::libraryPlaylistID);
  const SkRect divider = SkRect::MakeXYWH(left, y + 2, width, 1);
  fillGradient(c, SkRRect::MakeRect(divider), {divider.left(), divider.centerY()}, {divider.right(), divider.centerY()},
               {{clear(), 0}, {white(0.16f), 0.5f}, {clear(), 1}});
  y += 5 + 5;
  for (const auto& list : lists) button(list.name, list.id, list.id);
  c.restore();
  stroke(c, shape, opacity(tint, 0.4f), 1);
}

void PlaylistSidebar::trackMenu(const AppModel::SidebarTrack& entry, const std::string& scope, SkPoint pointer) {
  if (!host_.openMenu) return;
  MenuOverlay menu;
  menu.anchor = SkRect::MakeXYWH(pointer.x(), pointer.y(), 0, 0);
  menu.atPointer = true;
  const auto track = entry.track;
  if (entry.playlistID == AppModel::myRecordPlaylistID) {
    host_.openMenu(recordingMenu(model_, track, pointer, host_.openAlert, "sidebar:" + track.id));
    return;
  } else if (entry.playlistID == AppModel::loopsPlaylistID) {
    menu.items = {"Apagar loop baixado"};
    menu.choose = [this, track](int) {
      AlertOverlay alert;
      alert.title = "Apagar loop baixado?";
      alert.message = "\"" + track.name + "\" sai deste aparelho e pode ser baixado de novo.";
      alert.buttons.push_back({"Cancelar", AlertButton::Role::cancel, {}});
      alert.buttons.push_back({"Apagar", AlertButton::Role::destructive, [this, id = track.id] { model_.deleteCatalogLoop(id); }});
      if (host_.openAlert) host_.openAlert(alert);
    };
  } else {
    const bool all = scope == "all";
    menu.items = {all ? "Apagar m\xC3\xBAsica da biblioteca" : "Retirar da playlist"};
    menu.choose = [this, all, track, playlistID = entry.playlistID](int) {
      if (all) model_.removeLibraryTrack(track.id);
      else model_.removeTrack(track.id, playlistID);
    };
  }
  host_.openMenu(std::move(menu));
}

void PlaylistSidebar::blockMenu(const AppModel::SidebarBlock& block, SkPoint pointer) {
  if (!host_.openMenu) return;
  MenuOverlay menu;
  menu.anchor = SkRect::MakeXYWH(pointer.x(), pointer.y(), 0, 0);
  menu.atPointer = true;
  menu.items = {"Renomear", "Apagar bloco"};
  menu.choose = [this, block](int index) {
    if (index == 0) {
      if (host_.openName) host_.openName("Nome do bloco", block.name, [this, id = block.id](const std::string& name) { model_.renameSidebarBlock(id, name); });
    } else {
      model_.deleteSidebarBlock(block.id);
    }
  };
  host_.openMenu(std::move(menu));
}

}  // namespace bk
