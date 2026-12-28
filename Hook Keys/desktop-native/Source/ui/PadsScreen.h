#pragma once

// Página "Pads - Efects" do player (performancePads do BronzeNativeRootView.swift): os pads contínuos
// (Pads 1/Pads 2, Filter e as 12 notas), os 8 bancos de efeitos com a canetinha e os 12 efeitos com o
// volume em LEDs. Por cima dela: a tela "Filter · Pads" e o editor do efeito (BronzeNativeFXEditor).

#include "model/AppModel.h"
#include "ui/Overlay.h"
#include "ui/SkiaView.h"
#include "ui/TextField.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace bk {

class PadsScreen {
public:
  struct Host {
    std::function<void(AlertOverlay)> openAlert;
    std::function<void(const std::string&)> openTodo;
    /// "Nome do banco": alerta com o campo de texto.
    std::function<void(int bank)> renameBank;
    std::function<void()> redraw;
    /// MIDI Learn ("note:1:<banco>:<pad>" ou "note:2:<banco>:<efeito>").
    std::function<void(const std::string&)> openLearn;
    /// Modal do knob (os dois knobs do filtro na lateral).
    std::function<void(std::shared_ptr<KnobFocus>)> openKnob;
  };
  PadsScreen(AppModel& model, juce::Component& parent, Host host);

  /// A página dentro do player (área abaixo do cabeçalho do mixer).
  void render(SkCanvas& c, Ui& ui, const SkRect& area);
  /// Filter · Pads ou o editor do efeito abertos (tela cheia, por cima do player).
  bool modalOpen() const { return showFilter_ || editing_.has_value(); }
  /// O editor do efeito (BronzeEditDialog); o Filter é um BronzeNativeModal no grafite.
  bool editorOpen() const { return editing_.has_value(); }
  void renderModal(SkCanvas& c, Ui& ui, SkSize size);
  /// Esc: fecha o que estiver aberto por cima da página.
  bool escape();
  /// A página saiu da tela: solta os efeitos tocados e sai da edição.
  void hidden();
  /// Lateral de Pads + FX (segurar o Keyboard): abas Pad 1/Pad 2, os 12 pads em 6x2, os dois knobs do
  /// filtro, a barra ◀ banco ▶ com a canetinha e os 12 efeitos em 4x3.
  void renderSidebar(SkCanvas& c, Ui& ui, const SkRect& r);
  void sidebarHidden();

private:
  void padsSection(SkCanvas& c, Ui& ui, const SkRect& r);
  void padFilterButton(SkCanvas& c, Ui& ui, const SkRect& r);
  void padKey(SkCanvas& c, Ui& ui, int index, const SkRect& r, Color tint, float noteSize, float relativeSize, float radius,
              const std::string& prefix);
  void effectsSection(SkCanvas& c, Ui& ui, const SkRect& r);
  void effectPad(SkCanvas& c, Ui& ui, int index, const SkRect& r, float fontSize, bool editing, const std::string& prefix);
  void sidebarFilter(SkCanvas& c, Ui& ui, bool low, const SkRect& r);
  void sidebarBankBar(SkCanvas& c, Ui& ui, const SkRect& r);
  void effectVolume(SkCanvas& c, Ui& ui, int index, const SkRect& r);
  void filterDialog(SkCanvas& c, Ui& ui, SkSize size);
  void fxEditor(SkCanvas& c, Ui& ui, SkSize size);
  void openEditor(int index);
  void closeEditor();
  void chooseEffect();
  void toggleEditMode();

  AppModel& model_;
  Host host_;
  TextField field_;
  bool editMode_ = false;
  bool sidebarEdit_ = false;  // canetinha da lateral (a da página é outra)
  bool sidebarShown_ = false;
  bool showFilter_ = false;
  std::shared_ptr<KnobFocus> lowFocus_, highFocus_;
  // Brilho do pad tocando: respira a partir de quando acendeu.
  std::optional<int> glowPad_;
  double glowStart_ = 0;
  // Volume em LEDs: o valor de onde o arraste começou.
  std::optional<double> ledStart_;
  // Efeitos acesos no último desenho (a grade é refeita quando muda).
  std::array<bool, 12> drawnActive_{};
  // Editor do efeito (BronzeNativeFXEditor)
  std::optional<int> editing_;
  int editBank_ = 0;
  int editColor_ = 0;
  std::string editTrigger_ = "toggle", editRelease_ = "infinite";
  bool showMode_ = false;
  float editScroll_ = 0;  // ScrollView do editor: o conteúdo que passa da área rola
  float editOverflow_ = 0;
  std::string editKey_;  // arquivo do efeito quando o editor abriu (importar troca o nome)
  std::unique_ptr<juce::FileChooser> chooser_;
};

}  // namespace bk
