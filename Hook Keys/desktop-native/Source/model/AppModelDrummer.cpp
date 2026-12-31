// Bronze Drummer no AppModel (extension BronzeNativeAppModel do BronzeDrummer.swift): o kit de cada
// módulo, os kits salvos, os presets dos parâmetros, o pacote adicional do R2 e o envio ao motor.
// Os três JSON ficam em arquivos com o mesmo conteúdo das chaves do Mac (bronze.drummerKits,
// bronze.drummerSavedKits e bronze.drummerParameterPresets): o backup leva os três como no Mac.

#include "model/AppModel.h"
#include "model/AudioDecode.h"
#include "model/MeterDisplay.h"

#include <atomic>
#include <cmath>
#include <deque>
#include <regex>
#include <utility>

namespace bk {

namespace {

constexpr const char* kPackHost = "pub-1b271ca25cc347ce82f835a8125d6d93.r2.dev";
constexpr std::int64_t kAutoDownloadBytes = 100ll * 1048576;

double now() { return juce::Time::getMillisecondCounterHiRes() / 1000.0; }

juce::String utf8(const std::string& text) { return juce::String::fromUTF8(text.c_str(), static_cast<int>(text.size())); }

double number(const juce::var& object, const char* key, double fallback) {
  const auto value = object.getProperty(key, juce::var());
  if (value.isVoid() || value.isUndefined()) return fallback;
  const double result = static_cast<double>(value);
  return std::isfinite(result) ? result : fallback;
}

bool flag(const juce::var& object, const char* key, bool fallback) {
  const auto value = object.getProperty(key, juce::var());
  return value.isBool() ? static_cast<bool>(value) : fallback;
}

/// Os efeitos do canal no formato do motor (configureDrummerEffects do HookKeysNativeEngine.mm).
hook_keys::ModuleEffectsConfig effectsConfig(const drummer::Channel& channel, bool master) {
  auto effects = hook_keys::DrummerBus::neutralEffects();
  const auto& eq = channel.equalizer;
  effects.equalizer.enabled = flag(eq, "enabled", false);
  if (auto* bands = eq.getProperty("bands", juce::var()).getArray(); bands != nullptr && bands->size() == 5) {
    for (int index = 0; index < 5; ++index) {
      const auto& band = bands->getReference(index);
      const int type = std::clamp(static_cast<int>(number(band, "type", 2)), 0, 4);
      const int stages = std::clamp(static_cast<int>(number(band, "cutStages", 1)), 1, 8);
      effects.equalizer.bands[static_cast<std::size_t>(index)] = {true, static_cast<hook_keys::EqBandType>(type), static_cast<float>(number(band, "frequency", 1000)),
                                                                  static_cast<float>(number(band, "gain", 0)), static_cast<float>(number(band, "quality", 0.7071)),
                                                                  static_cast<std::uint8_t>(stages)};
    }
  }
  const auto& compressor = channel.compressor;
  std::array<float, 6> values{-18, 4, 10, 160, 0, 1};
  if (auto* items = compressor.getProperty("values", juce::var()).getArray(); items != nullptr && items->size() == 6)
    for (int i = 0; i < 6; ++i) values[static_cast<std::size_t>(i)] = static_cast<float>(static_cast<double>(items->getReference(i)));
  effects.compressor = {flag(compressor, "enabled", false), values[0], values[1], values[2], values[3], values[4], values[5]};
  const auto& reverb = channel.reverb;
  const int impulse = std::clamp(static_cast<int>(number(reverb, "impulse", 0)), 0, hook_keys::ReverbConfig::kImpulseCount - 1);
  auto pick = [&](const char* key, double fallback) {
    auto* items = reverb.getProperty(key, juce::var()).getArray();
    return items != nullptr && impulse < items->size() ? static_cast<double>(items->getReference(impulse)) : fallback;
  };
  effects.reverb.enabled = flag(reverb, "enabled", false);
  effects.reverb.impulse = static_cast<std::uint8_t>(impulse);
  effects.reverb.mix = static_cast<float>(pick("mixes", 0.2));
  effects.reverb.tail = static_cast<float>(pick("decays", 1));
  effects.reverb.lowCutHz = static_cast<float>(std::max(20.0, number(reverb, "lowCutHz", 20)));
  effects.reverb.mod = static_cast<float>(std::max(0.0, number(reverb, "modulation", 0)));
  // O Master não tem Delay (BronzeDelay() desligado).
  const auto delay = master ? drummer::delayFrom({}) : channel.delay;
  static const double multipliers[] = {4.0, 2, 1, 0.5, 0.25, 0.75, 1.0 / 3};
  effects.delay.enabled = flag(delay, "enabled", false);
  effects.delay.sync = flag(delay, "sync", false);
  effects.delay.delayMs = static_cast<float>(number(delay, "milliseconds", 500));
  effects.delay.beatMultiplier = static_cast<float>(multipliers[std::clamp(static_cast<int>(number(delay, "division", 2)), 0, 6)]);
  effects.delay.feedback = static_cast<float>(number(delay, "feedback", 0.35));
  effects.delay.mix = static_cast<float>(number(delay, "mix", 0.25));
  return effects;
}

std::string effectsKey(const drummer::Channel& channel, bool master) {
  return drummer::json(channel.equalizer) + drummer::json(channel.compressor) + drummer::json(channel.reverb) +
         (master ? std::string() : drummer::json(channel.delay));
}

/// Fila da audioQueue do Mac: carregar as peças e mandar envelope/efeitos sem travar a tela.
class DrummerWorker final : public juce::Thread {
public:
  using Job = std::function<void(hook_keys::NativeEngineRuntime&)>;
  explicit DrummerWorker(EngineHost& engine) : juce::Thread("Bronze Drummer"), engine_(engine) { startThread(); }
  ~DrummerWorker() override {
    signalThreadShouldExit();
    notify();
    stopThread(10000);
  }
  void post(std::vector<Job> jobs) {
    if (jobs.empty()) return;
    {
      std::scoped_lock lock(mutex_);
      for (auto& job : jobs) queue_.push_back(std::move(job));
    }
    notify();
  }
  void run() override {
    while (!threadShouldExit()) {
      Job job;
      {
        std::scoped_lock lock(mutex_);
        if (!queue_.empty()) {
          job = std::move(queue_.front());
          queue_.pop_front();
        }
      }
      if (!job) {
        wait(250);
        continue;
      }
      engine_.withRuntime(job);
    }
  }

private:
  EngineHost& engine_;
  std::mutex mutex_;
  std::deque<Job> queue_;
};

/// BronzeDrummerPack.start: baixa os arquivos do pack.json que faltam (ou vieram com outro tamanho).
class DrummerPackJob final : public juce::Thread {
public:
  enum State { running, finished, failed, cancelled };
  DrummerPackJob(std::vector<drummer::PackFile> files, juce::File folder)
      : juce::Thread("Bronze Drummer pacote"), files_(std::move(files)), folder_(std::move(folder)) { startThread(); }
  ~DrummerPackJob() override { stopThread(15000); }
  State state() const { return state_.load(); }
  std::int64_t done() const { return done_.load(); }
  std::string error() const { std::scoped_lock lock(mutex_); return error_; }

  void run() override {
    for (const auto& file : files_) {
      if (threadShouldExit()) return finish(cancelled, {});
      const auto destination = local(file.key);
      if (destination == juce::File()) continue;
      // Já baixado com o tamanho certo (download interrompido antes): pula.
      if (destination.existsAsFile() && destination.getSize() == file.size) {
        done_ += file.size;
        continue;
      }
      const auto base = done_.load();
      // A conexão pode cair no meio de um arquivo grande: tenta de novo (até 3 vezes) antes de desistir.
      std::string message;
      for (int attempt = 0; attempt < 3 && !threadShouldExit(); ++attempt) {
        if (attempt > 0) {
          done_ = base;
          wait(1500 * attempt);
        }
        message = fetch(file, destination, base);
        if (message.empty()) break;
      }
      if (threadShouldExit()) return finish(cancelled, {});
      if (!message.empty()) return finish(failed, "N\xC3\xA3o foi poss\xC3\xADvel baixar o pacote. " + message);
      done_ = base + file.size;
    }
    finish(finished, {});
  }

  juce::File local(const std::string& key) const {
    const std::string prefix = drummer::Catalog::prefix;
    if (key.rfind(prefix, 0) != 0 || key.find("..") != std::string::npos) return {};
    return folder_.getChildFile(utf8(key.substr(prefix.size())));
  }

private:
  std::string fetch(const drummer::PackFile& file, const juce::File& destination, std::int64_t base) {
    juce::StringArray parts;
    parts.addTokens(utf8(file.key), "/", "");
    juce::StringArray encoded;
    for (const auto& part : parts) encoded.add(juce::URL::addEscapeChars(part, false));
    const juce::URL url("https://" + juce::String(kPackHost) + "/" + encoded.joinIntoString("/"));
    int status = 0;
    auto options = juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress).withConnectionTimeoutMs(25000).withStatusCode(&status);
    std::unique_ptr<juce::InputStream> stream = url.createInputStream(options);
    if (threadShouldExit()) return {};
    if (stream == nullptr) return "Sem conex\xC3\xA3o com o servidor.";
    if (status != 200) return "O servidor respondeu " + std::to_string(status) + " em " + file.key + ".";
    destination.getParentDirectory().createDirectory();
    const auto temporary = destination.getSiblingFile(destination.getFileName() + ".download");
    temporary.deleteFile();
    {
      juce::FileOutputStream output(temporary);
      if (!output.openedOk()) return "N\xC3\xA3o foi poss\xC3\xADvel gravar " + file.key + ".";
      juce::HeapBlock<char> buffer(1 << 20);
      std::int64_t received = 0;
      while (!threadShouldExit()) {
        const int read = stream->read(buffer.get(), 1 << 20);
        if (read <= 0) break;
        if (!output.write(buffer.get(), static_cast<std::size_t>(read))) {
          temporary.deleteFile();
          return "N\xC3\xA3o foi poss\xC3\xADvel gravar " + file.key + " (sem espa\xC3\xA7o?).";
        }
        received += read;
        done_ = base + std::min(received, file.size);
      }
      output.flush();
    }
    if (threadShouldExit()) {
      temporary.deleteFile();
      return {};
    }
    if (temporary.getSize() != file.size) {
      temporary.deleteFile();
      return file.key + " veio incompleto.";
    }
    // SF2 = RIFF…sfbk, WAV = RIFF…WAVE.
    char header[12] = {};
    {
      juce::FileInputStream input(temporary);
      if (input.read(header, 12) != 12) header[0] = 0;
    }
    const std::string kind(header + 8, 4);
    if (std::string(header, 4) != "RIFF" || (kind != "sfbk" && kind != "WAVE")) {
      temporary.deleteFile();
      return file.key + " n\xC3\xA3o \xC3\xA9 um SF2 ou WAV v\xC3\xA1lido.";
    }
    destination.deleteFile();
    if (!temporary.moveFileTo(destination)) return "N\xC3\xA3o foi poss\xC3\xADvel gravar " + file.key + ".";
    return {};
  }

  void finish(State state, std::string message) {
    {
      std::scoped_lock lock(mutex_);
      error_ = std::move(message);
    }
    state_ = state;
  }

  std::vector<drummer::PackFile> files_;
  juce::File folder_;
  std::atomic<State> state_{running};
  std::atomic<std::int64_t> done_{0};
  mutable std::mutex mutex_;
  std::string error_;
};

}  // namespace

/// O que já foi mandado ao motor de cada Drummer (BronzeDrummerEngineCache), a fila e o pacote.
struct AppModel::DrummerEngine {
  explicit DrummerEngine(EngineHost& engine) : worker(engine) {}
  // Ordem de destruição: o pacote para antes, depois a fila.
  DrummerWorker worker;
  std::unique_ptr<DrummerPackJob> pack;
  std::function<void()> packFinished;
  std::set<int> enabled;
  std::map<int, float> velocityDepth;
  std::map<int, std::optional<std::string>> pieceKeys, sources;
  std::map<int, drummer::Envelope> envelopes;
  std::map<int, int> monos;
  std::map<int, std::array<float, 3>> mixes;
  std::map<int, std::string> effects;
  // Arrastando o EQ chegam dezenas de valores por segundo: o motor recebe só o último.
  std::mutex mailboxMutex;
  std::map<int, hook_keys::ModuleEffectsConfig> mailbox;

  /// O pacote chegou ou a tela abriu: confere de novo se os arquivos das peças estão no computador.
  void forgetSources() {
    sources.clear();
    pieceKeys.clear();
  }
  void reset() {
    enabled.clear();
    velocityDepth.clear();
    forgetSources();
    envelopes.clear();
    monos.clear();
    mixes.clear();
    effects.clear();
  }
};

// MARK: arquivos

juce::File AppModel::drummerFile(const char* name) const { return juce::File(dataDirectory_).getChildFile(name); }

juce::File AppModel::drummerImageFile(const std::string& name) const {
  for (const auto& folder : {juce::File(dataDirectory_).getChildFile("BronzeDrummer"), juce::File(resources_).getChildFile("BronzeDrummer")})
    for (const char* extension : {".png", ".jpg"}) {
      const auto file = folder.getChildFile(utf8(name + extension));
      if (file.existsAsFile()) return file;
    }
  return {};
}

juce::File AppModel::drummerPackFolder() const { return juce::File(dataDirectory_).getChildFile("BronzeDrummer").getChildFile("Pack"); }

void AppModel::loadDrummer() {
  drummer::loadCatalog(juce::File(resources_).getChildFile("BronzeDrummer"));
  if (!drummerEngine_) drummerEngine_ = std::make_shared<DrummerEngine>(engine_);
  drummerChanges_.clear();
  drummerKits_ = drummer::kitTableFrom(drummerFile("drummer-kits.json").loadFileAsString().toStdString());
  drummerSavedKits_ = drummer::kitTableFrom(drummerFile("drummer-saved-kits.json").loadFileAsString().toStdString());
  const auto presetsFile = drummerFile("drummer-presets.json");
  drummerPresets_ = drummer::presetListFrom(presetsFile.loadFileAsString().toStdString());
  // Kits que viraram de fábrica saem da User (não ficam em dobro).
  if (presetsFile.existsAsFile() && drummer::presetListText(drummerPresets_) != presetsFile.loadFileAsString().toStdString()) saveDrummerPresets();
}

void AppModel::saveDrummerKits(bool saved) {
  const auto file = drummerFile(saved ? "drummer-saved-kits.json" : "drummer-kits.json");
  const auto text = drummer::kitTableText(saved ? drummerSavedKits_ : drummerKits_);
  if (text.empty()) {
    file.deleteFile();
    return;
  }
  file.getParentDirectory().createDirectory();
  const auto temporary = file.getSiblingFile(file.getFileName() + ".tmp");
  if (temporary.replaceWithText(utf8(text))) temporary.moveFileTo(file);
}

void AppModel::saveDrummerPresets() {
  const auto file = drummerFile("drummer-presets.json");
  const auto text = drummer::presetListText(drummerPresets_);
  if (text.empty()) {
    file.deleteFile();
    return;
  }
  file.getParentDirectory().createDirectory();
  const auto temporary = file.getSiblingFile(file.getFileName() + ".tmp");
  if (temporary.replaceWithText(utf8(text))) temporary.moveFileTo(file);
}

juce::var AppModel::drummerBackupState() const {
  auto* object = new juce::DynamicObject();
  const std::pair<const char*, const char*> files[] = {
      {"kits", "drummer-kits.json"}, {"savedKits", "drummer-saved-kits.json"}, {"parameterPresets", "drummer-presets.json"}};
  for (const auto& [name, file] : files) {
    juce::MemoryBlock data;
    if (drummerFile(file).loadFileAsData(data) && data.getSize() > 0) object->setProperty(name, juce::Base64::toBase64(data.getData(), data.getSize()));
  }
  return juce::var(object);
}

bool AppModel::restoreDrummer(const juce::var& state) {
  auto* drummerState = state.getProperty("appleDrummer", juce::var()).getDynamicObject();
  if (drummerState == nullptr) return false;
  const std::pair<const char*, const char*> files[] = {
      {"kits", "drummer-kits.json"}, {"savedKits", "drummer-saved-kits.json"}, {"parameterPresets", "drummer-presets.json"}};
  bool any = false;
  for (const auto& [name, file] : files) {
    const auto text = drummerState->getProperty(name);
    if (!text.isString()) continue;
    juce::MemoryOutputStream decoded;
    if (!juce::Base64::convertFromBase64(decoded, text.toString())) continue;
    drummerFile(file).getParentDirectory().createDirectory();
    drummerFile(file).replaceWithData(decoded.getData(), decoded.getDataSize());
    any = true;
  }
  if (!any) return false;
  drummerChanges_.clear();
  drummerKits_ = drummer::kitTableFrom(drummerFile("drummer-kits.json").loadFileAsString().toStdString());
  drummerSavedKits_ = drummer::kitTableFrom(drummerFile("drummer-saved-kits.json").loadFileAsString().toStdString());
  drummerPresets_ = drummer::presetListFrom(drummerFile("drummer-presets.json").loadFileAsString().toStdString());
  pruneDrummerKits();
  if (drummerEngine_) drummerEngine_->forgetSources();
  syncDrummerEngine();
  return true;
}

void AppModel::resetDrummerEngine() {
  if (drummerEngine_) drummerEngine_->reset();
}

// MARK: kits

bool AppModel::isDrummer(int index) const { return libraryUnlocked_ && drummerKits_.count(index) > 0; }

const drummer::Kit* AppModel::drummerKit(int index) const {
  auto it = drummerKits_.find(index);
  return it == drummerKits_.end() ? nullptr : &it->second;
}

void AppModel::editDrummerKit(int index, const std::function<void(drummer::Kit&)>& change) {
  auto it = drummerKits_.find(index);
  if (it == drummerKits_.end()) return;
  change(it->second);
  // Grava os kits só quando a mão para (arrastar uma banda do EQ não grava o JSON a cada quadro).
  drummerSaveAt_ = now() + 0.4;
  drummerChanges_[index].dirty = true;
  syncDrummerEngine();
  notify();
}

void AppModel::editDrummerChannel(int index, int channel, const std::function<void(drummer::Channel&)>& change) {
  auto it = drummerKits_.find(index);
  if (it == drummerKits_.end()) return;
  const auto before = std::as_const(it->second).at(channel);
  change(it->second.at(channel));
  drummerSaveAt_ = now() + 0.4;
  drummerChanges_[index].dirty = true;
  const auto after = std::as_const(it->second).at(channel);
  const bool soundOnly = before.name == after.name && before.category == after.category && before.extraFamily == after.extraFamily &&
                         before.size == after.size && before.piece == after.piece && before.pieceKey == after.pieceKey &&
                         before.enabled == after.enabled && before.mappings == after.mappings;
  if (soundOnly && channel != drummer::Kit::hihatPedalIndex && drummerEngine_ && engine_.runtime() != nullptr && isDrummer(index) &&
      drummerEngine_->enabled.count(index) > 0)
    syncDrummer(index, it->second, channel);
  else
    syncDrummerEngine();
  notify();
}

void AppModel::selectBronzeDrummer(int index) {
  if (!libraryUnlocked_ || !layout::isSampleModule(index) || applying_) return;
  if (moduleFont(index) != nullptr || isVocoder(index)) clearSoundFont(index);
  // O módulo estava ocupado: continua como estava.
  if (moduleFont(index) != nullptr || drummerKits_.count(index)) return;
  // Volta no último kit salvo deste módulo; na primeira vez, abre no kit Bronze de fábrica.
  auto saved = drummerSavedKits_.find(index);
  const auto kit = saved != drummerSavedKits_.end() ? saved->second : drummer::presets::firstOpenKit();
  drummerKits_[index] = kit;
  drummerChanges_.erase(index);
  if (saved == drummerSavedKits_.end()) {
    drummerSavedKits_[index] = kit;
    saveDrummerKits(true);
  }
  saveDrummerKits(false);
  syncDrummerEngine();
  notify();
}

bool AppModel::drummerHasChanges(int index) const {
  auto kit = drummerKits_.find(index);
  if (kit == drummerKits_.end()) return false;
  auto saved = drummerSavedKits_.find(index);
  if (saved == drummerSavedKits_.end()) return true;
  const auto known = drummerChanges_.find(index);
  // Arrastando um controle com o kit já alterado, a comparação espera a mão parar.
  if (known != drummerChanges_.end() && (!known->second.dirty || (known->second.value && drummerSaveAt_ > 0))) return known->second.value;
  const bool changed = !drummer::sameKit(kit->second, saved->second);
  drummerChanges_[index] = {false, changed};
  return changed;
}

void AppModel::saveDrummer(int index) {
  auto kit = drummerKits_.find(index);
  if (kit == drummerKits_.end()) return;
  drummerSavedKits_[index] = kit->second;
  drummerChanges_.erase(index);
  saveDrummerKits(true);
  notify();
}

void AppModel::removeDrummerKit(int index) {
  if (drummerKits_.erase(index) == 0) return;
  drummerChanges_.erase(index);
  saveDrummerKits(false);
  syncDrummerEngine();
}

void AppModel::pruneDrummerKits() {
  std::vector<int> taken;
  for (const auto& [index, kit] : drummerKits_) if (moduleFont(index) != nullptr || isVocoder(index)) taken.push_back(index);
  for (int index : taken) removeDrummerKit(index);
}

drummer::Articulation AppModel::drummerHihatArticulation(int module) const {
  // Sem pedal mapeado, o hihat toca fechado.
  const auto* kit = drummerKit(module);
  if (kit == nullptr) return drummer::Articulation::hihatClosed;
  const auto pedal = kit->at(drummer::Kit::hihatPedalIndex);
  if (!pedal.enabled || !pedal.mappings || pedal.mappings->empty()) return drummer::Articulation::hihatClosed;
  switch (drummerPedalStage(module)) {
    case DrummerRealtime::Stage::closed: return drummer::Articulation::hihatClosed;
    case DrummerRealtime::Stage::semiOpen: return drummer::Articulation::hihatSemiOpen;
    case DrummerRealtime::Stage::open: return drummer::Articulation::hihatOpen;
  }
  return drummer::Articulation::hihatClosed;
}

DrummerRealtime::Stage AppModel::drummerPedalStage(int module) const {
  auto it = drummerStages_.find(module);
  return it == drummerStages_.end() ? DrummerRealtime::Stage::open : it->second;
}

bool AppModel::playDrummerPiece(int module, int channel, int velocity, std::optional<drummer::Articulation> fixed) {
  const auto* kit = drummerKit(module);
  if (kit == nullptr || channel < 0 || channel >= static_cast<int>(kit->channels.size())) return false;
  const auto& piece = kit->channels[static_cast<std::size_t>(channel)];
  if (!piece.enabled) return false;
  const bool hihat = piece.family() == drummer::Family::hihat;
  const auto articulation = hihat ? fixed.value_or(drummerHihatArticulation(module)) : drummer::Articulation::normal;
  drummerHit_ = {module, channel, velocity, articulation, drummerHit_.serial + 1, now()};
  notify();
  const auto sample = drummer::sampleFor(piece, articulation);
  auto* runtime = engine_.runtime();
  if (!sample || runtime == nullptr || !isDrummer(module)) return false;
  // Hihat fechado corta o aberto e o semiaberto; o semiaberto corta o aberto.
  if (hihat && articulation != drummer::Articulation::hihatOpen) {
    (void)runtime->chokeDrummer(static_cast<std::size_t>(module), static_cast<std::size_t>(channel), drummer::kHihatOpenKey);
    if (articulation == drummer::Articulation::hihatClosed)
      (void)runtime->chokeDrummer(static_cast<std::size_t>(module), static_cast<std::size_t>(channel), drummer::kHihatSemiOpenKey);
  }
  // WAV toca inteiro: a tecla não importa.
  return runtime->triggerDrummer(static_cast<std::size_t>(module), static_cast<std::size_t>(channel), static_cast<std::uint8_t>(sample->key.value_or(60)),
                                 static_cast<std::uint8_t>(std::clamp(velocity, 1, 127)));
}

// MARK: presets

std::vector<drummer::Preset> AppModel::drummerPresets(drummer::PresetKind kind) const {
  std::vector<drummer::Preset> out;
  for (const auto& preset : drummerPresets_) if (preset.kind == kind) out.push_back(preset);
  std::stable_sort(out.begin(), out.end(), [](const drummer::Preset& a, const drummer::Preset& b) {
    return utf8(a.name).compareIgnoreCase(utf8(b.name)) < 0;
  });
  return out;
}

bool AppModel::drummerPresetExists(const std::string& name, drummer::PresetKind kind) const {
  for (const auto& preset : drummerPresets_) if (preset.kind == kind && drummer::sameName(preset.name, name)) return true;
  return false;
}

std::string AppModel::nextDrummerPresetName(const std::string& name, drummer::PresetKind kind) const {
  std::string base = name;
  int number = 1;
  static const std::regex suffix(R"(\s\d{3,}$)");
  std::smatch match;
  if (std::regex_search(name, match, suffix)) {
    base = name.substr(0, static_cast<std::size_t>(match.position(0)));
    number = std::stoi(utf8(match.str(0)).trim().toStdString());
  }
  auto candidate = [&](int value) {
    char digits[16];
    std::snprintf(digits, sizeof digits, "%03d", value);
    return base + " " + digits;
  };
  do ++number;
  while (drummerPresetExists(candidate(number), kind));
  return candidate(number);
}

void AppModel::storeDrummerPreset(drummer::Preset preset) {
  if (preset.id.empty()) preset.id = drummer::newID();
  drummerPresets_.erase(std::remove_if(drummerPresets_.begin(), drummerPresets_.end(),
                                       [&](const drummer::Preset& item) { return item.kind == preset.kind && drummer::sameName(item.name, preset.name); }),
                        drummerPresets_.end());
  drummerPresets_.push_back(std::move(preset));
  saveDrummerPresets();
  notify();
}

void AppModel::deleteDrummerPreset(const std::string& id) {
  drummerPresets_.erase(std::remove_if(drummerPresets_.begin(), drummerPresets_.end(), [&](const drummer::Preset& item) { return item.id == id; }),
                        drummerPresets_.end());
  saveDrummerPresets();
  notify();
}

// MARK: pacote adicional

bool AppModel::drummerPackInstalled() const {
  const auto& catalog = drummer::catalog();
  if (catalog.files().empty()) return false;
  if (drummerPackFolder().getSiblingFile("pack-version.txt").loadFileAsString().trim().getIntValue() != catalog.version()) return false;
  return drummerPackMissingBytes() == 0;
}

std::int64_t AppModel::drummerPackMissingBytes() const {
  std::int64_t missing = 0;
  const std::string prefix = drummer::Catalog::prefix;
  for (const auto& file : drummer::catalog().files()) {
    if (file.key.rfind(prefix, 0) != 0) continue;
    const auto local = drummerPackFolder().getChildFile(utf8(file.key.substr(prefix.size())));
    if (!local.existsAsFile() || local.getSize() != file.size) missing += file.size;
  }
  return missing;
}

bool AppModel::drummerPackDownloading() const {
  return drummerEngine_ && drummerEngine_->pack && drummerEngine_->pack->state() == DrummerPackJob::running;
}

std::int64_t AppModel::drummerPackDone() const { return drummerEngine_ && drummerEngine_->pack ? drummerEngine_->pack->done() : 0; }

void AppModel::startDrummerPack(std::function<void()> finished) {
  if (!drummerEngine_ || drummerPackDownloading()) return;
  if (drummer::catalog().files().empty()) {
    drummerPackMessage_ = "O pacote do Bronze Drummer ainda n\xC3\xA3o est\xC3\xA1 dispon\xC3\xADvel.";
    notify();
    return;
  }
  drummerPackMessage_.clear();
  drummerEngine_->packFinished = std::move(finished);
  drummerEngine_->pack = std::make_unique<DrummerPackJob>(drummer::catalog().files(), drummerPackFolder());
  notify();
}

void AppModel::cancelDrummerPack() {
  if (!drummerEngine_) return;
  drummerEngine_->packFinished = nullptr;
  drummerEngine_->pack.reset();
  notify();
}

// MARK: tela, captura e MIDI

void AppModel::setDrummerScreen(std::optional<int> module) {
  drummerScreen_ = module;
  drummerLevels_ = {};
  if (!module || !drummerEngine_) return;
  // Tela aberta: as peças são conferidas de novo no disco.
  drummerEngine_->forgetSources();
  syncDrummerEngine();
  // Pacote de uma versão anterior: os arquivos novos (até 100 MB) baixam sozinhos e entram no kit.
  if (!drummerPackInstalled() && !drummerPackDownloading() && drummerPackMissingBytes() <= kAutoDownloadBytes) {
    startDrummerPack([this] {
      if (drummerEngine_) drummerEngine_->forgetSources();
      syncDrummerEngine();
    });
  }
}

void AppModel::startDrummerCapture() {
  drummerCapturing_ = true;
  drummerCaptured_.reset();
}

void AppModel::stopDrummerCapture() {
  drummerCapturing_ = false;
  drummerCaptured_.reset();
}

void AppModel::receiveDrummerMidi(int type, int channel, int data1, int data2) {
  if (drummerKits_.empty() || !drummerCapturing_) return;
  // Captura do Edit Map: só publica enquanto a tela espera uma nota ou CC.
  const bool note = type == 0x90 && data2 > 0;
  const bool cc = type == 0xB0 && data2 > 0;
  if (!note && !cc) return;
  drummer::Mapping map;
  map.id = drummer::newID();
  map.cc = cc;
  map.number = data1;
  map.channel = channel;
  drummerCaptured_ = map;
  notify();
}

void AppModel::refreshDrummerRealtime() {
  std::map<int, DrummerRealtime::Module> modules;
  for (const auto& [module, kit] : drummerKits_) {
    if (!isDrummer(module)) continue;
    DrummerRealtime::Module info;
    for (int index : drummer::Kit::mappableIndices()) {
      if (index == drummer::Kit::hihatPedalIndex) continue;
      const auto channel = kit.at(index);
      if (!channel.enabled || !channel.mappings || channel.mappings->empty()) continue;
      const bool hihat = channel.family() == drummer::Family::hihat;
      std::map<drummer::Articulation, int> keys;
      const std::vector<drummer::Articulation> articulations =
          hihat ? std::vector<drummer::Articulation>{drummer::Articulation::hihatClosed, drummer::Articulation::hihatSemiOpen, drummer::Articulation::hihatOpen}
                : std::vector<drummer::Articulation>{drummer::Articulation::normal};
      for (auto articulation : articulations)
        if (auto sample = drummer::sampleFor(channel, articulation)) keys[articulation] = sample->key.value_or(60);
      for (const auto& map : *channel.mappings) info.pieces.push_back({index, map, hihat, keys});
    }
    const auto pedal = kit.at(drummer::Kit::hihatPedalIndex);
    if (pedal.enabled && pedal.mappings) info.pedal = *pedal.mappings;
    for (int index = 0; index < static_cast<int>(kit.channels.size()); ++index)
      if (kit.channels[static_cast<std::size_t>(index)].family() == drummer::Family::hihat) info.hihatChannels.push_back(index);
    info.receives = moduleReceivesNotes(module);
    modules[module] = std::move(info);
  }
  engine_.drummer().update(std::move(modules));
}

// MARK: motor

void AppModel::syncDrummerEngine() {
  refreshDrummerRealtime();
  if (!drummerEngine_ || engine_.runtime() == nullptr) return;
  auto& cache = *drummerEngine_;
  std::set<int> active;
  for (const auto& [module, kit] : drummerKits_) if (isDrummer(module)) active.insert(module);
  std::vector<DrummerWorker::Job> work;
  for (auto it = cache.enabled.begin(); it != cache.enabled.end();) {
    if (active.count(*it)) {
      ++it;
      continue;
    }
    const int module = *it;
    // Esquece tudo o que foi mandado a este módulo.
    for (auto* table : {&cache.pieceKeys, &cache.sources})
      for (auto entry = table->begin(); entry != table->end();) entry = entry->first / 100 == module ? table->erase(entry) : std::next(entry);
    for (auto entry = cache.envelopes.begin(); entry != cache.envelopes.end();) entry = entry->first / 100 == module ? cache.envelopes.erase(entry) : std::next(entry);
    for (auto entry = cache.monos.begin(); entry != cache.monos.end();) entry = entry->first / 100 == module ? cache.monos.erase(entry) : std::next(entry);
    for (auto entry = cache.mixes.begin(); entry != cache.mixes.end();) entry = entry->first / 100 == module ? cache.mixes.erase(entry) : std::next(entry);
    for (auto entry = cache.effects.begin(); entry != cache.effects.end();) entry = entry->first / 100 == module ? cache.effects.erase(entry) : std::next(entry);
    cache.velocityDepth.erase(module);
    it = cache.enabled.erase(it);
    work.push_back([module](hook_keys::NativeEngineRuntime& runtime) { runtime.removeDrummer(static_cast<std::size_t>(module)); });
  }
  cache.worker.post(std::move(work));
  for (int module : active) syncDrummer(module, drummerKits_.at(module));
}

void AppModel::syncDrummer(int module, const drummer::Kit& kit, int only) {
  auto& cache = *drummerEngine_;
  auto* runtime = engine_.runtime();
  std::vector<DrummerWorker::Job> work;
  const auto slot = static_cast<std::size_t>(module);
  const bool wasEnabled = cache.enabled.count(module) > 0;
  if (!wasEnabled) {
    cache.enabled.insert(module);
    const auto tempo = static_cast<float>(tempo_);
    work.push_back([slot, tempo](hook_keys::NativeEngineRuntime& r) {
      if (auto* bus = r.drummer(slot)) bus->setTempo(tempo);
    });
  }
  const float depth = static_cast<float>(kit.velocityDepth()) / 100;
  if (!cache.velocityDepth.count(module) || std::abs(cache.velocityDepth[module] - depth) > 1e-6f) {
    cache.velocityDepth[module] = depth;
    work.push_back([slot, depth](hook_keys::NativeEngineRuntime& r) {
      if (auto* bus = r.drummer(slot)) bus->setKitVelocityDepth(depth);
    });
  }
  const double rate = engine_.sampleRate();
  const int count = std::min(drummer::Kit::channelCount, static_cast<int>(kit.channels.size()));
  for (int index = 0; index <= count; ++index) {
    const bool master = index == count;
    const auto& channel = master ? kit.master : kit.channels[static_cast<std::size_t>(index)];
    const auto target = static_cast<std::size_t>(master ? drummer::Kit::masterIndex : index);
    if (only >= 0 && only != static_cast<int>(target)) continue;
    const int id = module * 100 + static_cast<int>(target);
    if (!master) {
      // Peça: a chave do R2 e se o arquivo já está no computador (o pacote pode chegar depois).
      const auto* piece = channel.catalogPiece();
      const std::optional<std::string> pieceKey = piece != nullptr ? std::optional<std::string>(piece->key) : std::nullopt;
      if (!cache.pieceKeys.count(id) || cache.pieceKeys[id] != pieceKey || !cache.sources.count(id)) {
        cache.pieceKeys[id] = pieceKey;
        std::optional<std::string> source;
        if (pieceKey) {
          const std::string prefix = drummer::Catalog::prefix;
          if (pieceKey->rfind(prefix, 0) == 0 && pieceKey->find("..") == std::string::npos) {
            const auto file = drummerPackFolder().getChildFile(utf8(pieceKey->substr(prefix.size())));
            if (file.existsAsFile()) source = file.getFullPathName().toStdString();
          }
        }
        cache.sources[id] = source;
        const bool wave = piece != nullptr && piece->wave;
        work.push_back([slot, target, source, wave, rate](hook_keys::NativeEngineRuntime& r) {
          auto* bus = r.drummer(slot);
          if (bus == nullptr) return;
          if (!source) {
            bus->clearChannel(target);
            return;
          }
          bool loaded = false;
          if (wave) {
            std::vector<float> stereo;
            if (decodeAudioFile(juce::File(utf8(*source)), rate, stereo) && stereo.size() >= 4)
              loaded = bus->loadChannelSample(target, stereo.data(), stereo.size() / 2, source->c_str());
          } else {
            loaded = bus->loadChannelSoundFont(target, source->c_str());
          }
          if (!loaded) juce::Logger::writeToLog("[BronzeDrummer] falha ao carregar " + utf8(*source));
        });
      }
      const auto envelope = channel.envelope;
      if (!cache.envelopes.count(id) || !(cache.envelopes[id] == envelope)) {
        cache.envelopes[id] = envelope;
        work.push_back([slot, target, envelope](hook_keys::NativeEngineRuntime& r) {
          if (auto* bus = r.drummer(slot))
            bus->setChannelEnvelope(target, envelope.enabled, static_cast<float>(envelope.attackMs), static_cast<float>(envelope.decayMs),
                                    static_cast<float>(envelope.sustainDb), static_cast<float>(envelope.sustainTimeMs), static_cast<float>(envelope.releaseMs));
        });
      }
      // Kick, Snare e Toms são mono; FX Percussion com vozes por nota; pratos e hihat livres.
      const int mode = channel.strikeMode();
      if (!cache.monos.count(id) || cache.monos[id] != mode) {
        cache.monos[id] = mode;
        work.push_back([slot, target, mode](hook_keys::NativeEngineRuntime& r) {
          if (auto* bus = r.drummer(slot)) bus->setChannelStrikeMode(target, mode);
        });
      }
    }
    const float gain = channel.enabled && channel.volume > 0 ? static_cast<float>(std::pow(10.0, drummer::faderDecibels(channel.volume) / 20)) : 0.0f;
    const std::array<float, 3> mix{gain, static_cast<float>(channel.pan.value_or(0)), static_cast<float>(channel.envelope.pitch.value_or(0))};
    if (!cache.mixes.count(id) || cache.mixes[id] != mix) {
      cache.mixes[id] = mix;
      // Volume e Pan vão direto (sem fila): o fader responde na hora. O kit novo ainda vai nascer na fila.
      if (wasEnabled && runtime != nullptr) {
        if (auto* bus = runtime->drummer(slot)) bus->setChannelMix(target, mix[0], mix[1], mix[2]);
      } else {
        work.push_back([slot, target, mix](hook_keys::NativeEngineRuntime& r) {
          if (auto* bus = r.drummer(slot)) bus->setChannelMix(target, mix[0], mix[1], mix[2]);
        });
      }
    }
    const auto key = effectsKey(channel, master);
    if (!cache.effects.count(id) || cache.effects[id] != key) {
      cache.effects[id] = key;
      bool wasEmpty = false;
      {
        std::scoped_lock lock(cache.mailboxMutex);
        wasEmpty = cache.mailbox.empty();
        cache.mailbox[id] = effectsConfig(channel, master);
      }
      if (wasEmpty) {
        auto* engine = drummerEngine_.get();
        work.push_back([engine](hook_keys::NativeEngineRuntime& r) {
          std::map<int, hook_keys::ModuleEffectsConfig> items;
          {
            std::scoped_lock lock(engine->mailboxMutex);
            items.swap(engine->mailbox);
          }
          for (const auto& [entry, value] : items)
            if (auto* bus = r.drummer(static_cast<std::size_t>(entry / 100))) (void)bus->setEffects(static_cast<std::size_t>(entry % 100), value);
        });
      }
    }
  }
  cache.worker.post(std::move(work));
}

void AppModel::pollDrummer() {
  if (!drummerEngine_) return;
  if (drummerSaveAt_ > 0 && now() >= drummerSaveAt_) {
    drummerSaveAt_ = 0;
    saveDrummerKits(false);
    notify();  // o nome do kit confere de novo se ainda há mudança sem salvar
  }
  // Batidas e pedal que vieram pelo caminho rápido do MIDI.
  auto played = engine_.drummer().take();
  bool moved = false;
  for (const auto& [module, stage] : played.stages) {
    if (drummerPedalStage(module) != stage) moved = true;
    drummerStages_[module] = stage;
  }
  for (const auto& hit : played.hits) {
    drummerHit_ = {hit.module, hit.channel, hit.velocity, hit.articulation, drummerHit_.serial + 1, now()};
    moved = true;
  }
  // Medidores do mixer da tela aberta.
  if (drummerScreen_) {
    std::array<float, hook_keys::DrummerBus::kPeakCount> peaks{};
    auto* runtime = engine_.runtime();
    const bool read = runtime != nullptr && runtime->consumeDrummerPeaks(static_cast<std::size_t>(*drummerScreen_), peaks.data(), peaks.size());
    static double last = 0;
    const double t = now();
    const double elapsed = last > 0 ? std::min(0.25, t - last) : 1.0 / 30;
    last = t;
    for (std::size_t index = 0; index < drummerLevels_.size(); ++index) {
      for (std::size_t side = 0; side < 2; ++side) {
        const double peak = read ? peaks[index * 2 + side] : 0.0;
        const double next = MeterDisplay::smooth(peak, drummerLevels_[index][side], elapsed);
        if (std::abs(next - drummerLevels_[index][side]) > 1e-4) moved = true;
        drummerLevels_[index][side] = next;
      }
    }
  }
  // Pacote adicional.
  auto& pack = drummerEngine_->pack;
  if (pack) {
    const auto state = pack->state();
    if (state == DrummerPackJob::running) {
      moved = true;
    } else {
      if (state == DrummerPackJob::finished) {
        drummerPackFolder().getSiblingFile("pack-version.txt").replaceWithText(juce::String(drummer::catalog().version()));
        auto finished = std::move(drummerEngine_->packFinished);
        drummerEngine_->packFinished = nullptr;
        pack.reset();
        // Pacote no aparelho: as peças dos kits carregam agora.
        drummerEngine_->forgetSources();
        syncDrummerEngine();
        if (finished) finished();
      } else {
        if (state == DrummerPackJob::failed) drummerPackMessage_ = pack->error();
        drummerEngine_->packFinished = nullptr;
        pack.reset();
      }
      notify();
    }
  }
  if (moved && live) live();
}

}  // namespace bk
