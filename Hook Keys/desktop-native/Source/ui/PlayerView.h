#pragma once

// Tela do player do Bronze Keys (BronzeNativePlayerView.swift no Mac): transporte, cabeçalho do
// mixer, os 10 módulos, os presets e o teclado neon. As medidas são as do app Catalyst.

#include "model/AppModel.h"
#include "ui/CameraScreen.h"
#include "ui/DrummerScreen.h"
#include "ui/LibraryScreen.h"
#include "ui/PlaylistScreen.h"
#include "ui/ModuleEditor.h"
#include "ui/OrganScreen.h"
#include "ui/PadsScreen.h"
#include "ui/PlayerDialogs.h"
#include "ui/Overlay.h"
#include "ui/Prompt.h"
#include "ui/SynthScreen.h"
#include "ui/SettingsScreen.h"
#include "ui/UnlockScreen.h"
#include "ui/SkiaView.h"
#include "ui/Widgets.h"

#include <juce_data_structures/juce_data_structures.h>

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace bk {

class PlayerView : public SkiaView {
public:
  /// O ZIP do Exportar backup/preset/banco ficou pronto: abre o painel Salvar (o fileExporter do Mac).
  void presentReadyExport();
  PlayerView(AppModel& model, EngineHost& engine, juce::PropertiesFile& settings, sk_sp<SkImage> brand,
             sk_sp<SkImage> libraryBackground);
  ~PlayerView() override;
  /// Botão voltar do Android: fecha o menu, o aviso ou a tela que está por cima.
  void goBack();
  void setOrganPhoto(sk_sp<SkImage> image) { organScreen_.setPhoto(std::move(image)); }

protected:
  void render(SkCanvas& c, Ui& ui, SkSize size) override;
#if JUCE_ANDROID
  float zoom() const override;
#endif
  bool keyDown(const juce::KeyPress& key) override;

private:
  std::unique_ptr<juce::FileChooser> exportChooser_;
  // Topo
  void transport(SkCanvas& c, Ui& ui, const SkRect& area, float width);
  void transportMedia(SkCanvas& c, Ui& ui, const SkRect& r);
  void transportUsage(SkCanvas& c, const SkRect& r, const char* title, std::optional<int> percent);
  void mixerHeader(SkCanvas& c, Ui& ui, const SkRect& area, float width);
  void mixerBus(SkCanvas& c, Ui& ui, int bus, const SkRect& r, float dialSide);
  /// Botões da barra de cima maiores no celular (1 no computador).
  float headerScale_ = 1;
  void timeSignature(SkCanvas& c, Ui& ui, const SkRect& r);
  void tempoControls(SkCanvas& c, Ui& ui, const SkRect& r);

  // Módulos
  void moduleColumn(SkCanvas& c, Ui& ui, int index, const SkRect& slot);
  void modulePairs(SkCanvas& c, Ui& ui, int index, const SkRect& r, const Performance& config);

  // Presets e teclado
  void presetPanel(SkCanvas& c, Ui& ui, const SkRect& r);
  void presetGrid(SkCanvas& c, Ui& ui, const SkRect& r);
  void preset(SkCanvas& c, Ui& ui, int index, const SkRect& r);
  void performanceKeyboard(SkCanvas& c, Ui& ui, const SkRect& r);
  void expressionWheel(SkCanvas& c, Ui& ui, const SkRect& r, bool pitch);
  /// synthOnly: o teclado de dentro da tela do Synth, que toca só o Synth.
  void keyboard(SkCanvas& c, Ui& ui, const SkRect& r, int first, int last, bool synthOnly = false);
  void releaseFingerNote(int source);
  void releaseFingerNotes();
  using KeyList = std::vector<std::pair<int, SkRect>>;
  /// Neon + teclas (cobre todo o retângulo do teclado); o quadro da animação chama só isto.
  void drawKeyboardLayer(SkCanvas& c, double time, const SkRect& r, const KeyList& whites, const KeyList& blacks, int first, int last);
  /// O mesmo, escrevendo os pixels direto na memória da tela (quadro do neon, ~10x mais leve).
  bool fastKeyboardFrame(SkCanvas& c, double time, const SkRect& r, const KeyList& whites, const KeyList& blacks, int first, int last);
  void ensureKeysImage(const SkMatrix& matrix, const SkRect& r, const KeyList& whites, const KeyList& blacks, int first, int last);
  /// Modo Lite: o teclado antigo (brancas escuras, pretas claras, verde na tocada), sem neon nem sombras.
  void drawClassicKeys(SkCanvas& k, const KeyList& whites, const KeyList& blacks, const std::set<int>& held, int first, int last);
  void drawKeys(SkCanvas& k, const SkRect& r, const std::vector<std::pair<int, SkRect>>& whites,
                const std::vector<std::pair<int, SkRect>>& blacks, const std::set<int>& held, int first, int last);

  void selectSlot(int index);
  void requestPresetPaste(int index);
  void cancelPresetCopy();
  void paste();
  void setKeyboardShown(bool shown);
  void togglePadsPage();
  void togglePadsSidebar();
  void requestMetronome();
  void setChordsShown(bool shown);
  void openTodo(const std::string& what);

  AppModel& model_;
  juce::PropertiesFile& settings_;
  sk_sp<SkImage> brand_;

  bool showingPads_ = false;
  bool showingKeyboard_ = false;
  bool showChords_ = false;
  std::set<int> transposePages_;
  std::set<int> bendPages_;

  // Copiar e colar presets
  juce::var copiedPreset_;
  std::optional<int> copiedFrom_;
  std::optional<int> selectedSlot_;
  std::optional<int> pasteTarget_;
  bool choosingPasteTarget_ = false;

  // Teclado da tela
  /// Nota embaixo de cada dedo (o mouse é o 0).
  struct FingerNote { int note; bool synth; };  // synth: saiu do teclado da tela do Synth
  std::map<int, FingerNote> fingerNotes_;
  bool fingerOn(int note) const {
    return std::any_of(fingerNotes_.begin(), fingerNotes_.end(), [note](const auto& finger) { return finger.second.note == note; });
  }
  sk_sp<SkImage> keyboardKeys_;
  SkIRect keyboardKeysRect_{};
  std::set<int> keyboardKeysHeld_;
  float keyboardKeysScale_ = 0;
  int keyboardKeysRange_ = 0;  // primeira * 1000 + última nota das teclas prontas
  SkBitmap keyboardBackground_;  // o painel por baixo do teclado (cantos arredondados)
  SkIRect keyboardBackgroundRect_{};
  SkBitmap neonStrip_;      // uma linha do degradê, duas voltas: o quadro copia a partir do deslocamento
  SkBitmap neonCoverage_;   // quanto de cada pixel é do retângulo arredondado
  std::vector<int> neonFullLeft_, neonFullRight_;  // por linha, o trecho todo dentro
  SkIRect neonRect_{};

  SettingsScreen settingsScreen_;
  bool showingSettings_ = false;
  LibraryScreen libraryScreen_;
  bool showingLibrary_ = false;
  UnlockScreen unlockScreen_;
  bool showingUnlock_ = false;
  PlaylistScreen playlistScreen_;
  bool showingPlaylist_ = false;
  // Lateral ao lado do player (30% da largura): a Playlist (toque na logo) ou os Pads + FX
  // (segurar o Keyboard). Com ela aberta o transporte, o mixer, os módulos e o teclado se apertam.
  enum class Sidebar { none, playlist, pads };
  Sidebar sidebar_ = Sidebar::none;
  PlaylistSidebar playlistSidebar_;
  void setSidebar(Sidebar sidebar);
  bool compressed() const { return sidebar_ != Sidebar::none; }
  std::string transportShown_;  // tempo e barra da música já desenhados (redesenho parcial)
  unsigned int titleBarColor_ = 0;
  void updateTitleBar(unsigned int rgb);
  std::string titleBarPicture_;  // o desenho atrás da barra de título já enviado ("" = nenhum)
  // No Mac o fundo de cada tela passa por baixo da barra de título (.ignoresSafeArea): a cor dela, ou o
  // desenho quando não é uma cor só (o grafite da Playlist e a foto da Biblioteca).
  enum class TitlePicture { none, playlist, library };
  /// `dim`: preto por cima de tudo (as camadas escuras que no Mac cobrem a janela inteira).
  /// `sheet`: o escuro das folhas do player (o UIKit escurece a janela inteira, como nos alertas).
  struct TitleBackdrop { unsigned int color; TitlePicture picture; float dim = 0; bool sheet = false; };
  TitleBackdrop titleBackdrop() const;
  void updateTitleBarPicture(const TitleBackdrop& backdrop, bool dimmed, const Ui& ui, SkSize size);
  std::optional<double> seekDrag_;
  void openUnlock();
  void pickColor(const SkRect& r, std::uint32_t current, std::function<void(std::uint32_t)> changed);
  LibraryScreen vocoderLibrary_;  // aba Biblioteca do Vocoder, dentro do Settings do módulo
  ModuleEditor moduleEditor_;
  bool showingModuleEditor_ = false;
  DrummerScreen drummerScreen_;
  bool showingDrummer_ = false;
  CameraScreen cameraScreen_;
  bool showingCamera_ = false;
  PromptDialog prompt_;
  SynthScreen synthScreen_;
  bool showingSynth_ = false;
  OrganScreen organScreen_;
  bool showingOrgan_ = false;
  PadsScreen padsScreen_;
  PlayerDialogs dialogs_;
  /// "Nome do banco" do editor de efeitos: alerta com campo de texto.
  void renameFXBank(int bank);
  /// midiSlotName do Mac: o teclado escolhido para a entrada MIDI 1-3 no Settings.
  std::string midiSlotName(int slot) const;
  /// Modal do knob (BronzeKnobFocusCard) aberto por cima da tela atual.
  std::shared_ptr<KnobFocus> focus_;
  void openKnob(std::shared_ptr<KnobFocus> focus);
  void overlays(SkCanvas& c, Ui& ui, SkSize size);

  std::optional<MenuOverlay> menu_;
  std::optional<AlertOverlay> alert_;
  /// Campo do alerta com texto (.alert com TextField do Mac).
  TextField alertField_{*this, [this] { redrawAll(); }, TextField::Style::alert};
  void closeAlert();
};

}  // namespace bk
