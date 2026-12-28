// MIDI Learn do Bronze Keys desktop: os mapeamentos de CC, Program Change e nota (BronzeMIDISettings do Mac,
// em workspace.midi.controls e workspace.midi.notes) e o que cada controle mapeado faz quando chega do teclado.
// Portado do BronzeNativeAppModel.swift (beginMIDILearnDraft, receiveControl, applyMappedControl…).

#include "model/AppModel.h"
#include "ui/Param.h"

#include <algorithm>
#include <cmath>

namespace bk {

namespace {

double now() { return juce::Time::getMillisecondCounterHiRes() / 1000.0; }

const char* const kBankLetters[] = {"A", "B", "C", "D", "E", "F"};

std::vector<std::string> split(const std::string& text) {
  std::vector<std::string> parts;
  std::string current;
  for (char ch : text) {
    if (ch == ':') { parts.push_back(current); current.clear(); }
    else current += ch;
  }
  parts.push_back(current);
  return parts;
}

std::optional<int> number(const std::string& text) {
  if (text.empty()) return std::nullopt;
  char* end = nullptr;
  const long value = std::strtol(text.c_str(), &end, 10);
  if (end == nullptr || *end != '\0') return std::nullopt;
  return static_cast<int>(value);
}

bool startsWith(const std::string& text, const char* prefix) { return text.rfind(prefix, 0) == 0; }

/// Comandos que valem para todos os presets mesmo no Remap (BronzeMIDITarget.globalPrefixes).
bool isPresetScoped(const std::string& target) {
  static const std::set<std::string> global{"tempo", "tap", "click", "transport", "rec", "output", "padLow", "padHigh",
                                            "preset-slot", "bank", "bank-step", "note"};
  return !target.empty() && !global.count(split(target)[0]);
}

bool acceptsProgram(const std::string& target) { return startsWith(target, "preset-slot:") || startsWith(target, "bank:"); }

juce::var mappingVar(const AppModel::CCMapping& map) {
  auto* object = new juce::DynamicObject();
  object->setProperty("device", juce::String(map.device));
  object->setProperty("channel", map.channel);
  object->setProperty("controller", map.controller);
  object->setProperty("minimum", map.minimum);
  object->setProperty("maximum", map.maximum);
  object->setProperty("inverted", map.inverted);
  if (map.program) object->setProperty("program", true);
  if (map.bankMSB) object->setProperty("bankMSB", *map.bankMSB);
  if (map.bankLSB) object->setProperty("bankLSB", *map.bankLSB);
  if (map.note) object->setProperty("note", true);
  return juce::var(object);
}

std::optional<AppModel::CCMapping> mappingFrom(const juce::var& value) {
  if (!value.isObject()) return std::nullopt;
  AppModel::CCMapping map;
  map.device = value.getProperty("device", "").toString().toStdString();
  map.channel = static_cast<int>(value.getProperty("channel", 0));
  map.controller = static_cast<int>(value.getProperty("controller", 0));
  map.minimum = static_cast<double>(value.getProperty("minimum", 0.0));
  map.maximum = static_cast<double>(value.getProperty("maximum", 1.0));
  map.inverted = static_cast<bool>(value.getProperty("inverted", false));
  map.program = static_cast<bool>(value.getProperty("program", false));
  map.note = static_cast<bool>(value.getProperty("note", false));
  if (value.hasProperty("bankMSB")) map.bankMSB = static_cast<int>(value.getProperty("bankMSB", 0));
  if (value.hasProperty("bankLSB")) map.bankLSB = static_cast<int>(value.getProperty("bankLSB", 0));
  return map;
}

bool matchesControl(const AppModel::CCMapping& map, const std::string& device, int channel, int cc) {
  return !map.program && !map.note && map.controller == cc && (map.channel == 0 || map.channel == channel) &&
         (map.device.empty() || map.device == device);
}

bool matchesProgram(const AppModel::CCMapping& map, const std::string& device, int channel, int program, std::pair<int, int> bank) {
  return map.program && map.controller == program && (map.channel == 0 || map.channel == channel) &&
         (map.device.empty() || map.device == device) &&
         (!map.bankMSB || (*map.bankMSB == bank.first && map.bankLSB.value_or(0) == std::max(0, bank.second)));
}

bool matchesNote(const AppModel::CCMapping& map, const std::string& device, int channel, int note) {
  return map.note && map.controller == note && (map.channel == 0 || map.channel == channel) && (map.device.empty() || map.device == device);
}

std::string format(const char* pattern, double value) {
  char buffer[48];
  std::snprintf(buffer, sizeof buffer, pattern, value);
  return buffer;
}

std::string decibels(double db) { return db <= -90 ? "\xE2\x88\x92\xE2\x88\x9E dB" : format("%.1f dB", db); }
std::string hertz(double hz) { return hz >= 1000 ? format("%.1f kHz", hz / 1000) : format("%.0f Hz", hz); }
std::string timeText(double ms) { return ms >= 1000 ? format("%.1f s", ms / 1000) : format("%.0f ms", ms); }
std::string percent(double value) { return format("%.0f%%", value * 100); }

double numberOf(const juce::var& object, const char* key, double fallback) {
  const auto value = object.getProperty(key, juce::var());
  return value.isDouble() || value.isInt() || value.isInt64() ? static_cast<double>(value) : fallback;
}

std::vector<double> numbersOf(const juce::var& object, const char* key) {
  std::vector<double> list;
  if (auto* items = object.getProperty(key, juce::var()).getArray())
    for (const auto& item : *items) list.push_back(static_cast<double>(item));
  return list;
}

juce::var arrayOfNumbers(const std::vector<double>& values) {
  juce::Array<juce::var> list;
  for (double value : values) list.add(value);
  return juce::var(list);
}

/// "Chorus" -> 1 (BronzeProcessorKind.rawValue).
int processorIndex(const std::string& name) {
  for (int i = 0; i < 6; ++i)
    if (name == kProcessorNames[i]) return i;
  return -1;
}

/// "Gate" -> o parâmetro do Pulse (BronzePulseParameter.rawValue).
const PulseParameter* pulseParameter(const std::string& name) {
  for (const auto& parameter : kPulseParameters)
    if (name == parameter.definition.name) return &parameter;
  return nullptr;
}

/// Control.definition(default:) do Bronze Synth: a faixa já na escala da tela (s -> ms), como no knob.
ParamDef synthDefinition(const AppModel::SynthCatalog::Control& control, double initial) {
  using U = ParamDef::Unit;
  U unit = U::percent;
  if (control.unit == "frequency") unit = U::frequency;
  else if (control.unit == "hertz") unit = U::hertz;
  else if (control.unit == "milliseconds") unit = U::milliseconds;
  else if (control.unit == "rawCents") unit = U::rawCents;
  else if (control.unit == "amplitude") unit = U::amplitude;
  else if (control.unit == "semitones" || control.unit == "bend") unit = U::semitones;
  return ParamDef(control.name, control.minimum * control.scale, control.maximum * control.scale, initial * control.scale, unit);
}

// BronzeEQBand: as cinco faixas padrão e as contas de 0..1.
struct EqBand { int type; double frequency, gain = 0, quality = 0.7071; int cutStages = 1; };

std::vector<EqBand> eqBandsOf(const juce::var& equalizer) {
  std::vector<EqBand> bands{{1, 80}, {2, 250}, {2, 1000}, {2, 4000}, {3, 12000}};
  if (auto* items = equalizer.getProperty("bands", juce::var()).getArray()) {
    for (int i = 0; i < 5 && i < items->size(); ++i) {
      const auto& item = items->getReference(i);
      auto& band = bands[static_cast<std::size_t>(i)];
      band.type = std::clamp(static_cast<int>(numberOf(item, "type", band.type)), 0, 4);
      band.frequency = numberOf(item, "frequency", band.frequency);
      band.gain = numberOf(item, "gain", band.gain);
      band.quality = numberOf(item, "quality", band.quality);
      band.cutStages = std::clamp(static_cast<int>(numberOf(item, "cutStages", band.cutStages)), 1, 8);
    }
  }
  return bands;
}

juce::var eqBandsVar(const std::vector<EqBand>& bands) {
  juce::Array<juce::var> list;
  for (const auto& band : bands) {
    auto* object = new juce::DynamicObject();
    object->setProperty("type", band.type);
    object->setProperty("frequency", band.frequency);
    object->setProperty("gain", band.gain);
    object->setProperty("quality", band.quality);
    object->setProperty("cutStages", band.cutStages);
    list.add(juce::var(object));
  }
  return juce::var(list);
}

}  // namespace

// MARK: mapeamento

std::string AppModel::CCMapping::label() const {
  if (note) {
    static const char* const names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return std::string("Nota ") + names[(controller % 12 + 12) % 12] + std::to_string(controller / 12 - 2);
  }
  if (!program) return "CC " + std::to_string(controller);
  if (!bankMSB) return "PC " + std::to_string(controller + 1);
  return "PC " + std::to_string(controller + 1) + " \xC2\xB7 Banco " + std::to_string(*bankMSB) + "/" + std::to_string(bankLSB.value_or(0));
}

double AppModel::CCMapping::normalized(int value) const {
  const double n = std::clamp(value, 0, 127) / 127.0;
  return minimum + (inverted ? 1 - n : n) * (maximum - minimum);
}

juce::DynamicObject& AppModel::midiObject() {
  auto& space = workspace();
  if (!space.getProperty("midi").isObject()) {
    auto* midi = new juce::DynamicObject();
    midi->setProperty("compatibility", false);
    midi->setProperty("controls", juce::var(new juce::DynamicObject()));
    midi->setProperty("notes", juce::Array<juce::var>());
    space.setProperty("midi", juce::var(midi));
  }
  auto& midi = *space.getProperty("midi").getDynamicObject();
  if (!midi.getProperty("controls").isObject()) midi.setProperty("controls", juce::var(new juce::DynamicObject()));
  if (!midi.getProperty("notes").isArray()) midi.setProperty("notes", juce::Array<juce::var>());
  return midi;
}

std::optional<int> AppModel::scopedFaderSlot(const std::string& target) const {
  if (!isPresetScoped(target) || !activePreset_) return std::nullopt;
  if (bankFaderMode(*activePreset_ / layout::slotsPerBank) != 2) return std::nullopt;
  return activePreset_;
}

std::optional<AppModel::CCMapping> AppModel::controlMapping(const std::string& target) const {
  if (const auto slot = scopedFaderSlot(target)) {
    const auto presets = session_.getProperty("presets", juce::var());
    return mappingFrom(presets[*slot].getProperty("faderMappings", juce::var()).getProperty(juce::Identifier(target), juce::var()));
  }
  return mappingFrom(session_.getProperty("workspace", juce::var()).getProperty("midi", juce::var()).getProperty("controls", juce::var())
                         .getProperty(juce::Identifier(target), juce::var()));
}

std::optional<int> AppModel::noteMapping(const std::string& target) const {
  const auto parts = split(target);
  if (parts.size() != 4 || parts[0] != "note") return std::nullopt;
  const auto kind = number(parts[1]), bank = number(parts[2]), item = number(parts[3]);
  if (!kind || !bank || !item) return std::nullopt;
  if (const auto* notes = session_.getProperty("workspace", juce::var()).getProperty("midi", juce::var()).getProperty("notes", juce::var()).getArray())
    for (const auto& mapping : *notes)
      if (static_cast<int>(mapping.getProperty("kind", 0)) == *kind && static_cast<int>(mapping.getProperty("bank", -1)) == *bank &&
          static_cast<int>(mapping.getProperty("item", -1)) == *item)
        return static_cast<int>(mapping.getProperty("note", 0));
  return std::nullopt;
}

void AppModel::writeControlMapping(const std::optional<CCMapping>& mapping, const std::string& target) {
  const juce::Identifier key(target);
  if (const auto slot = scopedFaderSlot(target)) {
    auto& preset = presetsArray().getReference(*slot);
    if (auto* object = preset.getDynamicObject()) {
      auto mappings = object->getProperty("faderMappings");
      if (!mappings.isObject()) mappings = juce::var(new juce::DynamicObject());
      if (mapping) mappings.getDynamicObject()->setProperty(key, mappingVar(*mapping));
      else mappings.getDynamicObject()->removeProperty(key);
      if (mappings.getDynamicObject()->getProperties().isEmpty()) object->removeProperty("faderMappings");
      else object->setProperty("faderMappings", mappings);
    }
  } else {
    auto& controls = *midiObject().getProperty("controls").getDynamicObject();
    if (mapping) controls.setProperty(key, mappingVar(*mapping));
    else controls.removeProperty(key);
  }
  scheduleSave();
}

std::vector<std::pair<std::string, AppModel::CCMapping>> AppModel::activeMappings() const {
  // Os de todos os presets e, no Remap, os do preset ativo no lugar dos que ele guarda.
  std::vector<std::pair<std::string, CCMapping>> result;
  const bool remap = activePreset_ && bankFaderMode(*activePreset_ / layout::slotsPerBank) == 2;
  const auto controls = session_.getProperty("workspace", juce::var()).getProperty("midi", juce::var()).getProperty("controls", juce::var());
  if (const auto* object = controls.getDynamicObject())
    for (const auto& entry : object->getProperties()) {
      const std::string target = entry.name.toString().toStdString();
      if (remap && isPresetScoped(target)) continue;
      if (const auto map = mappingFrom(entry.value)) result.emplace_back(target, *map);
    }
  if (remap) {
    const auto mappings = session_.getProperty("presets", juce::var())[*activePreset_].getProperty("faderMappings", juce::var());
    if (const auto* object = mappings.getDynamicObject())
      for (const auto& entry : object->getProperties())
        if (const auto map = mappingFrom(entry.value)) result.emplace_back(entry.name.toString().toStdString(), *map);
  }
  return result;
}

// MARK: alvos (BronzeMIDITarget.all)

std::string AppModel::midiTargetName(const std::string& target) const {
  const auto parts = split(target);
  const std::string& kind = parts[0];
  const auto index = parts.size() > 1 ? number(parts[1]) : std::nullopt;
  if (target == "tempo:-") return "BPM \xE2\x88\x92" "0,5";
  if (target == "tempo:+") return "BPM +0,5";
  if (target == "tap") return "Tap Tempo";
  if (target == "click") return "Metr\xC3\xB4nomo ON/OFF";
  if (target == "transport") return "Play / Stop";
  if (target == "rec") return "REC";
  if (target == "padLow") return "Pads \xC2\xB7 Low";
  if (target == "padHigh") return "Pads \xC2\xB7 High";
  if (target == "rotary") return "B3 \xC2\xB7 Slow/Fast";
  if (target == "cabinet") return "B3 \xC2\xB7 Gabinet";
  if (target == "bank-step:-1") return "Banco anterior";
  if (target == "bank-step:1") return "Pr\xC3\xB3ximo banco";
  if (!index) return {};
  if (kind == "output" && parts.size() == 2 && *index >= 0 && *index < 5) {
    static const char* const buses[] = {"Playlist", "Pads", "Effects", "Metr\xC3\xB4nomo", "M\xC3\xB3" "dulos"};
    return std::string("Volume \xC2\xB7 ") + buses[*index];
  }
  if (kind == "preset-slot" && *index >= 0 && *index < 16) return "Preset " + std::to_string(*index + 1) + " \xC2\xB7 Banco selecionado";
  if (kind == "bank" && *index >= 0 && *index < 6) return std::string("Banco ") + kBankLetters[*index];
  if (kind == "drawbar" && *index >= 0 && *index < 9) return "B3 \xC2\xB7 Drawbar " + std::to_string(*index + 1);
  if (kind == "rotaryParam" && parts.size() == 3) return "Rotary \xC2\xB7 " + parts[2];
  if (kind == "catsynth" && parts.size() == 2) {
    for (const auto& section : synthCatalog_.sections)
      for (int control : section.indices)
        if (control == *index && control >= 0 && control < static_cast<int>(synthCatalog_.controls.size()))
          return section.name + " \xC2\xB7 " + synthCatalog_.controls[static_cast<std::size_t>(control)].name;
    return {};
  }
  if (*index < 0 || *index >= layout::moduleCount) return {};
  const std::string prefix = "M\xC3\xB3" "dulo " + std::to_string(*index + 1) + " \xC2\xB7 ";
  if (parts.size() == 2) {
    if (kind == "fader") return prefix + "Volume";
    if (kind == "on") return prefix + "ON/OFF";
    if (kind == "solo") return prefix + "Solo";
    static const std::set<std::string> toggles{"eqOn", "reverbOn", "delayOn", "chorusOn", "wahOn", "phaserOn", "ampOn", "pulseOn",
                                               "compressorOn", "vibesOn", "arpOn"};
    if (toggles.count(kind)) return prefix + kind;
  }
  if (kind == "performance" && parts.size() == 3) {
    if (parts[2] == "velocity") return prefix + "Limite Velocity";
    if (parts[2] == "modRate") return prefix + "Mod \xC2\xB7 Rate";
    if (parts[2] == "modDepth") return prefix + "Mod \xC2\xB7 Intensity";
    if (parts[2] == "glide") return prefix + "Glide";
  }
  if (kind == "arp" && parts.size() == 3) return prefix + "Arpeggiator \xC2\xB7 " + parts[2];
  if (kind == "pulse" && parts.size() == 3) return prefix + "Pulse \xC2\xB7 " + parts[2];
  if (kind == "env" && parts.size() == 3) {
    static const char* const names[] = {"Attack", "Release", "Hold", "Decay", "Sustain"};
    const auto p = number(parts[2]);
    if (p && *p >= 0 && *p < 5) return prefix + names[*p];
  }
  if (kind == "eq" && parts.size() == 4) {
    static const char* const names[] = {"Freq", "Gain", "Q"};
    const auto band = number(parts[2]), p = number(parts[3]);
    if (band && p && *p >= 0 && *p < 3) return prefix + "EQ " + std::to_string(*band + 1) + " \xC2\xB7 " + names[*p];
  }
  if (kind == "reverb" && parts.size() == 3) {
    static const char* const names[] = {"Mix", "Time", "Low Cut", "Mod (Shimmer)"};
    const auto p = number(parts[2]);
    if (p && *p >= 0 && *p < 4) return prefix + "Reverb \xC2\xB7 " + names[*p];
  }
  if (kind == "delay" && parts.size() == 3) {
    static const char* const names[] = {"Tempo", "Feedback", "Mix"};
    const auto p = number(parts[2]);
    if (p && *p >= 0 && *p < 3) return prefix + "Delay \xC2\xB7 " + names[*p];
  }
  if (kind == "fx" && parts.size() == 4) {
    const int processor = processorIndex(parts[2]);
    const auto p = number(parts[3]);
    if (processor >= 0 && p) {
      const auto all = processorParameters(processor);
      if (*p >= 0 && *p < static_cast<int>(all.size())) return prefix + parts[2] + " \xC2\xB7 " + all[static_cast<std::size_t>(*p)].name;
    }
  }
  if (kind == "vocoder" && parts.size() == 3 && layout::isSampleModule(*index)) {
    const auto p = number(parts[2]);
    if (p && *p >= 0 && *p < Vocoder::parameterCount) return prefix + "Vocoder \xC2\xB7 " + Vocoder::definition(*p).name;
  }
  if (kind == "tone" && parts.size() == 3) {
    const auto p = number(parts[2]);
    if (p && *p >= 0 && *p < 7) return prefix + "Filter \xC2\xB7 " + toneParameter(*p).name;
  }
  return {};
}

bool AppModel::midiTargetContinuous(const std::string& target) {
  static const std::set<std::string> continuous{"padLow", "padHigh", "output", "fader", "performance", "arp", "pulse", "env", "eq",
                                                "reverb", "delay", "fx", "tone", "drawbar", "rotaryParam", "catsynth", "vocoder"};
  return continuous.count(split(target)[0]) > 0;
}

// MARK: Learn

void AppModel::beginMidiLearn(const std::string& target) {
  cancelMidiLearn();
  const int mode = compatibilityMode();
  // Modo 1 (CC 91) tem os presets fixos; no Modo PC Sy e no Modo Learn Note eles são aprendidos aqui.
  if (mode == 1 && startsWith(target, "preset-slot:")) {
    learnMessage_ = "Desative o modo compatibilidade.";
    return;
  }
  learningTarget_ = target;
  learnDraft_ = true;
  learnMessage_ = startsWith(target, "note:") ? "Toque a nota no canal MIDI 10."
      : mode == 2 && startsWith(target, "preset-slot:") ? "Aperte no teclado o bot\xC3\xA3o que vai abrir este preset (banco + Program Change)."
      : mode == 3 && startsWith(target, "preset-slot:")
          ? "Toque a nota (pad) ou mova o controle CC que vai abrir este preset. Nota em qualquer canal menos o 10."
      : acceptsProgram(target) ? "Mova o controle CC ou envie um Program Change." : "Mova o controle CC no teclado.";
  learnCandidate_ = controlMapping(target);
  learnNoteCandidate_ = noteMapping(target);
  syncBlockedNotes();
  notify();
}

void AppModel::cancelMidiLearn() {
  const bool wasLearning = learningTarget_.has_value();
  learningTarget_.reset();
  learnDraft_ = false;
  learnCandidate_.reset();
  learnNoteCandidate_.reset();
  if (wasLearning) syncBlockedNotes();
}

void AppModel::commitMidiLearn(const std::string& target, double minimum, double maximum, bool inverted) {
  if (!learnDraft_ || learningTarget_ != target) return;
  if (startsWith(target, "note:")) {
    if (!learnNoteCandidate_) return;
    const auto parts = split(target);
    const auto kind = parts.size() == 4 ? number(parts[1]) : std::nullopt;
    const auto bank = parts.size() == 4 ? number(parts[2]) : std::nullopt;
    const auto item = parts.size() == 4 ? number(parts[3]) : std::nullopt;
    if (!kind || !bank || !item) return;
    const int note = *learnNoteCandidate_;
    auto& notes = *midiObject().getProperty("notes").getArray();
    for (int i = notes.size() - 1; i >= 0; --i) {
      const auto& mapping = notes.getReference(i);
      if (static_cast<int>(mapping.getProperty("note", -1)) == note ||
          (static_cast<int>(mapping.getProperty("kind", 0)) == *kind && static_cast<int>(mapping.getProperty("bank", -1)) == *bank &&
           static_cast<int>(mapping.getProperty("item", -1)) == *item))
        notes.remove(i);
    }
    if (notes.size() >= 128) return;
    auto* mapping = new juce::DynamicObject();
    mapping->setProperty("note", note);
    mapping->setProperty("kind", *kind);
    mapping->setProperty("bank", *bank);
    mapping->setProperty("item", *item);
    notes.add(juce::var(mapping));
    cancelMidiLearn();
    applyPerformanceMappings();
    scheduleSave();
    notify();
    return;
  }
  if (!learnCandidate_) return;
  auto map = *learnCandidate_;
  map.minimum = std::clamp(std::isfinite(minimum) ? minimum : 0.0, 0.0, 1.0);
  map.maximum = std::clamp(std::isfinite(maximum) ? maximum : 1.0, map.minimum, 1.0);
  map.inverted = inverted;
  writeControlMapping(map, target);
  cancelMidiLearn();
  notify();
}

void AppModel::clearMidiMapping(const std::string& target) {
  if (compatibilityMode() == 1 && startsWith(target, "preset-slot:")) {
    learnMessage_ = "Desative o modo compatibilidade.";
    return;
  }
  if (startsWith(target, "note:")) {
    const auto parts = split(target);
    if (parts.size() == 4) {
      const auto kind = number(parts[1]), bank = number(parts[2]), item = number(parts[3]);
      auto& notes = *midiObject().getProperty("notes").getArray();
      for (int i = notes.size() - 1; i >= 0; --i) {
        const auto& mapping = notes.getReference(i);
        if (kind && bank && item && static_cast<int>(mapping.getProperty("kind", 0)) == *kind &&
            static_cast<int>(mapping.getProperty("bank", -1)) == *bank && static_cast<int>(mapping.getProperty("item", -1)) == *item)
          notes.remove(i);
      }
    }
    learningTarget_.reset();
    learnDraft_ = false;
    applyPerformanceMappings();
    syncBlockedNotes();
    scheduleSave();
    notify();
    return;
  }
  writeControlMapping(std::nullopt, target);
  learningTarget_.reset();
  learnDraft_ = false;
  syncBlockedNotes();
  notify();
}

void AppModel::syncBlockedNotes() {
  // Modo Learn Note: a nota aprendida para um preset só troca o preset (o motor não toca ela).
  std::set<std::string> keys;
  const bool noteMode = compatibilityMode() == 3;
  if (noteMode)
    for (const auto& [target, map] : activeMappings())
      if (startsWith(target, "preset-slot:") && map.note)
        keys.insert(map.device + "|" + std::to_string(map.channel) + "|" + std::to_string(map.controller));
  engine_.setBlockedNotes(std::move(keys), noteMode && learningTarget_ && startsWith(*learningTarget_, "preset-slot:"));
}

// MARK: o que chega do teclado

void AppModel::receiveLearnNote(int channel, int note, int velocity) {
  if (!learningTarget_ || !startsWith(*learningTarget_, "note:") || velocity <= 0) return;
  if (channel != 10) {
    learnMessage_ = "Use o canal MIDI 10 para Pads e FX.";
    notify();
    return;
  }
  learnNoteCandidate_ = note;
  learnMessage_ = "Nota " + std::to_string(note) + " recebida \xC2\xB7 CH 10";
  notify();
}

void AppModel::receiveControl(int slot, const std::string& device, int channel, int cc, int value) {
  const std::string bankKey = device + ":" + std::to_string(channel);
  if (cc == 0 || cc == 32) {
    auto& bank = mx61Banks_.try_emplace(bankKey, -1, -1).first->second;
    (cc == 0 ? bank.first : bank.second) = value;
  }
  const int mode = compatibilityMode();
  if (mode == 1 && cc == 91) {
    // Modo 1 · CC 91: o valor 1–16 abre o preset do banco atual.
    if (value >= 1 && value <= 16) {
      const int index = presetBank_ * layout::slotsPerBank + value - 1;
      if (!applying_ && activePreset_ != index) recallPreset(index);
    }
    return;
  }
  if (applying_ || engine_.runtime() == nullptr) return;
  // Modo PC Sy: o preset aprende só o código das Performances (banco + Program Change), não CC.
  if (mode == 2 && learningTarget_ && startsWith(*learningTarget_, "preset-slot:")) return;
  const bool wheelControlsRotary = cc == 1 && receiveOrganModulation(value, slot);
  if (learningTarget_ && !startsWith(*learningTarget_, "note:") && !midiTargetName(*learningTarget_).empty()) {
    CCMapping map;
    map.device = device;
    map.channel = channel;
    map.controller = cc;
    learnCandidate_ = map;
    learnMessage_ = "CC " + std::to_string(cc) + " recebido \xC2\xB7 Canal " + std::to_string(channel);
    notify();
    return;
  }
  const std::string key = bankKey + ":" + std::to_string(cc);
  const double t = now();
  const auto previous = ccPrevious_.find(key);
  const bool pressed = value >= 64 && (previous == ccPrevious_.end() || previous->second.first < 64 || t - previous->second.second >= 0.16);
  ccPrevious_[key] = {value, t};
  for (const auto& [target, map] : activeMappings()) {
    if (wheelControlsRotary && target == "rotary") continue;
    if (!matchesControl(map, device, channel, cc)) continue;
    if (!midiTargetContinuous(target) && !pressed) continue;
    if ((mode == 1 || mode == 2) && startsWith(target, "preset-slot:")) continue;
    applyMappedControl(target, map.normalized(value));
  }
}

void AppModel::receiveProgram(const std::string& device, int channel, int program) {
  const auto found = mx61Banks_.find(device + ":" + std::to_string(channel));
  const std::pair<int, int> bank = found != mx61Banks_.end() ? found->second : std::pair<int, int>{-1, -1};
  const int mode = compatibilityMode();
  if (learningTarget_ && acceptsProgram(*learningTarget_) && !(mode == 3 && startsWith(*learningTarget_, "preset-slot:")) &&
      !midiTargetName(*learningTarget_).empty()) {
    CCMapping map;
    map.device = device;
    map.channel = channel;
    map.controller = program;
    map.program = true;
    // Modo PC Sy: o preset guarda também o banco, igual ao código das Performances.
    if (mode == 2 && startsWith(*learningTarget_, "preset-slot:") && bank.first >= 0) {
      map.bankMSB = bank.first;
      map.bankLSB = std::max(0, bank.second);
    }
    learnCandidate_ = map;
    learnMessage_ = map.label() + " recebido \xC2\xB7 Canal " + std::to_string(channel);
    notify();
    return;
  }
  if (applying_ || engine_.runtime() == nullptr) return;
  for (const auto& [target, map] : activeMappings()) {
    if (!acceptsProgram(target) || !matchesProgram(map, device, channel, program, bank)) continue;
    if ((mode == 1 || mode == 3) && startsWith(target, "preset-slot:")) continue;
    applyMappedControl(target, 1);
  }
}

void AppModel::receivePresetNote(const std::string& device, int channel, int note, int velocity) {
  if (compatibilityMode() != 3 || channel == 10 || velocity <= 0) return;
  if (learningTarget_ && startsWith(*learningTarget_, "preset-slot:") && !midiTargetName(*learningTarget_).empty()) {
    CCMapping map;
    map.device = device;
    map.channel = channel;
    map.controller = note;
    map.note = true;
    learnCandidate_ = map;
    learnMessage_ = map.label() + " recebida \xC2\xB7 Canal " + std::to_string(channel);
    notify();
    return;
  }
  if (applying_ || engine_.runtime() == nullptr) return;
  for (const auto& [target, map] : activeMappings())
    if (startsWith(target, "preset-slot:") && matchesNote(map, device, channel, note)) applyMappedControl(target, 1);
}

void AppModel::applyMappedControl(const std::string& target, double n) {
  const auto parts = split(target);
  const std::string& kind = parts[0];
  const int module = parts.size() > 1 ? number(parts[1]).value_or(0) : 0;
  if (kind == "tempo") setTempo(tempo_ + (parts.size() > 1 && parts[1] == "+" ? 0.5 : -0.5));
  else if (kind == "tap") tapTempo();
  else if (kind == "click") toggleMetronome();
  else if (kind == "transport") toggleLoopPlayback();
  else if (kind == "rec") toggleRecordingFromMIDI();
  else if (kind == "output") setMixerLevel(module, n);
  else if (kind == "fader") setModuleFader(module, n * ModuleGain::maximumValue);
  else if (kind == "on") toggleModuleEnabled(module);
  else if (kind == "solo") toggleModuleSolo(module);
  else if (kind == "preset-slot") recallPreset(presetBank_ * layout::slotsPerBank + module);
  else if (kind == "bank-step") stepPresetBank(module);
  else if (kind == "bank") selectPresetBank(module);
  else if (kind == "padLow") setPadFilter(true, n);
  else if (kind == "padHigh") setPadFilter(false, n);
  else if (kind == "drawbar") setOrganDrawbar(false, module, static_cast<int>(std::round(n * 8)));
  else if (kind == "rotary") toggleOrganRotarySpeed();
  else if (kind == "cabinet") toggleOrganCabinet();
  else if (kind == "rotaryParam" && parts.size() > 2) {
    auto next = organRotary();
    if (parts[2] == "Slow") next.slowHz = 0.2 + n * 1.8;
    else if (parts[2] == "Fast") next.fastHz = 2 + n * 8;
    else if (parts[2] == "Acceleration") next.rampSeconds = 0.1 + n * 9.9;
    else next.depth = n;
    setOrganRotary(next);
  } else if (kind == "performance" && parts.size() > 2 && module >= 0 && module < layout::moduleCount) {
    const std::string key = parts[2];
    editPerformance(module, [&](juce::DynamicObject& p) {
      if (key == "velocity") {
        const int top = std::clamp(static_cast<int>(std::round(n * 127)), 0, 127);
        const auto aboveValue = p.getProperty("velocityIgnoreAbove"), belowValue = p.getProperty("velocityIgnoreBelow");
        const int above = aboveValue.isVoid() ? 127 : static_cast<int>(aboveValue);
        const int below = belowValue.isVoid() ? 0 : static_cast<int>(belowValue);
        const int floor = std::min(above, std::max(0, below));
        const int bottom = std::min(top, floor);
        p.setProperty("velocityIgnoreAbove", top);
        if (bottom == 0) p.removeProperty("velocityIgnoreBelow");
        else p.setProperty("velocityIgnoreBelow", bottom);
      } else if (key == "modRate") p.setProperty("modulationRate", 0.1 + n * 19.9);
      else if (key == "modDepth") p.setProperty("modulationIntensity", n);
      else p.setProperty("glideMs", n * 5000);
    });
  } else if (kind == "catsynth") {
    // Controle do Bronze Synth: a mesma faixa do knob (Control.definition) e o mesmo arredondamento.
    if (module < 0 || module >= static_cast<int>(synthCatalog_.controls.size())) return;
    const auto& control = synthCatalog_.controls[static_cast<std::size_t>(module)];
    const auto& factory = synthCatalog_.presets.empty() ? std::vector<double>{} : synthCatalog_.presets.front().values;
    const double initial = static_cast<std::size_t>(module) < factory.size() ? factory[static_cast<std::size_t>(module)] : 0;
    auto next = synth();
    if (static_cast<std::size_t>(module) >= next.patch.size()) return;
    next.patch[static_cast<std::size_t>(module)] = control.quantize(synthDefinition(control, initial).value(n) / control.scale);
    setSynth(next);
  } else if (kind == "vocoder" && parts.size() > 2) {
    const int parameter = number(parts[2]).value_or(-1);
    if (parameter < 0 || parameter >= Vocoder::parameterCount) return;
    editVocoder(module, [&](Vocoder& next) { next.set(parameter, Vocoder::definition(parameter).value(n)); });
  } else if (parts.size() > 2 && module >= 0 && module < layout::moduleCount &&
             (kind == "arp" || kind == "pulse" || kind == "env" || kind == "eq" || kind == "reverb" || kind == "delay" || kind == "tone" ||
              kind == "fx")) {
    const std::string key = parts[2];
    const int parameter = number(key).value_or(-1);
    if (kind == "arp") {
      editModulePart(module, Part::arpeggiator, [&](juce::DynamicObject& a) {
        if (key == "rate") a.setProperty("rateMs", 20 + n * 1980);
        else if (key == "gate") a.setProperty("gate", 0.1 + n * 0.9);
        else if (key == "swing") a.setProperty("swing", n * 0.75);
        else a.setProperty("autoFaderDepthDb", n * 40);
      });
    } else if (kind == "pulse") {
      const auto* pulse = pulseParameter(key);
      if (key != "rate" && pulse == nullptr) return;
      editModulePart(module, Part::pulse, [&](juce::DynamicObject& p) {
        if (key == "rate") p.setProperty("rateMs", 20 + n * 1980);
        else p.setProperty(pulse->key, pulse->definition.value(n));
      });
    } else if (kind == "env") {
      // EnvelopeParameter: Attack, Release, Hold, Decay, Sustain.
      static const char* const keys[] = {"attackMs", "releaseMs", "holdMs", "decayMs", "sustainDb"};
      if (parameter < 0 || parameter > 4) return;
      const double value = parameter == 0 || parameter == 2 ? n * 15000 : parameter == 4 ? -60 + n * 60 : n * 25000;
      editModulePart(module, Part::envelope, [&](juce::DynamicObject& e) { e.setProperty(keys[parameter], value); });
    } else if (kind == "eq") {
      const int which = parts.size() > 3 ? number(parts[3]).value_or(-1) : -1;
      if (parameter < 0 || parameter > 4 || which < 0 || which > 2) return;
      editModulePart(module, Part::equalizer, [&](juce::DynamicObject& q) {
        auto bands = eqBandsOf(juce::var(&q));
        auto& band = bands[static_cast<std::size_t>(parameter)];
        if (which == 0) band.frequency = 20 * std::pow(1000.0, n);
        else if (which == 1) band.gain = -24 + n * 48;
        else band.quality = 0.1 * std::pow(120.0, n);
        q.setProperty("bands", eqBandsVar(bands));
      });
    } else if (kind == "reverb") {
      if (parameter < 0 || parameter > 3) return;
      editModulePart(module, Part::reverb, [&](juce::DynamicObject& r) {
        const juce::var self(&r);
        const int impulse = std::clamp(static_cast<int>(numberOf(self, "impulse", 0)), 0, 4);
        if (parameter == 0 || parameter == 1) {
          const char* listKey = parameter == 0 ? "mixes" : "decays";
          auto values = numbersOf(self, listKey);
          if (values.size() != 5) values.assign(5, parameter == 0 ? 0.2 : 1.0);
          values[static_cast<std::size_t>(impulse)] = parameter == 0 ? n : std::clamp(0.1 + n * 0.9, 0.1, 1.0);
          r.setProperty(listKey, arrayOfNumbers(values));
        } else if (parameter == 2) {
          const double hz = std::clamp(kReverbLowCut.value(n), 20.0, 1000.0);
          if (hz <= 20.5) r.removeProperty("lowCutHz"); else r.setProperty("lowCutHz", hz);
        } else {
          if (n <= 0) r.removeProperty("modulation"); else r.setProperty("modulation", std::min(1.0, n));
        }
      });
    } else if (kind == "delay") {
      if (parameter < 0 || parameter > 2) return;
      editModulePart(module, Part::delay, [&](juce::DynamicObject& d) {
        if (parameter == 0) { if (!static_cast<bool>(d.getProperty("sync"))) d.setProperty("milliseconds", std::pow(2000.0, n)); }
        else if (parameter == 1) d.setProperty("feedback", n * 0.95);
        else d.setProperty("mix", n);
      });
    } else if (kind == "tone") {
      if (parameter < 0 || parameter > 6) return;
      editModulePart(module, Part::tone, [&](juce::DynamicObject& t) {
        auto values = numbersOf(juce::var(&t), "values");
        if (values.size() < 7) values = {20000, 0, 5, 200, 1, 200, 4};
        values[static_cast<std::size_t>(parameter)] = toneParameter(parameter).value(n);
        t.setProperty("values", arrayOfNumbers(values));
      });
    } else {
      const int processor = processorIndex(key);
      const int which = parts.size() > 3 ? number(parts[3]).value_or(-1) : -1;
      const auto all = processor >= 0 ? processorParameters(processor) : std::vector<ParamDef>{};
      if (which < 0 || which >= static_cast<int>(all.size())) return;
      editModulePart(module, Part::soundEffects, [&](juce::DynamicObject& fx) {
        auto settings = fx.getProperty(kProcessorKeys[processor]);
        if (!settings.isObject()) {
          auto* fresh = new juce::DynamicObject();
          fresh->setProperty("enabled", false);
          fresh->setProperty("vinylEnabled", true);
          settings = juce::var(fresh);
          fx.setProperty(kProcessorKeys[processor], settings);
        }
        auto values = numbersOf(settings, "values");
        if (values.size() != all.size()) { values.clear(); for (const auto& p : all) values.push_back(p.initial); }
        values[static_cast<std::size_t>(which)] = all[static_cast<std::size_t>(which)].value(n);
        settings.getDynamicObject()->setProperty("values", arrayOfNumbers(values));
      });
    }
  } else if (parts.size() == 2 && module >= 0 && module < layout::moduleCount) {
    // ON/OFF dos efeitos do módulo.
    static const std::map<std::string, std::pair<Part, const char*>> toggles{
        {"eqOn", {Part::equalizer, nullptr}},         {"reverbOn", {Part::reverb, nullptr}},
        {"delayOn", {Part::delay, nullptr}},          {"pulseOn", {Part::pulse, nullptr}},
        {"arpOn", {Part::arpeggiator, nullptr}},      {"chorusOn", {Part::soundEffects, "chorus"}},
        {"compressorOn", {Part::soundEffects, "compressor"}}, {"vibesOn", {Part::soundEffects, "vibes"}},
        {"wahOn", {Part::soundEffects, "wah"}},       {"phaserOn", {Part::soundEffects, "phaser"}},
        {"ampOn", {Part::soundEffects, "amp"}}};
    const auto toggle = toggles.find(kind);
    if (toggle == toggles.end()) return;
    const char* processor = toggle->second.second;
    editModulePart(module, toggle->second.first, [processor](juce::DynamicObject& part) {
      if (processor == nullptr) {
        part.setProperty("enabled", !static_cast<bool>(part.getProperty("enabled")));
        return;
      }
      auto effect = part.getProperty(processor);
      if (auto* object = effect.getDynamicObject()) object->setProperty("enabled", !static_cast<bool>(object->getProperty("enabled")));
    });
  }
}

// MARK: bancos

juce::var AppModel::copyBank(int bank) {
  if (bank < 0 || bank >= layout::bankCount || applying_) return {};
  storeActivePreset();
  auto* copy = new juce::DynamicObject();
  copy->setProperty("source", bank);
  copy->setProperty("name", juce::String(presetBankName(bank)));
  copy->setProperty("faders", juce::JSON::parse(juce::JSON::toString(
      session_.getProperty("workspace", juce::var()).getProperty("bankFaders", juce::var()).getProperty(juce::Identifier(juce::String(bank)), juce::var()), true)));
  juce::Array<juce::var> slots;
  const auto& presets = presetsArray();
  for (int i = bank * layout::slotsPerBank; i < (bank + 1) * layout::slotsPerBank; ++i)
    slots.add(juce::JSON::parse(juce::JSON::toString(presets[i], true)));
  copy->setProperty("slots", slots);
  return juce::var(copy);
}

void AppModel::pasteBank(const juce::var& copy, int bank) {
  const int source = static_cast<int>(copy.getProperty("source", -1));
  const auto* slots = copy.getProperty("slots", juce::var()).getArray();
  if (source == bank || bank < 0 || bank >= layout::bankCount || slots == nullptr || slots->size() != layout::slotsPerBank ||
      !persistenceAvailable_ || applying_)
    return;
  const int start = bank * layout::slotsPerBank;
  const auto faders = copy.getProperty("faders", juce::var());
  const auto commit = [this, slots, start, bank, source, faders, name = copy.getProperty("name", "").toString().toStdString()] {
    auto& presets = presetsArray();
    for (int i = 0; i < slots->size(); ++i) presets.set(start + i, juce::JSON::parse(juce::JSON::toString((*slots)[i], true)));
    auto& space = workspace();
    auto bankFaders = space.getProperty("bankFaders");
    if (!bankFaders.isObject()) bankFaders = juce::var(new juce::DynamicObject());
    if (faders.isObject()) bankFaders.getDynamicObject()->setProperty(juce::Identifier(juce::String(bank)), juce::JSON::parse(juce::JSON::toString(faders, true)));
    else bankFaders.getDynamicObject()->removeProperty(juce::Identifier(juce::String(bank)));
    space.setProperty("bankFaders", bankFaders);
    renamePresetBank(bank, source >= 0 && source < 6 && name == kBankLetters[source] ? kBankLetters[bank] : name);
  };
  if (activePreset_ && *activePreset_ / layout::slotsPerBank == bank) {
    // O preset que está tocando vira o colado (recall com ele no lugar) e o banco inteiro é trocado.
    const int active = *activePreset_;
    recall(active, (*slots)[active % layout::slotsPerBank]);
    commit();
  } else {
    commit();
  }
  saveNow();
  notify();
}

std::string AppModel::savePresetFavorite(int index) {
  if (index < 0 || index >= layout::bankCount * layout::slotsPerBank || !persistenceAvailable_ || applying_) return {};
  storeActivePreset();
  const auto slot = presetsArray()[index];
  const auto modules = slot.getProperty("modules", juce::var());
  if (!modules.isArray() || modules.size() == 0) return "Este preset est\xC3\xA1 vazio: salve algo nele antes de colocar em Favorites.";
  auto& space = workspace();
  auto favorites = space.getProperty("presetFavorites");
  if (!favorites.isArray()) favorites = juce::var(juce::Array<juce::var>());
  if (favorites.size() >= 512) return "Favorites aceita at\xC3\xA9 512 presets. Apague algum para salvar outro.";
  auto name = slot.getProperty("name", "").toString().removeCharacters(juce::String::charToString(0)).trim().substring(0, 120);
  if (name == "Empty" || name.isEmpty()) name = "Preset";
  name = name.substring(0, 40);
  auto* favorite = new juce::DynamicObject();
  favorite->setProperty("id", juce::Uuid().toDashedString().toUpperCase());
  favorite->setProperty("name", name);
  favorite->setProperty("preset", juce::JSON::parse(juce::JSON::toString(slot, true)));
  favorites.getArray()->add(juce::var(favorite));
  space.setProperty("presetFavorites", favorites);
  saveNow();
  notify();
  char position[8];
  std::snprintf(position, sizeof position, "%03d", favorites.size());
  return std::string(position) + " - " + name.toStdString() + " salvo em Favorites \xE2\x80\xBA Presets.";
}

void AppModel::stepPresetBank(int direction) {
  selectPresetBank((presetBank_ + (direction < 0 ? layout::bankCount - 1 : 1)) % layout::bankCount);
}

int AppModel::bankFaderMode(int bank) const {
  const auto mode = session_.getProperty("workspace", juce::var()).getProperty("bankFaders", juce::var())
                        .getProperty(juce::Identifier(juce::String(bank)), juce::var()).getProperty("mode", "default").toString();
  return mode == "master" ? 1 : (mode == "bank2" || mode == "remap2") ? 2 : 0;
}

void AppModel::setBankFaderMode(int bank, int mode) {
  if (bank < 0 || bank >= layout::bankCount || mode < 0 || mode > 2 || applying_) return;
  const int previous = bankFaderMode(bank);
  if (previous == mode) return;
  storeActivePreset();
  const std::optional<int> current = activePreset_ && *activePreset_ / layout::slotsPerBank == bank ? activePreset_ : std::nullopt;
  auto& space = workspace();
  auto faders = space.getProperty("bankFaders");
  if (!faders.isObject()) faders = juce::var(new juce::DynamicObject());
  const juce::Identifier key{juce::String(bank)};
  auto settings = faders.getProperty(key, juce::var());
  if (!settings.isObject()) {
    settings = juce::var(new juce::DynamicObject());
    juce::Array<juce::var> volumes;
    for (int i = 0; i < layout::moduleCount; ++i) volumes.add(1.0);
    settings.getDynamicObject()->setProperty("volumes", volumes);
  }
  if (mode == 1 && previous != 1 && current) {
    juce::Array<juce::var> volumes;
    for (int i = 0; i < layout::moduleCount; ++i) volumes.add(fader(i));
    settings.getDynamicObject()->setProperty("volumes", volumes);
  }
  const bool restorePresetLevels = previous == 1 && mode != 1;
  static const char* const names[] = {"default", "master", "bank2"};
  settings.getDynamicObject()->setProperty("mode", names[mode]);
  faders.getDynamicObject()->setProperty(key, settings);
  space.setProperty("bankFaders", faders);
  if (restorePresetLevels && current) {
    const auto local = session_.getProperty("presets", juce::var())[*current].getProperty("modules", juce::var());
    if (local.isArray())
      for (int i : layout::moduleIDs)
        if (i < local.size()) setModuleFader(i, static_cast<double>(local[i].getProperty("fader", 1.0)));
  }
  syncBlockedNotes();
  saveNow();
  notify();
}

// MARK: texto do curso do CC

std::string AppModel::mappedControlText(const std::string& target, double raw) const {
  const double n = std::clamp(std::isfinite(raw) ? raw : 0.0, 0.0, 1.0);
  const auto parts = split(target);
  const std::string& kind = parts[0];
  const std::string key = parts.size() > 2 ? parts[2] : "";
  if (kind == "output") return decibels(n <= 0 ? -90 : -90 + n * 90);
  if (kind == "fader") return decibels(ModuleGain::decibels(n * ModuleGain::maximumValue));
  if (kind == "padLow" || kind == "padHigh") return hertz(20 * std::pow(1000.0, n));
  if (kind == "drawbar") return std::to_string(static_cast<int>(std::round(n * 8)));
  if (kind == "performance") {
    if (key == "velocity") return std::to_string(static_cast<int>(std::round(n * 127)));
    if (key == "modRate") return format("%.2f Hz", 0.1 + n * 19.9);
    if (key == "modDepth") return percent(n);
    return timeText(n * 5000);
  }
  if (kind == "arp") {
    if (key == "rate") return timeText(20 + n * 1980);
    if (key == "gate") return percent(0.1 + n * 0.9);
    if (key == "swing") return percent(n * 0.75);
    return format("%.1f dB", n * 40);
  }
  if (kind == "pulse" && key == "rate") return timeText(20 + n * 1980);
  if (kind == "rotaryParam") {
    if (key == "Slow") return format("%.2f Hz", 0.2 + n * 1.8);
    if (key == "Fast") return format("%.2f Hz", 2 + n * 8);
    if (key == "Acceleration") return format("%.1f s", 0.1 + n * 9.9);
    return percent(n);
  }
  if (kind == "env") {
    const int p = number(key).value_or(0);
    if (p == 0 || p == 2) return timeText(n * 15000);
    if (p == 1 || p == 3) return timeText(n * 25000);
    return format("%.1f dB", -60 + n * 60);
  }
  const int module = parts.size() > 1 ? number(parts[1]).value_or(0) : 0;
  const int parameter = number(key).value_or(-1);
  if (kind == "pulse") {
    const auto* pulse = pulseParameter(key);
    return pulse ? pulse->definition.text(pulse->definition.value(n)) : percent(n);
  }
  if (kind == "eq") {
    const int which = parts.size() > 3 ? number(parts[3]).value_or(0) : 0;
    if (which == 0) return hertz(20 * std::pow(1000.0, n));
    if (which == 1) return format("%.1f dB", -24 + n * 48);
    return format("%.2f", 0.1 * std::pow(120.0, n));
  }
  if (kind == "reverb") {
    if (parameter == 0 || parameter == 3) return percent(n);
    if (parameter == 2) {
      const double hz = kReverbLowCut.value(n);
      return hz <= 20.5 ? "Off" : kReverbLowCut.text(hz);
    }
    return percent(0.1 + n * 0.9);
  }
  if (kind == "delay") {
    if (parameter == 1) return percent(n * 0.95);
    if (parameter == 2) return percent(n);
    if (parameter != 0) return percent(n);
    // Com Sync o Tempo segue o BPM (o knob não muda nada).
    if (module >= 0 && module < layout::moduleCount && static_cast<bool>(modulePart(module, Part::delay).getProperty("sync", false)))
      return format("%.1f BPM", tempo_);
    return timeText(std::pow(2000.0, n));
  }
  if (kind == "vocoder" && parameter >= 0 && parameter < Vocoder::parameterCount)
    return Vocoder::text(parameter, Vocoder::definition(parameter).value(n));
  if (kind == "tone" && parameter >= 0 && parameter < 7) {
    const auto definition = toneParameter(parameter);
    return definition.text(definition.value(n));
  }
  if (kind == "fx" && parts.size() > 3) {
    const int processor = processorIndex(key);
    const int which = number(parts[3]).value_or(-1);
    const auto all = processor >= 0 ? processorParameters(processor) : std::vector<ParamDef>{};
    if (which >= 0 && which < static_cast<int>(all.size())) return all[static_cast<std::size_t>(which)].text(all[static_cast<std::size_t>(which)].value(n));
  }
  if (kind == "catsynth" && module >= 0 && module < static_cast<int>(synthCatalog_.controls.size())) {
    const auto& control = synthCatalog_.controls[static_cast<std::size_t>(module)];
    const ParamDef definition = synthDefinition(control, 0);
    const double value = control.quantize(definition.value(n) / control.scale);
    if (!control.choices.empty())
      return control.choices[static_cast<std::size_t>(std::clamp(static_cast<int>(std::round(value - control.minimum)), 0,
                                                                  static_cast<int>(control.choices.size()) - 1))];
    return definition.text(value * control.scale);
  }
  return percent(n);
}

}  // namespace bk
