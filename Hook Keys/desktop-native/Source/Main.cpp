// Bronze Keys 2.0 para Windows e macOS legacy: app nativo (JUCE para a janela, o áudio e o MIDI;
// Skia para desenhar), com o mesmo motor C++ do iPad/Mac. Sem WebView.

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_data_structures/juce_data_structures.h>

#include "engine/EngineHost.h"
#include "model/AppModel.h"
#include "ui/Gfx.h"
#include "platform/WindowStyle.h"
#include "ui/PlayerView.h"

#include "include/core/SkImage.h"
#include "include/core/SkPixmap.h"

#include <memory>

namespace {

juce::File resourcesDirectory() {
#if JUCE_MAC
  return juce::File::getSpecialLocation(juce::File::currentApplicationFile).getChildFile("Contents/Resources");
#else
  return juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory().getChildFile("resources");
#endif
}

/// Sessão, presets e ajustes do app nativo (separados dos dados do app antigo em WebView).
juce::File dataDirectory() {
  auto base = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
#if JUCE_MAC
  base = base.getChildFile("Application Support");
#endif
  return base.getChildFile("Bronze Keys").getChildFile("native");
}

/// O Skia daqui não tem decodificador de PNG: o JUCE abre a imagem e os pixels (BGRA
/// pré-multiplicado, o mesmo formato) viram um SkImage.
sk_sp<SkImage> loadImage(const juce::File& file, int maxWidth = 0) {
  auto picture = juce::ImageFileFormat::loadFrom(file);
  if (!picture.isValid()) return nullptr;
  if (maxWidth > 0 && picture.getWidth() > maxWidth) {
    const int height = juce::roundToInt(picture.getHeight() * (double(maxWidth) / picture.getWidth()));
    picture = picture.rescaled(maxWidth, height, juce::Graphics::highResamplingQuality);
  }
  picture = picture.convertedToFormat(juce::Image::ARGB);
  const juce::Image::BitmapData data(picture, juce::Image::BitmapData::readOnly);
  const auto info = SkImageInfo::Make(picture.getWidth(), picture.getHeight(), kBGRA_8888_SkColorType, kPremul_SkAlphaType);
  return SkImages::RasterFromPixmapCopy(SkPixmap(info, data.data, static_cast<std::size_t>(data.lineStride)));
}

class MainWindow final : public juce::DocumentWindow {
public:
  MainWindow(const juce::String& name, juce::Component* content, juce::PropertiesFile& settings)
      : DocumentWindow(name, juce::Colours::black, DocumentWindow::allButtons), settings_(settings) {
    setUsingNativeTitleBar(true);
    setContentOwned(content, false);
    setResizable(true, false);
    // Mesmo mínimo da janela do app Catalyst (1024 x 680 com a barra de título).
    setResizeLimits(1024, 652, 16384, 16384);
    // Tamanho da janela do Mac de referência, sem passar da tela.
    int width = 1680, height = 908;
    if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()) {
      width = std::min(width, display->userArea.getWidth() - 20);
      height = std::min(height, display->userArea.getHeight() - 60);
    }
    centreWithSize(std::max(1024, width), std::max(652, height));
    // A janela abre onde e do tamanho em que foi fechada.
    const auto saved = settings_.getValue("window");
    if (saved.isNotEmpty()) restoreWindowStateFromString(saved);
    fitToDisplay();
    setVisible(true);
    bk::applyDarkTitleBar(*this);
  }

  ~MainWindow() override { settings_.setValue("window", getWindowStateAsString()); }

  void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

private:
  /// O tamanho guardado pode ser de outro monitor (ou maior que a tela): a janela abre inteira nesta.
  void fitToDisplay() {
    if (isFullScreen()) return;
    const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect(getBounds());
    if (display == nullptr) return;
    auto area = display->userArea;
    if (auto* peer = getPeer())
      if (const auto frame = peer->getFrameSizeIfPresent()) area = frame->subtractedFrom(area);
    const auto fitted = getBounds().constrainedWithin(area);
    if (fitted != getBounds()) setBounds(fitted);
  }

  juce::PropertiesFile& settings_;
};

class Ticker final : public juce::Timer {
public:
  explicit Ticker(bk::AppModel& model) : model_(model) { startTimerHz(30); }
  ~Ticker() override { stopTimer(); }
  void timerCallback() override { model_.tick(); }

private:
  bk::AppModel& model_;
};

}  // namespace

class BronzeKeysApplication final : public juce::JUCEApplication {
public:
  const juce::String getApplicationName() override { return "Bronze Keys"; }
  const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
  bool moreThanOneInstanceAllowed() override { return false; }

  void initialise(const juce::String&) override {
    const auto resources = resourcesDirectory();
    const auto data = dataDirectory();
    data.createDirectory();
    bk::loadFonts(resources.getChildFile("JetBrainsMono-ExtraBold.ttf").getFullPathName().toStdString());

    juce::PropertiesFile::Options options;
    options.applicationName = "Bronze Keys";
    options.filenameSuffix = ".settings";
    settings_ = std::make_unique<juce::PropertiesFile>(data.getChildFile("ui.settings"), options);

    engine_ = std::make_unique<bk::EngineHost>(resources.getFullPathName().toStdString());
    // A placa, o buffer, a taxa e as entradas MIDI escolhidas no Settings deste computador.
    const bool audio = engine_->start(bk::devicePrefs::bufferFrames(*settings_), bk::devicePrefs::sampleRate(*settings_),
                                      bk::devicePrefs::audioOutput(*settings_));
    engine_->setMidiDevices(bk::devicePrefs::midiDevices(*settings_, engine_->availableMidiInputs()));
    engine_->setVoiceDevice(bk::devicePrefs::audioInput(*settings_), bk::devicePrefs::audioInputChannel(*settings_));
    model_ = std::make_unique<bk::AppModel>(*engine_, resources.getFullPathName().toStdString(), data.getFullPathName().toStdString());
    model_->start();

    auto* view = new bk::PlayerView(*model_, *engine_, *settings_, loadImage(resources.getChildFile("brand.png")),
                                    loadImage(resources.getChildFile("library-background.jpg"), 2560));
    view->setOrganPhoto(loadImage(resources.getChildFile("organ.jpg")));
    model_->changed = [view] {
      view->presentReadyExport();
      view->redrawAll();
    };
    model_->backupRestored = [this](const juce::var& state) { bk::appearancePrefs::restoreBackupState(*settings_, *model_, state); };
    model_->libraryChanged = [view] { view->redrawAll(); };
    model_->live = [view] { view->repaintLive(); };
    // Teclado MIDI ligado ou desligado: escolhe de novo (sem escolha salva, os aparelhos ligados agora) e reabre.
    engine_->midiDevicesChanged = [this, view] {
      engine_->setMidiDevices(bk::devicePrefs::midiDevices(*settings_, engine_->availableMidiInputs()));
      view->redrawAll();
    };
    window_ = std::make_unique<MainWindow>("Bronze Keys", view, *settings_);
    view->grabKeyboardFocus();
    ticker_ = std::make_unique<Ticker>(*model_);

    if (!audio) {
      juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Bronze Keys",
                                             juce::String::fromUTF8("N\xC3\xA3o foi poss\xC3\xAD" "vel abrir o \xC3\xA1udio: ") +
                                                 juce::String(engine_->lastError()));
    }
  }

  void shutdown() override {
    if (engine_) engine_->midiDevicesChanged = nullptr;
    ticker_.reset();
    window_.reset();
    model_.reset();
    if (engine_) engine_->stop();
    engine_.reset();
    if (settings_) settings_->saveIfNeeded();
    settings_.reset();
  }

  void systemRequestedQuit() override { quit(); }
  void anotherInstanceStarted(const juce::String&) override {
    if (window_) window_->toFront(true);
  }

private:
  std::unique_ptr<juce::PropertiesFile> settings_;
  std::unique_ptr<bk::EngineHost> engine_;
  std::unique_ptr<bk::AppModel> model_;
  std::unique_ptr<MainWindow> window_;
  std::unique_ptr<Ticker> ticker_;
};

START_JUCE_APPLICATION(BronzeKeysApplication)
