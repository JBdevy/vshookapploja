// Exportar/Importar backup e Export preset/Exportar banco do Bronze Keys desktop: o mesmo ZIP do Mac,
// do iPad e do Android (manifest.json + assets/), porta do BronzePortableBackup.swift e do
// exportBackup/importBackup/importPresetTransfer do BronzeNativeAppModel.swift.

#include "model/AppModel.h"
#include "model/Portable.h"
#include "model/Zip.h"

#include <algorithm>
#include <cmath>

namespace bk {

namespace {

using Var = juce::var;

const char* const kBankIDs[] = {"A", "B", "C", "D", "E", "F"};
/// A sessão guarda os 6 bancos (BronzePortableBackup.bankIDs), mesmo com 4 na tela.
constexpr int kStoredBanks = 6;
const char* const kAndroidViewKeys[] = {"bottomView", "keyboardMidiSlot", "keyboardStyle", "padBankSelections"};
const char* const kNoteNames[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
const char* const kMediaExtensions[] = {"mp3", "wav", "wave", "m4a", "aif", "aiff", "caf", "flac", "aac", "ogg", "opus"};
constexpr const char* kBackupFormat = "bronze-keys";
constexpr const char* kTransferFormat = "bronze-keys-presets";
constexpr const char* kLoopsPlaylistID = "00000000-0000-0000-0000-000000000003";
constexpr std::uint64_t kMaxBackupBytes = 32ull * 1024 * 1024 * 1024;

const std::string kExportNotice =
    "O arquivo salva os 10 m\xC3\xB3" "dulos. Nos celulares (iPhone e Android), os m\xC3\xB3" "dulos 5, 6, 7 e 8 n\xC3\xA3o ser\xC3\xA3o lidos: eles usam s\xC3\xB3 os "
    "m\xC3\xB3" "dulos 1 a 4, o Organ e o Synth.";

Var object() { return Var(new juce::DynamicObject()); }
Var list() { return Var(juce::Array<Var>()); }
Var clone(const Var& value) {
  if (!value.isObject() && !value.isArray()) return value;
  return juce::JSON::parse(juce::JSON::toString(value, true));
}
void put(Var& target, const juce::String& key, const Var& value) {
  if (auto* dynamic = target.getDynamicObject()) dynamic->setProperty(juce::Identifier(key), value);
}
bool isNumber(const Var& value) { return !value.isBool() && (value.isInt() || value.isInt64() || value.isDouble()); }
std::optional<double> number(const Var& owner, const char* key) {
  const auto value = owner.getProperty(key, Var());
  if (!isNumber(value)) return std::nullopt;
  const double result = static_cast<double>(value);
  return std::isfinite(result) ? std::optional<double>(result) : std::nullopt;
}
std::optional<int> integer(const Var& owner, const char* key) {
  const auto value = owner.getProperty(key, Var());
  if (!isNumber(value)) return std::nullopt;
  const double result = static_cast<double>(value);
  if (!std::isfinite(result) || result != std::floor(result)) return std::nullopt;
  return static_cast<int>(result);
}
std::optional<bool> flag(const Var& owner, const char* key) {
  const auto value = owner.getProperty(key, Var());
  return value.isBool() ? std::optional<bool>(static_cast<bool>(value)) : std::nullopt;
}
std::optional<std::string> text(const Var& owner, const char* key) {
  const auto value = owner.getProperty(key, Var());
  return value.isString() ? std::optional<std::string>(value.toString().toStdString()) : std::nullopt;
}
bool startsWith(const std::string& value, const char* prefix) { return value.rfind(prefix, 0) == 0; }
std::string newID() { return juce::Uuid().toDashedString().toUpperCase().toStdString(); }
bool isUuid(const juce::String& value) {
  if (value.length() != 36) return false;
  for (int i = 0; i < 36; ++i) {
    const auto ch = value[i];
    if (i == 8 || i == 13 || i == 18 || i == 23) { if (ch != '-') return false; }
    else if (!juce::CharacterFunctions::isDigit(ch) && !juce::String("abcdefABCDEF").containsChar(ch)) return false;
  }
  return true;
}
/// BronzeUserWorkspace.name: sem \0, sem espaços nas pontas, até 120 caracteres.
std::string cleanName(const juce::String& value, const std::string& fallback, int limit = 120) {
  const auto clean = value.removeCharacters(juce::String::charToString(0)).trim().substring(0, limit);
  return clean.isEmpty() ? fallback : clean.toStdString();
}
bool isFileName(const juce::String& name) {
  return name.isNotEmpty() && name.getNumBytesAsUTF8() <= 240 && name != "." && name != ".." && !name.containsAnyOf("/\\:") &&
         !name.containsAnyOf(juce::String::charToString(0) + "\n\r\t");
}
bool validAssetName(const juce::String& name, bool font) {
  const auto extension = juce::File::createFileWithoutCheckingPath(name).getFileExtension().fromFirstOccurrenceOf(".", false, false).toLowerCase();
  if (font) return extension == "sf2";
  return std::any_of(std::begin(kMediaExtensions), std::end(kMediaExtensions), [&](const char* item) { return extension == item; });
}
std::vector<std::string> split(const std::string& value) {
  std::vector<std::string> parts;
  std::string current;
  for (char ch : value) {
    if (ch == ':') { parts.push_back(current); current.clear(); }
    else current += ch;
  }
  parts.push_back(current);
  return parts;
}
/// BronzeMIDITarget.isPresetScoped.
bool presetScoped(const std::string& target) {
  static const std::set<std::string> global{"tempo", "tap", "click", "transport", "rec", "output", "padLow", "padHigh",
                                            "preset-slot", "bank", "bank-step", "note"};
  return !target.empty() && !global.count(split(target)[0]);
}

/// BronzePortableBackup.midiKeys: alvo do Mac -> chave do web, só os alvos que o Mac tem.
const std::map<std::string, std::string>& midiKeys(int synthControls) {
  static std::map<std::string, std::string> keys;
  static int built = -1;
  if (built == synthControls) return keys;
  built = synthControls;
  keys = {{"tempo:-", "metronome:decrease"}, {"tempo:+", "metronome:increase"}, {"tap", "metronome:tap"}, {"click", "metronome:toggle"},
          {"padLow", "pads:low-cutoff"}, {"padHigh", "pads:high-cutoff"}, {"transport", "track:play"}, {"rec", "track:rec"},
          {"rotary", "module-control:7:rotary:toggle"}, {"bank-step:-1", "bank-step:-1"}, {"bank-step:1", "bank-step:1"}};
  const char* const outputs[] = {"output:music", "output:pads", "output:effects", "metronome:volume", "output:master"};
  for (int i = 0; i < 5; ++i) keys["output:" + std::to_string(i)] = outputs[i];
  const auto effects = portable::processorKeys();
  for (int module = 0; module < layout::moduleCount; ++module) {
    const auto m = std::to_string(module), prefix = "module-control:" + std::to_string(module + 1) + ":";
    keys["fader:" + m] = "module:" + std::to_string(module + 1);
    keys["on:" + m] = "power:" + std::to_string(module + 1);
    keys["solo:" + m] = "solo:" + std::to_string(module + 1);
    const char* const env[] = {"attackMs", "releaseMs", "holdMs", "decayMs"};
    for (int i = 0; i < 4; ++i) keys["env:" + m + ":" + std::to_string(i)] = prefix + env[i];
    const char* const reverb[] = {"reverb:mix", "reverb:decay", "reverb:lowCutHz", "reverb:mod"};
    for (int i = 0; i < 4; ++i) keys["reverb:" + m + ":" + std::to_string(i)] = prefix + reverb[i];
    const char* const delay[] = {"delay:milliseconds", "delay:feedback", "delay:mix"};
    for (int i = 0; i < 3; ++i) keys["delay:" + m + ":" + std::to_string(i)] = prefix + delay[i];
    for (const auto& kind : effects) {
      if (module == 6 && (kind.key == "compressor" || kind.key == "vibes")) continue;  // allowedOnOrgan
      auto raw = kind.key;
      raw[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(raw[0])));
      for (std::size_t i = 0; i < kind.parameters.size(); ++i)
        keys["fx:" + m + ":" + raw + ":" + std::to_string(i)] = prefix + kind.webKey + ":" + kind.parameters[i];
    }
    if (module != 6) {
      keys["arp:" + m + ":gate"] = prefix + "arpeggiator:gate";
      keys["arp:" + m + ":swing"] = prefix + "arpeggiator:swing";
      keys["arp:" + m + ":rate"] = prefix + "arpeggiator:rateMs";
      keys["arp:" + m + ":depth"] = prefix + "arpeggiator:autoFaderDepthDb";
    }
    keys["pulse:" + m + ":rate"] = prefix + "tranceGate:rateMs";
    const char* const pulseNames[] = {"Gate", "Depth", "Attack", "Release", "Swing"};
    const char* const pulseKeys[] = {"gate", "depth", "attackMs", "releaseMs", "swing"};
    for (int i = 0; i < 5; ++i) keys["pulse:" + m + ":" + pulseNames[i]] = prefix + "tranceGate:" + pulseKeys[i];
    if (layout::isSampleModule(module)) {
      for (int i = 0; i < Vocoder::parameterCount; ++i)
        keys["vocoder:" + m + ":" + std::to_string(i)] = prefix + "vocoder:" + Vocoder::keys[static_cast<std::size_t>(i)];
      const char* const tone[] = {"cutoff", "", "cutoffEnvelope:attackMs", "cutoffEnvelope:decayMs", "cutoffEnvelope:sustain",
                                  "cutoffEnvelope:releaseMs", "cutoffEnvelope:depthOctaves"};
      for (int i = 0; i < 7; ++i)
        if (*tone[i] != '\0') keys["tone:" + m + ":" + std::to_string(i)] = prefix + tone[i];
    }
  }
  for (int i = 0; i < 6; ++i) keys["bank:" + std::to_string(i)] = std::string("bank:") + kBankIDs[i];
  for (int i = 0; i < 16; ++i) keys["preset-slot:" + std::to_string(i)] = "preset:" + std::to_string(i + 1);
  for (int i = 0; i < 9; ++i) keys["drawbar:" + std::to_string(i)] = "module-control:7:organ:drawbar:" + std::to_string(i);
  const char* const rotaryNames[] = {"Slow", "Fast", "Acceleration", "Depth"};
  const char* const rotaryKeys[] = {"slowHz", "fastHz", "rampSeconds", "depth"};
  for (int i = 0; i < 4; ++i) keys[std::string("rotaryParam:0:") + rotaryNames[i]] = std::string("module-control:7:rotary:") + rotaryKeys[i];
  for (int i = 0; i < synthControls; ++i) keys["catsynth:" + std::to_string(i)] = "module-control:8:synth:cat" + std::to_string(i);
  return keys;
}

/// "remap:A:3:module-control:1:attackMs" -> "module-control:1:attackMs".
std::optional<std::string> remapBase(const std::string& key) {
  if (!startsWith(key, "remap:")) return std::nullopt;
  int colons = 0;
  for (std::size_t i = 0; i < key.size(); ++i)
    if (key[i] == ':' && ++colons == 3) return key.substr(i + 1);
  return std::nullopt;
}

/// O backup lido: o manifest validado e o índice do ZIP.
struct PortableArchive {
  zip::Reader reader;
  Var state, banks;
  std::map<std::string, std::pair<std::string, std::string>> assets;  // id -> (caminho no ZIP, nome do arquivo)
  std::optional<std::string> transferKind;
  Var playlistLibrary;

  /// Os módulos de um preset que o desktop lê (os 10).
  static Var readableModules(const Var& row) {
    const auto modules = row.getProperty("modules", Var());
    return modules.isArray() ? modules : list();
  }
  static std::vector<std::string> rowSounds(const Var& row) {
    std::vector<std::string> result;
    if (auto* modules = readableModules(row).getArray())
      for (const auto& module : *modules) {
        const auto id = text(module, "timbreId");
        if (id && (startsWith(*id, "fixed:") || startsWith(*id, "user:")) && std::find(result.begin(), result.end(), *id) == result.end())
          result.push_back(*id);
      }
    return result;
  }
  std::set<std::string> soundIDs() const {
    std::set<std::string> ids;
    if (auto* object = banks.getDynamicObject())
      for (const auto& bank : object->getProperties())
        if (auto* rows = bank.value.getProperty("presets", Var()).getArray())
          for (const auto& row : *rows)
            for (const auto& id : rowSounds(row)) ids.insert(id);
    if (auto* favorites = state.getProperty("moduleFavorites", Var()).getArray())
      for (const auto& favorite : *favorites) {
        const auto id = text(favorite.getProperty("module", Var()), "timbreId");
        if (id && (startsWith(*id, "fixed:") || startsWith(*id, "user:"))) ids.insert(*id);
      }
    if (auto* favorites = state.getProperty("presetFavorites", Var()).getArray())
      for (const auto& favorite : *favorites)
        for (const auto& id : rowSounds(favorite)) ids.insert(id);
    return ids;
  }
  Var transferRows() const {
    const auto rows = banks.getProperty("A", Var()).getProperty("presets", Var());
    return rows.isArray() ? rows : list();
  }
  bool usesExtraModules() const { return false; }  // o desktop lê os 10 módulos
};

bool validModulesCount(const Var& row) {
  const auto modules = row.getProperty("modules", Var());
  return modules.isArray() && (modules.size() == 0 || modules.size() == 8 || modules.size() == layout::moduleCount);
}

/// PlaylistLibrary.validate do Mac.
bool validPlaylistLibrary(const Var& library, const std::map<std::string, std::pair<std::string, std::string>>& assets) {
  if (!library.isObject()) return false;
  std::set<std::string> allIDs{"all"};
  auto check = [&](const Var& row) {
    const auto id = text(row, "id"), name = text(row, "name");
    if (!id || !name || id->empty() || id->size() > 120) return false;
    for (unsigned char ch : *id)
      if (!std::isalnum(ch) && ch != '-' && ch != '_') return false;
    if (!allIDs.insert(*id).second) return false;
    const auto trimmed = juce::String::fromUTF8(name->c_str()).trim();
    return trimmed.isNotEmpty() && juce::String::fromUTF8(name->c_str()).length() <= 240;
  };
  const auto tracks = library.getProperty("tracks", Var()), playlists = library.getProperty("playlists", Var());
  const auto blocks = library.getProperty("blocks", Var()), layouts = library.getProperty("layouts", Var());
  if (!tracks.isArray() || !playlists.isArray() || !blocks.isArray() || !(layouts.isObject() || layouts.isVoid())) return false;
  if (tracks.size() > 10000 || playlists.size() > 256 || blocks.size() > 2000) return false;
  std::set<std::string> files;
  for (const auto& row : *tracks.getArray()) {
    if (!check(row)) return false;
    const auto id = *text(row, "id");
    const auto asset = assets.find("track:" + id);
    if (asset == assets.end() || text(row, "fileName").value_or("\x01") != asset->second.second) return false;
    files.insert(id);
  }
  std::map<std::string, std::set<std::string>> members{{"all", files}};
  for (const auto& row : *playlists.getArray()) {
    if (!check(row)) return false;
    const auto kind = text(row, "kind").value_or("");
    const auto ids = row.getProperty("trackIds", Var());
    if ((kind != "normal" && kind != "loop") || !ids.isArray() || ids.size() > 2000) return false;
    std::set<std::string> set;
    for (const auto& id : *ids.getArray()) {
      if (!files.count(id.toString().toStdString())) return false;
      set.insert(id.toString().toStdString());
    }
    members[*text(row, "id")] = set;
  }
  for (const auto& row : *blocks.getArray()) {
    if (!check(row)) return false;
    const auto scope = text(row, "scopeId").value_or("");
    if (!members.count(scope) || !integer(row, "sequence")) return false;
    members[scope].insert(*text(row, "id"));
  }
  if (auto* object = layouts.getDynamicObject())
    for (const auto& layoutEntry : object->getProperties()) {
      const auto scope = layoutEntry.name.toString().toStdString();
      const auto valid = members.find(scope);
      if (valid == members.end() || !layoutEntry.value.isArray() || layoutEntry.value.size() > 10000) return false;
      std::set<std::string> seen;
      for (const auto& id : *layoutEntry.value.getArray()) {
        const auto value = id.toString().toStdString();
        if (!valid->second.count(value) || !seen.insert(value).second) return false;
      }
    }
  return true;
}

/// BronzePortableBackup(url:): lê e confere o manifest. Vazio (com o motivo) quando o arquivo não serve.
std::unique_ptr<PortableArchive> readArchive(const juce::File& file, std::string& error) {
  auto archive = std::make_unique<PortableArchive>();
  const std::string invalid = "O arquivo n\xC3\xA3o \xC3\xA9 um backup v\xC3\xA1lido do Bronze Keys.";
  if (!archive->reader.open(file)) { error = invalid; return nullptr; }
  const auto& entries = archive->reader.entries();
  std::uint64_t total = 0;
  if (entries.size() > 4096) { error = invalid; return nullptr; }
  for (const auto& entry : entries) {
    total += entry.second.size;
    if (total > kMaxBackupBytes) { error = invalid; return nullptr; }
  }
  const auto* meta = archive->reader.find("manifest.json");
  if (meta == nullptr) { error = invalid; return nullptr; }
  const auto data = archive->reader.read(*meta, 32ull * 1024 * 1024);
  if (!data) { error = invalid; return nullptr; }
  const auto manifest = juce::JSON::parse(juce::String::fromUTF8(static_cast<const char*>(data->getData()), static_cast<int>(data->getSize())));
  const auto assets = manifest.getProperty("assets", Var());
  if (!manifest.isObject() || integer(manifest, "version").value_or(0) != 1 || !assets.isObject()) { error = invalid; return nullptr; }
  for (const auto& asset : assets.getDynamicObject()->getProperties()) {
    const auto id = asset.name.toString().toStdString();
    const auto path = text(asset.value, "path"), name = text(asset.value, "name");
    if (!path || !name || !startsWith(*path, "assets/") || archive->reader.find(*path) == nullptr) { error = invalid; return nullptr; }
    const auto fileName = juce::String::fromUTF8(name->c_str());
    if (!isFileName(fileName) || !validAssetName(fileName, startsWith(id, "user:")) ||
        !(startsWith(id, "user:") || startsWith(id, "fx:") || startsWith(id, "track:"))) { error = invalid; return nullptr; }
    archive->assets[id] = {*path, *name};
  }
  const auto format = text(manifest, "format").value_or("");
  if (format == kTransferFormat) {
    const auto kind = text(manifest, "kind").value_or("");
    const auto rows = manifest.getProperty("presets", Var());
    if (!rows.isArray() || !((kind == "preset" && rows.size() == 1) || (kind == "bank" && rows.size() == 16))) { error = invalid; return nullptr; }
    for (const auto& row : *rows.getArray())
      if (!validModulesCount(row)) { error = invalid; return nullptr; }
    for (const auto& asset : archive->assets)
      if (!startsWith(asset.first, "user:")) { error = invalid; return nullptr; }
    auto bank = manifest.getProperty("bank", Var()).isObject() ? clone(manifest.getProperty("bank", Var())) : object();
    put(bank, "presets", rows);
    archive->banks = object();
    put(archive->banks, "A", bank);
    archive->state = object();
    archive->transferKind = kind;
  } else {
    const auto state = manifest.getProperty("state", Var());
    const auto banks = state.getProperty("banks", Var());
    if (format != kBackupFormat || !state.isObject() || !banks.isObject() || banks.getDynamicObject()->getProperties().isEmpty()) {
      error = invalid;
      return nullptr;
    }
    for (const auto& bank : banks.getDynamicObject()->getProperties()) {
      const auto id = bank.name.toString();
      if (!juce::StringArray(kBankIDs, 6).contains(id)) { error = invalid; return nullptr; }
      const auto rows = bank.value.getProperty("presets", Var());
      if (!rows.isArray() || rows.size() != 16) { error = invalid; return nullptr; }
      for (const auto& row : *rows.getArray())
        if (!validModulesCount(row)) { error = invalid; return nullptr; }
    }
    archive->state = state;
    archive->banks = banks;
  }
  archive->playlistLibrary = archive->state.getProperty("playlistLibrary", Var());
  std::set<std::string> songs;
  if (archive->playlistLibrary.isObject()) {
    if (!validPlaylistLibrary(archive->playlistLibrary, archive->assets)) { error = invalid; return nullptr; }
    if (auto* tracks = archive->playlistLibrary.getProperty("tracks", Var()).getArray())
      for (const auto& track : *tracks) songs.insert("track:" + text(track, "id").value_or(""));
  } else if (!archive->playlistLibrary.isVoid()) {
    error = invalid;
    return nullptr;
  }
  std::set<std::string> trackAssets;
  for (const auto& asset : archive->assets)
    if (startsWith(asset.first, "track:")) trackAssets.insert(asset.first);
  if (trackAssets != songs) { error = invalid; return nullptr; }
  for (const auto& song : songs) {
    const auto* entry = archive->reader.find(archive->assets[song].first);
    if (entry == nullptr || entry->size == 0) { error = invalid; return nullptr; }
  }
  return archive;
}

/// O mapeamento do Mac no formato do web (ccMappings, ccMappingSources, ccMappingOptions).
void addMapping(Var& numbers, Var& sources, Var& options, const Var& mapping, const std::string& key) {
  put(numbers, key, static_cast<int>(mapping.getProperty("controller", 0)));
  const int channel = static_cast<int>(mapping.getProperty("channel", 0));
  if (channel > 0) {
    auto source = object();
    put(source, "channel", channel);
    const auto device = mapping.getProperty("device", "").toString();
    put(source, "device", device.isEmpty() ? Var() : Var(device));
    if (mapping.hasProperty("bankMSB")) {
      put(source, "bankMSB", static_cast<int>(mapping.getProperty("bankMSB", 0)));
      put(source, "bankLSB", static_cast<int>(mapping.getProperty("bankLSB", 0)));
    }
    put(sources, key, source);
  }
  auto option = object();
  put(option, "minimumPercent", static_cast<double>(mapping.getProperty("minimum", 0.0)) * 100);
  put(option, "maximumPercent", static_cast<double>(mapping.getProperty("maximum", 1.0)) * 100);
  put(option, "inverted", static_cast<bool>(mapping.getProperty("inverted", false)));
  if (static_cast<bool>(mapping.getProperty("program", false))) put(option, "program", true);
  if (static_cast<bool>(mapping.getProperty("note", false))) put(option, "note", true);
  put(options, key, option);
}

/// Espaço livre para gravar `size` bytes e ainda a sessão.
bool hasSpace(const juce::File& directory, std::uint64_t size) {
  const auto free = directory.getBytesFreeOnVolume();
  return free <= 0 || static_cast<std::uint64_t>(free) >= size + 4ull * 1024 * 1024;
}

std::string transferFileName(bool bank, const std::string& name) {
  auto clean = juce::String::fromUTF8(name.c_str());
  for (const char* bad : {"\\", "/", ":", "*", "?", "\"", "<", ">", "|", "\n", "\r", "\t"}) clean = clean.replace(bad, " ");
  juce::StringArray words;
  words.addTokens(clean, " ", "");
  words.removeEmptyStrings();
  clean = words.joinIntoString(" ").substring(0, 60);
  return std::string(bank ? "Banco " : "Preset ") + (clean.isEmpty() ? std::string("Bronze Keys") : clean.toStdString()) + ".zip";
}

}  // namespace

// MARK: trabalho em segundo plano

struct AppModel::BackupWork final : public juce::Thread {
  enum class Kind { exportBackup, exportTransfer, importBackup, importTransfer };
  enum class Stage { working, downloading, finished };

  BackupWork() : juce::Thread("Bronze Keys backup") {}
  ~BackupWork() override { stopThread(30000); }
  void run() override {
    if (job) job(*this);
    done = true;
  }

  Kind kind = Kind::exportBackup;
  Stage stage = Stage::working;
  std::function<void(BackupWork&)> job;
  std::atomic<bool> done{false};
  std::string error;
  // exportação
  juce::File output;
  juce::MemoryBlock manifest;
  std::vector<std::pair<std::string, juce::File>> sources;
  // importação
  juce::File source;
  std::unique_ptr<PortableArchive> archive;
  std::map<std::string, std::string> installed, soundKeys, effectKeys, trackKeys, failures;
  std::set<std::string> skippedEffects;
  std::vector<juce::File> created;
  std::vector<std::string> downloads;  // ids do catálogo que entraram na fila de download
  juce::File soundFonts, media;
  // Import preset/banco
  bool bank = false;
  int index = 0;
  std::vector<std::optional<std::string>> reasons;
  std::set<std::string> needed;
};

namespace {

/// installedKeys: os timbres do arquivo que já estão neste computador.
std::map<std::string, std::string> installedKeys(const PortableArchive& archive, const Var& catalogDownloads, const juce::File& soundFonts) {
  std::map<std::string, std::string> keys;
  if (auto* downloads = catalogDownloads.getDynamicObject())
    for (const auto& item : downloads->getProperties()) {
      const auto key = item.value.toString();
      if (soundFonts.getChildFile(key).existsAsFile()) keys["fixed:" + item.name.toString().toStdString()] = key.toStdString();
    }
  for (const auto& id : archive.soundIDs()) {
    if (!startsWith(id, "user:")) continue;
    const auto asset = archive.assets.find(id);
    if (asset == archive.assets.end()) continue;
    const auto key = id.substr(5) + "/" + asset->second.second;
    if (soundFonts.getChildFile(juce::String::fromUTF8(key.c_str())).existsAsFile()) keys[id] = key;
  }
  return keys;
}

/// extractAsset: grava o arquivo do ZIP na pasta dos SF2 (user:) ou das mídias (fx:, track:) e devolve a chave.
std::optional<std::string> extractAsset(const PortableArchive& archive, const std::string& id, const juce::File& soundFonts,
                                        const juce::File& media, std::vector<juce::File>& created, bool& outOfSpace) {
  outOfSpace = false;
  const auto asset = archive.assets.find(id);
  if (asset == archive.assets.end()) return std::nullopt;
  const auto* entry = archive.reader.find(asset->second.first);
  if (entry == nullptr) return std::nullopt;
  const bool font = startsWith(id, "user:");
  const auto folderName = juce::String::fromUTF8(id.substr(std::min<std::size_t>(5, id.size())).c_str());
  const auto root = font ? soundFonts : media;
  // O SF2 do usuário volta com a mesma pasta (o mesmo id) quando ela ainda não existe aqui.
  const bool reuse = font && isUuid(folderName) && !root.getChildFile(folderName).exists();
  const auto folder = root.getChildFile(reuse ? folderName : juce::Uuid().toDashedString().toUpperCase());
  const auto name = juce::String::fromUTF8(asset->second.second.c_str());
  if (!folder.createDirectory()) return std::nullopt;
  if (!hasSpace(folder, entry->size)) {
    folder.deleteRecursively();
    outOfSpace = true;
    return std::nullopt;
  }
  if (!archive.reader.extract(*entry, folder.getChildFile(name))) {
    outOfSpace = !hasSpace(folder, 0);
    folder.deleteRecursively();
    return std::nullopt;
  }
  created.push_back(folder);
  return (folder.getFileName() + "/" + name).toStdString();
}

}  // namespace

std::optional<AppModel::ReadyExport> AppModel::takeReadyExport() {
  auto ready = readyExport_;
  readyExport_.reset();
  return ready;
}

void AppModel::finishExport(const juce::File& file) {
  // A pasta com UUID foi criada só para esta exportação.
  if (file.getParentDirectory().getParentDirectory().getFileName() == "BronzeKeysExport") file.getParentDirectory().deleteRecursively();
  scheduleSave();
}

// MARK: Exportar backup

void AppModel::exportBackup(const juce::var& computerState) {
  if (!persistenceAvailable_ || backupWork_ || applying_ || importingMedia_ || loadingFXBank_) return;
  storeActivePreset();
  saveNow();
  const auto soundFonts = soundFontDirectory(), media = userMediaDirectory();
  const auto space = session_.getProperty("workspace", Var());
  std::map<std::string, std::string> catalog;  // chave do arquivo -> "fixed:id"
  if (auto* downloads = space.getProperty("catalogDownloads", Var()).getDynamicObject())
    for (const auto& item : downloads->getProperties()) catalog[item.value.toString().toStdString()] = "fixed:" + item.name.toString().toStdString();
  auto work = std::make_shared<BackupWork>();
  work->kind = BackupWork::Kind::exportBackup;
  Var assets = object();
  std::string failure;
  auto addAsset = [&](const std::string& id, const juce::File& file) {
    if (assets.hasProperty(juce::Identifier(juce::String(id)))) return true;
    if (!isFileName(file.getFileName()) || !file.existsAsFile()) return false;
    const auto path = "assets/" + std::to_string(work->sources.size()) + file.getFileExtension().toLowerCase().toStdString();
    work->sources.push_back({path, file});
    auto row = object();
    put(row, "path", juce::String(path));
    put(row, "name", file.getFileName());
    put(assets, id, row);
    return true;
  };
  // Módulo no formato portátil, com o timbre (da biblioteca ou SF2 do User, que vai junto no ZIP).
  auto moduleRow = [&](const Var& module, int index, bool& ok) {
    auto row = portable::portableModule(module, index, synthCatalog_.bankRevision);
    const auto key = module.getProperty("soundFontKey", Var());
    if (key.isString() && key.toString().isNotEmpty()) {
      const auto file = soundFonts.getChildFile(key.toString());
      const auto found = catalog.find(key.toString().toStdString());
      const auto ref = found != catalog.end() ? found->second : "user:" + file.getParentDirectory().getFileName().toStdString();
      put(row, "timbreId", juce::String(ref));
      put(row, "timbreName", file.getFileNameWithoutExtension());
      if (found == catalog.end() && !addAsset(ref, file)) ok = false;
    }
    return row;
  };
  auto moduleRows = [&](const Var& modules, bool& ok) {
    auto rows = list();
    if (auto* items = modules.getArray())
      for (int i = 0; i < items->size(); ++i) rows.getArray()->add(moduleRow(items->getReference(i), i, ok));
    return rows;
  };
  // MIDI: os mapeamentos do Mac nas chaves do web, mais os do Android que o Mac não usa.
  Var android = object();
  {
    const auto raw = space.getProperty("portableAndroidSettings", Var());
    juce::MemoryOutputStream decoded;
    if (raw.isString() && juce::Base64::convertFromBase64(decoded, raw.toString())) {
      const auto parsed = juce::JSON::parse(decoded.toString());
      if (parsed.isObject()) android = parsed;
    }
  }
  Var numbers = android.getProperty("ccMappings", Var()).isObject() ? clone(android.getProperty("ccMappings", Var())) : object();
  Var sources = android.getProperty("ccMappingSources", Var()).isObject() ? clone(android.getProperty("ccMappingSources", Var())) : object();
  Var options = android.getProperty("ccMappingOptions", Var()).isObject() ? clone(android.getProperty("ccMappingOptions", Var())) : object();
  const auto& keys = midiKeys(static_cast<int>(synthCatalog_.controls.size()));
  std::map<std::string, std::string> remapKeys;
  for (const auto& item : keys)
    if (presetScoped(item.first) && !startsWith(item.first, "fader:")) remapKeys.insert(item);
  const auto midi = space.getProperty("midi", Var());
  if (auto* controls = midi.getProperty("controls", Var()).getDynamicObject())
    for (const auto& item : controls->getProperties()) {
      const auto found = keys.find(item.name.toString().toStdString());
      if (found != keys.end()) addMapping(numbers, sources, options, item.value, found->second);
    }
  if (auto* notes = midi.getProperty("notes", Var()).getArray())
    for (const auto& note : *notes) {
      const int kind = static_cast<int>(note.getProperty("kind", 0)), bank = static_cast<int>(note.getProperty("bank", 0));
      const int item = std::clamp(static_cast<int>(note.getProperty("item", 0)), 0, 11);
      const auto key = kind == 1 ? std::string("pad:") + (bank == 0 ? "A" : "B") + ":" + kNoteNames[item]
                                 : "effect:" + std::to_string(bank + 1) + ":" + std::to_string(item + 1);
      put(numbers, key, static_cast<int>(note.getProperty("note", 0)));
    }
  bool ok = true;
  auto banks = object();
  const auto& presets = presetsArray();
  for (int b = 0; b < kStoredBanks; ++b) {
    const std::string id = kBankIDs[b];
    auto rows = list();
    for (int s = 0; s < layout::slotsPerBank; ++s) {
      const auto& slot = presets.getReference(b * layout::slotsPerBank + s);
      auto row = object();
      put(row, "name", slot.getProperty("name", "Empty"));
      put(row, "colorIndex", static_cast<int>(slot.getProperty("color", 0)));
      put(row, "modules", moduleRows(slot.getProperty("modules", Var()), ok));
      const auto mappings = slot.getProperty("faderMappings", Var());
      if (auto* object = mappings.getDynamicObject()) {
        put(row, "appleFaders", clone(mappings));
        for (int n = 0; n < layout::moduleCount; ++n) {
          const auto mapping = mappings.getProperty(juce::Identifier("fader:" + juce::String(n)), Var());
          if (mapping.isObject())
            addMapping(numbers, sources, options, mapping, "module-bank:" + id + ":" + std::to_string(s + 1) + ":" + std::to_string(n + 1));
        }
        for (const auto& item : object->getProperties()) {
          const auto found = remapKeys.find(item.name.toString().toStdString());
          if (found != remapKeys.end()) addMapping(numbers, sources, options, item.value, "remap:" + id + ":" + std::to_string(s + 1) + ":" + found->second);
        }
      }
      rows.getArray()->add(row);
    }
    auto bankRow = object();
    put(bankRow, "name", juce::String(presetBankName(b)));
    static const char* const modes[] = {"default", "master", "bank2"};
    put(bankRow, "faderMode", juce::String(modes[bankFaderMode(b)]));
    auto volumes = list();
    for (double volume : bankVolumes(b)) volumes.getArray()->add(portable::gainDecibels(volume));
    put(bankRow, "masterVolumes", volumes);
    put(bankRow, "presets", rows);
    if (activePreset_ && *activePreset_ / layout::slotsPerBank == b) put(bankRow, "selectedPreset", *activePreset_ % layout::slotsPerBank + 1);
    put(banks, id, bankRow);
  }
  // Pads - Efects: nomes, pads e os arquivos de áudio importados.
  auto fxNames = object(), fxPads = object();
  const auto fxBanks = fxBanksValue();
  if (auto* items = fxBanks.getArray())
    for (int b = 0; b < items->size(); ++b) {
      const auto id = std::to_string(b + 1);
      const auto& entry = items->getReference(b);
      put(fxNames, id, entry.getProperty("name", ""));
      auto pads = list();
      if (auto* padList = entry.getProperty("pads", Var()).getArray())
        for (int i = 0; i < padList->size(); ++i) {
          const auto& pad = padList->getReference(i);
          const auto key = pad.getProperty("key", Var());
          if (key.isString() && key.toString().isNotEmpty() && !addAsset("fx:" + id + ":" + std::to_string(i + 1), media.getChildFile(key.toString()))) ok = false;
          auto row = object();
          put(row, "name", pad.getProperty("name", ""));
          put(row, "triggerMode", pad.getProperty("triggerMode", "toggle"));
          put(row, "gateRelease", pad.getProperty("gateRelease", "infinite"));
          put(row, "volumeDb", static_cast<double>(pad.getProperty("gainDb", 0.0)));
          put(row, "colorIndex", static_cast<int>(pad.getProperty("color", 0)));
          pads.getArray()->add(row);
        }
      put(fxPads, id, pads);
    }
  auto organ = portable::portableModule(session_.getProperty("modules", Var())[6], 6, synthCatalog_.bankRevision).getProperty("settings", Var());
  if (!organ.isObject()) organ = object();
  {
    auto raw = object();
    put(raw, "drawbars", clone(session_.getProperty("organDrawbars", list())));
    put(raw, "cabinetEnabled", organCabinetEnabled());
    auto lower = list();
    for (int value : organDrawbars(true)) lower.getArray()->add(value);
    put(raw, "lowerDrawbars", lower);
    put(raw, "upperInput", static_cast<int>(session_.getProperty("organUpperInput", -2)));
    put(raw, "lowerInput", static_cast<int>(session_.getProperty("organLowerInput", -2)));
    put(organ, "organ", raw);
    const auto rotary = organRotary();
    auto rotaryRow = object();
    static const char* const speeds[] = {"brake", "slow", "fast"};
    put(rotaryRow, "speed", juce::String(speeds[std::clamp(rotary.speed, 0, 2)]));
    put(rotaryRow, "slowHz", rotary.slowHz);
    put(rotaryRow, "fastHz", rotary.fastHz);
    put(rotaryRow, "rampSeconds", rotary.rampSeconds);
    put(rotaryRow, "depth", rotary.depth * 100);
    put(rotaryRow, "cabinetEnabled", organCabinetEnabled());
    put(organ, "rotary", rotaryRow);
  }
  auto state = object();
  put(state, "version", 1);
  put(state, "activeBank", juce::String(kBankIDs[presetBank_]));
  put(state, "banks", banks);
  put(state, "organModuleSettings", organ);
  put(state, "effectBankNames", fxNames);
  put(state, "effectPads", fxPads);
  put(state, "activeEffectBank", juce::String(fxBank() + 1));
  for (const char* key : kAndroidViewKeys)
    if (android.hasProperty(key)) put(state, key, android.getProperty(key, Var()));
  put(state, "ccMappings", numbers);
  put(state, "ccMappingSources", sources);
  put(state, "ccMappingOptions", options);
  put(state, "presetCompatibilityMode", compatibilityMode());
  put(state, "appleMidi", midi.isObject() ? clone(midi) : object());
  {
    const auto view = moduleView();
    auto row = object();
    put(row, "keyRange", view.keyRange);
    put(row, "octave", view.octave);
    put(row, "hold", view.hold);
    put(row, "modulation", view.modulation);
    put(state, "moduleView", row);
  }
  // Músicas: a biblioteca inteira (menos My Record e Loops), as playlists, os blocos e a ordem.
  {
    std::vector<Var> library;
    std::set<std::string> seen;
    auto take = [&](const Var& tracks) {
      if (auto* items = tracks.getArray())
        for (const auto& track : *items)
          if (seen.insert(track.getProperty("key", "").toString().toStdString()).second) library.push_back(track);
    };
    take(space.getProperty("libraryTracks", Var()));
    auto fixed = [](const juce::String& id) { return id == myRecordPlaylistID || id == kLoopsPlaylistID; };
    if (auto* lists = space.getProperty("playlists", Var()).getArray())
      for (const auto& playlist : *lists)
        if (!fixed(playlist.getProperty("id", "").toString())) take(playlist.getProperty("tracks", Var()));
    std::map<std::string, std::string> fileIDs;
    auto tracks = list();
    for (const auto& track : library) {
      const auto key = track.getProperty("key", "").toString();
      const auto id = track.getProperty("id", "").toString();
      fileIDs[key.toStdString()] = id.toStdString();
      if (!addAsset("track:" + id.toStdString(), media.getChildFile(key))) ok = false;
      auto row = object();
      put(row, "id", id);
      put(row, "name", track.getProperty("name", ""));
      put(row, "fileName", key.fromLastOccurrenceOf("/", false, false));
      tracks.getArray()->add(row);
    }
    auto playlists = list();
    std::map<std::string, std::vector<Var>> rowsByScope{{"all", library}};
    if (auto* lists = space.getProperty("playlists", Var()).getArray())
      for (const auto& playlist : *lists) {
        const auto id = playlist.getProperty("id", "").toString();
        if (fixed(id)) continue;
        auto ids = list();
        std::vector<Var> members;
        if (auto* items = playlist.getProperty("tracks", Var()).getArray())
          for (const auto& track : *items) {
            members.push_back(track);
            const auto found = fileIDs.find(track.getProperty("key", "").toString().toStdString());
            if (found != fileIDs.end()) ids.getArray()->add(juce::String(found->second));
          }
        rowsByScope[id.toStdString()] = members;
        auto row = object();
        put(row, "id", id);
        put(row, "name", playlist.getProperty("name", ""));
        put(row, "kind", static_cast<bool>(playlist.getProperty("isLoop", false)) ? "loop" : "normal");
        put(row, "trackIds", ids);
        put(row, "autoAdvance", static_cast<bool>(playlist.getProperty("autoAdvance", false)));
        put(row, "repeatEnabled", static_cast<bool>(playlist.getProperty("repeatEnabled", false)));
        put(row, "numerator", static_cast<int>(playlist.getProperty("numerator", 4)));
        put(row, "denominator", static_cast<int>(playlist.getProperty("denominator", 4)));
        playlists.getArray()->add(row);
      }
    const auto sidebar = space.getProperty("playlistSidebar", Var());
    auto blocks = list();
    if (auto* items = sidebar.getProperty("blocks", Var()).getArray())
      for (int i = 0; i < items->size(); ++i) {
        const auto& block = items->getReference(i);
        const auto scope = block.getProperty("scope", "").toString();
        if (!rowsByScope.count(scope.toStdString())) continue;
        auto row = object();
        put(row, "id", block.getProperty("id", ""));
        put(row, "name", block.getProperty("name", ""));
        put(row, "scopeId", scope);
        put(row, "sequence", i);
        blocks.getArray()->add(row);
      }
    auto layouts = object();
    if (auto* order = sidebar.getProperty("order", Var()).getDynamicObject())
      for (const auto& entry : order->getProperties()) {
        const auto scope = entry.name.toString().toStdString();
        const auto members = rowsByScope.find(scope);
        if (members == rowsByScope.end()) continue;
        std::map<std::string, std::string> ids;
        for (const auto& block : *blocks.getArray())
          if (block.getProperty("scopeId", "").toString().toStdString() == scope)
            ids[block.getProperty("id", "").toString().toStdString()] = block.getProperty("id", "").toString().toStdString();
        for (const auto& row : members->second) {
          const auto found = fileIDs.find(row.getProperty("key", "").toString().toStdString());
          if (found != fileIDs.end()) ids[row.getProperty("id", "").toString().toStdString()] = found->second;
        }
        auto ordered = list();
        std::set<std::string> used;
        if (auto* items = entry.value.getArray())
          for (const auto& item : *items) {
            const auto found = ids.find(item.toString().toStdString());
            if (found != ids.end() && used.insert(found->second).second) ordered.getArray()->add(juce::String(found->second));
          }
        put(layouts, juce::String(scope), ordered);
      }
    auto playlistLibrary = object();
    put(playlistLibrary, "tracks", tracks);
    put(playlistLibrary, "playlists", playlists);
    put(playlistLibrary, "blocks", blocks);
    put(playlistLibrary, "layouts", layouts);
    put(state, "playlistLibrary", playlistLibrary);
    // A playlist escolhida, o Auto, o Repeat e a música.
    const auto selected = space.getProperty("selectedPlaylist", "").toString();
    juce::var chosen;
    if (auto* lists = space.getProperty("playlists", Var()).getArray())
      for (const auto& playlist : *lists)
        if (playlist.getProperty("id", "").toString() == selected) chosen = playlist;
    if (selected == libraryPlaylistID || selected.isEmpty()) {
      put(state, "tracksActivePlaylistId", "all");
      put(state, "tracksAutoEnabled", static_cast<bool>(sidebar.getProperty("autoAdvance", false)));
      put(state, "tracksLoopEnabled", static_cast<bool>(sidebar.getProperty("repeatEnabled", false)));
      const auto selectedTrack = space.getProperty("selectedTrack", "").toString();
      for (const auto& track : library)
        if (track.getProperty("id", "").toString() == selectedTrack) put(state, "tracksSelectedId", selectedTrack);
    } else if (chosen.isObject()) {
      put(state, "tracksActivePlaylistId", selected);
      put(state, "tracksAutoEnabled", static_cast<bool>(chosen.getProperty("autoAdvance", false)));
      put(state, "tracksLoopEnabled", static_cast<bool>(chosen.getProperty("repeatEnabled", false)));
      const auto selectedTrack = space.getProperty("selectedTrack", "").toString();
      if (auto* items = chosen.getProperty("tracks", Var()).getArray())
        for (const auto& song : *items)
          if (song.getProperty("id", "").toString() == selectedTrack) {
            const auto found = fileIDs.find(song.getProperty("key", "").toString().toStdString());
            if (found != fileIDs.end()) put(state, "tracksSelectedId", juce::String(found->second));
          }
    }
  }
  // Mixer, metrônomo, filtro dos pads, oitava/transposição e o que só o Mac lê (appleSettings).
  {
    const auto mixer = space.getProperty("mixer", Var());
    auto level = [&](int i) {
      const auto levels = mixer.getProperty("levels", Var());
      return (levels.isArray() && i < levels.size() ? static_cast<double>(levels[i]) : 1.0) * 90 - 90;
    };
    auto enabled = [&](int i) {
      const auto values = mixer.getProperty("enabled", Var());
      return values.isArray() && i < values.size() ? static_cast<bool>(values[i]) : true;
    };
    const std::pair<int, const char*> buses[] = {{0, "music"}, {1, "pads"}, {2, "effects"}, {4, "master"}};
    auto levels = object(), on = object();
    for (const auto& bus : buses) { put(levels, bus.second, level(bus.first)); put(on, bus.second, enabled(bus.first)); }
    put(state, "outputLevels", levels);
    put(state, "outputEnabled", on);
    put(state, "globalOctaveShift", static_cast<int>(mixer.getProperty("octave", 0)));
    put(state, "globalTransposeSemitones", static_cast<int>(mixer.getProperty("transpose", 0)));
    put(state, "moduleOutputMono", static_cast<bool>(mixer.getProperty("mono", false)));
    put(state, "activePadBank", static_cast<int>(session_.getProperty("padBank", 0)) == 0 ? "A" : "B");
    put(state, "padLowCutHz", 20 * std::pow(1000.0, static_cast<double>(session_.getProperty("padLow", 0.0))));
    put(state, "padHighCutHz", 20 * std::pow(1000.0, static_cast<double>(session_.getProperty("padHigh", 1.0))));
    put(state, "loopClickEnabled", loopClickEnabled());
    auto metronome = object();
    put(metronome, "bpm", tempo_);
    put(metronome, "clickSound", static_cast<int>(session_.getProperty("clickSound", 0)));
    put(metronome, "accentEnabled", static_cast<bool>(session_.getProperty("metronomeAccent", false)));
    put(metronome, "doubleTimeEnabled", static_cast<bool>(session_.getProperty("metronomeDoubleTime", false)));
    put(metronome, "timeSignatureNumerator", numerator_);
    put(metronome, "timeSignatureDenominator", denominator_);
    const auto clickLevel = mixer.getProperty("levels", Var()).isArray() && mixer.getProperty("levels", Var()).size() > 3
                                ? static_cast<double>(mixer.getProperty("levels", Var())[3]) : 1.0;
    put(metronome, "volume", clickLevel == 0 ? 0.0 : std::pow(10.0, level(3) / 20));
    put(state, "metronome", metronome);
    auto apple = object();
    put(apple, "selectedModule", static_cast<int>(session_.getProperty("selectedModule", 0)));
    put(apple, "synthPresets", clone(space.getProperty("synthPresets", list())));
    put(apple, "mixer", mixer.isObject() ? clone(mixer) : object());
    put(apple, "allAuto", static_cast<bool>(space.getProperty("playlistSidebar", Var()).getProperty("autoAdvance", false)));
    put(apple, "allRepeat", static_cast<bool>(space.getProperty("playlistSidebar", Var()).getProperty("repeatEnabled", false)));
    if (space.hasProperty("activeSynthPreset")) put(apple, "activeSynthPreset", space.getProperty("activeSynthPreset", Var()));
    put(state, "appleSettings", apple);
    const auto global = space.getProperty("globalVelocity", Var());
    if (global.isObject()) {
      auto row = object();
      put(row, "points", clone(global.getProperty("curve", list())));
      put(row, "inputs", global.getProperty("inputs", Var()).isArray() ? clone(global.getProperty("inputs", Var()))
                                                                        : Var(juce::Array<Var>{0, 32, 64, 96, 127}));
      put(state, "globalVelocityCurve", row);
    }
    const std::pair<const char*, const char*> defaults[] = {
        {"velocityCurveDefault", "soft-v2"},     {"fixedModuleVelocityDefault", "v2"}, {"filterVelocityDefault", "fixed-v1"},
        {"moduleGlideDefault", "ms-v1"},         {"modulationRateDefault", "6.85"},    {"organTranceGateDefault", "off-v1"},
        {"organModulationDefault", "rotary-r-tg-v1"}, {"moduleReverbDefault", "room-v1"}};
    for (const auto& item : defaults) put(state, item.first, item.second);
  }
  // Favorites: os timbres (módulo salvo) e os presets inteiros. Um SF2 que sumiu fica de fora.
  {
    auto modules = list(), presetsList = list();
    if (auto* items = space.getProperty("moduleFavorites", Var()).getArray())
      for (const auto& favorite : *items) {
        bool fine = true;
        auto row = moduleRow(favorite.getProperty("module", Var()), 0, fine);
        if (!fine) continue;
        auto entry = object();
        put(entry, "id", favorite.getProperty("id", ""));
        put(entry, "name", favorite.getProperty("name", ""));
        put(entry, "module", row);
        modules.getArray()->add(entry);
      }
    if (auto* items = space.getProperty("presetFavorites", Var()).getArray())
      for (const auto& favorite : *items) {
        bool fine = true;
        const auto preset = favorite.getProperty("preset", Var());
        auto rows = moduleRows(preset.getProperty("modules", Var()), fine);
        if (!fine) continue;
        auto entry = object();
        put(entry, "id", favorite.getProperty("id", ""));
        put(entry, "name", favorite.getProperty("name", ""));
        put(entry, "colorIndex", static_cast<int>(preset.getProperty("color", 0)));
        put(entry, "modules", rows);
        presetsList.getArray()->add(entry);
      }
    put(state, "moduleFavorites", modules);
    put(state, "presetFavorites", presetsList);
  }
  // Bronze Drummer: kits de cada módulo, kits salvos e presets de parâmetros (base64 dos JSON, como no Mac).
  put(state, "appleDrummer", drummerBackupState());
  put(state, "libraryLayout", computerState.getProperty("libraryLayout", "split"));
  put(state, "cameraQuality", computerState.getProperty("cameraQuality", "1080p"));
  put(state, "cameraFilter", computerState.getProperty("cameraFilter", "Normal"));
  put(state, "cameraMic", static_cast<bool>(computerState.getProperty("cameraMic", false)));
  put(state, "cameraMicInput", computerState.getProperty("cameraMicInput", "device"));
  put(state, "cameraLayout", computerState.getProperty("cameraLayout", Var()).isObject() ? computerState.getProperty("cameraLayout", Var()) : object());
  put(state, "seamlessPresetSwitching", seamlessPresets());
  put(state, "liteMode", liteMode());
  if (!ok) {
    backupMessage = "Falha ao criar backup: um arquivo de timbre, efeito ou m\xC3\xBAsica sumiu do computador.";
    notify();
    return;
  }
  auto manifest = object();
  put(manifest, "format", kBackupFormat);
  put(manifest, "version", 1);
  put(manifest, "state", state);
  put(manifest, "assets", assets);
  const auto json = juce::JSON::toString(manifest, true);
  work->manifest.append(json.toRawUTF8(), json.getNumBytesAsUTF8());
  if (work->manifest.getSize() > 32ull * 1024 * 1024) { backupMessage = "Falha ao criar backup: o arquivo ficou grande demais."; notify(); return; }
  const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("BronzeKeysExport").getChildFile(juce::Uuid().toDashedString());
  work->output = folder.getChildFile("Bronze Keys.zip");
  work->job = [](BackupWork& job) {
    if (!job.output.getParentDirectory().createDirectory()) { job.error = "n\xC3\xA3o foi poss\xC3\xADvel criar a pasta tempor\xC3\xA1ria."; return; }
    zip::Writer writer(job.output);
    bool fine = writer.add("manifest.json", job.manifest);
    for (const auto& source : job.sources) {
      if (!fine || job.threadShouldExit()) break;
      fine = writer.add(source.first, source.second, [&job] { return !job.threadShouldExit(); });
    }
    fine = fine && !job.threadShouldExit() && writer.finish();
    if (!fine) {
      job.output.getParentDirectory().deleteRecursively();
      job.error = hasSpace(job.output.getParentDirectory().getParentDirectory(), 0) ? "n\xC3\xA3o foi poss\xC3\xADvel gravar o arquivo."
                                                                                     : "falta espa\xC3\xA7o no disco.";
    }
  };
  backupMessage.clear();
  backupTransfer_ = false;
  backupWork_ = work;
  work->startThread();
  notify();
}

// MARK: Export preset / Exportar banco

void AppModel::exportPresetTransfer(bool bank, int index) {
  if (!persistenceAvailable_ || backupWork_ || applying_) return;
  storeActivePreset();
  const auto& presets = presetsArray();
  std::vector<Var> slots;
  std::string name;
  if (bank) {
    if (index < 0 || index >= layout::bankCount) return;
    for (int s = 0; s < layout::slotsPerBank; ++s) slots.push_back(presets[index * layout::slotsPerBank + s]);
    name = presetBankName(index);
  } else {
    if (index < 0 || index >= presets.size()) return;
    slots.push_back(presets[index]);
    name = presets[index].getProperty("name", "Preset").toString().toStdString();
    if (name == "Empty") name = "Preset";
  }
  const auto soundFonts = soundFontDirectory();
  std::map<std::string, std::string> catalog;
  if (auto* downloads = catalogDownloadsVar().getDynamicObject())
    for (const auto& item : downloads->getProperties()) catalog[item.value.toString().toStdString()] = "fixed:" + item.name.toString().toStdString();
  auto work = std::make_shared<BackupWork>();
  work->kind = BackupWork::Kind::exportTransfer;
  auto assets = object(), rows = list();
  bool ok = true;
  for (const auto& slot : slots) {
    auto modules = list();
    if (auto* items = slot.getProperty("modules", Var()).getArray())
      for (int i = 0; i < items->size(); ++i) {
        auto clean = clone(items->getReference(i));
        if (auto* performance = clean.getProperty("performance", Var()).getDynamicObject()) performance->setProperty("input", -1);
        auto row = portable::portableModule(clean, i, synthCatalog_.bankRevision);
        const auto key = items->getReference(i).getProperty("soundFontKey", Var());
        if (key.isString() && key.toString().isNotEmpty()) {
          const auto file = soundFonts.getChildFile(key.toString());
          const auto found = catalog.find(key.toString().toStdString());
          const auto ref = found != catalog.end() ? found->second : "user:" + file.getParentDirectory().getFileName().toStdString();
          put(row, "timbreId", juce::String(ref));
          put(row, "timbreName", file.getFileNameWithoutExtension());
          if (found == catalog.end() && !assets.hasProperty(juce::Identifier(juce::String(ref)))) {
            if (!isFileName(file.getFileName()) || !validAssetName(file.getFileName(), true) || !file.existsAsFile()) ok = false;
            const auto path = "assets/" + std::to_string(work->sources.size()) + ".sf2";
            work->sources.push_back({path, file});
            auto asset = object();
            put(asset, "path", juce::String(path));
            put(asset, "name", file.getFileName());
            put(assets, ref, asset);
          }
        }
        modules.getArray()->add(row);
      }
    auto row = object();
    put(row, "name", slot.getProperty("name", "Empty"));
    put(row, "colorIndex", static_cast<int>(slot.getProperty("color", 0)));
    put(row, "modules", modules);
    rows.getArray()->add(row);
  }
  auto manifest = object();
  put(manifest, "format", kTransferFormat);
  put(manifest, "version", 1);
  put(manifest, "kind", bank ? "bank" : "preset");
  put(manifest, "presets", rows);
  put(manifest, "assets", assets);
  if (bank) {
    auto info = object();
    put(info, "name", juce::String(name));
    static const char* const modes[] = {"default", "master", "bank2"};
    put(info, "faderMode", juce::String(modes[bankFaderMode(index)]));
    auto volumes = list();
    for (double volume : bankVolumes(index)) volumes.getArray()->add(portable::gainDecibels(volume));
    put(info, "masterVolumes", volumes);
    put(manifest, "bank", info);
  }
  if (!ok) {
    presetTransferMessage = "N\xC3\xA3o foi poss\xC3\xADvel exportar: um SF2 do usu\xC3\xA1rio sumiu do computador.";
    notify();
    return;
  }
  const auto json = juce::JSON::toString(manifest, true);
  work->manifest.append(json.toRawUTF8(), json.getNumBytesAsUTF8());
  const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("BronzeKeysExport").getChildFile(juce::Uuid().toDashedString());
  work->output = folder.getChildFile(juce::String::fromUTF8(transferFileName(bank, name).c_str()));
  work->job = [](BackupWork& job) {
    if (!job.output.getParentDirectory().createDirectory()) { job.error = "n\xC3\xA3o foi poss\xC3\xADvel criar a pasta tempor\xC3\xA1ria."; return; }
    zip::Writer writer(job.output);
    bool fine = writer.add("manifest.json", job.manifest);
    for (const auto& source : job.sources) {
      if (!fine || job.threadShouldExit()) break;
      fine = writer.add(source.first, source.second, [&job] { return !job.threadShouldExit(); });
    }
    fine = fine && !job.threadShouldExit() && writer.finish();
    if (!fine) {
      job.output.getParentDirectory().deleteRecursively();
      job.error = "n\xC3\xA3o foi poss\xC3\xADvel gravar o arquivo.";
    }
  };
  presetTransferMessage = "Criando o arquivo\xE2\x80\xA6";
  backupTransfer_ = true;
  backupWork_ = work;
  work->startThread();
  notify();
}

// MARK: Importar backup

std::optional<std::string> AppModel::inspectBackup(const juce::File& source) {
  std::string error;
  auto archive = readArchive(source, error);
  if (!archive) { backupMessage = "N\xC3\xA3o foi poss\xC3\xADvel ler o backup: " + error; notify(); return std::nullopt; }
  if (archive->transferKind) {
    backupMessage = "N\xC3\xA3o foi poss\xC3\xADvel ler o backup: este arquivo \xC3\xA9 de um " + std::string(*archive->transferKind == "bank" ? "banco" : "preset") +
                    ". Use o menu do " + (*archive->transferKind == "bank" ? "banco" : "preset") + " para import\xC3\xA1-lo.";
    notify();
    return std::nullopt;
  }
  const auto installed = installedKeys(*archive, catalogDownloadsVar(), soundFontDirectory());
  std::vector<std::string> missing;
  for (const auto& id : archive->soundIDs())
    if (startsWith(id, "fixed:") && !installed.count(id)) missing.push_back(id);
  if (missing.empty()) return std::string("Importar os bancos, os presets e os efeitos deste arquivo?");
  juce::StringArray names;
  for (std::size_t i = 0; i < std::min<std::size_t>(6, missing.size()); ++i) {
    const auto* sound = catalog_.sound(missing[i].substr(6));
    names.add(juce::String::fromUTF8((sound != nullptr ? sound->name : missing[i].substr(6)).c_str()));
  }
  return "Os timbres que faltam ser\xC3\xA3o baixados da biblioteca (" + std::to_string(missing.size()) + "): " +
         names.joinIntoString(", ").toStdString() + (missing.size() > 6 ? "\xE2\x80\xA6" : ".") +
         " Se faltar espa\xC3\xA7o, as posi\xC3\xA7\xC3\xB5" "es dos presets que dependem deles ser\xC3\xA3o preservadas.";
}

void AppModel::importBackup(const juce::File& source) {
  if (backupWork_) return;
  if (!persistenceAvailable_ || applying_ || importingMedia_ || loadingFXBank_ || download_) {
    backupMessage = "Aguarde a opera\xC3\xA7\xC3\xA3o de \xC3\xA1udio ou de biblioteca terminar e tente novamente.";
    notify();
    return;
  }
  storeActivePreset();
  saveNow();
  auto work = std::make_shared<BackupWork>();
  work->kind = BackupWork::Kind::importBackup;
  work->source = source;
  work->soundFonts = soundFontDirectory();
  work->media = userMediaDirectory();
  const auto downloads = clone(catalogDownloadsVar());
  work->job = [downloads](BackupWork& job) {
    std::string error;
    job.archive = readArchive(job.source, error);
    if (!job.archive) { job.error = error; return; }
    if (job.archive->transferKind) { job.error = "este arquivo \xC3\xA9 de um preset ou banco, n\xC3\xA3o um backup completo."; return; }
    job.soundFonts.createDirectory();
    job.media.createDirectory();
    job.installed = installedKeys(*job.archive, downloads, job.soundFonts);
    job.soundKeys = job.installed;
    for (const auto& asset : job.archive->assets) {
      const auto& id = asset.first;
      if (job.installed.count(id)) continue;
      if (job.threadShouldExit()) { job.error = "cancelado."; return; }
      bool outOfSpace = false;
      const auto key = extractAsset(*job.archive, id, job.soundFonts, job.media, job.created, outOfSpace);
      if (key) {
        if (startsWith(id, "user:")) job.soundKeys[id] = *key;
        else if (startsWith(id, "track:")) job.trackKeys[id] = *key;
        else job.effectKeys[id] = *key;
        continue;
      }
      if (startsWith(id, "track:") || !outOfSpace) {
        job.error = outOfSpace ? "falta espa\xC3\xA7o no disco." : "um arquivo do backup est\xC3\xA1 corrompido.";
        return;
      }
      if (startsWith(id, "fx:")) job.skippedEffects.insert(id);
    }
  };
  backupMessage = "Importando backup\xE2\x80\xA6";
  backupTransfer_ = false;
  backupWork_ = work;
  work->startThread();
  notify();
}

void AppModel::continueBackupImport() {
  auto& work = *backupWork_;
  // Os timbres da biblioteca que faltam: a fila de download, do menor para o maior.
  if (work.stage == BackupWork::Stage::working) {
    std::vector<const CatalogSound*> sounds;
    for (const auto& id : work.archive->soundIDs()) {
      if (!startsWith(id, "fixed:") || work.soundKeys.count(id)) continue;
      const auto* sound = catalog_.sound(id.substr(6));
      if (sound != nullptr && canAccess(*sound)) sounds.push_back(sound);
    }
    std::sort(sounds.begin(), sounds.end(), [](const CatalogSound* a, const CatalogSound* b) { return a->byteSize < b->byteSize; });
    if (!sounds.empty()) {
      for (const auto* sound : sounds) work.downloads.push_back(sound->id);
      downloadCatalogSounds(sounds);
      if (download_) {
        work.stage = BackupWork::Stage::downloading;
        backupMessage = "Baixando " + download_->name + "\xE2\x80\xA6";
        notify();
        return;
      }
    }
  }
  if (work.stage == BackupWork::Stage::downloading) {
    if (download_) {
      const auto message = "Baixando " + download_->name + "\xE2\x80\xA6";
      if (message != backupMessage) { backupMessage = message; notify(); }
      return;
    }
    if (auto* downloads = catalogDownloadsVar().getDynamicObject())
      for (const auto& id : work.downloads) {
        const auto key = downloads->getProperty(juce::Identifier(juce::String(id)));
        if (key.isString() && soundFontDirectory().getChildFile(key.toString()).existsAsFile()) work.soundKeys["fixed:" + id] = key.toString().toStdString();
      }
  }
  work.stage = BackupWork::Stage::finished;
  std::vector<std::string> skipped;
  const auto session = restoredBackupSession(work, skipped);
  if (!session.isObject()) {
    for (const auto& folder : work.created) folder.deleteRecursively();
    backupMessage = "N\xC3\xA3o foi poss\xC3\xADvel importar o backup: o arquivo tem dados inv\xC3\xA1lidos.";
    backupWork_.reset();
    notify();
    return;
  }
  const auto state = work.archive->state;
  const auto skippedEffects = work.skippedEffects.size();
  work.created.clear();
  backupWork_.reset();
  adoptImportedSession(session);
  // Bronze Drummer: kits, kits salvos e presets de parâmetros que vieram no backup.
  restoreDrummer(state);
  if (backupRestored) backupRestored(state);
  backupMessage = "Backup importado.";
  if (!skipped.empty()) {
    juce::StringArray names;
    for (const auto& item : skipped) names.add(juce::String::fromUTF8(item.c_str()));
    backupMessage += " Presets ignorados por falta de timbre (" + std::to_string(skipped.size()) + "): " + names.joinIntoString(", ").toStdString() + ".";
  }
  if (skippedEffects > 0) backupMessage += " Efeitos preservados por falta de espa\xC3\xA7o: " + std::to_string(skippedEffects) + ".";
  notify();
}

// MARK: do backup para a sessão (BronzePortableBackup.restored)

namespace {

/// BronzeModuleSnapshot.filled: completa até os 10 módulos e põe os que vieram com 0-127 na faixa A-1 a C7.
Var filledModules(Var modules, const std::function<Var(int)>& factory) {
  if (!modules.isArray()) modules = list();
  auto& items = *modules.getArray();
  for (int i = 0; i < items.size(); ++i) {
    auto& module = items.getReference(i);
    auto performance = module.getProperty("performance", Var());
    if (!performance.isObject()) continue;
    const int low = static_cast<int>(performance.getProperty("lowNote", 0)), high = static_cast<int>(performance.getProperty("highNote", 127));
    if (low == 0 && high == 127) {
      performance.getDynamicObject()->setProperty("lowNote", 21);
      performance.getDynamicObject()->setProperty("highNote", 108);
    }
  }
  while (items.size() < layout::moduleCount) {
    auto module = factory(items.size());
    put(module, "enabled", false);
    if (auto* performance = module.getProperty("performance", Var()).getDynamicObject()) {
      performance->setProperty("lowNote", 21);
      performance->setProperty("highNote", 108);
    }
    items.add(module);
  }
  return modules;
}

}  // namespace

juce::var AppModel::restoredBackupSession(BackupWork& work, std::vector<std::string>& skipped) {
  const auto& archive = *work.archive;
  const auto state = archive.state;
  Var result = clone(session_);
  if (!result.getProperty("workspace", Var()).isObject()) put(result, "workspace", object());
  Var ws = result.getProperty("workspace", Var());
  const auto& keys = midiKeys(static_cast<int>(synthCatalog_.controls.size()));
  std::map<std::string, std::string> remapKeys;
  std::set<std::string> supported;
  for (const auto& item : keys) {
    supported.insert(item.second);
    if (presetScoped(item.first) && !startsWith(item.first, "fader:")) remapKeys.insert(item);
  }
  const auto numbers = state.getProperty("ccMappings", Var());
  const auto sources = state.getProperty("ccMappingSources", Var()), options = state.getProperty("ccMappingOptions", Var());
  // O que é do Android (vista do teclado, mapeamentos que o Mac não tem) fica guardado para voltar no próximo backup.
  auto android = object();
  for (const char* key : kAndroidViewKeys)
    if (state.hasProperty(key)) put(android, key, state.getProperty(key, Var()));
  if (auto* map = numbers.getDynamicObject()) {
    auto other = object(), otherSources = object(), otherOptions = object();
    for (const auto& item : map->getProperties()) {
      const auto key = item.name.toString().toStdString();
      const auto base = remapBase(key);
      if (supported.count(key) || startsWith(key, "module-bank:") || startsWith(key, "pad:") || startsWith(key, "effect:") ||
          (base && supported.count(*base)))
        continue;
      put(other, item.name.toString(), item.value);
      if (sources.hasProperty(item.name)) put(otherSources, item.name.toString(), sources.getProperty(item.name, Var()));
      if (options.hasProperty(item.name)) put(otherOptions, item.name.toString(), options.getProperty(item.name, Var()));
    }
    if (!other.getDynamicObject()->getProperties().isEmpty()) {
      put(android, "ccMappings", other);
      put(android, "ccMappingSources", otherSources);
      put(android, "ccMappingOptions", otherOptions);
    }
  }
  if (numbers.isObject() || !android.getDynamicObject()->getProperties().isEmpty()) {
    if (android.getDynamicObject()->getProperties().isEmpty()) ws.getDynamicObject()->removeProperty("portableAndroidSettings");
    else {
      const auto json = juce::JSON::toString(android, true);
      put(ws, "portableAndroidSettings", juce::Base64::toBase64(json.toRawUTF8(), json.getNumBytesAsUTF8()));
    }
  }
  auto mapping = [&](const std::string& key) -> Var {
    const auto cc = numbers.getProperty(juce::Identifier(juce::String(key)), Var());
    if (!isNumber(cc)) return {};
    const auto option = options.getProperty(juce::Identifier(juce::String(key)), Var());
    const auto source = sources.getProperty(juce::Identifier(juce::String(key)), Var());
    auto midiByte = [&](const char* name) -> std::optional<int> {
      const auto value = integer(source, name);
      return value && *value >= 0 && *value <= 127 ? value : std::nullopt;
    };
    auto map = object();
    put(map, "device", juce::String(text(source, "device").value_or("")));
    put(map, "channel", integer(source, "channel").value_or(0));
    put(map, "controller", static_cast<int>(cc));
    put(map, "minimum", number(option, "minimumPercent").value_or(0) / 100);
    put(map, "maximum", number(option, "maximumPercent").value_or(100) / 100);
    put(map, "inverted", flag(option, "inverted").value_or(false));
    if (flag(option, "program").value_or(false)) put(map, "program", true);
    if (const auto msb = midiByte("bankMSB")) {
      put(map, "bankMSB", *msb);
      put(map, "bankLSB", midiByte("bankLSB").value_or(0));
    }
    if (flag(option, "note").value_or(false)) put(map, "note", true);
    return map;
  };
  // View do Config.
  if (const auto view = state.getProperty("moduleView", Var()); view.isObject())
    moduleView_ = {flag(view, "keyRange").value_or(true), flag(view, "octave").value_or(true), flag(view, "hold").value_or(true),
                   flag(view, "modulation").value_or(true)};
  auto midi = state.getProperty("appleMidi", Var()).isObject() ? clone(state.getProperty("appleMidi", Var()))
              : ws.getProperty("midi", Var()).isObject()      ? clone(ws.getProperty("midi", Var()))
                                                               : object();
  if (!midi.getProperty("controls", Var()).isObject()) put(midi, "controls", object());
  if (!midi.getProperty("notes", Var()).isArray()) put(midi, "notes", list());
  if (const auto mode = integer(state, "presetCompatibilityMode")) {
    const int value = *mode >= 0 && *mode <= 3 ? *mode : 0;
    put(midi, "presetCompatibilityMode", value);
    put(midi, "compatibility", value == 1);
  }
  if (numbers.isObject()) {
    auto controls = midi.getProperty("controls", Var());
    for (const auto& item : keys) {
      const auto map = mapping(item.second);
      if (map.isObject()) put(controls, juce::String(item.first), map);
      else controls.getDynamicObject()->removeProperty(juce::Identifier(juce::String(item.first)));
    }
    auto notes = list();
    for (const auto& item : numbers.getDynamicObject()->getProperties()) {
      const auto parts = split(item.name.toString().toStdString());
      if (parts.size() != 3 || !isNumber(item.value)) continue;
      int bank = -1, entry = -1, kind = 0;
      if (parts[0] == "pad") {
        kind = 1;
        bank = parts[1] == "A" ? 0 : parts[1] == "B" ? 1 : -1;
        for (int i = 0; i < 12; ++i)
          if (parts[2] == kNoteNames[i]) entry = i;
      } else if (parts[0] == "effect") {
        kind = 2;
        bank = juce::String(parts[1]).getIntValue() - 1;
        entry = juce::String(parts[2]).getIntValue() - 1;
        if (bank < 0 || bank > 7 || entry < 0 || entry > 11 || juce::String(parts[1]).containsNonWhitespaceChars() == false) bank = -1;
      }
      if (bank < 0 || entry < 0) continue;
      auto note = object();
      put(note, "note", static_cast<int>(item.value));
      put(note, "kind", kind);
      put(note, "bank", bank);
      put(note, "item", entry);
      notes.getArray()->add(note);
    }
    put(midi, "notes", notes);
  }
  put(ws, "midi", midi);
  // Bancos e presets: o que tem timbre que não voltou fica como estava aqui.
  auto names = ws.getProperty("presetBankNames", Var()).isArray() ? clone(ws.getProperty("presetBankNames", Var())) : list();
  while (names.size() < 6) names.getArray()->add(juce::String(kBankIDs[names.size()]));
  auto faders = ws.getProperty("bankFaders", Var()).isObject() ? clone(ws.getProperty("bankFaders", Var())) : object();
  auto presets = result.getProperty("presets", Var());
  if (!presets.isArray() || presets.size() != kStoredBanks * layout::slotsPerBank) return {};
  std::set<int> skippedSlots;
  const auto factory = [this](int index) { return factoryModule(index); };
  auto moduleFrom = [&](const Var& row, int index) -> Var {
    const auto settings = row.getProperty("settings", Var());
    const bool oldSynth = index == 7 && integer(settings, "synthBankRevision").value_or(0) < synthCatalog_.bankRevision;
    Var module;
    if (row.getProperty("appleModule", Var()).isObject()) {
      module = clone(row.getProperty("appleModule", Var()));
    } else {
      const auto source = index == 6 && state.getProperty("organModuleSettings", Var()).isObject() ? state.getProperty("organModuleSettings", Var()) : settings;
      const char* kind = index == 7 ? "synth" : index == 6 ? "organ" : "instrument";
      const auto base = factory_.getProperty(kind, Var()).getProperty("apple", Var());
      module = portable::applying(portable::settingsFromPortable(source, index, base), object());
      const auto raw = settings.getProperty("synth", Var());
      if (index == 7 && !oldSynth && raw.isObject()) {
        const auto sound = synthFrom(raw);
        if (validSynth(sound)) {
          put(module, "synth", synthVar(sound));
          put(module, "envelope", synthEnvelope(sound));
        }
      }
    }
    if (!module.isObject()) module = object();
    adoptVocoder(module, settings, index);
    if (oldSynth) {
      const auto sound = synthFrom(Var());
      put(module, "synth", synthVar(sound));
      put(module, "envelope", synthEnvelope(sound));
    }
    put(module, "enabled", flag(row, "enabled").value_or(false));
    put(module, "fader", portable::faderFromDecibels(number(row, "volumeDb").value_or(0)));
    auto performance = module.getProperty("performance", Var());
    if (!performance.isObject()) {
      performance = clone(factoryModule(index).getProperty("performance", Var()));
      put(module, "performance", performance);
    }
    put(performance, "lowNote", integer(row, "lowNote").value_or(0));
    put(performance, "highNote", integer(row, "highNote").value_or(127));
    put(performance, "octave", integer(row, "octaveShift").value_or(0));
    put(performance, "sustain", flag(row, "sustainInputEnabled").value_or(true));
    put(performance, "modulation", flag(row, "modulationInputEnabled").value_or(true));
    const auto id = text(row, "timbreId");
    const auto key = id ? work.soundKeys.find(*id) : work.soundKeys.end();
    if (key != work.soundKeys.end()) put(module, "soundFontKey", juce::String::fromUTF8(key->second.c_str()));
    else module.getDynamicObject()->removeProperty("soundFontKey");
    return module;
  };
  auto modulesFrom = [&](const Var& rows) {
    auto modules = list();
    if (auto* items = rows.getArray())
      for (int i = 0; i < items->size(); ++i) modules.getArray()->add(moduleFrom(items->getReference(i), i));
    return filledModules(modules, factory);
  };
  auto missingSound = [&](const Var& row) {
    for (const auto& id : PortableArchive::rowSounds(row))
      if (!work.soundKeys.count(id)) return true;
    return false;
  };
  for (int b = 0; b < kStoredBanks; ++b) {
    const juce::String id(kBankIDs[b]);
    const auto bank = archive.banks.getProperty(juce::Identifier(id), Var());
    const auto rows = bank.getProperty("presets", Var());
    if (!rows.isArray()) continue;
    auto bankName = juce::String::fromUTF8(text(bank, "name").value_or(id.toStdString()).c_str()).substring(0, 12);
    if (bankName.isEmpty()) bankName = id;
    names.getArray()->set(b, bankName);
    const auto stored = text(bank, "faderMode").value_or("");
    const juce::String mode = stored == "master" ? "master" : (stored == "bank2" || stored == "remap2") ? "bank2" : "default";
    const auto volumes = bank.getProperty("masterVolumes", Var());
    auto levels = list();
    if (volumes.isArray() && (volumes.size() == 8 || volumes.size() == layout::moduleCount))
      for (const auto& value : *volumes.getArray()) levels.getArray()->add(portable::faderFromDecibels(static_cast<double>(value)));
    else
      for (int i = 0; i < layout::moduleCount; ++i) levels.getArray()->add(1.0);
    auto bankFaders = object();
    put(bankFaders, "mode", mode);
    put(bankFaders, "volumes", levels);
    put(faders, juce::String(b), bankFaders);
    for (int s = 0; s < rows.size(); ++s) {
      const auto& row = rows.getArray()->getReference(s);
      const int position = b * layout::slotsPerBank + s;
      const auto name = juce::String::fromUTF8(text(row, "name").value_or("Empty").c_str()).substring(0, 40);
      if (missingSound(row)) {
        skipped.push_back(bankName.toStdString() + " \xC2\xB7 " + std::to_string(s + 1) + " \xC2\xB7 " + name.toStdString());
        skippedSlots.insert(position);
        continue;
      }
      auto slotMappings = row.getProperty("appleFaders", Var()).isObject() ? clone(row.getProperty("appleFaders", Var())) : object();
      if (numbers.isObject()) {
        for (int n = 0; n < layout::moduleCount; ++n) {
          const auto map = mapping("module-bank:" + id.toStdString() + ":" + std::to_string(s + 1) + ":" + std::to_string(n + 1));
          const juce::Identifier target("fader:" + juce::String(n));
          if (map.isObject()) slotMappings.getDynamicObject()->setProperty(target, map);
          else slotMappings.getDynamicObject()->removeProperty(target);
        }
        for (const auto& item : remapKeys) {
          const auto map = mapping("remap:" + id.toStdString() + ":" + std::to_string(s + 1) + ":" + item.second);
          const juce::Identifier target(juce::String(item.first));
          if (map.isObject()) slotMappings.getDynamicObject()->setProperty(target, map);
          else slotMappings.getDynamicObject()->removeProperty(target);
        }
      }
      auto slot = object();
      put(slot, "name", name.isEmpty() ? juce::String("Empty") : name);
      put(slot, "color", std::clamp(integer(row, "colorIndex").value_or(0), 0, 15));
      const auto modules = row.getProperty("modules", Var());
      if (modules.isArray() && modules.size() > 0) put(slot, "modules", modulesFrom(modules));
      if (!slotMappings.getDynamicObject()->getProperties().isEmpty()) put(slot, "faderMappings", slotMappings);
      presets.getArray()->set(position, slot);
    }
  }
  put(ws, "presetBankNames", names);
  put(ws, "bankFaders", faders);
  // Pads - Efects.
  auto fxBanks = ws.getProperty("fxBanks", Var()).isArray() ? clone(ws.getProperty("fxBanks", Var())) : clone(fxBanksValue());
  const auto labels = state.getProperty("effectBankNames", Var());
  if (auto* pads = state.getProperty("effectPads", Var()).getDynamicObject())
    for (const auto& item : pads->getProperties()) {
      const int n = item.name.toString().getIntValue();
      if (n < 1 || n > fxBanks.size() || !item.value.isArray() || item.value.size() != 12) return {};
      auto entry = fxBanks[n - 1];
      const auto label = juce::String::fromUTF8(text(labels, item.name.toString().toRawUTF8()).value_or("").c_str()).substring(0, 12);
      put(entry, "name", juce::String(n == 1 ? "Church" : cleanName(label, "FX " + item.name.toString().toStdString())));
      auto padList = entry.getProperty("pads", Var());
      if (!padList.isArray()) { padList = list(); put(entry, "pads", padList); }
      while (padList.size() < 12) padList.getArray()->add(object());
      for (int i = 0; i < 12; ++i) {
        const auto key = "fx:" + item.name.toString().toStdString() + ":" + std::to_string(i + 1);
        if (work.skippedEffects.count(key)) continue;
        const auto& pad = item.value.getArray()->getReference(i);
        auto row = object();
        if (const auto trigger = text(pad, "triggerMode")) put(row, "triggerMode", juce::String(*trigger));
        if (const auto release = text(pad, "gateRelease")) put(row, "gateRelease", juce::String(*release));
        put(row, "name", juce::String(cleanName(juce::String::fromUTF8(text(pad, "name").value_or("").c_str()).substring(0, 40), "FX " + std::to_string(i + 1))));
        const auto media = work.effectKeys.find(key);
        if (n != 1 && media != work.effectKeys.end()) put(row, "key", juce::String::fromUTF8(media->second.c_str()));
        put(row, "gainDb", std::clamp(number(pad, "volumeDb").value_or(0), -36.0, 0.0));
        put(row, "color", std::clamp(integer(pad, "colorIndex").value_or(0), 0, 7));
        padList.getArray()->set(i, row);
      }
    }
  put(ws, "fxBanks", fxBanks);
  if (const auto active = text(state, "activeEffectBank")) {
    const int n = juce::String(*active).getIntValue();
    if (n >= 1 && n <= fxBanks.size()) put(ws, "fxBank", n - 1);
  }
  // Favorites: entra só o favorito cujo timbre voltou; sem a chave no backup, ficam os do computador.
  auto favoriteID = [](const Var& row, std::set<std::string>& seen) {
    auto id = juce::String::fromUTF8(text(row, "id").value_or("").c_str()).toUpperCase();
    if (!isUuid(id) || !seen.insert(id.toStdString()).second) {
      id = juce::Uuid().toDashedString().toUpperCase();
      seen.insert(id.toStdString());
    }
    return id;
  };
  if (auto* rows = state.getProperty("moduleFavorites", Var()).getArray()) {
    auto favorites = list();
    std::set<std::string> seen;
    for (int i = 0; i < std::min(512, rows->size()); ++i) {
      const auto& row = rows->getReference(i);
      const auto source = row.getProperty("module", Var());
      if (!source.isObject()) continue;
      const auto timbre = text(source, "timbreId");
      if (timbre && !work.soundKeys.count(*timbre)) continue;
      const auto module = moduleFrom(source, 0);
      // Sem timbre, só o favorito do Vocoder vale.
      if (!timbre && !module.getProperty("vocoder", Var()).isObject()) continue;
      auto entry = object();
      put(entry, "id", favoriteID(row, seen));
      put(entry, "name", juce::String(cleanName(juce::String::fromUTF8(text(row, "name").value_or("").c_str()).substring(0, 40), "Favorito")));
      put(entry, "module", module);
      favorites.getArray()->add(entry);
    }
    put(ws, "moduleFavorites", favorites);
  }
  if (auto* rows = state.getProperty("presetFavorites", Var()).getArray()) {
    auto favorites = list();
    std::set<std::string> seen;
    for (int i = 0; i < std::min(512, rows->size()); ++i) {
      const auto& row = rows->getReference(i);
      const auto modules = row.getProperty("modules", Var());
      if (!modules.isArray() || modules.size() == 0 || missingSound(row)) continue;
      const auto name = juce::String(cleanName(juce::String::fromUTF8(text(row, "name").value_or("").c_str()).substring(0, 40), "Preset"));
      auto preset = object();
      put(preset, "name", name);
      put(preset, "color", std::clamp(integer(row, "colorIndex").value_or(0), 0, 15));
      put(preset, "modules", modulesFrom(modules));
      auto entry = object();
      put(entry, "id", favoriteID(row, seen));
      put(entry, "name", name);
      put(entry, "preset", preset);
      favorites.getArray()->add(entry);
    }
    put(ws, "presetFavorites", favorites);
  }
  // Músicas, playlists, blocos e a ordem.
  if (const auto library = archive.playlistLibrary; library.isObject()) {
    std::map<std::string, Var> files;
    auto tracks = list();
    for (const auto& row : *library.getProperty("tracks", Var()).getArray()) {
      const auto id = text(row, "id").value_or("");
      const auto key = work.trackKeys.find("track:" + id);
      if (key == work.trackKeys.end()) return {};
      auto track = object();
      put(track, "id", juce::String(newID()));
      put(track, "name", juce::String(cleanName(juce::String::fromUTF8(text(row, "name").value_or("").c_str()), "Audio")));
      put(track, "key", juce::String::fromUTF8(key->second.c_str()));
      files[id] = track;
      tracks.getArray()->add(track);
    }
    put(ws, "libraryTracks", tracks);
    std::map<std::string, std::string> scopeIDs{{"all", "all"}};
    std::map<std::string, std::map<std::string, std::string>> entries;
    for (const auto& file : files) entries["all"][file.first] = file.second.getProperty("id", "").toString().toStdString();
    auto playlists = list();
    std::set<std::string> fixedIDs;
    if (auto* existing = ws.getProperty("playlists", Var()).getArray())
      for (const auto& playlist : *existing) {
        const auto id = playlist.getProperty("id", "").toString();
        if (id == myRecordPlaylistID || id == kLoopsPlaylistID) {
          playlists.getArray()->add(playlist);
          scopeIDs[id.toStdString()] = id.toStdString();
          fixedIDs.insert(id.toStdString());
        }
      }
    for (const auto& row : *library.getProperty("playlists", Var()).getArray()) {
      const auto rowID = text(row, "id").value_or("");
      const auto upper = juce::String(rowID).toUpperCase().toStdString();
      if (fixedIDs.count(upper) || upper == myRecordPlaylistID || upper == kLoopsPlaylistID || rowID == "playlist-my-record" || rowID == "playlist-loops") continue;
      const bool loop = text(row, "kind").value_or("") == "loop";
      auto playlist = object();
      const auto id = newID();
      put(playlist, "id", juce::String(id));
      put(playlist, "name", juce::String(cleanName(juce::String::fromUTF8(text(row, "name").value_or("").c_str()), "Playlist")));
      put(playlist, "isLoop", loop);
      put(playlist, "autoAdvance", !loop && flag(row, "autoAdvance").value_or(false));
      put(playlist, "repeatEnabled", !loop && flag(row, "repeatEnabled").value_or(false));
      put(playlist, "numerator", integer(row, "numerator").value_or(4));
      put(playlist, "denominator", integer(row, "denominator").value_or(4));
      scopeIDs[rowID] = id;
      auto members = list();
      std::map<std::string, std::string> memberIDs;
      if (auto* ids = row.getProperty("trackIds", Var()).getArray())
        for (const auto& value : *ids) {
          const auto found = files.find(value.toString().toStdString());
          if (found == files.end()) continue;
          auto track = clone(found->second);
          const auto trackID = newID();
          put(track, "id", juce::String(trackID));
          memberIDs.emplace(found->first, trackID);
          members.getArray()->add(track);
        }
      put(playlist, "tracks", members);
      entries[rowID] = memberIDs;
      playlists.getArray()->add(playlist);
    }
    put(ws, "playlists", playlists);
    const auto previousSidebar = ws.getProperty("playlistSidebar", Var());
    auto sidebar = object();
    auto order = object();
    for (const auto& id : fixedIDs) {
      const auto saved = previousSidebar.getProperty("order", Var()).getProperty(juce::Identifier(juce::String(id)), Var());
      if (saved.isArray()) put(order, juce::String(id), clone(saved));
    }
    std::vector<Var> blockRows;
    for (const auto& row : *library.getProperty("blocks", Var()).getArray()) blockRows.push_back(row);
    std::stable_sort(blockRows.begin(), blockRows.end(), [](const Var& a, const Var& b) {
      return integer(a, "sequence").value_or(0) < integer(b, "sequence").value_or(0);
    });
    auto blocks = list();
    for (const auto& row : blockRows) {
      const auto scope = scopeIDs.find(text(row, "scopeId").value_or(""));
      if (scope == scopeIDs.end()) continue;
      auto block = object();
      const auto id = newID();
      put(block, "id", juce::String(id));
      put(block, "scope", juce::String(scope->second));
      put(block, "name", juce::String(cleanName(juce::String::fromUTF8(text(row, "name").value_or("").c_str()), "Bloco")));
      blocks.getArray()->add(block);
      const auto entry = entries.find(text(row, "scopeId").value_or(""));
      if (entry != entries.end()) entry->second[text(row, "id").value_or("")] = id;
    }
    if (auto* layouts = library.getProperty("layouts", Var()).getDynamicObject())
      for (const auto& item : layouts->getProperties()) {
        const auto scope = item.name.toString().toStdString();
        if (fixedIDs.count(scope)) continue;
        const auto key = scopeIDs.find(scope);
        if (key == scopeIDs.end()) continue;
        auto ordered = list();
        const auto entry = entries.find(scope);
        if (entry != entries.end())
          for (const auto& value : *item.value.getArray()) {
            const auto found = entry->second.find(value.toString().toStdString());
            if (found != entry->second.end()) ordered.getArray()->add(juce::String(found->second));
          }
        put(order, juce::String(key->second), ordered);
      }
    put(sidebar, "blocks", blocks);
    put(sidebar, "order", order);
    const auto raw = text(state, "tracksActivePlaylistId").value_or("all");
    const auto scope = scopeIDs.count(raw) ? scopeIDs[raw] : std::string("all");
    put(sidebar, "scope", juce::String(scope));
    put(ws, "selectedPlaylist", juce::String(scope == "all" ? libraryPlaylistID : scope));
    ws.getDynamicObject()->removeProperty("selectedTrack");
    if (const auto selected = text(state, "tracksSelectedId")) {
      const auto entry = entries.find(raw);
      if (entry != entries.end()) {
        const auto found = entry->second.find(*selected);
        if (found != entry->second.end()) put(ws, "selectedTrack", juce::String(found->second));
      }
    }
    bool chosen = false;
    for (auto& playlist : *playlists.getArray())
      if (playlist.getProperty("id", "").toString().toStdString() == scope) {
        chosen = true;
        if (!static_cast<bool>(playlist.getProperty("isLoop", false))) {
          if (const auto value = flag(state, "tracksAutoEnabled")) put(playlist, "autoAdvance", *value);
          if (const auto value = flag(state, "tracksLoopEnabled")) put(playlist, "repeatEnabled", *value);
        }
      }
    put(sidebar, "autoAdvance", chosen ? false : flag(state, "tracksAutoEnabled").value_or(false));
    put(sidebar, "repeatEnabled", chosen ? false : flag(state, "tracksLoopEnabled").value_or(false));
    put(ws, "playlistSidebar", sidebar);
  }
  // restorePerformance: mixer, metrônomo, filtro dos pads, oitava, transposição e Velocity Global.
  {
    const auto apple = state.getProperty("appleSettings", Var());
    if (apple.getProperty("synthPresets", Var()).isArray()) {
      put(ws, "synthPresets", clone(apple.getProperty("synthPresets", Var())));
      if (const auto active = integer(apple, "activeSynthPreset")) put(ws, "activeSynthPreset", *active);
      else ws.getDynamicObject()->removeProperty("activeSynthPreset");
    }
    if (const auto selected = integer(apple, "selectedModule")) put(result, "selectedModule", std::clamp(*selected, 0, layout::moduleCount - 1));
    auto mixer = apple.getProperty("mixer", Var()).isObject() ? clone(apple.getProperty("mixer", Var()))
                 : ws.getProperty("mixer", Var()).isObject()  ? clone(ws.getProperty("mixer", Var()))
                                                              : object();
    if (!mixer.getProperty("levels", Var()).isArray() || mixer.getProperty("levels", Var()).size() != 5)
      put(mixer, "levels", Var(juce::Array<Var>{1.0, 1.0, 1.0, 1.0, 1.0}));
    if (!mixer.getProperty("enabled", Var()).isArray() || mixer.getProperty("enabled", Var()).size() != 5)
      put(mixer, "enabled", Var(juce::Array<Var>{true, true, true, true, true}));
    auto& levels = *mixer.getProperty("levels", Var()).getArray();
    auto& enabled = *mixer.getProperty("enabled", Var()).getArray();
    const auto outputLevels = state.getProperty("outputLevels", Var()), outputEnabled = state.getProperty("outputEnabled", Var());
    const std::pair<int, const char*> buses[] = {{0, "music"}, {1, "pads"}, {2, "effects"}, {4, "master"}};
    for (const auto& bus : buses) {
      if (const auto db = number(outputLevels, bus.second)) levels.set(bus.first, std::clamp((*db + 90) / 90, 0.0, 1.0));
      if (const auto on = flag(outputEnabled, bus.second)) enabled.set(bus.first, *on);
    }
    if (const auto octave = integer(state, "globalOctaveShift")) put(mixer, "octave", std::clamp(*octave, -3, 3));
    if (const auto transpose = integer(state, "globalTransposeSemitones")) put(mixer, "transpose", std::clamp(*transpose, -12, 12));
    if (const auto mono = flag(state, "moduleOutputMono")) put(mixer, "mono", *mono);
    if (const auto padBank = text(state, "activePadBank")) put(result, "padBank", *padBank == "B" ? 1 : 0);
    if (const auto low = number(state, "padLowCutHz")) put(result, "padLow", std::clamp(std::log10(std::max(20.0, *low) / 20) / 3, 0.0, 1.0));
    if (const auto high = number(state, "padHighCutHz")) put(result, "padHigh", std::clamp(std::log10(std::max(20.0, *high) / 20) / 3, 0.0, 1.0));
    if (const auto click = flag(state, "loopClickEnabled")) put(result, "loopClickEnabled", *click);
    const auto metronome = state.getProperty("metronome", Var());
    if (metronome.isObject()) {
      if (const auto bpm = number(metronome, "bpm")) put(result, "tempo", std::clamp(*bpm, 60.0, 300.0));
      if (const auto sound = integer(metronome, "clickSound")) put(result, "clickSound", *sound);
      if (const auto numerator = integer(metronome, "timeSignatureNumerator")) put(result, "numerator", std::clamp(*numerator, 1, 16));
      if (const auto denominator = integer(metronome, "timeSignatureDenominator")) put(result, "denominator", std::clamp(*denominator, 1, 16));
      if (const auto accent = flag(metronome, "accentEnabled")) put(result, "metronomeAccent", *accent);
      if (const auto twice = flag(metronome, "doubleTimeEnabled")) put(result, "metronomeDoubleTime", *twice);
      if (const auto volume = number(metronome, "volume"))
        levels.set(3, *volume <= 0 ? 0.0 : std::clamp((90 + 20 * std::log10(*volume)) / 90, 0.0, 1.0));
    }
    put(ws, "mixer", mixer);
    auto sidebar = ws.getProperty("playlistSidebar", Var());
    if (sidebar.isObject()) {
      if (const auto value = flag(apple, "allAuto")) put(sidebar, "autoAdvance", *value);
      if (const auto value = flag(apple, "allRepeat")) put(sidebar, "repeatEnabled", *value);
    }
    const auto global = state.getProperty("globalVelocityCurve", Var());
    const auto points = global.getProperty("points", Var());
    if (points.isArray() && points.size() == 5) {
      auto curve = list();
      bool fine = true;
      for (const auto& point : *points.getArray()) {
        if (!isNumber(point) || !std::isfinite(static_cast<double>(point))) fine = false;
        curve.getArray()->add(static_cast<int>(std::lround(std::clamp(static_cast<double>(point), 0.0, 127.0))));
      }
      if (fine) {
        auto value = object();
        put(value, "curve", curve);
        const auto inputs = global.getProperty("inputs", Var());
        if (inputs.isArray() && inputs.size() == 5) {
          auto list5 = list();
          int previous = -1;
          bool valid = true;
          for (const auto& input : *inputs.getArray()) {
            const int v = static_cast<int>(std::lround(std::clamp(static_cast<double>(input), 0.0, 127.0)));
            if (v <= previous) valid = false;
            previous = v;
            list5.getArray()->add(v);
          }
          if (valid && list5[0] == Var(0) && list5[4] == Var(127)) put(value, "inputs", list5);
        }
        put(ws, "globalVelocity", value);
      }
    }
  }
  // Organ: drawbars dos dois manuais, entradas e o rotary.
  if (const auto organ = state.getProperty("organModuleSettings", Var()); organ.isObject()) {
    const auto raw = organ.getProperty("organ", Var());
    if (raw.getProperty("drawbars", Var()).isArray()) put(result, "organDrawbars", clone(raw.getProperty("drawbars", Var())));
    const auto lower = raw.getProperty("lowerDrawbars", Var());
    if (lower.isArray() && lower.size() == 9) {
      auto bars = list();
      for (const auto& value : *lower.getArray()) bars.getArray()->add(std::clamp(static_cast<int>(value), 0, 8));
      put(result, "organLowerDrawbars", bars);
    }
    if (const auto upper = integer(raw, "upperInput"); upper && *upper >= -2 && *upper <= 2) put(result, "organUpperInput", *upper);
    if (const auto lowerInput = integer(raw, "lowerInput"); lowerInput && *lowerInput >= -2 && *lowerInput <= 2) put(result, "organLowerInput", *lowerInput);
    const auto rotary = organ.getProperty("rotary", Var());
    if (rotary.isObject()) {
      const auto speedName = text(rotary, "speed").value_or("slow");
      const int speed = speedName == "brake" ? 0 : speedName == "fast" ? 2 : 1;
      auto value = object();
      put(value, "speed", speed);
      put(value, "slowHz", number(rotary, "slowHz").value_or(1.2));
      put(value, "fastHz", number(rotary, "fastHz").value_or(10));
      put(value, "rampSeconds", number(rotary, "rampSeconds").value_or(1.2));
      put(value, "depth", number(rotary, "depth").value_or(100) / 100);
      put(result, "organRotary", value);
      put(result, "organRotaryFast", speed == 2);
      put(result, "organCabinetEnabled", flag(rotary, "cabinetEnabled").value_or(true));
    }
  }
  if (const auto seamless = flag(state, "seamlessPresetSwitching")) put(result, "seamless", *seamless);
  if (const auto lite = flag(state, "liteMode")) put(result, "liteMode", *lite);
  // O banco e o preset escolhidos; se o timbre dele não voltou, fica a escolha atual.
  if (const auto activeBank = text(state, "activeBank")) {
    int b = -1;
    for (int i = 0; i < layout::bankCount; ++i)
      if (*activeBank == kBankIDs[i]) b = i;
    if (b >= 0) {
      const auto selected = integer(archive.banks.getProperty(juce::Identifier(juce::String(*activeBank)), Var()), "selectedPreset");
      const std::optional<int> slot = selected && *selected >= 1 && *selected <= 16 ? std::optional<int>(b * 16 + *selected - 1) : std::nullopt;
      if (slot && skippedSlots.count(*slot)) {
        // fica como está
      } else {
        put(result, "bank", b);
        if (slot) put(result, "activePreset", *slot);
        else result.getDynamicObject()->removeProperty("activePreset");
        const auto modules = slot ? presets[*slot].getProperty("modules", Var()) : Var();
        Var defaults = list();
        for (int i = 0; i < layout::moduleCount; ++i) defaults.getArray()->add(factoryModule(i));
        put(result, "modules", modules.isArray() ? clone(modules) : defaults);
      }
    }
  }
  if (const auto active = integer(result, "activePreset")) {
    const auto bankFaders = faders.getProperty(juce::Identifier(juce::String(*active / 16)), Var());
    if (bankFaders.getProperty("mode", "").toString() == "master")
      if (auto* modules = result.getProperty("modules", Var()).getArray()) {
        const auto volumes = bankFaders.getProperty("volumes", Var());
        for (int i = 0; i < modules->size() && volumes.isArray() && i < volumes.size(); ++i) put(modules->getReference(i), "fader", volumes[i]);
      }
  }
  return result;
}

void AppModel::adoptImportedSession(const juce::var& session) {
  // Como o restore do Mac: nada tocando, a sessão nova gravada e mandada inteira para o motor.
  stopSelectedTrack();
  panic();
  metronomeEnabled_ = false;
  selectedLoop_.reset();
  session_ = session;
  {
    const juce::File directory(dataDirectory_);
    directory.createDirectory();
    const juce::File file(directory.getChildFile("native-session.json"));
    (void)file.replaceWithText(juce::JSON::toString(session_, false));
  }
  // loadSession sem reler o arquivo.
  presetBank_ = std::clamp(static_cast<int>(session_.getProperty("bank", 0)), 0, layout::bankCount - 1);
  const auto active = session_.getProperty("activePreset", Var());
  activePreset_ = isNumber(active) ? std::optional<int>(static_cast<int>(active)) : std::nullopt;
  const auto solo = session_.getProperty("soloModule", Var());
  solo_ = isNumber(solo) ? std::optional<int>(static_cast<int>(solo)) : std::nullopt;
  tempo_ = std::clamp(static_cast<double>(session_.getProperty("tempo", 120.0)), 60.0, 300.0);
  numerator_ = std::clamp(static_cast<int>(session_.getProperty("numerator", 4)), 1, 16);
  denominator_ = std::clamp(static_cast<int>(session_.getProperty("denominator", 4)), 1, 16);
  preparePlaylists();
  scanUserFonts();
  for (auto& key : loadedKeys_) key.clear();
  readyFX_.clear();
  applyAll();
  applyMetronome(false);
  loadSelectedFXBank();
  const auto selectedTrack = workspace().getProperty("selectedTrack").toString().toUpperCase().toStdString();
  if (!selectedTrack.empty()) selectUserTrack(selectedTrack, false);
  saveNow();
  if (libraryChanged) libraryChanged();
  notify();
}

// MARK: Import preset / Importar banco

std::optional<std::pair<std::string, bool>> AppModel::inspectPresetTransfer(const juce::File& source, bool bank, int index) {
  std::string error;
  auto archive = readArchive(source, error);
  if (!archive) { presetTransferMessage = "N\xC3\xA3o foi poss\xC3\xADvel ler o arquivo: " + error; notify(); return std::nullopt; }
  std::string refusal;
  if (!archive->transferKind) refusal = "Este arquivo \xC3\xA9 um backup completo. Use Importar backup para abri-lo.";
  else if (!bank && *archive->transferKind == "bank") refusal = "Este arquivo \xC3\xA9 de um banco. Use Importar banco no menu do banco.";
  else if (bank && *archive->transferKind == "preset") refusal = "Este arquivo \xC3\xA9 de um preset. Use Import preset no menu do preset.";
  if (!refusal.empty()) { presetTransferMessage = "N\xC3\xA3o foi poss\xC3\xADvel ler o arquivo: " + refusal; notify(); return std::nullopt; }
  const auto installed = installedKeys(*archive, catalogDownloadsVar(), soundFontDirectory());
  const auto rows = archive->transferRows();
  auto soundName = [&](const std::string& ref) {
    if (startsWith(ref, "user:")) {
      const auto asset = archive->assets.find(ref);
      const auto file = asset != archive->assets.end() ? asset->second.second : ref.substr(5);
      return juce::File::createFileWithoutCheckingPath(juce::String::fromUTF8(file.c_str())).getFileNameWithoutExtension().toStdString();
    }
    const auto* sound = catalog_.sound(ref.substr(6));
    return sound != nullptr ? sound->name : ref.substr(6);
  };
  std::vector<std::optional<std::string>> reasons;
  std::set<std::string> needed;
  for (const auto& row : *rows.getArray()) {
    const auto refs = PortableArchive::rowSounds(row);
    juce::StringArray locked, lost;
    for (const auto& ref : refs) {
      if (startsWith(ref, "fixed:")) {
        const auto* sound = catalog_.sound(ref.substr(6));
        if (sound == nullptr || !canAccess(*sound)) locked.add(juce::String::fromUTF8(soundName(ref).c_str()));
      } else if (!installed.count(ref) && !archive->assets.count(ref)) {
        lost.add(juce::String::fromUTF8(soundName(ref).c_str()));
      }
    }
    if (!locked.isEmpty())
      reasons.push_back(std::string(libraryUnlocked_ ? "timbre fora da biblioteca: " : "precisa da biblioteca desbloqueada: ") + locked.joinIntoString(", ").toStdString());
    else if (!lost.isEmpty())
      reasons.push_back("o SF2 do usu\xC3\xA1rio n\xC3\xA3o veio no arquivo: " + lost.joinIntoString(", ").toStdString());
    else {
      reasons.push_back(std::nullopt);
      needed.insert(refs.begin(), refs.end());
    }
  }
  juce::StringArray downloads;
  for (const auto& ref : needed)
    if (startsWith(ref, "fixed:") && !installed.count(ref)) downloads.add(juce::String::fromUTF8(soundName(ref).c_str()));
  auto label = [&](int i) {
    char number[8];
    std::snprintf(number, sizeof number, "%02d ", i + 1);
    return std::string(number) + text(rows[i], "name").value_or("");
  };
  std::vector<std::string> refused;
  for (std::size_t i = 0; i < reasons.size(); ++i)
    if (reasons[i]) refused.push_back(label(static_cast<int>(i)) + " (" + *reasons[i] + ")");
  const auto name = text(rows[0], "name").value_or("Preset");
  auto joined = [](const std::vector<std::string>& items, const char* separator) {
    std::string result;
    for (const auto& item : items) result += (result.empty() ? "" : separator) + item;
    return result;
  };
  juce::StringArray firstDownloads;
  for (int i = 0; i < std::min(6, downloads.size()); ++i) firstDownloads.add(downloads[i]);
  if (!bank) {
    if (reasons[0]) return std::make_pair("O preset \"" + name + "\" n\xC3\xA3o foi carregado: " + *reasons[0] + ".", false);
    auto message = "Substituir o preset " + std::to_string(index % 16 + 1) + " do banco " + presetBankName(index / 16) + " pelo preset \"" + name + "\"?";
    message += " Os mapeamentos MIDI deste preset continuam como est\xC3\xA3o.";
    if (!downloads.isEmpty()) message += " Timbres a baixar: " + firstDownloads.joinIntoString(", ").toStdString() + ".";
    return std::make_pair(message, true);
  }
  if (std::all_of(reasons.begin(), reasons.end(), [](const auto& reason) { return reason.has_value(); }))
    return std::make_pair("Nenhum preset deste banco foi carregado: " + joined(refused, "; ") + ".", false);
  const auto bankName = text(archive->banks.getProperty("A", Var()), "name").value_or("");
  auto message = "Substituir os presets do banco " + presetBankName(index) + " pelo banco \"" + (bankName.empty() ? std::string("importado") : bankName) + "\"?";
  message += " Os mapeamentos MIDI deste banco continuam como est\xC3\xA3o.";
  if (!downloads.isEmpty()) message += " Timbres a baixar: " + firstDownloads.joinIntoString(", ").toStdString() + (downloads.size() > 6 ? "\xE2\x80\xA6" : ".");
  if (!refused.empty()) message += " N\xC3\xA3o ser\xC3\xA3o carregados (" + std::to_string(refused.size()) + "): " + joined(refused, "; ") + ".";
  return std::make_pair(message, true);
}

void AppModel::importPresetTransfer(const juce::File& source, bool bank, int index) {
  if (backupWork_) return;
  if (!persistenceAvailable_ || applying_ || download_) {
    presetTransferMessage = "Aguarde a opera\xC3\xA7\xC3\xA3o de \xC3\xA1udio ou de biblioteca terminar e tente novamente.";
    notify();
    return;
  }
  auto work = std::make_shared<BackupWork>();
  work->kind = BackupWork::Kind::importTransfer;
  work->source = source;
  work->bank = bank;
  work->index = index;
  work->soundFonts = soundFontDirectory();
  work->media = userMediaDirectory();
  // O plano (o que entra e por quê) é o mesmo da pergunta.
  std::string error;
  work->archive = readArchive(source, error);
  if (!work->archive || !work->archive->transferKind) {
    presetTransferMessage = "N\xC3\xA3o foi poss\xC3\xADvel importar: " + (error.empty() ? std::string("arquivo inv\xC3\xA1lido.") : error);
    notify();
    return;
  }
  work->installed = installedKeys(*work->archive, catalogDownloadsVar(), work->soundFonts);
  work->soundKeys = work->installed;
  const auto rows = work->archive->transferRows();
  for (const auto& row : *rows.getArray()) {
    const auto refs = PortableArchive::rowSounds(row);
    std::optional<std::string> reason;
    for (const auto& ref : refs) {
      if (startsWith(ref, "fixed:")) {
        const auto* sound = catalog_.sound(ref.substr(6));
        if (sound == nullptr || !canAccess(*sound)) reason = "timbre bloqueado";
      } else if (!work->installed.count(ref) && !work->archive->assets.count(ref)) {
        reason = "o SF2 do usu\xC3\xA1rio n\xC3\xA3o veio no arquivo";
      }
    }
    work->reasons.push_back(reason);
    if (!reason) work->needed.insert(refs.begin(), refs.end());
  }
  const auto archive = work.get();
  work->job = [archive](BackupWork& job) {
    for (const auto& ref : job.needed) {
      if (!startsWith(ref, "user:") || job.soundKeys.count(ref)) continue;
      bool outOfSpace = false;
      const auto key = extractAsset(*archive->archive, ref, job.soundFonts, job.media, job.created, outOfSpace);
      if (key) job.soundKeys[ref] = *key;
      else job.failures[ref] = "n\xC3\xA3o foi poss\xC3\xADvel guardar o SF2";
    }
  };
  presetTransferMessage = "Importando\xE2\x80\xA6";
  backupTransfer_ = true;
  backupWork_ = work;
  work->startThread();
  notify();
}

void AppModel::continueTransferImport() {
  auto& work = *backupWork_;
  if (work.stage == BackupWork::Stage::working) {
    std::vector<const CatalogSound*> sounds;
    for (const auto& ref : work.needed) {
      if (!startsWith(ref, "fixed:") || work.soundKeys.count(ref)) continue;
      if (const auto* sound = catalog_.sound(ref.substr(6))) sounds.push_back(sound);
    }
    std::sort(sounds.begin(), sounds.end(), [](const CatalogSound* a, const CatalogSound* b) { return a->byteSize < b->byteSize; });
    if (!sounds.empty()) {
      for (const auto* sound : sounds) work.downloads.push_back(sound->id);
      downloadCatalogSounds(sounds);
      if (download_) {
        work.stage = BackupWork::Stage::downloading;
        presetTransferMessage = "Baixando " + download_->name + "\xE2\x80\xA6";
        notify();
        return;
      }
    }
  }
  if (work.stage == BackupWork::Stage::downloading) {
    if (download_) {
      const auto message = "Baixando " + download_->name + "\xE2\x80\xA6";
      if (message != presetTransferMessage) { presetTransferMessage = message; notify(); }
      return;
    }
  }
  if (auto* downloads = catalogDownloadsVar().getDynamicObject())
    for (const auto& id : work.downloads) {
      const auto key = downloads->getProperty(juce::Identifier(juce::String(id)));
      if (key.isString() && soundFontDirectory().getChildFile(key.toString()).existsAsFile()) work.soundKeys["fixed:" + id] = key.toString().toStdString();
      else if (const auto* sound = catalog_.sound(id)) work.failures["fixed:" + id] = "n\xC3\xA3o foi poss\xC3\xADvel baixar " + sound->name;
    }
  work.stage = BackupWork::Stage::finished;
  scanUserFonts();
  const auto rows = work.archive->transferRows();
  auto label = [&](int i) {
    char number[8];
    std::snprintf(number, sizeof number, "%02d ", i + 1);
    return std::string(number) + text(rows[i], "name").value_or("");
  };
  // As razões da pergunta, mais o que falhou agora.
  std::vector<Var> slots;
  std::vector<std::string> refused;
  const auto factory = [this](int index) { return factoryModule(index); };
  for (int i = 0; i < rows.size(); ++i) {
    const auto& row = rows.getArray()->getReference(i);
    auto& reason = work.reasons[static_cast<std::size_t>(i)];
    if (!reason) {
      juce::StringArray failed;
      for (const auto& ref : PortableArchive::rowSounds(row))
        if (work.failures.count(ref)) failed.add(juce::String::fromUTF8(work.failures[ref].c_str()));
      if (!failed.isEmpty()) reason = failed.joinIntoString(", ").toStdString();
    }
    if (reason) {
      refused.push_back(label(i) + " (" + *reason + ")");
      slots.push_back(Var());
      continue;
    }
    // transferSlot: sem mapeamentos MIDI.
    auto slot = object();
    const auto name = juce::String::fromUTF8(text(row, "name").value_or("").c_str()).substring(0, 20);
    put(slot, "name", name.isEmpty() ? juce::String("Preset") : name);
    put(slot, "color", std::clamp(integer(row, "colorIndex").value_or(0), 0, 15));
    const auto modules = row.getProperty("modules", Var());
    if (modules.isArray() && modules.size() > 0) {
      auto list10 = list();
      for (int m = 0; m < modules.size(); ++m) {
        const auto& moduleRow = modules.getArray()->getReference(m);
        Var module = moduleRow.getProperty("appleModule", Var()).isObject() ? clone(moduleRow.getProperty("appleModule", Var())) : Var();
        if (!module.isObject()) {
          const char* kind = m == 7 ? "synth" : m == 6 ? "organ" : "instrument";
          module = portable::applying(portable::settingsFromPortable(moduleRow.getProperty("settings", Var()), m,
                                                                     factory_.getProperty(kind, Var()).getProperty("apple", Var())),
                                      object());
        }
        adoptVocoder(module, moduleRow.getProperty("settings", Var()), m);
        put(module, "enabled", flag(moduleRow, "enabled").value_or(false));
        put(module, "fader", portable::faderFromDecibels(number(moduleRow, "volumeDb").value_or(0)));
        auto performance = module.getProperty("performance", Var());
        if (!performance.isObject()) { performance = clone(factoryModule(m).getProperty("performance", Var())); put(module, "performance", performance); }
        put(performance, "lowNote", integer(moduleRow, "lowNote").value_or(0));
        put(performance, "highNote", integer(moduleRow, "highNote").value_or(127));
        put(performance, "octave", integer(moduleRow, "octaveShift").value_or(0));
        put(performance, "sustain", flag(moduleRow, "sustainInputEnabled").value_or(true));
        put(performance, "modulation", flag(moduleRow, "modulationInputEnabled").value_or(true));
        const auto id = text(moduleRow, "timbreId");
        const auto key = id ? work.soundKeys.find(*id) : work.soundKeys.end();
        if (key != work.soundKeys.end()) put(module, "soundFontKey", juce::String::fromUTF8(key->second.c_str()));
        else module.getDynamicObject()->removeProperty("soundFontKey");
        list10.getArray()->add(module);
      }
      put(slot, "modules", filledModules(list10, factory));
    }
    slots.push_back(slot);
  }
  work.created.clear();  // os SF2 já são da biblioteca, mesmo que nada abaixo entre
  const auto name = text(rows[0], "name").value_or("Preset");
  const bool bank = work.bank;
  const int index = work.index;
  const auto info = work.archive->banks.getProperty("A", Var());
  backupWork_.reset();
  auto& presets = presetsArray();
  if (!bank) {
    if (!slots[0].isObject()) {
      presetTransferMessage = "O preset \"" + name + "\" n\xC3\xA3o foi carregado: " + refused.front().substr(refused.front().find('(') + 1);
      if (!presetTransferMessage.empty() && presetTransferMessage.back() == ')') presetTransferMessage.back() = '.';
      saveNow();
      notify();
      return;
    }
    auto slot = slots[0];
    const auto mappings = presets[index].getProperty("faderMappings", Var());
    if (mappings.isObject()) put(slot, "faderMappings", clone(mappings));
    recall(index, slot);
    presetTransferMessage = "Preset \"" + name + "\" importado.";
    notify();
    return;
  }
  if (std::none_of(slots.begin(), slots.end(), [](const Var& slot) { return slot.isObject(); })) {
    std::string list;
    for (const auto& item : refused) list += (list.empty() ? "" : "; ") + item;
    presetTransferMessage = "Nenhum preset foi carregado: " + list + ".";
    saveNow();
    notify();
    return;
  }
  storeActivePreset();
  const int start = index * layout::slotsPerBank;
  for (int i = 0; i < layout::slotsPerBank; ++i) {
    if (!slots[static_cast<std::size_t>(i)].isObject()) continue;
    auto slot = slots[static_cast<std::size_t>(i)];
    const auto mappings = presets[start + i].getProperty("faderMappings", Var());
    if (mappings.isObject()) put(slot, "faderMappings", clone(mappings));
    presets.set(start + i, slot);
  }
  {
    const auto volumes = info.getProperty("masterVolumes", Var());
    const auto stored = text(info, "faderMode").value_or("");
    static const char* const modes[] = {"default", "master", "bank2"};
    const juce::String mode = stored == "master" ? "master" : (stored == "bank2" || stored == "remap2") ? "bank2" : stored == "default" ? "default" : modes[bankFaderMode(index)];
    auto levels = list();
    if (volumes.isArray() && (volumes.size() == 8 || volumes.size() == layout::moduleCount))
      for (const auto& value : *volumes.getArray()) levels.getArray()->add(portable::faderFromDecibels(static_cast<double>(value)));
    else
      for (double value : bankVolumes(index)) levels.getArray()->add(value);
    auto& space = workspace();
    auto faders = space.getProperty("bankFaders");
    if (!faders.isObject()) faders = object();
    auto settings = object();
    put(settings, "mode", mode);
    put(settings, "volumes", levels);
    put(faders, juce::String(index), settings);
    space.setProperty("bankFaders", faders);
  }
  const auto bankName = juce::String::fromUTF8(text(info, "name").value_or("").c_str()).substring(0, 12).toStdString();
  if (!bankName.empty()) renamePresetBank(index, bankName);
  if (activePreset_ && *activePreset_ / layout::slotsPerBank == index) {
    const int active = *activePreset_;
    activePreset_.reset();  // a lista já tem o preset novo: recall não grava o atual por cima
    recall(active, juce::var());
  } else {
    saveNow();
  }
  presetTransferMessage = "Banco \"" + (bankName.empty() ? presetBankName(index) : bankName) + "\" importado.";
  if (!refused.empty()) {
    std::string list;
    for (const auto& item : refused) list += (list.empty() ? "" : "; ") + item;
    presetTransferMessage += " N\xC3\xA3o foram carregados (" + std::to_string(refused.size()) + "): " + list + ".";
  }
  notify();
}

// MARK: tick

void AppModel::pollBackup() {
  if (!backupWork_) return;
  auto& work = *backupWork_;
  if (work.stage == BackupWork::Stage::working && !work.done) return;
  if (work.stage == BackupWork::Stage::working) work.stopThread(1000);
  const bool exporting = work.kind == BackupWork::Kind::exportBackup || work.kind == BackupWork::Kind::exportTransfer;
  if (exporting) {
    const bool backup = work.kind == BackupWork::Kind::exportBackup;
    if (!work.error.empty()) {
      if (backup) backupMessage = "Falha ao criar backup: " + work.error;
      else presetTransferMessage = "N\xC3\xA3o foi poss\xC3\xADvel exportar: " + work.error;
    } else {
      readyExport_ = ReadyExport{work.output, backup ? ReadyExport::Kind::backup : ReadyExport::Kind::transfer};
      if (!backup) presetTransferMessage = "Os mapeamentos MIDI n\xC3\xA3o v\xC3\xA3o no arquivo.";
    }
    backupWork_.reset();
    notify();
    return;
  }
  if (!work.error.empty()) {
    for (const auto& folder : work.created) folder.deleteRecursively();
    if (work.kind == BackupWork::Kind::importBackup) backupMessage = "N\xC3\xA3o foi poss\xC3\xADvel importar o backup: " + work.error;
    else presetTransferMessage = "N\xC3\xA3o foi poss\xC3\xADvel importar: " + work.error;
    backupWork_.reset();
    notify();
    return;
  }
  if (work.kind == BackupWork::Kind::importBackup) continueBackupImport();
  else continueTransferImport();
}

}  // namespace bk
