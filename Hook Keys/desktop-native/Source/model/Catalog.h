#pragma once

// Catálogo de timbres da biblioteca (assets/InstrumentCatalog.json), porta do BronzeNativeCatalog.swift:
// categorias, timbres, padrões de cada timbre e as pastas que a biblioteca mostra (Pro, Premium, Lite...).

#include <juce_core/juce_core.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bk {

struct CatalogGroup {
  std::string id, name;
  std::uint32_t color = 0;
};

struct CatalogSound {
  std::string id, name, categoryID;
  std::string objectKey;  // URL pública do SF2 no R2 (vazia: só local)
  int version = 1;
  std::int64_t byteSize = 0;
  std::string sha256;
  std::string publishedAt;
  std::uint32_t color = 0x35d273;
  std::optional<std::string> section;
  std::optional<CatalogGroup> folder;
  bool applyModuleDefaults = false;
  bool hasOwnDefaults = false;
  bool isDrum = false;  // categoria "drum"/"bateria"
  juce::var defaults;  // global + categoria + timbre ("modules1To6")
};

struct CatalogCategory {
  std::string id, name;
  std::optional<int> visibleModule;
  std::vector<CatalogSound> sounds;
  std::uint32_t color = 0xcd7f32;
  bool applyModuleDefaults = false;
  juce::var defaults;  // global + categoria
  std::optional<std::string> notice;
  std::optional<CatalogGroup> group;
};

struct LibraryFolder {
  struct Section {
    std::string id;
    std::optional<std::string> name;  // sem nome: os timbres aparecem sem faixa
    std::uint32_t color = 0;
    std::vector<const CatalogSound*> sounds;
  };
  std::string id, name;
  std::uint32_t color = 0;
  std::optional<std::string> notice;
  std::vector<std::string> categoryIDs;
  std::vector<Section> sections;
  int soundCount() const {
    int count = 0;
    for (const auto& section : sections) count += static_cast<int>(section.sounds.size());
    return count;
  }
};

class Catalog {
public:
  /// Lê o JSON do catálogo. Vazio quando o arquivo é inválido (como o throw do Swift).
  bool load(const juce::File& file);
  const std::vector<CatalogCategory>& categories() const { return categories_; }
  const std::vector<LibraryFolder>& folders() const { return folders_; }
  const CatalogSound* sound(const std::string& id) const;
  const CatalogCategory* category(const std::string& id) const;
  /// Grátis: o primeiro timbre baixável de cada categoria.
  bool isFree(const std::string& soundID) const;
  std::int64_t downloadableBytes(bool unlocked) const;
  int downloadableCount() const;
  std::vector<const CatalogSound*> downloadable(bool unlocked) const;

  // Pedal Noise, Release Noise e Felt: só Grand Piano, Upright e as faixas deles na Premium.
  bool acceptsPedalNoise(const CatalogSound& sound) const;
  bool acceptsReleaseNoise(const CatalogSound& sound) const { return acceptsPedalNoise(sound); }
  bool acceptsFelt(const CatalogSound& sound) const;

  /// Padrões da categoria Grand Piano: os dos timbres User.
  const CatalogCategory* userDefaultsCategory() const;

private:
  void buildFolders();
  std::vector<CatalogCategory> categories_;
  std::vector<LibraryFolder> folders_;
  std::vector<std::string> freeIDs_;
};

/// BronzeLibraryFolder.folderName: o selo do timbre nos favoritos.
std::string catalogFolderName(const Catalog& catalog, const CatalogSound& sound);

}  // namespace bk
