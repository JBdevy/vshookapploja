#import "HookKeysNativeEngine.h"
#include "HookKeysHostedRender.h"

#import <AVFoundation/AVFoundation.h>
#import <AudioToolbox/AudioToolbox.h>
#import <CoreMIDI/CoreMIDI.h>
#if TARGET_OS_MACCATALYST
#import <CoreAudio/CoreAudio.h>
#endif

#include "hook_keys/NativeEngineRuntime.hpp"
extern "C" {
#include "../../../native-engine/third_party/lame/lame.h"
}

#if TARGET_OS_IOS && !TARGET_OS_MACCATALYST
#import <UIKit/UIKit.h>
#endif

// iPhone mostra 4 módulos + Organ + Synth; iPad e Mac mostram os 10.
static void HKChooseModuleSet(void) {
#if TARGET_OS_IOS && !TARGET_OS_MACCATALYST
  hook_keys::setTenModulePlayer(UIDevice.currentDevice.userInterfaceIdiom != UIUserInterfaceIdiomPhone);
#endif
}

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <exception>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace {

#if TARGET_OS_MACCATALYST
// Prefer the output unit device. Catalyst RemoteIO follows the system output
// but does not expose CurrentDevice; query that route through Core Audio.
AudioDeviceID outputDevice(AVAudioEngine *engine) {
  AudioDeviceID device = kAudioObjectUnknown;
  UInt32 size = sizeof(device);
  AudioUnit unit = engine.outputNode.audioUnit;
  if (unit != nullptr && AudioUnitGetProperty(unit, kAudioOutputUnitProperty_CurrentDevice,
      kAudioUnitScope_Global, 0, &device, &size) == noErr && device != kAudioObjectUnknown) return device;
  AudioObjectPropertyAddress address{kAudioHardwarePropertyDefaultOutputDevice,
      kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
  size = sizeof(device);
  if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, 0, nullptr,
      &size, &device) != noErr) return kAudioObjectUnknown;
  return device;
}
UInt32 deviceBufferFrames(AVAudioEngine *engine) {
  const auto device = outputDevice(engine);
  AudioObjectPropertyAddress address{kAudioDevicePropertyBufferFrameSize,
      kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
  UInt32 frames = 0, size = sizeof(frames);
  if (device == kAudioObjectUnknown || AudioObjectGetPropertyData(device, &address,
      0, nullptr, &size, &frames) != noErr) return 0;
  return frames;
}
OSStatus setDeviceBufferFrames(AVAudioEngine *engine, NSInteger requested) {
  const auto device = outputDevice(engine);
  if (device == kAudioObjectUnknown) return kAudioHardwareBadDeviceError;
  AudioObjectPropertyAddress address{kAudioDevicePropertyBufferFrameSize,
      kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
  UInt32 frames = static_cast<UInt32>(std::clamp<NSInteger>(requested, 64, 512));
  return AudioObjectSetPropertyData(device, &address, 0, nullptr, sizeof(frames), &frames);
}
#else
bool isWiredOutput(AVAudioSessionPortDescription *port) {
  AVAudioSessionPort type = port.portType;
  return [type isEqual:AVAudioSessionPortUSBAudio] || [type isEqual:AVAudioSessionPortHeadphones]
      || [type isEqual:AVAudioSessionPortLineOut] || [type isEqual:AVAudioSessionPortHDMI]
      || [type isEqual:AVAudioSessionPortDisplayPort] || [type isEqual:AVAudioSessionPortThunderbolt]
      || [type isEqual:AVAudioSessionPortFireWire] || [type isEqual:AVAudioSessionPortPCI]
      || [type isEqual:AVAudioSessionPortAVB];
}

void requestWiredChannels(AVAudioSession *session) {
  for (AVAudioSessionPortDescription *port in session.currentRoute.outputs) {
    if (!isWiredOutput(port)) continue;
    const NSInteger channels = std::min<NSInteger>(32, session.maximumOutputNumberOfChannels);
    if (channels > 0 && session.preferredOutputNumberOfChannels != channels) {
      [session setPreferredOutputNumberOfChannels:channels error:nil];
    }
    break;
  }
}
#endif

NSString *const kBronzeSpeakerOutputId = @"bronze-builtin-speaker";
NSString *const kBronzeSpeakerDefaultsKey = @"bronze.audio.speakerOutput";

// Playback segue a última saída conectada. Para tocar no alto-falante com uma
// interface externa presente, a sessão precisa de PlayAndRecord e do override
// para o alto-falante (a entrada nunca é aberta: o motor só usa a saída).
// CAM com o microfone ligado: a entrada precisa da PlayAndRecord (a saída continua a mesma).
static BOOL gBronzeMicrophoneCapture = NO;
// Entrada escolhida no CAM (o microfone do aparelho com a placa ligada, por exemplo).
static NSString *gBronzePreferredInputUID = nil;
static BOOL gBronzeSpeakerOverrideActive = NO;
// Vocoder tocando (ou a lista de entradas aberta na tela de áudio): também precisa da entrada.
static BOOL gBronzeVoiceCapture = NO;
static BOOL gBronzeInputBrowsing = NO;
static NSString *gBronzeVoiceInputUID = nil;

static BOOL bronzeSessionNeedsInput() { return gBronzeMicrophoneCapture || gBronzeVoiceCapture || gBronzeInputBrowsing; }

// Com o CAM gravando a voz, a entrada é a que foi escolhida nele; senão, a da tela de áudio.
static NSString *bronzePreferredInputUID() {
  @synchronized([HookKeysNativeEngine class]) {
    return gBronzeMicrophoneCapture && gBronzePreferredInputUID.length ? gBronzePreferredInputUID : gBronzeVoiceInputUID;
  }
}


BOOL applyBronzeSessionCategory(AVAudioSession *session, BOOL speaker, NSError **error) {
  AVAudioSessionCategory category = AVAudioSessionCategoryPlayback;
  AVAudioSessionCategoryOptions options = AVAudioSessionCategoryOptionMixWithOthers;
  if (speaker || bronzeSessionNeedsInput()) {
    category = AVAudioSessionCategoryPlayAndRecord;
    options |= AVAudioSessionCategoryOptionDefaultToSpeaker;
    if (!speaker) options |= AVAudioSessionCategoryOptionAllowBluetoothA2DP;
  }
  // Já está assim: pedir de novo faz o iOS refazer a rota e esquecer a entrada escolhida no CAM.
  if ([session.category isEqualToString:category] && [session.mode isEqualToString:AVAudioSessionModeDefault]
      && session.categoryOptions == options) return YES;
  return [session setCategory:category mode:AVAudioSessionModeDefault options:options error:error];
}

void applyBronzeSpeakerOverride(AVAudioSession *session, BOOL speaker) {
#if !TARGET_OS_MACCATALYST
  // Só desfaz o alto-falante se ele foi pedido: o pedido à toa também refaz a rota.
  if (!speaker && !gBronzeSpeakerOverrideActive) return;
  [session overrideOutputAudioPort:speaker ? AVAudioSessionPortOverrideSpeaker : AVAudioSessionPortOverrideNone error:nil];
  gBronzeSpeakerOverrideActive = speaker;
#endif
}

// CAM com o microfone ligado: volta para a entrada escolhida se a sessão reaberta a perdeu.
void applyBronzePreferredInput(AVAudioSession *session) {
#if !TARGET_OS_MACCATALYST
  NSString *uid = bronzePreferredInputUID();
  if (!bronzeSessionNeedsInput()) return;
  if (uid.length == 0) {
    // "Padrão do sistema": solta a escolha antiga, o iOS decide.
    if (!gBronzeMicrophoneCapture && session.preferredInput != nil) [session setPreferredInput:nil error:nil];
    return;
  }
  if ([session.preferredInput.UID isEqualToString:uid]) return;
  for (AVAudioSessionPortDescription *port in session.availableInputs) {
    if ([port.UID isEqualToString:uid]) { [session setPreferredInput:port error:nil]; return; }
  }
#else
  (void)session;
#endif
}


#if TARGET_OS_MACCATALYST
UInt32 deviceChannels(AudioDeviceID device, AudioObjectPropertyScope scope) {
  AudioObjectPropertyAddress streams{kAudioDevicePropertyStreamConfiguration, scope, kAudioObjectPropertyElementMain};
  UInt32 bytes = 0;
  if (AudioObjectGetPropertyDataSize(device, &streams, 0, nullptr, &bytes) != noErr || bytes == 0) return 0;
  std::vector<std::uint8_t> storage(bytes);
  auto *buffers = reinterpret_cast<AudioBufferList *>(storage.data());
  if (AudioObjectGetPropertyData(device, &streams, 0, nullptr, &bytes, buffers) != noErr) return 0;
  UInt32 channels = 0;
  for (UInt32 i = 0; i < buffers->mNumberBuffers; ++i) channels += buffers->mBuffers[i].mNumberChannels;
  return channels;
}
NSString *deviceText(AudioDeviceID device, AudioObjectPropertySelector selector) {
  AudioObjectPropertyAddress address{selector, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
  CFStringRef value = nullptr;
  UInt32 bytes = sizeof(value);
  if (AudioObjectGetPropertyData(device, &address, 0, nullptr, &bytes, &value) != noErr || value == nullptr) return nil;
  return CFBridgingRelease(value);
}
std::vector<AudioDeviceID> audioDevices() {
  AudioObjectPropertyAddress address{kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
  UInt32 bytes = 0;
  if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &address, 0, nullptr, &bytes) != noErr) return {};
  std::vector<AudioDeviceID> devices(bytes / sizeof(AudioDeviceID));
  if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, 0, nullptr, &bytes, devices.data()) != noErr) return {};
  devices.resize(bytes / sizeof(AudioDeviceID));
  return devices;
}
// UID vazio (ou desconectado): a entrada padrão do macOS.
AudioDeviceID inputDevice(NSString *uid) {
  if (uid.length) for (const auto device : audioDevices())
    if (deviceChannels(device, kAudioDevicePropertyScopeInput) > 0 && [deviceText(device, kAudioDevicePropertyDeviceUID) isEqualToString:uid]) return device;
  AudioObjectPropertyAddress address{kAudioHardwarePropertyDefaultInputDevice, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
  AudioDeviceID device = kAudioObjectUnknown;
  UInt32 size = sizeof(device);
  if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, 0, nullptr, &size, &device) != noErr) return kAudioObjectUnknown;
  return device;
}
#endif

constexpr std::size_t kRenderChunkFrames = 512;
constexpr NSInteger kMidiSlotCount = 3;

struct MidiParser final {
  std::uint8_t runningStatus = 0;
  int firstData = -1;
};

struct AudioState final {
  std::atomic<hook_keys::NativeEngineRuntime*> activeRuntime{nullptr};
  std::atomic<bool> callbackSeen{false};
  std::shared_ptr<hook_keys::NativeEngineRuntime> runtime;
  double sampleRate = 48000.0;
  std::array<float, kRenderChunkFrames * 32> interleaved{};
};

struct HostedMidiEvent final {
  std::uint8_t status = 0;
  std::uint8_t data1 = 0;
  std::uint8_t data2 = 0;
};

// Estado do Audio Unit que a thread de render da DAW enxerga. Vive enquanto o
// motor existir; o runtime entra e sai por um ponteiro atômico.
struct HostedBridge final {
  static constexpr std::size_t kMidiRingSize = 1024;
  std::atomic<hook_keys::NativeEngineRuntime*> runtime{nullptr};
  std::atomic<bool> rendering{false};
  std::atomic<double> hostTempo{0.0};
  double appliedTempo = 0.0;
  // Cópia do MIDI para a interface (teclado, MIDI Learn, troca de preset):
  // escrita pela thread de render, lida pela thread principal.
  std::array<HostedMidiEvent, kMidiRingSize> midiRing{};
  std::atomic<std::size_t> midiWrite{0};
  std::atomic<std::size_t> midiRead{0};

  void pushMidi(const HostedMidiEvent &event) noexcept {
    const auto write = midiWrite.load(std::memory_order_relaxed);
    const auto next = (write + 1) % kMidiRingSize;
    if (next == midiRead.load(std::memory_order_acquire)) return;
    midiRing[write] = event;
    midiWrite.store(next, std::memory_order_release);
  }

  bool popMidi(HostedMidiEvent &event) noexcept {
    const auto read = midiRead.load(std::memory_order_relaxed);
    if (read == midiWrite.load(std::memory_order_acquire)) return false;
    event = midiRing[read];
    midiRead.store((read + 1) % kMidiRingSize, std::memory_order_release);
    return true;
  }

  // Desliga o runtime da thread de render e espera o bloco em andamento
  // terminar. Ordem sequencial: ou o render vê nullptr, ou aqui se vê rendering.
  void detachRuntime() noexcept {
    runtime.store(nullptr);
    while (rendering.load()) std::this_thread::yield();
  }
};

inline std::uint8_t outputStart(bool hosted, NSInteger channelStart) {
  return hosted ? 0 : static_cast<std::uint8_t>(std::clamp<NSInteger>(channelStart, 0, 31));
}

inline std::uint8_t outputCount(bool hosted, NSInteger channelCount) {
  return hosted || channelCount != 1 ? 2 : 1;
}

// Formatos possíveis do gerador para uma saída de `channels` canais, do melhor
// para o de reserva. Acima de estéreo o primeiro é o próprio formato da placa:
// com formato idêntico o iOS não converte nada e o canal N do motor chega na
// saída N. Uma placa USB costuma informar 6 canais SEM layout (0x0); com um
// layout "discreto" no gerador o iOS inseria um conversor que somava L+R.
NSArray<AVAudioFormat*>* renderFormatsFor(AVAudioFormat* hardware, double sampleRate, AVAudioChannelCount channels) {
  NSMutableArray<AVAudioFormat*>* formats = [NSMutableArray array];
  if (channels <= 2) {
    AVAudioFormat* stereo = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:sampleRate channels:channels];
    if (stereo != nil) [formats addObject:stereo];
    return formats;
  }
  if (hardware != nil && hardware.channelCount == channels && std::abs(hardware.sampleRate - sampleRate) < 1.0 &&
      hardware.commonFormat == AVAudioPCMFormatFloat32 && !hardware.isInterleaved) {
    [formats addObject:hardware];
  }
  // initStandardFormatWithSampleRate:channels: devolve nil acima de 2 canais:
  // as reservas levam o layout da placa (se houver) ou canais discretos.
  AVAudioChannelLayout* layout = hardware.channelLayout;
  if (layout != nil && layout.channelCount == channels) {
    AVAudioFormat* format = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:sampleRate channelLayout:layout];
    if (format != nil) [formats addObject:format];
  }
  AVAudioChannelLayout* discrete = [[AVAudioChannelLayout alloc]
      initWithLayoutTag:(kAudioChannelLayoutTag_DiscreteInOrder | channels)];
  AVAudioFormat* discreteFormat = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:sampleRate channelLayout:discrete];
  if (discreteFormat != nil) [formats addObject:discreteFormat];
  return formats;
}

// Gerador que puxa o DSP do runtime compartilhado. Recriar o nó (troca de
// placa) reaproveita o mesmo estado: os timbres carregados continuam no motor.
AVAudioSourceNode* makeSourceNode(AVAudioFormat* format, std::shared_ptr<AudioState> state) {
  return [[AVAudioSourceNode alloc] initWithFormat:format renderBlock:^OSStatus(
      BOOL *isSilence, const AudioTimeStamp *, AVAudioFrameCount frameCount, AudioBufferList *outputData) {
    auto *runtime = state->activeRuntime.load(std::memory_order_acquire);
    if (isSilence) *isSilence = runtime == nullptr ? YES : NO;
    if (outputData == nullptr) return noErr;
    for (UInt32 buffer = 0; buffer < outputData->mNumberBuffers; ++buffer) {
      if (outputData->mBuffers[buffer].mData != nullptr) {
        std::fill_n(static_cast<float *>(outputData->mBuffers[buffer].mData),
                    outputData->mBuffers[buffer].mDataByteSize / sizeof(float), 0.0f);
      }
    }
    if (runtime == nullptr) return noErr;
    state->callbackSeen.store(true, std::memory_order_release);
    std::size_t channelCount = 0;
    for (UInt32 bufferIndex = 0; bufferIndex < outputData->mNumberBuffers; ++bufferIndex) {
      channelCount += std::max<UInt32>(1, outputData->mBuffers[bufferIndex].mNumberChannels);
    }
    channelCount = std::clamp<std::size_t>(channelCount, 1, 32);
    std::size_t offset = 0;
    while (offset < frameCount) {
      const auto frames = std::min(kRenderChunkFrames, static_cast<std::size_t>(frameCount) - offset);
      runtime->renderInterleaved(state->interleaved.data(), frames, channelCount);
      std::size_t firstChannel = 0;
      for (UInt32 bufferIndex = 0; bufferIndex < outputData->mNumberBuffers; ++bufferIndex) {
        auto &buffer = outputData->mBuffers[bufferIndex];
        auto *samples = static_cast<float *>(buffer.mData);
        const std::size_t bufferChannels = std::max<UInt32>(1, buffer.mNumberChannels);
        if (samples != nullptr) {
          for (std::size_t frame = 0; frame < frames; ++frame) {
            for (std::size_t localChannel = 0; localChannel < bufferChannels; ++localChannel) {
              const auto sourceChannel = firstChannel + localChannel;
              if (sourceChannel < channelCount) {
                samples[(offset + frame) * bufferChannels + localChannel] =
                    state->interleaved[frame * channelCount + sourceChannel];
              }
            }
          }
        }
        firstChannel += bufferChannels;
      }
      offset += frames;
    }
    return noErr;
  }];
}

NSString* endpointId(MIDIEndpointRef endpoint) {
  SInt32 value = 0;
  if (MIDIObjectGetIntegerProperty(endpoint, kMIDIPropertyUniqueID, &value) != noErr) return @"";
  return [NSString stringWithFormat:@"%d", static_cast<int>(value)];
}

NSString* endpointName(MIDIEndpointRef endpoint) {
  CFStringRef value = nullptr;
  if (MIDIObjectGetStringProperty(endpoint, kMIDIPropertyDisplayName, &value) != noErr || value == nullptr) {
    return @"Controlador MIDI";
  }
  return CFBridgingRelease(value);
}

// ExtAudioFile decodifica MP3, AAC/M4A, WAV, AIFF, CAF e FLAC e já converte
// para a taxa do motor. Só a thread de leitura do player e o controle o usam,
// sempre sob a trava do player.
class ExtAudioFileTrackDecoder final : public hook_keys::TrackDecoder {
public:
  static std::unique_ptr<ExtAudioFileTrackDecoder> open(NSString *path, double sampleRate) {
    ExtAudioFileRef file = nullptr;
    NSURL *url = [NSURL fileURLWithPath:path];
    if (ExtAudioFileOpenURL((__bridge CFURLRef)url, &file) != noErr || file == nullptr) return nullptr;
    AudioStreamBasicDescription fileFormat{};
    UInt32 formatSize = sizeof(fileFormat);
    SInt64 fileFrames = 0;
    UInt32 framesSize = sizeof(fileFrames);
    if (ExtAudioFileGetProperty(file, kExtAudioFileProperty_FileDataFormat, &formatSize, &fileFormat) != noErr ||
        ExtAudioFileGetProperty(file, kExtAudioFileProperty_FileLengthFrames, &framesSize, &fileFrames) != noErr ||
        fileFormat.mSampleRate <= 0 || fileFrames <= 0 || fileFormat.mChannelsPerFrame == 0) {
      ExtAudioFileDispose(file);
      return nullptr;
    }
    // Mono continua mono no conversor e vira estéreo aqui, nos dois lados.
    const UInt32 channels = fileFormat.mChannelsPerFrame == 1 ? 1 : 2;
    AudioStreamBasicDescription client{};
    client.mSampleRate = sampleRate;
    client.mFormatID = kAudioFormatLinearPCM;
    client.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked | kAudioFormatFlagsNativeEndian;
    client.mBitsPerChannel = 32;
    client.mChannelsPerFrame = channels;
    client.mFramesPerPacket = 1;
    client.mBytesPerFrame = 4 * channels;
    client.mBytesPerPacket = 4 * channels;
    if (ExtAudioFileSetProperty(file, kExtAudioFileProperty_ClientDataFormat, sizeof(client), &client) != noErr) {
      ExtAudioFileDispose(file);
      return nullptr;
    }
    return std::unique_ptr<ExtAudioFileTrackDecoder>(new ExtAudioFileTrackDecoder(
        file, sampleRate / fileFormat.mSampleRate, static_cast<std::uint64_t>(fileFrames), channels));
  }

  ~ExtAudioFileTrackDecoder() override { ExtAudioFileDispose(file_); }

  [[nodiscard]] std::uint64_t frameCount() const noexcept override {
    return static_cast<std::uint64_t>(std::llround(static_cast<double>(fileFrames_) * ratio_));
  }

  [[nodiscard]] bool seek(std::uint64_t frame) noexcept override {
    // ExtAudioFileSeek conta quadros na taxa do arquivo.
    const auto fileFrame = std::min<SInt64>(
        static_cast<SInt64>(fileFrames_), static_cast<SInt64>(std::llround(static_cast<double>(frame) / ratio_)));
    return ExtAudioFileSeek(file_, fileFrame) == noErr;
  }

  [[nodiscard]] std::size_t read(float *stereo, std::size_t frames) noexcept override {
    AudioBufferList list;
    list.mNumberBuffers = 1;
    list.mBuffers[0].mNumberChannels = channels_;
    list.mBuffers[0].mDataByteSize = static_cast<UInt32>(frames * 4 * channels_);
    list.mBuffers[0].mData = stereo;
    UInt32 count = static_cast<UInt32>(frames);
    if (ExtAudioFileRead(file_, &count, &list) != noErr) return 0;
    if (channels_ == 1) {
      for (std::size_t frame = count; frame-- > 0;) {
        stereo[frame * 2] = stereo[frame];
        stereo[frame * 2 + 1] = stereo[frame];
      }
    }
    return count;
  }

private:
  ExtAudioFileTrackDecoder(ExtAudioFileRef file, double ratio, std::uint64_t fileFrames, UInt32 channels) noexcept
      : file_(file), ratio_(ratio), fileFrames_(fileFrames), channels_(channels) {}

  ExtAudioFileRef file_;
  double ratio_;
  std::uint64_t fileFrames_;
  UInt32 channels_;
};

bool decodeEffectFile(NSString *path, double sampleRate, std::vector<float>& stereo) {
  auto decoder = ExtAudioFileTrackDecoder::open(path, sampleRate);
  if (!decoder) return false;
  const auto expectedFrames = decoder->frameCount();
  if (expectedFrames == 0 || expectedFrames > static_cast<std::uint64_t>(sampleRate * 60.0 * 20.0)) {
    return false;
  }
  try {
    stereo.assign(static_cast<std::size_t>(expectedFrames) * 2, 0.0f);
  } catch (...) {
    return false;
  }
  std::size_t decodedFrames = 0;
  while (decodedFrames < expectedFrames) {
    const auto count = decoder->read(
        stereo.data() + decodedFrames * 2,
        static_cast<std::size_t>(expectedFrames) - decodedFrames);
    if (count == 0) break;
    decodedFrames += count;
  }
  stereo.resize(decodedFrames * 2);
  return decodedFrames > 0;
}

} // namespace

#include "BronzeVoiceCapture.inc"

@interface HookKeysNativeEngine () {
  AVAudioEngine *_audioEngine;
  AVAudioSourceNode *_sourceNode;
  std::shared_ptr<AudioState> _audioState;
  std::mutex _controlMutex;
  MIDIClientRef _midiClient;
  MIDIPortRef _midiInputPort;
  std::array<MidiParser, kMidiSlotCount> _parsers;
  NSArray *_selectedDeviceIds;
  std::atomic<bool> _compatibilityMode;
  std::mutex _blockedNotesMutex;
  NSSet<NSString *> *_blockedNotes;
  std::atomic<bool> _noteLearnBlocking;
  BOOL _liteMode;
  NSInteger _requestedOutputChannels;
#if !TARGET_OS_MACCATALYST
  NSArray<NSString *> *_runningOutputUIDs;
  double _runningOutputRate;
  NSString *_wiredOutputUID;
#endif
  // Alto-falante do aparelho escolhido mesmo com interface externa conectada (só iOS).
  BOOL _speakerOutput;
  // Entrada de voz do Vocoder: aparelho aberto, canal (-1 = soma) e a conta de amostras da última conferência.
  BronzeVoiceCapture *_voiceCapture;
  NSString *_voiceDeviceUID;
  NSInteger _voiceChannel;
  BOOL _voiceIsolation;
  std::uint64_t _voiceFrames;
  NSString *_lastAudioErrorMessage;
  NSString *_startupStage;
  // Audio Unit: nulo no app.
  std::unique_ptr<HostedBridge> _hostedBridge;
  NSTimer *_hostedPump;
}
- (BOOL)startAudioWithBufferFrames:(NSInteger)bufferFrames sampleRate:(double)requestedSampleRate;
- (void)recordStartupStage:(NSString *)stage;
- (void)setAudioErrorStage:(NSString *)stage error:(nullable NSError *)error;
- (BOOL)connectSourceNodeForState:(std::shared_ptr<AudioState>)state
                    outputChannels:(AVAudioChannelCount)channels;
- (void)createMidiClient;
- (void)reconnectMidiSources;
- (void)parseMidiByte:(uint8_t)value slot:(NSInteger)slot timestamp:(uint64_t)timestamp;
- (void)dispatchMidiStatus:(uint8_t)status data1:(uint8_t)data1 data2:(uint8_t)data2
                      slot:(NSInteger)slot timestamp:(uint64_t)timestamp;
- (void)notifyMidiStatus:(uint8_t)status data1:(uint8_t)data1 data2:(uint8_t)data2 slot:(NSInteger)slot;
- (BOOL)loadFactoryBanksInto:(hook_keys::NativeEngineRuntime &)runtime;
- (void)pumpHostedEvents;
@end

namespace hook_keys_hosted {

void render(void *context, float *left, float *right, std::uint32_t frames) noexcept {
  auto *bridge = static_cast<HostedBridge *>(context);
  if (bridge == nullptr || left == nullptr || right == nullptr) return;
  bridge->rendering.store(true);
  if (auto *runtime = bridge->runtime.load()) {
    runtime->render(left, right, frames);
  } else {
    std::fill_n(left, frames, 0.0f);
    std::fill_n(right, frames, 0.0f);
  }
  bridge->rendering.store(false);
}

void midi(void *context, std::uint8_t status, std::uint8_t data1, std::uint8_t data2) noexcept {
  auto *bridge = static_cast<HostedBridge *>(context);
  if (bridge == nullptr || status < 0x80 || status >= 0xf0) return;
  bridge->rendering.store(true);
  // Notas, pedal, modulação e pitch tocam aqui mesmo; os outros CCs servem
  // ao MIDI Learn e chegam à interface pela cópia abaixo.
  if (auto *runtime = bridge->runtime.load()) (void)runtime->sendMidi(0, status, data1 & 0x7f, data2 & 0x7f, 0);
  bridge->rendering.store(false);
  bridge->pushMidi({status, static_cast<std::uint8_t>(data1 & 0x7f), static_cast<std::uint8_t>(data2 & 0x7f)});
}

void hostTempo(void *context, double bpm) noexcept {
  auto *bridge = static_cast<HostedBridge *>(context);
  if (bridge == nullptr || !std::isfinite(bpm) || bpm < 20.0 || bpm > 400.0) return;
  bridge->hostTempo.store(bpm, std::memory_order_relaxed);
}

void allNotesOff(void *context) noexcept {
  auto *bridge = static_cast<HostedBridge *>(context);
  if (bridge == nullptr) return;
  bridge->rendering.store(true);
  if (auto *runtime = bridge->runtime.load()) {
    for (std::uint8_t channel = 0; channel < 16; ++channel) {
      (void)runtime->sendMidi(0, 0xb0 | channel, 64, 0, 0);
      (void)runtime->sendMidi(0, 0xb0 | channel, 123, 0, 0);
    }
  }
  bridge->rendering.store(false);
}

} // namespace hook_keys_hosted

@implementation HookKeysNativeEngine

- (instancetype)init {
  self = [super init];
  if (self) {
    HKChooseModuleSet();
    _midiClient = 0;
    _midiInputPort = 0;
    _selectedDeviceIds = @[[NSNull null], [NSNull null], [NSNull null]];
    _compatibilityMode.store(false, std::memory_order_relaxed);
    _noteLearnBlocking.store(false, std::memory_order_relaxed);
    _liteMode = NO;
    _requestedOutputChannels = 2;
#if !TARGET_OS_MACCATALYST
    _speakerOutput = [NSUserDefaults.standardUserDefaults boolForKey:kBronzeSpeakerDefaultsKey];
#endif
    _lastAudioErrorMessage = @"";
    [self createMidiClient];
  }
  return self;
}

- (instancetype)initHosted {
  self = [super init];
  if (self) {
    HKChooseModuleSet();
    _midiClient = 0;
    _midiInputPort = 0;
    _selectedDeviceIds = @[[NSNull null], [NSNull null], [NSNull null]];
    _compatibilityMode.store(false, std::memory_order_relaxed);
    _noteLearnBlocking.store(false, std::memory_order_relaxed);
    _liteMode = NO;
    _requestedOutputChannels = 2;
    _speakerOutput = NO;
    _lastAudioErrorMessage = @"";
    _hostSampleRate = 48000.0;
    _hostedBridge = std::make_unique<HostedBridge>();
    __weak HookKeysNativeEngine *weakSelf = self;
    void (^startPump)(void) = ^{
      HookKeysNativeEngine *strongSelf = weakSelf;
      if (!strongSelf) return;
      strongSelf->_hostedPump = [NSTimer timerWithTimeInterval:1.0 / 60.0 repeats:YES block:^(NSTimer *timer) {
        HookKeysNativeEngine *engine = weakSelf;
        if (engine) [engine pumpHostedEvents];
        else [timer invalidate];
      }];
      [NSRunLoop.mainRunLoop addTimer:strongSelf->_hostedPump forMode:NSRunLoopCommonModes];
    };
    if (NSThread.isMainThread) startPump();
    else dispatch_async(dispatch_get_main_queue(), startPump);
  }
  return self;
}

- (BOOL)isHosted {
  return _hostedBridge != nullptr;
}

- (void *)hostedRenderContext {
  return _hostedBridge.get();
}

- (void)pumpHostedEvents {
  if (!_hostedBridge) return;
  HostedMidiEvent event;
  for (int count = 0; count < 512 && _hostedBridge->popMidi(event); ++count) {
    [self notifyMidiStatus:event.status data1:event.data1 data2:event.data2 slot:0];
  }
  const double tempo = _hostedBridge->hostTempo.load(std::memory_order_relaxed);
  if (tempo > 0 && std::abs(tempo - _hostedBridge->appliedTempo) > 0.005) {
    _hostedBridge->appliedTempo = tempo;
    if (self.onHostTempo) self.onHostTempo(tempo);
  }
}

- (BOOL)loadFactoryBanksInto:(hook_keys::NativeEngineRuntime &)runtime {
  NSBundle *resources = NSBundle.mainBundle;
  for (NSInteger index = 0; index < 9; ++index) {
    [self recordStartupStage:[NSString stringWithFormat:@"registrar Bronze B3 %ld/9", static_cast<long>(index + 1)]];
    NSString *name = [NSString stringWithFormat:@"drawbar-%ld", static_cast<long>(index)];
    NSString *path = [resources pathForResource:name ofType:@"sf2" inDirectory:@"hook-b3"];
    if (path.length == 0 || !runtime.registerOrganVoice(static_cast<std::size_t>(index), path.UTF8String)) {
      _lastAudioErrorMessage = [NSString stringWithFormat:
          @"banco SF2 do drawbar %ld do Organ ausente ou inválido", static_cast<long>(index + 1)];
      return NO;
    }
  }
  // Felt: o SF2 fixo do feltro. Sem ele (ex.: extensão sem o arquivo) só o botão Felt fica mudo.
  NSString *feltPath = [resources pathForResource:@"Felt" ofType:@"sf2" inDirectory:@"felt"];
  if (feltPath.length == 0 || !runtime.loadFeltSoundFont(feltPath.UTF8String)) {
    NSLog(@"[Bronze] SF2 do Felt ausente ou inválido; o Felt não vai tocar.");
  }
  for (NSInteger index = 0; index < 2; ++index) {
    [self recordStartupStage:[NSString stringWithFormat:@"carregar Pad %ld/2", static_cast<long>(index + 1)]];
    NSString *resourceName = [NSString stringWithFormat:@"pads-%ld", static_cast<long>(index + 1)];
    NSString *padPath = [resources pathForResource:resourceName ofType:@"sf2" inDirectory:@"pads"];
    if (padPath.length == 0 || !runtime.loadPadBank(static_cast<std::size_t>(index), padPath.UTF8String)) {
      _lastAudioErrorMessage = [NSString stringWithFormat:
          @"banco SF2 do Pad %ld ausente ou inválido", static_cast<long>(index + 1)];
      return NO;
    }
  }
  return YES;
}

- (void)dealloc {
  [_hostedPump invalidate];
  [self stop];
  if (_midiInputPort != 0) MIDIPortDispose(_midiInputPort);
  if (_midiClient != 0) MIDIClientDispose(_midiClient);
}

- (NSString *)lastAudioErrorMessage {
  std::scoped_lock lock(_controlMutex);
  return [_lastAudioErrorMessage copy];
}

- (void)setAudioErrorStage:(NSString *)stage error:(NSError *)error {
  NSString *detail = error.localizedDescription;
  if (detail.length == 0) detail = @"erro sem descrição fornecido pelo iOS";
  _lastAudioErrorMessage = [NSString stringWithFormat:@"%@: %@", stage, detail];
}

- (BOOL)startWithBufferFrames:(NSInteger)bufferFrames sampleRate:(double)requestedSampleRate {
  std::scoped_lock lock(_controlMutex);
  _lastAudioErrorMessage = @"";
  [self recordStartupStage:@"iniciar áudio nativo"];
  // NSError does not cover NSException raised by AVAudioEngine graph setup.
  // Keep this boundary off the realtime callback and let Swift show a retry.
  try {
    @try {
      const BOOL started = [self startAudioWithBufferFrames:bufferFrames sampleRate:requestedSampleRate];
      if (started && _hostedBridge) {
        [self recordStartupStage:@"motor do Audio Unit iniciado"];
        return YES;
      }
      if (started) {
#if !TARGET_OS_MACCATALYST
        AVAudioSession *session = AVAudioSession.sharedInstance;
        _runningOutputUIDs = [session.currentRoute.outputs valueForKey:@"UID"];
        _runningOutputRate = session.sampleRate;
        if (_wiredOutputUID && ![_runningOutputUIDs containsObject:_wiredOutputUID]) _wiredOutputUID = nil;
#endif
        [self recordStartupStage:@"áudio iniciado"];
      } else NSLog(@"[BronzeStartup] %@", _lastAudioErrorMessage);
      return started;
    } @catch (NSException *exception) {
      _lastAudioErrorMessage = [NSString stringWithFormat:@"%@: %@ — %@",
          _startupStage, exception.name, exception.reason ?: @"falha do Core Audio"];
    }
  } catch (const std::exception& exception) {
    _lastAudioErrorMessage = [NSString stringWithFormat:@"%@: falha do motor nativo (%s)",
        _startupStage, exception.what()];
  }
  NSLog(@"[BronzeStartup] %@", _lastAudioErrorMessage);
  // Do not call stop here: this scope already owns _controlMutex.
  if (_audioState) _audioState->activeRuntime.store(nullptr, std::memory_order_release);
  @try { [_audioEngine stop]; }
  @catch (NSException *exception) { NSLog(@"[BronzeStartup] Encerrar áudio: %@", exception.name); }
  _sourceNode = nil;
  _audioEngine = nil;
  _audioState.reset();
  return NO;
}

- (void)recordStartupStage:(NSString *)stage {
  _startupStage = stage;
  NSLog(@"[BronzeStartup] %@", stage);
}

// Called exclusively by startWithBufferFrames, while holding _controlMutex.
- (BOOL)startAudioWithBufferFrames:(NSInteger)bufferFrames sampleRate:(double)requestedSampleRate {
  if (_hostedBridge) {
    // A DAW é a dona do áudio: o runtime só renderiza quando ela pede.
    if (_audioState && _audioState->runtime) {
      _hostedBridge->runtime.store(_audioState->runtime.get());
      return YES;
    }
    [self recordStartupStage:@"preparar motor C++"];
    auto state = std::make_shared<AudioState>();
    state->sampleRate = _hostSampleRate > 0 ? _hostSampleRate : 48000.0;
    state->runtime = std::make_shared<hook_keys::NativeEngineRuntime>(state->sampleRate, kRenderChunkFrames);
    state->runtime->setLiteMode(_liteMode);
    state->runtime->setMidiInputEnabled(false);
    if (![self loadFactoryBanksInto:*state->runtime]) return NO;
    state->activeRuntime.store(state->runtime.get(), std::memory_order_release);
    state->callbackSeen.store(true, std::memory_order_release);
    _audioState = std::move(state);
    _hostedBridge->appliedTempo = 0.0;
    _hostedBridge->runtime.store(_audioState->runtime.get());
    return YES;
  }
  requestedSampleRate = std::abs(requestedSampleRate - 44100.0) < 1.0 ? 44100.0 : 48000.0;
  if (_audioEngine != nil && _audioState && _audioState->runtime) {
    if (_audioEngine.isRunning) return YES;
    [self recordStartupStage:@"reativar sessão de áudio"];
    NSError *restartError = nil;
    AVAudioSession *session = AVAudioSession.sharedInstance;
    // Interrupções e trocas de rota podem suspender o AVAudioEngine.
    // Reafirma a categoria antes de reabrir o stream,
    // preservando o runtime (SF2 e vozes que já estavam tocando).
    applyBronzeSessionCategory(session, _speakerOutput, nil);
    [session setPreferredSampleRate:requestedSampleRate error:nil];
    const double preferredRate = requestedSampleRate;
    // Tamanho de buffer é uma preferência, não uma condição para existir áudio.
    // Algumas rotas do iOS recusam a preferência enquanto estão sendo ativadas;
    // o sistema continua perfeitamente capaz de abrir usando o buffer da rota.
    [session setPreferredIOBufferDuration:(std::clamp<NSInteger>(bufferFrames, 64, 512) / preferredRate)
                                    error:nil];
    if (![session setActive:YES error:&restartError]) {
      [self setAudioErrorStage:@"ativar sessão existente" error:restartError];
      return NO;
    }
#if !TARGET_OS_MACCATALYST
    requestWiredChannels(session);
    applyBronzeSpeakerOverride(session, _speakerOutput);
    applyBronzePreferredInput(session);
#endif
    // A troca de rota (placa plugada depois do boot, por exemplo) muda a
    // quantidade de canais da saída. Um gerador de 2 canais passando pelo mixer
    // não chega a uma placa de 4+; refaz o nó com o formato atual da saída.
    const auto hardwareChannels = std::clamp<AVAudioChannelCount>(
        [_audioEngine.outputNode outputFormatForBus:0].channelCount, 1, 32);
    if (_sourceNode != nil && [_sourceNode outputFormatForBus:0].channelCount != hardwareChannels) {
      [_audioEngine detachNode:_sourceNode];
      _sourceNode = nil;
      if (![self connectSourceNodeForState:_audioState outputChannels:hardwareChannels]) {
        [self setAudioErrorStage:@"preparar formato da nova saída" error:nil];
        return NO;
      }
      [_audioEngine prepare];
    }
    _audioState->callbackSeen.store(false, std::memory_order_release);
    _audioState->activeRuntime.store(_audioState->runtime.get(), std::memory_order_release);
#if TARGET_OS_MACCATALYST
    setDeviceBufferFrames(_audioEngine, bufferFrames);
#endif
    if ([_audioEngine startAndReturnError:&restartError]) return YES;
    _audioState->activeRuntime.store(nullptr, std::memory_order_release);
    [self setAudioErrorStage:@"reiniciar AVAudioEngine" error:restartError];
    return NO;
  }

  [self recordStartupStage:@"configurar sessão de áudio"];
  AVAudioSession *session = AVAudioSession.sharedInstance;
  NSError *sessionError = nil;
  if (!applyBronzeSessionCategory(session, _speakerOutput, &sessionError)) {
    [self setAudioErrorStage:@"configurar sessão" error:sessionError];
    return NO;
  }

  // A Apple recomenda configurar preferências antes de ativar a sessão. A
  // duração pode ser recusada por AirPlay, Bluetooth ou durante uma mudança de
  // rota; isso não deve impedir o Hook Keys de iniciar com o valor do sistema.
  [session setPreferredSampleRate:requestedSampleRate error:nil];
  const double preferredRate = requestedSampleRate;
  [session setPreferredIOBufferDuration:(std::clamp<NSInteger>(bufferFrames, 64, 512) / preferredRate)
                                  error:nil];
  if (![session setActive:YES error:&sessionError]) {
    [self setAudioErrorStage:@"ativar sessão" error:sessionError];
    return NO;
  }
#if !TARGET_OS_MACCATALYST
  requestWiredChannels(session);
  applyBronzeSpeakerOverride(session, _speakerOutput);
  applyBronzePreferredInput(session);
#endif

  // A taxa da sessão é uma preferência negociada. O callback precisa usar o
  // mesmo relógio do DSP, não um formato implícito escolhido pelo mainMixer.
  [self recordStartupStage:@"consultar formato da saída"];
  _audioEngine = [[AVAudioEngine alloc] init];
#if TARGET_OS_MACCATALYST
  AVAudioFormat *outputFormat = [_audioEngine.outputNode inputFormatForBus:0];
#else
  AVAudioFormat *outputFormat = [_audioEngine.outputNode outputFormatForBus:0];
#endif
  const double sampleRate = outputFormat.sampleRate > 0
      ? outputFormat.sampleRate : (session.sampleRate > 0 ? session.sampleRate : 48000.0);
  const auto channelCount = std::clamp<AVAudioChannelCount>(outputFormat.channelCount, 1, 32);

  auto state = std::make_shared<AudioState>();
  state->sampleRate = sampleRate;
  [self recordStartupStage:@"preparar motor C++"];
  state->runtime = std::make_shared<hook_keys::NativeEngineRuntime>(sampleRate, kRenderChunkFrames);
  state->runtime->setLiteMode(_liteMode);
  state->runtime->setMidiInputEnabled(false);
  if (![self loadFactoryBanksInto:*state->runtime]) {
    state->runtime.reset();
    _audioEngine = nil;
    return NO;
  }
  state->activeRuntime.store(state->runtime.get(), std::memory_order_release);

  // O formato vem da rota real (inclusive mono/Bluetooth), sem fixar estéreo
  // ou 48 kHz.
  [self recordStartupStage:@"conectar saída de áudio"];
  if (![self connectSourceNodeForState:state outputChannels:channelCount]) {
    state->activeRuntime.store(nullptr, std::memory_order_release);
    _sourceNode = nil;
    _audioEngine = nil;
    [self setAudioErrorStage:@"preparar formato da saída" error:nil];
    return NO;
  }
  [self recordStartupStage:@"preparar grafo Core Audio"];
  [_audioEngine prepare];
#if TARGET_OS_MACCATALYST
  setDeviceBufferFrames(_audioEngine, bufferFrames);
#endif
  [self recordStartupStage:@"iniciar grafo Core Audio"];
  if (![_audioEngine startAndReturnError:&sessionError]) {
    state->activeRuntime.store(nullptr, std::memory_order_release);
    state->runtime.reset();
    _sourceNode = nil;
    _audioEngine = nil;
    [self setAudioErrorStage:@"iniciar AVAudioEngine" error:sessionError];
    return NO;
  }
  _audioState = std::move(state);
  return YES;
}

- (BOOL)connectSourceNodeForState:(std::shared_ptr<AudioState>)state
                    outputChannels:(AVAudioChannelCount)channels {
  AVAudioFormat *hardware = [_audioEngine.outputNode outputFormatForBus:0];
  for (AVAudioFormat *renderFormat in renderFormatsFor(hardware, state->sampleRate, channels)) {
    _sourceNode = makeSourceNode(renderFormat, state);
    [_audioEngine attachNode:_sourceNode];
    // connect: lança exceção (e fecharia o app) quando a saída recusa o formato;
    // nesse caso tenta o próximo formato da lista.
    @try {
      if (channels <= 2) {
        // Até estéreo o mixer adapta a saída (mono, Bluetooth, troca de rota) sem
        // reinterpretar os quadros do gerador em outra taxa.
        [_audioEngine connect:_sourceNode to:_audioEngine.mainMixerNode format:renderFormat];
        if ([_audioEngine inputConnectionPointForNode:_audioEngine.outputNode inputBus:0].node != _audioEngine.mainMixerNode) {
          [_audioEngine connect:_audioEngine.mainMixerNode to:_audioEngine.outputNode format:nil];
        }
      } else {
        // Acima de estéreo o mainMixer não distribui canais discretos e a placa
        // ficava muda: o gerador já entrega cada canal pronto e vai direto à saída.
        [_audioEngine connect:_sourceNode to:_audioEngine.outputNode format:renderFormat];
      }
      return YES;
    } @catch (NSException *exception) {
      [_audioEngine detachNode:_sourceNode];
      _sourceNode = nil;
    }
  }
  return NO;
}

static NSString *describeFormat(AVAudioFormat *format) {
  if (format == nil) return @"(sem formato)";
  AVAudioChannelLayout *layout = format.channelLayout;
  NSString *layoutText = layout == nil ? @"sem layout"
      : [NSString stringWithFormat:@"layout 0x%X", static_cast<unsigned>(layout.layoutTag)];
  return [NSString stringWithFormat:@"%uch %.0fHz %@ %@",
      static_cast<unsigned>(format.channelCount), format.sampleRate,
      format.isInterleaved ? @"intercalado" : @"separado", layoutText];
}

- (NSString *)outputGraphDescription {
  std::scoped_lock lock(_controlMutex);
  if (_audioEngine == nil || _sourceNode == nil) return @"sem motor";
  AVAudioFormat *source = [_sourceNode outputFormatForBus:0];
  const BOOL direct = source.channelCount > 2;
  return [NSString stringWithFormat:@"%@ · gerador %@ · placa %@",
      direct ? @"direto na saída" : @"via mixer",
      describeFormat(source),
      describeFormat([_audioEngine.outputNode outputFormatForBus:0])];
}

- (BOOL)refreshAudioRouteWithBufferFrames:(NSInteger)bufferFrames sampleRate:(double)sampleRate {
  if (_hostedBridge) return YES;
  {
    std::scoped_lock lock(_controlMutex);
#if !TARGET_OS_MACCATALYST
    AVAudioSession *session = AVAudioSession.sharedInstance;
    if (!_audioState || !_audioEngine) return NO;
    if (_audioEngine.isRunning && _runningOutputRate == session.sampleRate &&
        [_runningOutputUIDs isEqualToArray:[session.currentRoute.outputs valueForKey:@"UID"]] &&
        [_sourceNode outputFormatForBus:0].channelCount == session.outputNumberOfChannels) return YES;
#endif
    if (_audioState) _audioState->activeRuntime.store(nullptr, std::memory_order_release);
    [_audioEngine pause];
  }
  return [self startWithBufferFrames:bufferFrames sampleRate:sampleRate];
}

- (NSArray<NSDictionary<NSString *, id> *> *)listAudioOutputDevices {
  if (_hostedBridge) return @[];
#if TARGET_OS_MACCATALYST
  AudioObjectPropertyAddress address{kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
  UInt32 bytes = 0;
  if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &address, 0, nullptr, &bytes) != noErr) return @[];
  std::vector<AudioDeviceID> devices(bytes / sizeof(AudioDeviceID));
  if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, 0, nullptr, &bytes, devices.data()) != noErr) return @[];
  NSMutableArray *result = [NSMutableArray array];
  for (const auto device : devices) {
    AudioObjectPropertyAddress streams{kAudioDevicePropertyStreamConfiguration, kAudioDevicePropertyScopeOutput, kAudioObjectPropertyElementMain};
    UInt32 streamBytes = 0;
    if (AudioObjectGetPropertyDataSize(device, &streams, 0, nullptr, &streamBytes) != noErr || streamBytes == 0) continue;
    std::vector<std::uint8_t> storage(streamBytes);
    auto *buffers = reinterpret_cast<AudioBufferList *>(storage.data());
    if (AudioObjectGetPropertyData(device, &streams, 0, nullptr, &streamBytes, buffers) != noErr) continue;
    UInt32 channels = 0;
    for (UInt32 i = 0; i < buffers->mNumberBuffers; ++i) channels += buffers->mBuffers[i].mNumberChannels;
    if (channels == 0) continue;
    CFStringRef uid = nullptr, name = nullptr;
    UInt32 stringBytes = sizeof(CFStringRef);
    AudioObjectPropertyAddress uidAddress{kAudioDevicePropertyDeviceUID, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    AudioObjectPropertyAddress nameAddress{kAudioObjectPropertyName, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    if (AudioObjectGetPropertyData(device, &uidAddress, 0, nullptr, &stringBytes, &uid) != noErr || uid == nullptr) continue;
    stringBytes = sizeof(CFStringRef);
    AudioObjectGetPropertyData(device, &nameAddress, 0, nullptr, &stringBytes, &name);
    [result addObject:@{@"id": (__bridge NSString *)uid, @"name": name ? (__bridge NSString *)name : (__bridge NSString *)uid,
        @"channels": @(channels), @"device": @(device)}];
    CFRelease(uid);
    if (name) CFRelease(name);
  }
  return result;
#else
  AVAudioSession *session = AVAudioSession.sharedInstance;
  const NSInteger channels = std::max<NSInteger>(1, session.outputNumberOfChannels);
  NSMutableArray *result = [NSMutableArray arrayWithObject:
      @{@"id": @"", @"name": @"Padrão do sistema", @"channels": @(channels)}];
  // O alto-falante do aparelho fica sempre na lista, mesmo com interface externa.
  [result addObject:@{@"id": kBronzeSpeakerOutputId, @"name": @"Alto-falante", @"channels": @2}];
  for (AVAudioSessionPortDescription *port in session.currentRoute.outputs) {
    if (isWiredOutput(port) && port.UID.length) {
      [result addObject:@{@"id": port.UID, @"name": port.portName,
          @"channels": @(port.channels.count ?: channels)}];
    }
  }
  return result;
#endif
}

- (NSString *)selectedAudioOutputDeviceId {
  if (_hostedBridge) return @"";
#if TARGET_OS_MACCATALYST
  std::scoped_lock lock(_controlMutex);
  const auto device = outputDevice(_audioEngine);
  AudioObjectPropertyAddress address{kAudioDevicePropertyDeviceUID, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
  CFStringRef uid = nullptr;
  UInt32 bytes = sizeof(uid);
  if (device == kAudioObjectUnknown || AudioObjectGetPropertyData(device, &address, 0, nullptr, &bytes, &uid) != noErr || uid == nullptr) return @"";
  return CFBridgingRelease(uid);
#else
  std::scoped_lock lock(_controlMutex);
  if (_speakerOutput) return kBronzeSpeakerOutputId;
  if (_wiredOutputUID) {
    for (AVAudioSessionPortDescription *port in AVAudioSession.sharedInstance.currentRoute.outputs) {
      if ([port.UID isEqualToString:_wiredOutputUID]) return _wiredOutputUID;
    }
    _wiredOutputUID = nil;
  }
  return @"";
#endif
}

- (BOOL)selectSystemAudioOutputDeviceId:(NSString *)deviceId {
  if (_hostedBridge) return NO;
#if TARGET_OS_MACCATALYST
  for (NSDictionary *device in [self listAudioOutputDevices]) {
    if (![device[@"id"] isEqualToString:deviceId]) continue;
    AudioDeviceID identifier = [device[@"device"] unsignedIntValue];
    AudioObjectPropertyAddress address{kAudioHardwarePropertyDefaultOutputDevice, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    const auto status = AudioObjectSetPropertyData(kAudioObjectSystemObject, &address, 0, nullptr, sizeof(identifier), &identifier);
    if (status == noErr) return YES;
    _lastAudioErrorMessage = [NSString stringWithFormat:@"Não foi possível selecionar a saída de áudio (Core Audio: %d).", (int)status];
    return NO;
  }
  _lastAudioErrorMessage = @"O dispositivo de áudio não está mais conectado.";
#else
  std::scoped_lock lock(_controlMutex);
  _lastAudioErrorMessage = @"";
  AVAudioSession *speakerSession = AVAudioSession.sharedInstance;
  const BOOL speaker = [deviceId isEqualToString:kBronzeSpeakerOutputId];
  if (speaker != _speakerOutput) {
    NSError *error = nil;
    if (!applyBronzeSessionCategory(speakerSession, speaker, &error)) {
      applyBronzeSessionCategory(speakerSession, _speakerOutput, nil);
      _lastAudioErrorMessage = [NSString stringWithFormat:@"Não foi possível trocar a saída de áudio: %@", error.localizedDescription ?: @"erro do iOS"];
      return NO;
    }
    _speakerOutput = speaker;
    [NSUserDefaults.standardUserDefaults setBool:speaker forKey:kBronzeSpeakerDefaultsKey];
    [speakerSession setActive:YES error:nil];
    applyBronzeSpeakerOverride(speakerSession, speaker);
    applyBronzePreferredInput(speakerSession);
  }
  if (speaker || deviceId.length == 0) {
    _wiredOutputUID = nil;
    return YES;
  }
  // A playback session follows the system output. Only expose physical outputs
  // that iOS actually routed, including output-only DACs with no matching input.
  AVAudioSession *session = AVAudioSession.sharedInstance;
  for (AVAudioSessionPortDescription *port in session.currentRoute.outputs) {
    if (isWiredOutput(port) && [port.UID isEqualToString:deviceId]) {
      requestWiredChannels(session);
      _wiredOutputUID = [deviceId copy];
      return YES;
    }
  }
  _lastAudioErrorMessage = @"O dispositivo de áudio não está mais conectado.";
#endif
  return NO;
}

- (BOOL)setAudioOutputDeviceId:(NSString *)deviceId channels:(NSInteger)channels
                  bufferFrames:(NSInteger)bufferFrames
                    sampleRate:(double)sampleRate
                preserveEngine:(BOOL)preserveEngine {
  if (_hostedBridge) return NO;
  AVAudioSession *session = AVAudioSession.sharedInstance;
#if !TARGET_OS_MACCATALYST
  applyBronzeSessionCategory(session, _speakerOutput, nil);
#else
  [session setCategory:AVAudioSessionCategoryPlayback
                  mode:AVAudioSessionModeDefault
               options:AVAudioSessionCategoryOptionMixWithOthers
                 error:nil];
#endif
  if (deviceId.length > 0) {
    BOOL currentRouteContainsDevice = NO;
    for (AVAudioSessionPortDescription *output in session.currentRoute.outputs) {
      if ([output.UID isEqualToString:deviceId]) { currentRouteContainsDevice = YES; break; }
    }
    if (!currentRouteContainsDevice) return NO;
  }
  _requestedOutputChannels = std::clamp<NSInteger>(channels, 1, 32);
  NSError *error = nil;
  if (session.maximumOutputNumberOfChannels > 0) {
    const NSInteger preferred = std::min(_requestedOutputChannels, session.maximumOutputNumberOfChannels);
    // Também é apenas preferência. Se a rota recusar, o grafo negociado usa a
    // quantidade real que o iOS fornecer.
    [session setPreferredOutputNumberOfChannels:preferred error:nil];
    _requestedOutputChannels = std::max<NSInteger>(1, preferred);
  }
  if (preserveEngine) {
    std::scoped_lock lock(_controlMutex);
    if (_audioEngine == nil || !_audioState || !_audioState->runtime) return NO;
    _audioState->activeRuntime.store(nullptr, std::memory_order_release);
    _audioState->callbackSeen.store(false, std::memory_order_release);
    [_audioEngine pause];
    if (![session setActive:YES error:&error]) {
      _audioState->activeRuntime.store(_audioState->runtime.get(), std::memory_order_release);
      [self setAudioErrorStage:@"reativar sessão após trocar buffer" error:error];
      return NO;
    }
    applyBronzeSpeakerOverride(session, _speakerOutput);
    applyBronzePreferredInput(session);
    // The source retains the runtime's rate; AVAudioEngine resamples into the
    // negotiated hardware format without discarding voices or loaded SF2s.
    if (sampleRate == 44100.0 || sampleRate == 48000.0) {
      [session setPreferredSampleRate:sampleRate error:nil];
    }
    const double actualRate = session.sampleRate > 0 ? session.sampleRate : 48000.0;
    // Assim como no boot, rejeitar uma preferência de buffer não significa que
    // a rota esteja indisponível. Reinicie usando o tamanho aceito pelo iOS.
    [session setPreferredIOBufferDuration:(std::clamp<NSInteger>(bufferFrames, 64, 512) / actualRate)
                                    error:nil];
    [_audioEngine prepare];
    _audioState->activeRuntime.store(_audioState->runtime.get(), std::memory_order_release);
#if TARGET_OS_MACCATALYST
    const OSStatus bufferStatus = setDeviceBufferFrames(_audioEngine, bufferFrames);
#endif
    if ([_audioEngine startAndReturnError:&error]) {
#if TARGET_OS_MACCATALYST
      const auto effective = deviceBufferFrames(_audioEngine);
      if (bufferStatus != noErr || effective != bufferFrames) {
        _lastAudioErrorMessage = [NSString stringWithFormat:
            @"A saída não aceitou %ld amostras. Buffer efetivo: %u (Core Audio: %d).",
            (long)bufferFrames, effective, (int)bufferStatus];
        return NO;
      }
#endif
      return YES;
    }
    _audioState->activeRuntime.store(nullptr, std::memory_order_release);
    [self setAudioErrorStage:@"reiniciar motor após trocar buffer" error:error];
    return NO;
  }
  [self stop];
  if ([self startWithBufferFrames:bufferFrames sampleRate:sampleRate]) return YES;
  _requestedOutputChannels = 2;
  static_cast<void>([self startWithBufferFrames:bufferFrames sampleRate:sampleRate]);
  return NO;
}

- (NSInteger)effectiveBufferFrames {
  if (_hostedBridge) return 0;
  std::scoped_lock lock(_controlMutex);
#if TARGET_OS_MACCATALYST
  if (_audioEngine != nil) return deviceBufferFrames(_audioEngine);
  return 0;
#else
  AVAudioSession *session = AVAudioSession.sharedInstance;
  return static_cast<NSInteger>(std::llround(session.IOBufferDuration * session.sampleRate));
#endif
}

- (double)effectiveSampleRate {
  if (_hostedBridge) return _audioState ? _audioState->sampleRate : _hostSampleRate;
  std::scoped_lock lock(_controlMutex);
  return _audioEngine != nil ? [_audioEngine.outputNode outputFormatForBus:0].sampleRate : 0;
}

- (BOOL)audioOutputReady {
  std::scoped_lock lock(_controlMutex);
  if (_hostedBridge) return _audioState && _audioState->runtime;
  const BOOL ready = _audioEngine != nil && _audioEngine.isRunning && _audioState &&
      _audioState->callbackSeen.load(std::memory_order_acquire) &&
      _audioState->activeRuntime.load(std::memory_order_acquire) != nullptr;
  if (ready) {
    _lastAudioErrorMessage = @"";
  } else if (_lastAudioErrorMessage.length == 0) {
    if (_audioEngine == nil || !_audioState || !_audioState->runtime) {
      _lastAudioErrorMessage = @"motor de áudio ausente";
    } else if (!_audioEngine.isRunning) {
      _lastAudioErrorMessage = @"AVAudioEngine está parado";
    } else if (_audioState->activeRuntime.load(std::memory_order_acquire) == nullptr) {
      _lastAudioErrorMessage = @"runtime de áudio está desconectado";
    } else {
      AVAudioSession *session = AVAudioSession.sharedInstance;
      NSString *route = session.currentRoute.outputs.firstObject.portName ?: @"sem rota";
      _lastAudioErrorMessage = [NSString stringWithFormat:
          @"callback de áudio não iniciou (rota %@, %.0f Hz, %.2f ms)",
          route, session.sampleRate, session.IOBufferDuration * 1000.0];
    }
  }
  return ready;
}

- (void)setMidiInputEnabled:(BOOL)enabled {
  if (auto* runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr) {
    runtime->setMidiInputEnabled(enabled);
  }
}

- (NSArray<NSNumber *> *)moduleMeterLevels {
  std::unique_lock lock(_controlMutex, std::try_to_lock);
  NSMutableArray<NSNumber *> *levels = [NSMutableArray arrayWithCapacity:hook_keys::kModuleCount * 2 + 8];
  const auto state = lock.owns_lock() ? _audioState : std::shared_ptr<AudioState>{};
  if (lock.owns_lock()) lock.unlock();
  const auto peaks = state && state->runtime
      ? state->runtime->consumeModulePeaks() : hook_keys::HookKeysEngine::ModulePeaks{};
  for (float peak : peaks) [levels addObject:@(peak)];
  const auto master = state && state->runtime
      ? state->runtime->consumeMasterPeaks() : std::array<float, 2>{};
  for (float peak : master) [levels addObject:@(peak)];
  const auto tracks = state && state->runtime
      ? state->runtime->consumeTrackPeaks() : std::array<float, 2>{};
  for (float peak : tracks) [levels addObject:@(peak)];
  const auto click = state && state->runtime
      ? state->runtime->consumeMetronomePeaks() : std::array<float, 2>{};
  for (float peak : click) [levels addObject:@(peak)];
  const auto pads = state && state->runtime
      ? state->runtime->consumePadPeaks() : std::array<float, 2>{};
  for (float peak : pads) [levels addObject:@(peak)];
  return levels;
}

+ (double)reverbImpulseSeconds:(NSInteger)impulse {
  if (impulse < 0 || impulse > 255) return 0;
  return hook_keys::ModuleEffects::reverbImpulseSeconds(static_cast<std::uint8_t>(impulse));
}

- (NSData *)eqSpectrum:(NSInteger)moduleIndex {
  return [self eqSpectrum:moduleIndex drummerChannel:-1];
}

- (NSData *)eqSpectrum:(NSInteger)moduleIndex drummerChannel:(NSInteger)channel {
  std::unique_lock lock(_controlMutex, std::try_to_lock);
  if (!lock.owns_lock() || !_audioState || !_audioState->runtime) return [NSData data];
  const auto runtime = _audioState->runtime;
  lock.unlock();
  const auto levels = runtime->readEqSpectrum(static_cast<int>(moduleIndex), static_cast<int>(channel));
  return [NSData dataWithBytes:levels.data() length:levels.size() * sizeof(float)];
}

- (NSArray<NSNumber *> *)moduleAnalysis:(NSInteger)moduleIndex {
  std::unique_lock lock(_controlMutex, std::try_to_lock);
  NSMutableArray<NSNumber *> *values = [NSMutableArray arrayWithCapacity:hook_keys::HookKeysEngine::kAnalysisValueCount];
  const auto state = lock.owns_lock() ? _audioState : std::shared_ptr<AudioState>{};
  if (lock.owns_lock()) lock.unlock();
  const auto analysis = state && state->runtime && moduleIndex >= 0 && moduleIndex < hook_keys::kModuleCount
      ? state->runtime->consumeModuleAnalysis(static_cast<std::size_t>(moduleIndex))
      : hook_keys::HookKeysEngine::ModuleAnalysis{};
  for (float value : analysis) [values addObject:@(value)];
  return values;
}

- (void)stop {
  std::scoped_lock lock(_controlMutex);
  if (_hostedBridge) _hostedBridge->detachRuntime();
  [_voiceCapture stop];
  if (_audioState) _audioState->activeRuntime.store(nullptr, std::memory_order_release);
  [_audioEngine stop];
  if (_sourceNode && _audioEngine) [_audioEngine detachNode:_sourceNode];
  _sourceNode = nil;
  _audioEngine = nil;
  if (_audioState) _audioState->runtime.reset();
  _audioState.reset();
}

- (NSArray<NSDictionary<NSString *,NSString *> *> *)listMidiDevices {
  if (_hostedBridge) return @[];
  NSMutableArray *result = [NSMutableArray array];
  const ItemCount count = MIDIGetNumberOfSources();
  for (ItemCount index = 0; index < count; ++index) {
    MIDIEndpointRef source = MIDIGetSource(index);
    NSString *identifier = endpointId(source);
    if (identifier.length == 0) continue;
    [result addObject:@{@"id": identifier, @"name": endpointName(source)}];
  }
  return result;
}

- (void)setMidiDeviceIds:(NSArray *)deviceIds {
  NSMutableArray *normalized = [NSMutableArray arrayWithCapacity:kMidiSlotCount];
  for (NSInteger slot = 0; slot < kMidiSlotCount; ++slot) {
    id value = slot < deviceIds.count ? deviceIds[slot] : nil;
    [normalized addObject:[value isKindOfClass:NSString.class] && [value length] > 0 ? value : NSNull.null];
  }
  _selectedDeviceIds = [normalized copy];
  [self reconnectMidiSources];
}

- (BOOL)loadSoundFontAtPath:(NSString *)path moduleIndex:(NSInteger)moduleIndex {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  return runtime != nullptr && moduleIndex >= 0 && moduleIndex < static_cast<NSInteger>(hook_keys::kModuleCount) &&
         runtime->loadSoundFont(static_cast<std::size_t>(moduleIndex), path.UTF8String);
}

- (BOOL)configureOrganDrawbars:(NSArray<NSNumber *> *)drawbars {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (runtime == nullptr || drawbars.count != 9) return NO;
  for (NSInteger index = 0; index < 9; ++index) {
    runtime->setOrganDrawbarPosition(
        static_cast<std::size_t>(index),
        static_cast<std::uint8_t>(std::clamp<NSInteger>(drawbars[index].integerValue, 0, 8)));
  }
  return YES;
}

- (BOOL)configureOrganLowerDrawbars:(NSArray<NSNumber *> *)drawbars {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (runtime == nullptr || drawbars.count != 9) return NO;
  for (NSInteger index = 0; index < 9; ++index) {
    runtime->setOrganManualDrawbarPosition(hook_keys::OrganModule::kLowerManual, static_cast<std::size_t>(index),
        static_cast<std::uint8_t>(std::clamp<NSInteger>(drawbars[index].integerValue, 0, 8)));
  }
  return YES;
}

static std::uint8_t organManualInputSlot(NSInteger value) {
  if (value == -1) return hook_keys::kAllMidiInputs;
  if (value >= 0 && value <= 2) return static_cast<std::uint8_t>(value);
  return hook_keys::OrganModule::kModuleInput;
}

- (BOOL)setOrganManualInputsUpper:(NSInteger)upper lower:(NSInteger)lower {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (runtime == nullptr) return NO;
  runtime->setOrganManualInputs(organManualInputSlot(upper), organManualInputSlot(lower));
  return YES;
}

- (BOOL)applyOrganFactoryDefaults {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (runtime == nullptr) return NO;
  for (std::size_t index = 0; index < 9; ++index) {
    runtime->setOrganDrawbarPosition(index, index < 3 ? 8 : 0);
    // O Lower vem todo fechado.
    runtime->setOrganManualDrawbarPosition(hook_keys::OrganModule::kLowerManual, index, 0);
  }
  runtime->setOrganManualInputs(hook_keys::OrganModule::kModuleInput, hook_keys::OrganModule::kModuleInput);
  hook_keys::ModuleConfig module;
  // Mudo até a sessão salva chegar: senão o Organ toca na tela de carregamento.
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
  effects.rotary.speed = 1; // Slow
  effects.rotary.slowHz = 2.0f;
  effects.rotary.fastHz = 7.75f;
  effects.rotary.rampSeconds = 1.2f;
  effects.rotary.depth = 1.0f;
  effects.rotary.mix = 1.0f;
  effects.rotary.modulationEnabled = true; // Wheel Rotary
  effects.rotary.cabinetEnabled = true;
  module.effects = effects;
  return runtime->setModuleConfig(6, module) &&
      runtime->setModuleEffects(6, effects) &&
      runtime->setModuleEnvelope(6, 0.0f, 15000.0f, 25000.0f, 300.0f, 0.0f, 0.0f);
}

- (BOOL)setOrganRotaryParameters:(NSInteger)speed slowHz:(float)slowHz fastHz:(float)fastHz rampSeconds:(float)rampSeconds depth:(float)depth {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  return runtime != nullptr && speed >= 0 && speed <= 2 &&
      runtime->setOrganRotaryParameters(static_cast<std::uint8_t>(speed), slowHz, fastHz, rampSeconds, depth);
}

- (BOOL)setOrganRotaryFast:(BOOL)fast {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  return runtime != nullptr && runtime->setOrganRotaryFast(fast != NO);
}

- (BOOL)setOrganCabinetEnabled:(BOOL)enabled {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  return runtime != nullptr && runtime->setOrganCabinetEnabled(enabled != NO);
}

- (BOOL)cloneSoundFontFromModule:(NSInteger)sourceModuleIndex
                        toModule:(NSInteger)targetModuleIndex {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  return runtime != nullptr && sourceModuleIndex >= 0 && sourceModuleIndex < static_cast<NSInteger>(hook_keys::kModuleCount) && sourceModuleIndex != static_cast<NSInteger>(hook_keys::kSynthModule) &&
      targetModuleIndex >= 0 && targetModuleIndex < static_cast<NSInteger>(hook_keys::kModuleCount) && targetModuleIndex != static_cast<NSInteger>(hook_keys::kSynthModule) && sourceModuleIndex != targetModuleIndex &&
      runtime->cloneSoundFont(static_cast<std::size_t>(sourceModuleIndex),
                              static_cast<std::size_t>(targetModuleIndex));
}

- (void)unloadSoundFontFromModule:(NSInteger)moduleIndex {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (runtime != nullptr && moduleIndex >= 0 && moduleIndex < static_cast<NSInteger>(hook_keys::kModuleCount) && moduleIndex != static_cast<NSInteger>(hook_keys::kSynthModule)) {
    runtime->unloadSoundFont(static_cast<std::size_t>(moduleIndex));
  }
}

- (BOOL)configureModule:(NSInteger)moduleIndex enabled:(BOOL)enabled inputSlot:(NSInteger)inputSlot
                 lowNote:(NSInteger)lowNote highNote:(NSInteger)highNote octave:(NSInteger)octave
                 sustain:(BOOL)sustain modulation:(BOOL)modulation gmDrumHiHatChoke:(BOOL)gmDrumHiHatChoke
 drumZeroReleaseMask0:(NSInteger)drumZeroReleaseMask0
 drumZeroReleaseMask1:(NSInteger)drumZeroReleaseMask1
 drumZeroReleaseMask2:(NSInteger)drumZeroReleaseMask2
 drumZeroReleaseMask3:(NSInteger)drumZeroReleaseMask3
                volumeDb:(float)volumeDb
                polyphony:(NSInteger)polyphony velocityCurve0:(NSInteger)velocityCurve0
           velocityCurve1:(NSInteger)velocityCurve1 velocityCurve2:(NSInteger)velocityCurve2
           velocityCurve3:(NSInteger)velocityCurve3 velocityCurve4:(NSInteger)velocityCurve4
   noVelocitySensitivity:(BOOL)noVelocitySensitivity
                     mono:(BOOL)mono
                   legato:(BOOL)legato
       outputChannelStart:(NSInteger)outputChannelStart
       outputChannelCount:(NSInteger)outputChannelCount
             outputDualMono:(BOOL)outputDualMono {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (runtime == nullptr || moduleIndex < 0 || moduleIndex >= static_cast<NSInteger>(hook_keys::kModuleCount)) return NO;
  hook_keys::ModuleConfig config;
  config.enabled = enabled;
  config.midiInputSlot = !_hostedBridge && inputSlot >= 0 &&
      inputSlot < static_cast<NSInteger>(hook_keys::kRoutableMidiInputCount)
          ? static_cast<std::uint8_t>(inputSlot) : hook_keys::kAllMidiInputs;
  config.lowNote = static_cast<std::uint8_t>(std::clamp<NSInteger>(lowNote, 0, 127));
  config.highNote = static_cast<std::uint8_t>(std::clamp<NSInteger>(highNote, 0, 127));
  config.octaveShift = static_cast<std::int8_t>(std::clamp<NSInteger>(octave, -3, 3));
  config.sustainInputEnabled = sustain;
  config.modulationInputEnabled = modulation;
  config.gmDrumHiHatChoke = gmDrumHiHatChoke;
  config.drumZeroReleaseNoteMasks = {
      static_cast<std::uint32_t>(drumZeroReleaseMask0),
      static_cast<std::uint32_t>(drumZeroReleaseMask1),
      static_cast<std::uint32_t>(drumZeroReleaseMask2),
      static_cast<std::uint32_t>(drumZeroReleaseMask3)};
  config.gainLinear = volumeDb <= -90.0f ? 0.0f : std::pow(10.0f, std::min(0.0f, volumeDb) / 20.0f);
  config.polyphony = static_cast<std::uint16_t>(std::clamp<NSInteger>(polyphony, 1, 256));
  config.velocityCurve = {
      static_cast<std::uint8_t>(std::clamp<NSInteger>(velocityCurve0, 0, 127)),
      static_cast<std::uint8_t>(std::clamp<NSInteger>(velocityCurve1, 0, 127)),
      static_cast<std::uint8_t>(std::clamp<NSInteger>(velocityCurve2, 0, 127)),
      static_cast<std::uint8_t>(std::clamp<NSInteger>(velocityCurve3, 0, 127)),
      static_cast<std::uint8_t>(std::clamp<NSInteger>(velocityCurve4, 0, 127))};
  config.noVelocitySensitivity = noVelocitySensitivity;
  config.mono = mono;
  config.legato = legato;
  config.outputChannelStart = outputStart(_hostedBridge != nullptr, outputChannelStart);
  config.outputChannelCount = outputCount(_hostedBridge != nullptr, outputChannelCount);
  config.outputDualMono = outputDualMono;
  return runtime->setModuleConfig(static_cast<std::size_t>(moduleIndex), config);
}

- (BOOL)configureGainLimiter:(NSInteger)moduleIndex enabled:(BOOL)enabled {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  return runtime != nullptr && moduleIndex >= 0 && moduleIndex < static_cast<NSInteger>(hook_keys::kModuleCount) &&
         runtime->setModuleGainLimiter(static_cast<std::size_t>(moduleIndex), enabled != NO);
}

- (BOOL)configureModulePitch:(NSInteger)moduleIndex tuning:(float)tuning transpose:(NSInteger)transpose lowCutHz:(float)lowCutHz {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  return runtime != nullptr && moduleIndex >= 0 && moduleIndex < static_cast<NSInteger>(hook_keys::kModuleCount) &&
         runtime->setModulePitch(static_cast<std::size_t>(moduleIndex), tuning, static_cast<int>(transpose), lowCutHz);
}

- (BOOL)setModuleGainDb:(float)db moduleIndex:(NSInteger)moduleIndex {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  return runtime != nullptr && moduleIndex >= 0 && moduleIndex < static_cast<NSInteger>(hook_keys::kModuleCount) &&
         runtime->setModuleGainDb(static_cast<std::size_t>(moduleIndex), db);
}

- (BOOL)configureModuleEffects:(NSInteger)moduleIndex cutoffHz:(float)cutoffHz
                 cutoffVelocity:(NSArray<NSNumber *> *)cutoffVelocity
               cutoffFilterType:(NSInteger)cutoffFilterType
        cutoffEnvelopeEnabled:(BOOL)cutoffEnvelopeEnabled
       cutoffEnvelopeAttackMs:(float)cutoffEnvelopeAttackMs
        cutoffEnvelopeDecayMs:(float)cutoffEnvelopeDecayMs
         cutoffEnvelopeSustain:(float)cutoffEnvelopeSustain
      cutoffEnvelopeReleaseMs:(float)cutoffEnvelopeReleaseMs
   cutoffEnvelopeDepthOctaves:(float)cutoffEnvelopeDepthOctaves
                        eqTypes:(NSArray<NSNumber *> *)eqTypes
                  eqFrequencies:(NSArray<NSNumber *> *)eqFrequencies
                        eqGains:(NSArray<NSNumber *> *)eqGains
                    eqQualities:(NSArray<NSNumber *> *)eqQualities
                    eqCutStages:(NSArray<NSNumber *> *)eqCutStages
         compressorThresholdDb:(float)compressorThresholdDb compressorRatio:(float)compressorRatio
             compressorAttackMs:(float)compressorAttackMs compressorReleaseMs:(float)compressorReleaseMs
               compressorGainDb:(float)compressorGainDb compressorMix:(float)compressorMix
                      delaySync:(BOOL)delaySync delayMs:(float)delayMs
            delayBeatMultiplier:(float)delayBeatMultiplier delayFeedback:(float)delayFeedback
                       delayMix:(float)delayMix reverbDecay:(float)reverbDecay
                   reverbDampen:(float)reverbDampen reverbMod:(float)reverbMod
                     reverbSize:(float)reverbSize
                      reverbMix:(float)reverbMix
                  reverbImpulse:(NSInteger)reverbImpulse
                  rotaryEnabled:(BOOL)rotaryEnabled
                    rotarySpeed:(NSInteger)rotarySpeed
                   rotarySlowHz:(float)rotarySlowHz
                   rotaryFastHz:(float)rotaryFastHz
              rotaryRampSeconds:(float)rotaryRampSeconds
                    rotaryDepth:(float)rotaryDepth
                      rotaryMix:(float)rotaryMix
        rotaryModulationEnabled:(BOOL)rotaryModulationEnabled
           rotaryCabinetEnabled:(BOOL)rotaryCabinetEnabled
                  chorusEnabled:(BOOL)chorusEnabled
                   chorusRateHz:(float)chorusRateHz
                    chorusDepth:(float)chorusDepth
                      chorusMix:(float)chorusMix
                  loFiEnabled:(BOOL)loFiEnabled
                 loFiBitDepth:(float)loFiBitDepth
             loFiSampleRateHz:(float)loFiSampleRateHz
                       loFiMix:(float)loFiMix
              loFiVinylEnabled:(BOOL)loFiVinylEnabled
                     loFiNoise:(float)loFiNoise
               autoFaderEnabled:(BOOL)autoFaderEnabled
                 autoFaderBeats:(float)autoFaderBeats
               autoFaderDepthDb:(float)autoFaderDepthDb
                    inputGainDb:(float)inputGainDb {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (runtime == nullptr || moduleIndex < 0 || moduleIndex >= static_cast<NSInteger>(hook_keys::kModuleCount)) return NO;
  hook_keys::ModuleEffectsConfig effects;
  effects.cutoff.enabled = true;
  effects.cutoff.frequencyHz = cutoffHz;
  effects.cutoff.type = static_cast<hook_keys::FilterKind>(std::clamp<NSInteger>(cutoffFilterType, 0, 3));
  effects.cutoff.envelope.enabled = cutoffEnvelopeEnabled != NO;
  effects.cutoff.envelope.attackMs = cutoffEnvelopeAttackMs;
  effects.cutoff.envelope.decayMs = cutoffEnvelopeDecayMs;
  effects.cutoff.envelope.sustain = cutoffEnvelopeSustain;
  effects.cutoff.envelope.releaseMs = cutoffEnvelopeReleaseMs;
  effects.cutoff.envelope.depthOctaves = cutoffEnvelopeDepthOctaves;
  for (NSUInteger index = 0; index < effects.cutoff.velocityCurve.size(); ++index) {
    const NSInteger value = index < cutoffVelocity.count ? cutoffVelocity[index].integerValue : 127;
    effects.cutoff.velocityCurve[index] = static_cast<std::uint8_t>(std::clamp<NSInteger>(value, 0, 127));
  }
  effects.equalizer.enabled = false;
  for (NSUInteger index = 0; index < effects.equalizer.bands.size(); ++index) {
    auto &band = effects.equalizer.bands[index];
    const NSInteger type = index < eqTypes.count ? eqTypes[index].integerValue : 2;
    band.enabled = true;
    band.type = static_cast<hook_keys::EqBandType>(std::clamp<NSInteger>(type, 0, 4));
    band.frequencyHz = index < eqFrequencies.count ? eqFrequencies[index].floatValue : 1000.0f;
    band.gainDb = index < eqGains.count ? eqGains[index].floatValue : 0.0f;
    band.quality = index < eqQualities.count ? eqQualities[index].floatValue : 0.7071f;
    const NSInteger stages = index < eqCutStages.count ? eqCutStages[index].integerValue : 1;
    band.cutStages = static_cast<std::uint8_t>(std::clamp<NSInteger>(stages, 1, 8));
    const auto cut = band.type == hook_keys::EqBandType::lowCut ||
        band.type == hook_keys::EqBandType::highCut;
    effects.equalizer.enabled = effects.equalizer.enabled || cut || std::abs(band.gainDb) > 0.0001f;
  }
  effects.compressor = {compressorMix > 0.0001f, compressorThresholdDb, compressorRatio, compressorAttackMs,
                        compressorReleaseMs, compressorGainDb, compressorMix};
  effects.delay = {delayMix > 0.0001f, static_cast<bool>(delaySync), delayMs, delayBeatMultiplier, delayFeedback, delayMix};
  effects.reverb = {reverbMix > 0.0001f,
                    static_cast<std::uint8_t>(std::clamp<NSInteger>(reverbImpulse, 0, hook_keys::ReverbConfig::kImpulseCount - 1)),
                    reverbDecay, reverbDampen, reverbSize, reverbMix, reverbMod};
  effects.rotary = {rotaryEnabled != NO, static_cast<std::uint8_t>(std::clamp<NSInteger>(rotarySpeed, 0, 2)),
                    rotarySlowHz, rotaryFastHz, rotaryRampSeconds, rotaryDepth, rotaryMix,
                    rotaryModulationEnabled != NO};
  effects.rotary.cabinetEnabled = moduleIndex == 6 && rotaryCabinetEnabled != NO;
  effects.chorus = {chorusEnabled != NO, chorusRateHz, chorusDepth, chorusMix};
  // ABI legado: BitDepth transporta Amount (semitons), SampleRate transporta Rate (Hz).
  (void)loFiMix;
  effects.loFi = {loFiEnabled != NO, loFiSampleRateHz, loFiBitDepth,
                  loFiVinylEnabled != NO, loFiNoise};
  effects.autoFader = {autoFaderEnabled != NO, autoFaderBeats, autoFaderDepthDb};
  effects.inputGainDb = inputGainDb;
  return runtime->setModuleEffects(static_cast<std::size_t>(moduleIndex), effects);
}

- (BOOL)beginPresetTransition {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  return runtime != nullptr && runtime->beginPresetTransition();
}

- (BOOL)commitPresetTransition {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  return runtime != nullptr && runtime->commitPresetTransition();
}

- (BOOL)configureModuleEnvelope:(NSInteger)moduleIndex attackMs:(float)attackMs
                          holdMs:(float)holdMs decayMs:(float)decayMs releaseMs:(float)releaseMs glideMs:(float)glideMs
                       sustainDb:(float)sustainDb {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  return runtime != nullptr && moduleIndex >= 0 && moduleIndex < static_cast<NSInteger>(hook_keys::kModuleCount) &&
         runtime->setModuleEnvelope(
             static_cast<std::size_t>(moduleIndex), attackMs, holdMs, decayMs, releaseMs, glideMs, sustainDb);
}

- (BOOL)configureReverb:(NSInteger)moduleIndex enabled:(BOOL)enabled impulse:(NSInteger)impulse mix:(float)mix decay:(float)decay
                 lowCut:(float)lowCut mod:(float)mod {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  return runtime && moduleIndex >= 0 && moduleIndex < static_cast<NSInteger>(hook_keys::kModuleCount) && impulse >= 0 && impulse < hook_keys::ReverbConfig::kImpulseCount && std::isfinite(lowCut) && std::isfinite(mod) &&
      runtime->setModuleReverb(static_cast<std::size_t>(moduleIndex), enabled,
          static_cast<std::uint8_t>(impulse), mix, decay, std::max(20.0f, lowCut), std::max(0.0f, mod));
}

- (BOOL)configureTone:(NSInteger)moduleIndex enabled:(BOOL)enabled type:(NSInteger)type
               values:(NSArray<NSNumber *> *)values velocity:(NSArray<NSNumber *> *)velocity
      envelopeEnabled:(BOOL)envelopeEnabled {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  // velocity: 5 alturas, ou 5 alturas + 5 posições (pontos livres do modo User).
  if (!runtime || moduleIndex < 0 || moduleIndex >= static_cast<NSInteger>(hook_keys::kModuleCount) || type < 0 || type > 3 || values.count != 7 ||
      (velocity.count != 5 && velocity.count != 10)) return NO;
  for (NSNumber *value in values) if (!std::isfinite(value.doubleValue)) return NO;
  hook_keys::CutoffConfig filter;
  filter.enabled = enabled; filter.type = static_cast<hook_keys::FilterKind>(type);
  filter.frequencyHz = values[0].floatValue;
  for (std::size_t index = 0; index < 5; ++index) {
    const auto value = velocity[index].doubleValue;
    if (!std::isfinite(value) || value < 0 || value > 127 || std::floor(value) != value) return NO;
    filter.velocityCurve[index] = velocity[index].unsignedCharValue;
  }
  for (std::size_t index = 5; index < velocity.count; ++index) {
    const auto value = velocity[index].doubleValue;
    if (!std::isfinite(value) || value < 0 || value > 127 || std::floor(value) != value) return NO;
    filter.velocityInputs[index - 5] = velocity[index].unsignedCharValue;
  }
  filter.envelope = {envelopeEnabled != NO, values[2].floatValue, values[3].floatValue,
      values[4].floatValue, values[5].floatValue, values[6].floatValue};
  return runtime->setModuleTone(static_cast<std::size_t>(moduleIndex), filter, values[1].floatValue);
}

- (BOOL)configurePerformance:(NSInteger)moduleIndex routing:(NSArray<NSNumber *> *)routing
                   velocity:(NSArray<NSNumber *> *)velocity sustain:(BOOL)sustain modulation:(BOOL)modulation
                     noSens:(BOOL)noSens dualMono:(BOOL)dualMono {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  // velocity: 5 alturas, Limite, Teto; opcionais: 5 posições livres, Pedal Noise, o volume dele (dB + 60)
  // e a % do amplificador que segue o velocity com o No Sens desligado; depois a
  // curva do amplificador (5 alturas e 5 posições) e por fim o Release Noise e o
  // volume dele (dB + 60).
  if (!runtime || moduleIndex < 0 || moduleIndex >= static_cast<NSInteger>(hook_keys::kModuleCount) || routing.count != 8 ||
      (velocity.count != 7 && velocity.count != 12 && velocity.count != 13 && velocity.count != 14 &&
       velocity.count != 15 && velocity.count != 25 && velocity.count != 27 && velocity.count != 29 && velocity.count != 30 && velocity.count != 31 && velocity.count != 32 &&
       velocity.count != 33)) return NO;
  const std::array<int, 8> lower{-1, 0, 0, -3, 1, 0, 1, 0}, upper{2, 127, 127, 3, 256, 31, 2, 2};
  for (std::size_t index = 0; index < lower.size(); ++index) {
    const auto value = routing[index].doubleValue;
    if (!std::isfinite(value) || value < lower[index] || value > upper[index] || std::floor(value) != value) return NO;
  }
  for (NSNumber *number in velocity) {
    const auto value = number.doubleValue;
    if (!std::isfinite(value) || value < 0 || value > 127 || std::floor(value) != value) return NO;
  }
  if (routing[1].intValue > routing[2].intValue || velocity[6].intValue == 0 ||
      routing[5].intValue + routing[6].intValue > 32) return NO;
  hook_keys::ModuleConfig config;
  config.midiInputSlot = routing[0].intValue < 0 ? hook_keys::kAllMidiInputs : routing[0].unsignedCharValue;
  config.lowNote = routing[1].unsignedCharValue; config.highNote = routing[2].unsignedCharValue;
  config.octaveShift = static_cast<std::int8_t>(routing[3].intValue); config.polyphony = routing[4].unsignedShortValue;
  config.outputChannelStart = routing[5].unsignedCharValue; config.outputChannelCount = routing[6].unsignedCharValue;
  if (_hostedBridge) {
    // No Audio Unit há uma entrada (a trilha da DAW) e uma saída estéreo.
    config.midiInputSlot = hook_keys::kAllMidiInputs;
    config.outputChannelStart = 0; config.outputChannelCount = 2;
  }
  config.mono = routing[7].intValue > 0; config.legato = routing[7].intValue == 2;
  config.sustainInputEnabled = sustain; config.modulationInputEnabled = modulation;
  config.noVelocitySensitivity = noSens; config.outputDualMono = dualMono;
  for (std::size_t index = 0; index < 5; ++index) config.velocityCurve[index] = velocity[index].unsignedCharValue;
  config.velocityIgnoreAbove = velocity[5].unsignedCharValue; config.velocityCeiling = velocity[6].unsignedCharValue;
  if (velocity.count >= 12) for (std::size_t index = 0; index < 5; ++index) config.velocityCurveInputs[index] = velocity[7 + index].unsignedCharValue;
  config.pedalNoise = velocity.count >= 13 && velocity[12].intValue > 0;
  if (velocity.count >= 14) config.pedalNoiseDb = static_cast<float>(std::min(72, velocity[13].intValue) - 60);
  if (velocity.count >= 15) config.velocityAmpDepth = static_cast<float>(std::min(100, velocity[14].intValue)) / 100.0f;
  if (velocity.count >= 25) for (std::size_t index = 0; index < 5; ++index) {
    config.ampVelocityCurve[index] = velocity[15 + index].unsignedCharValue;
    config.ampVelocityInputs[index] = velocity[20 + index].unsignedCharValue;
  }
  config.releaseNoise = velocity.count >= 27 && velocity[25].intValue > 0;
  if (velocity.count >= 27) config.releaseNoiseDb = static_cast<float>(std::min(72, velocity[26].intValue) - 60);
  config.felt = velocity.count >= 29 && velocity[27].intValue > 0;
  config.sameKeyMode = velocity.count >= 30 ? static_cast<std::uint8_t>(std::clamp<NSInteger>(velocity[29].intValue, 0, 2)) : 0;
  config.rePedaling = velocity.count >= 31 ? velocity[30].intValue > 0 : true;
  config.velocityIgnoreBelow = velocity.count >= 32 ? static_cast<std::uint8_t>(std::clamp<NSInteger>(velocity[31].intValue, 0, 127)) : 0;
  // Último valor: PITCH do módulo (1 = segue a roda de pitch, 0 = ignora).
  config.pitchBendInputEnabled = velocity.count >= 33 ? velocity[32].intValue > 0 : true;
  if (velocity.count >= 29) config.feltDb = static_cast<float>(std::min(72, velocity[28].intValue) - 60);
  return runtime->setModulePerformance(static_cast<std::size_t>(moduleIndex), config);
}

- (BOOL)configureArpeggiator:(NSInteger)moduleIndex enabled:(BOOL)enabled mode:(NSInteger)mode
                    octaves:(NSInteger)octaves beatMultiplier:(float)beatMultiplier measureBeats:(float)measureBeats
                       gate:(float)gate swing:(float)swing autoFaderEnabled:(BOOL)autoFaderEnabled
             autoFaderBeats:(float)autoFaderBeats autoFaderDepthDb:(float)autoFaderDepthDb {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (!runtime || moduleIndex < 0 || moduleIndex >= static_cast<NSInteger>(hook_keys::kModuleCount) || mode < 0 || mode > 4 || octaves < 1 || octaves > 4) return NO;
  hook_keys::NativeArpeggiatorConfig config;
  config.enabled = enabled; config.mode = static_cast<std::uint8_t>(mode);
  config.octaves = static_cast<std::uint8_t>(octaves); config.beatMultiplier = beatMultiplier;
  config.measureBeats = measureBeats; config.gate = gate; config.swing = swing;
  config.autoFaderEnabled = autoFaderEnabled; config.autoFaderBeats = autoFaderBeats;
  config.autoFaderDepthDb = autoFaderDepthDb;
  return runtime->setNativeArpeggiator(static_cast<std::size_t>(moduleIndex), config);
}

- (BOOL)configureDelay:(NSInteger)moduleIndex enabled:(BOOL)enabled sync:(BOOL)sync
          milliseconds:(float)milliseconds beatMultiplier:(float)beatMultiplier
              feedback:(float)feedback mix:(float)mix {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (!runtime || moduleIndex < 0 || moduleIndex >= static_cast<NSInteger>(hook_keys::kModuleCount)) return NO;
  hook_keys::DelayConfig delay;
  delay.enabled = enabled;
  delay.sync = sync;
  delay.delayMs = milliseconds;
  delay.beatMultiplier = beatMultiplier;
  delay.feedback = feedback;
  delay.mix = mix;
  return runtime->setModuleDelay(static_cast<std::size_t>(moduleIndex), delay);
}

- (BOOL)configureSoundEffects:(NSInteger)moduleIndex
           compressorEnabled:(BOOL)compressorEnabled compressor:(NSArray<NSNumber *> *)compressor
               chorusEnabled:(BOOL)chorusEnabled chorus:(NSArray<NSNumber *> *)chorus
                vibesEnabled:(BOOL)vibesEnabled vibes:(NSArray<NSNumber *> *)vibes vinylEnabled:(BOOL)vinylEnabled {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (!runtime || moduleIndex < 0 || moduleIndex >= static_cast<NSInteger>(hook_keys::kModuleCount) || compressor.count != 6 || chorus.count != 3 || vibes.count != 3) return NO;
  return runtime->setModuleSoundEffects(static_cast<std::size_t>(moduleIndex),
      {compressorEnabled != NO, compressor[0].floatValue, compressor[1].floatValue,
       compressor[2].floatValue, compressor[3].floatValue, compressor[4].floatValue, compressor[5].floatValue},
      {chorusEnabled != NO, chorus[0].floatValue, chorus[1].floatValue, chorus[2].floatValue},
      {vibesEnabled != NO, vibes[0].floatValue, vibes[1].floatValue, vinylEnabled != NO, vibes[2].floatValue});
}

- (BOOL)configureStompEffects:(NSInteger)moduleIndex
                   wahEnabled:(BOOL)wahEnabled wah:(NSArray<NSNumber *> *)wah
                phaserEnabled:(BOOL)phaserEnabled phaser:(NSArray<NSNumber *> *)phaser
                   ampEnabled:(BOOL)ampEnabled amp:(NSArray<NSNumber *> *)amp {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (!runtime || moduleIndex < 0 || moduleIndex >= static_cast<NSInteger>(hook_keys::kModuleCount) ||
      wah.count != 5 || phaser.count != 4 || amp.count != 4) return NO;
  return runtime->setModuleStompEffects(static_cast<std::size_t>(moduleIndex),
      {wahEnabled != NO, wah[0].floatValue, wah[1].floatValue, wah[2].floatValue, wah[3].floatValue, wah[4].floatValue},
      {phaserEnabled != NO, phaser[0].floatValue, phaser[1].floatValue, phaser[2].floatValue, phaser[3].floatValue},
      {ampEnabled != NO, amp[0].floatValue, amp[1].floatValue, amp[2].floatValue, amp[3].floatValue});
}

- (BOOL)configureEqualizer:(NSInteger)moduleIndex enabled:(BOOL)enabled
                    types:(NSArray<NSNumber *> *)types frequencies:(NSArray<NSNumber *> *)frequencies
                    gains:(NSArray<NSNumber *> *)gains qualities:(NSArray<NSNumber *> *)qualities
                cutStages:(NSArray<NSNumber *> *)cutStages {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (!runtime || moduleIndex < 0 || moduleIndex >= static_cast<NSInteger>(hook_keys::kModuleCount) || types.count != 5 ||
      frequencies.count != 5 || gains.count != 5 || qualities.count != 5 || cutStages.count != 5) return NO;
  hook_keys::EqConfig eq;
  eq.enabled = enabled;
  for (NSUInteger index = 0; index < 5; ++index) {
    const auto type = types[index].integerValue;
    const auto stages = cutStages[index].integerValue;
    if (type < 0 || type > 4 || stages < 1 || stages > 8) return NO;
    eq.bands[index] = {true, static_cast<hook_keys::EqBandType>(type), frequencies[index].floatValue,
        gains[index].floatValue, qualities[index].floatValue, static_cast<std::uint8_t>(stages)};
  }
  return runtime->setModuleEqualizer(static_cast<std::size_t>(moduleIndex), eq);
}

- (BOOL)configureVelocityLimits:(NSInteger)moduleIndex
                     ignoreAbove:(NSInteger)ignoreAbove
                         ceiling:(NSInteger)ceiling
                oscillator1Limit:(NSInteger)oscillator1Limit
                oscillator2Limit:(NSInteger)oscillator2Limit
                oscillator3Limit:(NSInteger)oscillator3Limit {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (runtime == nullptr || moduleIndex < 0 || moduleIndex >= static_cast<NSInteger>(hook_keys::kModuleCount)) return NO;
  const auto limit = [](NSInteger value) { return static_cast<std::uint8_t>(std::clamp<NSInteger>(value, 0, 127)); };
  return runtime->setVelocityLimits(static_cast<std::size_t>(moduleIndex), limit(ignoreAbove), limit(ceiling),
      limit(oscillator1Limit), limit(oscillator2Limit), limit(oscillator3Limit));
}

- (BOOL)configureGlide:(NSInteger)moduleIndex
             portamento:(BOOL)portamento
      velocityGateEnabled:(BOOL)velocityGateEnabled
     velocityGateInverted:(BOOL)velocityGateInverted
        velocityThreshold:(NSInteger)velocityThreshold {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (runtime == nullptr || moduleIndex < 0 || moduleIndex >= static_cast<NSInteger>(hook_keys::kModuleCount)) return NO;
  hook_keys::GlideBehavior behavior;
  behavior.portamento = portamento;
  behavior.velocityGateEnabled = velocityGateEnabled;
  behavior.velocityGateInverted = velocityGateInverted;
  behavior.velocityThreshold = static_cast<std::uint8_t>(std::clamp<NSInteger>(velocityThreshold, 0, 127));
  return runtime->setGlideBehavior(static_cast<std::size_t>(moduleIndex), behavior);
}

- (BOOL)configureModuleModulation:(NSInteger)moduleIndex
                              mode:(NSInteger)mode
                            rateHz:(float)rateHz
                         intensity:(float)intensity {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  return runtime != nullptr && moduleIndex >= 0 && moduleIndex < static_cast<NSInteger>(hook_keys::kModuleCount) &&
         runtime->setModuleModulationMode(
             static_cast<std::size_t>(moduleIndex),
             static_cast<std::uint8_t>(std::clamp(static_cast<int>(mode), 0, 4)), rateHz, intensity);
}

- (BOOL)configureTranceGate:(NSInteger)moduleIndex enabled:(BOOL)enabled steps:(NSInteger)steps length:(NSInteger)length beatMultiplier:(float)beatMultiplier measureBeats:(float)measureBeats gate:(float)gate depth:(float)depth attackMs:(float)attackMs releaseMs:(float)releaseMs swing:(float)swing {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (runtime == nullptr || moduleIndex < 0 || moduleIndex >= static_cast<NSInteger>(hook_keys::kModuleCount)) return NO;
  hook_keys::ModuleEffectsConfig::TranceGateConfig config;
  config.enabled = enabled;
  config.steps = static_cast<std::uint16_t>(steps);
  config.length = static_cast<std::uint8_t>(std::clamp<NSInteger>(length, 1, 16));
  config.beatMultiplier = beatMultiplier;
  config.measureBeats = measureBeats;
  config.gate = gate;
  config.depth = depth;
  config.attackMs = attackMs;
  config.releaseMs = releaseMs;
  config.swing = swing;
  return runtime->setTranceGate(static_cast<std::size_t>(moduleIndex), config);
}

- (BOOL)configureCatSynth:(NSArray<NSNumber *> *)patch holdMs:(float)holdMs options:(NSInteger)options {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  hook_keys::CatSynthSettings config;
  if (!runtime || patch.count != config.patch.size()) return NO;
  for (NSUInteger i = 0; i < patch.count; ++i) config.patch[i] = patch[i].floatValue;
  config.holdMs = holdMs;
  config.options = static_cast<unsigned>(options) & 15u;
  return runtime->setSynthConfig(config);
}

- (BOOL)sendMidiFromSlot:(NSInteger)slot status:(NSInteger)status data1:(NSInteger)data1
                   data2:(NSInteger)data2 timestamp:(uint64_t)timestamp {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  return runtime != nullptr && runtime->sendMidi(
      static_cast<std::uint8_t>(std::clamp<NSInteger>(
          slot, 0, static_cast<NSInteger>(hook_keys::kRoutableMidiInputCount - 1))),
      static_cast<std::uint8_t>(status), static_cast<std::uint8_t>(data1),
      static_cast<std::uint8_t>(data2), timestamp);
}

- (BOOL)setPadNote:(NSInteger)note bankIndex:(NSInteger)bankIndex
            enabled:(BOOL)enabled velocity:(NSInteger)velocity {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  return runtime != nullptr && runtime->setPadNote(
      static_cast<std::size_t>(std::clamp<NSInteger>(bankIndex, 0, 1)),
      static_cast<std::uint8_t>(std::clamp<NSInteger>(note, 0, 127)), enabled,
      static_cast<std::uint8_t>(std::clamp<NSInteger>(velocity, 1, 127)));
}

- (BOOL)setPadOutputGainDb:(float)db enabled:(BOOL)enabled
             channelStart:(NSInteger)channelStart channelCount:(NSInteger)channelCount
                   lowCutHz:(float)lowCutHz highCutHz:(float)highCutHz {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (runtime == nullptr) return NO;
  runtime->setPadOutput(db, enabled,
      outputStart(_hostedBridge != nullptr, channelStart),
      outputCount(_hostedBridge != nullptr, channelCount), lowCutHz, highCutHz);
  return YES;
}

- (BOOL)beginNativePresetTransition {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  // Swift applies a complete snapshot, including every target reverb/delay,
  // before commit. Do not build the outgoing preset's IR on this fresh layer.
  return runtime != nullptr && runtime->beginPresetTransition(true, true);
}

- (void)cancelPresetTransition {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (runtime) runtime->cancelPresetTransition();
}

- (BOOL)setModuleEnabledMask:(NSInteger)mask {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  return runtime != nullptr && mask >= 0 && mask < (1 << hook_keys::kModuleCount) &&
      runtime->setModuleEnabledMask(static_cast<std::uint16_t>(mask));
}

- (void)clearPerformanceMappings {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (runtime) runtime->clearPerformanceMappings();
}

- (void)setPerformanceMappingForNote:(NSInteger)midiNote
                                kind:(NSInteger)kind
                           bankIndex:(NSInteger)bankIndex
                           itemIndex:(NSInteger)itemIndex
                                mode:(NSInteger)mode
                              gainDb:(float)gainDb {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (!runtime) return;
  runtime->setPerformanceMapping(
      static_cast<std::uint8_t>(std::clamp<NSInteger>(midiNote, 0, 127)),
      static_cast<std::uint8_t>(std::clamp<NSInteger>(kind, 0, 2)),
      static_cast<std::uint8_t>(std::clamp<NSInteger>(bankIndex, 0, 7)),
      static_cast<std::uint8_t>(std::clamp<NSInteger>(itemIndex, 0, 11)),
      static_cast<std::uint8_t>(std::clamp<NSInteger>(mode, 0, 2)), gainDb);
}

- (BOOL)loadEffectAtPath:(NSString *)path
               bankIndex:(NSInteger)bankIndex
               itemIndex:(NSInteger)itemIndex {
  std::scoped_lock lock(_controlMutex);
  if (!_audioState || !_audioState->runtime || path.length == 0 ||
      bankIndex < 0 || bankIndex >= 8 || itemIndex < 0 || itemIndex >= 12) return NO;
  std::vector<float> stereo;
  if (!decodeEffectFile(path, _audioState->sampleRate, stereo)) return NO;
  const auto sampleIndex = static_cast<std::size_t>(bankIndex * 12 + itemIndex);
  return _audioState->runtime->loadEffectSample(
      sampleIndex, stereo.data(), stereo.size() / 2, _audioState->sampleRate);
}

- (BOOL)triggerEffectBankIndex:(NSInteger)bankIndex
                      itemIndex:(NSInteger)itemIndex
                        enabled:(BOOL)enabled
                         gainDb:(float)gainDb {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (!runtime || bankIndex < 0 || bankIndex >= 8 || itemIndex < 0 || itemIndex >= 12) return NO;
  return runtime->triggerEffectSample(
      static_cast<std::size_t>(bankIndex * 12 + itemIndex), enabled, gainDb);
}

- (BOOL)setEffectPadGainDb:(float)db bankIndex:(NSInteger)bankIndex itemIndex:(NSInteger)itemIndex {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (!runtime || bankIndex < 0 || bankIndex >= 8 || itemIndex < 0 || itemIndex >= 12) return NO;
  return runtime->setEffectSampleGain(static_cast<std::size_t>(bankIndex * 12 + itemIndex), db);
}

- (BOOL)setEffectOutputGainDb:(float)db enabled:(BOOL)enabled
                 channelStart:(NSInteger)channelStart channelCount:(NSInteger)channelCount {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (!runtime) return NO;
  runtime->setEffectOutput(db, enabled,
      outputStart(_hostedBridge != nullptr, channelStart),
      outputCount(_hostedBridge != nullptr, channelCount));
  return YES;
}

- (NSArray<NSNumber *> *)effectActivity {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  NSMutableArray<NSNumber *> *result = [NSMutableArray arrayWithCapacity:96];
  for (std::size_t index = 0; index < 96; ++index) [result addObject:@(runtime && runtime->effectIsActive(index))];
  return result;
}

- (NSArray<NSNumber *> *)effectMeterLevels {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (!runtime) return @[@0.0f, @0.0f];
  const auto peaks = runtime->consumeEffectPeaks();
  return @[@(peaks[0]), @(peaks[1])];
}

- (BOOL)setTempo:(float)bpm {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  return runtime != nullptr && runtime->setTempo(bpm);
}

- (BOOL)setGlobalTranspose:(NSInteger)semitones {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  return runtime != nullptr && runtime->setGlobalTranspose(static_cast<int>(semitones));
}

- (BOOL)setMetronomeOutputChannelStart:(NSInteger)channelStart channelCount:(NSInteger)channelCount {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (runtime == nullptr) return NO;
  runtime->setMetronomeOutput(
      outputStart(_hostedBridge != nullptr, channelStart), outputCount(_hostedBridge != nullptr, channelCount));
  return YES;
}

- (BOOL)configureMetronomeEnabled:(BOOL)enabled bpm:(float)bpm volume:(float)volume
                       clickSound:(NSInteger)clickSound accentEnabled:(BOOL)accentEnabled
                doubleTimeEnabled:(BOOL)doubleTimeEnabled
           timeSignatureNumerator:(NSInteger)timeSignatureNumerator
         timeSignatureDenominator:(NSInteger)timeSignatureDenominator
                          restart:(BOOL)restart {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (runtime == nullptr) return NO;
  runtime->setMetronome(
      enabled, bpm, volume,
      static_cast<std::uint8_t>(std::clamp<NSInteger>(clickSound, 1, 5)),
      accentEnabled, doubleTimeEnabled,
      static_cast<std::uint8_t>(std::clamp<NSInteger>(timeSignatureNumerator, 1, 16)),
      static_cast<std::uint8_t>(timeSignatureDenominator), restart);
  return YES;
}

- (BOOL)setOutputGainDb:(float)db enabled:(BOOL)enabled
       channelStart:(NSInteger)channelStart channelCount:(NSInteger)channelCount {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (runtime == nullptr) return NO;
  runtime->setOutputGainDb(db, enabled,
      outputStart(_hostedBridge != nullptr, channelStart),
      outputCount(_hostedBridge != nullptr, channelCount));
  return YES;
}

- (double)loadTrackId:(NSInteger)sourceId path:(NSString *)path {
  std::scoped_lock lock(_controlMutex);
  if (!_audioState || !_audioState->runtime || sourceId <= 0) return -1;
  auto &player = _audioState->runtime->tracks();
  auto decoder = ExtAudioFileTrackDecoder::open(path, player.sampleRate());
  if (!decoder) return -1;
  const auto frames = decoder->frameCount();
  if (!player.load(static_cast<std::uint32_t>(sourceId), std::move(decoder))) return -1;
  return static_cast<double>(frames) / player.sampleRate();
}

- (BOOL)controlTrackId:(NSInteger)sourceId action:(NSString *)action seconds:(double)seconds
                  loop:(BOOL)loop playbackRate:(double)playbackRate
       syncMetronome:(BOOL)syncMetronome {
  std::scoped_lock lock(_controlMutex);
  if (!_audioState || !_audioState->runtime || sourceId <= 0) return NO;
  auto &player = _audioState->runtime->tracks();
  const auto identifier = static_cast<std::uint32_t>(sourceId);
  if ([action isEqualToString:@"unload"]) {
    player.unload(identifier);
    return YES;
  }
  if (!player.hasSource(identifier)) return NO;
  if ([action isEqualToString:@"right-mono"]) { player.setRightChannelOnly(loop); return YES; }
  if ([action isEqualToString:@"play"]) return player.play(identifier, syncMetronome);
  if ([action isEqualToString:@"pause"]) { player.pause(identifier); return YES; }
  if ([action isEqualToString:@"loop"]) { player.setLoop(identifier, loop); return YES; }
  if ([action isEqualToString:@"rate"]) {
    player.setPlaybackRate(identifier, static_cast<float>(playbackRate));
    return YES;
  }
  if ([action isEqualToString:@"seek"]) {
    const auto frame = std::isfinite(seconds) ? std::max(0.0, seconds) * player.sampleRate() : 0.0;
    return player.seek(identifier, static_cast<std::uint64_t>(std::llround(frame)));
  }
  return NO;
}

- (NSDictionary<NSString *, id> *)trackStatus {
  std::scoped_lock lock(_controlMutex);
  if (!_audioState || !_audioState->runtime) {
    return @{@"activeId": @0, @"playing": @NO, @"ended": @NO, @"positionSeconds": @0};
  }
  auto &player = _audioState->runtime->tracks();
  const auto status = player.status();
  return @{
    @"activeId": @(status.activeId),
    @"playing": @(status.playing),
    @"ended": @(status.ended),
    @"positionSeconds": @(static_cast<double>(status.positionFrames) / player.sampleRate()),
  };
}

- (BOOL)configureTrackOutputChannelStart:(NSInteger)channelStart
                            channelCount:(NSInteger)channelCount
                                  gainDb:(float)gainDb
                                 enabled:(BOOL)enabled {
  std::scoped_lock lock(_controlMutex);
  if (!_audioState || !_audioState->runtime) return NO;
  auto &player = _audioState->runtime->tracks();
  player.setOutput(outputStart(_hostedBridge != nullptr, channelStart), outputCount(_hostedBridge != nullptr, channelCount));
  player.setGainDb(gainDb, enabled);
  return YES;
}

- (void)setBlockedNotes:(NSArray<NSString *> *)keys learning:(BOOL)learning {
  NSSet<NSString *> *next = [NSSet setWithArray:keys ?: @[]];
  {
    std::lock_guard<std::mutex> lock(_blockedNotesMutex);
    _blockedNotes = next;
  }
  _noteLearnBlocking.store(learning, std::memory_order_release);
}

- (BOOL)isNoteOnBlockedFromDevice:(NSString *)device channel:(NSInteger)channel note:(NSInteger)note velocity:(NSInteger)velocity {
  if (velocity <= 0 || channel == 10) return NO;
  if (_noteLearnBlocking.load(std::memory_order_acquire)) return YES;
  NSSet<NSString *> *blocked;
  {
    std::lock_guard<std::mutex> lock(_blockedNotesMutex);
    blocked = _blockedNotes;
  }
  if (blocked.count == 0) return NO;
  NSString *name = device ?: @"";
  return [blocked containsObject:[NSString stringWithFormat:@"%@|%ld|%ld", name, (long)channel, (long)note]]
      || [blocked containsObject:[NSString stringWithFormat:@"|%ld|%ld", (long)channel, (long)note]]
      || [blocked containsObject:[NSString stringWithFormat:@"%@|0|%ld", name, (long)note]]
      || [blocked containsObject:[NSString stringWithFormat:@"|0|%ld", (long)note]];
}

- (void)setCompatibilityMode:(BOOL)enabled {
  _compatibilityMode.store(enabled, std::memory_order_release);
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (runtime) runtime->setCompatibilityMode(enabled);
}

- (void)setLiteMode:(BOOL)enabled {
  std::scoped_lock lock(_controlMutex);
  _liteMode = enabled;
  if (_audioState && _audioState->runtime) _audioState->runtime->setLiteMode(enabled);
}

- (void)setSeamlessPresetSwitching:(BOOL)enabled {
  std::shared_ptr<AudioState> state;
  { std::scoped_lock lock(_controlMutex); state = _audioState; }
  if (state && state->runtime) state->runtime->setSeamlessPresetSwitching(enabled);
}

- (void)setPresetBankSounds:(NSArray<NSString *> *)paths usesOrgan:(BOOL)usesOrgan {
  std::shared_ptr<AudioState> state;
  { std::scoped_lock lock(_controlMutex); state = _audioState; }
  if (!state || !state->runtime) return;
  std::vector<std::string> files;
  files.reserve(paths.count);
  for (NSString *path in paths) if (path.length) files.emplace_back(path.UTF8String);
  state->runtime->setPresetBankSounds(std::move(files), usesOrgan);
}

- (BOOL)startRecordingToPath:(NSString *)path sources:(NSInteger)sources {
  std::scoped_lock lock(_controlMutex);
  if (!_audioState || !_audioState->runtime || path.length == 0 || sources <= 0) return NO;
  return _audioState->runtime->startRecording(path.fileSystemRepresentation,
                                              static_cast<std::uint32_t>(sources));
}

- (double)stopRecording {
  std::scoped_lock lock(_controlMutex);
  if (!_audioState || !_audioState->runtime) return -1;
  return _audioState->runtime->stopRecording();
}

- (BOOL)isRecording {
  std::scoped_lock lock(_controlMutex);
  return _audioState && _audioState->runtime && _audioState->runtime->recording();
}

- (double)recordingSeconds {
  std::scoped_lock lock(_controlMutex);
  return _audioState && _audioState->runtime ? _audioState->runtime->recordingSeconds() : 0;
}

#pragma mark - Entrada de voz (Vocoder)

- (NSArray<NSDictionary<NSString *, id> *> *)listAudioInputDevices {
  if (_hostedBridge) return @[];
#if TARGET_OS_MACCATALYST
  const auto system = inputDevice(nil);
  NSMutableArray *result = [NSMutableArray arrayWithObject:@{@"id": @"", @"name": @"Padrão do sistema",
      @"channels": @(system == kAudioObjectUnknown ? 0 : deviceChannels(system, kAudioDevicePropertyScopeInput))}];
  for (const auto device : audioDevices()) {
    const auto channels = deviceChannels(device, kAudioDevicePropertyScopeInput);
    NSString *uid = channels > 0 ? deviceText(device, kAudioDevicePropertyDeviceUID) : nil;
    if (uid == nil) continue;
    [result addObject:@{@"id": uid, @"name": deviceText(device, kAudioObjectPropertyName) ?: uid, @"channels": @(channels)}];
  }
  return result;
#else
  AVAudioSession *session = AVAudioSession.sharedInstance;
  NSMutableArray *result = [NSMutableArray arrayWithObject:@{@"id": @"", @"name": @"Padrão do sistema",
      @"channels": @(std::max<NSInteger>(1, session.inputNumberOfChannels))}];
  for (AVAudioSessionPortDescription *port in session.availableInputs) {
    const BOOL builtIn = [port.portType isEqualToString:AVAudioSessionPortBuiltInMic];
    [result addObject:@{@"id": port.UID, @"name": builtIn ? @"Microfone do aparelho" : port.portName,
        @"channels": @(std::max<NSUInteger>(1, port.channels.count))}];
  }
  return result;
#endif
}

// Category e entrada da sessão do iOS. Com _controlMutex.
- (void)applyInputSession {
#if !TARGET_OS_MACCATALYST
  AVAudioSession *session = AVAudioSession.sharedInstance;
  if (!bronzeSessionNeedsInput() && session.preferredInput != nil) [session setPreferredInput:nil error:nil];
  applyBronzeSessionCategory(session, _speakerOutput, nil);
  [session setActive:YES error:nil];
  applyBronzeSpeakerOverride(session, _speakerOutput);
  applyBronzePreferredInput(session);
  if (gBronzeVoiceCapture && session.maximumInputNumberOfChannels > 0 &&
      session.preferredInputNumberOfChannels != session.maximumInputNumberOfChannels)
    [session setPreferredInputNumberOfChannels:session.maximumInputNumberOfChannels error:nil];
#endif
}

- (void)setInputBrowsing:(BOOL)enabled {
  if (_hostedBridge) return;
  std::scoped_lock lock(_controlMutex);
  if (gBronzeInputBrowsing == enabled) return;
  const BOOL needed = bronzeSessionNeedsInput();
  gBronzeInputBrowsing = enabled;
  if (needed != bronzeSessionNeedsInput()) [self applyInputSession];
}

// Abre (ou reabre) a captura no aparelho escolhido. Com _controlMutex.
- (BOOL)openVoiceCapture {
  if (_voiceCapture == nil) _voiceCapture = [[BronzeVoiceCapture alloc] init];
  [_voiceCapture stop];
  _voiceFrames = 0;
  if (!_audioState || !_audioState->runtime) return NO;
  _voiceCapture->_channel.store(static_cast<int>(_voiceChannel));
  const auto voice = _audioState->runtime->voiceInput();
  const double rate = _audioState->sampleRate;
#if TARGET_OS_MACCATALYST
  const auto device = inputDevice(gBronzeVoiceInputUID);
  const unsigned frames = std::max<UInt32>(64, deviceBufferFrames(_audioEngine));
  _voiceDeviceUID = device == kAudioObjectUnknown ? @"" : deviceText(device, kAudioDevicePropertyDeviceUID);
  const BOOL opened = [_voiceCapture startDevice:device renderRate:rate renderFrames:frames bufferFrames:frames voice:voice];
#else
  AVAudioSession *session = AVAudioSession.sharedInstance;
  _voiceDeviceUID = [session.currentRoute.inputs.firstObject.UID copy] ?: @"";
  const auto frames = static_cast<unsigned>(std::max(64.0, std::ceil(session.IOBufferDuration * rate)));
  const BOOL opened = [_voiceCapture startWithRenderRate:rate renderFrames:frames voice:voice];
#endif
  if (opened && _voiceIsolation) [_voiceCapture setIsolation:YES];
  return opened;
}

- (BOOL)voiceIsolationAvailable { return [BronzeVoiceCapture isolationComponent] != nullptr; }

- (BOOL)setVoiceIsolation:(BOOL)enabled {
  if (_hostedBridge) return NO;
  std::scoped_lock lock(_controlMutex);
  _voiceIsolation = enabled;
  return _voiceCapture && _voiceCapture->_voice ? [_voiceCapture setIsolation:enabled] : YES;
}

- (BOOL)setVoiceCapture:(BOOL)enabled deviceId:(NSString *)deviceId channel:(NSInteger)channel {
  if (_hostedBridge) return NO;
  std::scoped_lock lock(_controlMutex);
  const BOOL sameDevice = [(gBronzeVoiceInputUID ?: @"") isEqualToString:deviceId ?: @""];
  @synchronized([HookKeysNativeEngine class]) { gBronzeVoiceInputUID = [deviceId copy]; }
  _voiceChannel = channel;
  if (_voiceCapture) _voiceCapture->_channel.store(static_cast<int>(channel));
  if (!enabled) {
    const BOOL was = gBronzeVoiceCapture;
    gBronzeVoiceCapture = NO;
    [_voiceCapture stop];
    if (was || (!sameDevice && gBronzeInputBrowsing)) [self applyInputSession];
    return YES;
  }
  if (gBronzeVoiceCapture && sameDevice && _voiceCapture && _voiceCapture->_voice) return YES;
  gBronzeVoiceCapture = YES;
  [self applyInputSession];
  return [self openVoiceCapture];
}

- (BOOL)refreshVoiceCapture {
  if (_hostedBridge) return YES;
  std::scoped_lock lock(_controlMutex);
  if (!gBronzeVoiceCapture) return YES;
  const auto frames = _voiceCapture && _voiceCapture->_voice ? _voiceCapture->_frames.load(std::memory_order_relaxed) : 0;
  const BOOL alive = frames != 0 && frames != _voiceFrames && _audioState && _voiceCapture->_voice == _audioState->runtime->voiceInput();
  _voiceFrames = frames;
#if TARGET_OS_MACCATALYST
  // Aparelho escolhido voltou, saiu ou o padrão do macOS mudou.
  NSString *wanted = deviceText(inputDevice(gBronzeVoiceInputUID), kAudioDevicePropertyDeviceUID) ?: @"";
  const BOOL sameRoute = [wanted isEqualToString:_voiceDeviceUID ?: @""];
#else
  AVAudioSession *session = AVAudioSession.sharedInstance;
  applyBronzePreferredInput(session);
  NSString *current = session.currentRoute.inputs.firstObject.UID ?: @"";
  const BOOL sameRoute = [current isEqualToString:_voiceDeviceUID ?: @""] && _voiceCapture && _voiceCapture->_rate == session.sampleRate &&
      _voiceCapture->_channels == session.inputNumberOfChannels;
#endif
  if (alive && sameRoute) return YES;
  return [self openVoiceCapture];
}

- (float)voiceInputPeak {
  std::unique_lock lock(_controlMutex, std::try_to_lock);
  const auto state = lock.owns_lock() ? _audioState : std::shared_ptr<AudioState>{};
  return state && state->runtime ? state->runtime->consumeVoiceInputPeak() : 0;
}

- (BOOL)setVocoder:(NSInteger)moduleIndex bands:(NSInteger)bands carrier:(NSInteger)carrier
        synthPatch:(NSArray<NSNumber *> *)patch synthHoldMs:(float)holdMs synthOptions:(NSInteger)options
         voiceGain:(float)voiceGain formant:(float)formant attackMs:(float)attackMs releaseMs:(float)releaseMs
        consonants:(float)consonants mix:(float)mix gateDb:(float)gateDb ensemble:(float)ensemble {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (!runtime || moduleIndex < 0) return NO;
  hook_keys::VocoderSettings settings;
  settings.bands = static_cast<std::uint8_t>(bands);
  settings.carrier = static_cast<std::uint8_t>(std::clamp<NSInteger>(carrier, 0, hook_keys::VocoderSettings::carrierCount - 1));
  if (patch.count == settings.synthPatch.patch.size()) {
    for (NSUInteger i = 0; i < patch.count; ++i) settings.synthPatch.patch[i] = patch[i].floatValue;
    settings.synthPatch.holdMs = holdMs;
    settings.synthPatch.options = static_cast<unsigned>(options);
  }
  settings.voiceGainDb = voiceGain;
  settings.formant = formant;
  settings.attackMs = attackMs;
  settings.releaseMs = releaseMs;
  settings.consonants = consonants;
  settings.mix = mix;
  settings.gateDb = gateDb;
  settings.ensemble = ensemble;
  return runtime->setVocoder(static_cast<std::size_t>(moduleIndex), settings);
}

- (void)removeVocoder:(NSInteger)moduleIndex {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (runtime && moduleIndex >= 0) runtime->removeVocoder(static_cast<std::size_t>(moduleIndex));
}

- (NSArray<NSNumber *> *)vocoderLevels:(NSInteger)moduleIndex {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (!runtime || moduleIndex < 0) return @[];
  std::array<float, hook_keys::VocoderModule::kMaximumBands> bands{};
  float peak = 0;
  bool gate = false;
  const unsigned count = runtime->consumeVocoderLevels(static_cast<std::size_t>(moduleIndex), bands.data(),
      static_cast<unsigned>(bands.size()), peak, gate);
  if (count == 0) return @[];
  NSMutableArray *result = [NSMutableArray arrayWithObjects:@(peak), @(gate ? 1 : 0), nil];
  for (unsigned b = 0; b < count; ++b) [result addObject:@(bands[b])];
  return result;
}

- (void)setMicrophoneCapture:(BOOL)enabled {
#if !TARGET_OS_MACCATALYST
  if (_hostedBridge) return;
  std::scoped_lock lock(_controlMutex);
  if (gBronzeMicrophoneCapture == enabled) return;
  gBronzeMicrophoneCapture = enabled;
  AVAudioSession *session = AVAudioSession.sharedInstance;
  applyBronzeSessionCategory(session, _speakerOutput, nil);
  [session setActive:YES error:nil];
  applyBronzeSpeakerOverride(session, _speakerOutput);
  applyBronzePreferredInput(session);
#else
  (void)enabled;
#endif
}

+ (void)setPreferredMicrophoneInput:(NSString *)uid {
  @synchronized(self) { gBronzePreferredInputUID = [uid copy]; }
}

+ (BOOL)encodeMP3FromWav:(NSString *)source to:(NSString *)destination {
  NSError *error = nil;
  AVAudioFile *file = [[AVAudioFile alloc] initForReading:[NSURL fileURLWithPath:source] error:&error];
  if (!file) return NO;
  const int channels = static_cast<int>(file.processingFormat.channelCount);
  if (channels < 1 || channels > 2 || file.length <= 0) return NO;
  const int inputRate = static_cast<int>(std::lround(file.processingFormat.sampleRate));
  const int outputRate = inputRate == 32000 || inputRate == 44100 ? inputRate : 48000;
  lame_t encoder = lame_init();
  if (!encoder) return NO;
  lame_set_in_samplerate(encoder, inputRate);
  lame_set_out_samplerate(encoder, outputRate);
  lame_set_num_channels(encoder, channels);
  lame_set_VBR(encoder, vbr_off);
  lame_set_brate(encoder, 320);
  lame_set_quality(encoder, 0);
  lame_set_mode(encoder, channels == 1 ? MONO : JOINT_STEREO);
  lame_set_bWriteVbrTag(encoder, 1);
  lame_set_write_id3tag_automatic(encoder, 0);
  FILE *output = nullptr;
  BOOL ok = lame_init_params(encoder) >= 0 && lame_get_brate(encoder) == 320;
  if (ok) { output = fopen(destination.fileSystemRepresentation, "wb"); ok = output != nullptr; }
  AVAudioPCMBuffer *buffer = [[AVAudioPCMBuffer alloc] initWithPCMFormat:file.processingFormat frameCapacity:4096];
  std::vector<unsigned char> encoded(16384);
  while (ok && file.framePosition < file.length) {
    if (![file readIntoBuffer:buffer frameCount:4096 error:&error]) { ok = NO; break; }
    if (buffer.frameLength == 0) break;
    const int bytes = lame_encode_buffer_ieee_float(encoder, buffer.floatChannelData[0],
        buffer.floatChannelData[channels > 1 ? 1 : 0], static_cast<int>(buffer.frameLength),
        encoded.data(), static_cast<int>(encoded.size()));
    if (bytes < 0 || fwrite(encoded.data(), 1, bytes, output) != static_cast<size_t>(bytes)) { ok = NO; break; }
  }
  if (ok) {
    const int bytes = lame_encode_flush(encoder, encoded.data(), static_cast<int>(encoded.size()));
    ok = bytes >= 0 && fwrite(encoded.data(), 1, bytes, output) == static_cast<size_t>(bytes);
  }
  if (ok) {
    // Tag LAME no começo: players tiram o atraso do codificador (gapless).
    const auto bytes = lame_get_lametag_frame(encoder, encoded.data(), encoded.size());
    ok = bytes > 0 && bytes <= encoded.size() && fseek(output, 0, SEEK_SET) == 0 &&
         fwrite(encoded.data(), 1, bytes, output) == bytes;
  }
  if (output && fclose(output) != 0) ok = NO;
  lame_close(encoder);
  if (!ok) [[NSFileManager defaultManager] removeItemAtPath:destination error:nil];
  return ok;
}

- (void)stopAllNotes {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (runtime) runtime->stopAllNotes();
}

- (void)createMidiClient {
  __weak HookKeysNativeEngine *weakSelf = self;
  OSStatus status = MIDIClientCreateWithBlock(CFSTR("Bronze Keys MIDI"), &_midiClient, ^(const MIDINotification *) {
    HookKeysNativeEngine *strongSelf = weakSelf;
    if (!strongSelf) return;
    dispatch_async(dispatch_get_main_queue(), ^{
      [strongSelf reconnectMidiSources];
      if (strongSelf.onMidiDevicesChanged) strongSelf.onMidiDevicesChanged();
    });
  });
  if (status != noErr) return;
  status = MIDIInputPortCreate(_midiClient, CFSTR("Bronze Keys Input"),
                              [](const MIDIPacketList *packets, void *readRefCon, void *sourceRefCon) {
    auto *engine = (__bridge HookKeysNativeEngine *)readRefCon;
    const NSInteger slot = std::clamp<NSInteger>(reinterpret_cast<uintptr_t>(sourceRefCon) - 1, 0, 2);
    const MIDIPacket *packet = &packets->packet[0];
    for (UInt32 packetIndex = 0; packetIndex < packets->numPackets; ++packetIndex) {
      for (UInt16 byteIndex = 0; byteIndex < packet->length; ++byteIndex) {
        [engine parseMidiByte:packet->data[byteIndex] slot:slot timestamp:packet->timeStamp];
      }
      packet = MIDIPacketNext(packet);
    }
  }, (__bridge void *)self, &_midiInputPort);
  if (status == noErr) [self reconnectMidiSources];
}

- (void)reconnectMidiSources {
  if (_midiInputPort == 0) return;
  const ItemCount count = MIDIGetNumberOfSources();
  for (ItemCount index = 0; index < count; ++index) MIDIPortDisconnectSource(_midiInputPort, MIDIGetSource(index));
  for (auto &parser : _parsers) parser = {};
  for (ItemCount index = 0; index < count; ++index) {
    MIDIEndpointRef source = MIDIGetSource(index);
    NSString *identifier = endpointId(source);
    for (NSInteger slot = 0; slot < kMidiSlotCount; ++slot) {
      id selected = slot < _selectedDeviceIds.count ? _selectedDeviceIds[slot] : nil;
      if ([selected isKindOfClass:NSString.class] && [selected isEqualToString:identifier]) {
        MIDIPortConnectSource(_midiInputPort, source, reinterpret_cast<void *>(slot + 1));
      }
    }
  }
}

- (void)parseMidiByte:(uint8_t)value slot:(NSInteger)slot timestamp:(uint64_t)timestamp {
  if (value >= 0xf8) return;
  MidiParser &parser = _parsers[static_cast<std::size_t>(slot)];
  if ((value & 0x80) != 0) {
    parser.runningStatus = value < 0xf0 ? value : 0;
    parser.firstData = -1;
    return;
  }
  if (parser.runningStatus == 0) return;
  const int type = parser.runningStatus & 0xf0;
  if (type == 0xc0 || type == 0xd0) {
    [self dispatchMidiStatus:parser.runningStatus data1:value data2:0 slot:slot timestamp:timestamp];
    return;
  }
  if (parser.firstData < 0) {
    parser.firstData = value;
    return;
  }
  [self dispatchMidiStatus:parser.runningStatus data1:parser.firstData data2:value slot:slot timestamp:timestamp];
  parser.firstData = -1;
}

- (void)dispatchMidiStatus:(uint8_t)status data1:(uint8_t)data1 data2:(uint8_t)data2
                      slot:(NSInteger)slot timestamp:(uint64_t)timestamp {
  const NSInteger type = status & 0xf0;
  const bool blockedProgramChange = type == 0xc0 && _compatibilityMode.load(std::memory_order_acquire);
  // Modo Learn Note: a nota do preset só troca o preset; o Swift recebe a cópia em notifyMidiStatus.
  bool blockedNote = false;
  if (type == 0x90 && data2 > 0) {
    NSString *deviceId = _hostedBridge ? @"daw" :
        (slot < _selectedDeviceIds.count && [_selectedDeviceIds[slot] isKindOfClass:NSString.class]
             ? _selectedDeviceIds[slot] : @"");
    blockedNote = [self isNoteOnBlockedFromDevice:deviceId channel:(status & 0x0f) + 1 note:data1 velocity:data2];
  }
  if (!blockedProgramChange && !blockedNote) {
    [self sendMidiFromSlot:slot status:status data1:data1 data2:data2 timestamp:timestamp];
  }
  [self notifyMidiStatus:status data1:data1 data2:data2 slot:slot];
}

- (void)notifyMidiStatus:(uint8_t)status data1:(uint8_t)data1 data2:(uint8_t)data2 slot:(NSInteger)slot {
  const NSInteger type = status & 0xf0;
  NSString *deviceId = _hostedBridge ? @"daw" :
      (slot < _selectedDeviceIds.count && [_selectedDeviceIds[slot] isKindOfClass:NSString.class]
           ? _selectedDeviceIds[slot] : @"");
  const NSInteger channel = (status & 0x0f) + 1;
  if ((type == 0x80 || type == 0x90) && self.onMidiNote) {
    const NSInteger velocity = type == 0x90 ? data2 : 0;
    self.onMidiNote(slot, deviceId, channel, data1, velocity);
  } else if (type == 0xb0 && self.onMidiControl) {
    self.onMidiControl(slot, deviceId, channel, data1, data2);
  } else if (type == 0xc0 && self.onMidiProgram) {
    self.onMidiProgram(slot, deviceId, channel, data1);
  } else if (type == 0xe0 && self.onMidiPitch) {
    self.onMidiPitch(slot, deviceId, channel, (data1 & 0x7f) | ((data2 & 0x7f) << 7));
  }
}

#pragma mark - Bronze Drummer

- (hook_keys::DrummerBus *)drummerBus:(NSInteger)moduleIndex {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (!runtime || moduleIndex < 0 || moduleIndex >= static_cast<NSInteger>(hook_keys::kModuleCount)) return nullptr;
  return runtime->drummer(static_cast<std::size_t>(moduleIndex));
}

- (BOOL)enableDrummer:(NSInteger)moduleIndex {
  return [self drummerBus:moduleIndex] != nullptr;
}

- (void)disableDrummer:(NSInteger)moduleIndex {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (runtime && moduleIndex >= 0 && moduleIndex < static_cast<NSInteger>(hook_keys::kModuleCount))
    runtime->removeDrummer(static_cast<std::size_t>(moduleIndex));
}

- (BOOL)loadDrummerSoundFontAtPath:(NSString *)path moduleIndex:(NSInteger)moduleIndex channel:(NSInteger)channel {
  auto *bus = [self drummerBus:moduleIndex];
  return bus && channel >= 0 && path.length > 0 && bus->loadChannelSoundFont(static_cast<std::size_t>(channel), path.UTF8String);
}

- (BOOL)loadDrummerSampleAtPath:(NSString *)path moduleIndex:(NSInteger)moduleIndex channel:(NSInteger)channel {
  std::scoped_lock lock(_controlMutex);
  auto *bus = [self drummerBus:moduleIndex];
  if (!bus || channel < 0 || path.length == 0 || !_audioState) return NO;
  std::vector<float> stereo;
  if (!decodeEffectFile(path, _audioState->sampleRate, stereo) || stereo.size() < 4) return NO;
  return bus->loadChannelSample(static_cast<std::size_t>(channel), stereo.data(), stereo.size() / 2, path.UTF8String);
}

- (void)clearDrummerChannel:(NSInteger)channel moduleIndex:(NSInteger)moduleIndex {
  if (auto *bus = [self drummerBus:moduleIndex]; bus && channel >= 0) bus->clearChannel(static_cast<std::size_t>(channel));
}

- (BOOL)configureDrummerMix:(NSInteger)moduleIndex channel:(NSInteger)channel gain:(float)gain pan:(float)pan tuning:(float)tuning {
  auto *bus = [self drummerBus:moduleIndex];
  if (!bus || channel < 0 || channel > static_cast<NSInteger>(hook_keys::DrummerBus::kMasterIndex)) return NO;
  bus->setChannelMix(static_cast<std::size_t>(channel), gain, pan, tuning);
  return YES;
}

- (BOOL)configureDrummerEnvelope:(NSInteger)moduleIndex channel:(NSInteger)channel enabled:(BOOL)enabled
                        attackMs:(float)attackMs decayMs:(float)decayMs sustainDb:(float)sustainDb
                       sustainMs:(float)sustainMs releaseMs:(float)releaseMs {
  auto *bus = [self drummerBus:moduleIndex];
  if (!bus || channel < 0 || channel >= static_cast<NSInteger>(hook_keys::DrummerBus::kChannels)) return NO;
  bus->setChannelEnvelope(static_cast<std::size_t>(channel), enabled != NO, attackMs, decayMs, sustainDb, sustainMs, releaseMs);
  return YES;
}

- (BOOL)configureDrummerStrikeMode:(NSInteger)moduleIndex channel:(NSInteger)channel mode:(NSInteger)mode {
  auto *bus = [self drummerBus:moduleIndex];
  if (!bus || channel < 0 || channel >= static_cast<NSInteger>(hook_keys::DrummerBus::kChannels)) return NO;
  bus->setChannelStrikeMode(static_cast<std::size_t>(channel), static_cast<int>(mode));
  return YES;
}

- (BOOL)configureDrummerVelocityDepth:(NSInteger)moduleIndex depth:(float)depth {
  auto *bus = [self drummerBus:moduleIndex];
  if (!bus) return NO;
  bus->setKitVelocityDepth(depth);
  return YES;
}

- (BOOL)configureDrummerEffects:(NSInteger)moduleIndex channel:(NSInteger)channel
                      eqEnabled:(BOOL)eqEnabled types:(NSArray<NSNumber *> *)types frequencies:(NSArray<NSNumber *> *)frequencies
                          gains:(NSArray<NSNumber *> *)gains qualities:(NSArray<NSNumber *> *)qualities cutStages:(NSArray<NSNumber *> *)cutStages
              compressorEnabled:(BOOL)compressorEnabled compressor:(NSArray<NSNumber *> *)compressor
                  reverbEnabled:(BOOL)reverbEnabled impulse:(NSInteger)impulse reverbMix:(float)reverbMix
                    reverbDecay:(float)reverbDecay reverbLowCut:(float)reverbLowCut reverbMod:(float)reverbMod
                   delayEnabled:(BOOL)delayEnabled delaySync:(BOOL)delaySync delayMs:(float)delayMs
                 beatMultiplier:(float)beatMultiplier feedback:(float)feedback delayMix:(float)delayMix {
  auto *bus = [self drummerBus:moduleIndex];
  if (!bus || channel < 0 || channel > static_cast<NSInteger>(hook_keys::DrummerBus::kMasterIndex) || types.count != 5 ||
      frequencies.count != 5 || gains.count != 5 || qualities.count != 5 || cutStages.count != 5 || compressor.count != 6 ||
      impulse < 0 || impulse >= hook_keys::ReverbConfig::kImpulseCount) return NO;
  auto effects = hook_keys::DrummerBus::neutralEffects();
  effects.equalizer.enabled = eqEnabled;
  for (NSUInteger index = 0; index < 5; ++index) {
    const auto type = types[index].integerValue;
    const auto stages = cutStages[index].integerValue;
    if (type < 0 || type > 4 || stages < 1 || stages > 8) return NO;
    effects.equalizer.bands[index] = {true, static_cast<hook_keys::EqBandType>(type), frequencies[index].floatValue,
        gains[index].floatValue, qualities[index].floatValue, static_cast<std::uint8_t>(stages)};
  }
  effects.compressor = {compressorEnabled != NO, compressor[0].floatValue, compressor[1].floatValue,
      compressor[2].floatValue, compressor[3].floatValue, compressor[4].floatValue, compressor[5].floatValue};
  effects.reverb.enabled = reverbEnabled;
  effects.reverb.impulse = static_cast<std::uint8_t>(impulse);
  effects.reverb.mix = reverbMix;
  effects.reverb.tail = reverbDecay;
  effects.reverb.lowCutHz = std::max(20.0f, reverbLowCut);
  effects.reverb.mod = std::max(0.0f, reverbMod);
  effects.delay.enabled = delayEnabled;
  effects.delay.sync = delaySync;
  effects.delay.delayMs = delayMs;
  effects.delay.beatMultiplier = beatMultiplier;
  effects.delay.feedback = feedback;
  effects.delay.mix = delayMix;
  return bus->setEffects(static_cast<std::size_t>(channel), effects);
}

- (BOOL)triggerDrummer:(NSInteger)moduleIndex channel:(NSInteger)channel key:(NSInteger)key velocity:(NSInteger)velocity {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (!runtime || moduleIndex < 0 || channel < 0 || key < 0 || key > 127 || velocity <= 0) return NO;
  return runtime->triggerDrummer(static_cast<std::size_t>(moduleIndex), static_cast<std::size_t>(channel),
      static_cast<std::uint8_t>(key), static_cast<std::uint8_t>(std::min<NSInteger>(velocity, 127)));
}

- (NSArray<NSNumber *> *)drummerMeterLevels:(NSInteger)moduleIndex {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  std::array<float, hook_keys::DrummerBus::kPeakCount> peaks{};
  if (!runtime || moduleIndex < 0 || !runtime->consumeDrummerPeaks(static_cast<std::size_t>(moduleIndex), peaks.data(), peaks.size())) return @[];
  NSMutableArray<NSNumber *> *values = [NSMutableArray arrayWithCapacity:peaks.size()];
  for (const auto peak : peaks) [values addObject:@(peak)];
  return values;
}

- (BOOL)chokeDrummer:(NSInteger)moduleIndex channel:(NSInteger)channel key:(NSInteger)key {
  auto *runtime = _audioState ? _audioState->activeRuntime.load(std::memory_order_acquire) : nullptr;
  if (!runtime || moduleIndex < 0 || channel < 0 || key < 0 || key > 127) return NO;
  return runtime->chokeDrummer(static_cast<std::size_t>(moduleIndex), static_cast<std::size_t>(channel), static_cast<std::uint8_t>(key));
}

@end
