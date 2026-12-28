#pragma once

// Tela do CAM (BronzeCameraStage e BronzeCameraStageView do Mac): a câmera em tela cheia, o teclado e
// o display de acordes arrastáveis por cima e as barras de app de câmera (em cima: microfone,
// Keyboard, Acordes e qualidade; embaixo: Voltar | REC redondo | filtro e câmera). Os botões não
// entram no vídeo.

#include "model/AppModel.h"
#include "model/CameraController.h"
#include "ui/Overlay.h"
#include "ui/SkiaView.h"
#include "ui/Widgets.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace bk {

class CameraScreen {
public:
  struct Host {
    std::function<void(AlertOverlay)> openAlert;
    std::function<void(MenuOverlay)> openMenu;
    std::function<void()> close;
    std::function<void()> redraw;
    /// O teclado neon do player (as mesmas teclas, o mesmo toque).
    std::function<void(SkCanvas&, Ui&, const SkRect&, int, int)> keyboard;
    /// Solta a nota do mouse (o teclado sumiu ou a tela fechou).
    std::function<void()> releaseKeyboard;
  };

  CameraScreen(AppModel& model, juce::PropertiesFile& settings, Host host);
  ~CameraScreen();

  void open();
  bool isOpen() const { return camera_ != nullptr; }
  void render(SkCanvas& c, Ui& ui, SkSize size);

private:
  void topBar(SkCanvas& c, Ui& ui, const SkRect& r);
  void bottomBar(SkCanvas& c, Ui& ui, const SkRect& r);
  void keyboardBox(SkCanvas& c, Ui& ui, const SkRect& box);
  void chordBox(SkCanvas& c, Ui& ui, const SkRect& box);
  void shutter(SkCanvas& c, Ui& ui, const SkRect& r);
  float chip(SkCanvas& c, Ui& ui, const std::string& id, float x, float top, std::optional<Icon> icon, const std::string& label,
             std::function<void()> tap, bool enabled, bool measureOnly = false);
  void captureOverlays(const SkRect& keyboard, const SkRect& chord, const Ui& ui);

  SkSize keyboardSize() const;
  SkSize chordSize() const;
  SkRect keyboardFrame() const;
  SkRect chordFrame() const;

  bool busy() const;
  void close();
  void recTap();
  void startRecording();
  void stopRecording();
  void save(const juce::File& file);
  void notice(const std::string& message);

  AppModel& model_;
  juce::PropertiesFile& settings_;
  Host host_;
  CameraLayout layout_;
  std::unique_ptr<CameraController> camera_;
  std::unique_ptr<juce::FileChooser> saveChooser_;
  SkSize size_{};
  // Arrastando: o centro da caixa enquanto o mouse não solta.
  std::optional<SkPoint> keyboardCenter_, chordCenter_;
  SkPoint grabOffset_{};
};

}  // namespace bk
