#pragma once

// Settings do módulo (o moduleEditor do BronzeNativeRootView do Mac): nome do timbre, a barra de
// abas (Config, Envelope, EQ, Compressor, Chorus, Wah, Phaser, Amp, Vibes, Reverb, Delay,
// Arpeggiator, Pulse), a página escolhida, a fileira de baixo (Re Pedaling, ruídos, Velocity,
// Glide e Mod) e Voltar / ON-OFF / Reset.

#include "model/AppModel.h"
#include "ui/Overlay.h"
#include "ui/ParameterCard.h"
#include "ui/Prompt.h"
#include "ui/SkiaView.h"
#include "ui/Widgets.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace bk {

class LibraryScreen;

class ModuleEditor {
public:
  struct Host {
    std::function<void(AlertOverlay)> openAlert;
    std::function<void(const std::string&)> todo;
    std::function<void(std::shared_ptr<KnobFocus>)> openKnob;
    std::function<void()> close;
    std::function<void(MenuOverlay)> openMenu;
    std::function<void(PromptRequest)> openPrompt;
    std::function<std::string(int)> midiSlotName;  // "Nenhum", "Não conectado" ou o nome do teclado
    std::function<int()> outputChannels;
    LibraryScreen* vocoderLibrary = nullptr;  // aba Biblioteca do Vocoder
  };

  /// tone: Velocity / Env-Filter do filtro (botão Envelope do Cutoff). performance: as telas avançadas da
  /// fileira de baixo (performanceSection_: 1 Velocity, 2 Mod, 3 Glide Settings, 4 Amp).
  enum class Page { envelope, equalizer, compressor, chorus, wah, phaser, amp, vibes, reverb, delay, arpeggiator, pulse, tone, performance, vocoder, vocoderLibrary };

  ModuleEditor(AppModel& model, Host host);

  void open(int module);
  void render(SkCanvas& c, Ui& ui, SkSize size);
  /// Um BronzeEditDialog aberto por cima (a tela sai de baixo e sobra o fundo da janela escurecido).
  bool coverOpen() const { return showingConfig_ || intensityMode_.has_value(); }
  int module() const { return module_; }
  /// A prévia do timbre na aba Biblioteca do Vocoder escurece a janela toda.
  bool previewOpen() const;
  /// Bronze Drummer: as páginas EQ, Compressor, Reverb e Delay editam este canal do kit (sem MIDI Learn).
  /// `page` separa as páginas (trocar de página ou de canal começa a página de novo).
  void setDrummerChannel(int module, int channel, int page = 0);
  /// Só a página (sem abas nem ações), na área pedida: a tela do Drummer põe as dela em volta.
  void renderEffectPage(SkCanvas& c, Ui& ui, const SkRect& r, Page page);
  /// Slider do SwiftUI (trilho de 6, alça cápsula 38 x 24): tocar no trilho leva a alça até o ponto.
  void slider(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, double value, Color tint, std::function<void(double)> change);
  /// BronzeVelocityCurveGraph: grade, a curva e os cinco pontos que se arrastam.
  void velocityGraph(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const std::vector<int>& points, const std::vector<int>& inputs,
                     Color tint, std::optional<int> ceiling, std::function<void(int point, int input, int value)> change);

private:
  void tabBar(SkCanvas& c, Ui& ui, const SkRect& r);
  void actions(SkCanvas& c, Ui& ui, const SkRect& r);
  void envelopePage(SkCanvas& c, Ui& ui, const SkRect& r);
  void envelopeDisplay(SkCanvas& c, const SkRect& r);
  void reverbPage(SkCanvas& c, Ui& ui, const SkRect& r);
  void delayPage(SkCanvas& c, Ui& ui, const SkRect& r);
  void processorPage(SkCanvas& c, Ui& ui, const SkRect& r, int kind);
  void performanceCards(SkCanvas& c, Ui& ui, const SkRect& r);
  void modulationCard(SkCanvas& c, Ui& ui, const SkRect& r, bool advanced = true);
  void velocityRange(SkCanvas& c, Ui& ui, const SkRect& r);
  void equalizerPage(SkCanvas& c, Ui& ui, const SkRect& r);
  void equalizerPad(SkCanvas& c, Ui& ui, const SkRect& r);
  void equalizerReadout(SkCanvas& c, Ui& ui, const SkRect& r, int index, bool small);
  void arpeggiatorPage(SkCanvas& c, Ui& ui, const SkRect& r);
  void vocoderPage(SkCanvas& c, Ui& ui, const SkRect& r);  // VocoderPage.cpp
  void showVocoderLibrary();
  void configDialog(SkCanvas& c, Ui& ui, SkSize size);
  // ModuleEditorAdvanced.cpp
  void openPerformance(int section);
  void tonePage(SkCanvas& c, Ui& ui, const SkRect& r);
  void velocityEditor(SkCanvas& c, Ui& ui, const SkRect& r, bool amp);
  void glidePage(SkCanvas& c, Ui& ui, const SkRect& r);
  void modulationPage(SkCanvas& c, Ui& ui, const SkRect& r);
  void intensityDialog(SkCanvas& c, Ui& ui, SkSize size);
  void resetAdvancedPage();
  void resetGeneralPage();
  /// BronzeNativeValueKnob: painel com o nome 16, o knob e o valor 14. Devolve a altura natural.
  float valueKnob(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const ParamDef& definition, double value, float side,
                  std::function<void(double)> change, const std::string& learn = {});
  void pulsePage(SkCanvas& c, Ui& ui, const SkRect& r);

  /// BronzeParameterCard: LED + nome em cima e o encoder no meio (tocar abre o modal do knob).
  using Card = ParameterCard;
  void parameterCard(SkCanvas& c, Ui& ui, const SkRect& r, const Card& card) {
    // Sem alvo (canal do Bronze Drummer), o controle não abre o MIDI Learn.
    if (drummerChannel_) {
      auto copy = card;
      copy.learn.clear();
      bk::parameterCard(c, ui, r, copy, cardFocus_, host_.openKnob);
      return;
    }
    bk::parameterCard(c, ui, r, card, cardFocus_, host_.openKnob);
  }
  /// A parte que a página mostra/edita: a do módulo ou a do canal do Drummer.
  juce::var part(AppModel::Part which) const;
  void editPart(AppModel::Part which, const std::function<void(juce::DynamicObject&)>& change);
  std::function<void(const std::function<void(juce::DynamicObject&)>&)> partEditor(AppModel::Part which);
  std::optional<int> drummerChannel_;
  int drummerPage_ = 0;

  std::optional<bool> pageEnabled() const;
  void setPageEnabled(bool enabled);
  void resetPage();

  AppModel& model_;
  Host host_;
  int module_ = 0;
  Page page_ = Page::envelope;
  std::optional<bool> velocityDragTop_;
  std::optional<double> delayTap_;
  CardFocus cardFocus_;
  float tabScroll_ = 0;
  int selectedBand_ = 0;
  std::optional<int> heldBand_;
  SkPoint grabOffset_{};
  std::optional<double> sliderGrab_;
  std::optional<double> faderGrab_;
  bool showingConfig_ = false;
  int performanceSection_ = 1;
  int toneTab_ = 0;
  std::optional<int> intensityMode_;  // diálogo Intensidade (LFO 1, Tremolo 2, Pan 3)
};

}  // namespace bk
