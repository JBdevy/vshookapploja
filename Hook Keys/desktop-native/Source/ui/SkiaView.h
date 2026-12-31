#pragma once

// Componente JUCE que desenha tudo em Skia (CPU) e entrega os cliques às áreas registradas
// durante o desenho. Como no app do Mac (Catalyst): clique esquerdo = toque, clique direito =
// "segurar" (bronzeTapHold), arrastar = DragGesture.

#include <juce_gui_basics/juce_gui_basics.h>

#include "ui/Gfx.h"

#include "include/core/SkBitmap.h"
#include "include/core/SkRegion.h"

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace bk {

#if JUCE_ANDROID
class SkiaGL;
#endif

enum class DragPhase { began, changed, ended };

struct DragInfo {
  SkPoint location;     // ponto atual (pontos do Swift, coordenadas da janela)
  SkPoint start;        // onde o arraste começou
  SkPoint translation;  // location - start
  DragPhase phase;
  SkRect rect;          // área do controle
  int source = 0;       // qual dedo (na tela de toque vários controles são arrastados juntos); o mouse é o 0
};

struct Gesture {
  std::function<void()> tap;
  std::function<void()> hold;
  std::function<void(const DragInfo&)> drag;
  float minimumDistance = 0;  // DragGesture(minimumDistance:)
  std::function<void(float)> wheel;  // rolagem (dy em pontos)
  /// Segurar parado com o botão esquerdo (0,6 s, como o BronzeEncoder e o LongPressGesture do Mac) chama o `hold`;
  /// o clique direito não faz nada nesses controles (no Catalyst também não).
  bool holdStill = false;
  /// Com holdStill: o clique direito também chama o `hold` (bronzeTapHold do Mac: segurar ou clique direito).
  bool rightClick = false;
};

class Ui;

struct Animation {
  SkRect rect;
  int every = 1;      // redesenha a cada N quadros (60 Hz / N)
  float outset = 4;   // margem em pontos em volta da área
  /// Se existir, o quadro da animação chama só isto (sem refazer a tela): tem de cobrir a área
  /// inteira e nada pode estar desenhado por cima dela.
  std::function<void(SkCanvas&, const Ui&)> redraw;
};

struct Region {
  std::string id;
  SkRect rect;
  Gesture gesture;
};

class Ui {
public:
  void add(const std::string& id, const SkRect& rect, Gesture gesture);
  void tap(const std::string& id, const SkRect& rect, std::function<void()> tap, std::function<void()> hold = {});
  void drag(const std::string& id, const SkRect& rect, std::function<void(const DragInfo&)> drag, float minimumDistance = 0);
  /// Área que só bloqueia os cliques do que está embaixo (fundo de um modal).
  void block(const SkRect& rect, std::function<void()> tap = {});
  bool pressed(const std::string& id) const { return pressedIds.count(id) > 0; }
  /// Pede outro quadro para esta área (animações: medidores, neon, contorno arco-íris).
  void animate(const SkRect& rect, int every = 1, float outset = 4, std::function<void(SkCanvas&, const Ui&)> redraw = {}) {
    animated.push_back({rect, every, outset, std::move(redraw)});
  }
  /// Algo vai ser desenhado por cima (modal, menu, aviso): as animações já pedidas voltam a
  /// refazer a tela no lugar de se redesenhar sozinhas, senão apareceriam por cima dele.
  void dropFastRedraws() {
    for (auto& animation : animated) animation.redraw = nullptr;
  }
  /// Área que muda sozinha (medidor, nota MIDI): é redesenhada quando o modelo avisa. Com `changed`, só
  /// quando ele diz que mudou o que ela mostra (os manuais do Organ: só quando chega nota MIDI).
  void markLive(const SkRect& rect, std::function<bool()> changed = {}) { live.push_back({rect, std::move(changed)}); }
  double time() const { return now; }

  std::vector<Region> regions;
  std::vector<Animation> animated;
  struct LiveArea { SkRect rect; std::function<bool()> changed; };
  std::vector<LiveArea> live;
  std::set<std::string> pressedIds;  // um por dedo
  /// Onde foi o último clique (pontos): menus de contexto abrem ali.
  SkPoint pointer{};
  double now = 0;
  /// Altura (pontos) da parte da janela acima desta área: a barra de título.
  float windowTop = 0;
  /// Pixels da tela que este desenho está refazendo (o resto da memória fica como estava).
  SkRegion paintRegion;
};

class SkiaView : public juce::Component, private juce::Timer {
public:
  SkiaView();
  ~SkiaView() override;

  /// Pontos do Swift → pixels lógicos do componente. O Catalyst desenha o app do iPad a 77%; no Android o
  /// valor é escolhido na abertura, pelo tamanho da tela.
#if JUCE_ANDROID
  static inline float kUiScale = 1.0f;
  /// A escala do player, com a tela do Mac inteira; `zoom()` amplia algumas telas em cima dela.
  static inline float kBaseScale = 1.0f;
#else
  static constexpr float kUiScale = 0.77f;
#endif
  SkSize logicalSize() const { return {getWidth() / kUiScale, getHeight() / kUiScale}; }
  void requestRedraw() { redrawAll(); }
  /// Redesenha a janela toda (o modelo mudou).
  void redrawAll();
  /// Redesenha só as áreas marcadas com markLive (medidores, teclado, acordes).
  void repaintLive();

protected:
#if JUCE_ANDROID
  /// Quanto a tela aberta agora fica maior que o player, para os botões caberem no dedo.
  virtual float zoom() const { return 1.0f; }
#endif
  /// Toca o Voltar/Fechar da tela que está por cima (botão voltar do Android).
  void tapBackButton();
  virtual void render(SkCanvas& canvas, Ui& ui, SkSize size) = 0;
  /// Teclado do computador (atalhos); devolve true se usou a tecla.
  virtual bool keyDown(const juce::KeyPress&) { return false; }

private:
  void paint(juce::Graphics& g) override;
  void mouseDown(const juce::MouseEvent& event) override;
  void mouseDrag(const juce::MouseEvent& event) override;
  void mouseUp(const juce::MouseEvent& event) override;
  void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;
  bool keyPressed(const juce::KeyPress& key) override;
  void timerCallback() override;

  SkPoint toLogical(juce::Point<float> p) const { return {p.x / kUiScale, p.y / kUiScale}; }
  const Region* hit(SkPoint point) const;
  juce::Rectangle<int> componentArea(const SkRect& rect, float outset) const;
  void repaintLogical(const SkRect& rect, float outset = 4);
  void present(juce::Graphics& g, const std::vector<juce::Rectangle<int>>& rects, float pixelScale);
#if JUCE_ANDROID
  /// Grava o que mudou e manda para a placa de vídeo (uma vez por quadro da tela).
  void recordFrame();
  void resized() override { redrawAll(); }
  std::unique_ptr<SkiaGL> gl_;
#endif

  SkBitmap backing_;
  float backingScale_ = 0;
  std::vector<juce::Rectangle<int>> pending_;
  std::vector<std::pair<juce::Rectangle<int>, std::size_t>> fastPending_;  // área + índice em ui_.animated
  bool fullPending_ = true;
  Ui ui_;
  /// Um dedo (ou o mouse) apertado.
  struct Touch {
    Region region;
    bool dragging = false;
    bool held = false;    // o segurar parado já disparou
    bool inside = true;
    SkPoint down{}, last{};
    double downTime = 0;  // ms (Time::getMillisecondCounterHiRes)
  };
  std::map<int, Touch> touches_;
  void updatePressed();
  unsigned frame_ = 0;
};

} // namespace bk
