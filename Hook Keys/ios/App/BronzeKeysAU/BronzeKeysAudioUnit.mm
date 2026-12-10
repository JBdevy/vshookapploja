#import "BronzeKeysAudioUnit.h"

#import <AVFoundation/AVFoundation.h>

#include "HookKeysHostedRender.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace {

// Dados que o bloco de render usa. Só mudam com os recursos de render
// desalocados, quando a DAW não chama o render.
struct RenderState final {
  void *engineContext = nullptr;
  AUHostMusicalContextBlock musicalContext = nil;
  std::vector<float> left;
  std::vector<float> right;
};

void handleEvent(void *context, const AURenderEvent *event) {
  if (event->head.eventType != AURenderEventMIDI) return;
  const AUMIDIEvent &midi = event->MIDI;
  if (midi.length == 0) return;
  const std::uint8_t status = midi.data[0];
  if (status < 0x80 || status >= 0xf0) return;
  const std::uint8_t data1 = midi.length > 1 ? midi.data[1] : 0;
  const std::uint8_t data2 = midi.length > 2 ? midi.data[2] : 0;
  hook_keys_hosted::midi(context, status, data1, data2);
}

} // namespace

@implementation BronzeKeysAudioUnit {
  AUAudioUnitBus *_outputBus;
  AUAudioUnitBusArray *_outputBusArray;
  HookKeysNativeEngine *_engine;
  std::shared_ptr<RenderState> _renderState;
}

- (instancetype)initWithComponentDescription:(AudioComponentDescription)componentDescription
                                     options:(AudioComponentInstantiationOptions)options
                                       error:(NSError **)outError {
  self = [super initWithComponentDescription:componentDescription options:options error:outError];
  if (self == nil) return nil;
  AVAudioFormat *format = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:48000.0 channels:2];
  _outputBus = [[AUAudioUnitBus alloc] initWithFormat:format error:outError];
  if (_outputBus == nil) return nil;
  _outputBus.maximumChannelCount = 2;
  _outputBusArray = [[AUAudioUnitBusArray alloc] initWithAudioUnit:self
                                                           busType:AUAudioUnitBusTypeOutput
                                                            busses:@[_outputBus]];
  _engine = [[HookKeysNativeEngine alloc] initHosted];
  _renderState = std::make_shared<RenderState>();
  _renderState->engineContext = _engine.hostedRenderContext;
  self.maximumFramesToRender = 4096;
  return self;
}

- (HookKeysNativeEngine *)engine {
  return _engine;
}

- (AUAudioUnitBusArray *)outputBusses {
  return _outputBusArray;
}

- (NSArray<NSNumber *> *)channelCapabilities {
  // Sem entrada, saída estéreo.
  return @[@0, @2];
}

- (AUParameterTree *)parameterTree {
  static AUParameterTree *tree;
  static dispatch_once_t once;
  dispatch_once(&once, ^{ tree = [AUParameterTree createTreeWithChildren:@[]]; });
  return tree;
}

- (BOOL)providesUserInterface {
  return YES;
}

- (NSTimeInterval)tailTime {
  // Reverb, delay e o release dos Pads continuam depois da última nota.
  return 6.0;
}

- (NSTimeInterval)latency {
  return 0.0;
}

- (BOOL)allocateRenderResourcesAndReturnError:(NSError **)outError {
  if (![super allocateRenderResourcesAndReturnError:outError]) return NO;
  if (_outputBus.format.channelCount != 2) {
    if (outError) {
      *outError = [NSError errorWithDomain:NSOSStatusErrorDomain code:kAudioUnitErr_FormatNotSupported userInfo:nil];
    }
    [super deallocateRenderResources];
    return NO;
  }
  const auto frames = static_cast<std::size_t>(std::max<AUAudioFrameCount>(self.maximumFramesToRender, 512));
  _renderState->left.assign(frames, 0.0f);
  _renderState->right.assign(frames, 0.0f);
  _renderState->musicalContext = self.musicalContextBlock;
  const double sampleRate = _outputBus.format.sampleRate;
  if (std::abs(_engine.hostSampleRate - sampleRate) > 0.5 || _engine.effectiveSampleRate <= 0 ||
      std::abs(_engine.effectiveSampleRate - sampleRate) > 0.5) {
    _engine.hostSampleRate = sampleRate;
  }
  void (^changed)(void) = self.onRenderFormatChanged;
  if (changed) dispatch_async(dispatch_get_main_queue(), changed);
  return YES;
}

- (void)deallocateRenderResources {
  _renderState->musicalContext = nil;
  hook_keys_hosted::allNotesOff(_renderState->engineContext);
  [super deallocateRenderResources];
}

- (void)reset {
  hook_keys_hosted::allNotesOff(_renderState->engineContext);
}

- (AUInternalRenderBlock)internalRenderBlock {
  const std::shared_ptr<RenderState> state = _renderState;
  return ^AUAudioUnitStatus(AudioUnitRenderActionFlags *actionFlags, const AudioTimeStamp *timestamp,
                            AUAudioFrameCount frameCount, NSInteger outputBusNumber,
                            AudioBufferList *outputData, const AURenderEvent *realtimeEventListHead,
                            AURenderPullInputBlock pullInputBlock) {
    void *context = state->engineContext;
    if (frameCount > state->left.size()) return kAudioUnitErr_TooManyFramesToProcess;
    if (state->musicalContext) {
      double tempo = 0;
      if (state->musicalContext(&tempo, nullptr, nullptr, nullptr, nullptr, nullptr) && tempo > 0) {
        hook_keys_hosted::hostTempo(context, tempo);
      }
    }
    float *left = state->left.data();
    float *right = state->right.data();
    const bool hostBuffers = outputData->mNumberBuffers >= 2 &&
        outputData->mBuffers[0].mData != nullptr && outputData->mBuffers[1].mData != nullptr;
    if (hostBuffers) {
      left = static_cast<float *>(outputData->mBuffers[0].mData);
      right = static_cast<float *>(outputData->mBuffers[1].mData);
    }
    // MIDI com precisão de amostra: renderiza até cada evento e o aplica.
    const auto start = static_cast<AUEventSampleTime>(timestamp->mSampleTime);
    const AURenderEvent *event = realtimeEventListHead;
    AUAudioFrameCount done = 0;
    while (done < frameCount) {
      while (event != nullptr && event->head.eventSampleTime <= start + done) {
        handleEvent(context, event);
        event = event->head.next;
      }
      AUAudioFrameCount segment = frameCount - done;
      if (event != nullptr) {
        const auto untilEvent = event->head.eventSampleTime - (start + done);
        if (untilEvent > 0 && untilEvent < segment) segment = static_cast<AUAudioFrameCount>(untilEvent);
      }
      hook_keys_hosted::render(context, left + done, right + done, segment);
      done += segment;
    }
    for (; event != nullptr; event = event->head.next) handleEvent(context, event);
    if (!hostBuffers) {
      for (UInt32 index = 0; index < outputData->mNumberBuffers; ++index) {
        AudioBuffer &buffer = outputData->mBuffers[index];
        buffer.mData = index == 0 ? left : right;
        buffer.mDataByteSize = frameCount * sizeof(float);
      }
    } else {
      for (UInt32 index = 0; index < outputData->mNumberBuffers; ++index) {
        outputData->mBuffers[index].mDataByteSize = frameCount * sizeof(float);
      }
    }
    return noErr;
  };
}

@end
