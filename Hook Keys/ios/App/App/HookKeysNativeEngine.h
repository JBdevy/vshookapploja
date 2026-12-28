#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

typedef void (^HKMidiNoteHandler)(NSInteger slot, NSString *deviceId, NSInteger channel,
                                  NSInteger note, NSInteger velocity);
typedef void (^HKMidiControlHandler)(NSInteger slot, NSString *deviceId, NSInteger channel,
                                     NSInteger controller, NSInteger value);
typedef void (^HKMidiDevicesChangedHandler)(void);
typedef void (^HKMidiProgramHandler)(NSInteger slot, NSString *deviceId, NSInteger channel, NSInteger program);
typedef void (^HKMidiPitchHandler)(NSInteger slot, NSString *deviceId, NSInteger channel, NSInteger value);

typedef void (^HKHostTempoHandler)(double bpm);

@interface HookKeysNativeEngine : NSObject
/// Motor dentro do Audio Unit: a DAW entrega o áudio, o MIDI e o tempo.
/// Não abre sessão de áudio nem CoreMIDI e toda saída vai para o par estéreo.
- (instancetype)initHosted;
@property(nonatomic, readonly, getter=isHosted) BOOL hosted;
/// Taxa e bloco máximo da DAW; definir antes de startWithBufferFrames:.
@property(nonatomic) double hostSampleRate;
/// Contexto estável para o bloco de render do Audio Unit (HookKeysHostedRender.h).
@property(nonatomic, readonly) void *hostedRenderContext;
@property(nonatomic, copy, nullable) HKHostTempoHandler onHostTempo;
- (BOOL)beginPresetTransition;
- (BOOL)commitPresetTransition;
- (BOOL)beginNativePresetTransition;
- (void)cancelPresetTransition;
- (BOOL)configureTranceGate:(NSInteger)moduleIndex enabled:(BOOL)enabled steps:(NSInteger)steps length:(NSInteger)length beatMultiplier:(float)beatMultiplier measureBeats:(float)measureBeats gate:(float)gate depth:(float)depth attackMs:(float)attackMs releaseMs:(float)releaseMs swing:(float)swing;

@property(nonatomic, copy, nullable) HKMidiNoteHandler onMidiNote;
@property(nonatomic, copy, nullable) HKMidiControlHandler onMidiControl;
@property(nonatomic, copy, nullable) HKMidiPitchHandler onMidiPitch;
@property(nonatomic, copy, nullable) HKMidiProgramHandler onMidiProgram;
@property(nonatomic, copy, nullable) HKMidiDevicesChangedHandler onMidiDevicesChanged;
@property(nonatomic, readonly, copy) NSString *lastAudioErrorMessage;

- (BOOL)startWithBufferFrames:(NSInteger)bufferFrames sampleRate:(double)sampleRate;
- (BOOL)setAudioOutputDeviceId:(NSString *)deviceId
                      channels:(NSInteger)channels
                  bufferFrames:(NSInteger)bufferFrames
                    sampleRate:(double)sampleRate
                preserveEngine:(BOOL)preserveEngine;
// macOS uses the system output route; iOS exposes its current route.
- (NSArray<NSDictionary<NSString *, id> *> *)listAudioOutputDevices;
- (NSString *)selectedAudioOutputDeviceId;
- (BOOL)selectSystemAudioOutputDeviceId:(NSString *)deviceId;
- (BOOL)refreshAudioRouteWithBufferFrames:(NSInteger)bufferFrames sampleRate:(double)sampleRate;
- (BOOL)audioOutputReady;
@property(nonatomic, readonly) NSInteger effectiveBufferFrames;
@property(nonatomic, readonly) double effectiveSampleRate;
// Caminho do gerador até a saída (mixer ou direto), formatos e layouts de canais.
- (NSString *)outputGraphDescription;
- (void)setMidiInputEnabled:(BOOL)enabled;
- (NSArray<NSNumber *> *)moduleMeterLevels;
- (NSData *)eqSpectrum:(NSInteger)moduleIndex NS_SWIFT_NAME(eqSpectrum(_:));
/// Duração do IR do Reverb inteiro (Time 100%), em segundos.
+ (double)reverbImpulseSeconds:(NSInteger)impulse NS_SWIFT_NAME(reverbImpulseSeconds(_:));
// Bronze Drummer: RTA do EQ de um canal do kit (0–12) ou do Master (13).
- (NSData *)eqSpectrum:(NSInteger)moduleIndex drummerChannel:(NSInteger)channel NS_SWIFT_NAME(eqSpectrum(_:drummerChannel:));
- (NSArray<NSNumber *> *)moduleAnalysis:(NSInteger)moduleIndex;
- (void)stop;
- (NSArray<NSDictionary<NSString *, NSString *> *> *)listMidiDevices;
- (void)setMidiDeviceIds:(NSArray *)deviceIds;
- (BOOL)loadSoundFontAtPath:(NSString *)path moduleIndex:(NSInteger)moduleIndex;
- (BOOL)configureOrganDrawbars:(NSArray<NSNumber *> *)drawbars;
/// Bronze B3: os nove drawbars do Lower (o segundo manual).
- (BOOL)configureOrganLowerDrawbars:(NSArray<NSNumber *> *)drawbars;
/// Dispositivo de cada manual (Map Keyboard): -2 = o do módulo, -1 = todos, 0..2 = MIDI 1 a 3.
- (BOOL)setOrganManualInputsUpper:(NSInteger)upper lower:(NSInteger)lower NS_SWIFT_NAME(setOrganManualInputs(upper:lower:));
- (BOOL)applyOrganFactoryDefaults;
- (BOOL)setOrganRotaryParameters:(NSInteger)speed slowHz:(float)slowHz fastHz:(float)fastHz rampSeconds:(float)rampSeconds depth:(float)depth;
- (BOOL)setOrganRotaryFast:(BOOL)fast;
- (BOOL)setOrganCabinetEnabled:(BOOL)enabled;
- (BOOL)cloneSoundFontFromModule:(NSInteger)sourceModuleIndex
                        toModule:(NSInteger)targetModuleIndex;
- (void)unloadSoundFontFromModule:(NSInteger)moduleIndex;
- (BOOL)configureModule:(NSInteger)moduleIndex
                 enabled:(BOOL)enabled
               inputSlot:(NSInteger)inputSlot
                 lowNote:(NSInteger)lowNote
                highNote:(NSInteger)highNote
                  octave:(NSInteger)octave
                 sustain:(BOOL)sustain
              modulation:(BOOL)modulation
       gmDrumHiHatChoke:(BOOL)gmDrumHiHatChoke
 drumZeroReleaseMask0:(NSInteger)drumZeroReleaseMask0
 drumZeroReleaseMask1:(NSInteger)drumZeroReleaseMask1
 drumZeroReleaseMask2:(NSInteger)drumZeroReleaseMask2
 drumZeroReleaseMask3:(NSInteger)drumZeroReleaseMask3
                volumeDb:(float)volumeDb
               polyphony:(NSInteger)polyphony
          velocityCurve0:(NSInteger)velocityCurve0
          velocityCurve1:(NSInteger)velocityCurve1
          velocityCurve2:(NSInteger)velocityCurve2
          velocityCurve3:(NSInteger)velocityCurve3
          velocityCurve4:(NSInteger)velocityCurve4
  noVelocitySensitivity:(BOOL)noVelocitySensitivity
                    mono:(BOOL)mono
                  legato:(BOOL)legato
      outputChannelStart:(NSInteger)outputChannelStart
      outputChannelCount:(NSInteger)outputChannelCount
            outputDualMono:(BOOL)outputDualMono;
- (BOOL)setModuleGainDb:(float)db moduleIndex:(NSInteger)moduleIndex;
// Limiter/Clipper do Gain do módulo, teto fixo em -0.1 dBFS.
- (BOOL)configureGainLimiter:(NSInteger)moduleIndex enabled:(BOOL)enabled;
// Tuner (semitons, -12..+12), Trs (semitons, -12..+12) e Low Cut (Hz, 20 = desligado).
- (BOOL)configureModulePitch:(NSInteger)moduleIndex tuning:(float)tuning transpose:(NSInteger)transpose lowCutHz:(float)lowCutHz
    NS_SWIFT_NAME(configureModulePitch(_:tuning:transpose:lowCutHz:));
- (BOOL)setModuleEnabledMask:(NSInteger)mask NS_SWIFT_NAME(setModuleEnabledMask(_:));
// values: cutoff Hz, gain dB, filter attack/decay/sustain/release/depth octaves.
- (BOOL)configureTone:(NSInteger)moduleIndex enabled:(BOOL)enabled type:(NSInteger)type
               values:(NSArray<NSNumber *> *)values velocity:(NSArray<NSNumber *> *)velocity
      envelopeEnabled:(BOOL)envelopeEnabled
    NS_SWIFT_NAME(configureTone(_:enabled:type:values:velocity:envelopeEnabled:));
// routing: input (-1=all), lowNote, highNote, octave, polyphony, outputStart,
// outputCount, mode (0 poly/1 mono/2 legato). velocity: five curve points,
// ignoreAbove, ceiling; optional: five inputs, Pedal Noise, its dB + 60 and
// the amplifier velocity depth in % (used while No Sens is off), the amplifier
// curve (five heights, five inputs), Release Noise and its dB + 60, then Felt and its dB + 60. Does not change ON/OFF, Solo, fader or effects.
- (BOOL)configurePerformance:(NSInteger)moduleIndex routing:(NSArray<NSNumber *> *)routing
                   velocity:(NSArray<NSNumber *> *)velocity sustain:(BOOL)sustain modulation:(BOOL)modulation
                     noSens:(BOOL)noSens dualMono:(BOOL)dualMono
    NS_SWIFT_NAME(configurePerformance(_:routing:velocity:sustain:modulation:noSens:dualMono:));
- (BOOL)configureArpeggiator:(NSInteger)moduleIndex enabled:(BOOL)enabled mode:(NSInteger)mode
                    octaves:(NSInteger)octaves beatMultiplier:(float)beatMultiplier measureBeats:(float)measureBeats
                       gate:(float)gate swing:(float)swing autoFaderEnabled:(BOOL)autoFaderEnabled
             autoFaderBeats:(float)autoFaderBeats autoFaderDepthDb:(float)autoFaderDepthDb
    NS_SWIFT_NAME(configureArpeggiator(_:enabled:mode:octaves:beatMultiplier:measureBeats:gate:swing:autoFaderEnabled:autoFaderBeats:autoFaderDepthDb:));
- (BOOL)configureModuleEffects:(NSInteger)moduleIndex
                       cutoffHz:(float)cutoffHz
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
         compressorThresholdDb:(float)compressorThresholdDb
                compressorRatio:(float)compressorRatio
             compressorAttackMs:(float)compressorAttackMs
            compressorReleaseMs:(float)compressorReleaseMs
               compressorGainDb:(float)compressorGainDb
                  compressorMix:(float)compressorMix
                      delaySync:(BOOL)delaySync
                        delayMs:(float)delayMs
            delayBeatMultiplier:(float)delayBeatMultiplier
                  delayFeedback:(float)delayFeedback
                       delayMix:(float)delayMix
                    reverbDecay:(float)reverbDecay
                   reverbDampen:(float)reverbDampen
                      reverbMod:(float)reverbMod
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
                    inputGainDb:(float)inputGainDb;
- (BOOL)configureModuleEnvelope:(NSInteger)moduleIndex
                        attackMs:(float)attackMs
                          holdMs:(float)holdMs
                         decayMs:(float)decayMs
                       releaseMs:(float)releaseMs glideMs:(float)glideMs
                       sustainDb:(float)sustainDb;
- (BOOL)configureEqualizer:(NSInteger)moduleIndex enabled:(BOOL)enabled
                    types:(NSArray<NSNumber *> *)types frequencies:(NSArray<NSNumber *> *)frequencies
                    gains:(NSArray<NSNumber *> *)gains qualities:(NSArray<NSNumber *> *)qualities
                cutStages:(NSArray<NSNumber *> *)cutStages
    NS_SWIFT_NAME(configureEqualizer(_:enabled:types:frequencies:gains:qualities:cutStages:));
// lowCut: passa-altas do sinal do reverb em Hz (20 = desligado). mod: ondulação
// do Shimmer de 0 a 1 (0 = desligada; os outros ambientes ignoram).
- (BOOL)configureReverb:(NSInteger)moduleIndex enabled:(BOOL)enabled impulse:(NSInteger)impulse mix:(float)mix decay:(float)decay
                 lowCut:(float)lowCut mod:(float)mod
    NS_SWIFT_NAME(configureReverb(_:enabled:impulse:mix:decay:lowCut:mod:));
- (BOOL)configureDelay:(NSInteger)moduleIndex enabled:(BOOL)enabled sync:(BOOL)sync
          milliseconds:(float)milliseconds beatMultiplier:(float)beatMultiplier
              feedback:(float)feedback mix:(float)mix
    NS_SWIFT_NAME(configureDelay(_:enabled:sync:milliseconds:beatMultiplier:feedback:mix:));
- (BOOL)configureSoundEffects:(NSInteger)moduleIndex
           compressorEnabled:(BOOL)compressorEnabled compressor:(NSArray<NSNumber *> *)compressor
               chorusEnabled:(BOOL)chorusEnabled chorus:(NSArray<NSNumber *> *)chorus
                vibesEnabled:(BOOL)vibesEnabled vibes:(NSArray<NSNumber *> *)vibes vinylEnabled:(BOOL)vinylEnabled
    NS_SWIFT_NAME(configureSoundEffects(_:compressorEnabled:compressor:chorusEnabled:chorus:vibesEnabled:vibes:vinylEnabled:));
/// Wah [rate, depth, resonance, envelope, mix], Phaser [rate, depth, feedback, mix],
/// Amp [drive, tone, levelDb, mix].
- (BOOL)configureStompEffects:(NSInteger)moduleIndex
                   wahEnabled:(BOOL)wahEnabled wah:(NSArray<NSNumber *> *)wah
                phaserEnabled:(BOOL)phaserEnabled phaser:(NSArray<NSNumber *> *)phaser
                   ampEnabled:(BOOL)ampEnabled amp:(NSArray<NSNumber *> *)amp
    NS_SWIFT_NAME(configureStompEffects(_:wahEnabled:wah:phaserEnabled:phaser:ampEnabled:amp:));
// mode: 0 User, 1 LFO de pitch, 2 Tremolo.
- (BOOL)configureModuleModulation:(NSInteger)moduleIndex
                              mode:(NSInteger)mode
                            rateHz:(float)rateHz
                         intensity:(float)intensity;
- (BOOL)configureVelocityLimits:(NSInteger)moduleIndex
                     ignoreAbove:(NSInteger)ignoreAbove
                         ceiling:(NSInteger)ceiling
                oscillator1Limit:(NSInteger)oscillator1Limit
                oscillator2Limit:(NSInteger)oscillator2Limit
                oscillator3Limit:(NSInteger)oscillator3Limit;
- (BOOL)configureGlide:(NSInteger)moduleIndex
             portamento:(BOOL)portamento
      velocityGateEnabled:(BOOL)velocityGateEnabled
     velocityGateInverted:(BOOL)velocityGateInverted
        velocityThreshold:(NSInteger)velocityThreshold;
- (BOOL)configureCatSynth:(NSArray<NSNumber *> *)patch holdMs:(float)holdMs options:(NSInteger)options;
- (BOOL)sendMidiFromSlot:(NSInteger)slot
                  status:(NSInteger)status
                   data1:(NSInteger)data1
                   data2:(NSInteger)data2
               timestamp:(uint64_t)timestamp;
- (BOOL)setPadNote:(NSInteger)note bankIndex:(NSInteger)bankIndex
            enabled:(BOOL)enabled velocity:(NSInteger)velocity;
- (BOOL)setPadOutputGainDb:(float)db enabled:(BOOL)enabled
             channelStart:(NSInteger)channelStart channelCount:(NSInteger)channelCount
                   lowCutHz:(float)lowCutHz highCutHz:(float)highCutHz;
// Pads e FX aprendidos no canal MIDI 10 são resolvidos no runtime C++.
// A thread Core MIDI não atravessa Swift/JavaScript para disparar áudio.
- (void)clearPerformanceMappings;
- (void)setPerformanceMappingForNote:(NSInteger)midiNote
                                kind:(NSInteger)kind
                           bankIndex:(NSInteger)bankIndex
                           itemIndex:(NSInteger)itemIndex
                                mode:(NSInteger)mode
                              gainDb:(float)gainDb
    NS_SWIFT_NAME(setPerformanceMapping(note:kind:bankIndex:itemIndex:mode:gainDb:));
- (BOOL)loadEffectAtPath:(NSString *)path
               bankIndex:(NSInteger)bankIndex
               itemIndex:(NSInteger)itemIndex
    NS_SWIFT_NAME(loadEffect(path:bankIndex:itemIndex:));
- (BOOL)triggerEffectBankIndex:(NSInteger)bankIndex
                      itemIndex:(NSInteger)itemIndex
                        enabled:(BOOL)enabled
                         gainDb:(float)gainDb
    NS_SWIFT_NAME(triggerEffect(bankIndex:itemIndex:enabled:gainDb:));
- (BOOL)setEffectPadGainDb:(float)db bankIndex:(NSInteger)bankIndex itemIndex:(NSInteger)itemIndex;
- (BOOL)setEffectOutputGainDb:(float)db enabled:(BOOL)enabled
                 channelStart:(NSInteger)channelStart channelCount:(NSInteger)channelCount;
- (NSArray<NSNumber *> *)effectMeterLevels;
- (NSArray<NSNumber *> *)effectActivity;
- (BOOL)setTempo:(float)bpm;
- (BOOL)setGlobalTranspose:(NSInteger)semitones;
- (BOOL)setMetronomeOutputChannelStart:(NSInteger)channelStart channelCount:(NSInteger)channelCount;
- (BOOL)configureMetronomeEnabled:(BOOL)enabled
                              bpm:(float)bpm
                           volume:(float)volume
                       clickSound:(NSInteger)clickSound
                    accentEnabled:(BOOL)accentEnabled
                doubleTimeEnabled:(BOOL)doubleTimeEnabled
           timeSignatureNumerator:(NSInteger)timeSignatureNumerator
         timeSignatureDenominator:(NSInteger)timeSignatureDenominator
                          restart:(BOOL)restart;
- (BOOL)setOutputGainDb:(float)db enabled:(BOOL)enabled
       channelStart:(NSInteger)channelStart channelCount:(NSInteger)channelCount;
// Músicas no motor. loadTrack devolve a duração em segundos, ou -1.
- (double)loadTrackId:(NSInteger)sourceId path:(NSString *)path;
- (BOOL)controlTrackId:(NSInteger)sourceId action:(NSString *)action seconds:(double)seconds
                  loop:(BOOL)loop playbackRate:(double)playbackRate
       syncMetronome:(BOOL)syncMetronome;
- (NSDictionary<NSString *, id> *)trackStatus;
- (BOOL)configureTrackOutputChannelStart:(NSInteger)channelStart
                            channelCount:(NSInteger)channelCount
                                  gainDb:(float)gainDb
                                 enabled:(BOOL)enabled;
- (void)setCompatibilityMode:(BOOL)enabled;
/// Modo Learn Note: chaves "aparelho|canal|nota" (aparelho vazio = qualquer; canal 0 = qualquer) cujo Note On
/// não chega ao motor. Com learning, nenhum Note On fora do canal 10 chega.
- (void)setBlockedNotes:(NSArray<NSString *> *)keys learning:(BOOL)learning;
- (BOOL)isNoteOnBlockedFromDevice:(NSString *)device channel:(NSInteger)channel note:(NSInteger)note velocity:(NSInteger)velocity;
- (void)setLiteMode:(BOOL)enabled;
- (void)setSeamlessPresetSwitching:(BOOL)enabled;
- (void)setPresetBankSounds:(NSArray<NSString *> *)paths usesOrgan:(BOOL)usesOrgan NS_SWIFT_NAME(setPresetBankSounds(_:usesOrgan:));
- (void)stopAllNotes;
// Rec: grava a mistura das fontes escolhidas (bits 1 Playlist, 2 Pads,
// 4 Efeitos, 8 Click, 16 Módulos) em WAV L/R 24-bit.
- (BOOL)startRecordingToPath:(NSString *)path sources:(NSInteger)sources
    NS_SWIFT_NAME(startRecording(path:sources:));
// Devolve a duração em segundos, ou -1 se o arquivo falhou.
- (double)stopRecording;
- (BOOL)isRecording;
- (double)recordingSeconds;
// Entrada de voz do Vocoder, num aparelho diferente do da saída (id vazio = padrão do sistema).
- (NSArray<NSDictionary<NSString *, id> *> *)listAudioInputDevices;
/// channel -1 soma todas as entradas do aparelho; 0 em diante escolhe uma.
- (BOOL)setVoiceCapture:(BOOL)enabled deviceId:(NSString *)deviceId channel:(NSInteger)channel
    NS_SWIFT_NAME(setVoiceCapture(_:deviceId:channel:));
/// Confere a captura (placa trocada, rota nova) e reabre se ela parou.
- (BOOL)refreshVoiceCapture;
/// Lista de entradas aberta na tela de áudio: o iOS só mostra as entradas com a sessão de entrada ligada.
- (void)setInputBrowsing:(BOOL)enabled NS_SWIFT_NAME(setInputBrowsing(_:));
/// Isolador de voz do sistema (iOS 16 e macOS 13 em diante): separa a voz de instrumentos e barulho, com ~56 ms de atraso.
- (BOOL)voiceIsolationAvailable;
- (BOOL)setVoiceIsolation:(BOOL)enabled NS_SWIFT_NAME(setVoiceIsolation(_:));
- (float)voiceInputPeak;
- (BOOL)setVocoder:(NSInteger)moduleIndex bands:(NSInteger)bands carrier:(NSInteger)carrier
        synthPatch:(NSArray<NSNumber *> *)patch synthHoldMs:(float)holdMs synthOptions:(NSInteger)options
         voiceGain:(float)voiceGain formant:(float)formant attackMs:(float)attackMs releaseMs:(float)releaseMs
        consonants:(float)consonants mix:(float)mix gateDb:(float)gateDb ensemble:(float)ensemble
    NS_SWIFT_NAME(setVocoder(_:bands:carrier:synthPatch:synthHoldMs:synthOptions:voiceGain:formant:attackMs:releaseMs:consonants:mix:gateDb:ensemble:));
- (void)removeVocoder:(NSInteger)moduleIndex NS_SWIFT_NAME(removeVocoder(_:));
/// [pico da voz, Gate aberto (0/1), bandas 0…1]; vazio sem Vocoder no módulo.
- (NSArray<NSNumber *> *)vocoderLevels:(NSInteger)moduleIndex NS_SWIFT_NAME(vocoderLevels(_:));
// CAM com o microfone ligado: a sessão do iOS passa a aceitar entrada (PlayAndRecord).
// Desligado, volta ao normal. No Mac não muda nada.
- (void)setMicrophoneCapture:(BOOL)enabled NS_SWIFT_NAME(setMicrophoneCapture(_:));
// Entrada escolhida no CAM (UID da porta do iOS). O motor pede essa entrada de novo sempre que reabre a
// sessão, para o iOS não voltar para a placa. nil esquece. No Mac não faz nada.
+ (void)setPreferredMicrophoneInput:(nullable NSString *)uid NS_SWIFT_NAME(setPreferredMicrophoneInput(_:));
// MP3 CBR 320 kbps (LAME), com tag gapless.
+ (BOOL)encodeMP3FromWav:(NSString *)source to:(NSString *)destination
    NS_SWIFT_NAME(encodeMP3(fromWav:to:));

// Bronze Drummer (iPad/Mac): 13 canais (0-12) e o Master (13) dentro de um módulo de timbre.
- (BOOL)enableDrummer:(NSInteger)moduleIndex NS_SWIFT_NAME(enableDrummer(_:));
- (void)disableDrummer:(NSInteger)moduleIndex NS_SWIFT_NAME(disableDrummer(_:));
- (BOOL)loadDrummerSoundFontAtPath:(NSString *)path moduleIndex:(NSInteger)moduleIndex channel:(NSInteger)channel
    NS_SWIFT_NAME(loadDrummerSoundFont(_:moduleIndex:channel:));
- (BOOL)loadDrummerSampleAtPath:(NSString *)path moduleIndex:(NSInteger)moduleIndex channel:(NSInteger)channel
    NS_SWIFT_NAME(loadDrummerSample(_:moduleIndex:channel:));
- (void)clearDrummerChannel:(NSInteger)channel moduleIndex:(NSInteger)moduleIndex NS_SWIFT_NAME(clearDrummerChannel(_:moduleIndex:));
/// gain linear (0 = mudo), pan -1…+1, tuning em semitons. channel 13 = Master (tuning ignorado).
- (BOOL)configureDrummerMix:(NSInteger)moduleIndex channel:(NSInteger)channel gain:(float)gain pan:(float)pan tuning:(float)tuning
    NS_SWIFT_NAME(configureDrummerMix(_:channel:gain:pan:tuning:));
- (BOOL)configureDrummerEnvelope:(NSInteger)moduleIndex channel:(NSInteger)channel enabled:(BOOL)enabled
                        attackMs:(float)attackMs decayMs:(float)decayMs sustainDb:(float)sustainDb
                       sustainMs:(float)sustainMs releaseMs:(float)releaseMs
    NS_SWIFT_NAME(configureDrummerEnvelope(_:channel:enabled:attackMs:decayMs:sustainDb:sustainMs:releaseMs:));
- (BOOL)configureDrummerVelocityDepth:(NSInteger)moduleIndex depth:(float)depth NS_SWIFT_NAME(configureDrummerVelocityDepth(_:depth:));
/// Batidas da mesma peça: 0 livre (pratos e hihat), 1 quatro vozes por nota (FX Percussion),
/// 2 mono (Kick, Snare, Toms: a batida nova tira a anterior do mesmo canal em 30 ms).
- (BOOL)configureDrummerStrikeMode:(NSInteger)moduleIndex channel:(NSInteger)channel mode:(NSInteger)mode NS_SWIFT_NAME(configureDrummerStrikeMode(_:channel:mode:));
/// EQ (5 bandas), Compressor (6 valores, como o configureSoundEffects), Reverb e Delay de um canal ou do Master.
- (BOOL)configureDrummerEffects:(NSInteger)moduleIndex channel:(NSInteger)channel
                      eqEnabled:(BOOL)eqEnabled types:(NSArray<NSNumber *> *)types frequencies:(NSArray<NSNumber *> *)frequencies
                          gains:(NSArray<NSNumber *> *)gains qualities:(NSArray<NSNumber *> *)qualities cutStages:(NSArray<NSNumber *> *)cutStages
              compressorEnabled:(BOOL)compressorEnabled compressor:(NSArray<NSNumber *> *)compressor
                  reverbEnabled:(BOOL)reverbEnabled impulse:(NSInteger)impulse reverbMix:(float)reverbMix
                    reverbDecay:(float)reverbDecay reverbLowCut:(float)reverbLowCut reverbMod:(float)reverbMod
                   delayEnabled:(BOOL)delayEnabled delaySync:(BOOL)delaySync delayMs:(float)delayMs
                 beatMultiplier:(float)beatMultiplier feedback:(float)feedback delayMix:(float)delayMix
    NS_SWIFT_NAME(configureDrummerEffects(_:channel:eqEnabled:types:frequencies:gains:qualities:cutStages:compressorEnabled:compressor:reverbEnabled:impulse:reverbMix:reverbDecay:reverbLowCut:reverbMod:delayEnabled:delaySync:delayMs:beatMultiplier:feedback:delayMix:));
- (BOOL)triggerDrummer:(NSInteger)moduleIndex channel:(NSInteger)channel key:(NSInteger)key velocity:(NSInteger)velocity
    NS_SWIFT_NAME(triggerDrummer(_:channel:key:velocity:));
- (BOOL)chokeDrummer:(NSInteger)moduleIndex channel:(NSInteger)channel key:(NSInteger)key NS_SWIFT_NAME(chokeDrummer(_:channel:key:));
/// Picos L/R dos 13 canais e do Master (28 valores); vazio sem bateria no módulo.
- (NSArray<NSNumber *> *)drummerMeterLevels:(NSInteger)moduleIndex NS_SWIFT_NAME(drummerMeterLevels(_:));
@end

NS_ASSUME_NONNULL_END
