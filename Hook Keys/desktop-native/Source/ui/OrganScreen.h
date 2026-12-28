#pragma once

// Organ · Bronze B3 (BronzeNativeModal + BronzeNativeOrganEditor do Mac): o Rotary (Gabinet, rotor,
// Brake/Slow/Fast e os quatro knobs), os drawbars do Upper e do Lower, o Map Keyboard, a foto do
// órgão e os dois manuais de cinco oitavas num móvel de madeira.

#include "model/AppModel.h"
#include "ui/Overlay.h"
#include "ui/ParameterCard.h"
#include "ui/SkiaView.h"
#include "ui/Widgets.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>

namespace bk {

class OrganScreen {
public:
  struct Host {
    std::function<void()> close;
    std::function<void(std::shared_ptr<KnobFocus>)> openKnob;
    std::function<void(MenuOverlay)> openMenu;
    /// midiSlotName do Mac: o teclado escolhido para a entrada MIDI 1-3 no Settings.
    std::function<std::string(int)> midiSlotName;
  };

  OrganScreen(AppModel& model, Host host);

  void open();
  void setPhoto(sk_sp<SkImage> image) { photo_ = std::move(image); }
  void render(SkCanvas& c, Ui& ui, SkSize size);
  /// Um BronzeEditDialog aberto por cima (a tela sai de baixo e sobra o fundo da janela escurecido).
  bool coverOpen() const { return mappingKeyboard_; }
  /// Escape: fecha o Map Keyboard; devolve false quando ele não está aberto.
  bool escape();
  /// Solta as notas tocadas com o mouse nos manuais.
  void releaseNotes();

private:
  void editor(SkCanvas& c, Ui& ui, const SkRect& r);
  void lesliePanel(SkCanvas& c, Ui& ui, const SkRect& r);
  void rotor(SkCanvas& c, Ui& ui, const SkRect& r, Color tint);
  void rotaryKnob(SkCanvas& c, Ui& ui, const SkRect& r, int which);
  void drawbarConsole(SkCanvas& c, Ui& ui, const SkRect& r);
  void drawbar(SkCanvas& c, Ui& ui, const SkRect& r, int index, int position);
  void manuals(SkCanvas& c, Ui& ui, const SkRect& r);
  void manual(SkCanvas& c, Ui& ui, const SkRect& r, bool lower);
  void mapKeyboard(SkCanvas& c, Ui& ui, SkSize size);

  /// BronzeRotorClock: a velocidade do rotor acompanha o alvo com a aceleração do Organ.
  struct RotorClock {
    std::optional<double> last;
    double speed = 0, horn = 0, drum = 0;
    void advance(double now, double target, double ramp);
  };

  AppModel& model_;
  Host host_;
  sk_sp<SkImage> photo_;
  CardFocus focus_;
  RotorClock clock_;
  bool editingLower_ = false;
  bool mappingKeyboard_ = false;
  std::array<std::optional<int>, 2> mouseNotes_;  // nota do mouse no Upper e no Lower
  std::set<int> drawnMidiNotes_;  // notas MIDI acesas no último desenho do Upper
};

}  // namespace bk
