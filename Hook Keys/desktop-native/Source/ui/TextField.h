#pragma once

// TextField com o BronzeNativeFieldStyle do Mac: fundo preto 50%, borda roxa e a fonte do app. O
// fundo e a borda são do Skia; o texto é um TextEditor do JUCE posto por cima, na mesma posição.

#include "ui/SkiaView.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <string>
#include <vector>

namespace bk {

class TextField {
public:
  /// bronze: BronzeNativeFieldStyle. alert: o campo do .alert do Catalyst (cápsula clara, fonte do sistema,
  /// texto todo selecionado ao abrir). number: os números do compasso no Metrônomo (24, bronze, no meio).
  enum class Style { bronze, alert, number };
  TextField(juce::Component& parent, std::function<void()> redraw, Style style = Style::bronze);
  ~TextField();

  /// Mostra o campo com o texto e pede o teclado assim que ele ganhar posição na tela.
  /// `maxLength` > 0 limita o texto (o nome do efeito cabe em 12, como o .prefix(12) do Mac).
  /// `focus` = false: o campo aparece sem o cursor (o TextField do SwiftUI só ganha o foco no clique).
  void show(const std::string& text, const std::string& placeholder, int maxLength = 0, bool focus = true);
  void hide();
  bool visible() const { return visible_; }
  std::string text() const { return field_.getText().toStdString(); }
  /// Desenha o fundo e a borda em `box` (altura height()) e põe o TextEditor por cima.
  void draw(SkCanvas& c, const SkRect& box);
  static float height();
  /// Fonte maior que a do BronzeNativeFieldStyle (.font(.bronzeUI(18)) do nome do favorito).
  void setTextSize(float size);
  float boxHeight() const;

  std::function<void()> onReturn;
  std::function<void()> onEscape;
  std::function<void()> onChange;

  /// Aviso, menu ou modal do knob por cima da tela: o TextEditor do JUCE ficaria acima do escurecido,
  /// então os campos (menos `except`, o do próprio aviso) viram desenho do Skia até ele fechar.
  static void cover(bool covered, const TextField* except);

private:
  juce::Component& parent_;
  std::function<void()> redraw_;
  Style style_ = Style::bronze;
  /// Como o UITextField: com o texto todo selecionado o cursor some; volta ao digitar ou clicar.
  class Editor : public juce::TextEditor {
  public:
    bool keyPressed(const juce::KeyPress& key) override {
      setCaretVisible(true);
      return juce::TextEditor::keyPressed(key);
    }
    void mouseDown(const juce::MouseEvent& event) override {
      setCaretVisible(true);
      juce::TextEditor::mouseDown(event);
    }
  };
  Editor field_;
  bool visible_ = false;
  bool focusPending_ = false;
  float scale_ = 0;     // a escala da tela em que a fonte está
  float textSize_ = 0;  // 0 = o padrão do estilo
  static inline bool covered_ = false;
  static inline const TextField* except_ = nullptr;
  static inline std::vector<TextField*> all_;
};

}  // namespace bk
