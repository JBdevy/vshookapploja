#include "model/Drummer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>

namespace bk::drummer {

namespace {

juce::String utf8(const std::string& text) { return juce::String::fromUTF8(text.c_str(), static_cast<int>(text.size())); }
std::string str(const juce::String& text) { return text.toStdString(); }

bool isObject(const juce::var& value) { return value.getDynamicObject() != nullptr; }

bool has(const juce::var& object, const char* key) {
  auto* o = object.getDynamicObject();
  return o != nullptr && o->hasProperty(key) && !o->getProperty(key).isVoid() && !o->getProperty(key).isUndefined();
}

double number(const juce::var& object, const char* key, double fallback) {
  if (!has(object, key)) return fallback;
  const auto value = object.getProperty(key, juce::var());
  if (!(value.isInt() || value.isInt64() || value.isDouble())) return fallback;
  const double result = static_cast<double>(value);
  return std::isfinite(result) ? result : fallback;
}

int integer(const juce::var& object, const char* key, int fallback) {
  return static_cast<int>(std::lround(number(object, key, fallback)));
}

bool flag(const juce::var& object, const char* key, bool fallback) {
  if (!has(object, key)) return fallback;
  const auto value = object.getProperty(key, juce::var());
  return value.isBool() ? static_cast<bool>(value) : fallback;
}

std::optional<std::string> text(const juce::var& object, const char* key) {
  if (!has(object, key)) return std::nullopt;
  const auto value = object.getProperty(key, juce::var());
  if (!value.isString()) return std::nullopt;
  return str(value.toString());
}

std::vector<double> numbers(const juce::var& value, const std::vector<double>& fallback) {
  auto* items = value.getArray();
  if (items == nullptr || items->size() != static_cast<int>(fallback.size())) return fallback;
  std::vector<double> out;
  for (const auto& item : *items) {
    if (!(item.isInt() || item.isInt64() || item.isDouble())) return fallback;
    const double v = static_cast<double>(item);
    if (!std::isfinite(v)) return fallback;
    out.push_back(v);
  }
  return out;
}

std::vector<int> integers(const juce::var& value, const std::vector<int>& fallback) {
  std::vector<double> base(fallback.begin(), fallback.end());
  const auto read = numbers(value, base);
  std::vector<int> out;
  for (double v : read) out.push_back(static_cast<int>(std::lround(v)));
  return out;
}

juce::var doubles(const std::vector<double>& values) {
  juce::Array<juce::var> items;
  for (double v : values) items.add(v);
  return juce::var(items);
}

juce::var ints(const std::vector<int>& values) {
  juce::Array<juce::var> items;
  for (int v : values) items.add(v);
  return juce::var(items);
}

struct ObjectWriter {
  juce::DynamicObject::Ptr object = new juce::DynamicObject();
  ObjectWriter& set(const char* key, const juce::var& value) { object->setProperty(key, value); return *this; }
  juce::var done() { return juce::var(object.get()); }
};

bool isExtra(Category category) {
  return category == Category::extra1 || category == Category::extra2 || category == Category::extra3 || category == Category::fx2 ||
         category == Category::fx3;
}

std::optional<Family> categoryFamily(Category category) {
  switch (category) {
    case Category::kick: return Family::kick;
    case Category::snare1: return Family::snare;
    case Category::hihat:
    case Category::hihatPedal: return Family::hihat;
    case Category::tom1:
    case Category::tom2:
    case Category::tom3: return Family::tom;
    case Category::surdo1:
    case Category::surdo2: return Family::floortom;
    default: return std::nullopt;
  }
}

std::vector<Family> allowedFamilies(Category category) {
  if (isExtra(category)) return {kFamilies.begin(), kFamilies.end()};
  if (auto family = categoryFamily(category)) return {*family};
  return {};
}

Family extraDefaultFamily(Category category) {
  return category == Category::fx2 || category == Category::fx3 ? Family::percussion : Family::cymbal;
}

std::optional<Size> defaultSize(Category category) {
  switch (category) {
    case Category::tom1: return Size::tom8;
    case Category::tom2: return Size::tom10;
    case Category::tom3: return Size::tom12;
    case Category::surdo1: return Size::surdo14;
    case Category::surdo2: return Size::surdo16;
    case Category::extra1: return Size::crash;
    case Category::extra2: return Size::ride;
    case Category::extra3: return Size::chinaSplash;
    default: return std::nullopt;
  }
}

int defaultPiece(Category category) { return category == Category::fx3 ? 1 : 0; }

std::vector<Size> sizesOf(Family family) {
  std::vector<Size> out;
  for (auto size : kSizes) if (sizeFamily(size) == family) out.push_back(size);
  return out;
}

std::optional<Size> standardSize(Family family) {
  switch (family) {
    case Family::tom: return Size::tom8;
    case Family::floortom: return Size::surdo14;
    case Family::cymbal: return Size::crash;
    default: return std::nullopt;
  }
}

/// Nomes antigos dos canais (Tom 4 / Surdo → Surdo 1, Snare 2 → Extra → FX 2…).
const std::vector<std::pair<std::string, Category>>& renamedCategories() {
  static const std::vector<std::pair<std::string, Category>> list{
      {"Tom 4", Category::surdo1}, {"Surdo", Category::surdo1}, {"Extra", Category::fx2},     {"FX", Category::fx3},
      {"Snare 2", Category::fx2},  {"Cymbal 3", Category::fx3}, {"Cymbal 1", Category::extra1}, {"Cymbal 2", Category::extra2},
      {"FX 1", Category::extra3}};
  return list;
}

const std::map<std::string, std::string>& renamedKeys() {
  static const std::map<std::string, std::string> keys{
      {"22-Bronze Drummer/Snare/Bronze Snare LD 14x5.sf2", "22-Bronze Drummer/Snare/Snare LD 14x5.sf2"}};
  return keys;
}

std::string format(const char* pattern, double value) {
  char buffer[64];
  std::snprintf(buffer, sizeof buffer, pattern, value);
  return buffer;
}

/// Swift Double(String) só com dígitos e um ponto (os nomes do R2 não têm outra forma).
std::optional<double> plainNumber(const std::string& token) {
  if (token.empty()) return std::nullopt;
  bool dot = false, digit = false;
  for (char c : token) {
    if (c >= '0' && c <= '9') digit = true;
    else if (c == '.' && !dot) dot = true;
    else return std::nullopt;
  }
  if (!digit) return std::nullopt;
  return std::stod(token);
}

std::vector<std::string> splitNonEmpty(const std::string& value, char separator) {
  std::vector<std::string> out;
  std::string current;
  for (char c : value) {
    if (c == separator) {
      if (!current.empty()) out.push_back(current);
      current.clear();
    } else {
      current += c;
    }
  }
  if (!current.empty()) out.push_back(current);
  return out;
}

/// Polegadas no nome: "22x14" → [22, 14]; "Crash Zildjian K 19" ou "Ride Meinl MA 21_2" → [19] / [21].
std::optional<std::vector<double>> inches(const std::string& name) {
  const auto tokens = splitNonEmpty(name, ' ');
  for (auto it = tokens.rbegin(); it != tokens.rend(); ++it) {
    const auto parts = splitNonEmpty(*it, 'x');
    if (parts.size() == 2) {
      auto width = plainNumber(parts[0]), depth = plainNumber(parts[1]);
      if (width && depth) return std::vector<double>{*width, *depth};
    }
  }
  if (tokens.size() > 1) {
    const auto head = splitNonEmpty(tokens.back(), '_');
    if (!head.empty())
      if (auto value = plainNumber(head.front()); value && *value <= 40) return std::vector<double>{*value};
  }
  return std::nullopt;
}

std::string lowercaseNoSpaces(const std::string& value) {
  auto lower = str(utf8(value).toLowerCase());
  lower.erase(std::remove(lower.begin(), lower.end(), ' '), lower.end());
  return lower;
}

Catalog& sharedCatalog() {
  static Catalog value;
  return value;
}

std::vector<Preset>& sharedFactoryKits() {
  static std::vector<Preset> value;
  return value;
}

}  // namespace

// MARK: nomes

const char* familyKey(Family family) {
  switch (family) {
    case Family::kick: return "kick";
    case Family::snare: return "snare";
    case Family::hihat: return "hihat";
    case Family::tom: return "tom";
    case Family::floortom: return "floortom";
    case Family::cymbal: return "cymbal";
    case Family::percussion: return "percussion";
  }
  return "kick";
}

const char* familyTitle(Family family) {
  switch (family) {
    case Family::kick: return "Kick";
    case Family::snare: return "Snare";
    case Family::hihat: return "Hihat";
    case Family::tom: return "Tom";
    case Family::floortom: return "Surdo";
    case Family::cymbal: return "Cymbals";
    case Family::percussion: return "FX Percussion";
  }
  return "Kick";
}

std::optional<Family> familyFrom(const juce::String& raw) {
  for (auto family : kFamilies) if (raw == familyKey(family)) return family;
  return std::nullopt;
}

const char* sizeKey(Size size) {
  switch (size) {
    case Size::tom8: return "Tom 8";
    case Size::tom10: return "Tom 10";
    case Size::tom12: return "Tom 12";
    case Size::surdo14: return "Surdo 14";
    case Size::surdo16: return "Surdo 16";
    case Size::ride: return "Ride";
    case Size::crash: return "Crash";
    case Size::chinaSplash: return "China-Splash";
  }
  return "Tom 8";
}

std::string sizeTitle(Size size) {
  switch (size) {
    case Size::tom8: return "Tom 1";
    case Size::tom10: return "Tom 2";
    case Size::tom12: return "Tom 3";
    case Size::surdo14: return "Tom 4";
    case Size::surdo16: return "Tom 5";
    default: return sizeKey(size);
  }
}

Family sizeFamily(Size size) {
  switch (size) {
    case Size::surdo14:
    case Size::surdo16: return Family::floortom;
    case Size::ride:
    case Size::crash:
    case Size::chinaSplash: return Family::cymbal;
    default: return Family::tom;
  }
}

int sizeNote(Size size) {
  switch (size) {
    case Size::tom8: return 50;
    case Size::tom10: return 48;
    case Size::tom12: return 47;
    case Size::surdo14: return 45;
    case Size::surdo16: return 43;
    default: return 49;
  }
}

std::optional<int> sizeInches(Size size) {
  switch (size) {
    case Size::tom8: return 8;
    case Size::tom10: return 10;
    case Size::tom12: return 12;
    case Size::surdo14: return 14;
    case Size::surdo16: return 16;
    default: return std::nullopt;
  }
}

std::optional<Size> sizeFrom(const juce::var& raw) {
  if (!raw.isString()) return std::nullopt;
  const auto value = raw.toString();
  for (auto size : kSizes) if (value == sizeKey(size)) return size;
  // China e Splash (separados antes) viraram China-Splash; o Tom 13 saiu.
  if (value == "China" || value == "Splash") return Size::chinaSplash;
  return value.startsWith("Surdo") ? Size::surdo14 : Size::tom12;
}

const char* categoryKey(Category category) {
  switch (category) {
    case Category::kick: return "Kick";
    case Category::snare1: return "Snare 1";
    case Category::hihat: return "Hihat";
    case Category::tom1: return "Tom 1";
    case Category::tom2: return "Tom 2";
    case Category::tom3: return "Tom 3";
    case Category::surdo1: return "Surdo 1";
    case Category::surdo2: return "Surdo 2";
    case Category::extra1: return "Extra 1";
    case Category::extra2: return "Extra 2";
    case Category::extra3: return "Extra 3";
    case Category::fx2: return "FX 2";
    case Category::fx3: return "FX 3";
    case Category::hihatPedal: return "HiHat Pedal";
  }
  return "Kick";
}

std::string categoryTitle(Category category) {
  switch (category) {
    case Category::fx2: return "FX 1";
    case Category::fx3: return "FX 2";
    case Category::surdo1: return "Tom 4";
    case Category::surdo2: return "Tom 5";
    default: return categoryKey(category);
  }
}

std::optional<Category> categoryFrom(const juce::var& raw) {
  if (!raw.isString()) return std::nullopt;
  const auto value = str(raw.toString());
  for (const auto& [old, category] : renamedCategories()) if (old == value) return category;
  for (auto category : kCategories) if (value == categoryKey(category)) return category;
  if (value == categoryKey(Category::hihatPedal)) return Category::hihatPedal;
  return std::nullopt;
}

std::vector<PieceType> pieceTypes(Category category) {
  std::vector<PieceType> out;
  for (auto family : allowedFamilies(category)) {
    const auto sizes = sizesOf(family);
    if (sizes.empty()) out.push_back({family, std::nullopt});
    else for (auto size : sizes) out.push_back({family, size});
  }
  return out;
}

const char* articulationKey(Articulation articulation) {
  switch (articulation) {
    case Articulation::normal: return "normal";
    case Articulation::hihatOpen: return "hihatOpen";
    case Articulation::hihatSemiOpen: return "hihatSemiOpen";
    case Articulation::hihatClosed: return "hihatClosed";
  }
  return "normal";
}

std::optional<std::string> articulationTitle(Articulation articulation) {
  switch (articulation) {
    case Articulation::hihatClosed: return std::string("Close");
    case Articulation::hihatSemiOpen: return std::string("Semi-open");
    case Articulation::hihatOpen: return std::string("Open");
    default: return std::nullopt;
  }
}

std::optional<int> hihatKey(Articulation articulation) {
  switch (articulation) {
    case Articulation::hihatClosed: return kHihatClosedKey;
    case Articulation::hihatSemiOpen: return kHihatSemiOpenKey;
    case Articulation::hihatOpen: return kHihatOpenKey;
    default: return std::nullopt;
  }
}

// MARK: catálogo

void Catalog::load(const juce::File& manifest) {
  files_.clear();
  folders_.clear();
  const auto parsed = juce::JSON::parse(manifest.loadFileAsString());
  version_ = integer(parsed, "version", 0);
  std::map<std::string, std::vector<std::string>> grouped;
  std::vector<std::string> order;
  if (auto* items = parsed.getProperty("files", juce::var()).getArray()) {
    for (const auto& item : *items) {
      const auto key = text(item, "key");
      if (!key) continue;
      files_.push_back({*key, static_cast<std::int64_t>(number(item, "size", 0))});
      if (key->rfind(prefix, 0) != 0) continue;
      const auto rest = key->substr(std::string(prefix).size());
      const auto slash = rest.find('/');
      if (slash == std::string::npos || slash == 0 || slash + 1 >= rest.size()) continue;
      grouped[rest.substr(0, slash)].push_back(*key);
    }
  }
  for (auto& [folder, keys] : grouped) {
    int acoustic = 0;
    std::vector<Piece> pieces;
    for (const auto& key : keys) {
      const auto file = key.substr(key.rfind('/') + 1);
      const auto dot = file.rfind('.');
      const auto name = dot == std::string::npos ? file : file.substr(0, dot);
      Piece piece;
      piece.key = key;
      piece.name = name;
      piece.electronic = name.rfind("Bronze ", 0) == 0 || (folder == "Toms" && (name == "808" || name == "LD" || name == "SDV")) ||
                         (folder == "Snare" && name == "Snare LD");
      piece.sideStick = lowercaseNoSpaces(name).find("sidestick") != std::string::npos;
      piece.wave = utf8(file).toLowerCase().endsWith(".wav");
      piece.acousticIndex = acoustic;
      if (!piece.electronic && !piece.sideStick) ++acoustic;
      pieces.push_back(piece);
    }
    // Acústicas primeiro, pela polegada; sem medida depois, pelo nome; eletrônicas sempre no fim.
    std::vector<std::size_t> indices(pieces.size());
    std::iota(indices.begin(), indices.end(), 0);
    std::sort(indices.begin(), indices.end(), [&](std::size_t a, std::size_t b) {
      const auto& left = pieces[a];
      const auto& right = pieces[b];
      if (left.electronic != right.electronic) return !left.electronic;
      if (left.electronic) return a < b;
      const auto ls = inches(left.name), rs = inches(right.name);
      if (ls != rs) {
        if (!ls) return false;
        if (!rs) return true;
        return std::lexicographical_compare(ls->begin(), ls->end(), rs->begin(), rs->end());
      }
      const int byName = naturalCompare(left.name, right.name);
      return byName == 0 ? a < b : byName < 0;
    });
    std::vector<Piece> sorted;
    for (auto index : indices) sorted.push_back(pieces[index]);
    folders_[folder] = std::move(sorted);
  }
}

std::int64_t Catalog::totalBytes() const {
  std::int64_t total = 0;
  for (const auto& file : files_) total += file.size;
  return total;
}

const std::vector<Piece>& Catalog::pieces(Family family, std::optional<Size> size) const {
  static const std::vector<Piece> none;
  const char* folder = "Kick";
  switch (family) {
    case Family::kick: folder = "Kick"; break;
    case Family::snare: folder = "Snare"; break;
    case Family::hihat: folder = "Hihat"; break;
    case Family::tom:
    case Family::floortom: folder = "Toms"; break;
    case Family::percussion: folder = "FX- Percussion"; break;
    case Family::cymbal: folder = size == Size::ride ? "Ride" : size == Size::chinaSplash ? "China-Splash" : "Crash"; break;
  }
  auto it = folders_.find(folder);
  return it == folders_.end() ? none : it->second;
}

std::string Catalog::image(const Piece& piece, Family family) {
  if (family == Family::percussion) {
    const auto name = str(utf8(piece.name).toLowerCase());
    static const std::vector<std::pair<const char*, const char*>> own{
        {"claves", "fx-claves"},   {"cowbell", "fx-cowbell"},   {"djemb", "fx-djembe"},     {"jamblock", "fx-jamblock"}, {"tamb", "fx-tamb"},
        {"bongo", "fx-bongo"},     {"conga", "fx-conga"},       {"carilh", "fx-carrilhao"}, {"carrilh", "fx-carrilhao"}, {"timbale", "fx-timbale"},
        {"timbal", "fx-timbau"},   {"timbau", "fx-timbau"},     {"clap", "fx-clap"},        {"bacurinha", "fx-bacurinha"}};
    for (const auto& [head, image] : own) if (name.rfind(head, 0) == 0) return image;
    return "fx-pad";
  }
  if (family == Family::snare && piece.sideStick) return "snare-sidestick";
  if (piece.electronic) {
    switch (family) {
      case Family::kick: return "kick-electronic";
      case Family::snare: return "snare-electronic";
      case Family::tom:
      case Family::floortom: return "tom-electronic";
      default: return "cymbal-electronic";
    }
  }
  char buffer[16];
  std::snprintf(buffer, sizeof buffer, "%02d", piece.acousticIndex % 15 + 1);
  return std::string(familyKey(family)) + "-" + buffer;
}

const Catalog& catalog() { return sharedCatalog(); }

void loadCatalog(const juce::File& folder) {
  sharedCatalog().load(folder.getChildFile("pack.json"));
  presets::loadFactoryKits(folder.getChildFile("presets.json"));
}

// MARK: envelope, velocity e mapeamento

Envelope Envelope::factoryDefault() {
  Envelope envelope;
  envelope.attackMs = 0;
  envelope.decayMs = 34;
  envelope.sustainDb = 0;
  envelope.sustainTimeMs = 52;
  envelope.releaseMs = 645;
  envelope.pitch = 0;
  return envelope;
}

std::string Envelope::pitchText(double value) {
  return std::abs(value) < 0.05 ? "0.0 st" : format("%+.1f st", value);
}

std::string Envelope::text(int parameter) const {
  auto time = [](double ms) { return ms >= 1000 ? format("%.2f s", ms / 1000) : format(ms < 10 ? "%.1f ms" : "%.0f ms", ms); };
  switch (parameter) {
    case 0: return time(attackMs);
    case 1: return time(decayMs);
    case 2: return sustainDb <= -59.5 ? "\xE2\x88\x92\xE2\x88\x9E dB" : format("%.2f dB", sustainDb);
    case 3: return time(sustainTimeMs);
    default: return time(releaseMs);
  }
}

bool Envelope::operator==(const Envelope& o) const {
  return enabled == o.enabled && attackMs == o.attackMs && decayMs == o.decayMs && sustainDb == o.sustainDb && sustainTimeMs == o.sustainTimeMs &&
         releaseMs == o.releaseMs && pitch == o.pitch;
}

std::vector<int> Velocity::points() const {
  static const std::vector<std::vector<int>> presetCurves{{0, 16, 44, 84, 127}, {0, 32, 64, 96, 127}, {0, 52, 84, 108, 127}};
  if (mode >= 0 && mode < 3) return presetCurves[static_cast<std::size_t>(mode)];
  if (mode == 3) return std::vector<int>(5, fixed);
  return userCurve;
}

std::vector<int> Velocity::inputs() const {
  return mode == 4 ? userInputs : std::vector<int>{0, 32, 64, 96, 127};
}

int Velocity::apply(int velocity) const {
  const int value = std::clamp(velocity, 1, 127);
  const auto y = points();
  const auto x = inputs();
  double result = y.size() == 5 ? y[4] : 127;
  if (mode == 3) {
    result = fixed;
  } else if (x.size() == 5 && y.size() == 5) {
    for (int i = 0; i < 4; ++i) {
      if (value <= x[static_cast<std::size_t>(i + 1)]) {
        const double span = std::max(1, x[static_cast<std::size_t>(i + 1)] - x[static_cast<std::size_t>(i)]);
        result = y[static_cast<std::size_t>(i)] +
                 (y[static_cast<std::size_t>(i + 1)] - y[static_cast<std::size_t>(i)]) * std::max(0, value - x[static_cast<std::size_t>(i)]) / span;
        break;
      }
    }
  }
  return std::min(ceiling, std::max(1, static_cast<int>(std::lround(result))));
}

bool Velocity::operator==(const Velocity& o) const {
  return mode == o.mode && userCurve == o.userCurve && userInputs == o.userInputs && fixed == o.fixed && ceiling == o.ceiling && inverted == o.inverted;
}

std::string Mapping::noteName(int note) {
  static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  const int safe = std::clamp(note, 0, 127);
  return std::string(names[safe % 12]) + std::to_string(safe / 12 - 2);
}

std::string Mapping::title() const {
  std::string base = cc ? "CC " + std::to_string(number) : "Note " + std::to_string(number) + " \xC2\xB7 " + noteName(number);
  if (articulation)
    if (auto extra = articulationTitle(*articulation)) base += " \xC2\xB7 " + *extra;
  return base;
}

std::string Mapping::channelText() const { return channel == 0 ? "Todos os canais" : "Canal " + std::to_string(channel); }

bool Mapping::operator==(const Mapping& o) const {
  return id == o.id && cc == o.cc && number == o.number && channel == o.channel && velocity == o.velocity && articulation == o.articulation;
}

// MARK: canal

Channel::Channel() : equalizer(defaultEqualizer()), compressor(compressorFrom({})), reverb(reverbFrom({})), delay(delayFrom({})) {}

Channel::Channel(std::string channelName, std::optional<Category> channelCategory, int channelPiece, double channelVolume) : Channel() {
  name = std::move(channelName);
  category = channelCategory;
  piece = channelPiece;
  volume = channelVolume;
}

std::optional<Family> Channel::family() const {
  if (!category) return std::nullopt;
  const auto allowed = allowedFamilies(*category);
  if (allowed.size() <= 1) return categoryFamily(*category);
  if (extraFamily && std::find(allowed.begin(), allowed.end(), *extraFamily) != allowed.end()) return extraFamily;
  return extraDefaultFamily(*category);
}

bool Channel::monophonic() const {
  const auto f = family();
  return f && (*f == Family::kick || *f == Family::snare || *f == Family::tom || *f == Family::floortom);
}

int Channel::strikeMode() const {
  if (monophonic()) return 2;
  return family() == Family::percussion ? 1 : 0;
}

std::optional<Size> Channel::drumSize() const {
  const auto f = family();
  if (!f || sizesOf(*f).empty()) return std::nullopt;
  std::optional<Size> chosen;
  if (size && sizeFamily(*size) == *f) chosen = size;
  else if (auto standard = category ? defaultSize(*category) : std::nullopt; standard && sizeFamily(*standard) == *f) chosen = standard;
  else chosen = standardSize(*f);
  if (!chosen) return std::nullopt;
  // Toms eletrônicos (808, LD, SDV) só têm um surdo: o tom 4, que aparece como Surdo 14.
  if (*chosen == Size::surdo16 && *f == Family::floortom) {
    const auto& toms = catalog().pieces(Family::tom, std::nullopt);
    if (piece >= 0 && piece < static_cast<int>(toms.size()) && toms[static_cast<std::size_t>(piece)].electronic) return Size::surdo14;
  }
  return chosen;
}

const std::vector<Piece>& Channel::catalogPieces() const {
  static const std::vector<Piece> none;
  const auto f = family();
  if (!f) return none;
  return catalog().pieces(*f, *f == Family::cymbal ? drumSize() : std::nullopt);
}

const Piece* Channel::catalogPiece() const {
  const auto& list = catalogPieces();
  if (list.empty()) return nullptr;
  return &list[static_cast<std::size_t>(std::clamp(piece, 0, static_cast<int>(list.size()) - 1))];
}

std::optional<PieceType> Channel::pieceType() const {
  const auto f = family();
  if (!f) return std::nullopt;
  return PieceType{*f, drumSize()};
}

std::string Channel::pieceTitle(int index) const {
  const auto& list = catalogPieces();
  if (!family() || index < 0 || index >= static_cast<int>(list.size())) return name;
  if (auto s = drumSize(); s && sizeInches(*s)) return sizeTitle(*s) + " " + list[static_cast<std::size_t>(index)].name;
  return list[static_cast<std::size_t>(index)].name;
}

std::optional<std::string> Channel::pieceImage(int index) const {
  const auto& list = catalogPieces();
  const auto f = family();
  if (!f || index < 0 || index >= static_cast<int>(list.size())) return std::nullopt;
  return Catalog::image(list[static_cast<std::size_t>(index)], *f);
}

void Channel::refreshPieceKey() {
  if (const auto* chosen = catalogPiece()) pieceKey = chosen->key;
  else pieceKey.reset();
}

std::optional<Sample> sampleFor(const Channel& channel, Articulation articulation) {
  const auto family = channel.family();
  const auto* piece = channel.catalogPiece();
  if (!family || piece == nullptr) return std::nullopt;
  Sample sample;
  sample.soundFont = piece->key;
  if (piece->wave) {
    sample.wave = true;
    return sample;
  }
  if (auto size = channel.drumSize()) {
    sample.key = sizeNote(*size);
    return sample;
  }
  switch (*family) {
    case Family::hihat: sample.key = hihatKey(articulation).value_or(kHihatClosedKey); break;
    case Family::cymbal: sample.key = 49; break;
    case Family::kick: sample.key = 36; break;
    case Family::snare: sample.key = piece->sideStick ? 37 : 40; break;
    case Family::percussion: sample.key = 54; break;
    default: break;
  }
  return sample;
}

// MARK: kit

Kit::Kit() {
  for (auto category : kCategories) {
    Channel channel(categoryTitle(category), category, defaultPiece(category));
    channel.envelope = Envelope::factoryDefault();
    channel.envelope.enabled = category == Category::kick;
    channel.presetNames = std::map<std::string, std::string>{{presetKindKey(PresetKind::envelope), presets::defaultEnvelopeName}};
    channel.equalizer = kitEqualizer();
    channels.push_back(channel);
  }
  master = Channel("Master", std::nullopt, 0, 1.0);
  master.equalizer = kitEqualizer();
}

Channel& Kit::at(int index) {
  if (index == masterIndex) return master;
  if (index == hihatPedalIndex) {
    if (!hihatPedal) hihatPedal = Channel("HiHat Pedal", Category::hihatPedal);
    return *hihatPedal;
  }
  return channels[static_cast<std::size_t>(std::clamp(index, 0, static_cast<int>(channels.size()) - 1))];
}

Channel Kit::at(int index) const {
  if (index == masterIndex) return master;
  if (index == hihatPedalIndex) return hihatPedal ? *hihatPedal : Channel("HiHat Pedal", Category::hihatPedal);
  return channels[static_cast<std::size_t>(std::clamp(index, 0, static_cast<int>(channels.size()) - 1))];
}

std::string Kit::mapKey(int index) {
  if (index == hihatPedalIndex) return categoryKey(Category::hihatPedal);
  if (index >= 0 && index < static_cast<int>(kCategories.size())) return categoryKey(kCategories[static_cast<std::size_t>(index)]);
  return std::to_string(index);
}

std::vector<int> Kit::mappableIndices() {
  std::vector<int> out;
  for (int i = 0; i < channelCount; ++i) out.push_back(i);
  out.push_back(hihatPedalIndex);
  return out;
}

MapTable Kit::mappings() const {
  MapTable map;
  for (int index : mappableIndices()) {
    const auto channel = at(index);
    if (channel.mappings && !channel.mappings->empty()) map[mapKey(index)] = *channel.mappings;
  }
  return map;
}

void Kit::setMappings(const MapTable& value) {
  auto map = value;
  // Presets de mapa salvos com os nomes antigos dos canais caem no canal novo.
  for (const auto& [old, category] : renamedCategories()) {
    if (map.count(categoryKey(category)) == 0)
      if (auto it = map.find(old); it != map.end()) map[categoryKey(category)] = it->second;
  }
  for (int index : mappableIndices()) {
    auto it = map.find(mapKey(index));
    auto& channel = at(index);
    if (it == map.end()) {
      channel.mappings.reset();
    } else {
      std::vector<Mapping> list(it->second.begin(), it->second.begin() + std::min<std::size_t>(it->second.size(), Mapping::limit));
      channel.mappings = list;
    }
  }
}

std::vector<std::string> Kit::photos() {
  std::vector<std::string> out;
  for (int i = 1; i <= 21; ++i) {
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, "kit-%02d", i);
    out.push_back(buffer);
  }
  return out;
}

std::string Kit::randomPhoto(const std::optional<std::string>& excluding) {
  std::vector<std::string> choices;
  for (const auto& photo : photos()) if (!excluding || photo != *excluding) choices.push_back(photo);
  if (choices.empty()) return photos().front();
  return choices[static_cast<std::size_t>(juce::Random::getSystemRandom().nextInt(static_cast<int>(choices.size())))];
}

std::string Kit::photoForName(const std::string& name) {
  std::uint32_t hash = 2166136261u;
  for (unsigned char byte : name) hash = (hash ^ byte) * 16777619u;
  const auto all = photos();
  return all[hash % all.size()];
}

Kit Kit::migrated() const {
  Kit kit = *this;
  auto fresh = [](Category category) { return Channel(categoryTitle(category), category, defaultPiece(category)); };
  if (kit.channels.size() == 12) {
    auto old = kit.channels;
    // Ordem mais antiga (a segunda caixa era o 3º canal e o Hihat o 4º).
    if (old[3].category == Category::hihat) {
      std::vector<Channel> next{old[0], old[1]};
      next.insert(next.end(), old.begin() + 3, old.begin() + 11);
      next.push_back(old[2]);
      next.push_back(old[11]);
      old = next;
    }
    if (old[7].category == Category::surdo2) {
      std::vector<Channel> next(old.begin(), old.begin() + 10);
      next.push_back(fresh(Category::extra3));
      next.push_back(old[10]);
      next.push_back(old[11]);
      kit.channels = next;
    } else {
      auto surdo2 = fresh(Category::surdo2);
      auto fx1 = old[9];
      if (!old[9].extraFamily || old[9].extraFamily == Family::floortom) {
        surdo2 = old[9];
        surdo2.extraFamily.reset();
        surdo2.size.reset();
        fx1 = fresh(Category::extra3);
      }
      std::vector<Channel> next(old.begin(), old.begin() + 7);
      next.push_back(surdo2);
      next.push_back(old[7]);
      next.push_back(old[8]);
      next.push_back(fx1);
      next.push_back(old[10]);
      next.push_back(old[11]);
      kit.channels = next;
    }
  }
  for (std::size_t index = 0; index < kit.channels.size() && index < kCategories.size(); ++index) kit.channels[index].category = kCategories[index];
  // GM é travado: o kit que usa o GM sempre toca o padrão atual; a sensibilidade de cada nota continua.
  if (kit.mapPresetName == std::string(presets::gmMapName)) {
    const auto saved = kit.mappings();
    MapTable next;
    for (const auto& [name, list] : presets::gmMap()) {
      std::vector<Mapping> rebuilt;
      for (const auto& gm : list) {
        auto map = gm;
        bool found = false;
        for (const auto& [_, mine] : saved) {
          for (const auto& item : mine)
            if (item.sameSource(gm) && item.articulation == gm.articulation) {
              map.velocity = item.velocity;
              found = true;
              break;
            }
          if (found) break;
        }
        rebuilt.push_back(map);
      }
      next[name] = rebuilt;
    }
    kit.setMappings(next);
  }
  // A peça salva pelo arquivo volta para a posição dela na lista atual.
  for (auto& channel : kit.channels) {
    if (channel.pieceKey)
      if (auto it = renamedKeys().find(*channel.pieceKey); it != renamedKeys().end()) channel.pieceKey = it->second;
    if (channel.pieceKey) {
      const auto& list = channel.catalogPieces();
      for (std::size_t i = 0; i < list.size(); ++i)
        if (list[i].key == *channel.pieceKey) {
          channel.piece = static_cast<int>(i);
          break;
        }
    }
  }
  for (auto& channel : kit.channels) if (channel.category) channel.name = categoryTitle(*channel.category);
  if (kit.hihatPedal && kit.hihatPedal->category) kit.hihatPedal->name = categoryTitle(*kit.hihatPedal->category);
  return kit;
}

// MARK: JSON

std::string json(const juce::var& value) { return str(juce::JSON::toString(value, true)); }

std::string newID() { return str(juce::Uuid().toDashedString().toUpperCase()); }

juce::var defaultEqualizer() {
  juce::Array<juce::var> bands;
  auto band = [&](double frequency, int type) {
    bands.add(ObjectWriter().set("type", type).set("frequency", frequency).set("gain", 0.0).set("quality", 0.7071).set("cutStages", 1).done());
  };
  band(80, 1);
  band(250, 2);
  band(1000, 2);
  band(4000, 2);
  band(12000, 3);
  return ObjectWriter().set("enabled", false).set("bands", juce::var(bands)).done();
}

juce::var kitEqualizer() {
  auto equalizer = defaultEqualizer();
  equalizer.getDynamicObject()->setProperty("enabled", true);
  auto* bands = equalizer.getProperty("bands", juce::var()).getArray();
  (*bands)[0].getDynamicObject()->setProperty("cutStages", 2);
  (*bands)[4].getDynamicObject()->setProperty("cutStages", 2);
  return equalizer;
}

juce::var equalizerFrom(const juce::var& value) {
  auto fallback = defaultEqualizer();
  auto* items = value.getProperty("bands", juce::var()).getArray();
  if (!isObject(value) || items == nullptr || items->size() != 5) return fallback;
  juce::Array<juce::var> bands;
  for (int index = 0; index < 5; ++index) {
    const auto base = (*fallback.getProperty("bands", juce::var()).getArray())[index];
    const auto band = (*items)[index];
    if (!isObject(band)) {
      bands.add(base);
      continue;
    }
    bands.add(ObjectWriter()
                  .set("type", std::clamp(integer(band, "type", integer(base, "type", 2)), 0, 4))
                  .set("frequency", std::clamp(number(band, "frequency", number(base, "frequency", 1000)), 20.0, 20000.0))
                  .set("gain", std::clamp(number(band, "gain", 0), -24.0, 24.0))
                  .set("quality", std::clamp(number(band, "quality", 0.7071), 0.1, 12.0))
                  .set("cutStages", std::clamp(integer(band, "cutStages", 1), 1, 8))
                  .done());
  }
  return ObjectWriter().set("enabled", flag(value, "enabled", false)).set("bands", juce::var(bands)).done();
}

juce::var compressorFrom(const juce::var& value) {
  static const std::vector<double> minimum{-60, 1, 1, 5, -24, 0}, maximum{0, 20, 250, 3000, 24, 1}, initial{-18, 4, 10, 160, 0, 1};
  auto values = numbers(value.getProperty("values", juce::var()), initial);
  for (std::size_t i = 0; i < values.size(); ++i) values[i] = std::clamp(values[i], minimum[i], maximum[i]);
  return ObjectWriter()
      .set("enabled", flag(value, "enabled", false))
      .set("values", doubles(values))
      .set("vinylEnabled", flag(value, "vinylEnabled", true))
      .done();
}

juce::var reverbFrom(const juce::var& value) {
  // Antes do Shimmer eram quatro ambientes.
  auto padded = [&](const char* key, double initial) {
    auto list = value.getProperty(key, juce::var());
    if (auto* items = list.getArray(); items != nullptr && items->size() == 4) {
      juce::Array<juce::var> next(*items);
      next.add(initial);
      return juce::var(next);
    }
    return list;
  };
  ObjectWriter writer;
  writer.set("enabled", flag(value, "enabled", false))
      .set("impulse", std::clamp(integer(value, "impulse", 0), 0, 4))
      .set("mixes", doubles(numbers(padded("mixes", 0.5), std::vector<double>(5, 0.2))))
      .set("decays", doubles(numbers(padded("decays", 1), std::vector<double>(5, 1.0))));
  if (has(value, "lowCutHz")) writer.set("lowCutHz", number(value, "lowCutHz", 20));
  if (has(value, "modulation")) writer.set("modulation", number(value, "modulation", 0));
  return writer.done();
}

juce::var delayFrom(const juce::var& value) {
  return ObjectWriter()
      .set("enabled", flag(value, "enabled", false))
      .set("sync", flag(value, "sync", false))
      .set("division", std::clamp(integer(value, "division", 2), 0, 6))
      .set("milliseconds", std::clamp(number(value, "milliseconds", 500), 1.0, 2000.0))
      .set("feedback", std::clamp(number(value, "feedback", 0.35), 0.0, 0.95))
      .set("mix", std::clamp(number(value, "mix", 0.25), 0.0, 1.0))
      .done();
}

juce::var toVar(const Envelope& envelope) {
  ObjectWriter writer;
  writer.set("enabled", envelope.enabled)
      .set("attackMs", envelope.attackMs)
      .set("decayMs", envelope.decayMs)
      .set("sustainDb", envelope.sustainDb)
      .set("sustainTimeMs", envelope.sustainTimeMs)
      .set("releaseMs", envelope.releaseMs);
  if (envelope.pitch) writer.set("pitch", *envelope.pitch);
  return writer.done();
}

Envelope envelopeFrom(const juce::var& value) {
  Envelope fallback;
  if (!isObject(value)) return fallback;
  Envelope envelope;
  envelope.enabled = flag(value, "enabled", fallback.enabled);
  envelope.attackMs = number(value, "attackMs", fallback.attackMs);
  envelope.decayMs = number(value, "decayMs", fallback.decayMs);
  envelope.sustainDb = number(value, "sustainDb", fallback.sustainDb);
  envelope.sustainTimeMs = number(value, "sustainTimeMs", fallback.sustainTimeMs);
  envelope.releaseMs = number(value, "releaseMs", fallback.releaseMs);
  if (has(value, "pitch")) envelope.pitch = std::clamp(number(value, "pitch", 0), -12.0, 12.0);
  return envelope;
}

namespace {

juce::var toVar(const Velocity& velocity) {
  ObjectWriter writer;
  writer.set("mode", velocity.mode)
      .set("userCurve", ints(velocity.userCurve))
      .set("userInputs", ints(velocity.userInputs))
      .set("fixed", velocity.fixed)
      .set("ceiling", velocity.ceiling);
  if (velocity.inverted) writer.set("inverted", *velocity.inverted);
  return writer.done();
}

Velocity velocityFrom(const juce::var& value) {
  Velocity velocity;
  if (!isObject(value)) return velocity;
  velocity.mode = std::clamp(integer(value, "mode", 1), 0, 4);
  velocity.userCurve = integers(value.getProperty("userCurve", juce::var()), velocity.userCurve);
  velocity.userInputs = integers(value.getProperty("userInputs", juce::var()), velocity.userInputs);
  velocity.fixed = integer(value, "fixed", 100);
  velocity.ceiling = std::clamp(integer(value, "ceiling", 127), 1, 127);
  if (has(value, "inverted")) velocity.inverted = flag(value, "inverted", false);
  return velocity;
}

std::optional<Mapping> mappingFrom(const juce::var& value) {
  const auto kind = text(value, "kind");
  if (!isObject(value) || !kind || (*kind != "note" && *kind != "cc")) return std::nullopt;
  Mapping map;
  map.id = text(value, "id").value_or(newID());
  map.cc = *kind == "cc";
  map.number = std::clamp(integer(value, "number", 0), 0, 127);
  map.channel = std::clamp(integer(value, "channel", 0), 0, 16);
  map.velocity = velocityFrom(value.getProperty("velocity", juce::var()));
  if (const auto raw = text(value, "articulation")) {
    for (auto a : {Articulation::normal, Articulation::hihatOpen, Articulation::hihatSemiOpen, Articulation::hihatClosed})
      if (*raw == articulationKey(a)) map.articulation = a;
  }
  return map;
}

juce::var toVar(const Channel& channel) {
  ObjectWriter writer;
  writer.set("name", utf8(channel.name));
  if (channel.category) writer.set("category", categoryKey(*channel.category));
  if (channel.extraFamily) writer.set("extraFamily", familyKey(*channel.extraFamily));
  if (channel.size) writer.set("size", sizeKey(*channel.size));
  writer.set("piece", channel.piece);
  if (channel.pieceKey) writer.set("pieceKey", utf8(*channel.pieceKey));
  writer.set("volume", channel.volume);
  if (channel.pan) writer.set("pan", *channel.pan);
  writer.set("enabled", channel.enabled);
  writer.set("envelope", toVar(channel.envelope));
  if (channel.presetNames) {
    ObjectWriter names;
    for (const auto& [key, value] : *channel.presetNames) names.set(key.c_str(), utf8(value));
    writer.set("presetNames", names.done());
  }
  if (channel.mappings) writer.set("mappings", toVar(*channel.mappings));
  writer.set("equalizer", channel.equalizer).set("compressor", channel.compressor).set("reverb", channel.reverb).set("delay", channel.delay);
  return writer.done();
}

std::optional<Channel> channelFrom(const juce::var& value) {
  const auto name = text(value, "name");
  if (!isObject(value) || !name) return std::nullopt;
  Channel channel(*name, categoryFrom(value.getProperty("category", juce::var())), std::max(0, integer(value, "piece", 0)),
                  number(value, "volume", faderValue(-6)));
  channel.volume = std::clamp(channel.volume, 0.0, 1.0);
  if (const auto family = text(value, "extraFamily")) channel.extraFamily = familyFrom(utf8(*family));
  if (has(value, "size")) channel.size = sizeFrom(value.getProperty("size", juce::var()));
  channel.pieceKey = text(value, "pieceKey");
  if (has(value, "pan")) channel.pan = std::clamp(number(value, "pan", 0), -1.0, 1.0);
  channel.enabled = flag(value, "enabled", true);
  channel.envelope = envelopeFrom(value.getProperty("envelope", juce::var()));
  if (auto* names = value.getProperty("presetNames", juce::var()).getDynamicObject()) {
    std::map<std::string, std::string> list;
    for (const auto& property : names->getProperties())
      if (property.value.isString()) list[str(property.name.toString())] = str(property.value.toString());
    channel.presetNames = list;
  }
  if (value.getProperty("mappings", juce::var()).isArray()) channel.mappings = mappingsFrom(value.getProperty("mappings", juce::var()));
  channel.equalizer = equalizerFrom(value.getProperty("equalizer", juce::var()));
  channel.compressor = compressorFrom(value.getProperty("compressor", juce::var()));
  channel.reverb = reverbFrom(value.getProperty("reverb", juce::var()));
  channel.delay = delayFrom(value.getProperty("delay", juce::var()));
  return channel;
}

}  // namespace

juce::var toVar(const Mapping& mapping) {
  ObjectWriter writer;
  writer.set("id", utf8(mapping.id))
      .set("kind", mapping.cc ? "cc" : "note")
      .set("number", mapping.number)
      .set("channel", mapping.channel)
      .set("velocity", toVar(mapping.velocity));
  if (mapping.articulation) writer.set("articulation", articulationKey(*mapping.articulation));
  return writer.done();
}

juce::var toVar(const std::vector<Mapping>& list) {
  juce::Array<juce::var> items;
  for (const auto& map : list) items.add(toVar(map));
  return juce::var(items);
}

std::vector<Mapping> mappingsFrom(const juce::var& value) {
  std::vector<Mapping> out;
  if (auto* items = value.getArray())
    for (const auto& item : *items)
      if (auto map = mappingFrom(item)) out.push_back(*map);
  return out;
}

juce::var toVar(const MapTable& map) {
  ObjectWriter writer;
  for (const auto& [name, list] : map) writer.set(name.c_str(), toVar(list));
  return writer.done();
}

MapTable mapFrom(const juce::var& value) {
  MapTable map;
  if (auto* object = value.getDynamicObject())
    for (const auto& property : object->getProperties()) map[str(property.name.toString())] = mappingsFrom(property.value);
  return map;
}

juce::var toVar(const Kit& kit) {
  ObjectWriter writer;
  writer.set("presetName", utf8(kit.presetName));
  if (kit.ampDepth) writer.set("ampDepth", *kit.ampDepth);
  if (kit.image) writer.set("image", utf8(*kit.image));
  juce::Array<juce::var> channels;
  for (const auto& channel : kit.channels) channels.add(toVar(channel));
  writer.set("channels", juce::var(channels));
  writer.set("master", toVar(kit.master));
  if (kit.hihatPedal) writer.set("hihatPedal", toVar(*kit.hihatPedal));
  if (kit.mapPresetName) writer.set("mapPresetName", utf8(*kit.mapPresetName));
  return writer.done();
}

std::optional<Kit> kitFrom(const juce::var& value) {
  auto* items = value.getProperty("channels", juce::var()).getArray();
  if (!isObject(value) || items == nullptr) return std::nullopt;
  Kit kit;
  kit.channels.clear();
  for (const auto& item : *items) {
    auto channel = channelFrom(item);
    if (!channel) return std::nullopt;
    kit.channels.push_back(*channel);
  }
  if (auto master = channelFrom(value.getProperty("master", juce::var()))) kit.master = *master;
  else kit.master = Channel("Master", std::nullopt, 0, 1.0);
  kit.master.category.reset();
  kit.presetName = text(value, "presetName").value_or("Default Kit");
  if (has(value, "ampDepth")) kit.ampDepth = integer(value, "ampDepth", 100);
  kit.image = text(value, "image");
  if (auto pedal = channelFrom(value.getProperty("hihatPedal", juce::var()))) kit.hihatPedal = *pedal;
  kit.mapPresetName = text(value, "mapPresetName");
  return kit.migrated();
}

std::map<int, Kit> kitTableFrom(const std::string& textValue) {
  std::map<int, Kit> kits;
  if (textValue.empty()) return kits;
  const auto parsed = juce::JSON::parse(utf8(textValue));
  auto* object = parsed.getDynamicObject();
  if (object == nullptr) return kits;
  for (const auto& property : object->getProperties()) {
    const auto key = property.name.toString();
    if (!key.containsOnly("0123456789") || key.isEmpty()) continue;
    const int module = key.getIntValue();
    const bool timbre = module >= 0 && module <= 9 && module != 6 && module != 7;
    auto kit = kitFrom(property.value);
    if (timbre && kit && kit->channels.size() == static_cast<std::size_t>(Kit::channelCount)) kits[module] = *kit;
  }
  return kits;
}

std::string kitTableText(const std::map<int, Kit>& kits) {
  if (kits.empty()) return {};
  ObjectWriter writer;
  for (const auto& [module, kit] : kits) writer.set(std::to_string(module).c_str(), toVar(kit));
  return json(writer.done());
}

bool sameKit(const Kit& a, const Kit& b) { return json(toVar(a)) == json(toVar(b)); }

// MARK: presets

const char* presetKindKey(PresetKind kind) {
  switch (kind) {
    case PresetKind::envelope: return "envelope";
    case PresetKind::equalizer: return "equalizer";
    case PresetKind::compressor: return "compressor";
    case PresetKind::reverb: return "reverb";
    case PresetKind::delay: return "delay";
    case PresetKind::kit: return "kit";
    case PresetKind::map: return "map";
  }
  return "kit";
}

const char* presetKindTitle(PresetKind kind) {
  switch (kind) {
    case PresetKind::kit: return "Kit";
    case PresetKind::map: return "Map";
    case PresetKind::envelope: return "Envelope";
    case PresetKind::equalizer: return "EQ";
    case PresetKind::compressor: return "Compressor";
    case PresetKind::reverb: return "Reverb";
    case PresetKind::delay: return "Delay";
  }
  return "Kit";
}

namespace {

juce::var toVar(const Preset& preset) {
  ObjectWriter writer;
  writer.set("id", utf8(preset.id)).set("kind", presetKindKey(preset.kind)).set("name", utf8(preset.name));
  if (preset.envelope) writer.set("envelope", toVar(*preset.envelope));
  if (!preset.equalizer.isVoid()) writer.set("equalizer", preset.equalizer);
  if (!preset.compressor.isVoid()) writer.set("compressor", preset.compressor);
  if (!preset.reverb.isVoid()) writer.set("reverb", preset.reverb);
  if (!preset.delay.isVoid()) writer.set("delay", preset.delay);
  if (preset.kit) writer.set("kit", toVar(*preset.kit));
  if (preset.map) writer.set("map", toVar(*preset.map));
  return writer.done();
}

}  // namespace

std::vector<Preset> presetListFrom(const std::string& textValue) {
  std::vector<Preset> out;
  if (textValue.empty()) return out;
  const auto parsed = juce::JSON::parse(utf8(textValue));
  auto* items = parsed.getArray();
  if (items == nullptr) return out;
  const std::array<PresetKind, 7> kinds{PresetKind::envelope, PresetKind::equalizer, PresetKind::compressor, PresetKind::reverb,
                                        PresetKind::delay,    PresetKind::kit,       PresetKind::map};
  for (const auto& item : *items) {
    const auto name = text(item, "name");
    const auto kindText = text(item, "kind");
    if (!name || !kindText) continue;
    std::optional<PresetKind> kind;
    for (auto k : kinds) if (*kindText == presetKindKey(k)) kind = k;
    if (!kind) continue;
    Preset preset;
    preset.id = text(item, "id").value_or(newID());
    preset.kind = *kind;
    preset.name = *name;
    if (has(item, "envelope")) preset.envelope = envelopeFrom(item.getProperty("envelope", juce::var()));
    if (has(item, "equalizer")) preset.equalizer = equalizerFrom(item.getProperty("equalizer", juce::var()));
    if (has(item, "compressor")) preset.compressor = compressorFrom(item.getProperty("compressor", juce::var()));
    if (has(item, "reverb")) preset.reverb = reverbFrom(item.getProperty("reverb", juce::var()));
    if (has(item, "delay")) preset.delay = delayFrom(item.getProperty("delay", juce::var()));
    if (has(item, "kit")) preset.kit = kitFrom(item.getProperty("kit", juce::var()));
    if (isObject(item.getProperty("map", juce::var()))) preset.map = mapFrom(item.getProperty("map", juce::var()));
    // Kits que viraram de fábrica (categoria Bronze) saem da User.
    bool factory = false;
    if (preset.kind == PresetKind::kit)
      for (const auto& kit : presets::factoryKits()) if (sameName(kit.name, preset.name)) factory = true;
    if (!factory) out.push_back(preset);
  }
  return out;
}

std::string presetListText(const std::vector<Preset>& list) {
  if (list.empty()) return {};
  juce::Array<juce::var> items;
  for (const auto& preset : list) items.add(toVar(preset));
  return json(juce::var(items));
}

namespace presets {

const MapTable& gmMap() {
  static const MapTable map = [] {
    int serial = 0;
    auto note = [&serial](int number, int ceiling = 127, std::optional<Articulation> articulation = std::nullopt) {
      ++serial;
      char id[48];
      std::snprintf(id, sizeof id, "00000000-0000-4000-8000-%012d", serial);
      Mapping map;
      map.id = id;
      map.number = number;
      map.velocity.ceiling = ceiling;
      map.articulation = articulation;
      return map;
    };
    MapTable table;
    table["Kick"] = {note(36), note(35)};
    table["Snare 1"] = {note(40), note(38, 40), note(41)};
    table["Hihat"] = {note(42, 127, Articulation::hihatClosed), note(44, 127, Articulation::hihatSemiOpen), note(46, 127, Articulation::hihatOpen)};
    table["Extra 3"] = {note(37)};
    table["FX 2"] = {note(39)};
    table["Tom 1"] = {note(50)};
    table["Tom 2"] = {note(48)};
    table["Tom 3"] = {note(47)};
    table["Surdo 1"] = {note(45)};
    table["Surdo 2"] = {note(43)};
    table["Extra 1"] = {note(49)};
    table["Extra 2"] = {note(51)};
    return table;
  }();
  return map;
}

const Preset& gm() {
  static const Preset preset = [] {
    Preset p;
    p.id = "00000000-0000-4000-8000-0000000000A1";
    p.kind = PresetKind::map;
    p.name = gmMapName;
    p.map = gmMap();
    return p;
  }();
  return preset;
}

const Preset& empty() {
  static const Preset preset = [] {
    Preset p;
    p.id = "00000000-0000-4000-8000-0000000000A2";
    p.kind = PresetKind::map;
    p.name = emptyMapName;
    p.map = MapTable{};
    return p;
  }();
  return preset;
}

const Preset& defaultEnvelope() {
  static const Preset preset = [] {
    Preset p;
    p.id = "00000000-0000-4000-8000-0000000000A3";
    p.kind = PresetKind::envelope;
    p.name = defaultEnvelopeName;
    p.envelope = Envelope::factoryDefault();
    return p;
  }();
  return preset;
}

const std::vector<Preset>& factoryKits() { return sharedFactoryKits(); }

void loadFactoryKits(const juce::File& file) {
  auto& list = sharedFactoryKits();
  list.clear();
  const auto parsed = juce::JSON::parse(file.loadFileAsString());
  auto* items = parsed.getArray();
  if (items == nullptr) return;
  int index = 0;
  for (const auto& item : *items) {
    const auto name = text(item, "name");
    auto kit = kitFrom(item.getProperty("kit", juce::var()));
    if (!name || !kit || kit->channels.size() != static_cast<std::size_t>(Kit::channelCount)) continue;
    if (!kit->image) kit->image = Kit::photoForName(*name);
    Preset preset;
    char id[48];
    std::snprintf(id, sizeof id, "00000000-0000-4000-8000-0000000001%02d", index++);
    preset.id = id;
    preset.kind = PresetKind::kit;
    preset.name = *name;
    preset.kit = kit;
    list.push_back(preset);
  }
}

std::vector<Preset> bronzeMaps() { return {gm()}; }

bool isBuiltIn(const Preset& preset) {
  return preset.id == gm().id || preset.id == empty().id || preset.id == defaultEnvelope().id;
}

std::vector<Preset> builtIns(PresetKind kind) {
  if (kind == PresetKind::map) return {empty()};
  if (kind == PresetKind::envelope) return {defaultEnvelope()};
  return {};
}

bool isReservedName(const std::string& name, PresetKind kind) {
  const auto trimmed = str(utf8(name).trim());
  std::vector<Preset> fixed;
  if (kind == PresetKind::map) fixed = {gm(), empty()};
  else if (kind == PresetKind::kit) fixed = factoryKits();
  else fixed = builtIns(kind);
  for (const auto& preset : fixed) if (sameName(preset.name, trimmed)) return true;
  return false;
}

std::string defaultName(PresetKind kind) { return std::string("Preset - ") + presetKindTitle(kind) + " 001"; }

Kit firstOpenKit() {
  for (const auto& preset : factoryKits()) if (preset.name == firstOpenKitName && preset.kit) return *preset.kit;
  if (!factoryKits().empty() && factoryKits().front().kit) return *factoryKits().front().kit;
  return Kit();
}

}  // namespace presets

double ampGain(double velocity, int depth) {
  const double middle = std::pow(std::clamp(velocity / 127, 0.0, 1.0), 1.6);
  const double amount = depth / 100.0;
  return 1 - amount * (1 - middle);
}

std::string panText(double pan) {
  const int value = static_cast<int>(std::lround(std::clamp(pan, -1.0, 1.0) * 50));
  if (value == 0) return "C";
  return value < 0 ? "L" + std::to_string(-value) : "R" + std::to_string(value);
}

int naturalCompare(const std::string& a, const std::string& b) { return utf8(a).compareNatural(utf8(b), false); }

bool sameName(const std::string& a, const std::string& b) { return utf8(a).equalsIgnoreCase(utf8(b)); }

}  // namespace bk::drummer
