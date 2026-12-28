// Pads - Efects (BronzeNativeAppModel.swift: togglePad, setPadFilter, selectFXBank, triggerEffect,
// importFX…): os pads contínuos, o filtro deles e os 8 bancos de 12 efeitos.

#include "model/AppModel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace bk {

namespace {

const std::array<const char*, 12> kChurchNames{"Kick", "Bump", "SineDrop", "BourineFx", "ClapFx", "ClapVerb",
                                              "ClapBourine", "PluckFx", "ClipVerb", "Carillon", "DoupFx", "Reverse"};
const std::array<const char*, 11> kMediaExtensions{"mp3", "wav", "wave", "m4a", "aif", "aiff", "caf", "flac", "aac", "ogg", "opus"};

enum EffectTag { bundledTag = 0, bankTag = 1, importTag = 2 };

std::string padName(int bank, int index) { return bank == 0 ? kChurchNames[static_cast<std::size_t>(index)] : "FX " + std::to_string(index + 1); }

juce::var defaultPad(int bank, int index) {
  auto* pad = new juce::DynamicObject();
  pad->setProperty("name", juce::String(padName(bank, index)));
  pad->setProperty("gainDb", 0.0);
  pad->setProperty("color", index % 8);
  return juce::var(pad);
}

juce::var defaultBank(int bank) {
  auto* object = new juce::DynamicObject();
  object->setProperty("name", bank == 0 ? juce::String("Church") : juce::String("FX " + std::to_string(bank + 1)));
  juce::Array<juce::var> pads;
  for (int index = 0; index < 12; ++index) pads.add(defaultPad(bank, index));
  object->setProperty("pads", pads);
  return juce::var(object);
}

bool validBanks(const juce::var& banks) {
  if (!banks.isArray() || banks.size() != AppModel::fxBankCount) return false;
  for (const auto& bank : *banks.getArray()) {
    const auto pads = bank.getProperty("pads", juce::var());
    if (!bank.isObject() || !pads.isArray() || pads.size() != 12) return false;
    for (const auto& pad : *pads.getArray())
      if (!pad.isObject()) return false;
  }
  return true;
}

juce::var defaultBanks() {
  juce::Array<juce::var> banks;
  for (int bank = 0; bank < AppModel::fxBankCount; ++bank) banks.add(defaultBank(bank));
  return juce::var(banks);
}

}  // namespace

/// BronzeUserWorkspace.name: sem nulos nem espaços nas pontas, até 120 caracteres; vazio = `fallback`.
std::string cleanName(const std::string& value, const std::string& fallback) {
  const auto clean = juce::String::fromUTF8(value.c_str()).removeCharacters(juce::String::charToString(0)).trim().substring(0, 120);
  return clean.isEmpty() ? fallback : clean.toStdString();
}

/// BronzeUserMediaStore.validateKey: "UUID/arquivo.ext" com uma extensão de áudio.
bool validMediaKey(const std::string& key) {
  const juce::String value(key);
  const int slash = value.indexOfChar('/');
  if (slash <= 0 || value.lastIndexOfChar('/') != slash || value.containsAnyOf("\\:") || value.contains(".."))
    return false;
  const juce::Uuid uuid(value.substring(0, slash));
  if (uuid.isNull() || uuid.toDashedString().compareIgnoreCase(value.substring(0, slash)) != 0) return false;
  const auto file = value.substring(slash + 1);
  if (file.isEmpty()) return false;
  if (!file.containsChar('.')) return false;
  const auto extension = file.fromLastOccurrenceOf(".", false, false).toLowerCase();
  return std::any_of(kMediaExtensions.begin(), kMediaExtensions.end(), [&](const char* item) { return extension == item; });
}

namespace {

double mixerDb(double level) { return level <= 0 ? -90.0 : -90 + level * 90; }

}  // namespace

// MARK: pads contínuos

int AppModel::selectedPadBank() const { return std::clamp(static_cast<int>(session_.getProperty("padBank", 0)), 0, 1); }

void AppModel::selectPadBank(int bank) {
  if (bank < 0 || bank > 1) return;
  session_.getDynamicObject()->setProperty("padBank", bank);
  scheduleSave();
  notify();
}

bool AppModel::isPadActive(int index) const { return activePad_ && *activePad_ == index && activePadBank_ == selectedPadBank(); }

void AppModel::togglePad(int index) {
  auto* runtime = engine_.runtime();
  if (index < 0 || index >= 12 || runtime == nullptr) return;
  const int bank = selectedPadBank();
  const bool stopping = activePad_ && *activePad_ == index && activePadBank_ == bank;
  if (activePad_ && !runtime->setPadNote(static_cast<std::size_t>(activePadBank_), static_cast<std::uint8_t>(60 + *activePad_), false, 127)) {
    controlError = "N\xC3\xA3o foi poss\xC3\xADvel liberar o pad anterior.";
    notify();
    return;
  }
  activePad_.reset();
  if (!stopping) {
    if (!runtime->setPadNote(static_cast<std::size_t>(bank), static_cast<std::uint8_t>(60 + index), true, 127)) {
      controlError = "N\xC3\xA3o foi poss\xC3\xADvel iniciar o pad.";
      notify();
      return;
    }
    activePadBank_ = bank;
    activePad_ = index;
  }
  notify();
}

double AppModel::padFilter(bool low) const {
  const double value = static_cast<double>(session_.getProperty(low ? "padLow" : "padHigh", low ? 0.0 : 1.0));
  return std::clamp(std::isfinite(value) ? value : (low ? 0.0 : 1.0), 0.0, 1.0);
}

std::string AppModel::padFilterText(double normalized) {
  const double hz = 20 * std::pow(1000.0, normalized);
  char buffer[24];
  if (hz >= 1000) std::snprintf(buffer, sizeof buffer, "%.1f kHz", hz / 1000);
  else std::snprintf(buffer, sizeof buffer, "%.0f Hz", hz);
  return buffer;
}

void AppModel::setPadFilter(bool low, double normalized) {
  if (!std::isfinite(normalized)) return;
  const double value = std::clamp(normalized, 0.0, 1.0);
  const double nextLow = low ? value : padFilter(true);
  const double nextHigh = low ? padFilter(false) : value;
  auto* runtime = engine_.runtime();
  if (runtime == nullptr) {
    controlError = "N\xC3\xA3o foi poss\xC3\xADvel ajustar o filtro dos pads.";
    notify();
    return;
  }
  runtime->setPadOutput(static_cast<float>(mixerDb(mixerLevel(1))), mixerEnabled(1), static_cast<std::uint8_t>(routeStart(1)),
                        static_cast<std::uint8_t>(routeCount(1)), static_cast<float>(20 * std::pow(1000.0, nextLow)),
                        static_cast<float>(20 * std::pow(1000.0, nextHigh)));
  session_.getDynamicObject()->setProperty("padLow", nextLow);
  session_.getDynamicObject()->setProperty("padHigh", nextHigh);
  scheduleSave();
  notify();
}

// MARK: bancos de efeitos

int AppModel::FXPad::mode(int bank) const {
  if (bank == 0) return 0;
  return triggerMode.value_or("toggle") == "toggle" ? 1 : gateRelease == std::optional<std::string>("continue-press") ? 2 : 0;
}

juce::Array<juce::var>& AppModel::fxBanksArray() {
  auto& space = workspace();
  if (!validBanks(space.getProperty("fxBanks"))) space.setProperty("fxBanks", defaultBanks());
  return *space.getProperty("fxBanks").getArray();
}

juce::var AppModel::fxBanksValue() const {
  const auto banks = session_.getProperty("workspace", juce::var()).getProperty("fxBanks", juce::var());
  if (validBanks(banks)) return banks;
  static const juce::var defaults = defaultBanks();
  return defaults;
}

int AppModel::fxBank() const {
  const auto value = session_.getProperty("workspace", juce::var()).getProperty("fxBank", 0);
  return std::clamp(static_cast<int>(value), 0, fxBankCount - 1);
}

std::string AppModel::fxBankName(int bank) const {
  if (bank < 0 || bank >= fxBankCount) return {};
  const auto name = fxBanksValue()[bank].getProperty("name", juce::var()).toString();
  return name.isEmpty() ? (bank == 0 ? std::string("Church") : "FX " + std::to_string(bank + 1)) : name.toStdString();
}

AppModel::FXPad AppModel::fxPad(int bank, int index) const {
  FXPad pad;
  if (bank < 0 || bank >= fxBankCount || index < 0 || index >= 12) return pad;
  const auto value = fxBanksValue()[bank].getProperty("pads", juce::var())[index];
  pad.name = value.getProperty("name", juce::String(padName(bank, index))).toString().toStdString();
  // restoreChurchNames: o banco Church guardado com os nomes genéricos volta aos nomes dos sons.
  if (bank == 0 && pad.name == "FX " + std::to_string(index + 1)) pad.name = kChurchNames[static_cast<std::size_t>(index)];
  const auto key = value.getProperty("key", juce::var());
  if (key.isString() && key.toString().isNotEmpty()) pad.key = key.toString().toStdString();
  const double gain = static_cast<double>(value.getProperty("gainDb", 0.0));
  pad.gainDb = std::clamp(std::isfinite(gain) ? gain : 0.0, -36.0, 0.0);
  pad.color = std::clamp(static_cast<int>(value.getProperty("color", index % 8)), 0, 7);
  const auto trigger = value.getProperty("triggerMode", juce::var());
  if (trigger.isString()) pad.triggerMode = trigger.toString().toStdString();
  const auto release = value.getProperty("gateRelease", juce::var());
  if (release.isString()) pad.gateRelease = release.toString().toStdString();
  return pad;
}

void AppModel::editFXPad(int bank, int index, const std::function<void(juce::DynamicObject&)>& change) {
  auto& banks = fxBanksArray();
  auto pads = banks.getReference(bank).getProperty("pads", juce::var());
  auto* pad = pads[index].getDynamicObject();
  if (pad == nullptr) return;
  change(*pad);
  scheduleSave();
}

bool AppModel::isFXReady(int index) const {
  const int bank = fxBank();
  return bank == 0 ? bundledEffectsReady_ : readyFX_.count(bank * 12 + index) > 0;
}

void AppModel::selectFXBank(int bank) {
  if (bank < 0 || bank >= fxBankCount || loadingFXBank_ || importingMedia_) return;
  endEffectTouches();
  effectLevels_.fill(false);
  workspace().setProperty("fxBank", bank);
  scheduleSave();
  loadSelectedFXBank();
  notify();
}

juce::File AppModel::userMediaDirectory() const { return juce::File(dataDirectory_).getChildFile("UserMedia"); }

void AppModel::loadBundledEffects() {
  auto* runtime = engine_.runtime();
  if (runtime == nullptr) return;
  auto files = juce::File(resources_).getChildFile("fx-1").findChildFiles(juce::File::findFiles, false, "*.mp3");
  files.sort();
  std::vector<EffectDecoder::Item> items;
  for (int index = 0; index < std::min(12, files.size()); ++index) items.push_back({index, files[index]});
  if (!effectDecoder_) effectDecoder_ = std::make_unique<EffectDecoder>();
  effectDecoder_->request(bundledTag, engineGeneration_, runtime->sampleRate(), std::move(items));
}

void AppModel::loadSelectedFXBank() {
  auto* runtime = engine_.runtime();
  if (loadingFXBank_ || runtime == nullptr) return;
  std::set<int> mapped;
  if (const auto* notes = session_.getProperty("workspace", juce::var()).getProperty("midi", juce::var()).getProperty("notes", juce::var()).getArray())
    for (const auto& note : *notes)
      if (static_cast<int>(note.getProperty("kind", 0)) == 2)
        mapped.insert(static_cast<int>(note.getProperty("bank", 0)) * 12 + static_cast<int>(note.getProperty("item", 0)));
  const int selected = fxBank();
  std::vector<EffectDecoder::Item> items;
  for (int bank = 1; bank < fxBankCount; ++bank) {
    for (int index = 0; index < 12; ++index) {
      const int sample = bank * 12 + index;
      const auto pad = fxPad(bank, index);
      if (!pad.key || (bank != selected && mapped.count(sample) == 0) || readyFX_.count(sample) > 0) continue;
      // Chave inválida conta como efeito que não carregou (o arquivo não existe).
      items.push_back({sample, validMediaKey(*pad.key) ? userMediaDirectory().getChildFile(*pad.key) : juce::File()});
    }
  }
  if (items.empty()) return;
  loadingFXBank_ = true;
  if (!effectDecoder_) effectDecoder_ = std::make_unique<EffectDecoder>();
  effectDecoder_->request(bankTag, engineGeneration_, runtime->sampleRate(), std::move(items));
}

void AppModel::receiveEffects() {
  if (!effectDecoder_) return;
  auto batches = effectDecoder_->take();
  if (batches.empty()) return;
  auto* runtime = engine_.runtime();
  for (auto& batch : batches) {
    const bool current = batch.generation == engineGeneration_ && runtime != nullptr;
    auto load = [&](EffectDecoder::Result& result) {
      return current && result.ok &&
             runtime->loadEffectSample(static_cast<std::size_t>(result.sample), result.stereo.data(), result.stereo.size() / 2, batch.sampleRate);
    };
    if (batch.tag == bundledTag) {
      if (!current) continue;
      int loaded = 0;
      for (auto& result : batch.results) loaded += load(result) ? 1 : 0;
      bundledEffectsReady_ = loaded == 12;
    } else if (batch.tag == bankTag) {
      // Um motor refeito no meio da leitura pede tudo de novo (engineRebuilt): esta leva não vale mais.
      if (!current) continue;
      int missing = 0;
      for (auto& result : batch.results) {
        if (load(result)) readyFX_.insert(result.sample);
        else ++missing;
      }
      loadingFXBank_ = false;
      if (missing > 0) controlError = std::to_string(missing) + " efeito(s) n\xC3\xA3o puderam ser carregados.";
    } else if (batch.tag == importTag && pendingImport_) {
      const auto import = *pendingImport_;
      pendingImport_.reset();
      importingMedia_ = false;
      auto& result = batch.results.front();
      const bool decoded = result.ok;
      const bool loaded = current ? load(result) : decoded;
      if (!loaded) {
        // Só o arquivo que acabou de ser copiado e o decodificador recusou.
        if (validMediaKey(import.key)) userMediaDirectory().getChildFile(import.key).getParentDirectory().deleteRecursively();
        controlError = "N\xC3\xA3o foi poss\xC3\xADvel importar o efeito. O anterior foi mantido.";
        continue;
      }
      editFXPad(import.bank, import.index, [&](juce::DynamicObject& pad) {
        pad.setProperty("key", juce::String(import.key));
        pad.setProperty("name", juce::String(cleanName(import.name, "FX " + std::to_string(import.index + 1))));
      });
      if (current) readyFX_.insert(import.bank * 12 + import.index);
      else loadSelectedFXBank();
    }
  }
  notify();
}

void AppModel::setEffectPadGain(int bank, int index, double gain) {
  if (bank < 0 || bank >= fxBankCount || index < 0 || index >= 12 || !std::isfinite(gain) || importingMedia_) return;
  const double value = std::clamp(gain, -36.0, 0.0);
  auto* runtime = engine_.runtime();
  if (runtime == nullptr || !runtime->setEffectSampleGain(static_cast<std::size_t>(bank * 12 + index), static_cast<float>(value))) return;
  editFXPad(bank, index, [value](juce::DynamicObject& pad) { pad.setProperty("gainDb", value); });
  applyPerformanceMappings();
  notify();
}

void AppModel::editFX(int bank, int index, const std::string& name, double gain, int color, const std::string& triggerMode,
                      const std::string& gateRelease) {
  if (bank < 0 || bank >= fxBankCount || index < 0 || index >= 12 || !std::isfinite(gain) || importingMedia_) return;
  editFXPad(bank, index, [&](juce::DynamicObject& pad) {
    pad.setProperty("name", juce::String(cleanName(name, "FX " + std::to_string(index + 1))));
    pad.setProperty("gainDb", std::clamp(gain, -36.0, 0.0));
    pad.setProperty("color", std::clamp(color, 0, 7));
    if (bank != 0) {
      if (triggerMode == "toggle" || triggerMode == "gate") pad.setProperty("triggerMode", juce::String(triggerMode));
      if (gateRelease == "infinite" || gateRelease == "continue-press") pad.setProperty("gateRelease", juce::String(gateRelease));
    }
  });
  applyPerformanceMappings();
  notify();
}

void AppModel::renameFXBank(int bank, const std::string& name) {
  if (bank < 1 || bank >= fxBankCount) return;
  if (auto* object = fxBanksArray().getReference(bank).getDynamicObject())
    object->setProperty("name", juce::String(cleanName(name, "FX " + std::to_string(bank + 1))));
  scheduleSave();
  notify();
}

void AppModel::importFX(const juce::File& source, int bank, int index) {
  auto* runtime = engine_.runtime();
  if (bank < 1 || bank >= fxBankCount || index < 0 || index >= 12 || importingMedia_ || loadingFXBank_ || applying_ || runtime == nullptr)
    return;
  const std::string key = juce::Uuid().toDashedString().toUpperCase().toStdString() + "/" + source.getFileName().toStdString();
  const juce::File destination = validMediaKey(key) ? userMediaDirectory().getChildFile(key) : juce::File();
  if (destination == juce::File() || !source.existsAsFile() || source.getSize() <= 0 || !destination.getParentDirectory().createDirectory() ||
      !source.copyFileTo(destination)) {
    if (destination != juce::File()) destination.getParentDirectory().deleteRecursively();
    controlError = "N\xC3\xA3o foi poss\xC3\xADvel importar o efeito. O anterior foi mantido.";
    notify();
    return;
  }
  importingMedia_ = true;
  pendingImport_ = PendingImport{bank, index, key, source.getFileNameWithoutExtension().toStdString()};
  if (!effectDecoder_) effectDecoder_ = std::make_unique<EffectDecoder>();
  effectDecoder_->request(importTag, engineGeneration_, runtime->sampleRate(), {{bank * 12 + index, destination}});
  notify();
}

void AppModel::triggerEffect(int index, bool pressed) {
  auto* runtime = engine_.runtime();
  if (index < 0 || index >= 12 || !isFXReady(index) || loadingFXBank_ || runtime == nullptr) return;
  const int bank = fxBank();
  const auto pad = fxPad(bank, index);
  const auto sample = static_cast<std::size_t>(bank * 12 + index);
  if (pressed) {
    if (pressedEffects_.count(index) > 0) return;
    const int mode = pad.mode(bank);
    const bool active = runtime->effectIsActive(sample);
    if (!runtime->triggerEffectSample(sample, mode != 1 || !active, static_cast<float>(pad.gainDb))) {
      controlError = "N\xC3\xA3o foi poss\xC3\xADvel tocar o efeito.";
      notify();
      return;
    }
    pressedEffects_.insert(index);
  } else {
    if (pad.mode(bank) == 2) (void)runtime->triggerEffectSample(sample, false, 0);
    pressedEffects_.erase(index);
  }
}

void AppModel::endEffectTouches() {
  if (auto* runtime = engine_.runtime()) {
    const int bank = fxBank();
    for (int index : pressedEffects_)
      if (fxPad(bank, index).mode(bank) == 2) (void)runtime->triggerEffectSample(static_cast<std::size_t>(bank * 12 + index), false, 0);
  }
  pressedEffects_.clear();
}

void AppModel::setPadsPageVisible(bool visible) {
  if (visible == padsPageVisible_) return;
  padsPageVisible_ = visible;
  if (!visible) endEffectTouches();
}

std::optional<int> AppModel::fxNoteMapping(int bank, int index) const {
  if (const auto* notes = session_.getProperty("workspace", juce::var()).getProperty("midi", juce::var()).getProperty("notes", juce::var()).getArray())
    for (const auto& note : *notes)
      if (static_cast<int>(note.getProperty("kind", 0)) == 2 && static_cast<int>(note.getProperty("bank", -1)) == bank &&
          static_cast<int>(note.getProperty("item", -1)) == index)
        return static_cast<int>(note.getProperty("note", 0));
  return std::nullopt;
}

void AppModel::clearFXMapping(int bank, int index) {
  auto midi = session_.getProperty("workspace", juce::var()).getProperty("midi", juce::var());
  auto* notes = midi.getProperty("notes", juce::var()).getArray();
  if (notes == nullptr) return;
  notes->removeIf([bank, index](const juce::var& note) {
    return static_cast<int>(note.getProperty("kind", 0)) == 2 && static_cast<int>(note.getProperty("bank", -1)) == bank &&
           static_cast<int>(note.getProperty("item", -1)) == index;
  });
  applyPerformanceMappings();
  scheduleSave();
  notify();
}

void AppModel::applyPerformanceMappings() {
  // applyMIDISettings do Mac: as notas do canal 10 aprendidas para os pads (1) e os efeitos (2).
  auto* runtime = engine_.runtime();
  if (runtime == nullptr) return;
  runtime->clearPerformanceMappings();
  const auto* notes = session_.getProperty("workspace", juce::var()).getProperty("midi", juce::var()).getProperty("notes", juce::var()).getArray();
  if (notes == nullptr) return;
  for (const auto& note : *notes) {
    const int kind = static_cast<int>(note.getProperty("kind", 0));
    const int bank = static_cast<int>(note.getProperty("bank", 0));
    const int item = static_cast<int>(note.getProperty("item", 0));
    const int midiNote = static_cast<int>(note.getProperty("note", -1));
    if (kind < 1 || kind > 2 || midiNote < 0 || midiNote > 127 || item < 0 || item >= 12 || bank < 0) continue;
    if (kind == 2 && bank >= fxBankCount) continue;
    const auto pad = kind == 2 ? fxPad(bank, item) : FXPad{};
    runtime->setPerformanceMapping(static_cast<std::uint8_t>(midiNote), static_cast<std::uint8_t>(kind), static_cast<std::uint8_t>(bank),
                                   static_cast<std::uint8_t>(item), static_cast<std::uint8_t>(kind == 2 ? pad.mode(bank) : 0),
                                   static_cast<float>(kind == 2 ? pad.gainDb : 0.0));
  }
}

}  // namespace bk
