#include "engine/EngineHost.h"

#if JUCE_WINDOWS
#include "platform/WaveOut_win.h"
#endif

#include <algorithm>
#include <chrono>

namespace bk {

namespace {
// O mesmo bloco máximo do app Apple (HookKeysNativeEngine.mm).
constexpr std::size_t kRenderChunkFrames = 512;
}

EngineHost::EngineHost(std::string resourcesDirectory) : resources_(std::move(resourcesDirectory)) {
  // Teclado ligado ou desligado com o app aberto: quem usa o motor escolhe de novo os aparelhos (um aparelho que
  // volta pode ter outro identificador) e as entradas reabrem.
  devices_.addChangeListener(this);
  midiDeviceList_ = juce::MidiDeviceListConnection::make([this] {
    if (midiDevicesChanged) midiDevicesChanged();
    else refreshMidiInputs();
  });
}

EngineHost::~EngineHost() {
  midiDeviceList_ = {};
  devices_.removeChangeListener(this);
  stop();
}

int EngineHost::bufferFrames() const noexcept {
  if (auto* device = devices_.getCurrentAudioDevice()) return device->getCurrentBufferSizeSamples();
  return 0;
}

bool EngineHost::loadFactoryBanks(hook_keys::NativeEngineRuntime& runtime) {
  for (int index = 0; index < 9; ++index) {
    const auto path = resources_ + "/hook-b3/drawbar-" + std::to_string(index) + ".sf2";
    if (!runtime.registerOrganVoice(static_cast<std::size_t>(index), path.c_str())) {
      lastError_ = "banco SF2 do drawbar " + std::to_string(index + 1) + " do Organ ausente ou inválido";
      return false;
    }
  }
  // Felt: o SF2 fixo do feltro (o ReleaseNoise.sf2 vem da mesma pasta). Sem ele só o Felt fica mudo.
  const auto felt = resources_ + "/felt/Felt.sf2";
  if (!runtime.loadFeltSoundFont(felt.c_str())) juce::Logger::writeToLog("[Bronze] SF2 do Felt ausente ou inválido");
  for (int index = 0; index < 2; ++index) {
    const auto path = resources_ + "/pads/pads-" + std::to_string(index + 1) + ".sf2";
    if (!runtime.loadPadBank(static_cast<std::size_t>(index), path.c_str())) {
      lastError_ = "banco SF2 do Pad " + std::to_string(index + 1) + " ausente ou inválido";
      return false;
    }
  }
  return true;
}

namespace {

std::pair<juce::String, juce::String> splitOutput(const std::string& id) {
  const auto text = juce::String(id);
  const int tab = text.indexOfChar('\t');
  if (tab < 0) return {{}, {}};
  return {text.substring(0, tab), text.substring(tab + 1)};
}

/// Nome do driver no menu.
std::string driverTitle(const juce::String& type) {
  if (type == "Windows Audio") return "WASAPI";
  if (type == "Windows Audio (Low Latency Mode)") return "WASAPI \xc2\xb7 baixa lat\xc3\xaancia";
  if (type == "Windows Audio (Exclusive Mode)") return "WASAPI \xc2\xb7 exclusivo";
  return type.toStdString();
}

}  // namespace

void EngineHost::Devices::createAudioDeviceTypes(juce::OwnedArray<juce::AudioIODeviceType>& types) {
  juce::AudioDeviceManager::createAudioDeviceTypes(types);
#if JUCE_WINDOWS
  types.add(createWaveOutDeviceType().release());
#endif
}

bool EngineHost::openOutput(const std::string& outputId, int bufferFrames, double requestedSampleRate) {
  auto [type, name] = splitOutput(outputId);
  const auto& types = devices_.getAvailableDeviceTypes();
  // Sem escolha: o driver principal do sistema (o primeiro da lista), não o último que foi tentado.
  if (type.isEmpty() && !types.isEmpty()) type = types.getFirst()->getTypeName();
  juce::AudioIODeviceType* driver = nullptr;
  for (auto* candidate : types) if (candidate->getTypeName() == type) driver = candidate;
  if (driver != nullptr) driver->scanForDevices();
  // Driver sem aparelho (ASIO sem placa instalada): o som que está tocando não é interrompido.
  if (driver == nullptr || driver->getDeviceNames(false).isEmpty()) {
    lastError_ = "Nenhum dispositivo de sa\xc3\xad" "da no driver " + driverTitle(type);
    return false;
  }
  const bool chosenDriver = name.isEmpty() && !outputId.empty();
  if (devices_.getCurrentAudioDeviceType() != type) devices_.setCurrentAudioDeviceType(type, true);
  juce::AudioDeviceManager::AudioDeviceSetup setup;
  devices_.getAudioDeviceSetup(setup);
  if (name.isEmpty()) {
    if (auto* current = devices_.getCurrentDeviceTypeObject()) {
      current->scanForDevices();
      const auto names = current->getDeviceNames(false);
      const int index = current->getDefaultDeviceIndex(false);
      if (names.size() > 0) name = names[juce::jlimit(0, names.size() - 1, index)];
    }
  }
  if (name.isNotEmpty()) setup.outputDeviceName = name;
  setup.inputDeviceName = {};
  setup.useDefaultInputChannels = false;
  setup.inputChannels.clear();
  setup.useDefaultOutputChannels = true;
  setup.bufferSize = std::clamp(bufferFrames, 64, 1024);
  // O DirectSound do JUCE dispara com blocos muito pequenos (64 rodava 7 vezes mais rápido que o normal).
  if (type == "DirectSound") setup.bufferSize = std::max(256, setup.bufferSize);
  setup.sampleRate = std::abs(requestedSampleRate - 44100.0) < 1 ? 44100.0 : 48000.0;
  const auto error = devices_.setAudioDeviceSetup(setup, true);
  if (error.isNotEmpty() || devices_.getCurrentAudioDevice() == nullptr) {
    lastError_ = error.isNotEmpty() ? error.toStdString() : "nenhuma saída de áudio disponível";
    return false;
  }
  // Trocou só o driver: guarda também o aparelho que abriu.
  currentOutput_ = chosenDriver ? (type + "\t" + name).toStdString() : outputId;
  return true;
}

bool EngineHost::buildRuntime(double rate) {
  auto runtime = std::make_unique<hook_keys::NativeEngineRuntime>(rate, kRenderChunkFrames);
  runtime->setMidiInputEnabled(false);
  if (!loadFactoryBanks(*runtime)) return false;
  sampleRate_ = rate;
  std::scoped_lock lock(runtimeMutex_);
  runtime_ = std::move(runtime);
  active_.store(runtime_.get(), std::memory_order_release);
  return true;
}

bool EngineHost::start(int bufferFrames, double requestedSampleRate, const std::string& outputId) {
  lastError_.clear();
  // Até 32 saídas: as Saídas do Settings mandam cada parte (Módulos, Playlist, Pads…) para um par.
  const auto error = devices_.initialise(0, 32, nullptr, true);
  if (error.isNotEmpty()) {
    lastError_ = error.toStdString();
    return false;
  }
  if (!openOutput(outputId, bufferFrames, requestedSampleRate) && (outputId.empty() || !openOutput({}, bufferFrames, requestedSampleRate)))
    return false;
  auto* device = devices_.getCurrentAudioDevice();
  if (!buildRuntime(device->getCurrentSampleRate() > 0 ? device->getCurrentSampleRate() : 48000.0)) return false;
  devices_.addAudioCallback(this);
  refreshMidiInputs();
  return true;
}

std::vector<AudioDriver> EngineHost::audioDrivers() {
  std::vector<AudioDriver> drivers;
  for (auto* type : devices_.getAvailableDeviceTypes()) drivers.push_back({type->getTypeName().toStdString(), driverTitle(type->getTypeName())});
  return drivers;
}

std::vector<AudioOutput> EngineHost::audioOutputs() {
  std::vector<AudioOutput> outputs;
  auto* type = devices_.getCurrentDeviceTypeObject();
  if (type == nullptr) return outputs;
  type->scanForDevices();
  for (const auto& name : type->getDeviceNames(false)) {
    AudioOutput output;
    output.id = (type->getTypeName() + "\t" + name).toStdString();
    output.name = name.toStdString();
    outputs.push_back(std::move(output));
  }
  return outputs;
}

bool EngineHost::hasDriverPanel() const {
  auto* device = devices_.getCurrentAudioDevice();
  return device != nullptr && device->hasControlPanel();
}

void EngineHost::openDriverPanel() {
  auto* device = devices_.getCurrentAudioDevice();
  if (device == nullptr || !device->hasControlPanel()) return;
  // true = algo pode ter mudado no painel: a placa reabre com o que ficou nele.
  if (device->showControlPanel()) {
    devices_.closeAudioDevice();
    devices_.restartLastAudioDevice();
  }
}

EngineHost::AudioChange EngineHost::followDeviceRate() {
  auto* device = devices_.getCurrentAudioDevice();
  if (runtime_ == nullptr || device == nullptr || !device->isOpen()) return AudioChange::kept;
  const double rate = device->getCurrentSampleRate();
  return rate > 0 && std::abs(rate - sampleRate_) >= 1 ? adoptDeviceRate(rate) : AudioChange::kept;
}

std::string EngineHost::currentAudioOutputName() const {
  if (auto* device = devices_.getCurrentAudioDevice()) return device->getName().toStdString();
  return {};
}

int EngineHost::outputChannels() const {
  if (auto* device = devices_.getCurrentAudioDevice()) return std::max(1, device->getActiveOutputChannels().countNumberOfSetBits());
  return 2;
}

EngineHost::AudioChange EngineHost::configureAudio(const std::string& outputId, int bufferFrames, double requestedSampleRate) {
  lastError_.clear();
  const auto previous = currentOutput_;
  // A voz sai do motor antes da troca e volta já com o buffer e a taxa novos.
  voice_.close();
  if (!openOutput(outputId, bufferFrames, requestedSampleRate)) {
    // Volta para a saída que estava funcionando.
    const auto error = lastError_;
    openOutput(previous, bufferFrames, sampleRate_);
    lastError_ = error;
    openVoice();
    return AudioChange::failed;
  }
  auto* device = devices_.getCurrentAudioDevice();
  const double rate = device->getCurrentSampleRate() > 0 ? device->getCurrentSampleRate() : 48000.0;
  if (runtime_ && std::abs(rate - sampleRate_) < 1) {
    openVoice();
    return AudioChange::kept;
  }
  return adoptDeviceRate(rate);
}

EngineHost::AudioChange EngineHost::adoptDeviceRate(double rate) {
  voice_.close();
  // O motor nasce numa taxa só: com outra, ele é refeito (sem o callback no meio).
  devices_.removeAudioCallback(this);
  active_.store(nullptr, std::memory_order_release);
  {
    std::scoped_lock lock(runtimeMutex_);
    runtime_.reset();
  }
  const bool built = buildRuntime(rate);
  devices_.addAudioCallback(this);
  openVoice();
  return built ? AudioChange::rebuilt : AudioChange::failed;
}

void EngineHost::stop() {
  voiceEnabled_ = false;
  voice_.close();
  devices_.removeAudioCallback(this);
  for (auto& input : inputs_) input->stop();
  inputs_.clear();
  active_.store(nullptr, std::memory_order_release);
  devices_.closeAudioDevice();
  std::scoped_lock lock(runtimeMutex_);
  runtime_.reset();
}

// MARK: entrada de voz

namespace {

/// A captura usa só o tipo principal do sistema: um ASIO aberto na saída não divide a placa.
juce::AudioIODeviceType* voiceType(juce::AudioDeviceManager& devices) {
  for (auto* type : devices.getAvailableDeviceTypes()) {
#if JUCE_WINDOWS
    if (type->getTypeName() != "Windows Audio") continue;
#endif
    return type;
  }
  return nullptr;
}

/// O aparelho escolhido, ou o padrão do sistema quando ele não está ligado.
juce::String voiceTarget(juce::AudioIODeviceType& type, const std::string& id) {
  const auto names = type.getDeviceNames(true);
  const auto name = splitOutput(id).second;
  if (name.isNotEmpty() && names.contains(name)) return name;
  if (names.isEmpty()) return {};
  return names[juce::jlimit(0, names.size() - 1, type.getDefaultDeviceIndex(true))];
}

}  // namespace

std::vector<AudioInput> EngineHost::audioInputs() {
  std::vector<AudioInput> inputs{{{}, "Padr\xC3\xA3o do sistema", 1}};
  auto* type = voiceType(devices_);
  if (type == nullptr) return inputs;
  type->scanForDevices();
  const auto standard = voiceTarget(*type, {});
  for (const auto& name : type->getDeviceNames(true)) {
    AudioInput input;
    input.id = (type->getTypeName() + "\t" + name).toStdString();
    input.name = name.toStdString();
    if (std::unique_ptr<juce::AudioIODevice> probe{type->createDevice({}, name)})
      input.channels = std::clamp(probe->getInputChannelNames().size(), 1, 32);
    if (name == standard) inputs.front().channels = input.channels;
    inputs.push_back(std::move(input));
  }
  return inputs;
}

void EngineHost::setVoiceDevice(const std::string& inputId, int channel) {
  voice_.setChannel(channel);
  if (voiceDevice_ == inputId) return;
  voiceDevice_ = inputId;
  openVoice();
}

void EngineHost::setVoiceCapture(bool enabled) {
  if (voiceEnabled_ == enabled) return;
  voiceEnabled_ = enabled;
  if (!enabled) { voice_.close(); return; }
  if (auto* type = voiceType(devices_)) type->scanForDevices();
  openVoice();
}

void EngineHost::openVoice() {
  voice_.close();
  // Sem entrada agora: tenta de novo daqui a 2 s, ou assim que um aparelho for ligado.
  voiceCheckAt_ = juce::Time::getMillisecondCounterHiRes() + 2000;
  if (!voiceEnabled_ || runtime_ == nullptr) return;
  auto* type = voiceType(devices_);
  if (type == nullptr) return;
  (void)voice_.open(*type, voiceTarget(*type, voiceDevice_), runtime_->voiceInput(), sampleRate_, std::max(64, bufferFrames()));
}

void EngineHost::refreshVoice() {
  if (!voiceEnabled_) return;
  if (voice_.broken()) { openVoice(); return; }
  const double now = juce::Time::getMillisecondCounterHiRes();
  if (now < voiceCheckAt_) return;
  voiceCheckAt_ = now + 2000;
  auto* type = voiceType(devices_);
  if (type != nullptr && (!voice_.isOpen() || voice_.name() != voiceTarget(*type, voiceDevice_))) openVoice();
}

void EngineHost::withRuntime(const std::function<void(hook_keys::NativeEngineRuntime&)>& work) {
  std::scoped_lock lock(runtimeMutex_);
  if (runtime_) work(*runtime_);
}

void EngineHost::audioDeviceAboutToStart(juce::AudioIODevice* device) {
  const int block = std::max(1, device->getCurrentBufferSizeSamples());
  interleaved_.assign(static_cast<std::size_t>(std::max(block, static_cast<int>(kRenderChunkFrames))) * 32, 0.0f);
  callbackBudget_ = block / std::max(1.0, device->getCurrentSampleRate());
}

void EngineHost::audioDeviceStopped() {}

void EngineHost::audioDeviceIOCallbackWithContext(const float* const*, int, float* const* output, int outputChannels,
                                                  int frames, const juce::AudioIODeviceCallbackContext&) {
  const auto started = std::chrono::steady_clock::now();
  auto* runtime = active_.load(std::memory_order_acquire);
  if (runtime == nullptr || outputChannels <= 0) {
    for (int channel = 0; channel < outputChannels; ++channel)
      if (output[channel] != nullptr) std::fill_n(output[channel], frames, 0.0f);
    return;
  }
  const int channels = std::min(outputChannels, 32);
  int offset = 0;
  while (offset < frames) {
    const int chunk = std::min(frames - offset, static_cast<int>(kRenderChunkFrames));
    if (channels == 2 && output[0] != nullptr && output[1] != nullptr) {
      runtime->render(output[0] + offset, output[1] + offset, static_cast<std::size_t>(chunk));
    } else {
      runtime->renderInterleaved(interleaved_.data(), static_cast<std::size_t>(chunk), static_cast<std::size_t>(channels));
      for (int channel = 0; channel < outputChannels; ++channel) {
        if (output[channel] == nullptr) continue;
        float* destination = output[channel] + offset;
        if (channel >= channels) { std::fill_n(destination, chunk, 0.0f); continue; }
        for (int frame = 0; frame < chunk; ++frame) destination[frame] = interleaved_[static_cast<std::size_t>(frame * channels + channel)];
      }
    }
    offset += chunk;
  }
  if (callbackBudget_ > 0) {
    const double spent = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    const float load = static_cast<float>(spent / callbackBudget_);
    const float previous = audioLoad_.load(std::memory_order_relaxed);
    audioLoad_.store(previous + (load - previous) * 0.1f, std::memory_order_relaxed);
  }
}

void EngineHost::setMidiDevices(const std::array<std::string, 3>& identifiers) {
  midiSelection_ = identifiers;
  refreshMidiInputs();
}

void EngineHost::refreshMidiInputs() {
  for (auto& input : inputs_) input->stop();
  inputs_.clear();
  const bool anySelected = std::any_of(midiSelection_.begin(), midiSelection_.end(), [](const std::string& id) { return !id.empty(); });
  for (const auto& info : juce::MidiInput::getAvailableDevices()) {
    const auto identifier = info.identifier.toStdString();
    const bool selected = !anySelected ||
        std::find(midiSelection_.begin(), midiSelection_.end(), identifier) != midiSelection_.end();
    if (!selected) continue;
    if (auto input = juce::MidiInput::openDevice(info.identifier, this)) {
      input->start();
      inputs_.push_back(std::move(input));
    }
  }
}

void EngineHost::handleIncomingMidiMessage(juce::MidiInput* source, const juce::MidiMessage& message) {
  if (message.getRawDataSize() < 1) return;
  const auto* data = message.getRawData();
  const std::uint8_t status = data[0];
  if (status < 0x80 || status >= 0xf0) return;
  const std::uint8_t data1 = message.getRawDataSize() > 1 ? (data[1] & 0x7f) : 0;
  const std::uint8_t data2 = message.getRawDataSize() > 2 ? (data[2] & 0x7f) : 0;
  const auto identifier = source != nullptr ? source->getIdentifier().toStdString() : std::string();
  std::uint8_t slot = 0;
  for (std::uint8_t index = 0; index < 3; ++index) {
    if (!midiSelection_[index].empty() && midiSelection_[index] == identifier) { slot = index; break; }
  }
  const bool blocked = (status & 0xf0) == 0x90 && noteBlocked(identifier, (status & 0x0f) + 1, data1, data2);
  auto* runtime = active_.load(std::memory_order_acquire);
  if (!blocked && runtime != nullptr) (void)runtime->sendMidi(slot, status, data1, data2);
  // Bronze Drummer: a batida sai já aqui; a tela só acende a peça depois. Nota do Learn Note não toca.
  const int type = status & 0xf0;
  if (!blocked && (type == 0x90 || type == 0x80)) drummer_.note(runtime, (status & 0x0f) + 1, data1, type == 0x90 ? data2 : 0);
  else if (type == 0xB0) drummer_.control(runtime, (status & 0x0f) + 1, data1, data2);
  std::scoped_lock lock(midiMutex_);
  if (midiQueue_.size() < 4096) midiQueue_.push_back({slot, status, data1, data2, identifier, blocked});
}

void EngineHost::setBlockedNotes(std::set<std::string> keys, bool learning) {
  {
    std::scoped_lock lock(blockedMutex_);
    blockedNotes_ = std::move(keys);
  }
  noteLearnBlocking_.store(learning, std::memory_order_release);
}

bool EngineHost::noteBlocked(const std::string& device, int channel, int note, int velocity) {
  if (velocity <= 0 || channel == 10) return false;
  if (noteLearnBlocking_.load(std::memory_order_acquire)) return true;
  std::scoped_lock lock(blockedMutex_);
  if (blockedNotes_.empty()) return false;
  const std::string tail = "|" + std::to_string(channel) + "|" + std::to_string(note);
  const std::string any = "|0|" + std::to_string(note);
  return blockedNotes_.count(device + tail) || blockedNotes_.count(tail) || blockedNotes_.count(device + any) || blockedNotes_.count(any);
}

void EngineHost::drainMidi(const std::function<void(const MidiEvent&)>& handler) {
  std::vector<MidiEvent> events;
  {
    std::scoped_lock lock(midiMutex_);
    events.swap(midiQueue_);
  }
  for (const auto& event : events) handler(event);
}

bool EngineHost::sendMidi(std::uint8_t slot, std::uint8_t status, std::uint8_t data1, std::uint8_t data2) {
  auto* runtime = active_.load(std::memory_order_acquire);
  return runtime != nullptr && runtime->sendMidi(slot, status, data1, data2);
}

}  // namespace bk
