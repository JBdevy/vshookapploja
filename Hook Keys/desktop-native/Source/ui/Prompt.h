#pragma once

// Diálogo com um campo de texto (BronzeEditDialog + TextField do app do Mac): título, legenda,
// o campo, uma explicação embaixo e Voltar / OK. O campo é um TextEditor do JUCE por cima do Skia.

#include "ui/Overlay.h"
#include "ui/SkiaView.h"
#include "ui/TextField.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <string>

namespace bk {

struct PromptRequest {
  std::string title;        // "Polifonia"
  std::string label;        // texto acima do campo
  std::string placeholder;  // texto do campo vazio
  std::string text;         // valor inicial
  std::string note;         // explicação embaixo do campo
  float height = 270;
  std::function<bool(const std::string&)> valid;   // OK só fica ativo quando der true
  std::function<void(const std::string&)> accept;  // OK
};

class PromptDialog {
public:
  PromptDialog(juce::Component& parent, std::function<void()> redraw);

  void open(PromptRequest request);
  void close();
  bool isOpen() const { return open_; }
  void render(SkCanvas& c, Ui& ui, SkSize size);

private:
  bool valid() const;
  void submit();

  std::function<void()> redraw_;
  TextField field_;
  PromptRequest request_;
  bool open_ = false;
};

}  // namespace bk
