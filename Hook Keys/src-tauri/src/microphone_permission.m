#import <AVFoundation/AVFoundation.h>

// 1 liberado, 0 negado. Com `prompt` e sem resposta ainda, pergunta e espera a pessoa responder.
// Nunca chamar na thread principal.
int bronze_microphone_permission(int prompt) {
  if (@available(macOS 10.14, *)) {
    switch ([AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio]) {
      case AVAuthorizationStatusAuthorized:
        return 1;
      case AVAuthorizationStatusNotDetermined: {
        if (!prompt) return 0;
        __block BOOL allowed = NO;
        dispatch_semaphore_t answered = dispatch_semaphore_create(0);
        [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL granted) {
          allowed = granted;
          dispatch_semaphore_signal(answered);
        }];
        dispatch_semaphore_wait(answered, DISPATCH_TIME_FOREVER);
        return allowed ? 1 : 0;
      }
      default:
        return 0;
    }
  }
  return 1;
}
