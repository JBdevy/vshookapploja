// Bronze Synth (módulo 7) do AppModel: o catálogo CatSynth.json, o patch da sessão e os presets do
// Synth. Porta do BronzeSynth / BronzeSynthPreset (BronzeNativeSession.swift, BronzeUserWorkspace.swift)
// e de setSynth, recallSynthPreset, resetSynthPreset e renameSynthPreset do BronzeNativeAppModel.swift.

#include "model/AppModel.h"

#include "model/ModuleEngine.h"

#include <algorithm>
#include <cmath>

namespace bk {

namespace {

constexpr int kSynthModule = 7;
constexpr int kPatchSize = 34;
constexpr int kSynthPresetSlots = 16;

juce::DynamicObject& objectOf(juce::var& value) {
  if (value.getDynamicObject() == nullptr) value = juce::var(new juce::DynamicObject());
  return *value.getDynamicObject();
}

std::vector<double> doublesOf(const juce::var& object, const char* key) {
  std::vector<double> out;
  if (auto* items = object.getProperty(key, juce::var()).getArray())
    for (const auto& item : *items) out.push_back(static_cast<double>(item));
  return out;
}

bool isNumber(const juce::var& value) { return value.isDouble() || value.isInt() || value.isInt64(); }

juce::var doubles(const std::vector<double>& values) {
  juce::Array<juce::var> items;
  for (double value : values) items.add(value);
  return juce::var(items);
}

std::uint32_t parseHex(const juce::String& text) {
  return static_cast<std::uint32_t>(text.trimCharactersAtStart("#").getHexValue32());
}

}  // namespace

double AppModel::SynthCatalog::Control::quantize(double value) const {
  const double clamped = std::min(maximum, std::max(minimum, value));
  return !choices.empty() || unit == "semitones" || unit == "rawCents" ? std::round(clamped) : clamped;
}

void AppModel::loadSynthCatalog() {
  // BronzeCatSynthCatalog.shared: 34 controles, 8 presets e 8 cores; senão o "Sine moog" sozinho.
  const auto json = juce::JSON::parse(juce::File(resources_ + "/CatSynth.json"));
  SynthCatalog catalog;
  catalog.bankRevision = static_cast<int>(json.getProperty("bankRevision", 1));
  if (auto* colors = json.getProperty("presetColors", juce::var()).getArray())
    for (const auto& color : *colors)
      catalog.colors.push_back({color.getProperty("name", "").toString().toStdString(), parseHex(color.getProperty("hex", "").toString())});
  if (auto* controls = json.getProperty("controls", juce::var()).getArray())
    for (const auto& item : *controls) {
      SynthCatalog::Control control;
      control.name = item.getProperty("name", "").toString().toStdString();
      control.minimum = static_cast<double>(item.getProperty("min", 0.0));
      control.maximum = static_cast<double>(item.getProperty("max", 1.0));
      control.scale = static_cast<double>(item.getProperty("scale", 1.0));
      control.unit = item.getProperty("unit", "").toString().toStdString();
      if (auto* choices = item.getProperty("choices", juce::var()).getArray())
        for (const auto& choice : *choices) control.choices.push_back(choice.toString().toStdString());
      catalog.controls.push_back(std::move(control));
    }
  if (auto* presets = json.getProperty("presets", juce::var()).getArray())
    for (const auto& item : *presets) {
      SynthCatalog::Preset preset;
      preset.name = item.getProperty("name", "").toString().toStdString();
      preset.color = static_cast<int>(item.getProperty("color", 0));
      preset.holdMs = static_cast<double>(item.getProperty("holdMs", 0.0));
      preset.values = doublesOf(item, "values");
      catalog.presets.push_back(std::move(preset));
    }
  if (auto* sections = json.getProperty("sections", juce::var()).getArray())
    for (const auto& item : *sections) {
      SynthCatalog::Section section;
      section.name = item.getProperty("name", "").toString().toStdString();
      section.tab = item.getProperty("tab", "").toString().toStdString();
      if (auto* indices = item.getProperty("indices", juce::var()).getArray())
        for (const auto& index : *indices) section.indices.push_back(static_cast<int>(index));
      catalog.sections.push_back(std::move(section));
    }
  const bool valid = catalog.controls.size() == kPatchSize && catalog.presets.size() == 8 && catalog.colors.size() == 8 &&
                     std::all_of(catalog.presets.begin(), catalog.presets.end(), [&](const SynthCatalog::Preset& p) {
                       return p.values.size() == kPatchSize && p.color >= 0 && p.color < 8 && p.holdMs >= 0 && p.holdMs <= 15000;
                     });
  if (valid) {
    synthCatalog_ = std::move(catalog);
    return;
  }
  SynthCatalog fallback;
  fallback.presets.push_back({"Sine moog", 3, 15000, {0, 1, -12, 0, 0, 1, 0, 0, 0, 1, 12, 0, 0, 18000, 0.22, 0, 0, 0.4,
                                                      0.008, 25, 0.72, 0.03, 0.011, 0.28, 0.4, 0.24, 0, 6.38, 0.05, 0, 0.035, 0, 1, 1}});
  fallback.colors.push_back({"Verde", 0x66d88c});
  synthCatalog_ = std::move(fallback);
}

AppModel::Synth AppModel::synthFrom(const juce::var& stored) const {
  // BronzeSynth(from:): sem patch salvo, o preset 1 do catálogo (com o Hold dele).
  Synth synth;
  const auto& factory = synthCatalog_.presets.front();
  const auto patch = doublesOf(stored, "catPatch");
  const auto hold = stored.getProperty("holdMs", juce::var());
  if (patch.size() == kPatchSize) {
    synth.patch = patch;
    synth.holdMs = isNumber(hold) ? static_cast<double>(hold) : 0;
  } else {
    synth.patch = factory.values;
    synth.holdMs = isNumber(hold) ? static_cast<double>(hold) : factory.holdMs;
  }
  if (auto* off = stored.getProperty("oscillatorsOff", juce::var()).getArray())
    for (int i = 0; i < 3 && i < off->size(); ++i) synth.oscillatorsOff[static_cast<std::size_t>(i)] = static_cast<bool>(off->getReference(i));
  synth.glideAuto = static_cast<bool>(stored.getProperty("glideAuto", false));
  return synth;
}

juce::var AppModel::synthVar(const Synth& synth) {
  auto* object = new juce::DynamicObject();
  object->setProperty("catPatch", doubles(synth.patch));
  object->setProperty("holdMs", synth.holdMs);
  if (std::any_of(synth.oscillatorsOff.begin(), synth.oscillatorsOff.end(), [](bool off) { return off; })) {
    juce::Array<juce::var> off;
    for (bool value : synth.oscillatorsOff) off.add(value);
    object->setProperty("oscillatorsOff", juce::var(off));
  }
  if (synth.glideAuto) object->setProperty("glideAuto", true);
  return juce::var(object);
}

juce::var AppModel::synthEnvelope(const Synth& synth) {
  // BronzeSynth.envelope: o Amp Env do patch (segundos) em ms, com o Sustain em dB.
  auto* envelope = new juce::DynamicObject();
  envelope->setProperty("attackMs", synth.patch[18] * 1000);
  envelope->setProperty("releaseMs", synth.patch[21] * 1000);
  envelope->setProperty("holdMs", synth.holdMs);
  envelope->setProperty("decayMs", synth.patch[19] * 1000);
  envelope->setProperty("sustainDb", std::max(-60.0, 20 * std::log10(std::max(synth.patch[20], 0.001))));
  return juce::var(envelope);
}

bool AppModel::validSynth(const Synth& synth) const {
  if (synth.patch.size() != kPatchSize || !std::isfinite(synth.holdMs) || synth.holdMs < 0 || synth.holdMs > 15000) return false;
  for (std::size_t i = 0; i < synth.patch.size(); ++i) {
    if (!std::isfinite(synth.patch[i])) return false;
    if (i < synthCatalog_.controls.size()) {
      const auto& control = synthCatalog_.controls[i];
      if (synth.patch[i] < control.minimum || synth.patch[i] > control.maximum) return false;
    }
  }
  return true;
}

AppModel::Synth AppModel::synth() const {
  auto* self = const_cast<AppModel*>(this);
  return synthFrom(self->moduleVar(kSynthModule).getProperty("synth", juce::var()));
}

juce::Array<juce::var>& AppModel::synthPresetsArray() {
  // workspace.synthPresets: sem a lista na sessão, os 16 de fábrica (8 do catálogo + 8 "Empty").
  auto& space = workspace();
  auto stored = space.getProperty("synthPresets");
  if (!stored.isArray() || stored.size() != kSynthPresetSlots) {
    juce::Array<juce::var> presets;
    for (int index = 0; index < kSynthPresetSlots; ++index) presets.add(factorySynthPreset(index));
    space.setProperty("synthPresets", juce::var(presets));
  }
  return *space.getProperty("synthPresets").getArray();
}

juce::var AppModel::factorySynthPreset(int index) const {
  // BronzeSynthPreset.factory(index) ?? BronzeSynthPreset(color: index % 8)
  auto* preset = new juce::DynamicObject();
  if (index >= 0 && index < static_cast<int>(synthCatalog_.presets.size())) {
    const auto& bank = synthCatalog_.presets[static_cast<std::size_t>(index)];
    Synth sound;
    sound.patch = bank.values;
    sound.holdMs = bank.holdMs;
    preset->setProperty("name", juce::String(bank.name));
    preset->setProperty("sound", synthVar(sound));
    preset->setProperty("envelope", synthEnvelope(sound));
    preset->setProperty("color", bank.color);
    return juce::var(preset);
  }
  auto* envelope = new juce::DynamicObject();
  envelope->setProperty("attackMs", 0.0);
  envelope->setProperty("releaseMs", 300.0);
  envelope->setProperty("holdMs", 15000.0);
  envelope->setProperty("decayMs", 25000.0);
  envelope->setProperty("sustainDb", 0.0);
  preset->setProperty("name", "Empty");
  preset->setProperty("envelope", juce::var(envelope));
  preset->setProperty("color", index % 8);
  return juce::var(preset);
}

juce::var AppModel::synthPreset(int index) const {
  const auto stored = session_.getProperty("workspace", juce::var()).getProperty("synthPresets", juce::var());
  if (stored.isArray() && stored.size() == kSynthPresetSlots && index >= 0 && index < kSynthPresetSlots) return stored[index];
  return factorySynthPreset(index);
}

bool AppModel::synthPresetHasSound(const juce::var& preset) {
  // BronzeSynthPreset(from:): só conta como som salvo o objeto com catPatch.
  return preset.getProperty("sound", juce::var()).hasProperty("catPatch");
}

int AppModel::activeSynthPreset() const {
  const auto value = session_.getProperty("workspace", juce::var()).getProperty("activeSynthPreset", juce::var());
  return isNumber(value) ? static_cast<int>(value) : 0;
}

std::string AppModel::synthPresetName(int index) const {
  // displayName(at:): sem som salvo e com o nome "Empty", o nome do preset de fábrica.
  const auto preset = synthPreset(index);
  const std::string name = preset.getProperty("name", "Empty").toString().toStdString();
  if (!synthPresetHasSound(preset) && name == "Empty" && index >= 0 && index < static_cast<int>(synthCatalog_.presets.size()))
    return synthCatalog_.presets[static_cast<std::size_t>(index)].name;
  return name;
}

int AppModel::synthPresetColor(int index) const { return static_cast<int>(synthPreset(index).getProperty("color", 0)); }

std::uint32_t AppModel::synthColor(int color) const {
  const auto& colors = synthCatalog_.colors;
  if (colors.empty()) return 0xab85ff;
  return colors[color >= 0 && color < static_cast<int>(colors.size()) ? static_cast<std::size_t>(color) : 0].second;
}

std::string AppModel::synthColorName(int color) const {
  const auto& colors = synthCatalog_.colors;
  if (colors.empty()) return {};
  return colors[color >= 0 && color < static_cast<int>(colors.size()) ? static_cast<std::size_t>(color) : 0].first;
}

void AppModel::storeActiveSynth(const Synth& sound) {
  // storeActiveSynth: cada ajuste fica no preset selecionado, sem botão de salvar.
  auto& presets = synthPresetsArray();
  const int index = activeSynthPreset();
  if (index < 0 || index >= presets.size()) return;
  auto& preset = objectOf(presets.getReference(index));
  preset.setProperty("sound", synthVar(sound));
  preset.setProperty("envelope", synthEnvelope(sound));
}

bool AppModel::setSynth(const Synth& next) {
  if (applying_ || !validSynth(next)) return false;
  auto* runtime = engine_.runtime();
  if (runtime == nullptr) return false;
  const auto value = synthVar(next);
  if (!moduleEngine::sendSynth(*runtime, value)) {
    controlError = "N\xC3\xA3o foi poss\xC3\xADvel ajustar o synth.";
    notify();
    return false;
  }
  auto& module = objectOf(moduleVar(kSynthModule));
  module.setProperty("synth", value);
  module.setProperty("envelope", synthEnvelope(next));
  storeActiveSynth(next);
  scheduleSave();
  notify();
  return true;
}

void AppModel::setSynthEnvelope(double attackMs, double holdMs, double decayMs, double sustainDb, double releaseMs) {
  // setEnvelopeValue(moduleIndex: 7): o envelope vai ao motor (que o põe no Amp Env do patch) e o
  // patch salvo acompanha.
  if (applying_) return;
  editModulePart(kSynthModule, Part::envelope, [&](juce::DynamicObject& e) {
    e.setProperty("attackMs", attackMs);
    e.setProperty("holdMs", holdMs);
    e.setProperty("decayMs", decayMs);
    e.setProperty("sustainDb", sustainDb);
    e.setProperty("releaseMs", releaseMs);
  });
  const auto stored = moduleVar(kSynthModule).getProperty("envelope", juce::var());
  auto next = synth();
  next.patch[18] = static_cast<double>(stored.getProperty("attackMs", attackMs)) / 1000;
  next.patch[19] = static_cast<double>(stored.getProperty("decayMs", decayMs)) / 1000;
  const double db = static_cast<double>(stored.getProperty("sustainDb", sustainDb));
  next.patch[20] = db <= -60 ? 0 : std::pow(10, db / 20);
  next.patch[21] = static_cast<double>(stored.getProperty("releaseMs", releaseMs)) / 1000;
  next.holdMs = static_cast<double>(stored.getProperty("holdMs", holdMs));
  objectOf(moduleVar(kSynthModule)).setProperty("synth", synthVar(next));
  storeActiveSynth(next);
  scheduleSave();
  notify();
}

void AppModel::recallSynthPreset(int index) {
  if (index < 0 || index >= kSynthPresetSlots || applying_) return;
  const auto stored = synthPreset(index);
  const auto preset = synthPresetHasSound(stored) ? stored : factorySynthPreset(index);
  if (!synthPresetHasSound(preset)) return;
  const auto next = synthFrom(preset.getProperty("sound", juce::var()));
  auto* runtime = engine_.runtime();
  if (runtime == nullptr || !validSynth(next)) return;
  const auto value = synthVar(next);
  if (!moduleEngine::sendSynth(*runtime, value)) {
    controlError = "N\xC3\xA3o foi poss\xC3\xADvel abrir o preset do Bronze Synth.";
    notify();
    return;
  }
  auto& module = objectOf(moduleVar(kSynthModule));
  module.setProperty("synth", value);
  module.setProperty("envelope", synthEnvelope(next));
  workspace().setProperty("activeSynthPreset", index);
  scheduleSave();
  notify();
}

void AppModel::resetSynthPreset(int index) {
  // O som, o nome e a cor do preset voltam aos de fábrica; o preset aberto toca o som de novo.
  if (!persistenceAvailable_ || applying_ || index < 0 || index >= static_cast<int>(synthCatalog_.presets.size())) return;
  const auto factory = factorySynthPreset(index);
  if (activeSynthPreset() == index && !setSynth(synthFrom(factory.getProperty("sound", juce::var())))) return;
  synthPresetsArray().getReference(index) = factory;
  saveNow();
  notify();
}

void AppModel::renameSynthPreset(int index, const std::string& name, int color) {
  if (!persistenceAvailable_ || applying_ || index < 0 || index >= kSynthPresetSlots) return;
  auto& presets = synthPresetsArray();
  juce::String clean = juce::String(name).trim().substring(0, 120);
  if (clean.isEmpty()) clean = juce::String(synthPresetName(index));
  auto& preset = objectOf(presets.getReference(index));
  preset.setProperty("name", clean);
  preset.setProperty("color", std::clamp(color, 0, 7));
  saveNow();
  notify();
}

}  // namespace bk
