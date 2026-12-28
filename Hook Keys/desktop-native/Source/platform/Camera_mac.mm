// CAM no Mac: AVCaptureSession para a câmera, AVAssetWriter para o vídeo e para a junção com o áudio
// (as mesmas peças do BronzeCameraController e do BronzeCameraMux do app do Mac). Compilado com ARC.

#include "platform/Camera.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <vector>

#import <AVFoundation/AVFoundation.h>
#import <CoreAudio/CoreAudio.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>

#include <unistd.h>

namespace bk::cam {
class MacCapture;
}

@interface BKCameraDelegate : NSObject <AVCaptureVideoDataOutputSampleBufferDelegate>
@property(nonatomic, assign) bk::cam::MacCapture* owner;
@end

namespace bk::cam {

double hostSeconds() { return CMTimeGetSeconds(CMClockGetTime(CMClockGetHostTimeClock())); }

namespace {

NSURL* fileURL(const juce::File& file) {
  NSString* path = [NSString stringWithUTF8String:file.getFullPathName().toRawUTF8()];
  return [NSURL fileURLWithPath:path != nil ? path : @""];
}

Access access(AVMediaType type) {
  switch ([AVCaptureDevice authorizationStatusForMediaType:type]) {
    case AVAuthorizationStatusAuthorized: return Access::granted;
    case AVAuthorizationStatusNotDetermined: return Access::unknown;
    default: return Access::denied;
  }
}

void request(AVMediaType type, std::function<void(bool)> done) {
  [AVCaptureDevice requestAccessForMediaType:type
                           completionHandler:^(BOOL granted) {
                             auto callback = done;
                             dispatch_async(dispatch_get_main_queue(), ^{ if (callback) callback(granted); });
                           }];
}

NSString* presetFor(int height) {
  if (height >= 2160) return AVCaptureSessionPreset3840x2160;
  if (height >= 1080) return AVCaptureSessionPreset1920x1080;
  return AVCaptureSessionPreset1280x720;
}

}  // namespace

Access cameraAccess() { return access(AVMediaTypeVideo); }
Access microphoneAccess() { return access(AVMediaTypeAudio); }
void requestCameraAccess(std::function<void(bool)> done) { request(AVMediaTypeVideo, std::move(done)); }
void requestMicrophoneAccess(std::function<void(bool)> done) { request(AVMediaTypeAudio, std::move(done)); }

// MARK: câmera

class MacCapture final : public Capture {
public:
  MacCapture() {
    queue_ = dispatch_queue_create("bronze.camera", DISPATCH_QUEUE_SERIAL);
    session_ = [[AVCaptureSession alloc] init];
    output_ = [[AVCaptureVideoDataOutput alloc] init];
    output_.alwaysDiscardsLateVideoFrames = YES;
    output_.videoSettings = @{(NSString*)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA)};
    delegate_ = [[BKCameraDelegate alloc] init];
    delegate_.owner = this;
    [output_ setSampleBufferDelegate:delegate_ queue:queue_];
    [session_ beginConfiguration];
    if ([session_ canAddOutput:output_]) [session_ addOutput:output_];
    [session_ commitConfiguration];
    findDevices();
  }

  ~MacCapture() override {
    close();
    dispatch_sync(queue_, ^{ delegate_.owner = nullptr; });
    [output_ setSampleBufferDelegate:nil queue:nil];
  }

  std::vector<CameraInfo> cameras() override {
    std::vector<CameraInfo> list;
    for (AVCaptureDevice* device in devices_) {
      const char* name = device.localizedName.UTF8String;
      list.push_back({name != nullptr ? name : "", device.position != AVCaptureDevicePositionBack});
    }
    return list;
  }

  std::vector<int> qualities(int camera) override {
    std::vector<int> list;
    if (camera < 0 || camera >= static_cast<int>(devices_.count)) return list;
    AVCaptureDevice* device = devices_[static_cast<NSUInteger>(camera)];
    for (int height : {720, 1080, 2160})
      if ([device supportsAVCaptureSessionPreset:presetFor(height)]) list.push_back(height);
    return list;
  }

  bool open(int camera, int height) override {
    if (camera < 0 || camera >= static_cast<int>(devices_.count)) return false;
    AVCaptureDevice* device = devices_[static_cast<NSUInteger>(camera)];
    __block bool ok = false;
    denied_ = false;
    dispatch_sync(queue_, ^{
      [session_ beginConfiguration];
      if (input_ != nil) [session_ removeInput:input_];
      input_ = nil;
      NSError* error = nil;
      AVCaptureDeviceInput* next = [AVCaptureDeviceInput deviceInputWithDevice:device error:&error];
      if (next != nil && [session_ canAddInput:next]) {
        [session_ addInput:next];
        input_ = next;
      }
      NSString* preset = presetFor(height);
      session_.sessionPreset = [session_ canSetSessionPreset:preset] ? preset : AVCaptureSessionPresetHigh;
      [session_ commitConfiguration];
      mirrored_ = device.position != AVCaptureDevicePositionBack;
      if (input_ != nil && !session_.running) [session_ startRunning];
      ok = input_ != nil;
    });
    if (!ok) denied_ = cameraAccess() == Access::denied;
    return ok;
  }

  void close() override {
    dispatch_sync(queue_, ^{
      if (session_.running) [session_ stopRunning];
      if (input_ != nil) {
        [session_ beginConfiguration];
        [session_ removeInput:input_];
        [session_ commitConfiguration];
        input_ = nil;
      }
    });
  }

  bool denied() const override { return denied_; }

  /// Fila da câmera.
  void deliver(CMSampleBufferRef sample) {
    CVImageBufferRef pixels = CMSampleBufferGetImageBuffer(sample);
    if (pixels == nullptr || !onFrame) return;
    CMTime time = CMSampleBufferGetPresentationTimeStamp(sample);
    CMClockRef clock = nullptr;
    if (@available(macOS 12.3, *)) clock = session_.synchronizationClock;
    else {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
      clock = session_.masterClock;
#pragma clang diagnostic pop
    }
    if (clock != nullptr) time = CMSyncConvertTime(time, clock, CMClockGetHostTimeClock());
    if (CVPixelBufferLockBaseAddress(pixels, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess) return;
    Frame frame;
    frame.pixels = static_cast<const std::uint8_t*>(CVPixelBufferGetBaseAddress(pixels));
    frame.width = static_cast<int>(CVPixelBufferGetWidth(pixels));
    frame.height = static_cast<int>(CVPixelBufferGetHeight(pixels));
    frame.stride = static_cast<std::ptrdiff_t>(CVPixelBufferGetBytesPerRow(pixels));
    frame.time = CMTIME_IS_NUMERIC(time) ? CMTimeGetSeconds(time) : hostSeconds();
    frame.mirrored = mirrored_;
    if (frame.pixels != nullptr && frame.width > 0 && frame.height > 0) onFrame(frame);
    CVPixelBufferUnlockBaseAddress(pixels, kCVPixelBufferLock_ReadOnly);
  }

private:
  void findDevices() {
    NSMutableArray<AVCaptureDeviceType>* types = [NSMutableArray arrayWithObject:AVCaptureDeviceTypeBuiltInWideAngleCamera];
    if (@available(macOS 14.0, *)) [types addObject:AVCaptureDeviceTypeExternal];
    else {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
      [types addObject:AVCaptureDeviceTypeExternalUnknown];
#pragma clang diagnostic pop
    }
    NSArray<AVCaptureDevice*>* found =
        [AVCaptureDeviceDiscoverySession discoverySessionWithDeviceTypes:types mediaType:AVMediaTypeVideo position:AVCaptureDevicePositionUnspecified]
            .devices;
    // A frontal primeiro; no Mac a câmera do próprio Mac e depois as externas.
    NSMutableArray<AVCaptureDevice*>* ordered = [NSMutableArray array];
    for (AVCaptureDevice* device in found)
      if (device.position == AVCaptureDevicePositionFront) [ordered addObject:device];
    for (AVCaptureDevice* device in found)
      if (device.position != AVCaptureDevicePositionFront) [ordered addObject:device];
    devices_ = ordered;
  }

  dispatch_queue_t queue_;
  AVCaptureSession* session_;
  AVCaptureVideoDataOutput* output_;
  AVCaptureDeviceInput* input_ = nil;
  BKCameraDelegate* delegate_;
  NSArray<AVCaptureDevice*>* devices_ = @[];
  std::atomic<bool> mirrored_{true};
  std::atomic<bool> denied_{false};
};

std::unique_ptr<Capture> Capture::create() { return std::make_unique<MacCapture>(); }

// MARK: vídeo

class MacVideoWriter final : public VideoWriter {
public:
  bool start(const juce::File& file, int width, int height, int bitRate) {
    file.deleteFile();
    NSError* error = nil;
    NSURL* url = fileURL(file);
    writer_ = [AVAssetWriter assetWriterWithURL:url fileType:AVFileTypeQuickTimeMovie error:&error];
    if (writer_ == nil) return false;
    NSDictionary* settings = @{
      AVVideoCodecKey: AVVideoCodecTypeH264,
      AVVideoWidthKey: @(width),
      AVVideoHeightKey: @(height),
      AVVideoCompressionPropertiesKey: @{AVVideoAverageBitRateKey: @(bitRate), AVVideoProfileLevelKey: AVVideoProfileLevelH264HighAutoLevel},
    };
    input_ = [AVAssetWriterInput assetWriterInputWithMediaType:AVMediaTypeVideo outputSettings:settings];
    input_.expectsMediaDataInRealTime = YES;
    if (![writer_ canAddInput:input_]) return false;
    [writer_ addInput:input_];
    adaptor_ = [AVAssetWriterInputPixelBufferAdaptor
        assetWriterInputPixelBufferAdaptorWithAssetWriterInput:input_
                                   sourcePixelBufferAttributes:@{
                                     (NSString*)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA),
                                     (NSString*)kCVPixelBufferWidthKey: @(width),
                                     (NSString*)kCVPixelBufferHeightKey: @(height),
                                     (NSString*)kCVPixelBufferIOSurfacePropertiesKey: @{},
                                   }];
    if (![writer_ startWriting]) return false;
    [writer_ startSessionAtSourceTime:kCMTimeZero];
    return true;
  }

  ~MacVideoWriter() override {
    if (current_ != nullptr) {
      CVPixelBufferUnlockBaseAddress(current_, 0);
      CVPixelBufferRelease(current_);
    }
    if (writer_ != nil && writer_.status == AVAssetWriterStatusWriting) [writer_ cancelWriting];
  }

  bool begin(std::uint8_t** pixels, std::ptrdiff_t* stride) override {
    if (current_ != nullptr || writer_.status != AVAssetWriterStatusWriting || !input_.readyForMoreMediaData) return false;
    CVPixelBufferPoolRef pool = adaptor_.pixelBufferPool;
    if (pool == nullptr || CVPixelBufferPoolCreatePixelBuffer(nullptr, pool, &current_) != kCVReturnSuccess || current_ == nullptr) {
      current_ = nullptr;
      return false;
    }
    CVPixelBufferLockBaseAddress(current_, 0);
    *pixels = static_cast<std::uint8_t*>(CVPixelBufferGetBaseAddress(current_));
    *stride = static_cast<std::ptrdiff_t>(CVPixelBufferGetBytesPerRow(current_));
    return *pixels != nullptr;
  }

  bool commit(double seconds) override {
    if (current_ == nullptr) return false;
    CVPixelBufferUnlockBaseAddress(current_, 0);
    const BOOL ok = [adaptor_ appendPixelBuffer:current_ withPresentationTime:CMTimeMakeWithSeconds(std::max(0.0, seconds), 600000)];
    CVPixelBufferRelease(current_);
    current_ = nullptr;
    return ok;
  }

  bool finish() override {
    if (writer_ == nil || writer_.status != AVAssetWriterStatusWriting) return false;
    [input_ markAsFinished];
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    [writer_ finishWritingWithCompletionHandler:^{ dispatch_semaphore_signal(done); }];
    dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
    return writer_.status == AVAssetWriterStatusCompleted;
  }

private:
  AVAssetWriter* writer_ = nil;
  AVAssetWriterInput* input_ = nil;
  AVAssetWriterInputPixelBufferAdaptor* adaptor_ = nil;
  CVPixelBufferRef current_ = nullptr;
};

std::unique_ptr<VideoWriter> VideoWriter::create(const juce::File& file, int width, int height, int bitRate) {
  auto writer = std::make_unique<MacVideoWriter>();
  if (!writer->start(file, width, height, bitRate)) return nullptr;
  return writer;
}

// MARK: junção

bool mux(const juce::File& video, const std::function<int(float*, int)>& audio, const juce::File& output) {
  @autoreleasepool {
    output.deleteFile();
    NSURL* videoURL = fileURL(video);
    NSURL* outputURL = fileURL(output);
    AVURLAsset* asset = [AVURLAsset URLAssetWithURL:videoURL options:nil];
    AVAssetTrack* track = [asset tracksWithMediaType:AVMediaTypeVideo].firstObject;
    if (track == nil) return false;
    NSError* error = nil;
    AVAssetReader* reader = [AVAssetReader assetReaderWithAsset:asset error:&error];
    AVAssetWriter* writer = [AVAssetWriter assetWriterWithURL:outputURL fileType:AVFileTypeMPEG4 error:&error];
    if (reader == nil || writer == nil) return false;
    AVAssetReaderTrackOutput* videoOut = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:track outputSettings:nil];
    if (![reader canAddOutput:videoOut]) return false;
    [reader addOutput:videoOut];
    CMFormatDescriptionRef hint = (__bridge CMFormatDescriptionRef)track.formatDescriptions.firstObject;
    AVAssetWriterInput* videoIn = [AVAssetWriterInput assetWriterInputWithMediaType:AVMediaTypeVideo outputSettings:nil sourceFormatHint:hint];
    videoIn.transform = track.preferredTransform;
    if (![writer canAddInput:videoIn]) return false;
    [writer addInput:videoIn];

    // PCM float estéreo intercalado a 48 kHz → AAC 192 kbps.
    AudioStreamBasicDescription pcm{};
    pcm.mSampleRate = 48000;
    pcm.mFormatID = kAudioFormatLinearPCM;
    pcm.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
    pcm.mBytesPerPacket = 8;
    pcm.mFramesPerPacket = 1;
    pcm.mBytesPerFrame = 8;
    pcm.mChannelsPerFrame = 2;
    pcm.mBitsPerChannel = 32;
    CMAudioFormatDescriptionRef format = nullptr;
    if (CMAudioFormatDescriptionCreate(kCFAllocatorDefault, &pcm, 0, nullptr, 0, nullptr, nullptr, &format) != noErr) return false;
    AVAssetWriterInput* audioIn = [AVAssetWriterInput assetWriterInputWithMediaType:AVMediaTypeAudio
                                                                     outputSettings:@{
                                                                       AVFormatIDKey: @(kAudioFormatMPEG4AAC),
                                                                       AVSampleRateKey: @48000,
                                                                       AVNumberOfChannelsKey: @2,
                                                                       AVEncoderBitRateKey: @192000,
                                                                     }
                                                                   sourceFormatHint:format];
    const bool withAudio = [writer canAddInput:audioIn];
    if (withAudio) [writer addInput:audioIn];
    if (![reader startReading] || ![writer startWriting]) {
      [reader cancelReading];
      CFRelease(format);
      return false;
    }
    [writer startSessionAtSourceTime:kCMTimeZero];

    constexpr int kChunk = 4096;
    std::vector<float> buffer(static_cast<std::size_t>(kChunk) * 2);
    bool videoDone = false, audioDone = !withAudio, ok = true;
    std::int64_t position = 0;
    while (ok && (!videoDone || !audioDone)) {
      @autoreleasepool {
        bool progressed = false;
        if (!videoDone && videoIn.readyForMoreMediaData) {
          CMSampleBufferRef sample = [videoOut copyNextSampleBuffer];
          if (sample != nullptr) {
            ok = [videoIn appendSampleBuffer:sample];
            CFRelease(sample);
          } else {
            [videoIn markAsFinished];
            videoDone = true;
          }
          progressed = true;
        }
        if (ok && !audioDone && audioIn.readyForMoreMediaData) {
          const int frames = audio(buffer.data(), kChunk);
          if (frames > 0) {
            const std::size_t bytes = static_cast<std::size_t>(frames) * 8;
            CMBlockBufferRef block = nullptr;
            CMSampleBufferRef sample = nullptr;
            ok = CMBlockBufferCreateWithMemoryBlock(kCFAllocatorDefault, nullptr, bytes, kCFAllocatorDefault, nullptr, 0, bytes,
                                                    kCMBlockBufferAssureMemoryNowFlag, &block) == noErr &&
                 CMBlockBufferReplaceDataBytes(buffer.data(), block, 0, bytes) == noErr &&
                 CMAudioSampleBufferCreateReadyWithPacketDescriptions(kCFAllocatorDefault, block, format, frames, CMTimeMake(position, 48000),
                                                                      nullptr, &sample) == noErr &&
                 [audioIn appendSampleBuffer:sample];
            if (sample != nullptr) CFRelease(sample);
            if (block != nullptr) CFRelease(block);
            position += frames;
          } else {
            [audioIn markAsFinished];
            audioDone = true;
          }
          progressed = true;
        }
        if (writer.status == AVAssetWriterStatusFailed || reader.status == AVAssetReaderStatusFailed) ok = false;
        if (ok && !progressed) usleep(1000);
      }
    }
    CFRelease(format);
    if (!ok || reader.status != AVAssetReaderStatusCompleted) {
      [reader cancelReading];
      [writer cancelWriting];
      output.deleteFile();
      return false;
    }
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    [writer finishWritingWithCompletionHandler:^{ dispatch_semaphore_signal(done); }];
    dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
    return writer.status == AVAssetWriterStatusCompleted;
  }
}

// MARK: microfone

bool builtInAudioInput(const juce::String& deviceName) {
  AudioObjectPropertyAddress address{kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal, 0};
  UInt32 size = 0;
  if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &address, 0, nullptr, &size) != noErr || size == 0) return false;
  std::vector<AudioDeviceID> devices(size / sizeof(AudioDeviceID));
  if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &address, 0, nullptr, &size, devices.data()) != noErr) return false;
  for (const AudioDeviceID device : devices) {
    AudioObjectPropertyAddress nameAddress{kAudioObjectPropertyName, kAudioObjectPropertyScopeGlobal, 0};
    CFStringRef name = nullptr;
    UInt32 nameSize = sizeof(name);
    if (AudioObjectGetPropertyData(device, &nameAddress, 0, nullptr, &nameSize, &name) != noErr || name == nullptr) continue;
    const bool same = deviceName == juce::String::fromCFString(name);
    CFRelease(name);
    if (!same) continue;
    AudioObjectPropertyAddress transportAddress{kAudioDevicePropertyTransportType, kAudioObjectPropertyScopeGlobal, 0};
    UInt32 transport = 0;
    UInt32 transportSize = sizeof(transport);
    if (AudioObjectGetPropertyData(device, &transportAddress, 0, nullptr, &transportSize, &transport) != noErr) return false;
    return transport == kAudioDeviceTransportTypeBuiltIn;
  }
  return false;
}

}  // namespace bk::cam

@implementation BKCameraDelegate
- (void)captureOutput:(AVCaptureOutput*)output didOutputSampleBuffer:(CMSampleBufferRef)sampleBuffer fromConnection:(AVCaptureConnection*)connection {
  (void)output;
  (void)connection;
  if (self.owner != nullptr) self.owner->deliver(sampleBuffer);
}
@end
