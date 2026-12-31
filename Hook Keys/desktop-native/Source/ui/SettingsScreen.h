#pragma once

// Settings em tela cheia (BronzeNativeSettingsView.swift): a página principal, Dispositivos MIDI e
// Dispositivo de áudio. Desenhada por cima do player, com as mesmas medidas do Mac.

#include "engine/EngineHost.h"
#include "model/AppModel.h"
#include "ui/Overlay.h"
#include "ui/SkiaView.h"
#include "ui/Widgets.h"

#include <juce_data_structures/juce_data_structures.h>

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace bk {

/// Escolhas de áudio e MIDI deste computador (como os UserDefaults bronze.audioBuffer,
/// bronze.sampleRate e bronze.midiDevices do Mac): ficam no ui.settings, fora da sessão.
namespace devicePrefs {
std::string audioOutput(juce::PropertiesFile& settings);
int bufferFrames(juce::PropertiesFile& settings);
int sampleRate(juce::PropertiesFile& settings);
void setAudio(juce::PropertiesFile& settings, const std::string& output, int buffer, int rate);
/// Entrada de voz do Vocoder: o aparelho ("" = padrão do sistema) e o canal (-1 = todos).
std::string audioInput(juce::PropertiesFile& settings);
int audioInputChannel(juce::PropertiesFile& settings);
void setAudioInput(juce::PropertiesFile& settings, const std::string& input, int channel);
/// As 3 entradas MIDI. Sem nada salvo: as três primeiras conectadas, como no Mac.
std::array<std::string, 3> midiDevices(juce::PropertiesFile& settings, const juce::Array<juce::MidiDeviceInfo>& available);
void setMidiDevices(juce::PropertiesFile& settings, const std::array<std::string, 3>& devices);
}  // namespace devicePrefs

/// Background, Background Módulos, Fader e View do Config (UserDefaults bronze.appearance.* do Mac).
namespace appearancePrefs {
/// Lê o que está salvo para o modelo (na abertura do app).
void load(juce::PropertiesFile& settings, AppModel& model);
void save(juce::PropertiesFile& settings, const AppModel& model);
/// O que vai no backup e fica neste computador (View da biblioteca, CAM), e a volta disso depois do Importar backup.
juce::var backupState(juce::PropertiesFile& settings);
void restoreBackupState(juce::PropertiesFile& settings, AppModel& model, const juce::var& state);
}  // namespace appearancePrefs

class SettingsScreen {
public:
  struct Host {
    std::function<void(MenuOverlay)> openMenu;
    std::function<void(AlertOverlay)> openAlert;
    std::function<void(const std::string&)> todo;
    std::function<void()> close;
    std::function<void()> unlock;  // Desbloquear biblioteca (e-mail e CPF)
    std::function<void()> redraw;
    /// "Outra cor": abre o seletor de cor livre junto da área (cor atual; chamada a cada mudança).
    std::function<void(const SkRect&, std::uint32_t, std::function<void(std::uint32_t)>)> pickColor;
  };

  SettingsScreen(AppModel& model, EngineHost& engine, juce::PropertiesFile& settings, Host host);

  void open();
  void render(SkCanvas& c, Ui& ui, SkSize size);
  /// Um BronzeEditDialog aberto por cima (a tela sai de baixo e sobra o fundo da janela escurecido).
  bool coverOpen() const { return modal_ == Modal::rec; }
  /// Altura (pontos) de que a página aberta precisa: no celular ela decide o quanto a tela pode crescer.
  float neededHeight() const;
  /// Voltar: fecha a janela de cor/View; das páginas de MIDI e áudio volta para a principal; da principal fecha.
  void back();

private:
  void mainPage(SkCanvas& c, Ui& ui, const SkRect& r);
  void midiPage(SkCanvas& c, Ui& ui, const SkRect& r);
  void audioPage(SkCanvas& c, Ui& ui, const SkRect& r);
  float contentHeight(float width) const;
  /// BronzeColorChoiceDialog e BronzeModuleViewDialog (BronzeNativeModal em tela cheia).
  enum class Modal { none, background, modules, fader, view, rec };
  /// Config Rec (BronzeEditDialog "Config Rec", 520): as fontes que entram no WAV do REC.
  void recConfig(SkCanvas& c, Ui& ui, SkSize size);
  void modal(SkCanvas& c, Ui& ui, SkSize size);
  void colorChoices(SkCanvas& c, Ui& ui, const SkRect& r);
  void moduleView(SkCanvas& c, Ui& ui, const SkRect& r);
  std::uint32_t modalColor() const;
  void setModalColor(std::uint32_t color);

  void navigationCard(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const std::string& title, const std::string& detail,
                      std::function<void()> action, bool enabled = true);
  void toggleCard(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const std::string& name, const std::string& detail, bool value,
                  std::function<void()> toggle);
  /// BronzeStableMenu: botão com o nome escolhido que abre a lista.
  void stableMenu(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const std::string& title, std::vector<std::string> choices,
                  int selected, std::function<void(int)> select, bool enabled = true);
  /// audioField: título em bronze e o conteúdo embaixo, num cartão. Devolve a área do conteúdo.
  SkRect fieldFrame(SkCanvas& c, const SkRect& r, const std::string& title);
  float fieldHeight(bool caption) const;

  void refreshAudio();
  void refreshMidi();
  void changeAudio(const std::string& output, int buffer, int rate);
  void changeInput(const std::string& input, int channel);
  void selectMidi(int slot, const std::string& identifier);

  AppModel& model_;
  EngineHost& engine_;
  juce::PropertiesFile& settings_;
  std::unique_ptr<juce::FileChooser> chooser_;
  Host host_;
  int page_ = 0;
  Modal modal_ = Modal::none;
  std::vector<AudioDriver> drivers_;
  std::vector<AudioOutput> outputs_;
  std::vector<AudioInput> inputs_;
  juce::Array<juce::MidiDeviceInfo> midiInputs_;
  std::array<std::string, 3> midiSelection_;
  std::string audioError_;
};

}  // namespace bk
