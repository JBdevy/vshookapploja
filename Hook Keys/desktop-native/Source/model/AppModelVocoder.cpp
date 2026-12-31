// Vocoder num módulo (BronzeVocoder.swift do Mac): a voz da entrada molda o som tocado no teclado.

#include "model/AppModel.h"

#include "model/MeterDisplay.h"
#include "platform/Camera.h"

#include <algorithm>
#include <cmath>

namespace bk {

namespace {

const juce::Identifier kVocoder("vocoder");

/// Timbres da biblioteca que servem para o Vocoder: só Synth, Synth Pad e Lead.
constexpr std::array<const char*, 3> kSections{"synth", "synth pad", "lead"};

bool hasVocoder(const juce::var& modules) {
  if (auto* list = modules.getArray())
    for (const auto& module : *list)
      if (module.getProperty(kVocoder, juce::var()).isObject()) return true;
  return false;
}

/// O Windows não pergunta: o microfone bloqueado em Privacidade só faz a entrada não abrir.
bool microphoneBlocked() {
#if JUCE_WINDOWS
  const juce::String root = "\\Software\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\microphone";
  for (const auto& path : {"HKEY_LOCAL_MACHINE" + root, "HKEY_CURRENT_USER" + root, "HKEY_CURRENT_USER" + root + "\\NonPackaged"})
    if (juce::WindowsRegistry::getValue(path + "\\Value").equalsIgnoreCase("Deny")) return true;
#endif
  return false;
}

}  // namespace

bool AppModel::isVocoder(int index) const {
  if (!layout::isSampleModule(index)) return false;
  auto* self = const_cast<AppModel*>(this);
  return self->moduleVar(index).getProperty(kVocoder, juce::var()).isObject();
}

Vocoder AppModel::vocoder(int index) const {
  if (!isVocoder(index)) return {};
  auto* self = const_cast<AppModel*>(this);
  return Vocoder(self->moduleVar(index).getProperty(kVocoder, juce::var()));
}

std::vector<const CatalogCategory*> AppModel::vocoderCategories() const {
  std::vector<const CatalogCategory*> result;
  for (const auto* name : kSections)
    for (const auto& category : catalog_.categories())
      if (juce::String(category.name).trim().equalsIgnoreCase(name)) result.push_back(&category);
  return result;
}

void AppModel::selectVocoder(int index) {
  if (!layout::isSampleModule(index) || applying_ || isVocoder(index)) return;
  // Timbre de Synth, Synth Pad ou Lead continua no módulo e vira o som do Vocoder.
  Vocoder next;
  const auto* sound = catalogSound(index);
  const auto categories = vocoderCategories();
  const bool keeps = sound != nullptr && std::any_of(categories.begin(), categories.end(), [sound](const CatalogCategory* category) {
    return std::any_of(category->sounds.begin(), category->sounds.end(), [sound](const CatalogSound& item) { return item.id == sound->id; });
  });
  if (keeps) next.carrier = Vocoder::libraryCarrier;
  else if (moduleFont(index) != nullptr) clearSoundFont(index);
  removeDrummerKit(index);
  moduleVar(index).getDynamicObject()->setProperty(kVocoder, next.toVar());
  const auto enabled = moduleVar(index).getProperty("enabled", false);
  if (!static_cast<bool>(enabled)) toggleModuleEnabled(index);
  syncVocoderEngine();
  scheduleSave();
  notify();
}

void AppModel::editVocoder(int index, const std::function<void(Vocoder&)>& change) {
  if (!isVocoder(index) || applying_) return;
  auto next = vocoder(index);
  change(next);
  moduleVar(index).getDynamicObject()->setProperty(kVocoder, next.toVar());
  syncVocoderEngine();
  scheduleSave();
  notify();
}

void AppModel::setVocoderSynth(int index, int preset) {
  auto sound = synthPreset(preset).getProperty("sound", juce::var());
  if (!synthPresetHasSound(synthPreset(preset))) {
    if (preset < 0 || preset >= static_cast<int>(synthCatalog_.presets.size())) return;
    const auto& factory = synthCatalog_.presets[static_cast<std::size_t>(preset)];
    Synth original;
    original.patch = factory.values;
    original.holdMs = factory.holdMs;
    sound = synthVar(original);
  }
  if (!sound.isObject()) return;
  editVocoder(index, [&](Vocoder& next) {
    next.carrier = Vocoder::synthCarrier;
    next.synthPreset = preset;
    next.synth = sound.clone();
  });
}

void AppModel::adoptVocoder(juce::var& module, const juce::var& settings, int index) const {
  auto* object = module.getDynamicObject();
  if (object == nullptr) return;
  auto saved = object->getProperty(kVocoder);
  if (!saved.isObject()) saved = settings.getProperty(kVocoder, juce::var());
  object->removeProperty(kVocoder);
  if (!layout::isSampleModule(index) || !saved.isObject()) return;
  Vocoder next(saved);
  if (next.synth.isObject() && !validSynth(synthFrom(next.synth))) {
    next.synth = juce::var();
    if (next.carrier == Vocoder::synthCarrier) next.carrier = Vocoder::classicCarrier;
  }
  object->setProperty(kVocoder, next.toVar());
}

void AppModel::syncVocoderEngine() {
  // Manda ao motor só o que mudou em cada Vocoder e abre ou fecha a entrada de voz.
  auto* runtime = engine_.runtime();
  if (runtime == nullptr) return;
  bool isolate = false;
  for (int index : layout::moduleIDs) {
    if (!layout::isSampleModule(index)) continue;
    const auto slot = static_cast<std::size_t>(index);
    auto& sent = sentVocoders_[slot];
    if (!isVocoder(index)) {
      if (!sent.empty()) { runtime->removeVocoder(slot); sent.clear(); }
      continue;
    }
    auto next = vocoder(index);
    isolate = isolate || next.isolate;
    // Sem timbre da biblioteca no módulo não há o que moldar: toca o Clássico.
    if (next.carrier == Vocoder::libraryCarrier && loadedKeys_[slot].empty()) next.carrier = Vocoder::classicCarrier;
    hook_keys::VocoderSettings settings;
    std::vector<double> state{double(next.bands), double(next.carrier)};
    settings.bands = static_cast<std::uint8_t>(next.bands);
    settings.carrier = static_cast<std::uint8_t>(next.carrier);
    if (next.carrier == Vocoder::synthCarrier) {
      const auto sound = synthFrom(next.synth);
      for (std::size_t i = 0; i < settings.synthPatch.patch.size() && i < sound.patch.size(); ++i)
        settings.synthPatch.patch[i] = static_cast<float>(sound.patch[i]);
      settings.synthPatch.holdMs = static_cast<float>(sound.holdMs);
      unsigned options = sound.glideAuto ? 8u : 0u;
      for (unsigned i = 0; i < 3; ++i) if (sound.oscillatorsOff[i]) options |= 1u << i;
      settings.synthPatch.options = options;
      state.insert(state.end(), sound.patch.begin(), sound.patch.end());
      state.push_back(sound.holdMs);
      state.push_back(options);
    }
    settings.voiceGainDb = static_cast<float>(next[Vocoder::voice]);
    settings.gateDb = static_cast<float>(next[Vocoder::gate]);
    settings.formant = static_cast<float>(next[Vocoder::formant]);
    settings.attackMs = static_cast<float>(next[Vocoder::attack]);
    settings.releaseMs = static_cast<float>(next[Vocoder::release]);
    settings.consonants = static_cast<float>(next[Vocoder::consonants]);
    settings.mix = static_cast<float>(next[Vocoder::mix]);
    settings.ensemble = static_cast<float>(next[Vocoder::ensemble]);
    state.insert(state.end(), next.values.begin(), next.values.end());
    if (state == sent) continue;
    if (runtime->setVocoder(slot, settings)) sent = std::move(state);
    else juce::Logger::writeToLog("[Bronze] o motor recusou o Vocoder do m\xC3\xB3" "dulo " + juce::String(layout::moduleNumber(index)));
  }
  engine_.setVoiceIsolation(isolate);
  updateVoiceInput();
}

void AppModel::updateVoiceInput() {
  // A entrada fica aberta enquanto o preset atual, ou algum do mesmo banco, usa o Vocoder: trocar de
  // preset ao vivo não pode reabrir o áudio.
  bool wanted = hasVocoder(modules());
  if (!wanted && voiceInputOpen_) {
    const auto& presets = presetsArray();
    for (int i = presetBank_ * layout::slotsPerBank; i < (presetBank_ + 1) * layout::slotsPerBank && !wanted; ++i)
      wanted = hasVocoder(presets[i].getProperty("modules", juce::var()));
  }
  auto access = cam::microphoneAccess();
  if (access == cam::Access::granted && wanted && !voiceInputOpen_ && microphoneBlocked()) access = cam::Access::denied;
  voiceInputDenied_ = wanted && access == cam::Access::denied;
  if (wanted && access == cam::Access::unknown) {
    if (voiceInputAsking_) return;
    voiceInputAsking_ = true;
    std::weak_ptr<int> alive = alive_;
    cam::requestMicrophoneAccess([this, alive](bool) {
      if (alive.expired()) return;
      voiceInputAsking_ = false;
      updateVoiceInput();
      notify();
    });
    return;
  }
  voiceInputOpen_ = wanted && access == cam::Access::granted;
  engine_.setVoiceCapture(voiceInputOpen_);
}

void AppModel::openMicrophoneSettings() {
#if JUCE_WINDOWS
  juce::URL("ms-settings:privacy-microphone").launchInDefaultBrowser();
#elif JUCE_ANDROID
  cam::openAppSettings();
#else
  juce::URL("x-apple.systempreferences:com.apple.preference.security?Privacy_Microphone").launchInDefaultBrowser();
#endif
}

void AppModel::setVocoderScreen(std::optional<int> module) {
  if (module == vocoderScreen_) return;
  vocoderScreen_ = module;
  vocoderLevels_ = {};
  if (module) updateVoiceInput();
}

bool AppModel::pollVocoder(double elapsed) {
  // Taxa trocada no painel da placa (ASIO): o motor novo recebe a sessão inteira.
  if (engine_.followDeviceRate() == EngineHost::AudioChange::rebuilt) engineRebuilt();
  engine_.refreshVoice();
  // Permissão dada ou tirada nos Ajustes com a tela do Vocoder aberta.
  const double t = juce::Time::getMillisecondCounterHiRes();
  if (voiceInputDenied_ && t - voiceDeniedCheck_ > 2000) {
    voiceDeniedCheck_ = t;
    updateVoiceInput();
    if (!voiceInputDenied_) notify();
  }
  auto* runtime = engine_.runtime();
  if (!vocoderScreen_ || runtime == nullptr) return false;
  std::array<float, 32> bands{};
  float peak = 0;
  bool open = false;
  const unsigned count = runtime->consumeVocoderLevels(static_cast<std::size_t>(*vocoderScreen_), bands.data(),
                                                       static_cast<unsigned>(bands.size()), peak, open);
  const double fall = std::pow(0.5, elapsed / 0.06);
  VocoderLevels next;
  next.voice = MeterDisplay::smooth(count > 0 ? peak : 0, vocoderLevels_.voice, elapsed);
  next.open = count > 0 && open;
  for (std::size_t i = 0; i < next.bands.size(); ++i) {
    const double value = std::max<double>(i < count ? bands[i] : 0, vocoderLevels_.bands[i] * fall);
    next.bands[i] = value < 0.0005 ? 0 : value;
  }
  const bool moved = next.voice != vocoderLevels_.voice || next.open != vocoderLevels_.open || next.bands != vocoderLevels_.bands;
  vocoderLevels_ = next;
  return moved;
}

}  // namespace bk
