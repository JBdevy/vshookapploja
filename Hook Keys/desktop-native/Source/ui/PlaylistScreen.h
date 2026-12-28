#pragma once

// Playlist em tela cheia (BronzeNativePlaylistLibrary do Mac): a coluna dos sets (All, My Record, Loops e
// as playlists do usuário), as músicas em 4 colunas com o Play de cada uma, a barra Voltar / Delete All /
// Add música / Create playlist e o editor (nome e músicas da playlist).

#include "model/AppModel.h"
#include "ui/Overlay.h"
#include "ui/SkiaView.h"
#include "ui/TextField.h"
#include "ui/Widgets.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>

namespace bk {

class PlaylistScreen {
public:
  struct Host {
    std::function<void(AlertOverlay)> openAlert;
    std::function<void(MenuOverlay)> openMenu;
    std::function<void()> close;
    std::function<void()> redraw;
  };

  PlaylistScreen(AppModel& model, juce::Component& parent, Host host);

  void open();
  void render(SkCanvas& c, Ui& ui, SkSize size);
  /// Esc: fecha o editor ou a tela.
  void back();
  /// O fundo da tela na faixa da barra de título (de -windowTop a 0): no Mac ele passa por baixo dela.
  static void paintTitleBar(SkCanvas& c, SkSize size, float windowTop);

private:
  void header(SkCanvas& c, const SkRect& r);
  void setColumn(SkCanvas& c, Ui& ui, const SkRect& r);
  void setButton(SkCanvas& c, Ui& ui, const SkRect& r, const AppModel::Playlist& list, bool editable);
  void trackGrid(SkCanvas& c, Ui& ui, const SkRect& r);
  void bottomBar(SkCanvas& c, Ui& ui, const SkRect& r);
  void editor(SkCanvas& c, Ui& ui, SkSize size);
  void playButton(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, bool selected, bool enabled, std::function<void()> tap);
  void trackMenu(const AppModel::Track& track, SkPoint pointer);
  void edit(const AppModel::Playlist& list);
  void chooseTracks();
  void confirmDeleteAll();
  void showError();

  AppModel& model_;
  Host host_;
  TextField nameField_;
  std::map<std::string, float> scroll_;
  int editorStage_ = 0;  // 0 fechado, 2 nome, 3 músicas (o tipo, 1, não existe no layout do Mac)
  std::string editorID_;
  std::string editorName_;
  std::set<std::string> selectedTracks_;
  std::unique_ptr<juce::FileChooser> chooser_;
};

/// Playlist ao lado do player (BronzeNativePlaylistSidebar, toque na logo): o seletor do set, Repeat / Auto /
/// Add-BL / Edit e a lista das músicas e dos blocos (no Edit, arrastar muda a ordem).
class PlaylistSidebar {
public:
  struct Host {
    std::function<void(AlertOverlay)> openAlert;
    std::function<void(MenuOverlay)> openMenu;
    std::function<void(const std::string& title, const std::string& value, std::function<void(const std::string&)> save)> openName;
    std::function<void(const std::string&)> openTodo;
    std::function<void()> redraw;
  };

  PlaylistSidebar(AppModel& model, Host host);

  void open();
  void render(SkCanvas& c, Ui& ui, const SkRect& r);

private:
  void trackMenu(const AppModel::SidebarTrack& entry, const std::string& scope, SkPoint pointer);
  void blockMenu(const AppModel::SidebarBlock& block, SkPoint pointer);
  void setsList(SkCanvas& c, Ui& ui, const SkRect& r, const std::string& scope, Color tint);

  AppModel& model_;
  Host host_;
  bool setsOpen_ = false;
  bool editing_ = false;
  float scroll_ = 0, setsScroll_ = 0;
  std::string dragged_;
  SkPoint dragPoint_{};
  std::vector<std::pair<std::string, SkRect>> rows_;
};

}  // namespace bk
