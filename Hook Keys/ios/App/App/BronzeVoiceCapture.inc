// Incluído por HookKeysNativeEngine.mm. Captura da voz do Vocoder num aparelho próprio, sem
// mexer na saída: o AVAudioEngine continua dono da saída e o LiveVoiceInput acerta os dois
// relógios. Mesmo desenho do CatLive (JarasMobileAudioInput no iPad, JarasMacAudioInput no Mac).
@interface BronzeVoiceCapture : NSObject {
@public
  std::shared_ptr<hook_keys::LiveVoiceInput> _voice;
  std::vector<float> _mono;
  // Isolador de voz da Apple (rede neural do sistema): separa a voz dos instrumentos e do
  // barulho. Atrasa a voz em ~56 ms. Nulo até ser ligado pela primeira vez nesta captura.
  AudioUnit _isolationUnit;
  std::atomic<AudioUnit> _isolation;
  std::atomic<bool> _isolate;
  std::vector<float> _isolated;
  double _isolationTime;
  float _isolationMix;
  std::atomic<std::uint64_t> _frames;
  std::atomic<int> _channel; // -1 = soma de todas as entradas
  NSInteger _channels;
  double _rate;
#if TARGET_OS_MACCATALYST
  AudioDeviceID _device;
  AudioDeviceIOProcID _process;
#else
  AudioUnit _unit;
  AVAudioPCMBuffer *_buffer;
#endif
}
@end

@implementation BronzeVoiceCapture

static OSStatus bronzeVoiceIsolationInput(void *context, AudioUnitRenderActionFlags *, const AudioTimeStamp *,
                                          UInt32, UInt32 frames, AudioBufferList *data) {
  auto *capture = (__bridge BronzeVoiceCapture *)context;
  for (UInt32 b = 0; b < data->mNumberBuffers; ++b)
    if (data->mBuffers[b].mData) std::copy_n(capture->_mono.data(), std::min<std::size_t>(frames, capture->_mono.size()),
                                              static_cast<float *>(data->mBuffers[b].mData));
  return noErr;
}

// Thread da captura: troca `_mono` pela voz isolada, com passagem de 15 ms ao ligar e desligar.
static void bronzeVoiceIsolate(BronzeVoiceCapture *capture, UInt32 frames) {
  auto unit = capture->_isolation.load(std::memory_order_acquire);
  const float target = unit && capture->_isolate.load(std::memory_order_relaxed) ? 1.0f : 0.0f;
  if (!unit || (target == 0.0f && capture->_isolationMix == 0.0f)) return;
  AudioBufferList list{1, {{1, static_cast<UInt32>(frames * sizeof(float)), capture->_isolated.data()}}};
  AudioTimeStamp time{};
  time.mSampleTime = capture->_isolationTime;
  time.mFlags = kAudioTimeStampSampleTimeValid;
  AudioUnitRenderActionFlags flags = 0;
  if (AudioUnitRender(unit, &flags, &time, 0, frames, &list) != noErr) return;
  capture->_isolationTime += frames;
  const auto *isolated = static_cast<const float *>(list.mBuffers[0].mData);
  const float step = 1.0f / static_cast<float>(std::max(1.0, capture->_rate * .015));
  for (UInt32 n = 0; n < frames; ++n) {
    capture->_isolationMix = std::clamp(capture->_isolationMix + (target > .5f ? step : -step), 0.0f, 1.0f);
    capture->_mono[n] += (isolated[n] - capture->_mono[n]) * capture->_isolationMix;
  }
}

// Thread da captura: planos ou intercalado, tudo vira um canal só.
static void bronzeVoiceDeliver(BronzeVoiceCapture *capture, const AudioBufferList *data, UInt32 frames) {
  const int wanted = capture->_channel.load(std::memory_order_relaxed);
  while (frames > 0) {
    const auto count = std::min<UInt32>(frames, static_cast<UInt32>(capture->_mono.size()));
    std::fill_n(capture->_mono.data(), count, 0.0f);
    int first = 0;
    for (UInt32 b = 0; b < data->mNumberBuffers; ++b) {
      const auto &buffer = data->mBuffers[b];
      const int channels = static_cast<int>(std::max<UInt32>(1, buffer.mNumberChannels));
      const auto *samples = static_cast<const float *>(buffer.mData);
      const UInt32 available = samples ? buffer.mDataByteSize / (sizeof(float) * channels) : 0;
      for (int c = 0; c < channels; ++c) {
        if (wanted >= 0 && first + c != wanted) continue;
        for (UInt32 n = 0; n < std::min(count, available); ++n) capture->_mono[n] += samples[n * channels + c];
      }
      first += channels;
    }
    bronzeVoiceIsolate(capture, count);
    capture->_voice->push(capture->_mono.data(), count);
    capture->_frames.fetch_add(count, std::memory_order_relaxed);
    if (frames > count) break; // bloco maior que o preparado: o anel recomeça sozinho
    frames -= count;
  }
}

- (instancetype)init {
  if ((self = [super init])) {
    _mono.resize(4096); _isolated.resize(4096);
    _channel.store(-1); _frames.store(0); _isolation.store(nullptr); _isolate.store(false);
  }
  return self;
}

+ (AudioComponent)isolationComponent {
  // kAudioUnitSubType_AUSoundIsolation: iOS 16 e macOS 13 em diante.
  AudioComponentDescription description{kAudioUnitType_Effect, 'vois', kAudioUnitManufacturer_Apple, 0, 0};
  return AudioComponentFindNext(nullptr, &description);
}

// Fora da thread de áudio. O isolador nasce na primeira vez e fica até a captura parar.
- (BOOL)setIsolation:(BOOL)enabled {
  _isolate.store(enabled);
  if (!enabled || _isolationUnit != nullptr) return YES;
  auto component = [BronzeVoiceCapture isolationComponent];
  if (!component || !(_rate > 0) || AudioComponentInstanceNew(component, &_isolationUnit) != noErr) { _isolationUnit = nullptr; return NO; }
  AudioStreamBasicDescription format{_rate, kAudioFormatLinearPCM,
      static_cast<AudioFormatFlags>(kAudioFormatFlagsNativeFloatPacked) | static_cast<AudioFormatFlags>(kAudioFormatFlagIsNonInterleaved),
      sizeof(float), 1, sizeof(float), 1, 32, 0};
  UInt32 maximum = static_cast<UInt32>(_mono.size());
  AURenderCallbackStruct callback{bronzeVoiceIsolationInput, (__bridge void *)self};
  const BOOL ready =
      AudioUnitSetProperty(_isolationUnit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &format, sizeof(format)) == noErr &&
      AudioUnitSetProperty(_isolationUnit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0, &format, sizeof(format)) == noErr &&
      AudioUnitSetProperty(_isolationUnit, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0, &maximum, sizeof(maximum)) == noErr &&
      AudioUnitSetProperty(_isolationUnit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &callback, sizeof(callback)) == noErr &&
      AudioUnitInitialize(_isolationUnit) == noErr;
  if (!ready) {
    AudioComponentInstanceDispose(_isolationUnit);
    _isolationUnit = nullptr;
    return NO;
  }
  _isolationTime = 0;
  _isolation.store(_isolationUnit, std::memory_order_release);
  return YES;
}

// Só com a captura parada.
- (void)releaseIsolation {
  _isolation.store(nullptr);
  _isolationMix = 0;
  if (_isolationUnit == nullptr) return;
  AudioUnitUninitialize(_isolationUnit);
  AudioComponentInstanceDispose(_isolationUnit);
  _isolationUnit = nullptr;
}

#if TARGET_OS_MACCATALYST
static OSStatus bronzeVoiceMac(AudioObjectID, const AudioTimeStamp *, const AudioBufferList *input,
                               const AudioTimeStamp *, AudioBufferList *, const AudioTimeStamp *, void *context) {
  if (input == nullptr || input->mNumberBuffers == 0) return noErr;
  const auto &first = input->mBuffers[0];
  const UInt32 frames = first.mDataByteSize / (sizeof(float) * std::max<UInt32>(1, first.mNumberChannels));
  bronzeVoiceDeliver((__bridge BronzeVoiceCapture *)context, input, frames);
  return noErr;
}

- (BOOL)startDevice:(AudioDeviceID)device renderRate:(double)renderRate renderFrames:(unsigned)renderFrames
       bufferFrames:(unsigned)bufferFrames voice:(std::shared_ptr<hook_keys::LiveVoiceInput>)voice {
  [self stop];
  if (device == kAudioObjectUnknown || !voice) return NO;
  AudioObjectPropertyAddress address{kAudioDevicePropertyNominalSampleRate, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
  Float64 rate = 0;
  UInt32 bytes = sizeof(rate);
  if (AudioObjectGetPropertyData(device, &address, 0, nullptr, &bytes, &rate) != noErr || !(rate > 0)) return NO;
  // Buffer da entrada igual ao da saída, dentro do que a placa aceita (como o CatLive).
  AudioValueRange range{};
  bytes = sizeof(range);
  address.mSelector = kAudioDevicePropertyBufferFrameSizeRange;
  if (AudioObjectGetPropertyData(device, &address, 0, nullptr, &bytes, &range) == noErr && range.mMaximum >= range.mMinimum)
    bufferFrames = static_cast<unsigned>(std::clamp<double>(bufferFrames, range.mMinimum, range.mMaximum));
  address.mSelector = kAudioDevicePropertyBufferFrameSize;
  UInt32 current = 0;
  bytes = sizeof(current);
  if (AudioObjectGetPropertyData(device, &address, 0, nullptr, &bytes, &current) == noErr && current > bufferFrames) {
    UInt32 wanted = bufferFrames;
    AudioObjectSetPropertyData(device, &address, 0, nullptr, sizeof(wanted), &wanted);
    bytes = sizeof(current);
    AudioObjectGetPropertyData(device, &address, 0, nullptr, &bytes, &current);
  }
  if (!voice->open(rate, renderRate, std::max<UInt32>(current, 16), renderFrames)) return NO;
  _voice = voice;
  _rate = rate;
  _device = device;
  if (AudioDeviceCreateIOProcID(device, bronzeVoiceMac, (__bridge void *)self, &_process) != noErr || _process == nullptr ||
      AudioDeviceStart(device, _process) != noErr) {
    [self stop];
    return NO;
  }
  return YES;
}

- (void)stop {
  if (_process) {
    AudioDeviceStop(_device, _process);
    AudioDeviceDestroyIOProcID(_device, _process);
    _process = nullptr;
  }
  _device = kAudioObjectUnknown;
  [self releaseIsolation];
  if (_voice) _voice->close();
  _voice.reset();
}
#else
static OSStatus bronzeVoiceMobile(void *context, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *time,
                                  UInt32, UInt32 frames, AudioBufferList *) {
  auto *capture = (__bridge BronzeVoiceCapture *)context;
  if (frames > capture->_buffer.frameCapacity) return kAudioUnitErr_TooManyFramesToProcess;
  capture->_buffer.frameLength = frames;
  auto *list = capture->_buffer.mutableAudioBufferList;
  const auto status = AudioUnitRender(capture->_unit, flags, time, 1, frames, list);
  if (status == noErr) bronzeVoiceDeliver(capture, list, frames);
  return status;
}

- (BOOL)startWithRenderRate:(double)renderRate renderFrames:(unsigned)renderFrames
                      voice:(std::shared_ptr<hook_keys::LiveVoiceInput>)voice {
  [self stop];
  AVAudioSession *session = AVAudioSession.sharedInstance;
  const double rate = session.sampleRate;
  const auto channels = static_cast<AVAudioChannelCount>(std::clamp<NSInteger>(session.inputNumberOfChannels, 0, 64));
  if (!voice || !(rate > 0) || channels == 0) return NO;
  AudioComponentDescription description{kAudioUnitType_Output, kAudioUnitSubType_RemoteIO, kAudioUnitManufacturer_Apple, 0, 0};
  auto component = AudioComponentFindNext(nullptr, &description);
  if (!component || AudioComponentInstanceNew(component, &_unit) != noErr) { _unit = nullptr; return NO; }
  UInt32 enabled = 1, disabled = 0, maximum = 4096;
  AVAudioFormat *format = nil;
  if (channels > 2) {
    // Placa com mais de 2 entradas: o formato só existe com um layout de canais.
    auto layout = [[AVAudioChannelLayout alloc] initWithLayoutTag:kAudioChannelLayoutTag_DiscreteInOrder | channels];
    format = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:rate channelLayout:layout];
  } else {
    format = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:rate channels:channels];
  }
  _buffer = format ? [[AVAudioPCMBuffer alloc] initWithPCMFormat:format frameCapacity:maximum] : nil;
  std::vector<SInt32> map(channels);
  for (UInt32 c = 0; c < channels; ++c) map[c] = static_cast<SInt32>(c);
  AURenderCallbackStruct callback{bronzeVoiceMobile, (__bridge void *)self};
  const auto period = static_cast<unsigned>(std::max(16.0, std::ceil(session.IOBufferDuration * rate)));
  const BOOL ready = _buffer != nil &&
      AudioUnitSetProperty(_unit, kAudioOutputUnitProperty_EnableIO, kAudioUnitScope_Input, 1, &enabled, sizeof(enabled)) == noErr &&
      AudioUnitSetProperty(_unit, kAudioOutputUnitProperty_EnableIO, kAudioUnitScope_Output, 0, &disabled, sizeof(disabled)) == noErr &&
      AudioUnitSetProperty(_unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 1, format.streamDescription, sizeof(AudioStreamBasicDescription)) == noErr &&
      AudioUnitSetProperty(_unit, kAudioOutputUnitProperty_ChannelMap, kAudioUnitScope_Input, 1, map.data(), static_cast<UInt32>(map.size() * sizeof(SInt32))) == noErr &&
      AudioUnitSetProperty(_unit, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0, &maximum, sizeof(maximum)) == noErr &&
      AudioUnitSetProperty(_unit, kAudioOutputUnitProperty_SetInputCallback, kAudioUnitScope_Global, 1, &callback, sizeof(callback)) == noErr &&
      voice->open(rate, renderRate, period, renderFrames);
  _voice = voice;
  _rate = rate;
  _channels = channels;
  if (!ready || AudioUnitInitialize(_unit) != noErr || AudioOutputUnitStart(_unit) != noErr) { [self stop]; return NO; }
  return YES;
}

- (void)stop {
  if (_unit) {
    AudioOutputUnitStop(_unit);
    AudioUnitUninitialize(_unit);
    AudioComponentInstanceDispose(_unit);
    _unit = nullptr;
  }
  _buffer = nil;
  [self releaseIsolation];
  if (_voice) _voice->close();
  _voice.reset();
}
#endif
- (void)dealloc { [self stop]; }
@end
