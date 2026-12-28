#pragma once

// Bronze Drummer (BronzeDrummerEditor do Mac): cabeçalho com o preset do kit, as telas Kit, Mixer,
// Edit Map e Amp, a peça à esquerda, os efeitos do canal à direita (as páginas EQ, Compressor,
// Reverb e Delay são as do Settings do módulo) e o mixer embaixo. Também a tela do download do
// pacote adicional (BronzeDrummerPackDownloadView), aberta pela biblioteca.

#include "model/AppModel.h"
#include "ui/ModuleEditor.h"
#include "ui/Overlay.h"
#include "ui/SkiaView.h"
#include "ui/TextField.h"
#include "ui/Widgets.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace bk {

/// Foto de uma peça ou do kit (BronzeDrummerImages): guardada depois da primeira leitura.
sk_sp<SkImage> drummerImage(const AppModel& model, const std::string& name);

class DrummerScreen {
public:
  struct Host {
    std::function<void(AlertOverlay)> openAlert;
    std::function<void(std::shared_ptr<KnobFocus>)> openKnob;
    std::function<void(MenuOverlay)> openMenu;
    std::function<void()> close;
    std::function<void()> redraw;
  };

  DrummerScreen(AppModel& model, juce::Component& parent, Host host);

  void open(int module);
  void render(SkCanvas& c, Ui& ui, SkSize size);
  /// Janelas flutuantes abertas (cada uma escurece a tela inteira a 60%, a barra de título também).
  int floatingCount() const {
    return (showPieceMenu_ ? 1 : 0) + (presetListKind_ ? 1 : 0) + (saveKind_ ? 1 : 0) + (velocityMapping_ ? 1 : 0);
  }
  /// Esc fecha a janela flutuante aberta (peças, presets, Save, velocity). false = nada aberto.
  bool escape();

private:
  enum class Tab { kit, mixer, editMap, amp };
  enum class Effect { envelope, equalizer, compressor, reverb, delay };

  void header(SkCanvas& c, Ui& ui, const SkRect& r);
  void piecePanel(SkCanvas& c, Ui& ui, const SkRect& r);
  void drumPad(SkCanvas& c, Ui& ui, const SkRect& r);
  void effectsPanel(SkCanvas& c, Ui& ui, const SkRect& r);
  void presetStrip(SkCanvas& c, Ui& ui, const SkRect& r, drummer::PresetKind kind);
  void envelopeEditor(SkCanvas& c, Ui& ui, const SkRect& r);
  void ampEditor(SkCanvas& c, Ui& ui, const SkRect& r);
  void kitView(SkCanvas& c, Ui& ui, const SkRect& r);
  void editMap(SkCanvas& c, Ui& ui, const SkRect& r);
  void mixer(SkCanvas& c, Ui& ui, const SkRect& r);
  void strip(SkCanvas& c, Ui& ui, const SkRect& r, int index);
  void pedalLamp(SkCanvas& c, const SkRect& r, bool mapped);
  // janelas flutuantes
  void pieceMenu(SkCanvas& c, Ui& ui, SkSize size);
  void presetMenu(SkCanvas& c, Ui& ui, SkSize size);
  void saveDialog(SkCanvas& c, Ui& ui, SkSize size);
  void velocityMenu(SkCanvas& c, Ui& ui, SkSize size);
  SkRect floatingCard(SkCanvas& c, Ui& ui, SkSize size, float maxWidth, float height, std::function<void()> dismiss);

  // ações
  drummer::Kit kit() const;
  drummer::Channel channel(int index) const;
  void editChannel(int index, const std::function<void(drummer::Channel&)>& change);
  int pieceIndex() const;
  void select(int index);
  void setTab(Tab tab);
  void step(int direction);
  bool effectEnabled() const;
  void setEffectEnabled(bool enabled);
  void openPresets(drummer::PresetKind kind);
  void openSave(drummer::PresetKind kind);
  void closeSave();
  void confirmSave(drummer::PresetKind kind, const std::string& name);
  void storePreset(drummer::PresetKind kind, const std::string& name);
  void applyPreset(const drummer::Preset& preset);
  void openPan(int index);
  void openTuner();
  void stopCapture();

  AppModel& model_;
  Host host_;
  ModuleEditor effects_;
  TextField nameField_;
  int module_ = 0;
  Tab tab_ = Tab::mixer;
  int selected_ = 0;
  Effect effect_ = Effect::envelope;
  bool showPieceMenu_ = false;
  std::optional<drummer::PresetKind> presetListKind_, saveKind_;
  std::string kitCategory_ = "User", mapCategory_ = "User";
  std::optional<std::string> presetHeld_;
  std::optional<std::string> velocityMapping_;
  bool capturing_ = false;
  std::optional<int> envelopeDrag_;
  std::pair<double, double> envelopeStart_{0, 0};
  std::weak_ptr<KnobFocus> tuner_;
  // Batida na peça (DrumPad): acesa enquanto o botão está apertado e apagando em 0,16 s depois.
  bool padDown_ = false;
  double padReleased_ = -1;
  int padVelocity_ = 100;
  // Peças da foto do kit acesas pela última batida de cada uma.
  std::map<int, double> litAt_;
  std::uint64_t litSerial_ = 0;
  float pieceScroll_ = 0, presetScroll_ = 0;
};

/// Tela do download do pacote adicional: as fotos do kit passando ao fundo, a barra e Cancelar.
class DrummerPackView {
public:
  explicit DrummerPackView(AppModel& model) : model_(model) {}
  void open();
  void render(SkCanvas& c, Ui& ui, SkSize size, const std::function<void()>& close);

private:
  AppModel& model_;
  double start_ = 0;
  int first_ = 0;
};

}  // namespace bk
