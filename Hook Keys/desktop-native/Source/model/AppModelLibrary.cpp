// Biblioteca de timbres do AppModel: SF2 salvos, troca de timbre com os padrões do catálogo, download
// e desbloqueio. Porta do BronzeNativeAppModel.swift (loadLibrarySoundFont, downloadCatalogSounds,
// installCatalogDownload, removeLibrarySoundFonts) e do BronzeNativeAccount.swift.

#include "model/AppModel.h"

#include "model/LibraryJobs.h"
#include "model/Portable.h"

#include <algorithm>
#include <cmath>

namespace bk {

namespace {

constexpr const char* kLibraryHost = "pub-1b271ca25cc347ce82f835a8125d6d93.r2.dev";
constexpr const char* kActivationURL = "https://hookupdate7.up.railway.app/api/orangekey/library/activate";

juce::DynamicObject& objectOf(juce::var& value) {
  if (value.getDynamicObject() == nullptr) value = juce::var(new juce::DynamicObject());
  return *value.getDynamicObject();
}

juce::var deepCopy(const juce::var& value) {
  if (!value.isObject() && !value.isArray()) return value;  // JSON::parse só lê objeto ou lista
  return juce::JSON::parse(juce::JSON::toString(value, true));
}

bool boolOf(const juce::var& object, const char* key, bool fallback) {
  const auto value = object.getProperty(key, juce::var());
  return value.isVoid() || value.isUndefined() ? fallback : static_cast<bool>(value);
}

std::optional<std::string> keyOf(const juce::var& module) {
  const auto value = module.getProperty("soundFontKey", juce::var());
  if (!value.isString() || value.toString().isEmpty()) return std::nullopt;
  return value.toString().toStdString();
}

bool isUuid(const juce::String& text) {
  if (text.length() != 36 || !text.containsOnly("0123456789abcdefABCDEF-")) return false;
  for (int i : {8, 13, 18, 23}) if (text[i] != '-') return false;
  return text.removeCharacters("-").length() == 32;
}

/// BronzeNativeBackup.fileName(user:) sem o "UserBK_" e com .sf2.
juce::String safeFileName(const std::string& name) {
  juce::String out;
  for (auto character : juce::String(name)) {
    if (character < 32 || character == 127 || juce::String("<>:\"/\\|?*").containsChar(character)) continue;
    out += juce::String::charToString(character);
  }
  out = out.trim();
  if (out.isEmpty()) out = "Usuario";
  return out.substring(0, 60) + ".sf2";
}

bool validSoundFontFile(const juce::File& file) {
  juce::FileInputStream input(file);
  char header[12] = {};
  return input.openedOk() && input.read(header, 12) == 12 && std::string(header, 4) == "RIFF" && std::string(header + 8, 4) == "sfbk";
}

}  // namespace

// MARK: estado

juce::File AppModel::soundFontDirectory() const { return juce::File(dataDirectory_).getChildFile("UserSoundFonts"); }

juce::File AppModel::libraryStateFile() const { return juce::File(dataDirectory_).getChildFile("library.json"); }

void AppModel::loadLibrary() {
  catalog_.load(juce::File(resources_).getChildFile("InstrumentCatalog.json"));
  const auto state = juce::JSON::parse(libraryStateFile());
  libraryUnlocked_ = static_cast<bool>(state.getProperty("unlocked", false));
  libraryToken_ = state.getProperty("token", juce::var()).toString().toStdString();
  // Downloads interrompidos (app fechado no meio) não voltam.
  soundFontDirectory().getChildFile(".downloads").deleteRecursively();
  scanUserFonts();
}

void AppModel::saveLibraryState() {
  auto* object = new juce::DynamicObject();
  object->setProperty("unlocked", libraryUnlocked_);
  if (!libraryToken_.empty()) object->setProperty("token", juce::String(libraryToken_));
  const auto file = libraryStateFile();
  file.getParentDirectory().createDirectory();
  (void)file.replaceWithText(juce::JSON::toString(juce::var(object), true));
}

void AppModel::scanUserFonts() {
  userFonts_.clear();
  const auto root = soundFontDirectory();
  for (const auto& directory : root.findChildFiles(juce::File::findDirectories, false)) {
    if (!isUuid(directory.getFileName())) continue;
    for (const auto& file : directory.findChildFiles(juce::File::findFiles, false)) {
      if (file.isHidden() || file.getFileExtension().toLowerCase() != ".sf2") continue;
      userFonts_.push_back({(directory.getFileName() + "/" + file.getFileName()).toStdString(), file.getFullPathName().toStdString(),
                            file.getFileNameWithoutExtension().toStdString(), file.getSize()});
    }
  }
  std::sort(userFonts_.begin(), userFonts_.end(), [](const UserFont& a, const UserFont& b) {
    return juce::String(a.name).compareNatural(juce::String(b.name)) < 0;
  });
}

juce::var AppModel::catalogDownloadsVar() const {
  return session_.getProperty("workspace", juce::var()).getProperty("catalogDownloads", juce::var());
}

std::optional<std::string> AppModel::soundIDForKey(const std::string& key) const {
  if (auto* object = catalogDownloadsVar().getDynamicObject())
    for (const auto& property : object->getProperties())
      if (property.value.toString().toStdString() == key) return property.name.toString().toStdString();
  return std::nullopt;
}

const UserFont* AppModel::fontForKey(const std::string& key) const {
  for (const auto& font : userFonts_) if (font.key == key) return &font;
  return nullptr;
}

std::vector<const UserFont*> AppModel::userOnlyFonts() const {
  std::vector<const UserFont*> out;
  for (const auto& font : userFonts_) if (!soundIDForKey(font.key)) out.push_back(&font);
  return out;
}

std::int64_t AppModel::userOnlyBytes() const {
  std::int64_t total = 0;
  for (const auto* font : userOnlyFonts()) total += font->bytes;
  return total;
}

const UserFont* AppModel::catalogFont(const std::string& soundID) const {
  const auto key = catalogDownloadsVar().getProperty(juce::Identifier(juce::String(soundID)), juce::var());
  if (!key.isString()) return nullptr;
  return fontForKey(key.toString().toStdString());
}

bool AppModel::catalogNeedsUpdate(const CatalogSound& sound) const {
  if (sound.objectKey.empty()) return false;
  const auto installs = session_.getProperty("workspace", juce::var()).getProperty("catalogInstalls", juce::var());
  const auto install = installs.getProperty(juce::Identifier(juce::String(sound.id)), juce::var());
  if (!install.isObject()) return true;
  return static_cast<int>(install.getProperty("version", 0)) != sound.version ||
         install.getProperty("objectKey", juce::var()).toString().toStdString() != sound.objectKey;
}

const UserFont* AppModel::moduleFont(int index) const {
  if (!layout::isSampleModule(index)) return nullptr;
  auto* self = const_cast<AppModel*>(this);
  const auto key = keyOf(self->moduleVar(index));
  return key ? fontForKey(*key) : nullptr;
}

const CatalogSound* AppModel::catalogSound(int index) const {
  const auto* font = moduleFont(index);
  if (font == nullptr) return nullptr;
  const auto id = soundIDForKey(font->key);
  return id ? catalog_.sound(*id) : nullptr;
}

bool AppModel::lockedKey(const std::string& key) const {
  const auto id = soundIDForKey(key);
  const auto* sound = id ? catalog_.sound(*id) : nullptr;
  return sound != nullptr && !canAccess(*sound);
}

ModuleContext AppModel::moduleContext(int index, const juce::var& module) const {
  ModuleContext context;
  context.tempo = tempo_;
  context.numerator = numerator_;
  context.denominator = denominator_;
  const auto global = session_.getProperty("workspace", juce::var()).getProperty("globalVelocity", juce::var());
  if (auto* curve = global.getProperty("curve", juce::var()).getArray(); curve != nullptr && curve->size() == 5)
    for (int i = 0; i < 5; ++i) context.globalCurve[static_cast<std::size_t>(i)] = std::clamp(static_cast<int>(curve->getReference(i)), 0, 127);
  if (auto* inputs = global.getProperty("inputs", juce::var()).getArray(); inputs != nullptr && inputs->size() == 5)
    for (int i = 0; i < 5; ++i) context.globalInputs[static_cast<std::size_t>(i)] = std::clamp(static_cast<int>(inputs->getReference(i)), 0, 127);
  if (layout::isSampleModule(index)) {
    if (const auto key = keyOf(module)) {
      const auto id = soundIDForKey(*key);
      if (const auto* sound = id ? catalog_.sound(*id) : nullptr) {
        context.pedalNoise = catalog_.acceptsPedalNoise(*sound);
        context.releaseNoise = catalog_.acceptsReleaseNoise(*sound);
        context.felt = catalog_.acceptsFelt(*sound);
      }
    }
  }
  return context;
}

// MARK: troca de timbre

juce::var AppModel::settingsForSound(const CatalogSound* sound, int index) const {
  const char* factoryKey = index == 7 ? "synth" : index == 6 ? "organ" : "instrument";
  const auto factory = factory_.getProperty(factoryKey, juce::var()).getProperty("apple", juce::var());
  if (sound != nullptr) {
    if (sound->applyModuleDefaults) return portable::settingsFromPortable(sound->defaults, index, factory);
  } else if (const auto* category = catalog_.userDefaultsCategory(); category != nullptr && category->applyModuleDefaults) {
    // Timbres User herdam a configuração da categoria Grand Piano.
    return portable::settingsFromPortable(category->defaults, index, factory);
  }
  return deepCopy(factory);
}

std::optional<juce::var> AppModel::timbreDefaults(int index) const {
  // timbreDefaults(moduleIndex:) do Mac: os padrões do catálogo, ou os da categoria dos timbres User.
  if (const auto* sound = catalogSound(index)) {
    if (!sound->applyModuleDefaults) return std::nullopt;
    return settingsForSound(sound, index);
  }
  if (moduleFont(index) == nullptr) return std::nullopt;
  const auto* category = catalog_.userDefaultsCategory();
  if (category == nullptr || !category->applyModuleDefaults) return std::nullopt;
  return settingsForSound(nullptr, index);
}

void AppModel::resetEnvelopePage(int index) {
  // resetModulePage(.envelope) do Mac: o envelope de fábrica (bateria com o Release no máximo) e,
  // com padrões do timbre, o performance e o tone deles.
  const auto defaults = timbreDefaults(index);
  const char* factoryKey = index == 7 ? "synth" : index == 6 ? "organ" : "instrument";
  const auto factory = defaults ? *defaults : factory_.getProperty(factoryKey, juce::var()).getProperty("apple", juce::var());
  auto envelope = deepCopy(factory.getProperty("envelope", juce::var()));
  if (!envelope.isObject()) envelope = deepCopy(factoryModule(index).getProperty("envelope", juce::var()));
  if (const auto* sound = catalogSound(index); sound != nullptr && sound->isDrum && envelope.getDynamicObject() != nullptr)
    envelope.getDynamicObject()->setProperty("releaseMs", 25000.0);
  if (defaults) {
    juce::DynamicObject::Ptr module = new juce::DynamicObject();
    module->setProperty("performance", performanceValue(index));
    const auto applied = portable::applying(*defaults, juce::var(module.get()));
    const auto performance = applied.getProperty("performance", juce::var());
    if (performance.isObject()) replacePerformance(index, performance);
    const auto tone = defaults->getProperty("tone", juce::var());
    if (tone.isObject()) replaceModulePart(index, Part::tone, tone);
  }
  if (envelope.isObject()) replaceModulePart(index, Part::envelope, envelope);
}

juce::var AppModel::selectingLibrarySound(const juce::var& module, const std::string& key, const CatalogSound* sound,
                                          const CatalogSound* previous, int index) const {
  juce::var result = deepCopy(module);
  const std::string soundID = sound ? sound->id : std::string(), previousID = previous ? previous->id : std::string();
  const bool ownDefaults = soundID != previousID && ((sound && sound->hasOwnDefaults) || (previous && previous->hasOwnDefaults));
  const std::optional<std::string> category = sound ? std::optional<std::string>(sound->categoryID) : std::nullopt;
  const std::optional<std::string> previousCategory = previous ? std::optional<std::string>(previous->categoryID) : std::nullopt;
  if (!keyOf(module) || previousCategory != category || ownDefaults) {
    result = portable::applying(settingsForSound(sound, index), module);
    // Velocity Global continua Global ao trocar de timbre: é a curva do teclado de quem toca.
    const auto before = module.getProperty("performance", juce::var());
    auto next = result.getProperty("performance", juce::var());
    if (static_cast<int>(before.getProperty("velocityMode", -1)) == 5 && next.getDynamicObject() != nullptr) {
      auto* p = next.getDynamicObject();
      p->setProperty("velocityMode", 5);
      p->setProperty("velocityCurve", deepCopy(before.getProperty("velocityCurve", juce::var())));
      const auto inputs = before.getProperty("velocityInputs", juce::var());
      if (inputs.isArray()) p->setProperty("velocityInputs", deepCopy(inputs)); else p->removeProperty("velocityInputs");
    }
  }
  objectOf(result).setProperty("soundFontKey", juce::String(key));
  objectOf(result).setProperty("enabled", true);
  return result;
}

bool AppModel::selectSoundFont(int module, const std::string& key, const CatalogSound* sound, bool vocoderSound) {
  controlError.clear();
  downloadedSoundID_.reset();
  if (!layout::isSampleModule(module) || applying_ || engine_.runtime() == nullptr) {
    controlError = "Aguarde o motor ficar pronto para selecionar o timbre.";
    return false;
  }
  if (fontForKey(key) == nullptr) {
    controlError = "SF2 ausente. Baixe o timbre de novo.";
    return false;
  }
  const auto before = deepCopy(moduleVar(module));
  const auto* previous = catalogSound(module);
  // Pela biblioteca normal o timbre entra no lugar do Vocoder; pela aba Biblioteca dele, vira o som dele.
  std::optional<Vocoder> keep;
  if (vocoderSound && isVocoder(module)) keep = vocoder(module);
  moduleVar(module) = selectingLibrarySound(before, key, sound, previous, module);
  objectOf(moduleVar(module)).removeProperty("vocoder");
  if (keep) {
    keep->carrier = Vocoder::libraryCarrier;
    objectOf(moduleVar(module)).setProperty("vocoder", keep->toVar());
  }
  applying_ = true;
  applySnapshot(modules());
  applying_ = false;
  if (loadedKeys_[static_cast<std::size_t>(module)] != key) {
    // O motor não carregou: o módulo volta como estava.
    moduleVar(module) = before;
    applying_ = true;
    applySnapshot(modules());
    applying_ = false;
    controlError = "Não foi possível carregar o timbre " + juce::File(fontForKey(key)->path).getFileName().toStdString() +
                   " no módulo " + std::to_string(layout::moduleNumber(module)) + ".";
    notify();
    return false;
  }
  saveNow();
  notify();
  return true;
}

void AppModel::clearSoundFont(int module) {
  if (!layout::isSampleModule(module) || applying_) return;
  if (boolOf(moduleVar(module), "enabled", false)) toggleModuleEnabled(module);
  if (auto* runtime = engine_.runtime()) runtime->unloadSoundFont(static_cast<std::size_t>(module));
  loadedKeys_[static_cast<std::size_t>(module)].clear();
  auto& object = objectOf(moduleVar(module));
  object.removeProperty("soundFontKey");
  object.removeProperty("vocoder");
  syncVocoderEngine();
  // envelope.selectSound(drum: false): volta o Release de antes do kit de bateria.
  auto envelope = object.getProperty("envelope");
  if (auto* e = envelope.getDynamicObject(); e != nullptr && e->hasProperty("releaseBeforeDrumMs")) {
    e->setProperty("releaseMs", e->getProperty("releaseBeforeDrumMs"));
    e->removeProperty("releaseBeforeDrumMs");
  }
  // O Bronze Drummer não é um SF2 do módulo: o Clean também tira o kit (o salvo continua guardado).
  removeDrummerKit(module);
  scheduleSave();
  notify();
}

bool AppModel::importSoundFont(int module, const juce::File& file) {
  controlError.clear();
  if (userFontLimitReached()) {
    controlError = "Sem a biblioteca desbloqueada, User aceita até 10 SF2. Apague um SF2 (segure o botão dele) para adicionar outro.";
    return false;
  }
  if (file.getFileExtension().toLowerCase() != ".sf2" || !validSoundFontFile(file)) {
    controlError = "O arquivo escolhido não é um timbre SF2 válido.";
    return false;
  }
  const auto directory = soundFontDirectory().getChildFile(juce::Uuid().toDashedString().toUpperCase());
  const auto destination = directory.getChildFile(file.getFileName());
  if (!directory.createDirectory() || !file.copyFileTo(destination)) {
    directory.deleteRecursively();
    controlError = "Não foi possível copiar o SF2 para o app.";
    return false;
  }
  scanUserFonts();
  const auto key = (directory.getFileName() + "/" + destination.getFileName()).toStdString();
  if (!selectSoundFont(module, key, nullptr)) {
    directory.deleteRecursively();
    scanUserFonts();
    return false;
  }
  return true;
}

void AppModel::removeUserFont(const std::string& key) {
  if (applying_ || soundIDForKey(key) || fontForKey(key) == nullptr) return;
  const juce::File file(fontForKey(key)->path);
  file.deleteFile();
  if (file.getParentDirectory().getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 0) file.getParentDirectory().deleteRecursively();
  forgetRemovedFonts({key});
}

void AppModel::removeCatalogSounds(const std::vector<const CatalogSound*>& sounds) {
  if (applying_ || job_ != nullptr) {
    downloadError_ = "Aguarde a operação atual terminar para apagar os timbres.";
    return;
  }
  downloadError_.clear();
  std::set<std::string> keys;
  for (const auto* sound : sounds) {
    const auto* font = sound ? catalogFont(sound->id) : nullptr;
    if (font == nullptr) continue;
    const juce::File file(font->path);
    file.deleteFile();
    if (file.getParentDirectory().getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 0) file.getParentDirectory().deleteRecursively();
    keys.insert(font->key);
  }
  forgetRemovedFonts(keys);
}

void AppModel::forgetRemovedFonts(const std::set<std::string>& keys) {
  if (keys.empty()) return;
  for (int index : layout::moduleIDs) {
    const auto key = keyOf(moduleVar(index));
    if (key && keys.count(*key)) clearSoundFont(index);
  }
  auto forget = [&keys](juce::var& modulesValue) {
    if (auto* list = modulesValue.getArray()) {
      for (auto& module : *list) {
        const auto key = keyOf(module);
        if (!key || !keys.count(*key)) continue;
        auto& object = objectOf(module);
        object.removeProperty("soundFontKey");
        object.setProperty("enabled", false);
      }
    }
  };
  for (auto& slot : presetsArray()) {
    auto modulesValue = slot.getProperty("modules", juce::var());
    forget(modulesValue);
  }
  auto favorites = workspace().getProperty("presetFavorites");
  if (auto* list = favorites.getArray()) {
    for (auto& favorite : *list) {
      auto modulesValue = favorite.getProperty("preset", juce::var()).getProperty("modules", juce::var());
      forget(modulesValue);
    }
  }
  auto downloads = workspace().getProperty("catalogDownloads");
  auto installs = workspace().getProperty("catalogInstalls");
  if (auto* object = downloads.getDynamicObject()) {
    juce::StringArray removed;
    for (const auto& property : object->getProperties())
      if (keys.count(property.value.toString().toStdString())) removed.add(property.name.toString());
    for (const auto& id : removed) {
      object->removeProperty(id);
      if (auto* install = installs.getDynamicObject()) install->removeProperty(id);
      if (downloadedSoundID_ && *downloadedSoundID_ == id.toStdString()) downloadedSoundID_.reset();
    }
  }
  scanUserFonts();
  saveNow();
  notify();
}

// MARK: download

bool AppModel::downloadQueued(const std::string& soundID) const {
  return std::find(downloadQueue_.begin(), downloadQueue_.end(), soundID) != downloadQueue_.end();
}

void AppModel::downloadCatalogSounds(const std::vector<const CatalogSound*>& sounds) {
  downloadError_.clear();
  if (!persistenceAvailable_) {
    downloadError_ = "O salvamento da sessão está indisponível. Feche e abra o app para tentar novamente; os timbres salvos serão mantidos.";
    return;
  }
  std::vector<std::string> remaining;
  for (const auto* sound : sounds) {
    if (sound == nullptr || !canAccess(*sound) || std::find(remaining.begin(), remaining.end(), sound->id) != remaining.end()) continue;
    if (downloadQueued(sound->id) || (download_ && download_->id == sound->id)) continue;
    if (catalogFont(sound->id) != nullptr && !catalogNeedsUpdate(*sound)) continue;
    remaining.push_back(sound->id);
  }
  if (remaining.empty()) return;
  downloadQueue_.insert(downloadQueue_.end(), remaining.begin(), remaining.end());
  if (download_) {
    download_->total += static_cast<int>(remaining.size());
    notify();
    return;
  }
  download_ = DownloadStatus{};
  download_->total = static_cast<int>(remaining.size());
  startNextDownload();
}

void AppModel::startNextDownload() {
  while (!downloadQueue_.empty()) {
    const auto id = downloadQueue_.front();
    downloadQueue_.erase(downloadQueue_.begin());
    const auto* sound = catalog_.sound(id);
    if (sound == nullptr || !download_) continue;
    const juce::URL url(juce::String(sound->objectKey));
    if (!url.getScheme().equalsIgnoreCase("https") || url.getDomain() != kLibraryHost) {
      downloadError_ = sound->name + ": Este timbre não está disponível para download.";
      continue;
    }
    download_->id = sound->id;
    download_->name = sound->name;
    download_->received = download_->expected = 0;
    download_->installing = false;
    const auto target = soundFontDirectory().getChildFile(".downloads").getChildFile(juce::Uuid().toDashedString() + ".download");
    job_ = std::make_unique<CatalogDownloadJob>(sound->id, url, target);
    job_->startThread();
    notify();
    return;
  }
  // Fila vazia: termina e troca os arquivos antigos de timbres atualizados.
  job_.reset();
  download_.reset();
  if (!pendingReplacements_.empty()) {
    const auto replaced = pendingReplacements_;
    pendingReplacements_.clear();
    retireReplacedFonts(replaced);
  }
  notify();
}

void AppModel::pollDownload() {
  if (job_ == nullptr || !download_) return;
  const auto state = job_->state();
  if (state == CatalogDownloadJob::running) {
    const auto received = job_->received(), expected = job_->expected();
    if (received != download_->received || expected != download_->expected) {
      download_->received = std::max(download_->received, received);
      if (expected > 0) download_->expected = expected;
      if (libraryChanged) libraryChanged();
    }
    return;
  }
  const auto target = job_->target();
  const auto id = job_->soundID();
  const auto error = job_->error();
  job_.reset();
  if (state == CatalogDownloadJob::finished) {
    if (const auto* sound = catalog_.sound(id)) {
      download_->installing = true;
      installDownload(target, *sound);
    }
    if (download_) download_->completed += 1;
    startNextDownload();
    return;
  }
  target.deleteFile();
  if (state == CatalogDownloadJob::failed) downloadError_ = download_->name + ": " + error;
  downloadQueue_.clear();
  download_->total = 0;
  startNextDownload();
}

void AppModel::cancelCatalogDownload() {
  downloadQueue_.clear();
  if (job_ != nullptr) job_->signalThreadShouldExit();
}

void AppModel::installDownload(const juce::File& file, const CatalogSound& sound) {
  // Baixar não carrega o timbre nem muda o som atual: só guarda o arquivo.
  const auto directory = soundFontDirectory().getChildFile(juce::Uuid().toDashedString().toUpperCase());
  const auto destination = directory.getChildFile(safeFileName(sound.name));
  if (!directory.createDirectory() || !file.moveFileTo(destination)) {
    directory.deleteRecursively();
    file.deleteFile();
    downloadError_ = sound.name + ": não foi possível salvar o timbre no disco.";
    return;
  }
  const auto key = (directory.getFileName() + "/" + destination.getFileName()).toStdString();
  auto& space = workspace();
  if (!space.getProperty("catalogDownloads").isObject()) space.setProperty("catalogDownloads", juce::var(new juce::DynamicObject()));
  if (!space.getProperty("catalogInstalls").isObject()) space.setProperty("catalogInstalls", juce::var(new juce::DynamicObject()));
  auto* downloads = space.getProperty("catalogDownloads").getDynamicObject();
  auto* installs = space.getProperty("catalogInstalls").getDynamicObject();
  const juce::Identifier soundID(juce::String(sound.id));
  const auto previous = downloads->getProperty(soundID);
  downloads->setProperty(soundID, juce::String(key));
  auto* install = new juce::DynamicObject();
  install->setProperty("version", sound.version);
  install->setProperty("objectKey", juce::String(sound.objectKey));
  installs->setProperty(soundID, juce::var(install));
  scanUserFonts();
  downloadedSoundID_ = sound.id;
  saveNow();
  if (previous.isString() && previous.toString().toStdString() != key) pendingReplacements_[previous.toString().toStdString()] = key;
}

void AppModel::retireReplacedFonts(const std::map<std::string, std::string>& replacements) {
  // Uma versão nova de um timbre fica num arquivo novo: presets e módulos passam para ele e o antigo sai.
  if (replacements.empty() || applying_) return;
  storeActivePreset();
  auto replace = [&replacements](juce::var& modulesValue) {
    bool changed = false;
    if (auto* list = modulesValue.getArray()) {
      for (auto& module : *list) {
        const auto key = keyOf(module);
        if (!key) continue;
        const auto found = replacements.find(*key);
        if (found == replacements.end()) continue;
        objectOf(module).setProperty("soundFontKey", juce::String(found->second));
        changed = true;
      }
    }
    return changed;
  };
  for (auto& slot : presetsArray()) {
    auto modulesValue = slot.getProperty("modules", juce::var());
    replace(modulesValue);
  }
  if (replace(modules())) {
    applying_ = true;
    applySnapshot(modules());
    applying_ = false;
  }
  for (const auto& entry : replacements) {
    if (const auto* font = fontForKey(entry.first)) {
      const juce::File file(font->path);
      file.deleteFile();
      if (file.getParentDirectory().getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 0) file.getParentDirectory().deleteRecursively();
    }
  }
  scanUserFonts();
  saveNow();
}

// MARK: desbloqueio

void AppModel::unlockLibrary(const std::string& email, const std::string& cpf, std::function<void(bool, std::string)> done) {
  if (request_ != nullptr) return;
  if (libraryUnlocked_) { if (done) done(true, {}); return; }
  auto* body = new juce::DynamicObject();
  body->setProperty("email", juce::String(email).trim());
  body->setProperty("cpf", juce::String(cpf).trim());
  request_ = std::make_unique<LibraryRequest>(juce::URL(kActivationURL), juce::JSON::toString(juce::var(body), true));
  requestDone_ = std::move(done);
  request_->startThread();
  notify();
}

void AppModel::pollRequest() {
  if (request_ == nullptr || !request_->done()) return;
  const int status = request_->status();
  const auto response = request_->response();
  request_.reset();
  const bool ok = status >= 200 && status < 300 && static_cast<bool>(response.getProperty("ok", false)) &&
                  static_cast<bool>(response.getProperty("libraryUnlocked", false));
  std::string message;
  if (ok) {
    libraryUnlocked_ = true;
    const auto token = response.getProperty("accessToken", juce::var()).toString();
    if (token.length() == 64) libraryToken_ = token.toStdString();
    saveLibraryState();
    // Os timbres que estavam bloqueados no preset atual passam a tocar (e o Bronze Drummer também).
    applying_ = true;
    applySnapshot(modules());
    applying_ = false;
    syncDrummerEngine();
    const auto limit = response.getProperty("monthlyUnlockLimit", juce::var());
    if (!limit.isVoid()) message = std::to_string(static_cast<int>(limit));
  } else {
    const auto error = response.getProperty("error", juce::var());
    // Sem resposta do servidor (sem internet) é o "Não foi possível conectar" do Mac.
    message = status == 0 ? "Não foi possível conectar. Tente novamente."
              : error.isString() ? error.toString().toStdString() : "Não foi possível validar o cadastro agora.";
  }
  auto done = std::move(requestDone_);
  requestDone_ = nullptr;
  if (done) done(ok, message);
  notify();
}


// MARK: Favorites

namespace {

std::vector<AppModel::Favorite> favoritesIn(const juce::var& session, const char* key, const char* field) {
  std::vector<AppModel::Favorite> result;
  const auto list = session.getProperty("workspace", juce::var()).getProperty(key, juce::var());
  if (const auto* array = list.getArray())
    for (const auto& value : *array) {
      AppModel::Favorite favorite;
      favorite.id = value.getProperty("id", "").toString().toUpperCase().toStdString();
      favorite.name = value.getProperty("name", "").toString().toStdString();
      favorite.data = value.getProperty(field, juce::var());
      if (!favorite.id.empty() && favorite.data.isObject()) result.push_back(std::move(favorite));
    }
  return result;
}

}  // namespace

std::vector<AppModel::Favorite> AppModel::moduleFavorites() const { return favoritesIn(session_, "moduleFavorites", "module"); }
std::vector<AppModel::Favorite> AppModel::presetFavorites() const { return favoritesIn(session_, "presetFavorites", "preset"); }

std::string AppModel::favoriteLabel(int position, const std::string& name) {
  char number[8];
  std::snprintf(number, sizeof number, "%03d", position + 1);
  return std::string(number) + " - " + name;
}

std::string AppModel::moduleFavoriteLabel(const Favorite& favorite) const {
  const auto list = moduleFavorites();
  const auto found = std::find_if(list.begin(), list.end(), [&](const Favorite& item) { return item.id == favorite.id; });
  return favoriteLabel(static_cast<int>(found - list.begin()), favorite.name);
}

std::string AppModel::presetFavoriteLabel(const Favorite& favorite) const {
  const auto list = presetFavorites();
  const auto found = std::find_if(list.begin(), list.end(), [&](const Favorite& item) { return item.id == favorite.id; });
  return favoriteLabel(static_cast<int>(found - list.begin()), favorite.name);
}

namespace {

/// O timbre da biblioteca de um favorito; um timbre apagado do aparelho ainda é achado pelo nome.
const CatalogSound* favoriteSound(const AppModel& model, const Catalog& catalog, const AppModel::Favorite& favorite,
                                  const std::function<std::optional<std::string>(const std::string&)>& soundID) {
  const auto key = keyOf(favorite.data);
  if (!key) return nullptr;
  if (const auto id = soundID(*key)) return catalog.sound(*id);
  if (model.fontForKey(*key) != nullptr) return nullptr;
  for (const auto& category : catalog.categories())
    for (const auto& sound : category.sounds)
      if (sound.name == favorite.name) return &sound;
  return nullptr;
}

}  // namespace

std::vector<AppModel::FavoriteSection> AppModel::favoriteSections() const {
  std::vector<FavoriteSection> result;
  for (const auto& category : catalog_.categories())
    if (std::any_of(category.sounds.begin(), category.sounds.end(), [](const CatalogSound& sound) { return !sound.section; }))
      result.push_back({category.name, category.color, {}});
  for (const auto& category : catalog_.categories())
    for (const auto& sound : category.sounds)
      if (sound.section && std::none_of(result.begin(), result.end(), [&](const FavoriteSection& section) {
            return (section.color && *section.color == sound.color) || section.name == *sound.section;
          }))
        result.push_back({*sound.section, sound.color, {}});
  FavoriteSection user{"User", std::nullopt, {}};
  const auto lookup = [this](const std::string& key) { return soundIDForKey(key); };
  for (const auto& favorite : moduleFavorites()) {
    const auto* sound = favoriteSound(*this, catalog_, favorite, lookup);
    const auto section = sound == nullptr ? result.end() : std::find_if(result.begin(), result.end(), [&](const FavoriteSection& item) {
      return item.color && *item.color == sound->color;
    });
    if (section != result.end()) section->items.push_back(favorite);
    else user.items.push_back(favorite);
  }
  result.push_back(std::move(user));
  result.erase(std::remove_if(result.begin(), result.end(), [](const FavoriteSection& section) { return section.items.empty(); }), result.end());
  return result;
}

std::string AppModel::favoriteOrigin(const Favorite& favorite) const {
  const auto* sound = favoriteSound(*this, catalog_, favorite, [this](const std::string& key) { return soundIDForKey(key); });
  if (sound == nullptr) return "User";
  const auto name = catalogFolderName(catalog_, *sound);
  return name.empty() ? "User" : name;
}

bool AppModel::saveModuleFavorite(int module, const std::string& name) {
  if (!layout::isSampleModule(module) || !persistenceAvailable_ || applying_) return false;
  const auto snapshot = deepCopy(moduleVar(module));
  if (!keyOf(snapshot) && !isVocoder(module)) {
    controlError = "Escolha um timbre neste m\xC3\xB3" "dulo antes de salvar um favorito.";
    return false;
  }
  // O nome digitado; vazio volta para o nome original do timbre.
  const auto typed = juce::String(name).trim().toStdString();
  const auto chosen = juce::String(cleanName(typed.empty() ? moduleSoundName(module) : typed, "Favorito")).substring(0, 40);
  auto& space = workspace();
  auto favorites = space.getProperty("moduleFavorites");
  if (!favorites.isArray()) favorites = juce::var(juce::Array<juce::var>());
  auto* favorite = new juce::DynamicObject();
  favorite->setProperty("id", juce::Uuid().toDashedString().toUpperCase());
  favorite->setProperty("name", chosen);
  favorite->setProperty("module", snapshot);
  favorites.getArray()->add(juce::var(favorite));
  space.setProperty("moduleFavorites", favorites);
  saveNow();
  notify();
  return true;
}

namespace {

void removeFavorite(juce::DynamicObject& space, const char* key, const std::string& id) {
  auto list = space.getProperty(key);
  auto* array = list.getArray();
  if (array == nullptr) return;
  for (int i = array->size(); --i >= 0;)
    if (array->getReference(i).getProperty("id", "").toString().toUpperCase().toStdString() == id) array->remove(i);
  space.setProperty(key, list);
}

}  // namespace

void AppModel::removeModuleFavorite(const std::string& id) {
  removeFavorite(workspace(), "moduleFavorites", id);
  saveNow();
  notify();
}

void AppModel::removePresetFavorite(const std::string& id) {
  removeFavorite(workspace(), "presetFavorites", id);
  saveNow();
  notify();
}

bool AppModel::applyModuleFavorite(const std::string& id, int module) {
  const auto list = moduleFavorites();
  const auto found = std::find_if(list.begin(), list.end(), [&](const Favorite& item) { return item.id == id; });
  if (found == list.end() || !layout::isSampleModule(module)) return false;
  if (!persistenceAvailable_ || applying_) {
    controlError = "Aguarde o motor ficar pronto para aplicar o favorito.";
    return false;
  }
  storeActivePreset();
  if (!activePreset_) {
    controlError = "N\xC3\xA3o h\xC3\xA1 preset livre neste banco para aplicar o favorito.";
    return false;
  }
  auto slot = deepCopy(presetsArray()[*activePreset_]);
  auto saved = slot.getProperty("modules", juce::var());
  juce::var modulesList = saved.isArray() ? deepCopy(saved) : deepCopy(modules());
  if (!modulesList.isArray() || module >= modulesList.size()) return false;
  auto next = deepCopy(found->data);
  const auto current = modulesList[module];
  objectOf(next).setProperty("enabled", current.getProperty("enabled", true));
  objectOf(next).setProperty("fader", current.getProperty("fader", 1.0));
  modulesList.getArray()->set(module, next);
  objectOf(slot).setProperty("modules", modulesList);
  recall(*activePreset_, slot);
  return true;
}

bool AppModel::applyPresetFavorite(const std::string& id) {
  const auto list = presetFavorites();
  const auto found = std::find_if(list.begin(), list.end(), [&](const Favorite& item) { return item.id == id; });
  if (found == list.end()) return false;
  if (!persistenceAvailable_ || applying_) {
    controlError = "Aguarde o motor ficar pronto para aplicar o favorito.";
    return false;
  }
  storeActivePreset();
  if (!activePreset_) {
    controlError = "Escolha um preset antes de aplicar um preset favorito.";
    return false;
  }
  auto slot = deepCopy(found->data);
  const auto mappings = presetsArray()[*activePreset_].getProperty("faderMappings", juce::var());
  if (mappings.isVoid()) objectOf(slot).removeProperty("faderMappings");
  else objectOf(slot).setProperty("faderMappings", mappings);
  pastePreset(slot, *activePreset_);
  return true;
}

}  // namespace bk
