#pragma once

// Áudio e MIDI do Bronze Keys desktop: o JUCE abre a placa e as entradas MIDI e chama o
// mesmo motor C++ do iPad/Mac (NativeEngineRuntime). A interface nunca toca no callback.

#include <juce_audio_devices/juce_audio_devices.h>

#include "engine/DrummerRealtime.h"
#include "engine/VoiceInput.h"
#include "hook_keys/NativeEngineRuntime.hpp"

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace bk {

struct MidiEvent {
  std::uint8_t slot = 0;
  std::uint8_t status = 0;
  std::uint8_t data1 = 0;
  std::uint8_t data2 = 0;
  std::string device;
  bool blocked = false;  // Modo Learn Note: a nota do preset não foi ao motor
};

struct AudioOutput {
  std::string id;    // tipo + "\t" + nome do aparelho ("" = saída padrão)
  std::string name;  // o que aparece no menu
};

/// Driver de áudio do sistema (no Windows: WASAPI, ASIO, DirectSound e WaveOut; no Mac só o CoreAudio).
struct AudioDriver {
  std::string id;    // o tipo do JUCE
  std::string name;  // o que aparece no menu
};

struct AudioInput {
  std::string id;    // tipo + "\t" + nome do aparelho ("" = entrada padrão)
  std::string name;
  int channels = 1;
};

class EngineHost final : private juce::AudioIODeviceCallback, private juce::MidiInputCallback, private juce::ChangeListener {
public:
  explicit EngineHost(std::string resourcesDirectory);
  ~EngineHost() override;

  /// Abre a saída de áudio (a salva, ou a padrão do sistema) e cria o motor na taxa dela.
  bool start(int bufferFrames, double sampleRate, const std::string& outputId = {});
  enum class AudioChange { failed, kept, rebuilt };
  std::vector<AudioDriver> audioDrivers();
  [[nodiscard]] std::string currentAudioDriver() const { return devices_.getCurrentAudioDeviceType().toStdString(); }
  /// Saídas de áudio do driver em uso.
  std::vector<AudioOutput> audioOutputs();
  /// Painel do próprio driver (ASIO): buffer e taxa da placa costumam ficar nele.
  [[nodiscard]] bool hasDriverPanel() const;
  void openDriverPanel();
  /// A placa mudou de taxa por fora (painel do ASIO, outro programa): refaz o motor na taxa nova.
  AudioChange followDeviceRate();
  [[nodiscard]] const std::string& currentAudioOutput() const noexcept { return currentOutput_; }
  [[nodiscard]] std::string currentAudioOutputName() const;
  [[nodiscard]] int outputChannels() const;
  /// Troca a saída, o buffer ou a taxa. Com outra taxa o motor é refeito (rebuilt): quem chama
  /// manda a sessão de novo para ele.
  AudioChange configureAudio(const std::string& outputId, int bufferFrames, double sampleRate);
  void stop();

  /// Entrada de voz do Vocoder: a lista (com "Padrão do sistema" na frente) e o aparelho e canal escolhidos (-1 = todos).
  std::vector<AudioInput> audioInputs();
  void setVoiceDevice(const std::string& inputId, int channel);
  /// Abre ou fecha a captura; aparelho ligado, desligado ou trocado depois disso reabre sozinho.
  void setVoiceCapture(bool enabled);
  void setVoiceIsolation(bool enabled) { voice_.setIsolation(enabled); }
  [[nodiscard]] bool voiceOpen() const noexcept { return voice_.isOpen(); }
  /// Confere a captura (chamado a 30 Hz pela interface).
  void refreshVoice();
  [[nodiscard]] hook_keys::NativeEngineRuntime* runtime() const noexcept { return runtime_.get(); }
  [[nodiscard]] const std::string& lastError() const noexcept { return lastError_; }
  [[nodiscard]] double sampleRate() const noexcept { return sampleRate_; }
  [[nodiscard]] int bufferFrames() const noexcept;
  [[nodiscard]] juce::AudioDeviceManager& devices() noexcept { return devices_; }

  /// MIDI: abre as entradas escolhidas para os slots MIDI 1 a 3 (vazio = todas no MIDI 1).
  void setMidiDevices(const std::array<std::string, 3>& identifiers);
  void refreshMidiInputs();
  /// Um teclado MIDI entrou ou saiu do computador: quem usa o motor chama setMidiDevices de novo (sem isto, só reabre).
  std::function<void()> midiDevicesChanged;
  juce::Array<juce::MidiDeviceInfo> availableMidiInputs() const { return juce::MidiInput::getAvailableDevices(); }
  /// Eventos MIDI que já tocaram no motor, entregues na thread da interface (Learn, display de acordes).
  void drainMidi(const std::function<void(const MidiEvent&)>& handler);
  /// Nota do teclado da tela (ou de outro controle da interface) para o motor.
  bool sendMidi(std::uint8_t slot, std::uint8_t status, std::uint8_t data1, std::uint8_t data2);

  /// Modo Learn Note: notas ("entrada|canal|nota", canal 0 = qualquer) que só trocam o preset; com `learning`,
  /// todas as notas fora do canal 10 ficam fora do motor enquanto o Learn do preset está aberto.
  void setBlockedNotes(std::set<std::string> keys, bool learning);

  /// Carga do callback (0..1) para o medidor de CPU.
  [[nodiscard]] float audioLoad() const noexcept { return audioLoad_.load(std::memory_order_relaxed); }
  [[nodiscard]] const std::string& resources() const noexcept { return resources_; }

  /// Bronze Drummer: as peças mapeadas tocam já na thread do MIDI (o retrato vem do AppModel).
  [[nodiscard]] DrummerRealtime& drummer() noexcept { return drummer_; }
  /// Trabalho fora da tela que usa o motor (carregar as peças do Drummer): o motor não é refeito no meio.
  void withRuntime(const std::function<void(hook_keys::NativeEngineRuntime&)>& work);

private:
  bool loadFactoryBanks(hook_keys::NativeEngineRuntime& runtime);
  bool openOutput(const std::string& outputId, int bufferFrames, double sampleRate);
  bool buildRuntime(double sampleRate);
  AudioChange adoptDeviceRate(double rate);
  void openVoice();
  void changeListenerCallback(juce::ChangeBroadcaster*) override { voiceCheckAt_ = 0; }
  void audioDeviceIOCallbackWithContext(const float* const* input, int inputChannels, float* const* output,
                                        int outputChannels, int frames, const juce::AudioIODeviceCallbackContext&) override;
  void audioDeviceAboutToStart(juce::AudioIODevice* device) override;
  void audioDeviceStopped() override;
  void handleIncomingMidiMessage(juce::MidiInput* source, const juce::MidiMessage& message) override;

  std::string resources_;
  std::string lastError_;
  std::string currentOutput_;
  /// Os tipos do JUCE e, no Windows, também o WaveOut.
  struct Devices final : juce::AudioDeviceManager {
    void createAudioDeviceTypes(juce::OwnedArray<juce::AudioIODeviceType>& types) override;
  };
  Devices devices_;
  std::unique_ptr<hook_keys::NativeEngineRuntime> runtime_;
  std::atomic<hook_keys::NativeEngineRuntime*> active_{nullptr};
  double sampleRate_ = 48000;
  std::vector<float> interleaved_;
  std::atomic<float> audioLoad_{0};
  double callbackBudget_ = 0;

  VoiceInput voice_;
  bool voiceEnabled_ = false;
  std::string voiceDevice_;
  double voiceCheckAt_ = 0;

  std::vector<std::unique_ptr<juce::MidiInput>> inputs_;
  std::array<std::string, 3> midiSelection_;
  std::mutex midiMutex_;
  std::vector<MidiEvent> midiQueue_;
  std::mutex blockedMutex_;
  std::set<std::string> blockedNotes_;
  std::atomic<bool> noteLearnBlocking_{false};
  DrummerRealtime drummer_;
  std::mutex runtimeMutex_;
  bool noteBlocked(const std::string& device, int channel, int note, int velocity);
  // Por último: é a primeira coisa a sair, antes das entradas e do motor.
  juce::MidiDeviceListConnection midiDeviceList_;
};

}  // namespace bk
