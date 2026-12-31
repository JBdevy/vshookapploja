#pragma once

// CAM (BronzeCameraController, BronzeCameraLayout, BronzeCameraQuality, BronzeCameraFilter e
// BronzeMicFile do Mac): a câmera em tela cheia com o filtro, o teclado e o display por cima, e o REC
// de vídeo com o áudio interno do Bronze Keys (as fontes da Config Rec) e o microfone. O vídeo sai
// como a tela: câmera com o filtro + teclado + display, sem os botões.

#include "platform/Camera.h"

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

#include "include/core/SkImage.h"
#include "include/core/SkRect.h"

class SkCanvas;

#include <array>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace bk {

/// Filtros do CAM, iguais em todas as versões (as contas do filtro CSS e uma cor por cima).
struct CameraFilter {
  std::string name;
  double sepia = 0, saturation = 1, contrast = 1, brightness = 1;
  std::optional<std::array<double, 4>> tint;  // r, g, b (0–255), a
  static const std::vector<CameraFilter>& all();
  static const CameraFilter& named(const std::string& name);
  /// Matriz 4x5 do Skia, na ordem sepia → saturate → contrast → brightness (como no CSS).
  std::array<float, 20> matrix() const;
};

/// Posição (centro em frações da tela, paisagem e vertical), visibilidade e zoom do teclado e do display.
/// Fica no ui.settings ("bronze.cam.layout") e vai no backup ("cameraLayout").
class CameraLayout {
public:
  static constexpr double minKeyboardScale = 0.4, maxKeyboardScale = 2, minChordScale = 0.5, maxChordScale = 3;
  explicit CameraLayout(juce::PropertiesFile& settings);
  void reload();
  std::optional<SkPoint> center(const std::string& box, bool portrait) const;
  void setCenter(SkPoint point, const std::string& box, bool portrait);
  bool showKeyboard() const { return showKeyboard_; }
  bool showChords() const { return showChords_; }
  double keyboardScale() const { return keyboardScale_; }
  double chordScale() const { return chordScale_; }
  void setShowKeyboard(bool show) { showKeyboard_ = show; save(); }
  void setShowChords(bool show) { showChords_ = show; save(); }
  void setKeyboardScale(double scale);
  void setChordScale(double scale);
  /// Só os campos conhecidos e dentro dos limites (salvo ou vindo do backup).
  static juce::var sanitized(const juce::var& source);

private:
  void save();
  juce::PropertiesFile& settings_;
  std::map<std::string, SkPoint> positions_;
  bool showKeyboard_ = true, showChords_ = true;
  double keyboardScale_ = 1, chordScale_ = 1;
};

class CameraController {
public:
  enum class Access { unknown, granted, denied, unavailable };
  struct MicInput {
    std::string id, name;
    bool builtIn = false;
  };
  /// Teclado ou display como estão na tela (frame em pontos da tela), para entrar no vídeo.
  struct Overlay {
    sk_sp<SkImage> image;
    SkRect frame;
  };

  explicit CameraController(juce::PropertiesFile& settings);
  ~CameraController();

  /// Algo mudou (thread principal): a tela redesenha.
  std::function<void()> changed;

  void start();
  void stop();

  Access access() const { return access_; }
  const std::vector<std::string>& cameraNames() const { return cameraNames_; }
  int cameraIndex() const { return cameraIndex_; }
  /// "720p", "1080p", "4K" que a câmera tem.
  const std::vector<std::string>& qualities() const { return qualities_; }
  const std::string& quality() const { return quality_; }
  const CameraFilter& filter() const { return *filter_; }
  void selectCamera(int index);
  void selectQuality(const std::string& quality);
  void selectFilter(const std::string& name);
  /// Lado maior do vídeo na qualidade escolhida.
  float longSide() const;

  // Microfone (fica salvo e vai no backup como "cameraMic" e "cameraMicInput").
  bool microphone() const { return microphone_; }
  void setMicrophone(bool on);
  /// O sistema negou o microfone (a tela mostra o aviso uma vez).
  bool takeMicrophoneDenied();
  const std::vector<MicInput>& microphoneInputs() const { return microphoneInputs_; }
  const std::string& microphoneInputID() const { return microphoneInputID_; }
  void selectMicrophoneInput(const std::string& id);

  /// A câmera aberta parou de mandar quadros (o sistema a tirou do app).
  bool stalled() const;
  void reopen();

  /// Quadro mais novo da câmera (a tela aplica o filtro e espelha).
  sk_sp<SkImage> latestFrame(bool* mirrored);

  // Gravação
  bool recording() const { return recording_; }
  bool finishing() const { return finishing_; }
  /// Quando começou (Time::getMillisecondCounterHiRes), para o relógio do REC.
  std::optional<double> recordStart() const { return recordStart_; }
  /// `stage` = tamanho da tela em pontos. `startAudio` liga a gravação do motor no WAV.
  bool startRecording(SkSize stage, const std::function<bool(const juce::File&)>& startAudio);
  /// Para o vídeo e o áudio e junta os dois num MP4. `done` (thread principal) recebe o arquivo ou nada.
  void stopRecording(const std::function<void()>& stopAudio, std::function<void(std::optional<juce::File>)> done);
  void setOverlays(std::vector<Overlay> overlays);

  /// Câmera preenchendo a área (fundo preto), espelhada se for a frontal, com o filtro e a cor por cima.
  static void drawCamera(SkCanvas& c, const sk_sp<SkImage>& image, bool mirrored, const CameraFilter& filter, const SkRect& area);

private:
  class Mic;
  void post(std::function<void()> work);
  void runOnMain(std::function<void()> work);
  void configure();
  void useDevice(int index, const std::string& wanted);
  void applyMicrophone(bool on);
  void refreshMicrophoneInputs(bool reattach);
  void releaseMicrophoneInputs();
  void deliver(const cam::Frame& frame);
  std::vector<Overlay> overlaysAt(double time);

  juce::PropertiesFile& settings_;
  std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>>(true);
  std::unique_ptr<cam::Capture> capture_;
  std::unique_ptr<Mic> mic_;

  // Uma thread só para abrir e fechar a câmera (demora e não pode travar a tela).
  std::thread worker_;
  std::mutex workMutex_;
  std::condition_variable workSignal_;
  std::deque<std::function<void()>> work_;
  bool stopping_ = false;

  Access access_ = Access::unknown;
  std::vector<std::string> cameraNames_;
  int cameraIndex_ = 0;
  std::vector<std::string> qualities_;
  std::string quality_;
  const CameraFilter* filter_;
  std::atomic<const CameraFilter*> activeFilter_;
  bool microphone_ = false;
  bool microphoneDenied_ = false;
  std::vector<MicInput> microphoneInputs_;
  std::string microphoneInputID_;
  bool started_ = false;

  std::atomic<double> lastFrame_{0};  // hora do último quadro (ou de quando a câmera foi aberta)

  std::mutex previewMutex_;
  sk_sp<SkImage> preview_;
  bool previewMirrored_ = true;

  std::mutex overlayMutex_;
  std::deque<std::pair<double, std::vector<Overlay>>> overlays_;

  // Gravação (recordMutex_: a thread da câmera e a principal).
  std::mutex recordMutex_;
  std::unique_ptr<cam::VideoWriter> writer_;
  std::optional<double> videoStart_;
  double lastSeconds_ = -1;
  int frames_ = 0;
  int renderWidth_ = 0, renderHeight_ = 0;
  SkSize stage_{};
  juce::File folder_;
  double audioStartHost_ = 0;
  bool recording_ = false, finishing_ = false;
  std::optional<double> recordStart_;
  std::thread finisher_;
};

}  // namespace bk
