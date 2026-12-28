#pragma once

// Desbloquear biblioteca (BronzeLibraryUnlockView do Mac): tela própria toda preta com e-mail e CPF;
// depois de validar, os termos com o limite de desbloqueios no lugar do formulário até "Aceitar os termos".
// Os dois campos são TextEditor do JUCE por cima do desenho do Skia.

#include "model/AppModel.h"
#include "ui/SkiaView.h"
#include "ui/Widgets.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>
#include <string>

namespace bk {

class UnlockScreen {
public:
  /// `parent` recebe os campos de texto; `close` fecha a tela; `redraw` redesenha tudo.
  UnlockScreen(AppModel& model, juce::Component& parent, std::function<void()> close, std::function<void()> redraw);

  void open();
  void render(SkCanvas& c, Ui& ui, SkSize size);
  /// Esconde os campos (a tela saiu da frente).
  void hide();

private:
  void activate();
  void placeField(juce::TextEditor& field, const SkRect& logical);
  juce::Font fieldFont() const;

  AppModel& model_;
  juce::Component& parent_;
  std::function<void()> close_;
  std::function<void()> redraw_;
  juce::TextEditor email_, cpf_;
  bool submitting_ = false;
  std::string message_;
  std::optional<int> termsLimit_;
};

}  // namespace bk
