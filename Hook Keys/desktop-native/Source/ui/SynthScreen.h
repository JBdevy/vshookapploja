#pragma once

// Bronze Synth (BronzeNativeModal + BronzeNativeSynthEditor do Mac): os presets do Synth, as abas OSC 1-3,
// Filter, Amplifier Env, Filter Env, Modulation e Output, ON/OFF do OSC, Reset Preset e o teclado de
// cinco oitavas. Segurar um preset abre o editor de nome e cor (BronzeNativeSynthPresetEditor).

#include "model/AppModel.h"
#include "ui/Overlay.h"
#include "ui/ParameterCard.h"
#include "ui/SkiaView.h"
#include "ui/TextField.h"
#include "ui/Widgets.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace bk {

class SynthScreen {
public:
  struct Host {
    std::function<void()> close;
    std::function<void(AlertOverlay)> openAlert;
    std::function<void(std::shared_ptr<KnobFocus>)> openKnob;
    /// O teclado da tela entre as notas dadas (o do Synth vai de C1 a C6).
    std::function<void(SkCanvas&, Ui&, const SkRect&, int first, int last)> keyboard;
  };

  SynthScreen(AppModel& model, juce::Component& parent, std::function<void()> redraw, Host host);

  void open();
  void render(SkCanvas& c, Ui& ui, SkSize size);
  /// Um BronzeEditDialog aberto por cima (a tela sai de baixo e sobra o fundo da janela escurecido).
  bool coverOpen() const { return editing_.has_value(); }
  /// Escape: fecha o editor do preset; devolve false quando ele não está aberto.
  bool escape();

private:
  void editor(SkCanvas& c, Ui& ui, const SkRect& r);
  void section(SkCanvas& c, Ui& ui, const SkRect& r, int index, bool oscillator);
  void parameterGrid(SkCanvas& c, Ui& ui, const SkRect& r, int sectionIndex);
  void parameter(SkCanvas& c, Ui& ui, const SkRect& r, int control);
  void envelopeControl(SkCanvas& c, Ui& ui, const SkRect& r, int parameter);
  void envelopeGraph(SkCanvas& c, const SkRect& r, int first);
  void setControl(int control, double value);
  void presetEditor(SkCanvas& c, Ui& ui, SkSize size);
  void openPresetEditor(int index);
  void closePresetEditor();

  AppModel& model_;
  std::function<void()> redraw_;
  Host host_;
  TextField field_;
  CardFocus focus_;
  int oscillator_ = 0;
  std::optional<int> editing_;  // preset no editor de nome e cor
  int editingColor_ = 0;
};

}  // namespace bk
