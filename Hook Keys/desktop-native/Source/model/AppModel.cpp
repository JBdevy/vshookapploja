#include "model/AppModel.h"

#include "model/ChordName.h"
#include "model/LibraryJobs.h"
#include "model/MeterDisplay.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#if JUCE_MAC
#include <mach/mach.h>
#include <sys/sysctl.h>
#elif JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX  // o windows.h não pode virar std::min/std::max em macro
#endif
#include <windows.h>
#endif

namespace bk {

namespace {

double now() { return juce::Time::getMillisecondCounterHiRes() / 1000.0; }

juce::DynamicObject& objectOf(juce::var& value) {
  if (value.getDynamicObject() == nullptr) value = juce::var(new juce::DynamicObject());
  return *value.getDynamicObject();
}

int intOf(const juce::var& object, const char* key, int fallback) {
  const auto value = object.getProperty(key, juce::var());
  return value.isVoid() || value.isUndefined() ? fallback : static_cast<int>(value);
}

double doubleOf(const juce::var& object, const char* key, double fallback) {
  const auto value = object.getProperty(key, juce::var());
  return value.isVoid() || value.isUndefined() ? fallback : static_cast<double>(value);
}

bool boolOf(const juce::var& object, const char* key, bool fallback) {
  const auto value = object.getProperty(key, juce::var());
  return value.isVoid() || value.isUndefined() ? fallback : static_cast<bool>(value);
}

std::vector<int> intsOf(const juce::var& object, const char* key, std::vector<int> fallback) {
  const auto value = object.getProperty(key, juce::var());
  if (!value.isArray()) return fallback;
  std::vector<int> out;
  for (const auto& item : *value.getArray()) out.push_back(static_cast<int>(item));
  return out;
}

juce::var array(std::initializer_list<juce::var> values) {
  juce::Array<juce::var> items;
  for (const auto& v : values) items.add(v);
  return juce::var(items);
}

juce::var deepCopy(const juce::var& value) {
  // JSON::parse só lê objeto ou lista: números, textos e booleanos são copiados direto.
  if (!value.isObject() && !value.isArray()) return value;
  return juce::JSON::parse(juce::JSON::toString(value, true));
}

const std::vector<int> kGrid{0, 32, 64, 96, 127};
constexpr std::array<int, 16> kPresetOrder{2, 7, 4, 12, 0, 9, 5, 14, 3, 11, 6, 15, 1, 10, 8, 13};

/// BronzeModulePerformance.initial(index) em JSON.
juce::var initialPerformance(int index) {
  auto* object = new juce::DynamicObject();
  object->setProperty("input", -1);
  object->setProperty("lowNote", 21);
  object->setProperty("highNote", 108);
  object->setProperty("octave", 0);
  object->setProperty("polyphony", index == 6 ? 256 : index == 7 ? 128 : 70);
  object->setProperty("outputStart", 0);
  object->setProperty("outputCount", 2);
  object->setProperty("mode", 0);
  object->setProperty("sustain", true);
  object->setProperty("modulation", true);
  object->setProperty("noSens", index == 6);
  object->setProperty("dualMono", false);
  object->setProperty("velocityCurve", array({0, 32, 64, 96, 127}));
  object->setProperty("velocityIgnoreAbove", 127);
  object->setProperty("velocityCeiling", 127);
  object->setProperty("modulationMode", index == 6 ? 4 : 1);
  object->setProperty("modulationRate", 6.85);
  object->setProperty("modulationIntensity", 1.0);
  object->setProperty("glideMs", 0.0);
  object->setProperty("glideSync", false);
  object->setProperty("portamento", false);
  object->setProperty("glideVelocityGate", false);
  object->setProperty("glideVelocityInverted", false);
  object->setProperty("glideVelocityThreshold", 64);
  return juce::var(object);
}

std::string dataPath(const std::string& directory, const char* name) { return directory + "/" + name; }

}  // namespace

AppModel::AppModel(EngineHost& engine, std::string resources, std::string dataDirectory)
    : engine_(engine), resources_(std::move(resources)), dataDirectory_(std::move(dataDirectory)) {
  factory_ = juce::JSON::parse(juce::File(resources_ + "/ModuleFactory.json"));
  loadSynthCatalog();
}

AppModel::~AppModel() { if (persistenceAvailable_ && saveAt_ > 0) saveNow(); }

// MARK: sessão

juce::var AppModel::factoryModule(int index) const {
  // BronzeModuleSettings.factory(index).applying(to: BronzeModuleSnapshot())
  const char* key = index == 7 ? "synth" : index == 6 ? "organ" : "instrument";
  juce::var settings = deepCopy(factory_.getProperty(key, juce::var()).getProperty("apple", juce::var()));
  auto* module = new juce::DynamicObject();
  module->setProperty("enabled", index == 6);
  module->setProperty("fader", 1.0);
  if (auto* object = settings.getDynamicObject()) {
    for (const auto& property : object->getProperties()) module->setProperty(property.name, property.value);
  }
  juce::var result(module);
  if (!result.hasProperty("performance")) module->setProperty("performance", initialPerformance(index));
  auto performance = result.getProperty("performance", juce::var());
  if (auto* p = performance.getDynamicObject()) { p->setProperty("lowNote", 21); p->setProperty("highNote", 108); }
  if (!result.hasProperty("envelope")) {
    auto* envelope = new juce::DynamicObject();
    envelope->setProperty("attackMs", 0.0);
    envelope->setProperty("releaseMs", 300.0);
    envelope->setProperty("holdMs", 15000.0);
    envelope->setProperty("decayMs", 25000.0);
    envelope->setProperty("sustainDb", 0.0);
    module->setProperty("envelope", juce::var(envelope));
  }
  return result;
}

juce::var AppModel::defaultSession() const {
  auto* session = new juce::DynamicObject();
  juce::Array<juce::var> modules;
  for (int index = 0; index < layout::moduleCount; ++index) modules.add(factoryModule(index));
  session->setProperty("modules", modules);
  juce::Array<juce::var> presets;
  for (int index = 0; index < 96; ++index) {
    auto* slot = new juce::DynamicObject();
    slot->setProperty("name", "Empty");
    slot->setProperty("color", index % 8);
    presets.add(juce::var(slot));
  }
  session->setProperty("presets", presets);
  session->setProperty("bank", 0);
  session->setProperty("selectedModule", 0);
  session->setProperty("organDrawbars", array({8, 8, 8, 0, 0, 0, 0, 0, 0}));
  session->setProperty("organRotaryFast", false);
  session->setProperty("organCabinetEnabled", true);
  session->setProperty("tempo", 120.0);
  session->setProperty("clickSound", 1);
  session->setProperty("numerator", 4);
  session->setProperty("denominator", 4);
  session->setProperty("padBank", 0);
  session->setProperty("padLow", 0.0);
  session->setProperty("padHigh", 1.0);
  return juce::var(session);
}

void AppModel::loadSession() {
  const juce::File file(dataPath(dataDirectory_, "native-session.json"));
  juce::var loaded;
  if (file.existsAsFile()) loaded = juce::JSON::parse(file);
  session_ = loaded.isObject() ? loaded : defaultSession();
  // Sessões de antes dos 10 módulos: completa com os módulos de fábrica desligados.
  auto& list = modules();
  if (!list.isArray()) list = juce::var(juce::Array<juce::var>());
  while (list.size() < layout::moduleCount) {
    auto module = factoryModule(list.size());
    module.getDynamicObject()->setProperty("enabled", false);
    list.getArray()->add(module);
  }
  auto presets = session_.getProperty("presets", juce::var());
  if (!presets.isArray() || presets.size() != 96) session_.getDynamicObject()->setProperty("presets", defaultSession().getProperty("presets", {}));
  presetBank_ = std::clamp(intOf(session_, "bank", 0), 0, layout::bankCount - 1);
  const auto active = session_.getProperty("activePreset", juce::var());
  activePreset_ = active.isVoid() || active.isUndefined() ? std::nullopt : std::optional<int>(static_cast<int>(active));
  const auto soloValue = session_.getProperty("soloModule", juce::var());
  solo_ = soloValue.isVoid() || soloValue.isUndefined() ? std::nullopt : std::optional<int>(static_cast<int>(soloValue));
  tempo_ = std::clamp(std::round(doubleOf(session_, "tempo", 120)), 60.0, 300.0);
  numerator_ = std::clamp(intOf(session_, "numerator", 4), 1, 16);
  denominator_ = std::clamp(intOf(session_, "denominator", 4), 1, 16);
  preparePlaylists();
}

juce::var& AppModel::modules() {
  auto& object = objectOf(session_);
  if (!object.hasProperty("modules")) object.setProperty("modules", juce::Array<juce::var>());
  return *object.getProperties().getVarPointer("modules");
}

juce::var& AppModel::moduleVar(int index) { return modules().getArray()->getReference(index); }

juce::DynamicObject& AppModel::performanceObject(int index) {
  auto& module = objectOf(moduleVar(index));
  if (!module.hasProperty("performance") || !module.getProperty("performance").isObject())
    module.setProperty("performance", initialPerformance(index));
  return *module.getProperty("performance").getDynamicObject();
}

juce::DynamicObject& AppModel::workspace() {
  auto& session = objectOf(session_);
  if (!session.hasProperty("workspace") || !session.getProperty("workspace").isObject())
    session.setProperty("workspace", juce::var(new juce::DynamicObject()));
  return *session.getProperty("workspace").getDynamicObject();
}

juce::DynamicObject& AppModel::mixerObject() {
  auto& space = workspace();
  if (!space.hasProperty("mixer") || !space.getProperty("mixer").isObject()) {
    auto* mixer = new juce::DynamicObject();
    mixer->setProperty("levels", array({1.0, 1.0, 1.0, 1.0, 1.0}));
    mixer->setProperty("enabled", array({true, true, true, true, true}));
    mixer->setProperty("octave", 0);
    mixer->setProperty("transpose", 0);
    mixer->setProperty("mono", false);
    space.setProperty("mixer", juce::var(mixer));
  }
  return *space.getProperty("mixer").getDynamicObject();
}

void AppModel::scheduleSave() {
  if (!persistenceAvailable_) return;
  saveAt_ = now() + 0.6;
}

void AppModel::saveNow() {
  saveAt_ = 0;
  // Como o sessionSnapshot do Mac: o estado atual dos módulos vai para o preset ativo antes de gravar.
  storeActivePreset();
  // Os módulos e o estado do player entram na sessão antes de gravar.
  auto& session = objectOf(session_);
  session.setProperty("bank", presetBank_);
  session.setProperty("activePreset", activePreset_ ? juce::var(*activePreset_) : juce::var());
  if (!activePreset_) session.removeProperty("activePreset");
  if (solo_) session.setProperty("soloModule", *solo_); else session.removeProperty("soloModule");
  session.setProperty("tempo", tempo_);
  session.setProperty("numerator", numerator_);
  session.setProperty("denominator", denominator_);
  const juce::File directory(dataDirectory_);
  directory.createDirectory();
  const juce::File target = directory.getChildFile("native-session.json");
  const juce::File temporary = directory.getChildFile("native-session.json.tmp");
  if (temporary.replaceWithText(juce::JSON::toString(session_, true))) temporary.moveFileTo(target);
}

// MARK: início

void AppModel::start() {
  loadSession();
  loadLibrary();
  loadDrummer();
  applyAll();
  syncDrummerEngine();
  // Os 12 efeitos do banco Church e os importados do banco aberto (ou mapeados no canal 10).
  loadBundledEffects();
  loadSelectedFXBank();
  // Volta a música escolhida (parada), como o Mac: nunca toca sozinha ao abrir.
  const auto selectedTrack = workspace().getProperty("selectedTrack").toString().toUpperCase().toStdString();
  if (!selectedTrack.empty()) selectUserTrack(selectedTrack, false);
  persistenceAvailable_ = true;
  notify();
}

void AppModel::engineRebuilt() {
  keyboardNoteRoutes_.clear();
  moduleScreenNotes_.clear();
  // Motor novo: nenhum SF2 nem efeito carregado ainda, nenhum pad tocando.
  for (auto& key : loadedKeys_) key.clear();
  ++engineGeneration_;
  readyFX_.clear();
  bundledEffectsReady_ = false;
  loadingFXBank_ = false;
  activePad_.reset();
  pressedEffects_.clear();
  effectLevels_.fill(false);
  resetDrummerEngine();
  for (auto& sent : sentVocoders_) sent.clear();
  // A música escolhida abre de novo no motor novo (parada).
  loopPlaying_ = false;
  loopPosition_ = 0;
  if (!pendingLoad_ && selectedLoop_) {
    const auto loop = *selectedLoop_;
    selectedLoop_.reset();
    loopDuration_ = 0;
    selectLoop(loop, false);
  }
  applyAll();
  syncDrummerEngine();
  loadBundledEffects();
  loadSelectedFXBank();
  notify();
}

void AppModel::applyAll() {
  applying_ = true;
  applyOrganFactoryDefaults();
  applySnapshot(session_.getProperty("modules", juce::var()));
  if (auto* runtime = engine_.runtime()) {
    // adoptSessionSettings do Mac: os drawbars dos dois manuais, o Map Keyboard, o gabinete e o rotary.
    const auto upper = organDrawbars(false), lower = organDrawbars(true);
    for (std::size_t i = 0; i < 9; ++i) {
      runtime->setOrganDrawbarPosition(i, static_cast<std::uint8_t>(upper[i]));
      runtime->setOrganManualDrawbarPosition(hook_keys::OrganModule::kLowerManual, i, static_cast<std::uint8_t>(lower[i]));
    }
    applyOrganManualInputs();
    (void)runtime->setOrganCabinetEnabled(organCabinetEnabled());
    const auto rotary = organRotary();
    (void)runtime->setOrganRotaryParameters(static_cast<std::uint8_t>(std::clamp(rotary.speed, 0, 2)), static_cast<float>(rotary.slowHz),
                                            static_cast<float>(rotary.fastHz), static_cast<float>(rotary.rampSeconds),
                                            static_cast<float>(rotary.depth));
  }
  applying_ = false;
  if (auto* runtime = engine_.runtime()) {
    runtime->setLiteMode(liteMode());
    runtime->setCompatibilityMode(compatibilityMode() == 1 || compatibilityMode() == 2);
  }
  applyMixer();
  applyPerformanceMappings();
  syncBlockedNotes();
  // Como o Mac: a entrada MIDI do motor só liga depois do motor pronto e configurado.
  if (auto* runtime = engine_.runtime()) runtime->setMidiInputEnabled(true);
}

// MARK: Settings

int AppModel::compatibilityMode() const {
  const auto space = session_.getProperty("workspace", juce::var());
  const auto midi = space.getProperty("midi", juce::var());
  if (midi.hasProperty("presetCompatibilityMode")) return std::clamp(static_cast<int>(midi.getProperty("presetCompatibilityMode", 0)), 0, 3);
  return static_cast<bool>(midi.getProperty("compatibility", false)) ? 1 : 0;
}

void AppModel::setCompatibilityMode(int mode) {
  mode = std::clamp(mode, 0, 3);
  if (mode == compatibilityMode()) return;
  auto& space = workspace();
  if (!space.getProperty("midi").isObject()) {
    auto* midi = new juce::DynamicObject();
    midi->setProperty("controls", juce::var(new juce::DynamicObject()));
    midi->setProperty("notes", juce::Array<juce::var>());
    space.setProperty("midi", juce::var(midi));
  }
  auto* midi = space.getProperty("midi").getDynamicObject();
  midi->setProperty("presetCompatibilityMode", mode);
  midi->setProperty("compatibility", mode == 1);
  if (auto* runtime = engine_.runtime()) runtime->setCompatibilityMode(mode == 1 || mode == 2);
  syncBlockedNotes();
  scheduleSave();
  notify();
}

bool AppModel::seamlessPresets() const { return boolOf(session_, "seamless", false); }

void AppModel::setSeamlessPresets(bool enabled) {
  objectOf(session_).setProperty("seamless", enabled);
  applyMixer();
  scheduleSave();
  notify();
}

AppModel::OrganRotary AppModel::organRotary() const {
  // session.organRotary ?? BronzeOrganRotary(speed: organRotaryFast ? 2 : 1), como o Mac.
  OrganRotary value;
  const auto stored = session_.getProperty("organRotary", juce::var());
  if (!stored.isObject()) {
    value.speed = boolOf(session_, "organRotaryFast", false) ? 2 : 1;
    return value;
  }
  auto read = [&](const char* key, double fallback) {
    const auto v = stored.getProperty(key, juce::var());
    return v.isDouble() || v.isInt() || v.isInt64() ? static_cast<double>(v) : fallback;
  };
  value.speed = static_cast<int>(read("speed", 1));
  value.slowHz = read("slowHz", 1.12);
  value.fastHz = read("fastHz", 7.75);
  value.rampSeconds = read("rampSeconds", 1.2);
  value.depth = read("depth", 1.0);
  return value;
}

void AppModel::setOrganRotary(const OrganRotary& value) {
  // BronzeOrganRotary.validate: fora das faixas o Mac recusa a mudança.
  if (value.speed < 0 || value.speed > 2 || !(value.slowHz >= 0.2 && value.slowHz <= 2) || !(value.fastHz >= 2 && value.fastHz <= 10) ||
      !(value.rampSeconds >= 0.1 && value.rampSeconds <= 10) || !(value.depth >= 0 && value.depth <= 1))
    return;
  auto* runtime = engine_.runtime();
  if (runtime == nullptr ||
      !runtime->setOrganRotaryParameters(static_cast<std::uint8_t>(value.speed), static_cast<float>(value.slowHz), static_cast<float>(value.fastHz),
                                         static_cast<float>(value.rampSeconds), static_cast<float>(value.depth)))
    return;
  auto* stored = new juce::DynamicObject();
  stored->setProperty("speed", value.speed);
  stored->setProperty("slowHz", value.slowHz);
  stored->setProperty("fastHz", value.fastHz);
  stored->setProperty("rampSeconds", value.rampSeconds);
  stored->setProperty("depth", value.depth);
  objectOf(session_).setProperty("organRotary", juce::var(stored));
  objectOf(session_).setProperty("organRotaryFast", value.speed == 2);
  scheduleSave();
  notify();
}

void AppModel::toggleOrganRotarySpeed() {
  auto next = organRotary();
  next.speed = next.speed == 2 ? 1 : 2;
  setOrganRotary(next);
}

std::array<int, 9> AppModel::organDrawbars(bool lower) const {
  // session.organDrawbars (Upper, padrão 888000000) e session.organLowerDrawbars (Lower, padrão fechado).
  const auto stored = lower ? intsOf(session_, "organLowerDrawbars", {}) : intsOf(session_, "organDrawbars", {8, 8, 8, 0, 0, 0, 0, 0, 0});
  std::array<int, 9> positions{};
  if (stored.size() == 9)
    for (std::size_t i = 0; i < 9; ++i) positions[i] = std::clamp(stored[i], 0, 8);
  else if (!lower)
    positions = {8, 8, 8, 0, 0, 0, 0, 0, 0};
  return positions;
}

void AppModel::setOrganDrawbar(bool lower, int index, int position) {
  if (index < 0 || index > 8) return;
  auto positions = organDrawbars(lower);
  positions[static_cast<std::size_t>(index)] = std::clamp(position, 0, 8);
  if (auto* runtime = engine_.runtime()) {
    // configureOrganDrawbars / configureOrganLowerDrawbars: os nove de uma vez.
    for (std::size_t i = 0; i < 9; ++i) {
      if (lower) runtime->setOrganManualDrawbarPosition(hook_keys::OrganModule::kLowerManual, i, static_cast<std::uint8_t>(positions[i]));
      else runtime->setOrganDrawbarPosition(i, static_cast<std::uint8_t>(positions[i]));
    }
  }
  juce::Array<juce::var> stored;
  for (int value : positions) stored.add(value);
  objectOf(session_).setProperty(lower ? "organLowerDrawbars" : "organDrawbars", juce::var(stored));
  scheduleSave();
  notify();
}

bool AppModel::organCabinetEnabled() const { return boolOf(session_, "organCabinetEnabled", true); }

void AppModel::toggleOrganCabinet() {
  const bool next = !organCabinetEnabled();
  auto* runtime = engine_.runtime();
  if (runtime == nullptr || !runtime->setOrganCabinetEnabled(next)) return;
  objectOf(session_).setProperty("organCabinetEnabled", next);
  scheduleSave();
  notify();
}

int AppModel::organManualInput(bool lower) const {
  const int value = intOf(session_, lower ? "organLowerInput" : "organUpperInput", -2);
  return value >= -2 && value <= 2 ? value : -2;
}

void AppModel::setOrganManualInputs(int upper, int lower) {
  objectOf(session_).setProperty("organUpperInput", upper >= -2 && upper <= 2 ? upper : -2);
  objectOf(session_).setProperty("organLowerInput", lower >= -2 && lower <= 2 ? lower : -2);
  applyOrganManualInputs();
  scheduleSave();
  notify();
}

void AppModel::applyOrganManualInputs() {
  auto* runtime = engine_.runtime();
  if (runtime == nullptr) return;
  // organManualInputSlot do Mac: -1 = todas as entradas, 0-2 = a entrada, o resto = a do módulo.
  auto slot = [](int value) -> std::uint8_t {
    if (value == -1) return hook_keys::kAllMidiInputs;
    if (value >= 0 && value <= 2) return static_cast<std::uint8_t>(value);
    return hook_keys::OrganModule::kModuleInput;
  };
  runtime->setOrganManualInputs(slot(organManualInput(false)), slot(organManualInput(true)));
}

void AppModel::setOrganManualNote(bool lower, int note, bool pressed, int velocity) {
  if (note < 0 || note > 127) return;
  setModuleScreenNote(lower ? hook_keys::kOrganLowerScreenInput : hook_keys::kOrganUpperScreenInput, note, pressed, velocity);
}

void AppModel::setSynthKeyboardNote(int note, bool pressed, int velocity) {
  if (note < 0 || note > 127) return;
  setModuleScreenNote(hook_keys::kSynthScreenInput, note, pressed, velocity);
  notify();
}

void AppModel::setModuleScreenNote(std::uint8_t input, int note, bool pressed, int velocity) {
  const std::pair<std::uint8_t, int> key{input, note};
  if (pressed) {
    acceptRangeNote(note);
    if (!moduleScreenNotes_.insert(key).second) return;
    (void)engine_.sendMidi(input, 0x90, static_cast<std::uint8_t>(note), static_cast<std::uint8_t>(std::clamp(velocity, 1, 127)));
  } else if (moduleScreenNotes_.erase(key) > 0) {
    (void)engine_.sendMidi(input, 0x80, static_cast<std::uint8_t>(note), 0);
  }
}

void AppModel::releaseModuleScreenNotes() {
  const auto sounding = moduleScreenNotes_;
  moduleScreenNotes_.clear();
  for (const auto& [input, note] : sounding) (void)engine_.sendMidi(input, 0x80, static_cast<std::uint8_t>(note), 0);
}

bool AppModel::liteMode() const { return boolOf(session_, "liteMode", false); }

void AppModel::setLiteMode(bool enabled) {
  if (enabled == liteMode()) return;
  objectOf(session_).setProperty("liteMode", enabled);
  if (enabled) {
    // O Organ (módulo 6) sai do solo e do Learn de extensão.
    if (solo_ && *solo_ == 6) { solo_.reset(); applyModuleActivation(); }
    if (rangeLearnModule_ && *rangeLearnModule_ == 6) rangeLearnModule_.reset();
  }
  if (auto* runtime = engine_.runtime()) runtime->setLiteMode(enabled);
  scheduleSave();
  notify();
}

int AppModel::routeStart(int bus) const {
  const auto mixer = session_.getProperty("workspace", juce::var()).getProperty("mixer", juce::var());
  const auto starts = mixer.getProperty("channelStarts", juce::var());
  if (!starts.isArray() || bus < 0 || bus >= starts.size()) return 0;
  return std::clamp(static_cast<int>(starts[bus]), 0, 31);
}

int AppModel::routeCount(int bus) const {
  const auto mixer = session_.getProperty("workspace", juce::var()).getProperty("mixer", juce::var());
  const auto counts = mixer.getProperty("channelCounts", juce::var());
  if (!counts.isArray() || bus < 0 || bus >= counts.size()) return 2;
  return std::clamp(static_cast<int>(counts[bus]), 1, 2);
}

void AppModel::setMixerRoute(int bus, int start, int count) {
  if (bus < 0 || bus >= 5) return;
  auto& mixer = mixerObject();
  juce::Array<juce::var> starts, counts;
  for (int i = 0; i < 5; ++i) { starts.add(routeStart(i)); counts.add(routeCount(i)); }
  starts.set(bus, std::clamp(start, 0, 31));
  counts.set(bus, std::clamp(count, 1, 2));
  mixer.setProperty("channelStarts", starts);
  mixer.setProperty("channelCounts", counts);
  applyMixer();
  if (bus == 4) {
    // Os módulos que seguem a saída padrão vão junto (como setMixerRoute do Mac).
    for (int index : layout::moduleIDs) {
      auto& p = performanceObject(index);
      const bool followsDefault = p.hasProperty("outputUsesDefault")
                                      ? static_cast<bool>(p.getProperty("outputUsesDefault"))
                                      : (intOf(juce::var(&p), "outputStart", 0) == 0 && intOf(juce::var(&p), "outputCount", 2) == 2);
      if (!followsDefault) continue;
      editPerformance(index, [start, count](juce::DynamicObject& object) {
        object.setProperty("outputUsesDefault", true);
        object.setProperty("outputStart", start);
        object.setProperty("outputCount", count);
      });
    }
  }
  scheduleSave();
  notify();
}

int AppModel::keyboardInputSlot() const {
  // BronzeNativeAppModel.keyboardInputSlot: sem teclado MIDI conectado, o teclado da tela usa a entrada 4.
  if (engine_.availableMidiInputs().isEmpty()) return 3;
  return std::clamp(keyboardMidiSlot_ - 1, 0, 2);
}

void AppModel::applyOrganFactoryDefaults() {
  auto* runtime = engine_.runtime();
  if (runtime == nullptr) return;
  for (std::size_t index = 0; index < 9; ++index) {
    runtime->setOrganDrawbarPosition(index, index < 3 ? 8 : 0);
    runtime->setOrganManualDrawbarPosition(hook_keys::OrganModule::kLowerManual, index, 0);
  }
  runtime->setOrganManualInputs(hook_keys::OrganModule::kModuleInput, hook_keys::OrganModule::kModuleInput);
  hook_keys::ModuleConfig module;
  module.enabled = false;
  module.midiInputSlot = hook_keys::kAllMidiInputs;
  module.sustainInputEnabled = true;
  module.modulationInputEnabled = true;
  module.noVelocitySensitivity = true;
  module.gainLinear = 1.0f;
  hook_keys::ModuleEffectsConfig effects;
  effects.cutoff.enabled = false;
  effects.equalizer.enabled = false;
  effects.compressor.enabled = false;
  effects.reverb.enabled = false;
  effects.delay.enabled = false;
  effects.chorus.enabled = false;
  effects.loFi.enabled = false;
  effects.autoFader.enabled = false;
  effects.tranceGate.enabled = false;
  effects.rotary.enabled = true;
  effects.rotary.speed = 1;
  effects.rotary.slowHz = 1.12f;
  effects.rotary.fastHz = 7.75f;
  effects.rotary.rampSeconds = 1.2f;
  effects.rotary.depth = 1.0f;
  effects.rotary.mix = 1.0f;
  effects.rotary.modulationEnabled = true;
  effects.rotary.cabinetEnabled = true;
  module.effects = effects;
  (void)runtime->setModuleConfig(6, module);
  (void)runtime->setModuleEffects(6, effects);
  (void)runtime->setModuleEnvelope(6, 0.0f, 15000.0f, 25000.0f, 35.0f, 0.0f, 0.0f);
}

bool AppModel::sendPerformance(int index) {
  auto* runtime = engine_.runtime();
  if (runtime == nullptr) return false;
  const auto& module = moduleVar(index);
  const juce::var p(&performanceObject(index));
  const auto context = moduleContext(index, module);
  return moduleEngine::sendPerformance(*runtime, index, p, context) &&
         moduleEngine::sendGlide(*runtime, index, p, module.getProperty("envelope", juce::var()), context);
}

void AppModel::applyModuleSettings(int index) {
  auto* runtime = engine_.runtime();
  if (runtime == nullptr) return;
  const auto& module = moduleVar(index);
  if (!moduleEngine::sendModule(*runtime, index, module, moduleContext(index, module)))
    juce::Logger::writeToLog(juce::String::fromUTF8("[Bronze] o motor recusou um ajuste do módulo ") + juce::String(layout::moduleNumber(index)));
}

void AppModel::applySnapshot(const juce::var& modulesValue) {
  auto* runtime = engine_.runtime();
  if (runtime == nullptr || !modulesValue.isArray()) return;
  const bool transition = runtime->beginPresetTransition(false, true);
  for (int index : layout::moduleIDs) {
    if (index >= modulesValue.size()) continue;
    const auto& module = modulesValue[index];
    const auto slot = static_cast<std::size_t>(index);
    if (layout::isSampleModule(index)) {
      const auto keyValue = module.getProperty("soundFontKey", juce::var());
      const std::string key = keyValue.isString() ? keyValue.toString().toStdString() : std::string();
      const auto* font = key.empty() ? nullptr : fontForKey(key);
      if (font != nullptr && !lockedKey(key)) {
        // Mesmo SF2 do que já está no módulo: o motor mantém (como o previous do Mac).
        if (loadedKeys_[slot] != key) {
          if (runtime->loadSoundFont(slot, font->path.c_str())) loadedKeys_[slot] = key;
          else { runtime->unloadSoundFont(slot); loadedKeys_[slot].clear(); }
        }
      } else {
        // Sem timbre, SF2 ausente ou timbre da biblioteca bloqueada: o módulo fica mudo.
        runtime->unloadSoundFont(slot);
        loadedKeys_[slot].clear();
      }
    }
    if (!moduleEngine::sendModule(*runtime, index, module, moduleContext(index, module)))
      juce::Logger::writeToLog(juce::String::fromUTF8("[Bronze] o motor recusou um ajuste do módulo ") + juce::String(layout::moduleNumber(index)));
  }
  if (modulesValue.size() > 7) (void)moduleEngine::sendSynth(*runtime, modulesValue[7].getProperty("synth", juce::var()));
  (void)runtime->setTempo(static_cast<float>(tempo_));
  applyModuleActivation();
  if (transition) (void)runtime->commitPresetTransition();
  syncVocoderEngine();
  // Um SF2 ou o Vocoder no módulo tira o Bronze Drummer dele.
  pruneDrummerKits();
}

void AppModel::refreshPulseClock() {
  // BPM ou compasso mudou: Glide sincronizado, Arpeggiator e Pulse seguem o tempo novo.
  auto* runtime = engine_.runtime();
  if (runtime == nullptr) return;
  for (int index : layout::moduleIDs) {
    const auto& module = moduleVar(index);
    const auto context = moduleContext(index, module);
    const auto p = module.getProperty("performance", juce::var());
    if (layout::isSampleModule(index) && static_cast<bool>(p.getProperty("glideSync", false)))
      (void)moduleEngine::sendGlide(*runtime, index, p, module.getProperty("envelope", juce::var()), context);
    const auto arp = module.getProperty("arpeggiator", juce::var());
    if (static_cast<bool>(arp.getProperty("enabled", false))) (void)moduleEngine::sendArpeggiator(*runtime, index, arp, context);
    const auto pulse = module.getProperty("pulse", juce::var());
    if (static_cast<bool>(pulse.getProperty("enabled", false))) (void)moduleEngine::sendPulse(*runtime, index, pulse, context);
  }
}

void AppModel::applyModuleActivation() {
  auto* runtime = engine_.runtime();
  if (runtime == nullptr) return;
  std::uint16_t mask = 0;
  for (int index = 0; index < layout::moduleCount; ++index) {
    const bool receives = solo_ ? *solo_ == index : boolOf(moduleVar(index), "enabled", index == 6);
    if (receives) mask |= static_cast<std::uint16_t>(1u << index);
  }
  (void)runtime->setModuleEnabledMask(mask);
  refreshDrummerRealtime();
}

void AppModel::applyMixer() {
  auto* runtime = engine_.runtime();
  if (runtime == nullptr) return;
  applyLoopChannelMode();
  auto db = [&](int bus) { const double level = mixerLevel(bus); return level <= 0 ? -90.0f : static_cast<float>(-90 + level * 90); };
  auto start = [this](int bus) { return static_cast<std::uint8_t>(routeStart(bus)); };
  auto count = [this](int bus) { return static_cast<std::uint8_t>(routeCount(bus)); };
  runtime->tracks().setOutput(start(0), count(0));
  runtime->tracks().setGainDb(db(0), mixerEnabled(0));
  runtime->setPadOutput(db(1), mixerEnabled(1), start(1), count(1), static_cast<float>(20 * std::pow(1000.0, doubleOf(session_, "padLow", 0))),
                        static_cast<float>(20 * std::pow(1000.0, doubleOf(session_, "padHigh", 1))));
  runtime->setEffectOutput(db(2), mixerEnabled(2), start(2), count(2));
  runtime->setOutputGainDb(db(4), mixerEnabled(4), start(4), count(4));
  (void)runtime->setGlobalTranspose(globalOctave() * 12 + globalTranspose());
  runtime->setMetronomeOutput(start(3), count(3));
  runtime->setSeamlessPresetSwitching(seamlessPresets());
  applyMetronome(false);
}

void AppModel::applyMetronome(bool restart) {
  // Playlist de loop escolhida ou loop tocando: o click vem do arquivo.
  if (loopPlaylistSelected() || (loopPlaying_ && selectedLoop_ && selectedLoop_->isLoop)) metronomeEnabled_ = false;
  auto* runtime = engine_.runtime();
  if (runtime == nullptr) return;
  const double level = mixerLevel(3);
  const float volume = metronomeEnabled_ && mixerEnabled(3) ? std::pow(10.0f, (level <= 0 ? -90.0f : static_cast<float>(-90 + level * 90)) / 20.0f) : 0.0f;
  runtime->setMetronome(metronomeEnabled_, static_cast<float>(tempo_), volume,
                        static_cast<std::uint8_t>(std::clamp(intOf(session_, "clickSound", 1), 1, 5)),
                        boolOf(session_, "metronomeAccent", false), boolOf(session_, "metronomeDoubleTime", false),
                        static_cast<std::uint8_t>(numerator_), static_cast<std::uint8_t>(denominator_), restart);
}

// MARK: módulos

bool AppModel::moduleIsAvailable(int index) const { return index >= 0 && index < layout::moduleCount; }

bool AppModel::moduleReceivesNotes(int index) const {
  if (!moduleIsAvailable(index)) return false;
  if (solo_) return *solo_ == index;
  auto* self = const_cast<AppModel*>(this);
  return boolOf(self->moduleVar(index), "enabled", index == 6);
}

std::string AppModel::moduleSoundName(int index) const {
  if (index == 6) return "Bronze B3";
  if (index == 7) return "Bronze Synth";
  if (isDrummer(index)) return drummerName;
  if (isVocoder(index)) return Vocoder::displayName;
  const auto* font = moduleFont(index);
  return font != nullptr ? font->name : "+";
}

std::optional<std::uint32_t> AppModel::moduleSoundTint(int index) const {
  // Com timbre, o botão fica na cor do timbre dentro da biblioteca (User: roxo).
  if (isDrummer(index)) return drummerColor;
  if (isVocoder(index)) return Vocoder::color;
  if (index == 6 || index == 7 || moduleFont(index) == nullptr) return std::nullopt;
  const auto* sound = catalogSound(index);
  return sound != nullptr ? sound->color : 0x7254bb;
}

Performance AppModel::performance(int index) const {
  auto* self = const_cast<AppModel*>(this);
  const juce::var p(&self->performanceObject(index));
  Performance out;
  out.input = intOf(p, "input", -1);
  out.lowNote = intOf(p, "lowNote", 21);
  out.highNote = intOf(p, "highNote", 108);
  out.octave = intOf(p, "octave", 0);
  out.polyphony = intOf(p, "polyphony", 70);
  out.mode = intOf(p, "mode", 0);
  out.modulationMode = intOf(p, "modulationMode", index == 6 ? 4 : 1);
  out.sustain = boolOf(p, "sustain", true);
  out.modulation = boolOf(p, "modulation", true);
  out.noSens = boolOf(p, "noSens", false);
  out.dualMono = boolOf(p, "dualMono", false);
  const auto bend = p.getProperty("pitchBend", juce::var());
  if (!bend.isVoid() && !bend.isUndefined()) out.pitchBend = static_cast<bool>(bend);
  out.transpose = intOf(p, "transpose", 0);
  return out;
}

juce::var AppModel::performanceDefaults(int index) const {
  const auto performance = moduleDefaults(index).getProperty("performance", juce::var());
  return performance.isObject() ? deepCopy(performance) : initialPerformance(index);
}

AppModel::GlobalVelocity AppModel::globalVelocity() const {
  GlobalVelocity out;
  const auto value = session_.getProperty("workspace", juce::var()).getProperty("globalVelocity", juce::var());
  if (!value.isObject()) return out;
  out.saved = true;
  auto read = [](const juce::var& list) -> std::optional<std::vector<int>> {
    auto* items = list.getArray();
    if (items == nullptr || items->size() != 5) return std::nullopt;
    std::vector<int> result;
    for (const auto& item : *items) result.push_back(std::clamp(static_cast<int>(item), 0, 127));
    return result;
  };
  if (auto curve = read(value.getProperty("curve", juce::var()))) out.curve = *curve;
  out.inputs = read(value.getProperty("inputs", juce::var()));
  return out;
}

void AppModel::setGlobalVelocity(const GlobalVelocity& value) {
  // BronzeGlobalVelocityCurve.validate: 5 pontos de 0 a 127 e posições em ordem.
  auto valid = [](const std::vector<int>& list) {
    return list.size() == 5 && std::all_of(list.begin(), list.end(), [](int v) { return v >= 0 && v <= 127; });
  };
  if (!valid(value.curve)) return;
  if (value.inputs && (!valid(*value.inputs) || !std::is_sorted(value.inputs->begin(), value.inputs->end()))) return;
  auto list = [](const std::vector<int>& values) {
    juce::Array<juce::var> items;
    for (int v : values) items.add(v);
    return juce::var(items);
  };
  auto* object = new juce::DynamicObject();
  object->setProperty("curve", list(value.curve));
  if (value.inputs) object->setProperty("inputs", list(*value.inputs));
  workspace().setProperty("globalVelocity", juce::var(object));
  for (int index = 0; index < layout::moduleCount; ++index) {
    if (static_cast<int>(performanceValue(index).getProperty("velocityMode", -1)) != 5) continue;
    editPerformance(index, [&](juce::DynamicObject& p) {
      p.setProperty("velocityCurve", list(value.curve));
      if (value.inputs) p.setProperty("velocityInputs", list(*value.inputs));
      else p.removeProperty("velocityInputs");
    });
  }
  scheduleSave();
  notify();
}

void AppModel::editPerformance(int index, const std::function<void(juce::DynamicObject&)>& change) {
  if (!moduleIsAvailable(index) || applying_) return;
  auto& object = performanceObject(index);
  const auto before = juce::var(object.clone().release());
  change(object);
  if (!sendPerformance(index)) {
    // O motor recusou: volta como estava.
    for (const auto& property : before.getDynamicObject()->getProperties()) object.setProperty(property.name, property.value);
    return;
  }
  scheduleSave();
  notify();
}

// MARK: Settings do módulo

const char* AppModel::partKey(Part part) {
  switch (part) {
    case Part::envelope: return "envelope";
    case Part::tone: return "tone";
    case Part::equalizer: return "equalizer";
    case Part::reverb: return "reverb";
    case Part::delay: return "delay";
    case Part::soundEffects: return "soundEffects";
    case Part::pulse: return "pulse";
    case Part::arpeggiator: return "arpeggiator";
  }
  return "";
}

/// BronzeEnvelope.organ: o envelope do Bronze B3 é fixo (os controles aparecem apagados).
static juce::var organEnvelope() {
  auto* envelope = new juce::DynamicObject();
  envelope->setProperty("attackMs", 0.0);
  envelope->setProperty("releaseMs", 35.0);
  envelope->setProperty("holdMs", 15000.0);
  envelope->setProperty("decayMs", 25000.0);
  envelope->setProperty("sustainDb", 0.0);
  return juce::var(envelope);
}

juce::var AppModel::modulePart(int index, Part part) const {
  if (index < 0 || index >= layout::moduleCount) return {};
  if (index == 6 && part == Part::envelope) return organEnvelope();
  auto* self = const_cast<AppModel*>(this);
  auto value = self->moduleVar(index).getProperty(partKey(part), juce::var());
  if (!value.isObject()) value = factoryModule(index).getProperty(partKey(part), juce::var());
  return deepCopy(value);
}

juce::var AppModel::moduleDefaults(int index) const {
  // catalogDefaults ?? BronzeModuleSettings.factory(i), como no resetModulePage do Mac.
  if (auto defaults = timbreDefaults(index)) return *defaults;
  const char* factoryKey = index == 7 ? "synth" : index == 6 ? "organ" : "instrument";
  return deepCopy(factory_.getProperty(factoryKey, juce::var()).getProperty("apple", juce::var()));
}

void AppModel::editModulePart(int index, Part part, const std::function<void(juce::DynamicObject&)>& change) {
  if (!moduleIsAvailable(index) || applying_) return;
  auto* runtime = engine_.runtime();
  if (runtime == nullptr) return;
  auto& module = objectOf(moduleVar(index));
  const char* key = partKey(part);
  if (index == 6 && part == Part::envelope) {
    module.setProperty(key, organEnvelope());
    return;
  }
  if (!module.getProperty(key).isObject()) {
    auto initial = factoryModule(index).getProperty(key, juce::var());
    module.setProperty(key, initial.isObject() ? deepCopy(initial) : juce::var(new juce::DynamicObject()));
  }
  const auto before = deepCopy(module.getProperty(key));
  change(*module.getProperty(key).getDynamicObject());
  const juce::var value = module.getProperty(key);
  const auto& moduleValue = moduleVar(index);
  const auto context = moduleContext(index, moduleValue);
  bool sent = false;
  switch (part) {
    case Part::envelope:
      sent = moduleEngine::sendEnvelope(*runtime, index, value, juce::var(&performanceObject(index)), context);
      break;
    case Part::tone: sent = moduleEngine::sendTone(*runtime, index, value); break;
    case Part::equalizer: sent = moduleEngine::sendEqualizer(*runtime, index, value); break;
    case Part::reverb: sent = moduleEngine::sendReverb(*runtime, index, value); break;
    case Part::delay: sent = moduleEngine::sendDelay(*runtime, index, value); break;
    case Part::soundEffects: sent = moduleEngine::sendSoundEffects(*runtime, index, value); break;
    case Part::pulse: sent = moduleEngine::sendPulse(*runtime, index, value, context); break;
    case Part::arpeggiator: sent = moduleEngine::sendArpeggiator(*runtime, index, value, context); break;
  }
  if (!sent) {
    // O motor recusou (valor fora da faixa): fica como estava.
    module.setProperty(key, before);
    return;
  }
  scheduleSave();
  notify();
}

void AppModel::replaceModulePart(int index, Part part, const juce::var& value) {
  if (!value.isObject()) return;
  editModulePart(index, part, [&value](juce::DynamicObject& object) {
    object.clear();
    for (const auto& property : value.getDynamicObject()->getProperties()) object.setProperty(property.name, deepCopy(property.value));
  });
}

juce::var AppModel::performanceValue(int index) const {
  if (index < 0 || index >= layout::moduleCount) return {};
  auto* self = const_cast<AppModel*>(this);
  return deepCopy(juce::var(&self->performanceObject(index)));
}

void AppModel::replacePerformance(int index, const juce::var& value) {
  if (!value.isObject()) return;
  editPerformance(index, [&value](juce::DynamicObject& object) {
    object.clear();
    for (const auto& property : value.getDynamicObject()->getProperties()) object.setProperty(property.name, deepCopy(property.value));
  });
}

bool AppModel::pedalNoiseAvailable(int index) const {
  const auto* sound = catalogSound(index);
  return layout::isSampleModule(index) && sound != nullptr && catalog_.acceptsPedalNoise(*sound);
}

bool AppModel::releaseNoiseAvailable(int index) const {
  const auto* sound = catalogSound(index);
  return layout::isSampleModule(index) && sound != nullptr && catalog_.acceptsReleaseNoise(*sound);
}

bool AppModel::feltAvailable(int index) const {
  const auto* sound = catalogSound(index);
  return layout::isSampleModule(index) && sound != nullptr && catalog_.acceptsFelt(*sound);
}

double AppModel::fader(int index) const {
  auto* self = const_cast<AppModel*>(this);
  return std::min(ModuleGain::maximumValue, doubleOf(self->moduleVar(index), "fader", 1.0));
}

void AppModel::setModuleFader(int index, double value) {
  if (!moduleIsAvailable(index) || !std::isfinite(value)) return;
  value = std::clamp(value, 0.0, ModuleGain::maximumValue);
  auto* runtime = engine_.runtime();
  if (runtime == nullptr || !runtime->setModuleGainDb(static_cast<std::size_t>(index), static_cast<float>(ModuleGain::decibels(value)))) return;
  objectOf(moduleVar(index)).setProperty("fader", value);
  // Banco no modo Master: o volume vale para o banco todo.
  const int bank = activePreset_ ? *activePreset_ / layout::slotsPerBank : presetBank_;
  if (bankSharesVolumes(bank)) {
    auto faders = workspace().getProperty("bankFaders");
    auto settings = faders.getProperty(juce::Identifier(juce::String(bank)), juce::var());
    auto volumes = settings.getProperty("volumes", juce::var());
    if (volumes.isArray() && index < volumes.size()) volumes.getArray()->set(index, value);
  }
  scheduleSave();
  notify();
}

void AppModel::toggleModuleEnabled(int index) {
  if (!moduleIsAvailable(index)) return;
  auto& module = objectOf(moduleVar(index));
  if (solo_ && *solo_ == index) {
    module.setProperty("enabled", false);
    solo_.reset();
  } else {
    module.setProperty("enabled", !boolOf(moduleVar(index), "enabled", index == 6));
  }
  applyModuleActivation();
  scheduleSave();
  notify();
}

void AppModel::toggleModuleSolo(int index) {
  if (!moduleIsAvailable(index)) return;
  if (solo_ && *solo_ == index) solo_.reset(); else solo_ = index;
  applyModuleActivation();
  scheduleSave();
  notify();
}

void AppModel::learnRange(int module, bool low) {
  if (!moduleIsAvailable(module)) return;
  if (rangeLearnModule_ && *rangeLearnModule_ == module && rangeLearnLow_ == low) rangeLearnModule_.reset();
  else { rangeLearnModule_ = module; rangeLearnLow_ = low; }
  notify();
}

void AppModel::resetRange(int module) {
  if (!moduleIsAvailable(module)) return;
  if (rangeLearnModule_ && *rangeLearnModule_ == module) rangeLearnModule_.reset();
  editPerformance(module, [](juce::DynamicObject& p) { p.setProperty("lowNote", 21); p.setProperty("highNote", 108); });
}

// MARK: mixer e transporte

double AppModel::mixerLevel(int bus) const {
  auto* self = const_cast<AppModel*>(this);
  const auto levels = self->mixerObject().getProperty("levels");
  return levels.isArray() && bus < levels.size() ? std::clamp(static_cast<double>(levels[bus]), 0.0, 1.0) : 1.0;
}

bool AppModel::mixerEnabled(int bus) const {
  auto* self = const_cast<AppModel*>(this);
  const auto enabled = self->mixerObject().getProperty("enabled");
  return enabled.isArray() && bus < enabled.size() ? static_cast<bool>(enabled[bus]) : true;
}

void AppModel::setMixerLevel(int bus, double value) {
  if (bus < 0 || bus >= 5 || !std::isfinite(value) || applying_) return;
  auto levels = mixerObject().getProperty("levels");
  if (!levels.isArray() || levels.size() != 5) levels = array({1.0, 1.0, 1.0, 1.0, 1.0});
  levels.getArray()->set(bus, std::clamp(value, 0.0, 1.0));
  mixerObject().setProperty("levels", levels);
  applyMixer();
  scheduleSave();
  notify();
}

int AppModel::globalOctave() const { auto* self = const_cast<AppModel*>(this); return intOf(juce::var(&self->mixerObject()), "octave", 0); }
int AppModel::globalTranspose() const { auto* self = const_cast<AppModel*>(this); return intOf(juce::var(&self->mixerObject()), "transpose", 0); }
bool AppModel::globalMono() const { auto* self = const_cast<AppModel*>(this); return boolOf(juce::var(&self->mixerObject()), "mono", false); }

void AppModel::shiftGlobalPitch(int octave, int transpose) {
  if (applying_) return;
  const int nextOctave = std::clamp(globalOctave() + octave, -3, 3);
  const int nextTranspose = std::clamp(globalTranspose() + transpose, -12, 12);
  auto* runtime = engine_.runtime();
  if (runtime == nullptr || !runtime->setGlobalTranspose(nextOctave * 12 + nextTranspose)) return;
  mixerObject().setProperty("octave", nextOctave);
  mixerObject().setProperty("transpose", nextTranspose);
  scheduleSave();
  notify();
}

void AppModel::toggleGlobalMono() {
  if (applying_) return;
  const bool next = !globalMono();
  for (int index : layout::moduleIDs) editPerformance(index, [next](juce::DynamicObject& p) { p.setProperty("dualMono", next); });
  mixerObject().setProperty("mono", next);
  scheduleSave();
  notify();
}

void AppModel::setTempo(double value) {
  if (!std::isfinite(value) || loadingLoop_) return;
  // O BPM do app é sempre inteiro (botões, Tap Tempo, digitado e sessões antigas).
  tempo_ = std::clamp(std::round(value), 60.0, 300.0);
  if (auto* runtime = engine_.runtime()) (void)runtime->setTempo(static_cast<float>(tempo_));
  refreshPulseClock();
  if (selectedLoop_ && selectedLoop_->isLoop) {
    const float rate = static_cast<float>(tempo_ / 120.0);
    (void)trackControl([rate](hook_keys::TrackPlayer& player) { player.setPlaybackRate(100, rate); return true; });
  }
  applyMetronome(false);
  scheduleSave();
  notify();
}

void AppModel::tapTempo() {
  const double t = now();
  if (!taps_.empty() && t - taps_.back() > 2) taps_.clear();
  taps_.push_back(t);
  if (taps_.size() > 5) taps_.erase(taps_.begin(), taps_.end() - 5);
  if (taps_.size() > 1) setTempo(60.0 * static_cast<double>(taps_.size() - 1) / (t - taps_.front()));
}

void AppModel::toggleMetronome() {
  if (metronomeBlocked()) return;
  metronomeEnabled_ = !metronomeEnabled_;
  applyMetronome(metronomeEnabled_ && !loopPlaying_);
  notify();
}

void AppModel::setTimeSignature(int numerator, int denominator) {
  numerator_ = std::clamp(numerator, 1, 16);
  denominator_ = std::clamp(denominator, 1, 16);
  refreshPulseClock();
  applyMetronome(false);
  scheduleSave();
  notify();
}

bool AppModel::metronomeAccent() const { return boolOf(session_, "metronomeAccent", false); }
bool AppModel::metronomeDoubleTime() const { return boolOf(session_, "metronomeDoubleTime", false); }
int AppModel::metronomeClickSound() const { return std::clamp(intOf(session_, "clickSound", 1), 1, 5); }

void AppModel::setMetronomeOptions(bool accent, bool doubleTime) {
  objectOf(session_).setProperty("metronomeAccent", accent);
  objectOf(session_).setProperty("metronomeDoubleTime", doubleTime);
  applyMetronome(false);
  scheduleSave();
  notify();
}

void AppModel::selectMetronomeClick(int sound) {
  objectOf(session_).setProperty("clickSound", std::clamp(sound, 1, 5));
  applyMetronome(false);
  scheduleSave();
  notify();
}

void AppModel::panic() {
  for (int note : touchNotes_) {
    const auto found = keyboardNoteRoutes_.find(note);
    const int route = found != keyboardNoteRoutes_.end() ? found->second : keyboardInputSlot();
    (void)engine_.sendMidi(static_cast<std::uint8_t>(route), 0x80, static_cast<std::uint8_t>(note), 0);
  }
  keyboardNoteRoutes_.clear();
  touchNotes_.clear();
  releaseModuleScreenNotes();
  endEffectTouches();
  if (auto* runtime = engine_.runtime()) runtime->stopAllNotes();
  activePad_.reset();
  midiNotes_.clear();
  for (auto& notes : chordNotes_) notes.clear();
  chordHeld_.clear();
  chord_.clear();
  notify();
}

// MARK: presets

PresetSlot AppModel::preset(int index) const {
  PresetSlot slot;
  const auto presets = session_.getProperty("presets", juce::var());
  if (!presets.isArray() || index < 0 || index >= presets.size()) return slot;
  const auto value = presets[index];
  slot.name = value.getProperty("name", "Empty").toString().toStdString();
  slot.color = std::clamp(intOf(value, "color", 0), 0, 15);
  slot.hasModules = value.getProperty("modules", juce::var()).isArray();
  return slot;
}

std::string AppModel::presetBankName(int bank) const {
  // Nomes salvos pelo usuário no workspace; sem nome: A, B, C, D (como no Mac).
  const auto names = session_.getProperty("workspace", juce::var()).getProperty("presetBankNames", juce::var());
  if (names.isArray() && bank < names.size() && names[bank].toString().isNotEmpty()) return names[bank].toString().toStdString();
  static const char* const defaults[] = {"A", "B", "C", "D", "E", "F"};
  return defaults[std::clamp(bank, 0, 5)];
}

void AppModel::selectPresetBank(int bank) {
  if (bank < 0 || bank >= layout::bankCount) return;
  presetBank_ = bank;
  scheduleSave();
  notify();
}

void AppModel::recallPreset(int index) { recall(index, juce::var()); }

juce::Array<juce::var>& AppModel::presetsArray() {
  auto& session = objectOf(session_);
  if (!session.getProperty("presets").isArray()) session.setProperty("presets", defaultSession().getProperty("presets", {}));
  return *session.getProperty("presets").getArray();
}

bool AppModel::bankSharesVolumes(int bank) const {
  const auto faders = session_.getProperty("workspace", juce::var()).getProperty("bankFaders", juce::var())
                          .getProperty(juce::Identifier(juce::String(bank)), juce::var());
  return faders.getProperty("mode", "default").toString() == "master";
}

std::vector<double> AppModel::bankVolumes(int bank) const {
  std::vector<double> volumes(layout::moduleCount, 1.0);
  const auto faders = session_.getProperty("workspace", juce::var()).getProperty("bankFaders", juce::var())
                          .getProperty(juce::Identifier(juce::String(bank)), juce::var());
  const auto saved = faders.getProperty("volumes", juce::var());
  if (saved.isArray())
    for (int i = 0; i < std::min(saved.size(), layout::moduleCount); ++i)
      volumes[static_cast<std::size_t>(i)] = std::min(ModuleGain::maximumValue, static_cast<double>(saved[i]));
  return volumes;
}

juce::var AppModel::modulesForSavingPreset(int index) {
  // BronzeNativeAppModel.modulesForSavingPreset: o estado atual; no modo Master os volumes do preset ficam como estavam.
  auto saving = deepCopy(modules());
  if (bankSharesVolumes(index / layout::slotsPerBank)) {
    const auto saved = presetsArray()[index].getProperty("modules", juce::var());
    for (int i = 0; i < saving.size(); ++i) {
      const double fader = saved.isArray() && i < saved.size() ? doubleOf(saved[i], "fader", 1.0) : 1.0;
      objectOf(saving.getArray()->getReference(i)).setProperty("fader", fader);
    }
  }
  return saving;
}

void AppModel::storeActivePreset() {
  if (applying_) return;
  auto& presets = presetsArray();
  // Sessão antiga sem preset ativo: o som atual vai para um espaço livre antes de trocar.
  if (!activePreset_) {
    for (int i = presetBank_ * layout::slotsPerBank; i < (presetBank_ + 1) * layout::slotsPerBank && !activePreset_; ++i)
      if (!presets[i].getProperty("modules", juce::var()).isArray()) activePreset_ = i;
    for (int i = 0; i < layout::bankCount * layout::slotsPerBank && !activePreset_; ++i)
      if (!presets[i].getProperty("modules", juce::var()).isArray()) activePreset_ = i;
  }
  if (!activePreset_) return;
  const int index = *activePreset_;
  auto& slot = objectOf(presets.getReference(index));
  const bool empty = !slot.getProperty("modules").isArray();
  if (empty && slot.getProperty("name").toString() == "Empty") slot.setProperty("color", kPresetOrder[static_cast<std::size_t>(index % 16)]);
  slot.setProperty("modules", modulesForSavingPreset(index));
  if (slot.getProperty("name").toString() == "Empty" || slot.getProperty("name").isVoid()) slot.setProperty("name", "Preset");
}

void AppModel::recall(int index, const juce::var& replacement) {
  if (index < 0 || index >= layout::bankCount * layout::slotsPerBank || applying_) return;
  storeActivePreset();
  const bool replacing = replacement.isObject();
  if (activePreset_ && *activePreset_ == index && !replacing) { saveNow(); notify(); return; }
  auto& presets = presetsArray();
  const juce::var target = replacing ? deepCopy(replacement) : deepCopy(presets[index]);
  juce::var local = target.getProperty("modules", juce::var());
  if (local.isArray()) {
    local = deepCopy(local);
    while (local.size() < layout::moduleCount) {
      auto module = factoryModule(local.size());
      module.getDynamicObject()->setProperty("enabled", false);
      local.getArray()->add(module);
    }
  } else {
    // Preset vazio: os módulos de fábrica, todos desligados.
    juce::Array<juce::var> defaults;
    for (int i = 0; i < layout::moduleCount; ++i) {
      auto module = factoryModule(i);
      module.getDynamicObject()->setProperty("enabled", false);
      defaults.add(module);
    }
    local = juce::var(defaults);
  }
  const int bank = index / layout::slotsPerBank;
  if (bankSharesVolumes(bank)) {
    const auto volumes = bankVolumes(bank);
    for (int i = 0; i < local.size(); ++i) objectOf(local.getArray()->getReference(i)).setProperty("fader", volumes[static_cast<std::size_t>(i)]);
  }
  objectOf(session_).setProperty("modules", local);
  solo_.reset();
  applying_ = true;
  applySnapshot(local);
  applying_ = false;
  presets.set(index, target);
  activePreset_ = index;
  saveNow();
  notify();
}

juce::var AppModel::copyPreset(int index) {
  if (index < 0 || index >= layout::bankCount * layout::slotsPerBank || applying_) return {};
  if (activePreset_ && *activePreset_ == index) storeActivePreset();
  const auto slot = presetsArray()[index];
  return slot.getProperty("modules", juce::var()).isArray() ? deepCopy(slot) : juce::var();
}

void AppModel::pastePreset(const juce::var& preset, int index) {
  if (!preset.getProperty("modules", juce::var()).isArray() || !persistenceAvailable_) return;
  recall(index, preset);
}

void AppModel::savePreset(int index, const std::string& name, int color) {
  if (index < 0 || index >= layout::bankCount * layout::slotsPerBank || applying_ || !persistenceAvailable_) return;
  storeActivePreset();
  auto trimmed = juce::String(name).trim().substring(0, 40);
  auto& presets = presetsArray();
  const auto mappings = presets[index].getProperty("faderMappings", juce::var());
  auto* slot = new juce::DynamicObject();
  slot->setProperty("name", trimmed.isEmpty() ? "Preset " + juce::String(index % 16 + 1) : trimmed);
  slot->setProperty("color", std::clamp(color, 0, 15));
  slot->setProperty("modules", modulesForSavingPreset(index));
  if (!mappings.isVoid()) slot->setProperty("faderMappings", mappings);
  presets.set(index, juce::var(slot));
  activePreset_ = index;
  if (bankSharesVolumes(index / layout::slotsPerBank)) {
    const auto volumes = bankVolumes(index / layout::slotsPerBank);
    for (int i : layout::moduleIDs) setModuleFader(i, volumes[static_cast<std::size_t>(i)]);
  }
  saveNow();
  notify();
}

void AppModel::renamePreset(int index, const std::string& name, int color) {
  if (index < 0 || index >= layout::bankCount * layout::slotsPerBank || applying_ || !persistenceAvailable_) return;
  auto& slot = objectOf(presetsArray().getReference(index));
  const auto trimmed = juce::String(name).trim().substring(0, 40);
  if (trimmed.isNotEmpty()) slot.setProperty("name", trimmed);
  slot.setProperty("color", std::clamp(color, 0, 15));
  saveNow();
  notify();
}

void AppModel::renamePresetBank(int bank, const std::string& name) {
  if (bank < 0 || bank >= layout::bankCount) return;
  static const char* const defaults[] = {"A", "B", "C", "D", "E", "F"};
  auto& space = workspace();
  auto names = space.getProperty("presetBankNames");
  if (!names.isArray() || names.size() < 6) {
    juce::Array<juce::var> list;
    for (int i = 0; i < 6; ++i) list.add(names.isArray() && i < names.size() ? names[i] : juce::var(defaults[i]));
    names = juce::var(list);
  }
  auto trimmed = juce::String(name).trim();
  if (trimmed.isEmpty()) trimmed = defaults[bank];
  names.getArray()->set(bank, trimmed.substring(0, 12));
  space.setProperty("presetBankNames", names);
  saveNow();
  notify();
}

// MARK: teclado

void AppModel::acceptRangeNote(int note) {
  if (!rangeLearnModule_ || note < 0 || note > 127) return;
  const int index = *rangeLearnModule_;
  const bool low = rangeLearnLow_;
  rangeLearnModule_.reset();
  editPerformance(index, [note, low](juce::DynamicObject& p) {
    const int lowNote = static_cast<int>(p.getProperty("lowNote")), highNote = static_cast<int>(p.getProperty("highNote"));
    if (low) { p.setProperty("lowNote", note); p.setProperty("highNote", std::max(note, highNote)); }
    else { p.setProperty("highNote", note); p.setProperty("lowNote", std::min(note, lowNote)); }
  });
  notify();
}

void AppModel::setKeyboardNote(int note, bool pressed, int velocity) {
  if (note < 0 || note > 127) return;
  if (pressed) {
    acceptRangeNote(note);
    if (!touchNotes_.insert(note).second) return;
    const int route = keyboardInputSlot();
    keyboardNoteRoutes_[note] = route;
    (void)engine_.sendMidi(static_cast<std::uint8_t>(route), 0x90, static_cast<std::uint8_t>(note), static_cast<std::uint8_t>(std::clamp(velocity, 1, 127)));
  } else {
    if (touchNotes_.erase(note) == 0) return;
    const auto found = keyboardNoteRoutes_.find(note);
    const int route = found != keyboardNoteRoutes_.end() ? found->second : keyboardInputSlot();
    if (found != keyboardNoteRoutes_.end()) keyboardNoteRoutes_.erase(found);
    (void)engine_.sendMidi(static_cast<std::uint8_t>(route), 0x80, static_cast<std::uint8_t>(note), 0);
  }
  notify();
}

void AppModel::setKeyboardPitch(double normalized) {
  if (!std::isfinite(normalized)) return;
  pitch_ = std::clamp(normalized, 0.0, 1.0);
  const int value = static_cast<int>(std::round(pitch_ * 16383));
  (void)engine_.sendMidi(static_cast<std::uint8_t>(keyboardInputSlot()), 0xE0, static_cast<std::uint8_t>(value & 0x7f), static_cast<std::uint8_t>((value >> 7) & 0x7f));
  notify();
}

void AppModel::setKeyboardModulation(double normalized) {
  if (!std::isfinite(normalized)) return;
  modulation_ = std::clamp(normalized, 0.0, 1.0);
  const int route = keyboardInputSlot();
  if (modulationRoute_ && *modulationRoute_ != route && engine_.sendMidi(static_cast<std::uint8_t>(*modulationRoute_), 0xB0, 1, 0))
    receiveOrganModulation(0, *modulationRoute_);
  const int value = static_cast<int>(std::lround(modulation_ * 127));
  if (engine_.sendMidi(static_cast<std::uint8_t>(route), 0xB0, 1, static_cast<std::uint8_t>(value))) receiveOrganModulation(value, route);
  modulationRoute_ = modulation_ == 0 ? std::nullopt : std::optional<int>(route);
  notify();
}

void AppModel::receiveMidi(const MidiEvent& event) {
  const int type = event.status & 0xf0;
  const int channel = (event.status & 0x0f) + 1;
  if (event.blocked) {
    // Modo Learn Note: a nota do preset só troca o preset.
    receivePresetNote(event.device, channel, event.data1, event.data2);
    return;
  }
  if (type == 0xC0) {
    receiveProgram(event.device, channel, event.data1);
    return;
  }
  if (type == 0xB0) receiveControl(event.slot, event.device, channel, event.data1, event.data2);
  if (type == 0xB0 || type == 0x90) receiveDrummerMidi(type, channel, event.data1, event.data2);
  if (type == 0x90 || type == 0x80) {
    const int velocity = type == 0x90 ? event.data2 : 0;
    receivePresetNote(event.device, channel, event.data1, velocity);
    receiveLearnNote(channel, event.data1, velocity);
    const bool on = type == 0x90 && event.data2 > 0;
    if (on) midiNotes_.insert(event.data1); else midiNotes_.erase(event.data1);
    if (on) acceptRangeNote(event.data1);
    if (event.slot == 0) {
      if (on) { chordNotes_[0].insert(event.data1); chordHeld_.erase(event.data1); }
      else if (chordNotes_[0].erase(event.data1) > 0 && chordPedal_) chordHeld_.insert(event.data1);
      updateChordDisplay();
    }
  } else if (type == 0xB0 && event.data1 == 64 && event.slot == 0) {
    chordPedal_ = event.data2 >= 64;
    if (!chordPedal_) chordHeld_.clear();
    updateChordDisplay();
  }
}

bool AppModel::receiveOrganModulation(int value, int slot) {
  if (engine_.runtime() == nullptr || applying_ || !moduleReceivesNotes(6)) return false;
  // BronzeModulePerformance.rotarySpeed(forModulation:from:): só no modo Wheel Rotary e da entrada do Organ.
  const auto p = performance(6);
  if (!p.modulation || p.modulationMode != 4 || !(p.input == -1 || p.input == slot || slot == 3)) return false;
  const int speed = value >= 64 ? 2 : 1;
  if (organRotary().speed != speed) {
    auto next = organRotary();
    next.speed = speed;
    setOrganRotary(next);
  }
  return true;
}

void AppModel::updateChordDisplay() {
  std::vector<int> sounding(chordNotes_[0].begin(), chordNotes_[0].end());
  for (int note : chordHeld_) if (!chordNotes_[0].count(note)) sounding.push_back(note);
  chord_ = sounding.empty() ? "" : chord::name(sounding);
}

// MARK: medidores

void AppModel::refreshMeters() {
  auto* runtime = engine_.runtime();
  const double t = now();
  const double elapsed = lastMeterTime_ > 0 ? t - lastMeterTime_ : 1.0 / 30;
  lastMeterTime_ = t;
  if (runtime == nullptr) return;
  const auto peaks = runtime->consumeModulePeaks();
  for (int index : layout::moduleIDs) {
    auto& level = moduleLevels_[static_cast<std::size_t>(index)];
    const double left = static_cast<std::size_t>(index * 2) < peaks.size() ? peaks[static_cast<std::size_t>(index * 2)] : 0;
    const double right = static_cast<std::size_t>(index * 2 + 1) < peaks.size() ? peaks[static_cast<std::size_t>(index * 2 + 1)] : 0;
    level[0] = MeterDisplay::smooth(left, level[0], elapsed);
    level[1] = MeterDisplay::smooth(right, level[1], elapsed);
  }
  const auto master = runtime->consumeMasterPeaks();
  const auto tracks = runtime->consumeTrackPeaks();
  const auto click = runtime->consumeMetronomePeaks();
  const auto pads = runtime->consumePadPeaks();
  const auto effects = runtime->consumeEffectPeaks();
  const double values[5] = {std::max(tracks[0], tracks[1]), std::max(pads[0], pads[1]), std::max(effects[0], effects[1]),
                            std::max(click[0], click[1]), std::max(master[0], master[1])};
  for (int bus = 0; bus < 5; ++bus) outputLevels_[static_cast<std::size_t>(bus)] = MeterDisplay::smooth(values[bus], outputLevels_[static_cast<std::size_t>(bus)], elapsed);
  if (++meterFrame_ % 60 == 0) {
    cpu_ = static_cast<int>(std::round(std::clamp(engine_.audioLoad(), 0.0f, 1.0f) * 100));
#if JUCE_MAC
    vm_statistics64_data_t stats{};
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    if (host_statistics64(mach_host_self(), HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&stats), &count) == KERN_SUCCESS) {
      vm_size_t pageSize = 0;
      host_page_size(mach_host_self(), &pageSize);
      const double used = static_cast<double>(stats.active_count + stats.wire_count + stats.compressor_page_count) * static_cast<double>(pageSize);
      const double total = static_cast<double>(juce::SystemStats::getMemorySizeInMegabytes()) * 1024.0 * 1024.0;
      memory_ = std::min(100, static_cast<int>(std::round(100.0 * used / std::max(1.0, total))));
    }
#elif JUCE_WINDOWS
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof status;
    if (GlobalMemoryStatusEx(&status)) memory_ = static_cast<int>(status.dwMemoryLoad);
#elif JUCE_ANDROID
    double total = 0, available = 0;
    if (FILE* info = std::fopen("/proc/meminfo", "r")) {
      char line[128];
      while (std::fgets(line, sizeof line, info) != nullptr) {
        std::sscanf(line, "MemTotal: %lf", &total);
        if (std::sscanf(line, "MemAvailable: %lf", &available) == 1) break;
      }
      std::fclose(info);
    }
    if (total > 0) memory_ = std::clamp(static_cast<int>(std::round(100.0 * (total - available) / total)), 0, 100);
#endif
  }
}

void AppModel::setSpectrumModule(std::optional<int> module, int drummerChannel) {
  if (!module) drummerChannel = -1;
  if (module == spectrumModule_ && drummerChannel == spectrumDrummerChannel_) return;
  spectrumModule_ = module;
  spectrumDrummerChannel_ = drummerChannel;
  spectrum_.clear();
}

void AppModel::tick() {
  // Gravando, o REC pulsa: a tela redesenha a cada passo.
  bool moved = recording_;
  engine_.drainMidi([this, &moved](const MidiEvent& event) { receiveMidi(event); moved = true; });
  const auto modules = moduleLevels_;
  const auto outputs = outputLevels_;
  const auto cpu = cpu_, memory = memory_;
  const double before = lastMeterTime_;
  refreshMeters();
  if (pollVocoder(before > 0 ? lastMeterTime_ - before : 1.0 / 30)) moved = true;
  if (modules != moduleLevels_ || outputs != outputLevels_ || cpu != cpu_ || memory != memory_) moved = true;
  if (spectrumModule_) {
    if (auto* runtime = engine_.runtime()) {
      const auto levels = runtime->readEqSpectrum(*spectrumModule_, spectrumDrummerChannel_);
      if (spectrum_.size() != levels.size() || !std::equal(levels.begin(), levels.end(), spectrum_.begin())) {
        spectrum_.assign(levels.begin(), levels.end());
        moved = true;
      }
    }
  }
  if (padsPageVisible_) {
    // Página Pads - Efects aberta: quais efeitos do banco estão soando (acende o botão).
    if (auto* runtime = engine_.runtime()) {
      const int start = fxBank() * 12;
      for (std::size_t index = 0; index < 12; ++index) {
        const bool active = runtime->effectIsActive(static_cast<std::size_t>(start) + index);
        if (active != effectLevels_[index]) { effectLevels_[index] = active; moved = true; }
      }
    }
  }
  receiveEffects();
  const double clock = loopPosition_;
  pollTracks();
  if (clock != loopPosition_) moved = true;
  if (moved && live) live();
  if (saveAt_ > 0 && now() >= saveAt_) saveNow();
  pollDownload();
  pollBackup();
  pollMigration();
  pollRecording();
  pollRecordingExport();
  pollRequest();
  pollDrummer();
}

}  // namespace bk
