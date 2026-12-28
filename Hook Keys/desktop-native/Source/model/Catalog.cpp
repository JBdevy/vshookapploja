#include "model/Catalog.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace bk {

namespace {

bool isNull(const juce::var& value) { return value.isVoid() || value.isUndefined(); }

std::optional<std::string> text(const juce::var& value, int limit) {
  if (!value.isString()) return std::nullopt;
  const auto result = value.toString().trim();
  if (result.isEmpty() || result.length() > limit) return std::nullopt;
  return result.toStdString();
}

std::optional<long long> positive(const juce::var& value, long long fallback) {
  if (isNull(value)) return fallback;
  if (value.isBool() || !(value.isInt() || value.isInt64() || value.isDouble())) return std::nullopt;
  const double n = static_cast<double>(value);
  if (!std::isfinite(n) || n < 1 || std::round(n) != n) return std::nullopt;
  return static_cast<long long>(n);
}

std::uint32_t color(const juce::var& value, std::uint32_t fallback) {
  if (!value.isString()) return fallback;
  const auto raw = value.toString();
  if (raw.length() != 7 || !raw.startsWithChar('#') || !raw.substring(1).containsOnly("0123456789abcdefABCDEF")) return fallback;
  return static_cast<std::uint32_t>(raw.substring(1).getHexValue32());
}

juce::var modules1To6(const juce::var& object, const char* key) {
  const auto value = object.getProperty(key, juce::var()).getProperty("modules1To6", juce::var());
  return value.isObject() ? value : juce::var(new juce::DynamicObject());
}

juce::var merge(const juce::var& base, const juce::var& overrides) {
  auto* result = new juce::DynamicObject();
  if (auto* object = base.getDynamicObject())
    for (const auto& property : object->getProperties()) result->setProperty(property.name, property.value);
  if (auto* object = overrides.getDynamicObject()) {
    for (const auto& property : object->getProperties()) {
      const auto old = result->getProperty(property.name);
      if (old.isObject() && property.value.isObject() && !old.isArray() && !property.value.isArray())
        result->setProperty(property.name, merge(old, property.value));
      else
        result->setProperty(property.name, property.value);
    }
  }
  return juce::var(result);
}

std::optional<CatalogGroup> group(const juce::var& value, std::uint32_t fallback) {
  if (!value.isObject()) return std::nullopt;
  auto id = text(value.getProperty("id", {}), 120);
  auto name = text(value.getProperty("name", {}), 80);
  if (!id || !name) return std::nullopt;
  return CatalogGroup{*id, *name, color(value.getProperty("color", {}), fallback)};
}

std::string lower(std::string value) {
  return juce::String(value).toLowerCase().toStdString();
}

}  // namespace

bool Catalog::load(const juce::File& file) {
  categories_.clear();
  folders_.clear();
  freeIDs_.clear();
  if (!file.existsAsFile() || file.getSize() > 16 * 1024 * 1024) return false;
  const auto payload = juce::JSON::parse(file);
  const auto* categories = payload.getProperty("categories", juce::var()).getArray();
  if (categories == nullptr || categories->size() > 256) return false;
  const auto revision = positive(payload.getProperty("revision", {}), 1);
  if (!revision) return false;
  const auto global = modules1To6(payload, "defaultSettings");
  std::vector<std::tuple<long long, int, CatalogCategory>> sorted;
  std::vector<std::string> categoryIDs, soundIDs;
  for (int categoryIndex = 0; categoryIndex < categories->size(); ++categoryIndex) {
    const auto& raw = categories->getReference(categoryIndex);
    auto id = text(raw.getProperty("id", {}), 120);
    auto name = text(raw.getProperty("name", {}), 80);
    if (!id || !name || std::find(categoryIDs.begin(), categoryIDs.end(), *id) != categoryIDs.end()) return false;
    categoryIDs.push_back(*id);
    const auto order = positive(raw.getProperty("order", {}), categoryIndex + 1);
    if (!order) return false;
    CatalogCategory category;
    category.id = *id;
    category.name = *name;
    category.color = color(raw.getProperty("color", {}), 0xcd7f32);
    const auto visible = raw.getProperty("visibleModule", {});
    if (!isNull(visible)) {
      const auto value = positive(visible, 1);
      if (!value || *value < 1 || *value > 8) return false;
      category.visibleModule = static_cast<int>(*value);
    }
    category.applyModuleDefaults = static_cast<bool>(raw.getProperty("applyModuleDefaults", false));
    const auto categoryDefaults = modules1To6(raw, "defaultSettings");
    category.defaults = merge(global, categoryDefaults);
    if (auto notice = text(raw.getProperty("notice", {}), 300)) category.notice = notice;
    category.group = group(raw.getProperty("group", {}), category.color);
    const auto soundsValue = raw.getProperty("sounds", {});
    const auto* sounds = soundsValue.getArray();
    if (!isNull(soundsValue) && sounds == nullptr) return false;
    std::vector<std::tuple<long long, int, CatalogSound>> list;
    if (sounds != nullptr) {
      for (int soundIndex = 0; soundIndex < sounds->size(); ++soundIndex) {
        const auto& s = sounds->getReference(soundIndex);
        auto soundID = text(s.getProperty("id", {}), 120);
        auto soundName = text(s.getProperty("name", {}), 120);
        if (!soundID || !soundName || std::find(soundIDs.begin(), soundIDs.end(), *soundID) != soundIDs.end()) return false;
        soundIDs.push_back(*soundID);
        CatalogSound sound;
        sound.id = *soundID;
        sound.name = *soundName;
        sound.categoryID = category.id;
        if (!static_cast<bool>(s.getProperty("localOnly", false))) {
          const auto primary = s.getProperty("sf2ObjectKey", {}).toString().trim();
          auto key = text(primary.isNotEmpty() ? juce::var(primary) : s.getProperty("sf2Url", {}), 2048);
          if (!key) return false;
          sound.objectKey = *key;
        }
        const auto version = positive(s.getProperty("assetVersion", {}), *revision);
        if (!version) return false;
        sound.version = static_cast<int>(*version);
        if (!isNull(s.getProperty("byteSize", {}))) {
          const auto bytes = positive(s.getProperty("byteSize", {}), 1);
          if (!bytes) return false;
          sound.byteSize = *bytes;
        }
        if (s.getProperty("sha256", {}).isString()) sound.sha256 = s.getProperty("sha256", {}).toString().toLowerCase().toStdString();
        if (s.getProperty("publishedAt", {}).isString()) sound.publishedAt = s.getProperty("publishedAt", {}).toString().toStdString();
        sound.color = category.color;
        if (auto section = text(s.getProperty("section", {}), 80)) {
          sound.section = section;
          sound.color = color(s.getProperty("color", {}), category.color);
        }
        sound.folder = group(s.getProperty("folder", {}), category.color);
        sound.applyModuleDefaults = category.applyModuleDefaults;
        {
          const auto lowerID = juce::String(category.id).toLowerCase(), lowerName = juce::String(category.name).toLowerCase();
          sound.isDrum = lowerID == "drum" || lowerName == "drum" || lowerName == "bateria";
        }
        const auto soundDefaults = modules1To6(s, "moduleSettings");
        sound.defaults = merge(category.defaults, soundDefaults);
        // drumZeroReleaseNotes é do kit, não um ajuste do módulo.
        if (auto* object = soundDefaults.getDynamicObject())
          for (const auto& property : object->getProperties())
            if (property.name.toString() != "drumZeroReleaseNotes") sound.hasOwnDefaults = true;
        const auto soundOrder = positive(s.getProperty("order", {}), soundIndex + 1);
        if (!soundOrder) return false;
        list.emplace_back(*soundOrder, soundIndex, std::move(sound));
      }
    }
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) {
      return std::get<0>(a) == std::get<0>(b) ? std::get<1>(a) < std::get<1>(b) : std::get<0>(a) < std::get<0>(b);
    });
    for (auto& entry : list) category.sounds.push_back(std::move(std::get<2>(entry)));
    sorted.emplace_back(*order, categoryIndex, std::move(category));
  }
  std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
    return std::get<0>(a) == std::get<0>(b) ? std::get<1>(a) < std::get<1>(b) : std::get<0>(a) < std::get<0>(b);
  });
  for (auto& entry : sorted) categories_.push_back(std::move(std::get<2>(entry)));
  for (const auto& category : categories_) {
    const CatalogSound* chosen = nullptr;
    for (const auto& sound : category.sounds) if (!sound.objectKey.empty()) { chosen = &sound; break; }
    if (chosen == nullptr && !category.sounds.empty()) chosen = &category.sounds.front();
    if (chosen != nullptr) freeIDs_.push_back(chosen->id);
  }
  buildFolders();
  return true;
}

void Catalog::buildFolders() {
  std::vector<LibraryFolder> result, extra;
  for (const auto& category : categories_) {
    const auto id = category.group ? category.group->id : category.id;
    auto found = std::find_if(result.begin(), result.end(), [&](const auto& folder) { return folder.id == id; });
    if (found == result.end()) {
      LibraryFolder folder;
      folder.id = id;
      folder.name = category.group ? category.group->name : category.name;
      folder.color = category.group ? category.group->color : category.color;
      result.push_back(std::move(folder));
      found = std::prev(result.end());
    }
    found->categoryIDs.push_back(category.id);
    if (!found->notice) found->notice = category.notice;
    const std::optional<std::string> groupName = category.group ? std::optional<std::string>(category.name) : std::nullopt;
    std::vector<LibraryFolder::Section> sections;
    for (const auto& sound : category.sounds) {
      if (sound.folder) {
        auto at = std::find_if(extra.begin(), extra.end(), [&](const auto& folder) { return folder.id == sound.folder->id; });
        if (at == extra.end()) {
          LibraryFolder folder;
          folder.id = sound.folder->id;
          folder.name = sound.folder->name;
          folder.color = sound.folder->color;
          folder.sections.push_back({folder.id + "/", std::nullopt, sound.folder->color, {}});
          extra.push_back(std::move(folder));
          at = std::prev(extra.end());
        }
        if (std::find(at->categoryIDs.begin(), at->categoryIDs.end(), category.id) == at->categoryIDs.end()) at->categoryIDs.push_back(category.id);
        at->sections[0].sounds.push_back(&sound);
        continue;
      }
      const auto name = sound.section ? sound.section : groupName;
      auto section = std::find_if(sections.begin(), sections.end(), [&](const auto& s) { return s.name == name; });
      if (section != sections.end()) section->sounds.push_back(&sound);
      else sections.push_back({category.id + "/" + name.value_or(""), name, sound.color, {&sound}});
    }
    for (auto& section : sections) found->sections.push_back(std::move(section));
  }
  // Ordem das pastas: Pro, Premium, Lite e Especiales. Especiales em bronze, as outras em cinza escuro.
  const std::vector<std::string> order{"pro", "category-20", "category-19", "especiales"};
  for (auto& folder : extra) if (!folder.sections[0].sounds.empty()) result.push_back(std::move(folder));
  auto rank = [&](const LibraryFolder& folder) {
    const auto at = std::find(order.begin(), order.end(), folder.id);
    return static_cast<int>(at - order.begin());
  };
  std::stable_sort(result.begin(), result.end(), [&](const auto& a, const auto& b) { return rank(a) < rank(b); });
  for (auto& folder : result) folder.color = folder.id == "especiales" ? 0xcd7f32 : 0x484848;
  folders_ = std::move(result);
}

const CatalogSound* Catalog::sound(const std::string& id) const {
  for (const auto& category : categories_)
    for (const auto& sound : category.sounds)
      if (sound.id == id) return &sound;
  return nullptr;
}

const CatalogCategory* Catalog::category(const std::string& id) const {
  for (const auto& category : categories_) if (category.id == id) return &category;
  return nullptr;
}

bool Catalog::isFree(const std::string& soundID) const {
  return std::find(freeIDs_.begin(), freeIDs_.end(), soundID) != freeIDs_.end();
}

std::vector<const CatalogSound*> Catalog::downloadable(bool unlocked) const {
  std::vector<const CatalogSound*> out;
  for (const auto& category : categories_)
    for (const auto& sound : category.sounds)
      if (!sound.objectKey.empty() && (unlocked || isFree(sound.id))) out.push_back(&sound);
  return out;
}

std::int64_t Catalog::downloadableBytes(bool unlocked) const {
  std::int64_t total = 0;
  for (const auto* sound : downloadable(unlocked)) total += sound->byteSize;
  return total;
}

int Catalog::downloadableCount() const { return static_cast<int>(downloadable(true).size()); }

bool Catalog::acceptsPedalNoise(const CatalogSound& sound) const {
  const auto* owner = category(sound.categoryID);
  const auto name = owner ? lower(owner->name) : std::string();
  static const std::vector<std::string> ids{"category-01", "category-02"};
  static const std::vector<std::string> names{"grand piano", "grand pianos", "upright", "upright piano", "upright pianos"};
  if (std::find(ids.begin(), ids.end(), sound.categoryID) != ids.end() || std::find(names.begin(), names.end(), name) != names.end()) return true;
  if (sound.categoryID != "category-20" && name != "premium") return false;
  const auto section = lower(sound.section.value_or(""));
  return section == "grand pianos" || section == "grand piano" || section == "upright";
}

bool Catalog::acceptsFelt(const CatalogSound& sound) const {
  if (acceptsPedalNoise(sound)) return true;
  const auto* owner = category(sound.categoryID);
  const auto name = owner ? lower(owner->name) : std::string();
  if (sound.categoryID != "category-20" && name != "premium") return false;
  return lower(sound.section.value_or("")) == "especiales";
}

const CatalogCategory* Catalog::userDefaultsCategory() const {
  for (const auto& category : categories_)
    if (juce::String(category.name).trim().toLowerCase() == "grand piano") return &category;
  return this->category("category-01");
}

std::string catalogFolderName(const Catalog& catalog, const CatalogSound& sound) {
  if (sound.folder) return sound.folder->name;
  const auto* category = catalog.category(sound.categoryID);
  if (category == nullptr) return {};
  return category->group ? category->group->name : category->name;
}

}  // namespace bk
