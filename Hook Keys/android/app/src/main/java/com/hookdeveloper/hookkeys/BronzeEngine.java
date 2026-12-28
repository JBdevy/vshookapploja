package com.hookdeveloper.hookkeys;

/**
 * The native audio/MIDI engine (JNI over the shared C++ runtime and AAudio).
 * It belongs to no UI: the Capacitor plugin and the native Android host both
 * call it, so no MIDI-critical event has to cross JavaScript.
 */
public final class BronzeEngine {
    static { System.loadLibrary("hook_keys_native"); }
    private BronzeEngine() {}
    public static void ensureLoaded() {}

    public static native double nativeLoadTrack(int sourceId, String path);
    public static native boolean nativeStartRecording(String path, int sources);
    public static native double nativeStopRecording();
    public static native boolean nativeIsRecording();
    public static native boolean nativeEncodeMp3(String wavPath, String mp3Path);
    public static native boolean nativeControlTrack(int sourceId, String action, double seconds, boolean flag, float rate, boolean sync);
    public static native double[] nativeTrackStatus();
    public static native boolean nativeSetTrackOutput(int start, int count, float db, boolean enabled);
    public static native int nativeOutputChannels();
    public static native boolean nativeBeginPresetTransition();
    public static native boolean nativeCommitPresetTransition();
    public static native boolean nativeBeginNativePresetTransition();
    public static native void nativeCancelPresetTransition();
    public static native void nativeSetCompatibilityMode(boolean enabled);
    public static native void nativeSetSeamlessPresetSwitching(boolean enabled);
    public static native void nativeSetLiteMode(boolean enabled);
    public static native void nativeSetPresetBankSounds(String[] paths, boolean usesOrgan);
    public static native boolean nativeStart(int bufferFrames, int sampleRate);
    public static native boolean nativeRestart(
        int bufferFrames, int deviceId, int channels, int sampleRate, boolean preserveEngine
    );
    public static native void nativeStop();
    public static native void nativeSetMidiInputEnabled(boolean enabled);
    public static native boolean nativeAudioOutputReady();
    public static native String nativeAudioDiagnostics();
    public static native float[] nativeModuleMeterLevels();
    public static native float[] nativeEqSpectrum(int moduleIndex);
    public static native float[] nativeModuleAnalysis(int moduleIndex);
    public static native boolean nativeLoadSoundFont(int moduleIndex, String path);
    public static native boolean nativeLoadOrganVoice(int drawbarIndex, String path);
    public static native boolean nativeLoadPadBank(int bankIndex, String path);
    public static native boolean nativeSetPadNote(
        int bankIndex, int note, boolean enabled, int velocity
    );
    public static native boolean nativeSetPadOutput(
        float db, boolean enabled, int channelStart, int channelCount,
        float lowCutHz, float highCutHz
    );
    public static native void nativeSetOrganDrawbarPosition(int drawbarIndex, int position);
    public static native void nativeSetOrganLowerDrawbarPosition(int drawbarIndex, int position);
    public static native void nativeSetOrganManualInputs(int upper, int lower);
    public static native boolean nativeSetOrganRotary(int speed, float slowHz, float fastHz, float rampSeconds, float depth);
    public static native boolean nativeSetOrganCabinet(boolean enabled);
    public static native boolean nativeCloneSoundFont(int sourceModuleIndex, int targetModuleIndex);
    public static native void nativeUnloadSoundFont(int moduleIndex);
    public static native boolean nativeSendMidi(int inputSlot, int status, int data1, int data2, long timestamp);
    public static native boolean nativeConfigureModule(
        int moduleIndex,
        boolean enabled,
        int inputSlot,
        int lowNote,
        int highNote,
        int octave,
        boolean sustain,
        boolean modulation,
        boolean gmDrumHiHatChoke,
        int drumZeroReleaseMask0,
        int drumZeroReleaseMask1,
        int drumZeroReleaseMask2,
        int drumZeroReleaseMask3,
        float volumeDb,
        int polyphony,
        int velocityCurve0,
        int velocityCurve1,
        int velocityCurve2,
        int velocityCurve3,
        int velocityCurve4,
        boolean noVelocitySensitivity,
        boolean mono,
        boolean legato,
        int outputChannelStart,
        int outputChannelCount,
        boolean outputDualMono,
        boolean pitchBend
    );
    public static native boolean nativeSetModuleGain(int moduleIndex, float db);
    public static native boolean nativeSetModuleEnabledMask(int mask);
    public static native boolean nativeLoadEffect(int bankIndex, int itemIndex, String path);
    public static native boolean nativeTriggerEffect(int bankIndex, int itemIndex, boolean enabled, float gainDb);
    public static native boolean nativeSetEffectGain(int bankIndex, int itemIndex, float gainDb);
    public static native boolean nativeSetEffectOutput(float db, boolean enabled, int channelStart, int channelCount);
    public static native boolean[] nativeEffectActivity();
    /** kind 0 clears every mapping, 1 pad, 2 FX; FX mode 0 one-shot, 1 toggle, 2 gate. */
    public static native void nativeSetPerformanceMapping(int note, int kind, int bankIndex, int itemIndex, int mode, float gainDb);
    public static native boolean nativeConfigureModuleEffects(
        int moduleIndex,
        float cutoffHz,
        int[] cutoffVelocity,
        int cutoffFilterType,
        boolean cutoffEnvelopeEnabled,
        float cutoffEnvelopeAttackMs,
        float cutoffEnvelopeDecayMs,
        float cutoffEnvelopeSustain,
        float cutoffEnvelopeReleaseMs,
        float cutoffEnvelopeDepthOctaves,
        int[] eqTypes,
        float[] eqFrequencies,
        float[] eqGains,
        float[] eqQualities,
        int[] eqCutStages,
        float compressorThresholdDb,
        float compressorRatio,
        float compressorAttackMs,
        float compressorReleaseMs,
        float compressorGainDb,
        float compressorMix,
        boolean delaySync,
        float delayMs,
        float delayBeatMultiplier,
        float delayFeedback,
        float delayMix,
        float reverbDecay,
        float reverbDampen,
        float reverbMod,
        float reverbLowCut,
        float reverbSize,
        float reverbMix, int reverbImpulse, boolean rotaryEnabled, int rotarySpeed,
        float rotarySlowHz, float rotaryFastHz, float rotaryRampSeconds,
        float rotaryDepth, float rotaryMix, boolean rotaryModulationEnabled,
        boolean rotaryCabinetEnabled,
        boolean chorusEnabled, float chorusRateHz, float chorusDepth, float chorusMix,
        boolean loFiEnabled, float loFiBitDepth, float loFiSampleRateHz, float loFiMix,
        boolean loFiVinylEnabled, float loFiNoise,
        boolean autoFaderEnabled, float autoFaderBeats, float autoFaderDepthDb,
        float inputGainDb
    );
    public static native boolean nativeConfigureModuleEnvelope(
        int moduleIndex, float attackMs, float holdMs, float decayMs, float releaseMs, float glideMs,
        float sustainDb
    );
    public static native boolean nativeConfigureModulePitch(
        int moduleIndex, float tuning, int transpose, float lowCutHz
    );
    public static native boolean nativeConfigureModuleNoise(
        int moduleIndex, boolean pedal, float pedalDb, boolean release, float releaseDb, boolean felt, float feltDb,
        int sameKeyMode, boolean rePedaling
    );
    /** Felt: o SF2 fixo do feltro, carregado uma vez e dividido entre os módulos de piano. */
    public static native boolean nativeLoadFeltSoundFont(String path);
    public static native boolean nativeConfigureModuleAmp(int moduleIndex, float depthPercent, int[] curve);
    public static native boolean nativeConfigureModuleVelocityInputs(int moduleIndex, int[] velocity, int[] amp);
    public static native boolean nativeConfigureModuleModulation(
        int moduleIndex, int mode, float rateHz, float intensity
    );
    public static native boolean nativeConfigureVelocityLimits(
        int moduleIndex, int ignoreAbove, int ceiling, int oscillator1Limit, int oscillator2Limit, int oscillator3Limit,
        int ignoreBelow
    );
    public static native boolean nativeConfigureGlide(
        int moduleIndex, boolean portamento, boolean velocityGateEnabled,
        boolean velocityGateInverted, int velocityThreshold
    );
    /** Vocoder no módulo; `values` = voz, formant, attack, release, consoantes, mix, gate, ensemble. */
    public static native boolean nativeSetVocoder(int moduleIndex, int bands, int carrier, float[] patch, float holdMs,
            int options, float[] values);
    public static native void nativeRemoveVocoder(int moduleIndex);
    /** Voz, Gate aberto (1/0) e as bandas; vazio sem Vocoder no módulo. */
    public static native float[] nativeVocoderLevels(int moduleIndex);
    /** Entrada de voz num stream próprio; `channel` -1 soma todas as entradas. */
    public static native boolean nativeSetVoiceCapture(boolean enabled, int deviceId, int channels, int channel);
    public static native boolean nativeRefreshVoiceCapture();
    public static native void nativeSetVoiceIsolation(boolean enabled);
    public static native boolean nativeConfigureSynth(float[] patch, float holdMs);
    // options: bits 0..2 turn OSC 1..3 off, bit 3 is Glide Auto (legato only).
    public static native boolean nativeConfigureSynthOptions(float[] patch, float holdMs, int options);
    public static native boolean nativeSetTempo(float bpm);
    public static native boolean nativeSetGlobalTranspose(int semitones);
    public static native boolean nativeConfigureTranceGate(int moduleIndex, boolean enabled, int steps,
        int length, float beatMultiplier, float measureBeats, float gate, float depth, float attackMs, float releaseMs, float swing);
    public static native boolean nativeSetMetronomeOutput(int channelStart, int channelCount);
    public static native boolean nativeConfigureMetronome(
        boolean enabled, float bpm, float volume, int clickSound,
        boolean accentEnabled, boolean doubleTimeEnabled, int timeSignatureNumerator, int timeSignatureDenominator,
        boolean restart
    );
    public static native boolean nativeSetOutputGain(
        float db, boolean enabled, int channelStart, int channelCount);
    public static native void nativeStopAllNotes();

    // Editor pages of the native host: the same runtime calls as the iOS bridge.
    public static native boolean nativeConfigureEqualizer(int moduleIndex, boolean enabled, float[] types,
        float[] frequencies, float[] gains, float[] qualities, float[] cutStages);
    public static native boolean nativeConfigureReverb(int moduleIndex, boolean enabled, int impulse, float mix, float decay, float lowCut, float mod);
    public static native boolean nativeConfigureDelay(int moduleIndex, boolean enabled, boolean sync, float milliseconds,
        float beatMultiplier, float feedback, float mix);
    public static native boolean nativeConfigureSoundEffects(int moduleIndex, boolean compressorEnabled, float[] compressor,
        boolean chorusEnabled, float[] chorus, boolean vibesEnabled, float[] vibes, boolean vinylEnabled);
    public static native boolean nativeConfigureStompEffects(int moduleIndex, boolean wahEnabled, float[] wah,
        boolean phaserEnabled, float[] phaser, boolean ampEnabled, float[] amp);
    public static native boolean nativeConfigureGainLimiter(int moduleIndex, boolean enabled);
    public static native boolean nativeConfigureTone(int moduleIndex, boolean enabled, int type, float[] values,
        float[] velocity, boolean envelopeEnabled);
    public static native boolean nativeConfigurePerformance(int moduleIndex, float[] routing, float[] velocity,
        boolean sustain, boolean modulation, boolean noSens, boolean dualMono);
    public static native boolean nativeConfigureArpeggiator(int moduleIndex, boolean enabled, int mode, int octaves,
        float beatMultiplier, float measureBeats, float gate, float swing, boolean autoFaderEnabled,
        float autoFaderBeats, float autoFaderDepthDb);
}
