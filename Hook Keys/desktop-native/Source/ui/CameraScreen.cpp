#include "platform/PickedFiles.h"
#include "ui/CameraScreen.h"

#include "include/core/SkSurface.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace bk {

namespace {

// Medidas do Mac (BronzeCameraStage com onMac = true).
constexpr float kUiSize = 14;
constexpr float kBarHeight = 40;
constexpr float kRadius = 10;
constexpr float kTopMargin = 12;
constexpr float kTopBarHeight = kBarHeight + 12;
constexpr float kShutter = 54;
constexpr float kBottomBarHeight = kShutter + 14;
constexpr float kClockWidth = 64;
#if JUCE_ANDROID
// Celular (BronzeCameraStage com phone = true): cinco oitavas e o display menor.
constexpr int kFirstNote = 36, kLastNote = 96;
constexpr float kChordWidth = 170, kChordHeight = 54, kChordText = 26, kSideMargin = 16;
#else
constexpr int kFirstNote = 21, kLastNote = 108;
constexpr float kChordWidth = 260, kChordHeight = 82, kChordText = 40, kSideMargin = 32;
#endif

const Color kBoxFill{0.03f, 0.03f, 0.03f, 0.72f};
const Color kKeyboardBorder{0.75f, 0.30f, 1.0f, 0.55f};
const Color kChordBorder{0.94f, 0.68f, 0.40f, 0.55f};
const Color kChordColor{0.94f, 0.68f, 0.40f, 1.0f};

SkPoint clamped(SkPoint center, SkSize size, const SkRect& area) {
  const float minX = area.left() + size.width() / 2, maxX = std::max(minX, area.right() - size.width() / 2);
  const float minY = area.top() + size.height() / 2, maxY = std::max(minY, area.bottom() - size.height() / 2);
  return {std::min(std::max(center.x(), minX), maxX), std::min(std::max(center.y(), minY), maxY)};
}

SkRect around(SkPoint center, SkSize size) {
  return SkRect::MakeXYWH(center.x() - size.width() / 2, center.y() - size.height() / 2, size.width(), size.height());
}

std::string elapsed(double seconds) {
  const int total = std::max(0, static_cast<int>(seconds));
  char text[16];
  std::snprintf(text, sizeof text, "%d:%02d", total / 60, total % 60);
  return text;
}

float iconWidth(Icon icon) {
  const float base = kUiSize + 3;
  switch (icon) {
    case Icon::chevronLeft: return base * 0.62f;
    case Icon::chevronDown: return base * 0.8f;
    case Icon::cameraFilters: return base * 1.1f;
    case Icon::cameraRotate: return base * 1.25f;
    default: return base;
  }
}

void chordBoxLook(SkCanvas& c, const SkRect& box, const std::string& chord, float scale) {
  const SkRRect shape = rounded(box, 14);
  fill(c, shape, kBoxFill);
  strokeBorder(c, shape, kChordBorder, 1);
  TextStyle style;
  style.size = kChordText * scale;
  style.color = kChordColor;
  style.minScale = 0.5f;
  text(c, chord.empty() ? "\xE2\x80\x93" : chord, box.makeInset(12, 6), style);
}

}  // namespace

CameraScreen::CameraScreen(AppModel& model, juce::PropertiesFile& settings, Host host)
    : model_(model), settings_(settings), host_(std::move(host)), layout_(settings) {}

CameraScreen::~CameraScreen() {
  model_.cameraRecordToggle = nullptr;
  if (camera_ && camera_->recording()) camera_->stopRecording([this] { model_.stopCameraAudio(); }, {});
  camera_.reset();
}

void CameraScreen::open() {
  if (camera_) return;
  layout_.reload();
  keyboardCenter_.reset();
  chordCenter_.reset();
  camera_ = std::make_unique<CameraController>(settings_);
  camera_->changed = [this] { if (host_.redraw) host_.redraw(); };
  camera_->start();
#if JUCE_ANDROID
  // A tela gira com o celular (em pé ou deitado) só enquanto o CAM está aberto.
  cam::setScreenRotation(cam::ScreenRotation::free);
#endif
  // Com o CAM aberto, o REC mapeado no MIDI liga e desliga o vídeo, sem confirmação.
  model_.cameraRecordToggle = [this] {
    if (!camera_) return;
    if (camera_->recording()) stopRecording();
    else startRecording();
  };
}

bool CameraScreen::busy() const { return camera_ && (camera_->recording() || camera_->finishing()); }

void CameraScreen::close() {
  if (!camera_ || busy()) return;
  model_.cameraRecordToggle = nullptr;
  if (host_.releaseKeyboard) host_.releaseKeyboard();
  camera_->stop();
  camera_.reset();
  keyboardFingers_.clear();
  chordFingers_.clear();
#if JUCE_ANDROID
  cam::setScreenRotation(cam::ScreenRotation::landscape);
#endif
  if (host_.close) host_.close();
}

void CameraScreen::notice(const std::string& message) {
  AlertOverlay alert;
  alert.title = message;
  alert.buttons.push_back({"OK", AlertButton::Role::cancel, {}});
  if (host_.openAlert) host_.openAlert(alert);
}

// MARK: medidas

SkSize CameraScreen::keyboardSize() const {
  // Teclas da mesma altura do teclado do player (no Mac vale a altura da janela).
  const float scale = static_cast<float>(layout_.keyboardScale());
  const float full = std::max(200.0f, size_.width() - kSideMargin);
#if JUCE_ANDROID
  // Em pé vale a mesma altura de deitado.
  const float keys = std::min(96.0f, std::max(66.0f, std::min(size_.width(), size_.height()) * 0.17f));
#else
  const float panel = std::min(210.0f, std::max(96.0f, size_.height() * 0.23f));
  const float keys = panel - 35 - 7 - 8 * 2;
#endif
  // Zoom: menor que 1 encolhe tudo; maior que 1 só cresce a altura (a largura já é a da tela).
  return {std::max(140.0f, std::min(full, full * scale)), keys * scale + 26};
}

SkSize CameraScreen::chordSize() const {
  const float scale = static_cast<float>(layout_.chordScale());
  return {kChordWidth * scale, kChordHeight * scale};
}

SkRect CameraScreen::keyboardFrame() const {
  const SkRect area = SkRect::MakeWH(size_.width(), size_.height());
  const SkSize box = keyboardSize();
  const bool portrait = size_.height() > size_.width();
  const float bottomBarTop = size_.height() - kBottomBarHeight;
  SkPoint center{size_.width() / 2, bottomBarTop - box.height() / 2 - 8};
  if (keyboardCenter_) center = *keyboardCenter_;
  else if (const auto saved = layout_.center("keyboard", portrait)) center = {saved->x() * size_.width(), saved->y() * size_.height()};
  return around(clamped(center, box, area), box);
}

SkRect CameraScreen::chordFrame() const {
  const SkRect area = SkRect::MakeWH(size_.width(), size_.height());
  const SkSize box = chordSize();
  const bool portrait = size_.height() > size_.width();
  const float controlsBottom = kTopMargin + kTopBarHeight;
  SkPoint center{size_.width() / 2, controlsBottom + 10 + box.height() / 2};
  if (chordCenter_) center = *chordCenter_;
  else if (const auto saved = layout_.center("chord", portrait)) center = {saved->x() * size_.width(), saved->y() * size_.height()};
  return around(clamped(center, box, area), box);
}

// MARK: tela

void CameraScreen::render(SkCanvas& c, Ui& ui, SkSize size) {
  if (!camera_) return;
  size_ = size;
  const SkRect full = SkRect::MakeWH(size.width(), size.height());
  ui.block(full);
#if JUCE_ANDROID
  cam::updateScreenTurn();
  // O Android tira a câmera do app que saiu da frente: o vídeo é fechado e, na volta, a câmera reabre.
  if (camera_->stalled()) {
    if (camera_->recording()) stopRecording();
    else camera_->reopen();
  }
#endif
  // A câmera com o filtro, preenchendo a tela (30 quadros por segundo).
  bool mirrored = true;
  CameraController::drawCamera(c, camera_->latestFrame(&mirrored), mirrored, camera_->filter(), full);
  ui.animate(full, 2, 0);

  if (camera_->takeMicrophoneDenied()) notice("Sem acesso ao microfone. Libere o Bronze Keys nos Ajustes do sistema.");
  // O motor pode reiniciar o áudio (troca de placa) e fechar a gravação sozinho.
  if (camera_->recording() && !model_.cameraAudioRunning()) stopRecording();

  const SkRect keyboard = keyboardFrame();
  const SkRect chord = chordFrame();
  if (layout_.showKeyboard()) keyboardBox(c, ui, keyboard);
  if (layout_.showChords()) chordBox(c, ui, chord);
  if (camera_->recording()) captureOverlays(keyboard, chord, ui);

  const auto access = camera_->access();
  if (access == CameraController::Access::denied || access == CameraController::Access::unavailable) {
    TextStyle style;
    style.size = 15;
    style.lines = 4;
    text(c,
         access == CameraController::Access::denied ? "Sem acesso \xC3\xA0 c\xC3\xA2mera. Libere o Bronze Keys nos Ajustes do sistema."
                                                    : "Nenhuma c\xC3\xA2mera encontrada.",
         full.makeInset(16, 16), style);
  }

  // Em cima: microfone, Keyboard, Acordes e qualidade. Embaixo: Voltar | REC no meio | filtro e câmera.
  topBar(c, ui, SkRect::MakeXYWH(0, kTopMargin, size.width(), kTopBarHeight));
  bottomBar(c, ui, SkRect::MakeXYWH(0, size.height() - kBottomBarHeight, size.width(), kBottomBarHeight));

  if (camera_->finishing()) {
    // ProgressView("Salvando vídeo…"): o círculo girando em cima do texto.
    TextStyle label;
    label.size = 13;
    const std::string message = "Salvando v\xC3\xAD" "deo\xE2\x80\xA6";
    const float width = textWidth(message, 13) + 32;
    const float height = 16 + 22 + 8 + lineHeight(13) + 16;
    const SkRect card = SkRect::MakeXYWH(full.centerX() - width / 2, full.centerY() - height / 2, width, height);
    fill(c, rounded(card, 12), black(0.85f));
    const SkPoint center{card.centerX(), card.top() + 16 + 11};
    for (int spoke = 0; spoke < 8; ++spoke) {
      const double step = std::floor(ui.time() * 12);
      const float angle = static_cast<float>((spoke * 45 + step * 45) * 3.14159265 / 180);
      const float alpha = 0.25f + 0.75f * static_cast<float>(spoke) / 7;
      line(c, {center.x() + 5 * std::cos(angle), center.y() + 5 * std::sin(angle)}, {center.x() + 10 * std::cos(angle), center.y() + 10 * std::sin(angle)},
           white(alpha), 2.2f);
    }
    text(c, message, SkRect::MakeXYWH(card.left(), card.top() + 16 + 22 + 8, card.width(), lineHeight(13)), label);
    ui.block(full);
  }
}

std::optional<double> CameraScreen::pinch(std::map<int, SkPoint>& fingers, const DragInfo& info, const SkRect& frame) {
  const auto spread = [&fingers] {
    const SkPoint a = fingers.begin()->second, b = std::next(fingers.begin())->second;
    return static_cast<double>(std::max(20.0f, SkPoint::Distance(a, b)));
  };
  const bool two = fingers.size() >= 2;
  const double before = two ? spread() : 0;
  if (info.phase == DragPhase::ended) {
    fingers.erase(info.source);
    // O dedo que ficou continua arrastando de onde está.
    if (two && !fingers.empty()) {
      const SkPoint rest = fingers.begin()->second;
      grabOffset_ = {frame.centerX() - rest.x(), frame.centerY() - rest.y()};
    }
    return two ? std::optional<double>(1.0) : std::nullopt;
  }
  fingers[info.source] = info.location;
  if (fingers.size() < 2) return std::nullopt;
  return two ? spread() / before : 1.0;
}

void CameraScreen::keyboardBox(SkCanvas& c, Ui& ui, const SkRect& box) {
  const SkRRect shape = rounded(box, 10);
  fill(c, shape, kBoxFill);
  strokeBorder(c, shape, kKeyboardBorder, 1);
  fill(c, capsule(SkRect::MakeXYWH(box.centerX() - 28, box.top() + 7.5f, 56, 5)), white(0.55f));
  const SkRect keys = SkRect::MakeXYWH(box.left() + 6, box.top() + 20, box.width() - 12, box.height() - 26);
  if (host_.keyboard) host_.keyboard(c, ui, keys, kFirstNote, kLastNote);
  // A tela inteira é refeita a cada quadro: o teclado não precisa do redesenho rápido dele.
  ui.dropFastRedraws();
  // O teclado arrasta pela alça (para não tocar nota ao mover); a rolagem nela muda o zoom.
  Gesture handle;
  handle.drag = [this](const DragInfo& info) {
    if (const auto factor = pinch(keyboardFingers_, info, keyboardFrame())) {
      layout_.setKeyboardScale(layout_.keyboardScale() * *factor);
      return;
    }
    if (info.phase == DragPhase::began) {
      const SkRect frame = keyboardFrame();
      grabOffset_ = {frame.centerX() - info.start.x(), frame.centerY() - info.start.y()};
    }
    const SkPoint center = clamped({info.location.x() + grabOffset_.x(), info.location.y() + grabOffset_.y()}, keyboardSize(),
                                   SkRect::MakeWH(size_.width(), size_.height()));
    keyboardCenter_ = center;
    if (info.phase == DragPhase::ended) {
      layout_.setCenter({center.x() / std::max(1.0f, size_.width()), center.y() / std::max(1.0f, size_.height())}, "keyboard",
                        size_.height() > size_.width());
      keyboardCenter_.reset();
    }
  };
  handle.wheel = [this](float dy) { layout_.setKeyboardScale(layout_.keyboardScale() * std::exp(dy / 300)); };
  ui.add("cam.keyboard.handle", SkRect::MakeXYWH(box.left(), box.top(), box.width(), 20), handle);
}

void CameraScreen::chordBox(SkCanvas& c, Ui& ui, const SkRect& box) {
  chordBoxLook(c, box, model_.chordDisplay(), static_cast<float>(layout_.chordScale()));
  // O display arrasta por qualquer ponto.
  Gesture gesture;
  gesture.drag = [this](const DragInfo& info) {
    if (const auto factor = pinch(chordFingers_, info, chordFrame())) {
      layout_.setChordScale(layout_.chordScale() * *factor);
      return;
    }
    if (info.phase == DragPhase::began) {
      const SkRect frame = chordFrame();
      grabOffset_ = {frame.centerX() - info.start.x(), frame.centerY() - info.start.y()};
    }
    const SkPoint center = clamped({info.location.x() + grabOffset_.x(), info.location.y() + grabOffset_.y()}, chordSize(),
                                   SkRect::MakeWH(size_.width(), size_.height()));
    chordCenter_ = center;
    if (info.phase == DragPhase::ended) {
      layout_.setCenter({center.x() / std::max(1.0f, size_.width()), center.y() / std::max(1.0f, size_.height())}, "chord",
                        size_.height() > size_.width());
      chordCenter_.reset();
    }
  };
  gesture.wheel = [this](float dy) { layout_.setChordScale(layout_.chordScale() * std::exp(dy / 300)); };
  ui.add("cam.chord", box, gesture);
}

void CameraScreen::captureOverlays(const SkRect& keyboard, const SkRect& chord, const Ui& ui) {
  // Gravando: o teclado e o display entram no vídeo como estão na tela, na resolução do vídeo.
  // Do teclado vai só o teclado (sem a alça e sem a caixa).
  const float k = camera_->longSide() / std::max(1.0f, std::max(size_.width(), size_.height()));
  std::vector<CameraController::Overlay> next;
  auto snapshot = [&](const SkRect& frame, const std::function<void(SkCanvas&)>& draw) {
    const int width = static_cast<int>(std::ceil(frame.width() * k)), height = static_cast<int>(std::ceil(frame.height() * k));
    auto surface = SkSurfaces::Raster(workingInfo(std::max(1, width), std::max(1, height)));
    if (!surface) return;
    SkCanvas& canvas = *surface->getCanvas();
    canvas.clear(SK_ColorTRANSPARENT);
    canvas.scale(k, k);
    canvas.translate(-frame.left(), -frame.top());
    draw(canvas);
    next.push_back({surface->makeImageSnapshot(), frame});
  };
  if (layout_.showKeyboard() && host_.keyboard) {
    const SkRect keys = SkRect::MakeXYWH(keyboard.left() + 6, keyboard.top() + 20, keyboard.width() - 12, keyboard.height() - 26);
    snapshot(keys, [&](SkCanvas& canvas) {
      Ui offscreen;
      offscreen.now = ui.time();
      host_.keyboard(canvas, offscreen, keys, kFirstNote, kLastNote);
    });
  }
  if (layout_.showChords()) {
    const std::string text = model_.chordDisplay();
    const float scale = static_cast<float>(layout_.chordScale());
    snapshot(chord, [&](SkCanvas& canvas) { chordBoxLook(canvas, chord, text, scale); });
  }
  camera_->setOverlays(std::move(next));
}

// MARK: barras

float CameraScreen::chip(SkCanvas& c, Ui& ui, const std::string& id, float x, float top, std::optional<Icon> icon, const std::string& label,
                         std::function<void()> tap, bool enabled, bool measureOnly) {
  // HStack(spacing: 5) { ícone; texto } .padding(.horizontal, 10) .frame(minWidth: 52, height: 40)
  const float labelWidth = label.empty() ? 0 : textWidth(label, kUiSize);
  const float content = (icon ? iconWidth(*icon) : 0) + (icon && !label.empty() ? 5 : 0) + labelWidth;
  const float width = std::max(52.0f, content + 20);
  if (measureOnly) return width;
  const SkRect r = SkRect::MakeXYWH(x, top, width, kBarHeight);
  if (!enabled) {
    const SkRect layer = r.makeOutset(4, 4);
    c.saveLayerAlphaf(&layer, 0.45f);
  }
  const SkRRect shape = rounded(r, kRadius);
  fill(c, shape, white(ui.pressed(id) && enabled ? 0.16f : 0.08f));
  stroke(c, shape, white(0.18f), 1);
  float cursor = r.centerX() - content / 2;
  if (icon) {
    drawIcon(c, *icon, {cursor + iconWidth(*icon) / 2, r.centerY()}, kUiSize + 3, white(0.9f));
    cursor += iconWidth(*icon) + 5;
  }
  if (!label.empty()) {
    TextStyle style;
    style.size = kUiSize;
    style.color = white(0.9f);
    style.align = Align::leading;
    text(c, label, SkRect::MakeXYWH(cursor, r.top(), labelWidth + 2, r.height()), style);
  }
  if (!enabled) c.restore();
  if (enabled) ui.tap(id, r, std::move(tap));
  else ui.block(r);
  return width;
}

void CameraScreen::topBar(SkCanvas& c, Ui& ui, const SkRect& r) {
  const bool available = model_.recordingAvailable();
  const bool isBusy = busy();
  const bool micMenu = available && camera_->microphone() && camera_->microphoneInputs().size() > 1;
  std::string micLabel = "Entrada";
  for (const auto& input : camera_->microphoneInputs())
    if (input.id == camera_->microphoneInputID()) {
#if JUCE_MAC
      micLabel = input.builtIn ? "Mac" : "Placa";
#elif JUCE_ANDROID
      micLabel = input.builtIn ? "Aparelho" : "Placa";
#else
      micLabel = input.builtIn ? "PC" : "Placa";
#endif
    }
  const std::string& quality = camera_->quality();
  // Larguras: microfone 48, entrada (chip), Keyboard 104, Acordes 96, qualidade (chip); espaço 8.
  float total = 104 + 8 + 96 + 8 + chip(c, ui, {}, 0, 0, std::nullopt, quality, {}, true, true);
  if (available) total += 48 + 8;
  if (micMenu) total += chip(c, ui, {}, 0, 0, Icon::chevronDown, micLabel, {}, true, true) + 8;
  const SkRect bar = SkRect::MakeXYWH(r.centerX() - (total + 12) / 2, r.top(), total + 12, kBarHeight + 12);
  fill(c, rounded(bar, kRadius + 6), black(0.55f));
  ui.block(bar);
  float x = bar.left() + 6;
  const float top = bar.top() + 6;
  if (available) {
    GlassStyle mic;
    mic.tint = hex(0x3ee07a);
    mic.active = camera_->microphone();
    mic.size = kUiSize;
    mic.radius = kRadius;
    mic.idleTint = true;
    glassButton(c, ui, "cam.mic", SkRect::MakeXYWH(x, top, 48, kBarHeight), "", mic, [this] { camera_->setMicrophone(!camera_->microphone()); }, {},
                !isBusy, camera_->microphone() ? Icon::micFill : Icon::micSlash, kUiSize + 3);
    x += 48 + 8;
  }
  if (micMenu) {
    const float width = chip(c, ui, {}, 0, 0, Icon::chevronDown, micLabel, {}, true, true);
    const SkRect anchor = SkRect::MakeXYWH(x, top, width, kBarHeight);
    chip(c, ui, "cam.micInput", x, top, Icon::chevronDown, micLabel,
         [this, anchor] {
           MenuOverlay menu;
           menu.anchor = anchor;
           menu.swiftUI = true;
           const auto& inputs = camera_->microphoneInputs();
           for (std::size_t i = 0; i < inputs.size(); ++i) {
             menu.items.push_back(inputs[i].name);
             if (inputs[i].id == camera_->microphoneInputID()) menu.selected = static_cast<int>(i);
           }
           menu.choose = [this](int index) {
             const auto& list = camera_->microphoneInputs();
             if (index >= 0 && index < static_cast<int>(list.size())) camera_->selectMicrophoneInput(list[static_cast<std::size_t>(index)].id);
           };
           if (host_.openMenu) host_.openMenu(menu);
         },
         !isBusy);
    x += width + 8;
  }
  GlassStyle keys;
  keys.tint = hex(0xc04dff);
  keys.active = layout_.showKeyboard();
  keys.size = kUiSize;
  keys.radius = kRadius;
  keys.idleTint = true;
  glassButton(c, ui, "cam.keyboard", SkRect::MakeXYWH(x, top, 104, kBarHeight), "Keyboard", keys, [this] {
    layout_.setShowKeyboard(!layout_.showKeyboard());
    if (!layout_.showKeyboard() && host_.releaseKeyboard) host_.releaseKeyboard();
  });
  x += 104 + 8;
  GlassStyle chords;
  chords.tint = theme::bronzeLight();
  chords.active = layout_.showChords();
  chords.size = kUiSize;
  chords.radius = kRadius;
  chords.idleTint = true;
  glassButton(c, ui, "cam.chords", SkRect::MakeXYWH(x, top, 96, kBarHeight), "Acordes", chords,
              [this] { layout_.setShowChords(!layout_.showChords()); });
  x += 96 + 8;
  const float qualityWidth = chip(c, ui, {}, 0, 0, std::nullopt, quality, {}, true, true);
  const SkRect qualityAnchor = SkRect::MakeXYWH(x, top, qualityWidth, kBarHeight);
  chip(c, ui, "cam.quality", x, top, std::nullopt, quality,
       [this, qualityAnchor] {
         MenuOverlay menu;
         menu.anchor = qualityAnchor;
         menu.swiftUI = true;
         const auto& qualities = camera_->qualities();
         for (std::size_t i = 0; i < qualities.size(); ++i) {
           menu.items.push_back(qualities[i]);
           if (qualities[i] == camera_->quality()) menu.selected = static_cast<int>(i);
         }
         menu.choose = [this](int index) {
           const auto& list = camera_->qualities();
           if (index >= 0 && index < static_cast<int>(list.size())) camera_->selectQuality(list[static_cast<std::size_t>(index)]);
         };
         if (host_.openMenu) host_.openMenu(menu);
       },
       !isBusy && !camera_->qualities().empty());
}

void CameraScreen::bottomBar(SkCanvas& c, Ui& ui, const SkRect& r) {
  fill(c, r, black(0.55f));
  ui.block(r);
  const float top = r.top() + (r.height() - kBarHeight) / 2;
  const bool isBusy = busy();
  chip(c, ui, "cam.back", r.left() + 16, top, Icon::chevronLeft, "Voltar", [this] { close(); }, !isBusy);
  // À direita: filtro e câmera (espaço 10).
  const std::string& filterName = camera_->filter().name;
  const std::string filterLabel = filterName == "Normal" ? std::string() : filterName;
  const float cameraWidth = chip(c, ui, {}, 0, 0, Icon::cameraRotate, {}, {}, true, true);
  const float filterWidth = chip(c, ui, {}, 0, 0, Icon::cameraFilters, filterLabel, {}, true, true);
  const SkRect cameraAnchor = SkRect::MakeXYWH(r.right() - 16 - cameraWidth, top, cameraWidth, kBarHeight);
  const SkRect filterAnchor = SkRect::MakeXYWH(cameraAnchor.left() - 10 - filterWidth, top, filterWidth, kBarHeight);
  chip(c, ui, "cam.filter", filterAnchor.left(), top, Icon::cameraFilters, filterLabel,
       [this, filterAnchor] {
         MenuOverlay menu;
         menu.anchor = filterAnchor;
         menu.swiftUI = true;
         const auto& filters = CameraFilter::all();
         for (std::size_t i = 0; i < filters.size(); ++i) {
           menu.items.push_back(filters[i].name);
           if (filters[i].name == camera_->filter().name) menu.selected = static_cast<int>(i);
         }
         menu.choose = [this](int index) {
           const auto& list = CameraFilter::all();
           if (index >= 0 && index < static_cast<int>(list.size())) camera_->selectFilter(list[static_cast<std::size_t>(index)].name);
         };
         if (host_.openMenu) host_.openMenu(menu);
       },
       !camera_->finishing());
  chip(c, ui, "cam.camera", cameraAnchor.left(), top, Icon::cameraRotate, {},
       [this, cameraAnchor] {
         MenuOverlay menu;
         menu.anchor = cameraAnchor;
         menu.swiftUI = true;
         menu.items = camera_->cameraNames();
         menu.selected = camera_->cameraIndex();
         menu.choose = [this](int index) { camera_->selectCamera(index); };
         if (host_.openMenu) host_.openMenu(menu);
       },
       !isBusy && !camera_->cameraNames().empty());

  if (model_.recordingAvailable()) {
    // Relógio | REC | espaço do mesmo tamanho do relógio (o REC fica no meio).
    const SkRect shutterRect = SkRect::MakeXYWH(r.centerX() - kShutter / 2, r.centerY() - kShutter / 2, kShutter, kShutter);
    if (const auto start = camera_->recordStart()) {
      TextStyle clock;
      clock.size = kUiSize + 1;
      clock.color = hex(0xff8f98);
      clock.align = Align::trailing;
      text(c, elapsed((juce::Time::getMillisecondCounterHiRes() - *start) / 1000.0),
           SkRect::MakeXYWH(shutterRect.left() - 10 - kClockWidth, r.top(), kClockWidth, r.height()), clock);
    }
    shutter(c, ui, shutterRect);
  }
}

void CameraScreen::shutter(SkCanvas& c, Ui& ui, const SkRect& r) {
  // REC: anel branco com o círculo vermelho; gravando, vira um quadrado que pulsa.
  const bool recording = camera_->recording();
  const bool enabled = !camera_->finishing() && camera_->access() == CameraController::Access::granted && !model_.recording();
  if (!enabled) {
    const SkRect layer = r.makeOutset(4, 4);
    c.saveLayerAlphaf(&layer, 0.45f);
  }
  const float size = r.width();
  strokeBorder(c, SkRRect::MakeOval(r), white(0.92f), 3);
  const float inner = recording ? size * 0.42f : size * 0.76f;
  const SkRect core = SkRect::MakeXYWH(r.centerX() - inner / 2, r.centerY() - inner / 2, inner, inner);
  const float phase = static_cast<float>(ui.time() * 2 * 3.14159265 / 0.7);
  fill(c, rounded(core, recording ? size * 0.1f : inner / 2), hex(0xff3b4a, recording ? 0.65f + 0.35f * std::cos(phase) : 1.0f));
  if (!enabled) c.restore();
  if (enabled) ui.tap("cam.rec", r, [this] { recTap(); });
  else ui.block(r);
}

// MARK: gravação

void CameraScreen::recTap() {
  if (camera_->recording()) {
    stopRecording();
    return;
  }
  // "Gravar vídeo?" com as fontes da Config Rec, o microfone e a qualidade.
  std::string names = model_.recordSourceNames();
  if (camera_->microphone()) names += names.empty() ? "Microfone" : ", Microfone";
  AlertOverlay alert;
  alert.title = "Gravar v\xC3\xAD" "deo?";
  alert.message = "Entra na grava\xC3\xA7\xC3\xA3o: " + names + ". Qualidade " + camera_->quality() +
                  ". Para mudar o \xC3\xA1udio, abra Config Rec nas configura\xC3\xA7\xC3\xB5" "es.";
  alert.buttons.push_back({"Cancelar", AlertButton::Role::cancel, {}});
  alert.buttons.push_back({"Gravar", AlertButton::Role::normal, [this] { startRecording(); }});
  if (host_.openAlert) host_.openAlert(alert);
}

void CameraScreen::startRecording() {
  if (!camera_ || !model_.recordingAvailable() || model_.recording() || camera_->recording()) return;
  const bool started = camera_->startRecording(size_, [this](const juce::File& file) { return model_.startCameraAudio(file); });
#if JUCE_ANDROID
  // O vídeo tem o formato da tela: gravando, ela não gira.
  if (started) cam::setScreenRotation(cam::ScreenRotation::locked);
#endif
  if (!started) notice("N\xC3\xA3o foi poss\xC3\xADvel iniciar a grava\xC3\xA7\xC3\xA3o. Confira se o \xC3\xA1udio est\xC3\xA1 ativo.");
  if (host_.redraw) host_.redraw();
}

void CameraScreen::stopRecording() {
  if (!camera_ || !camera_->recording()) return;
#if JUCE_ANDROID
  cam::setScreenRotation(cam::ScreenRotation::free);
#endif
  camera_->stopRecording([this] { model_.stopCameraAudio(); },
                         [this](std::optional<juce::File> file) {
                           if (!file) {
                             notice("A grava\xC3\xA7\xC3\xA3o falhou e n\xC3\xA3o foi salva.");
                             return;
                           }
                           save(*file);
                         });
  if (host_.redraw) host_.redraw();
}

void CameraScreen::save(const juce::File& file) {
#if JUCE_ANDROID
  // Celular: vai direto para a Galeria.
  juce::Thread::launch([file, alive = std::weak_ptr<bool>(alive_), this] {
    const bool saved = cam::saveToGallery(file);
    file.getParentDirectory().deleteRecursively();
    juce::MessageManager::callAsync([alive, saved, this] {
      if (alive.expired()) return;
      notice(saved ? "V\xC3\xAD" "deo salvo na Galeria." : "N\xC3\xA3o foi poss\xC3\xADvel salvar o v\xC3\xAD" "deo.");
      if (host_.redraw) host_.redraw();
    });
  });
#else
  // Mac (e Windows): escolhe onde salvar; depois a pasta temporária some.
  const auto folder = file.getParentDirectory();
  const auto start = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(file.getFileName());
  saveChooser_ = std::make_unique<juce::FileChooser>(juce::String(), start, "*.mp4");
  saveChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                                juce::FileBrowserComponent::warnAboutOverwriting,
                            [this, file, folder](const juce::FileChooser& chooser) {
                              savePicked(chooser, file, "mp4", [this, folder](Saved saved, juce::String) {
                                saveChooser_.reset();
                                if (saved == Saved::failed) notice("N\xC3\xA3o foi poss\xC3\xADvel salvar o v\xC3\xAD" "deo.");
                                folder.deleteRecursively();
                                if (host_.redraw) host_.redraw();
                              });
                            });
#endif
}

}  // namespace bk
