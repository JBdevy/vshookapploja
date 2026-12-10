#import <AudioToolbox/AudioToolbox.h>
#import "HookKeysNativeEngine.h"

NS_ASSUME_NONNULL_BEGIN

/// Bronze Keys como instrumento AUv3: recebe MIDI e tempo da DAW e entrega
/// uma saída estéreo. O motor é o mesmo do app, em modo hospedado.
@interface BronzeKeysAudioUnit : AUAudioUnit
@property(nonatomic, readonly) HookKeysNativeEngine *engine;
/// Thread principal: a DAW definiu ou trocou a taxa de amostragem.
@property(nonatomic, copy, nullable) void (^onRenderFormatChanged)(void);
@end

NS_ASSUME_NONNULL_END
