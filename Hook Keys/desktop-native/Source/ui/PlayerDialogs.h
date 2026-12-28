#pragma once

// Janelas do player por cima da tela: o editor do preset (BronzeNativePresetEditor), o editor do banco
// (sheet do Mac), o MIDI Learn (BronzeMIDILearnDialog), o SOLO dos módulos, o Metrônomo e o BPM.

#include "model/AppModel.h"
#include "ui/Overlay.h"
#include "ui/SkiaView.h"
#include "ui/TextField.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>
#include <string>

namespace bk {

class PlayerDialogs {
public:
  struct Host {
    std::function<void(AlertOverlay)> openAlert;
    std::function<void(const std::string&)> openTodo;
    std::function<void()> redraw;
  };
  PlayerDialogs(AppModel& model, juce::Component& parent, Host host);

  void openPresetEditor(int index);
  void openBankEditor(int bank);
  void openLearn(const std::string& target);
  void openSoloLearn();
  void openMetronome();
  void openTempo();
  /// Sheet com um nome e Salvar (BronzeNativeModal "Nome do bloco" da playlist lateral).
  void openName(const std::string& title, const std::string& value, std::function<void(const std::string&)> save);
  /// "Salvar favorito" (segurar o Settings do módulo): o timbre com toda a configuração em Favorites.
  void openFavorite(int module);

  /// Em tela cheia (fullScreenCover): nada do player aparece.
  bool coverOpen() const;
  void renderCover(SkCanvas& c, Ui& ui, SkSize size);
  /// Sheet do Mac (banco, BPM): o player escurecido atrás e o cartão no meio.
  bool sheetOpen() const;
  void renderSheet(SkCanvas& c, Ui& ui, SkSize size);
  /// O Learn está aberto (os campos de texto de baixo ficam escondidos).
  bool learnOpen() const { return learn_.has_value(); }
  bool escape();

private:
  struct Learn {
    std::string target;
    double minimum = 0, maximum = 1;
    bool inverted = false, minimumEnd = false;
    bool inSheet = false;
  };
  void presetEditor(SkCanvas& c, Ui& ui, SkSize size);
  void soloDialog(SkCanvas& c, Ui& ui, SkSize size);
  void metronomeDialog(SkCanvas& c, Ui& ui, SkSize size);
  void favoriteDialog(SkCanvas& c, Ui& ui, SkSize size);
  /// BronzeRecordingNameDialog: depois de parar o REC, o nome (Rec - 001…) e Salvar em My Record.
  void recordingNameDialog(SkCanvas& c, Ui& ui, SkSize size);
  void saveRecordingName();
  void closeFavorite();
  void saveFavorite();
  void learnDialog(SkCanvas& c, Ui& ui, const SkRect& area);
  void bankSheet(SkCanvas& c, Ui& ui, const SkRect& sheet);
  void tempoSheet(SkCanvas& c, Ui& ui, const SkRect& sheet);
  void nameSheet(SkCanvas& c, Ui& ui, const SkRect& sheet);
  void closeName();
  /// HStack(spacing: 8) { botões cinza "Export/Import" (+ "Salvar nos Favoritos" no preset) } e a mensagem.
  float transferControls(SkCanvas& c, Ui& ui, const SkRect& row, std::optional<int> preset, std::optional<int> bank);
  /// ScrollView: a roda rola o conteúdo que passa da área (início em `content.top() - scroll_`).
  float beginScroll(Ui& ui, const SkRect& content);
  void endScroll(Ui& ui, const DialogFrame& frame, float start, float bottom);
  void closeLearn();
  void closePresetEditor();
  void closeBankEditor();
  void closeTempo();
  void closeMetronome();
  void confirmClear(const std::string& target, bool closeLearnAfter);
  std::string mappingLabel(const std::string& target, const char* empty) const;

  AppModel& model_;
  Host host_;
  TextField field_;
  TextField numerator_;
  TextField denominator_;
  std::optional<int> preset_;
  int presetColor_ = 0;
  std::string presetNameShown_;  // o nome do preset quando o editor leu a sessão (Import troca)
  int presetColorShown_ = 0;
  std::optional<int> bank_;
  bool bankAdvanced_ = false;
  std::string bankNameShown_;
  juce::var copiedBank_;
  int copiedBankSource_ = -1;
  bool tempo_ = false;
  bool tempoEdited_ = false;  // o texto do BPM mudou desde que a folha abriu
  struct NameSheet { std::string title; std::function<void(const std::string&)> save; };
  std::optional<NameSheet> name_;
  bool solo_ = false;
  bool metronome_ = false;
  std::optional<int> favorite_;
  TextField favoriteField_;
  TextField recordingField_;
  std::string recordingShown_;  // a gravação cujo nome está no campo
  std::optional<Learn> learn_;
  std::unique_ptr<juce::FileChooser> transferChooser_;
  float scroll_ = 0, overflow_ = 0;
};

}  // namespace bk
