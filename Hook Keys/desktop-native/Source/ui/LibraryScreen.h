#pragma once

// Biblioteca de timbres em tela cheia (BronzeNativeSoundFontLibrary do Mac): pastas User, Favorites,
// Pro, Premium, Lite e Especiales; os timbres em faixas (4 por linha) ou com a coluna de categorias
// (3 por linha, botão View); a prévia com Baixar, Selecionar e Apagar; User com Add SF2.

#include "model/AppModel.h"
#include "ui/DrummerScreen.h"
#include "ui/Overlay.h"
#include "ui/SkiaView.h"
#include "ui/Widgets.h"

#include <juce_data_structures/juce_data_structures.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

namespace bk {

class LibraryScreen {
public:
  struct Host {
    std::function<void(AlertOverlay)> openAlert;
    std::function<void(const std::string&)> todo;
    std::function<void()> close;
    std::function<void()> unlock;  // formulário de desbloqueio (e-mail e CPF)
  };

  LibraryScreen(AppModel& model, juce::PropertiesFile& settings, Host host);

  void setBackground(sk_sp<SkImage> image) { background_ = std::move(image); }
  void open(int module);
  /// Aba Biblioteca do Vocoder (BronzeVocoderLibraryPage): só Synth, Synth Pad e Lead, numa área da tela do módulo;
  /// o timbre escolhido vira o som dele. A prévia é desenhada por cima da tela inteira.
  void openVocoder(int module);
  void renderVocoder(SkCanvas& c, Ui& ui, const SkRect& r);
  void renderPreview(SkCanvas& c, Ui& ui, SkSize size) { preview(c, ui, size); }
  void render(SkCanvas& c, Ui& ui, SkSize size);
  /// O fundo da tela na faixa da barra de título (de -windowTop a 0): no Mac a foto passa por baixo dela.
  void paintTitleBar(SkCanvas& c, SkSize size, float windowTop) const;
  /// O download do pacote do Drummer está aberto (a faixa da barra fica só na cor).
  bool packOpen() const { return showingPack_; }
  /// A prévia do timbre: escurece a janela toda a 75%, a barra de título também.
  bool previewOpen() const { return preview_.has_value(); }
  void back();

private:
  struct Item {
    const CatalogSound* sound = nullptr;
    const UserFont* font = nullptr;
  };
  struct Section {
    std::string id;
    std::optional<std::string> name;
    std::uint32_t color = 0;
    std::vector<Item> items;
  };

  void header(SkCanvas& c, Ui& ui, const SkRect& r);
  void downloadStatus(SkCanvas& c, Ui& ui, const SkRect& r);
  void folderColumn(SkCanvas& c, Ui& ui, const SkRect& r);
  void contentPanel(SkCanvas& c, Ui& ui, const SkRect& r);
  void sectionList(SkCanvas& c, Ui& ui, const SkRect& r, const std::vector<Section>& sections, const std::string& selected);
  void grid(SkCanvas& c, Ui& ui, const SkRect& r, const std::vector<Section>& sections, int columns, const std::string& key);
  void userGrid(SkCanvas& c, Ui& ui, const SkRect& r);
  /// Favorites: faixas por categoria + Presets (View amarelo) ou a coluna Timbres/Presets e a grade 3x.
  struct FavoriteTile {
    std::string id, title, status;
    std::uint32_t color = 0;
    bool preset = false;
  };
  struct FavoriteBand {
    std::optional<std::string> name;
    std::vector<FavoriteTile> tiles;
  };
  void favoritesContent(SkCanvas& c, Ui& ui, const SkRect& r);
  void favoritesGrid(SkCanvas& c, Ui& ui, const SkRect& r, const std::vector<FavoriteBand>& bands, int columns, const std::string& key);
  void chooseFavorite(const FavoriteTile& tile);
  void confirmRemoveFavorite(const FavoriteTile& tile);
  void preview(SkCanvas& c, Ui& ui, SkSize size);

  std::vector<Section> folderSections() const;
  /// Timbre que o aparelho pode mostrar neste módulo.
  bool visible(const CatalogSound& sound) const;
  const LibraryFolder* chosenFolder() const;
  void openSound(const CatalogSound& sound);
  void chooseSoundFont();
  void confirmDownloadAll();
  bool split() const;
  /// Bronze Drummer: bloqueado abre o desbloqueio; sem o pacote pergunta antes de baixar; com ele, entra no módulo.
  void chooseDrummer();
  void openDrummer();

  AppModel& model_;
  juce::PropertiesFile& settings_;
  Host host_;
  sk_sp<SkImage> background_;
  /// BronzeLibraryBackground: a foto cobrindo a janela inteira (.ignoresSafeArea), presa pelo topo da
  /// janela, e a camada escura por cima; `area` é o que pintar.
  void backdrop(SkCanvas& c, const SkRect& window, const SkRect& area) const;
  int module_ = 0;
  bool vocoder_ = false;
  std::string category_ = "User";
  std::optional<std::string> section_;
  std::string favoritesKind_ = "Timbres";  // Favorites: "Timbres" ou "Presets"
  std::optional<std::string> preview_;
  std::map<std::string, float> scroll_;  // rolagem de cada lista (pasta/categoria)
  bool scrollToCurrent_ = false;
  std::unique_ptr<juce::FileChooser> chooser_;
  DrummerPackView packView_{model_};
  bool showingPack_ = false;
};

}  // namespace bk
