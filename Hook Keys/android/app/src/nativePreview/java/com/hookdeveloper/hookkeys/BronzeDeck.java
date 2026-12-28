package com.hookdeveloper.hookkeys;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.ArrayList;
import java.util.Set;
import java.util.UUID;
import java.util.Map;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.function.Consumer;

/**
 * State of the native player and the commands it sends to the engine, mirroring
 * BronzeNativeAppModel on iOS. Session fields keep the iOS names so a session
 * travels between platforms.
 */
final class BronzeDeck {
    static final int[] MODULE_IDS = {0, 1, 2, 3, 6, 7};
    static final int NORMAL_MODULES = 4;
    static final int ORGAN = 6, SYNTH = 7;
    static final int BANK_COUNT = 4, SLOTS_PER_BANK = 16;
    static final double MAX_FADER = 1; // 0 dB
    private static final int ALL_INPUTS = 0xff;
    private static final String TAG = "BronzeDeck";

    interface Listener {
        void deckChanged();
        void deckMessage(String text);
    }

    enum Engine { STARTING, READY, FAILED }

    final ExecutorService audio = Executors.newSingleThreadExecutor();
    private final Handler main = new Handler(Looper.getMainLooper());
    private final Context context;
    private final File sessionFile;
    private Listener listener;

    Engine engine = Engine.STARTING;
    final double[] faders = new double[8];
    final boolean[] enabled = new boolean[8];
    Integer solo;
    final int[] lowNote = new int[8], highNote = new int[8], octave = new int[8], polyphony = new int[8];
    final boolean[] sustain = new boolean[8], modulation = new boolean[8], noSens = new boolean[8];
    final int[][] velocityCurve = new int[8][];
    final String[] soundName = new String[8], soundKey = new String[8];
    /** BronzeLibrary.pedalNoise: catalog sounds that take the pedal noise (Grand Piano and Upright). */
    java.util.function.Predicate<String> pedalNoiseSounds = key -> false;
    /** BronzeLibrary.releaseNoise: catalog sounds that take the release noise (Grand Piano, Upright, Premium). */
    java.util.function.Predicate<String> releaseNoiseSounds = key -> false;
    /** Release Noise exists only on the first four modules. */
    static final int RELEASE_NOISE_MODULES = 4;
    final JSONObject[] snapshots = new JSONObject[8];
    /** Editor pages of each module, in the iOS session format (BronzeModuleSettings.KEYS). */
    final JSONObject[] settings = new JSONObject[8];
    private final JSONObject[] factory = new JSONObject[8];
    /** The Bronze Synth: CatSynth bank, current patch and the 16 user presets (BronzeUserWorkspace). */
    final BronzeSynthCatalog synthCatalog;
    double[] synth;
    double synthHold;
    /** CatSynth options outside the 34-value patch: bits 0..2 turn OSC 1..3 off, bit 3 is Glide Auto. */
    int synthOptions;
    final JSONObject[] synthPresets = new JSONObject[16];
    Integer activeSynthPreset = 0;
    private final Map<String, JSONObject> pendingSends = new java.util.LinkedHashMap<>();
    private final Map<String, JSONObject> committedSends = new HashMap<>();
    private boolean sending;
    int loadingModule = -1;
    /** Organ performance state is global, outside preset slots (iOS session names). */
    final int[] organDrawbars = {8, 8, 8, 0, 0, 0, 0, 0, 0};
    int rotarySpeed = 1;
    double rotarySlowHz = 1.12, rotaryFastHz = 7.75, rotaryRampSeconds = 1.2, rotaryDepth = 1;
    boolean organCabinet = true;

    final double[] busLevels = {1, 1, 1, 1, 1};
    final boolean[] busEnabled = {true, true, true, true, true};
    /** Output route of each bus (Playlist, Pads, Effects, Metrônomo, Módulos): mixer.channelStarts/channelCounts. */
    final int[] busStart = {0, 0, 0, 0, 0}, busCount = {2, 2, 2, 2, 2};
    /** Device settings, outside the session (UserDefaults on iOS: bronze.audioBuffer, bronze.sampleRate, bronze.liteMode, bronze.seamless). */
    private final SharedPreferences preferences;
    int bufferFrames = 256, sampleRate = 48000;
    String audioDevice = "";
    int audioDeviceChannels = 2, outputChannels = 2;
    boolean liteMode, seamless;
    /** workspace.midi.presetCompatibilityMode: 0 off, 1 CC 91, 2 MX61. */
    int compatibility;
    private final Map<String, int[]> mx61Banks = new HashMap<>();
    int globalOctave, globalTranspose;
    boolean mono;
    double tempo = 120;
    int numerator = 4, denominator = 4, clickSound = 1;
    boolean metronome, accent, doubleTime;
    int bank;
    Integer activePreset;
    final String[] presetNames = new String[96];
    final int[] presetColors = new int[96];
    /** BronzePresetSlot of each preset: name, color, modules (null while empty) and faderMappings. */
    private final JSONObject[] presetSlots = new JSONObject[96];
    /** BronzeBankFaders per bank: "default", "master", "bank2" (Remap 1) or "remap2", and the shared volumes. */
    final String[] bankFaderMode = {"default", "default", "default", "default"};
    final double[][] bankVolumes = new double[BANK_COUNT][8];
    /** A preset is being applied: the engine is inside a transition. */
    boolean applyingPreset;
    private Integer queuedMidiPreset;
    final String[] bankNames = {"A", "B", "C", "D", "E", "F"};
    Integer rangeLearnModule;
    boolean rangeLearnLow = true;
    double pitch = 0.5, modWheel;
    final float[] moduleLevels = new float[16];
    final float[] busPeaks = new float[10];
    private final Map<Integer, Boolean> heldNotes = new HashMap<>();
    private final long[] tempoTaps = new long[5];
    private int tapCount;
    private JSONObject session = new JSONObject();
    private final Runnable saver = this::saveNow;

    /** Pads (two bundled SF2 banks) and FX: eight banks of 12 (six shown); bank 0 "Church" is bundled. */
    static final int FX_BANKS = 8, FX_SHOWN = 6;
    static final String[] CHURCH = {"Kick", "Bump", "SineDrop", "BourineFx", "ClapFx", "ClapVerb", "ClapBourine",
        "PluckFx", "ClipVerb", "Carillon", "DoupFx", "Reverse"};
    static final String[] MEDIA_EXTENSIONS = {"mp3", "wav", "wave", "m4a", "aif", "aiff", "caf", "flac", "aac", "ogg", "opus"};
    int padBank;
    double padLow = 0, padHigh = 1;
    Integer activePad;
    private int activePadBank;
    final String[] fxBankNames = new String[FX_BANKS];
    final String[][] fxNames = new String[FX_BANKS][12], fxKeys = new String[FX_BANKS][12];
    final String[][] fxTrigger = new String[FX_BANKS][12], fxRelease = new String[FX_BANKS][12];
    final double[][] fxGain = new double[FX_BANKS][12];
    final int[][] fxColor = new int[FX_BANKS][12];
    int fxBank;
    boolean bundledEffectsReady, loadingFXBank, importingMedia, padsVisible;
    private final Set<Integer> readyFX = new HashSet<>(), pressedEffects = new HashSet<>();
    Integer activeEffect;
    final float[] effectLevels = new float[12];

    BronzeDeck(Context context) {
        this.context = context.getApplicationContext();
        BronzeModuleSettings.pedalNoiseAllowed = this::pedalNoiseAvailable;
        BronzeModuleSettings.releaseNoiseAllowed = this::releaseNoiseAvailable;
        File directory = new File(context.getFilesDir(), "BronzeKeys");
        if (!directory.isDirectory() && !directory.mkdirs()) Log.w(TAG, "Session folder unavailable");
        sessionFile = new File(directory, "native-session.json");
        preferences = context.getSharedPreferences("bronze.native.settings", Context.MODE_PRIVATE);
        bufferFrames = preferences.getInt("audioBuffer", 256);
        if (bufferFrames != 64 && bufferFrames != 128 && bufferFrames != 512) bufferFrames = 256;
        sampleRate = preferences.getInt("sampleRate", 48000) == 44100 ? 44100 : 48000;
        audioDevice = preferences.getString("audioDevice", "");
        audioDeviceChannels = Math.max(1, Math.min(32, preferences.getInt("audioDeviceChannels", 2)));
        liteMode = preferences.getBoolean("liteMode", false);
        seamless = preferences.getBoolean("seamless", false);
        showChords = preferences.getBoolean("chordDisplay", false);
        for (int i = 0; i < 96; i++) setSlot(i, emptySlot(i));
        for (double[] volumes : bankVolumes) java.util.Arrays.fill(volumes, 1);
        synthCatalog = BronzeSynthCatalog.load(context);
        synth = synthCatalog.presets[0].values.clone();
        synthHold = synthCatalog.presets[0].holdMs;
        synthOptions = 0;
        for (int i = 0; i < 16; i++) synthPresets[i] = factorySynthPreset(i);
        resetFX();
        applyFactory();
    }

    private void resetFX() {
        for (int b = 0; b < FX_BANKS; b++) {
            fxBankNames[b] = b == 0 ? "Church" : "FX " + (b + 1);
            for (int i = 0; i < 12; i++) {
                fxNames[b][i] = b == 0 ? CHURCH[i] : "FX " + (i + 1); fxColor[b][i] = i % 8;
                fxKeys[b][i] = null; fxTrigger[b][i] = null; fxRelease[b][i] = null; fxGain[b][i] = 0;
            }
        }
        fxBank = 0;
    }

    // MARK: backup (BronzeNativeAppModel exportBackup / importBackup)

    boolean backupBusy;
    String backupMessage = "";

    boolean canBackup() {
        return engine == Engine.READY && !backupBusy && !applyingPreset && !importingMedia && !loadingFXBank
            && !loadingTrack && loadingModule < 0;
    }

    void setBackupMessage(String text) {
        backupMessage = text == null ? "" : text;
        if (listener != null) listener.deckChanged();
    }

    /** The session as it is now, saved first (the backup reads every setting from it). */
    JSONObject backupSession() throws Exception {
        main.removeCallbacks(saver);
        saveNow();
        return new JSONObject(session.toString());
    }

    BronzeBackup.Files backupFiles(BronzeLibrary library) {
        return new BronzeBackup.Files() {
            @Override public File soundFile(String key) { return BronzeDeck.this.soundFile(key); }
            @Override public String catalogId(String key) {
                BronzeLibrary.Sound sound = library.sound(key);
                return sound == null ? null : sound.id;
            }
            @Override public File mediaFile(String key) { return BronzeDeck.this.mediaFile(key); }
            @Override public int synthBankRevision() { return synthCatalog.bankRevision; }
            @Override public int synthControls() { return synthCatalog.controls.length; }
        };
    }

    /**
     * restoreBackup: the restored session replaces the saved one (a copy of the old one is kept),
     * the deck starts from its defaults, reads it and the engine reopens with every sound.
     */
    void adoptBackup(JSONObject next, Consumer<String> done) {
        main.removeCallbacks(saver);
        stopSelectedTrack();
        stopKeyboardNotes();
        endEffectTouches();
        if (engine == Engine.READY) BronzeEngine.nativeStopAllNotes();
        byte[] bytes = next.toString().getBytes(StandardCharsets.UTF_8);
        engine = Engine.STARTING;
        changed();
        audio.execute(() -> {
            File recovery = new File(sessionFile.getParentFile(), "BeforeRestore.json");
            try { if (sessionFile.isFile()) Files.copy(sessionFile.toPath(), recovery.toPath(), java.nio.file.StandardCopyOption.REPLACE_EXISTING); }
            catch (IOException error) { Log.w(TAG, "Previous session copy failed", error); }
            write(bytes);
            main.post(() -> {
                resetForRestore();
                restoreSession();
                boot(true, done);
            });
        });
    }

    private void resetForRestore() {
        session = new JSONObject();
        for (int i = 0; i < 96; i++) setSlot(i, emptySlot(i));
        for (double[] volumes : bankVolumes) java.util.Arrays.fill(volumes, 1);
        java.util.Arrays.fill(bankFaderMode, "default");
        String[] ids = {"A", "B", "C", "D", "E", "F"};
        System.arraycopy(ids, 0, bankNames, 0, ids.length);
        java.util.Arrays.fill(soundKey, null);
        java.util.Arrays.fill(soundName, null);
        java.util.Arrays.fill(snapshots, null);
        solo = null;
        synth = synthCatalog.presets[0].values.clone();
        synthHold = synthCatalog.presets[0].holdMs;
        synthOptions = 0;
        for (int i = 0; i < 16; i++) synthPresets[i] = factorySynthPreset(i);
        activeSynthPreset = 0;
        resetFX();
        java.util.Arrays.fill(busLevels, 1);
        java.util.Arrays.fill(busEnabled, true);
        java.util.Arrays.fill(busStart, 0);
        java.util.Arrays.fill(busCount, 2);
        globalOctave = 0; globalTranspose = 0; mono = false; compatibility = 0;
        padBank = 0; padLow = 0; padHigh = 1; activePad = null;
        metronome = false;
        bank = 0; activePreset = null;
        applyFactory();
    }

    void setListener(Listener listener) { this.listener = listener; }

    // MARK: start

    void start() {
        restoreSession();
        boot(false, null);
    }

    /** Opens the audio stream on a fresh engine and loads every sound into it: the app start, or a new sample rate. */
    private void boot(boolean reopen, Consumer<String> done) {
        engine = Engine.STARTING;
        // A new runtime starts without samples or sounding pads.
        endEffectTouches();
        readyFX.clear(); bundledEffectsReady = false; activePad = null;
        // The new runtime has no track: the selection is loaded again once ready.
        trackPlaying = false; trackName = null; trackKey = null; trackPlaylist = null; trackId = null;
        trackPosition = 0; trackDuration = 0; loadingTrack = false;
        java.util.Arrays.fill(effectLevels, 0);
        JSONObject[][] pages = new JSONObject[8][];
        for (int index : MODULE_IDS) pages[index] = snapshotPages(index);
        final int frames = bufferFrames, rate = sampleRate, device = deviceNumber(), channels = audioDeviceChannels;
        final boolean lite = liteMode;
        audio.execute(() -> {
            BronzeEngine.nativeSetLiteMode(lite);
            boolean started = reopen || device != 0
                ? BronzeEngine.nativeRestart(frames, device, channels, rate, false)
                : BronzeEngine.nativeStart(frames, rate);
            // A refused device falls back to the system output: the app still plays.
            final boolean fellBack = !started && device != 0 && BronzeEngine.nativeAudioOutputReady();
            if (fellBack) started = true;
            if (started) {
                BronzeEngine.nativeSetMidiInputEnabled(true);
                started = BronzeAssets.loadOrgan(context) && BronzeAssets.loadPads(context);
                if (!started) Log.e(TAG, "Bundled organ or pads failed to load");
            }
            String[] paths = new String[8];
            for (int i = 0; i < NORMAL_MODULES; i++) {
                File file = soundKey[i] == null ? null : soundFile(soundKey[i]);
                paths[i] = file != null && file.isFile() ? file.getAbsolutePath() : null;
            }
            boolean[] loaded = new boolean[8];
            if (started) for (int i = 0; i < NORMAL_MODULES; i++) {
                if (paths[i] != null) loaded[i] = BronzeEngine.nativeLoadSoundFont(i, paths[i]);
            }
            if (started) {
                configureSynth();
                for (int index : MODULE_IDS) sendEffects(index, pages[index]);
            }
            final boolean ready = started;
            final int opened = BronzeEngine.nativeOutputChannels();
            main.post(() -> {
                engine = ready ? Engine.READY : Engine.FAILED;
                if (fellBack) forgetAudioDevice();
                if (ready) {
                    outputChannels = Math.max(1, opened);
                    fitRoutes();
                    for (int i = 0; i < NORMAL_MODULES; i++) {
                        if (soundKey[i] != null && !loaded[i]) { soundKey[i] = null; soundName[i] = null; enabled[i] = false; }
                    }
                    for (int index : MODULE_IDS) { configure(index); sendVoice(index); }
                    sendOrgan();
                    applyMixer();
                    BronzeEngine.nativeSetTempo((float) tempo);
                    applyMetronome(false);
                    loadBundledEffects();
                    loadSelectedFXBank();
                    if (playlists.selectedTrack != null) selectUserTrack(playlists.selectedTrack, false);
                } else message("Não foi possível iniciar o áudio nativo.");
                changed();
                if (done != null) done.accept(!ready ? "Não foi possível iniciar o áudio nativo."
                    : fellBack ? "O dispositivo de áudio não abriu: tocando na saída do sistema." : null);
            });
        });
    }

    // MARK: audio settings (BronzeNativeSettingsView changeAudio / selectAudioDevice)

    private int deviceNumber() {
        try { return audioDevice.isEmpty() ? 0 : Integer.parseInt(audioDevice); }
        catch (NumberFormatException error) { return 0; }
    }

    private void forgetAudioDevice() {
        audioDevice = "";
        audioDeviceChannels = 2;
        saveDeviceSettings();
    }

    private void saveDeviceSettings() {
        preferences.edit().putInt("audioBuffer", bufferFrames).putInt("sampleRate", sampleRate)
            .putString("audioDevice", audioDevice).putInt("audioDeviceChannels", audioDeviceChannels)
            .putBoolean("liteMode", liteMode).putBoolean("seamless", seamless).apply();
    }

    /** Routes past the opened channels go back to 1 + 2, as when an interface is unplugged. */
    private void fitRoutes() {
        for (int bus = 0; bus < 5; bus++) {
            if (busStart[bus] + busCount[bus] > outputChannels) { busStart[bus] = 0; busCount[bus] = Math.min(2, outputChannels); }
        }
    }

    /**
     * Reopens the stream on another device, buffer or sample rate. The same rate keeps the running
     * engine and its sounds; a new rate needs a fresh engine, so every sound loads again.
     */
    void changeAudio(String device, int channels, int frames, int rate, Consumer<String> done) {
        if (engine != Engine.READY) { done.accept("Aguarde o motor ficar pronto."); return; }
        stopKeyboardNotes();
        BronzeEngine.nativeStopAllNotes();
        audioDevice = device == null ? "" : device;
        audioDeviceChannels = Math.max(1, Math.min(32, channels));
        bufferFrames = frames;
        boolean preserve = rate == sampleRate;
        sampleRate = rate;
        saveDeviceSettings();
        if (!preserve) { changed(); boot(true, done); return; }
        final int id = deviceNumber(), count = audioDeviceChannels;
        engine = Engine.STARTING;
        changed();
        audio.execute(() -> {
            boolean opened = BronzeEngine.nativeRestart(frames, id, count, rate, true);
            boolean ready = opened || BronzeEngine.nativeAudioOutputReady();
            int channelCount = BronzeEngine.nativeOutputChannels();
            main.post(() -> {
                engine = ready ? Engine.READY : Engine.FAILED;
                if (!opened) forgetAudioDevice();
                if (ready) {
                    outputChannels = Math.max(1, channelCount);
                    fitRoutes();
                    BronzeEngine.nativeSetMidiInputEnabled(true);
                    for (int index : MODULE_IDS) configure(index);
                    applyMixer();
                }
                changed();
                done.accept(opened ? null : ready ? "Não foi possível abrir o dispositivo de áudio selecionado." : "Não foi possível iniciar o áudio nativo.");
            });
        });
    }

    /** "Em uso: N amostras · x ms", read from the stream diagnostics. */
    String effectiveBuffer() {
        if (engine != Engine.READY) return "Buffer efetivo indisponível";
        String text = BronzeEngine.nativeAudioDiagnostics();
        java.util.regex.Matcher buffer = java.util.regex.Pattern.compile("buffer (\\d+)").matcher(text);
        java.util.regex.Matcher rate = java.util.regex.Pattern.compile("(\\d+) Hz").matcher(text);
        if (!buffer.find() || !rate.find()) return "Buffer efetivo indisponível";
        int frames = Integer.parseInt(buffer.group(1)), hz = Integer.parseInt(rate.group(1));
        if (frames <= 0 || hz <= 0) return "Buffer efetivo indisponível";
        return String.format(java.util.Locale.US, "Em uso: %d amostras · %.2f ms", frames, frames * 1000.0 / hz);
    }

    void setBusRoute(int bus, int start, int count) {
        if (bus < 0 || bus >= 5 || start < 0 || (count != 1 && count != 2) || start + count > outputChannels) return;
        busStart[bus] = start;
        busCount[bus] = count;
        if (bus == 4) for (int index : MODULE_IDS) {
            // Modules on "Padrão" follow the Módulos bus.
            JSONObject performance = performance(index);
            if (performance.optBoolean("outputUsesDefault", false)) {
                try { performance.put("outputStart", start).put("outputCount", count); } catch (Exception ignored) {}
                configure(index);
            }
        }
        applyMixer();
        changed();
    }

    void setSeamless(boolean enabled) {
        seamless = enabled;
        saveDeviceSettings();
        if (engine == Engine.READY) BronzeEngine.nativeSetSeamlessPresetSwitching(enabled);
        changed();
        preparePresetSounds();
    }

    // MARK: Lite mode (BronzeNativeAppModel.setLiteMode): the Organ leaves and frees its samples.

    boolean moduleIsAvailable(int index) { return index != ORGAN || !liteMode; }

    void setLiteMode(boolean enabled) {
        if (enabled == liteMode) return;
        liteMode = enabled;
        saveDeviceSettings();
        if (enabled) {
            if (solo != null && solo == ORGAN) solo = null;
            if (rangeLearnModule != null && rangeLearnModule == ORGAN) rangeLearnModule = null;
        }
        audio.execute(() -> BronzeEngine.nativeSetLiteMode(enabled));
        applyActivation();
    }

    // MARK: compatibility mode (BronzeNativeAppModel.setCompatibility / receiveControl / receiveProgram)

    void setCompatibility(int mode) {
        if (mode < 0 || mode > 2 || mode == compatibility) return;
        compatibility = mode;
        mx61Banks.clear();
        if (engine == Engine.READY) BronzeEngine.nativeSetCompatibilityMode(mode != 0);
        changed();
    }

    /** External MIDI, on the main thread, after the engine already played it. */
    void midiMessage(int slot, String device, int status, int data1, int data2) {
        int type = status & 0xf0, channel = (status & 0x0f) + 1;
        if (slot == 0 && (type == 0x90 || type == 0x80) && data1 >= 0 && data1 < 128) chordNote(data1, type == 0x90 && data2 > 0);
        if (slot == 0 && type == 0xb0 && data1 == 64) chordPedal(data2 >= 64);
        if (type == 0x90 && data2 > 0) acceptRangeNote(data1);
        if (type == 0xb0) {
            if (channel == 1 && (data1 == 0 || data1 == 32)) {
                int[] bankSelect = mx61Banks.get(device);
                if (bankSelect == null) mx61Banks.put(device, bankSelect = new int[]{-1, -1});
                bankSelect[data1 == 0 ? 0 : 1] = data2;
            }
            if (compatibility == 1 && data1 == 91 && data2 >= 1 && data2 <= SLOTS_PER_BANK) requestMidiPreset(data2 - 1);
        } else if (type == 0xc0 && compatibility == 2) {
            int[] bankSelect = mx61Banks.get(device);
            if (channel == 1 && bankSelect != null && bankSelect[0] == 63 && bankSelect[1] == 80 && data1 >= 16 && data1 <= 31) {
                requestMidiPreset(data1 - 16);
            }
        }
    }

    private void requestMidiPreset(int slot) {
        if (engine != Engine.READY) return;
        int index = bank * SLOTS_PER_BANK + slot;
        if (applyingPreset) queuedMidiPreset = index;
        else if (activePreset == null || activePreset != index) recallPreset(index);
    }

    void stop() {
        main.removeCallbacks(saver);
        saveNow();
        audio.execute(BronzeEngine::nativeStop);
    }

    // MARK: modules

    boolean receivesNotes(int index) {
        if (!moduleIsAvailable(index)) return false;
        return solo != null ? solo == index : enabled[index];
    }

    boolean hasSound(int index) {
        return index >= NORMAL_MODULES || soundKey[index] != null;
    }

    String soundLabel(int index) {
        if (index == ORGAN) return "Organ";
        if (index == SYNTH) return "Bronze Synth";
        return soundName[index] == null ? "+" : soundName[index];
    }

    void toggleEnabled(int index) {
        if (solo != null && solo == index) { enabled[index] = false; solo = null; }
        else enabled[index] = !enabled[index];
        applyActivation();
    }

    void toggleSolo(int index) {
        solo = solo != null && solo == index ? null : index;
        applyActivation();
    }

    private void applyActivation() {
        if (engine == Engine.READY) {
            int mask = 0;
            for (int index : MODULE_IDS) if (receivesNotes(index)) mask |= 1 << index;
            BronzeEngine.nativeSetModuleEnabledMask(mask);
        }
        changed();
    }

    static double gainDb(double value) { return value <= 0 ? -90 : 36 * value - 36; }

    void setFader(int index, double value) {
        faders[index] = Math.max(0, Math.min(MAX_FADER, value));
        if (engine == Engine.READY) BronzeEngine.nativeSetModuleGain(index, (float) gainDb(faders[index]));
        int current = activePreset == null ? bank : activePreset / SLOTS_PER_BANK;
        if (sharesVolumes(current)) bankVolumes[current][index] = faders[index];
        changed();
    }

    void shiftModuleOctave(int index, int step) {
        octave[index] = Math.max(-3, Math.min(3, octave[index] + step));
        configure(index); changed();
    }

    void toggleSustain(int index) { sustain[index] = !sustain[index]; configure(index); changed(); }

    void toggleModulation(int index) { modulation[index] = !modulation[index]; configure(index); changed(); }

    void learnRange(int index, boolean low) {
        if (rangeLearnModule != null && rangeLearnModule == index && rangeLearnLow == low) rangeLearnModule = null;
        else { rangeLearnModule = index; rangeLearnLow = low; }
        changed();
    }

    private void acceptRangeNote(int note) {
        if (rangeLearnModule == null) return;
        int index = rangeLearnModule;
        if (rangeLearnLow) { lowNote[index] = note; highNote[index] = Math.max(note, highNote[index]); }
        else { highNote[index] = note; lowNote[index] = Math.min(note, lowNote[index]); }
        rangeLearnModule = null;
        configure(index);
    }

    private void configure(int index) {
        if (engine != Engine.READY) return;
        int[] curve = velocityCurve[index];
        BronzeEngine.nativeConfigureModule(index, receivesNotes(index), ALL_INPUTS,
            lowNote[index], highNote[index], octave[index], sustain[index], modulation[index],
            false, 0, 0, 0, 0, (float) gainDb(faders[index]), polyphony[index],
            curve[0], curve[1], curve[2], curve[3], curve[4], noSens[index], false, false, 0, 2, mono, true);
        // Mode, MIDI input, output and velocity limits come from the editor page.
        if (!BronzeModuleSettings.sendPerformance(index, performance(index))) Log.w(TAG, "Performance refused: module " + (index + 1));
    }

    /** Pedal Noise: modules 1-6 playing a Grand Piano or Upright catalog sound. */
    boolean pedalNoiseAvailable(int index) {
        return index >= 0 && index < NORMAL_MODULES && soundKey[index] != null && pedalNoiseSounds.test(soundKey[index]);
    }

    /** Release Noise: modules 1-4 playing a Grand Piano, Upright or Premium catalog sound. */
    boolean releaseNoiseAvailable(int index) {
        return index >= 0 && index < RELEASE_NOISE_MODULES && soundKey[index] != null && releaseNoiseSounds.test(soundKey[index]);
    }

    /** The catalog arrived after the session: modules with the pedal on are sent again. */
    void resendPedalNoise() {
        if (engine != Engine.READY) return;
        for (int i = 0; i < NORMAL_MODULES; i++) {
            JSONObject p = settings[i] == null ? null : settings[i].optJSONObject("performance");
            if (p != null && (p.optBoolean("pedalNoise") || p.optBoolean("releaseNoise"))) BronzeModuleSettings.sendPerformance(i, performance(i));
        }
        changed();
    }

    private void configureSynth() {
        if (!BronzeEngine.nativeConfigureSynthOptions(floats(synth), (float) synthHold, synthOptions)) Log.e(TAG, "CatSynth patch refused");
    }

    private static float[] floats(double[] values) {
        float[] result = new float[values.length];
        for (int i = 0; i < values.length; i++) result[i] = (float) values[i];
        return result;
    }

    // MARK: Bronze Synth (BronzeNativeAppModel setSynth / recallSynthPreset / resetSynthPreset)

    /** BronzeSynth.envelope: the amplifier envelope of a patch, in the module envelope format. */
    static JSONObject synthEnvelope(JSONObject base, double[] patch, double holdMs) throws org.json.JSONException {
        JSONObject envelope = base == null ? new JSONObject() : BronzeModuleSettings.copy(base);
        return envelope.put("attackMs", patch[18] * 1000).put("decayMs", patch[19] * 1000)
            .put("sustainDb", Math.max(-60, 20 * Math.log10(Math.max(patch[20], 0.001))))
            .put("releaseMs", patch[21] * 1000).put("holdMs", holdMs);
    }

    private static JSONObject synthSound(double[] patch, double holdMs) throws org.json.JSONException {
        return synthSound(patch, holdMs, 0);
    }

    /** Same keys as BronzeSynth on iOS: oscillatorsOff and glideAuto are left out while unused. */
    private static JSONObject synthSound(double[] patch, double holdMs, int options) throws org.json.JSONException {
        JSONArray values = new JSONArray();
        for (double value : patch) values.put(value);
        JSONObject sound = new JSONObject().put("catPatch", values).put("holdMs", holdMs);
        if ((options & 7) != 0) {
            JSONArray off = new JSONArray();
            for (int i = 0; i < 3; i++) off.put((options & (1 << i)) != 0);
            sound.put("oscillatorsOff", off);
        }
        if ((options & 8) != 0) sound.put("glideAuto", true);
        return sound;
    }

    static int synthOptions(JSONObject sound) {
        if (sound == null) return 0;
        int options = sound.optBoolean("glideAuto", false) ? 8 : 0;
        JSONArray off = sound.optJSONArray("oscillatorsOff");
        for (int i = 0; off != null && i < Math.min(3, off.length()); i++) if (off.optBoolean(i, false)) options |= 1 << i;
        return options;
    }

    boolean oscillatorOn(int index) { return (synthOptions & (1 << index)) == 0; }

    boolean glideAuto() { return (synthOptions & 8) != 0; }

    void toggleOscillator(int index) {
        if (index < 0 || index > 2) return;
        if (applySynth(synth, synthHold, synthOptions ^ (1 << index), "Não foi possível ajustar o synth.")) { storeActiveSynth(); changed(); }
    }

    void toggleGlideAuto() {
        if (applySynth(synth, synthHold, synthOptions ^ 8, "Não foi possível ajustar o synth.")) { storeActiveSynth(); changed(); }
    }

    private JSONObject factorySynthPreset(int index) {
        try {
            if (index < synthCatalog.presets.length) {
                BronzeSynthCatalog.Preset preset = synthCatalog.presets[index];
                return new JSONObject().put("name", preset.name).put("color", preset.color)
                    .put("sound", synthSound(preset.values, preset.holdMs))
                    .put("envelope", synthEnvelope(null, preset.values, preset.holdMs));
            }
            return new JSONObject().put("name", "Empty").put("color", index % 8)
                .put("envelope", new JSONObject().put("attackMs", 0.0).put("releaseMs", 300.0)
                    .put("holdMs", 15000.0).put("decayMs", 25000.0).put("sustainDb", 0.0));
        } catch (org.json.JSONException error) {
            return new JSONObject();
        }
    }

    /** The stored sound of a preset, or null when it keeps none. */
    private double[] presetPatch(JSONObject preset) {
        JSONObject sound = preset == null ? null : preset.optJSONObject("sound");
        double[] values = sound == null ? null : BronzeSynthCatalog.values(sound.optJSONArray("catPatch"));
        return values != null && synthCatalog.valid(values, sound.optDouble("holdMs", 0)) ? values : null;
    }

    String synthPresetName(int index) {
        JSONObject preset = synthPresets[index];
        String name = preset.optString("name", "Empty");
        if (presetPatch(preset) == null && index < synthCatalog.presets.length && name.equals("Empty")) return synthCatalog.presets[index].name;
        return name;
    }

    int synthPresetColor(int index) { return clamp(synthPresets[index].optInt("color", 0), 0, 7); }

    int activeSynth() { return activeSynthPreset == null ? 0 : activeSynthPreset; }

    private boolean applySynth(double[] next, double holdMs, String failure) {
        return applySynth(next, holdMs, synthOptions, failure);
    }

    private boolean applySynth(double[] next, double holdMs, int options, String failure) {
        if (engine != Engine.READY || !synthCatalog.valid(next, holdMs)) return false;
        if (!BronzeEngine.nativeConfigureSynthOptions(floats(next), (float) holdMs, options & 15)) { message(failure); return false; }
        synth = next;
        synthHold = holdMs;
        synthOptions = options & 15;
        try { put(SYNTH, "envelope", synthEnvelope(settings[SYNTH].optJSONObject("envelope"), next, holdMs)); }
        catch (org.json.JSONException error) { Log.e(TAG, "Synth envelope", error); }
        return true;
    }

    void setSynthValue(int index, double value) {
        if (index < 0 || index >= synthCatalog.controls.length) return;
        double[] next = synth.clone();
        next[index] = synthCatalog.controls[index].quantize(value);
        if (next[index] == synth[index]) return;
        if (applySynth(next, synthHold, "Não foi possível ajustar o synth.")) { storeActiveSynth(); changed(); }
    }

    void recallSynthPreset(int index) {
        if (index < 0 || index >= 16) return;
        JSONObject stored = synthPresets[index];
        double[] values = presetPatch(stored);
        double hold;
        int options = 0;
        if (values != null) { hold = stored.optJSONObject("sound").optDouble("holdMs", 0); options = synthOptions(stored.optJSONObject("sound")); }
        else if (index < synthCatalog.presets.length) { values = synthCatalog.presets[index].values.clone(); hold = synthCatalog.presets[index].holdMs; }
        else return;
        if (!applySynth(values, hold, options, "Não foi possível abrir o preset do Bronze Synth.")) return;
        activeSynthPreset = index;
        changed();
    }

    void resetSynthPreset(int index) {
        if (index < 0 || index >= synthCatalog.presets.length) return;
        JSONObject preset = factorySynthPreset(index);
        if (activeSynth() == index && !applySynth(synthCatalog.presets[index].values.clone(), synthCatalog.presets[index].holdMs, 0,
            "Não foi possível ajustar o synth.")) return;
        synthPresets[index] = preset;
        changed();
    }

    /** O editor do preset só muda nome e cor; o som se grava sozinho (storeActiveSynth). */
    void renameSynthPreset(int index, String name, int color) {
        if (index < 0 || index >= 16) return;
        JSONObject preset = BronzeModuleSettings.copy(synthPresets[index]);
        String clean = name == null ? "" : name.replace("\0", "").trim();
        if (clean.length() > 120) clean = clean.substring(0, 120);
        try {
            preset.put("name", clean.isEmpty() ? synthPresetName(index) : clean).put("color", clamp(color, 0, 7));
        } catch (org.json.JSONException error) { return; }
        synthPresets[index] = preset;
        changed();
    }

    /** Cada ajuste do Bronze Synth fica no preset selecionado, sem botão de salvar. */
    private void storeActiveSynth() {
        int index = activeSynth();
        if (index < 0 || index >= 16) return;
        JSONObject preset = BronzeModuleSettings.copy(synthPresets[index]);
        try {
            if (presetPatch(preset) == null && preset.optString("name", "Empty").equals("Empty")) preset.put("name", synthPresetName(index));
            preset.put("sound", synthSound(synth, synthHold, synthOptions)).put("envelope", synthEnvelope(null, synth, synthHold));
        } catch (org.json.JSONException error) { return; }
        synthPresets[index] = preset;
    }

    // MARK: editor pages

    /** The module's performance page with the strip's values written in. */
    private JSONObject performance(int index) {
        JSONObject value = settings[index].optJSONObject("performance");
        try {
            value.put("lowNote", lowNote[index]).put("highNote", highNote[index]).put("octave", octave[index])
                .put("sustain", sustain[index]).put("modulation", modulation[index]).put("noSens", noSens[index])
                .put("polyphony", polyphony[index]).put("dualMono", mono);
            JSONArray curve = new JSONArray();
            for (int point : velocityCurve[index]) curve.put(point);
            value.put("velocityCurve", curve);
        } catch (Exception error) {
            Log.e(TAG, "Performance page could not be updated", error);
        }
        return value;
    }

    private JSONObject[] snapshotPages(int index) {
        performance(index);
        JSONObject[] result = new JSONObject[BronzeModuleSettings.KEYS.length];
        for (int k = 0; k < result.length; k++) result[k] = BronzeModuleSettings.copy(settings[index].optJSONObject(BronzeModuleSettings.KEYS[k]));
        return result;
    }

    private static int snapshotIndex(String key) {
        for (int k = 0; k < BronzeModuleSettings.KEYS.length; k++) if (BronzeModuleSettings.KEYS[k].equals(key)) return k;
        return -1;
    }

    private JSONObject snapshotPage(JSONObject[] pages, String key) {
        for (int k = 0; k < BronzeModuleSettings.KEYS.length; k++) if (BronzeModuleSettings.KEYS[k].equals(key)) return pages[k];
        return null;
    }

    /** Effect pages that may prepare buffers (reverb IR, delay line): sent off the main thread. */
    private boolean sendEffects(int index, JSONObject[] pages) {
        boolean ok = BronzeModuleSettings.sendEqualizer(index, snapshotPage(pages, "equalizer"))
            & BronzeModuleSettings.sendReverb(index, snapshotPage(pages, "reverb"))
            & BronzeModuleSettings.sendDelay(index, snapshotPage(pages, "delay"))
            & BronzeModuleSettings.sendSoundEffects(index, snapshotPage(pages, "soundEffects"));
        if (!ok) Log.w(TAG, "Effect settings refused: module " + (index + 1));
        return ok;
    }

    /** Pages that follow the loaded sound: envelope, glide, filter, pulse and arpeggiator. */
    private void sendVoice(int index) {
        if (engine != Engine.READY) return;
        JSONObject performance = performance(index), envelope = settings[index].optJSONObject("envelope");
        BronzeModuleSettings.sendGlide(index, performance, envelope, tempo);
        BronzeModuleSettings.sendTone(index, settings[index].optJSONObject("tone"));
        BronzeModuleSettings.sendPulse(index, settings[index].optJSONObject("pulse"), tempo, numerator, denominator);
        if (index != ORGAN) BronzeModuleSettings.sendArpeggiator(index, settings[index].optJSONObject("arpeggiator"), tempo, numerator, denominator);
        if (index == ORGAN) BronzeModuleSettings.sendModulation(index, performance);
        if (hasSound(index)) BronzeModuleSettings.sendEnvelope(index, envelope, index == ORGAN ? 0 : BronzeModuleSettings.glideTime(performance, tempo));
    }

    /** A copy of a page to edit; pass it back to setPage. */
    JSONObject page(int index, String key) {
        if (key.equals("performance")) performance(index);
        return BronzeModuleSettings.copy(settings[index].optJSONObject(key));
    }

    JSONObject factoryPage(int index, String key) {
        return BronzeModuleSettings.copy(factory[index].optJSONObject(key));
    }

    /** Validates, sends and keeps one editor page (BronzeNativeAppModel.setX). */
    void setPage(int index, String key, JSONObject value) {
        if (engine != Engine.READY || value == null) return;
        try {
            if (key.equals("performance")) {
                JSONObject previous = performance(index);
                if (value.optBoolean("outputUsesDefault", false)) value.put("outputStart", busStart[4]).put("outputCount", busCount[4]);
                if (index < 6) {
                    if (value.optInt("mode") != previous.optInt("mode")) value.put("portamento", value.optInt("mode") == 1);
                    else if (value.optBoolean("portamento") != previous.optBoolean("portamento")) value.put("mode", value.optBoolean("portamento") ? 1 : 0);
                }
            }
        } catch (Exception error) { return; }
        if (!BronzeModuleSettings.valid(key, value, index)) return;
        JSONObject current = settings[index].optJSONObject(key);
        if (current != null && current.toString().equals(value.toString())) return;
        switch (key) {
            case "reverb": case "delay": case "soundEffects":
                String id = index + ":" + key;
                if (!committedSends.containsKey(id)) committedSends.put(id, current);
                put(index, key, value);
                pendingSends.put(id, value);
                if (!sending) sendNext();
                changed();
                return;
            default:
                break;
        }
        boolean ok;
        switch (key) {
            case "envelope":
                ok = BronzeModuleSettings.sendEnvelope(index, value, index == ORGAN ? 0 : BronzeModuleSettings.glideTime(performance(index), tempo));
                break;
            case "equalizer": ok = BronzeModuleSettings.sendEqualizer(index, value); break;
            case "pulse": ok = BronzeModuleSettings.sendPulse(index, value, tempo, numerator, denominator); break;
            case "arpeggiator": ok = index != ORGAN && BronzeModuleSettings.sendArpeggiator(index, value, tempo, numerator, denominator); break;
            case "tone": ok = BronzeModuleSettings.sendTone(index, value); break;
            default:
                ok = BronzeModuleSettings.sendPerformance(index, value)
                    && BronzeModuleSettings.sendGlide(index, value, settings[index].optJSONObject("envelope"), tempo);
                if (ok && index == ORGAN) BronzeModuleSettings.sendModulation(index, value);
        }
        if (!ok) { message(failure(key)); return; }
        if (index == SYNTH && key.equals("envelope")) {
            // BronzeSynth.apply(envelope): the module envelope is the patch's amplifier envelope.
            synth[18] = value.optDouble("attackMs", synth[18] * 1000) / 1000;
            synth[19] = value.optDouble("decayMs", synth[19] * 1000) / 1000;
            double sustain = value.optDouble("sustainDb", 0);
            synth[20] = sustain <= -60 ? 0 : Math.pow(10, sustain / 20);
            synth[21] = value.optDouble("releaseMs", synth[21] * 1000) / 1000;
            synthHold = value.optDouble("holdMs", synthHold);
            storeActiveSynth();
        }
        put(index, key, value);
        if (key.equals("performance")) { readPerformance(index, value); mono = value.optBoolean("dualMono", mono); }
        changed();
    }

    private void put(int index, String key, JSONObject value) {
        try { settings[index].put(key, value); } catch (Exception error) { Log.e(TAG, "Page could not be kept", error); }
    }

    private static String failure(String key) {
        switch (key) {
            case "envelope": return "Não foi possível ajustar o envelope.";
            case "equalizer": return "Não foi possível ajustar o equalizador.";
            case "pulse": return "Não foi possível ajustar o Pulse.";
            case "arpeggiator": return "Não foi possível ajustar o Arpeggiator.";
            case "tone": return "Não foi possível ajustar o filtro/Gain.";
            case "reverb": return "Não foi possível preparar o reverb. O ajuste anterior foi mantido.";
            case "delay": return "Não foi possível preparar o Delay. O ajuste anterior foi mantido.";
            case "soundEffects": return "Não foi possível ajustar o efeito. O ajuste anterior foi mantido.";
            default: return "Não foi possível ajustar a configuração do módulo.";
        }
    }

    /** Only the newest value of each page waits behind a slow preparation (iOS sendNextReverb). */
    private void sendNext() {
        java.util.Iterator<Map.Entry<String, JSONObject>> next = pendingSends.entrySet().iterator();
        if (!next.hasNext()) { sending = false; return; }
        Map.Entry<String, JSONObject> entry = next.next();
        next.remove();
        sending = true;
        String id = entry.getKey();
        JSONObject value = entry.getValue();
        int index = Integer.parseInt(id.substring(0, id.indexOf(':')));
        String key = id.substring(id.indexOf(':') + 1);
        audio.execute(() -> {
            boolean ok = key.equals("reverb") ? BronzeModuleSettings.sendReverb(index, value)
                : key.equals("delay") ? BronzeModuleSettings.sendDelay(index, value)
                : BronzeModuleSettings.sendSoundEffects(index, value);
            main.post(() -> {
                if (ok) committedSends.remove(id);
                else if (!pendingSends.containsKey(id)) {
                    JSONObject previous = committedSends.remove(id);
                    if (previous != null) put(index, key, previous);
                    message(failure(key));
                    changed();
                }
                sendNext();
            });
        });
    }

    /** Synced pages follow the tempo and the time signature (refreshPulseClock). */
    private void refreshClock() {
        if (engine != Engine.READY) return;
        for (int index : MODULE_IDS) {
            JSONObject performance = settings[index].optJSONObject("performance");
            if (index < NORMAL_MODULES && performance.optBoolean("glideSync")) {
                BronzeModuleSettings.sendGlide(index, performance(index), settings[index].optJSONObject("envelope"), tempo);
            }
            JSONObject arp = settings[index].optJSONObject("arpeggiator");
            if (index != ORGAN && arp.optBoolean("enabled")) BronzeModuleSettings.sendArpeggiator(index, arp, tempo, numerator, denominator);
            JSONObject pulse = settings[index].optJSONObject("pulse");
            if (pulse.optBoolean("enabled")) BronzeModuleSettings.sendPulse(index, pulse, tempo, numerator, denominator);
        }
    }

    /** Loads a SoundFont into one of the four instrument modules. */
    /** The module's factory pages, to start catalog defaults from. */
    JSONObject factorySettings(int index) { return BronzeModuleSettings.copy(factory[index]); }

    void loadSound(int index, String key, String name, File file, Runnable done) {
        loadSound(index, key, name, file, null, done);
    }

    /**
     * Loads a SoundFont into a module; when defaults is given (BronzeLibrary.moduleDefaults) the
     * editor pages take it, keeping the strip's routing, playable range and octave.
     */
    void loadSound(int index, String key, String name, File file, JSONObject defaults, Runnable done) {
        if (engine != Engine.READY || loadingModule >= 0) { message("Aguarde o motor ficar pronto para selecionar o timbre."); done.run(); return; }
        loadingModule = index;
        JSONObject[] pages = null;
        if (defaults != null) {
            try {
                JSONObject current = performance(index), next = defaults.getJSONObject("performance");
                for (String field : new String[]{"input", "outputStart", "outputCount", "outputUsesDefault", "dualMono",
                    "sustain", "modulation", "lowNote", "highNote", "octave"}) {
                    if (current.has(field)) next.put(field, current.get(field)); else next.remove(field);
                }
                pages = new JSONObject[BronzeModuleSettings.KEYS.length];
                for (int k = 0; k < pages.length; k++) {
                    String page = BronzeModuleSettings.KEYS[k];
                    JSONObject value = defaults.getJSONObject(page);
                    if (!BronzeModuleSettings.valid(page, value, index)) throw new IllegalStateException(page);
                    pages[k] = value;
                }
            } catch (Exception error) {
                Log.w(TAG, "Catalog defaults ignored: module " + (index + 1), error);
                pages = null;
            }
        }
        final JSONObject[] applied = pages;
        changed();
        audio.execute(() -> {
            boolean ok = BronzeEngine.nativeLoadSoundFont(index, file.getAbsolutePath());
            if (ok && applied != null) sendEffects(index, applied);
            main.post(() -> {
                loadingModule = -1;
                if (ok && applied != null) {
                    for (int k = 0; k < applied.length; k++) put(index, BronzeModuleSettings.KEYS[k], applied[k]);
                    readPerformance(index, applied[snapshotIndex("performance")]);
                    mono = applied[snapshotIndex("performance")].optBoolean("dualMono", mono);
                }
                if (ok) {
                    soundKey[index] = key; soundName[index] = name;
                    if (!enabled[index]) enabled[index] = true;
                    configure(index); sendVoice(index); applyActivation();
                } else message("Não foi possível preparar o timbre. Tente novamente.");
                changed(); done.run();
            });
        });
    }

    /**
     * Catalog SoundFonts live where CatalogSoundFiles downloads them, named by the sound's asset key;
     * user SF2 files are kept by BronzeLibrary under a "user-" key.
     */
    File soundFile(String key) {
        if (key != null && key.startsWith(BronzeLibrary.USER_PREFIX)) return BronzeLibrary.userFile(context, key);
        return key != null && key.matches("[a-f0-9]{64}")
            ? new File(new File(context.getFilesDir(), "soundfonts"), "asset-" + key + ".sf2") : null;
    }

    /** clearSoundFont on iOS: the module turns off and its SoundFont is unloaded. */
    void clearSound(int index) {
        if (index < 0 || index >= NORMAL_MODULES || loadingModule >= 0) return;
        if (solo != null && solo == index) solo = null;
        enabled[index] = false;
        soundKey[index] = null;
        soundName[index] = null;
        if (engine == Engine.READY) audio.execute(() -> BronzeEngine.nativeUnloadSoundFont(index));
        applyActivation();
    }

    /** Modules playing a removed SoundFont lose it (forgetRemovedSoundFonts). */
    void forgetSounds(java.util.Set<String> keys) {
        for (int i = 0; i < NORMAL_MODULES; i++) if (soundKey[i] != null && keys.contains(soundKey[i])) clearSound(i);
    }

    // MARK: global controls

    void setBusLevel(int bus, double value) {
        busLevels[bus] = Math.max(0, Math.min(1, value));
        applyMixer(); changed();
    }

    static double busDb(double level) { return -90 + level * 90; }

    private void applyMixer() {
        if (engine != Engine.READY) return;
        BronzeEngine.nativeSetTrackOutput(busStart[0], busCount[0], (float) busDb(busLevels[0]), busEnabled[0]);
        BronzeEngine.nativeSetPadOutput((float) busDb(busLevels[1]), busEnabled[1], busStart[1], busCount[1],
            (float) filterHz(padLow), (float) filterHz(padHigh));
        BronzeEngine.nativeSetEffectOutput((float) busDb(busLevels[2]), busEnabled[2], busStart[2], busCount[2]);
        BronzeEngine.nativeSetOutputGain((float) busDb(busLevels[4]), busEnabled[4], busStart[4], busCount[4]);
        BronzeEngine.nativeSetGlobalTranspose(globalOctave * 12 + globalTranspose);
        BronzeEngine.nativeSetMetronomeOutput(busStart[3], busCount[3]);
        BronzeEngine.nativeSetCompatibilityMode(compatibility != 0);
        BronzeEngine.nativeSetSeamlessPresetSwitching(seamless);
        applyMetronome(false);
    }

    // MARK: playlist (BronzeNativeAppModel selectLoop / toggleLoopPlayback, phone: normal playlists only)

    static final int TRACK_ID = 100;
    final BronzePlaylists playlists = new BronzePlaylists();
    /** The loaded track: name, file key, its playlist and its id in that playlist. */
    String trackName, trackKey, trackPlaylist, trackId;
    boolean loadingTrack, trackPlaying;
    double trackPosition, trackDuration;
    private boolean trackStatusPending;

    void selectPlaylist(String id, boolean preserveScope) {
        if (loadingTrack || importingMedia || playlists.playlist(id) == null) return;
        playlists.selectedPlaylist = id;
        playlists.selectedTrack = null;
        if (!preserveScope) {
            playlists.hasSidebar = true;
            playlists.scope = BronzePlaylists.LIBRARY.equals(id) ? "all" : id;
        }
        changed();
    }

    void selectUserTrack(String id, boolean autoplay) {
        BronzePlaylists.Playlist list = playlists.selected();
        if (list == null || loadingTrack || engine != Engine.READY) return;
        BronzePlaylists.Track track = null;
        for (BronzePlaylists.Track entry : list.tracks) if (entry.id.equals(id)) track = entry;
        if (track == null) return;
        playlists.selectedTrack = id;
        if (track.key.equals(trackKey) && list.id.equals(trackPlaylist)) {
            trackId = id;
            changed();
            if (autoplay && !trackPlaying) toggleTrackPlayback();
            return;
        }
        File file = mediaFile(track.key);
        if (file == null || !file.isFile()) { message("O arquivo de " + track.name + " não foi encontrado no app."); changed(); return; }
        loadingTrack = true;
        changed();
        final boolean hadTrack = trackKey != null;
        final BronzePlaylists.Track chosen = track;
        final String playlistId = list.id;
        audio.execute(() -> {
            double duration = BronzeEngine.nativeLoadTrack(TRACK_ID, file.getAbsolutePath());
            if (duration > 0 && hadTrack) BronzeEngine.nativeControlTrack(TRACK_ID, "pause", 0, true, 1, false);
            main.post(() -> {
                loadingTrack = false;
                if (duration <= 0) { message("Não foi possível carregar " + chosen.name + "."); changed(); return; }
                trackName = chosen.name; trackKey = chosen.key; trackPlaylist = playlistId; trackId = chosen.id;
                trackDuration = duration; trackPosition = 0; trackPlaying = false;
                changed();
                if (autoplay) toggleTrackPlayback();
            });
        });
    }

    private boolean trackRepeats() {
        if ("all".equals(playlists.scope)) return playlists.sidebarRepeat;
        BronzePlaylists.Playlist list = playlists.playlist(trackPlaylist);
        return list != null && list.repeatEnabled;
    }

    void toggleTrackPlayback() {
        if (trackKey == null || loadingTrack || engine != Engine.READY) return;
        if (trackPlaying) {
            if (!BronzeEngine.nativeControlTrack(TRACK_ID, "pause", 0, true, 1, false)) return;
            trackPlaying = false;
            trackPosition = 0;
            changed();
            return;
        }
        if (!BronzeEngine.nativeControlTrack(TRACK_ID, "loop", 0, trackRepeats(), 1, false)
                || !BronzeEngine.nativeControlTrack(TRACK_ID, "rate", 0, true, 1, false)
                || !BronzeEngine.nativeControlTrack(TRACK_ID, "seek", trackPosition, true, 1, false)) {
            message("Não foi possível preparar a música.");
            return;
        }
        trackPlaying = true;
        if (!BronzeEngine.nativeControlTrack(TRACK_ID, "play", 0, true, 1, false)) {
            trackPlaying = false;
            message("Não foi possível iniciar a música.");
        }
        changed();
    }

    void seekTrack(double seconds) {
        if (trackKey == null || loadingTrack || trackPlaying || !Double.isFinite(seconds) || engine != Engine.READY) return;
        double position = Math.max(0, Math.min(trackDuration, seconds));
        if (BronzeEngine.nativeControlTrack(TRACK_ID, "seek", position, true, 1, false)) { trackPosition = position; if (listener != null) listener.deckChanged(); }
    }

    /** Reads the playing position off the main thread; the end advances when Auto is on. */
    private void refreshTrackPosition() {
        if (!trackPlaying || loadingTrack || trackStatusPending) return;
        trackStatusPending = true;
        final String key = trackKey;
        audio.execute(() -> {
            double[] status = BronzeEngine.nativeTrackStatus();
            main.post(() -> {
                trackStatusPending = false;
                if (status == null || status.length < 4 || !trackPlaying || key == null || !key.equals(trackKey)) return;
                if ((int) status[0] != TRACK_ID) return;
                trackPosition = status[3];
                if (status[2] != 0) {
                    trackPlaying = false;
                    changed();
                    advanceTrack();
                }
            });
        });
    }

    private void advanceTrack() {
        if ("all".equals(playlists.scope)) {
            if (!playlists.sidebarAuto) return;
            List<Object[]> tracks = playlists.sidebarTracks();
            for (int i = 0; i + 1 < tracks.size(); i++) {
                if (((BronzePlaylists.Track) tracks.get(i)[1]).id.equals(trackId)) {
                    selectPlaylist(((BronzePlaylists.Playlist) tracks.get(i + 1)[0]).id, true);
                    selectUserTrack(((BronzePlaylists.Track) tracks.get(i + 1)[1]).id, true);
                    return;
                }
            }
            return;
        }
        BronzePlaylists.Playlist list = playlists.playlist(trackPlaylist);
        if (list == null || !list.autoAdvance) return;
        for (int i = 0; i + 1 < list.tracks.size(); i++) {
            if (list.tracks.get(i).id.equals(trackId)) {
                playlists.selectedPlaylist = list.id;
                selectUserTrack(list.tracks.get(i + 1).id, true);
                return;
            }
        }
    }

    private void stopSelectedTrack() {
        if (trackKey != null && engine == Engine.READY) BronzeEngine.nativeControlTrack(TRACK_ID, "pause", 0, false, 1, false);
        trackPlaying = false; trackName = null; trackKey = null; trackPlaylist = null; trackId = null;
        trackPosition = 0; trackDuration = 0;
    }

    /** Repeat and Auto of the sidebar scope: the playlist's own, or the sidebar's for All. */
    void setPlaylistOptions(boolean repeat, boolean auto) {
        BronzePlaylists.Playlist list = playlists.scopePlaylist();
        if (list != null) { list.repeatEnabled = repeat; list.autoAdvance = auto; }
        else { playlists.hasSidebar = true; playlists.sidebarRepeat = repeat; playlists.sidebarAuto = auto; }
        if (trackKey != null && engine == Engine.READY) BronzeEngine.nativeControlTrack(TRACK_ID, "loop", 0, trackRepeats(), 1, false);
        changed();
    }

    void sidebarChanged() { playlists.hasSidebar = true; changed(); }

    /** Saves a new or edited playlist with the chosen library tracks (BronzeNativeAppModel.savePlaylist). */
    void savePlaylist(String id, String name, Set<String> trackIds) {
        if (importingMedia || loadingTrack || BronzePlaylists.LIBRARY.equals(id)) return;
        List<BronzePlaylists.Track> library = playlists.allLibrary();
        BronzePlaylists.Playlist old = id == null ? null : playlists.playlist(id);
        if (old == null && playlists.playlists.size() >= 256) return;
        BronzePlaylists.Playlist next = old != null ? old : new BronzePlaylists.Playlist();
        String trimmed = name == null ? "" : name.trim();
        next.name = BronzePlaylists.name(trimmed.length() > 40 ? trimmed.substring(0, 40) : trimmed, "Playlist");
        next.isLoop = false;
        Set<String> selectedKeys = new HashSet<>();
        List<BronzePlaylists.Track> chosen = new ArrayList<>();
        for (BronzePlaylists.Track track : library) if (trackIds.contains(track.id)) { chosen.add(track); selectedKeys.add(track.key); }
        List<BronzePlaylists.Track> kept = new ArrayList<>();
        Set<String> retained = new HashSet<>();
        for (BronzePlaylists.Track track : next.tracks) if (selectedKeys.contains(track.key)) { kept.add(track); retained.add(track.key); }
        for (BronzePlaylists.Track track : chosen) if (!retained.contains(track.key)) kept.add(new BronzePlaylists.Track(track.name, track.key));
        if (kept.size() > 2000) { message("Limite de 2000 músicas por playlist."); return; }
        // Files leaving the playlist stay in All.
        playlists.library.clear();
        playlists.library.addAll(library);
        next.tracks = kept;
        if (old == null) playlists.playlists.add(next);
        if (next.id.equals(trackPlaylist)) {
            boolean present = false;
            for (BronzePlaylists.Track track : next.tracks) if (track.id.equals(trackId)) present = true;
            if (!present) stopSelectedTrack();
        }
        selectPlaylist(next.id, false);
    }

    void deletePlaylist(String id) {
        if (importingMedia || loadingTrack) return;
        if (id.equals(trackPlaylist)) stopSelectedTrack();
        List<BronzePlaylists.Track> library = playlists.allLibrary();
        playlists.library.clear();
        playlists.library.addAll(library);
        playlists.playlists.removeIf(list -> list.id.equals(id));
        if (id.equals(playlists.scope)) playlists.scope = "all";
        if (id.equals(playlists.selectedPlaylist)) { playlists.selectedPlaylist = BronzePlaylists.LIBRARY; playlists.selectedTrack = null; }
        changed();
    }

    /** Removes a file from the library and every playlist; the stored audio stays for backups. */
    void removeLibraryTrack(String id) {
        if (importingMedia || loadingTrack) return;
        BronzePlaylists.Track found = null;
        for (BronzePlaylists.Track track : playlists.allLibrary()) if (track.id.equals(id)) found = track;
        if (found == null) return;
        String key = found.key;
        List<BronzePlaylists.Track> library = playlists.allLibrary();
        library.removeIf(track -> track.key.equals(key));
        playlists.library.clear();
        playlists.library.addAll(library);
        if (key.equals(trackKey)) stopSelectedTrack();
        for (BronzePlaylists.Playlist list : playlists.playlists) list.tracks.removeIf(track -> track.key.equals(key));
        clearMissingSelection();
        changed();
    }

    void removeTrack(String id, String playlistId) {
        BronzePlaylists.Playlist list = playlists.playlist(playlistId);
        if (list == null || BronzePlaylists.LIBRARY.equals(playlistId) || importingMedia || loadingTrack) return;
        if (id.equals(trackId)) stopSelectedTrack();
        List<BronzePlaylists.Track> library = playlists.allLibrary();
        playlists.library.clear();
        playlists.library.addAll(library);
        list.tracks.removeIf(track -> track.id.equals(id));
        clearMissingSelection();
        changed();
    }

    private void clearMissingSelection() {
        BronzePlaylists.Playlist list = playlists.selected();
        if (playlists.selectedTrack == null || list == null) return;
        for (BronzePlaylists.Track track : list.tracks) if (track.id.equals(playlists.selectedTrack)) return;
        playlists.selectedTrack = null;
    }

    /** Copies chosen audio files into UserMedia and adds them to All and to the playlist. */
    void importTracks(List<android.net.Uri> sources, List<String> names, String playlistId) {
        if (importingMedia || applyingPreset || playlists.playlist(playlistId) == null || sources.isEmpty() || sources.size() > 2000) return;
        if (playlists.allLibrary().size() + sources.size() > 10000) { message("Limite de 10000 músicas na biblioteca."); return; }
        importingMedia = true;
        changed();
        audio.execute(() -> {
            List<BronzePlaylists.Track> imported = new ArrayList<>();
            int failures = 0;
            for (int i = 0; i < sources.size(); i++) {
                String key = copyMedia(sources.get(i), names.get(i));
                if (key == null) { failures++; continue; }
                String file = key.substring(key.indexOf('/') + 1);
                int dot = file.lastIndexOf('.');
                imported.add(new BronzePlaylists.Track(BronzePlaylists.name(dot > 0 ? file.substring(0, dot) : file, "Audio"), key));
            }
            final int rejected = failures;
            main.post(() -> {
                List<BronzePlaylists.Track> library = playlists.allLibrary();
                library.addAll(imported);
                playlists.library.clear();
                playlists.library.addAll(library);
                BronzePlaylists.Playlist list = playlists.playlist(playlistId);
                if (list != null && !BronzePlaylists.LIBRARY.equals(playlistId)) {
                    int available = Math.max(0, 2000 - list.tracks.size());
                    list.tracks.addAll(imported.subList(0, Math.min(available, imported.size())));
                    if (imported.size() > available) message("Limite de 2000 músicas por playlist.");
                }
                importingMedia = false;
                if (rejected > 0) message(rejected + " arquivo(s) não foram importados. Use MP3, WAV, M4A, AIFF, FLAC, AAC ou OGG.");
                changed();
            });
        });
    }

    /** UserMedia/<uuid>/<name>; null when the name is not audio or the copy fails. Runs off the main thread. */
    private String copyMedia(android.net.Uri source, String displayName) {
        String name = displayName == null ? "" : displayName.replace('/', '_').replace('\\', '_').replace(':', '_').trim();
        int dot = name.lastIndexOf('.');
        String extension = dot < 0 ? "" : name.substring(dot + 1).toLowerCase(java.util.Locale.ROOT);
        if (dot <= 0 || !java.util.Arrays.asList(MEDIA_EXTENSIONS).contains(extension)) return null;
        String key = UUID.randomUUID().toString().toUpperCase(java.util.Locale.ROOT) + "/" + name;
        File file = mediaFile(key);
        if (file == null || file.getParentFile() == null || !file.getParentFile().mkdirs()) return null;
        long total = 0;
        try (InputStream input = context.getContentResolver().openInputStream(source);
             FileOutputStream output = new FileOutputStream(file)) {
            if (input == null) throw new IOException("No stream");
            byte[] buffer = new byte[256 * 1024];
            int count;
            while ((count = input.read(buffer)) >= 0) { output.write(buffer, 0, count); total += count; }
            output.getFD().sync();
        } catch (IOException | SecurityException error) {
            Log.e(TAG, "Media import failed", error);
            total = 0;
        }
        if (total > 0) return key;
        file.delete();
        file.getParentFile().delete();
        return null;
    }

    // MARK: pads and effects (BronzeNativeAppModel togglePad / triggerEffect)

    static double filterHz(double normalized) { return 20 * Math.pow(1000, normalized); }

    static String filterText(double normalized) {
        double hz = filterHz(normalized);
        return hz >= 1000 ? String.format(java.util.Locale.US, "%.1f kHz", hz / 1000) : String.format(java.util.Locale.US, "%.0f Hz", hz);
    }

    void togglePad(int index) {
        if (index < 0 || index >= 12 || engine != Engine.READY) return;
        boolean stopping = activePad != null && activePad == index && activePadBank == padBank;
        if (activePad != null && !BronzeEngine.nativeSetPadNote(activePadBank, 60 + activePad, false, 127)) {
            message("Não foi possível liberar o pad anterior.");
            return;
        }
        activePad = null;
        if (!stopping) {
            if (!BronzeEngine.nativeSetPadNote(padBank, 60 + index, true, 127)) message("Não foi possível iniciar o pad.");
            else { activePadBank = padBank; activePad = index; }
        }
        if (listener != null) listener.deckChanged();
    }

    boolean isPadActive(int index) { return activePad != null && activePad == index && activePadBank == padBank; }

    void selectPadBank(int value) {
        if (value < 0 || value > 1) return;
        padBank = value;
        changed();
    }

    void setPadFilter(boolean low, double normalized) {
        if (!Double.isFinite(normalized)) return;
        double value = Math.max(0, Math.min(1, normalized));
        double nextLow = low ? value : padLow, nextHigh = low ? padHigh : value;
        if (engine == Engine.READY && !BronzeEngine.nativeSetPadOutput((float) busDb(busLevels[1]), busEnabled[1], busStart[1], busCount[1],
                (float) filterHz(nextLow), (float) filterHz(nextHigh))) {
            message("Não foi possível ajustar o filtro dos pads.");
            return;
        }
        padLow = nextLow; padHigh = nextHigh;
        changed();
    }

    /** FX mode: 0 one-shot (the bundled bank), 1 toggle, 2 gate held while pressed. */
    int fxMode(int bankIndex, int index) {
        if (bankIndex == 0) return 0;
        String trigger = fxTrigger[bankIndex][index];
        return trigger == null || trigger.equals("toggle") ? 1 : "continue-press".equals(fxRelease[bankIndex][index]) ? 2 : 0;
    }

    boolean isFXReady(int index) { return fxBank == 0 ? bundledEffectsReady : readyFX.contains(fxBank * 12 + index); }

    void selectFXBank(int value) {
        if (value < 0 || value >= FX_SHOWN || loadingFXBank || importingMedia) return;
        endEffectTouches();
        java.util.Arrays.fill(effectLevels, 0);
        fxBank = value;
        loadSelectedFXBank();
        changed();
    }

    private void loadBundledEffects() {
        audio.execute(() -> {
            int loaded = 0;
            for (int index = 0; index < 12; index++) {
                File file = BronzeAssets.copy(context, "fx-1", "hook-fx-1", BronzeAssets.FX_FILES[index]);
                if (file != null && BronzeEngine.nativeLoadEffect(0, index, file.getAbsolutePath())) loaded++;
            }
            final boolean ready = loaded == 12;
            main.post(() -> { bundledEffectsReady = ready; if (listener != null) listener.deckChanged(); });
        });
    }

    /** The banks shown and every effect learned on a MIDI note are decoded once into the engine. */
    private void loadSelectedFXBank() {
        if (loadingFXBank || engine != Engine.READY) return;
        Set<Integer> mapped = new HashSet<>();
        JSONArray notes = midiNotes();
        for (int i = 0; notes != null && i < notes.length(); i++) {
            JSONObject note = notes.optJSONObject(i);
            if (note != null && note.optInt("kind") == 2) mapped.add(note.optInt("bank") * 12 + note.optInt("item"));
        }
        List<int[]> requested = new ArrayList<>();
        List<File> files = new ArrayList<>();
        for (int b = 1; b < FX_SHOWN; b++) for (int i = 0; i < 12; i++) {
            int sample = b * 12 + i;
            if (fxKeys[b][i] == null || readyFX.contains(sample) || (b != fxBank && !mapped.contains(sample))) continue;
            requested.add(new int[]{b, i});
            files.add(mediaFile(fxKeys[b][i]));
        }
        if (requested.isEmpty()) return;
        loadingFXBank = true;
        audio.execute(() -> {
            Set<Integer> loaded = new HashSet<>();
            int missing = 0;
            for (int k = 0; k < requested.size(); k++) {
                int[] item = requested.get(k);
                File file = files.get(k);
                if (file != null && file.isFile() && BronzeEngine.nativeLoadEffect(item[0], item[1], file.getAbsolutePath())) loaded.add(item[0] * 12 + item[1]);
                else missing++;
            }
            final int failed = missing;
            main.post(() -> {
                readyFX.addAll(loaded);
                loadingFXBank = false;
                if (failed > 0) message(failed + " efeito(s) não puderam ser carregados.");
                if (listener != null) listener.deckChanged();
            });
        });
    }

    /** "Nota 36 · CH 10" for a learned pad (kind 1) or FX (kind 2), else "Ainda não mapeado". */
    String noteMappingText(int kind, int bankIndex, int item) {
        JSONArray notes = midiNotes();
        for (int i = 0; notes != null && i < notes.length(); i++) {
            JSONObject note = notes.optJSONObject(i);
            if (note != null && note.optInt("kind") == kind && note.optInt("bank") == bankIndex && note.optInt("item") == item) {
                return "Nota " + note.optInt("note") + " · CH 10";
            }
        }
        return "Ainda não mapeado";
    }

    private JSONArray midiNotes() {
        JSONObject workspace = session.optJSONObject("workspace");
        JSONObject midi = workspace == null ? null : workspace.optJSONObject("midi");
        return midi == null ? null : midi.optJSONArray("notes");
    }

    void setEffectGain(int bankIndex, int index, double gain) {
        if (bankIndex < 0 || bankIndex >= FX_SHOWN || index < 0 || index >= 12 || !Double.isFinite(gain) || importingMedia) return;
        double value = Math.max(-36, Math.min(0, gain));
        if (engine == Engine.READY) BronzeEngine.nativeSetEffectGain(bankIndex, index, (float) value);
        fxGain[bankIndex][index] = value;
        changed();
    }

    void editFX(int bankIndex, int index, String name, int color, String trigger, String release) {
        if (bankIndex < 0 || bankIndex >= FX_SHOWN || index < 0 || index >= 12 || importingMedia) return;
        String trimmed = name == null ? "" : name.trim();
        if (bankIndex != 0) fxNames[bankIndex][index] = trimmed.isEmpty() ? "FX " + (index + 1) : trimmed.substring(0, Math.min(40, trimmed.length()));
        fxColor[bankIndex][index] = Math.max(0, Math.min(7, color));
        if (bankIndex != 0) {
            if ("toggle".equals(trigger) || "gate".equals(trigger)) fxTrigger[bankIndex][index] = trigger;
            if ("infinite".equals(release) || "continue-press".equals(release)) fxRelease[bankIndex][index] = release;
        }
        changed();
    }

    void renameFXBank(int bankIndex, String name) {
        if (bankIndex < 1 || bankIndex >= FX_SHOWN) return;
        String trimmed = name == null ? "" : name.trim();
        fxBankNames[bankIndex] = trimmed.isEmpty() ? "FX " + (bankIndex + 1) : trimmed.substring(0, Math.min(40, trimmed.length()));
        changed();
    }

    /** Copies a chosen audio file into UserMedia/<uuid>/<name> and decodes it; the previous effect stays on failure. */
    void importFX(android.net.Uri source, String displayName, int bankIndex, int index) {
        if (bankIndex < 1 || bankIndex >= FX_SHOWN || index < 0 || index >= 12 || importingMedia || loadingFXBank || applyingPreset || engine != Engine.READY) return;
        String name = displayName == null ? "" : displayName.replace('/', '_').replace('\\', '_').replace(':', '_').trim();
        int dot = name.lastIndexOf('.');
        String extension = dot < 0 ? "" : name.substring(dot + 1).toLowerCase(java.util.Locale.ROOT);
        if (!java.util.Arrays.asList(MEDIA_EXTENSIONS).contains(extension) || dot == 0) {
            message("Escolha um arquivo de áudio (mp3, wav, m4a, aiff, flac, aac, ogg ou opus).");
            return;
        }
        importingMedia = true;
        changed();
        String key = UUID.randomUUID().toString().toUpperCase(java.util.Locale.ROOT) + "/" + name;
        audio.execute(() -> {
            File file = mediaFile(key);
            boolean ok = false;
            if (file != null && file.getParentFile() != null && file.getParentFile().mkdirs()) {
                try (InputStream input = context.getContentResolver().openInputStream(source);
                     FileOutputStream output = new FileOutputStream(file)) {
                    if (input != null) {
                        byte[] buffer = new byte[256 * 1024];
                        int count;
                        long total = 0;
                        while ((count = input.read(buffer)) >= 0) { output.write(buffer, 0, count); total += count; }
                        output.getFD().sync();
                        ok = total > 0;
                    }
                } catch (IOException | SecurityException error) {
                    Log.e(TAG, "Effect import failed", error);
                }
                ok = ok && BronzeEngine.nativeLoadEffect(bankIndex, index, file.getAbsolutePath());
                if (!ok) { file.delete(); file.getParentFile().delete(); }
            }
            final boolean imported = ok;
            main.post(() -> {
                importingMedia = false;
                if (imported) {
                    fxKeys[bankIndex][index] = key;
                    String title = name.substring(0, name.lastIndexOf('.')).trim();
                    fxNames[bankIndex][index] = title.isEmpty() ? "FX " + (index + 1) : title.substring(0, Math.min(40, title.length()));
                    readyFX.add(bankIndex * 12 + index);
                } else message("Não foi possível importar o efeito. O anterior foi mantido.");
                changed();
            });
        });
    }

    /** UserMedia/<uuid>/<file>, the iOS BronzeUserMediaStore key; anything else resolves to null. */
    File mediaFile(String key) {
        if (key == null) return null;
        String[] parts = key.split("/", -1);
        if (parts.length != 2 || parts[1].isEmpty() || key.contains("\\") || key.contains(":") || key.contains("\0")) return null;
        try { UUID.fromString(parts[0]); } catch (IllegalArgumentException error) { return null; }
        int dot = parts[1].lastIndexOf('.');
        if (dot < 0 || !java.util.Arrays.asList(MEDIA_EXTENSIONS).contains(parts[1].substring(dot + 1).toLowerCase(java.util.Locale.ROOT))) return null;
        File root = new File(sessionFile.getParentFile(), "UserMedia");
        File file = new File(new File(root, parts[0]), parts[1]);
        try {
            if (!file.getCanonicalPath().startsWith(root.getCanonicalPath() + File.separator)) return null;
        } catch (IOException error) { return null; }
        return file;
    }

    void triggerEffect(int index, boolean pressed) {
        if (index < 0 || index >= 12 || !isFXReady(index) || loadingFXBank || engine != Engine.READY) return;
        if (pressed) {
            if (pressedEffects.contains(index)) return;
            int mode = fxMode(fxBank, index);
            boolean[] activity = BronzeEngine.nativeEffectActivity();
            boolean active = activity != null && activity[fxBank * 12 + index];
            if (!BronzeEngine.nativeTriggerEffect(fxBank, index, mode != 1 || !active, (float) fxGain[fxBank][index])) {
                message("Não foi possível tocar o efeito.");
                return;
            }
            pressedEffects.add(index);
            activeEffect = index;
        } else {
            if (fxMode(fxBank, index) == 2) BronzeEngine.nativeTriggerEffect(fxBank, index, false, 0);
            pressedEffects.remove(index);
            if (activeEffect != null && activeEffect == index) {
                activeEffect = null;
                for (int other : pressedEffects) if (activeEffect == null || other > activeEffect) activeEffect = other;
            }
        }
    }

    void endEffectTouches() {
        if (engine == Engine.READY) for (int index : pressedEffects) {
            if (fxMode(fxBank, index) == 2) BronzeEngine.nativeTriggerEffect(fxBank, index, false, 0);
        }
        pressedEffects.clear();
        activeEffect = null;
    }

    private void readFXBanks(JSONObject workspace) {
        JSONArray banks = workspace == null ? null : workspace.optJSONArray("fxBanks");
        if (banks == null || banks.length() != FX_BANKS) return;
        for (int b = 0; b < FX_BANKS; b++) {
            JSONObject bankObject = banks.optJSONObject(b);
            JSONArray pads = bankObject == null ? null : bankObject.optJSONArray("pads");
            if (pads == null || pads.length() != 12) continue;
            if (b != 0) fxBankNames[b] = bankObject.optString("name", fxBankNames[b]);
            for (int i = 0; i < 12; i++) {
                JSONObject pad = pads.optJSONObject(i);
                if (pad == null) continue;
                String name = pad.optString("name", fxNames[b][i]);
                fxNames[b][i] = b == 0 && name.equals("FX " + (i + 1)) ? CHURCH[i] : name;
                double gain = pad.optDouble("gainDb", 0);
                fxGain[b][i] = Double.isFinite(gain) ? Math.max(-36, Math.min(0, gain)) : 0;
                fxColor[b][i] = clamp(pad.optInt("color", i % 8), 0, 7);
                String key = pad.isNull("key") ? null : pad.optString("key", null);
                fxKeys[b][i] = b != 0 && mediaFile(key) != null ? key : null;
                String trigger = pad.isNull("triggerMode") ? null : pad.optString("triggerMode", null);
                fxTrigger[b][i] = "toggle".equals(trigger) || "gate".equals(trigger) ? trigger : null;
                String release = pad.isNull("gateRelease") ? null : pad.optString("gateRelease", null);
                fxRelease[b][i] = "infinite".equals(release) || "continue-press".equals(release) ? release : null;
            }
        }
        fxBank = clamp(workspace.optInt("fxBank", 0), 0, FX_SHOWN - 1);
    }

    private JSONArray fxBanksJson(JSONArray stored) throws Exception {
        JSONArray banks = new JSONArray();
        for (int b = 0; b < FX_BANKS; b++) {
            JSONObject previous = stored == null ? null : stored.optJSONObject(b);
            JSONArray previousPads = previous == null ? null : previous.optJSONArray("pads");
            JSONArray pads = new JSONArray();
            for (int i = 0; i < 12; i++) {
                // Unknown fields written by other platforms are kept.
                JSONObject pad = previousPads == null || previousPads.optJSONObject(i) == null ? new JSONObject() : previousPads.optJSONObject(i);
                pad.put("name", fxNames[b][i]).put("gainDb", fxGain[b][i]).put("color", fxColor[b][i]);
                if (fxKeys[b][i] == null) pad.remove("key"); else pad.put("key", fxKeys[b][i]);
                if (fxTrigger[b][i] == null) pad.remove("triggerMode"); else pad.put("triggerMode", fxTrigger[b][i]);
                if (fxRelease[b][i] == null) pad.remove("gateRelease"); else pad.put("gateRelease", fxRelease[b][i]);
                pads.put(pad);
            }
            banks.put(new JSONObject().put("name", fxBankNames[b]).put("pads", pads));
        }
        return banks;
    }

    void shiftGlobal(int octaveStep, int transposeStep) {
        globalOctave = Math.max(-3, Math.min(3, globalOctave + octaveStep));
        globalTranspose = Math.max(-12, Math.min(12, globalTranspose + transposeStep));
        if (engine == Engine.READY) BronzeEngine.nativeSetGlobalTranspose(globalOctave * 12 + globalTranspose);
        changed();
    }

    void toggleMono() {
        mono = !mono;
        for (int index : MODULE_IDS) configure(index);
        changed();
    }

    // MARK: chord display (receiveChordNote): MIDI 1 only; empty when nothing is held.

    /** Long press on the logo: the song field shows the chords of MIDI 1. */
    boolean showChords;
    String chordDisplay = "";
    /** Lightweight redraw for the chord field (BronzePlayerView). */
    Runnable chordChanged;
    private final java.util.TreeMap<Integer, Integer> chordNotes = new java.util.TreeMap<>();
    /** Released while the sustain was down: they keep sounding, so they stay in the chord. */
    private final java.util.TreeSet<Integer> chordSustained = new java.util.TreeSet<>();
    private boolean chordPedal;

    void toggleChords() {
        showChords = !showChords;
        preferences.edit().putBoolean("chordDisplay", showChords).apply();
        changed();
    }

    private void chordNote(int note, boolean down) {
        if (down) { chordNotes.merge(note, 1, Integer::sum); chordSustained.remove(note); }
        else {
            Integer count = chordNotes.get(note);
            if (count != null) {
                if (count > 1) chordNotes.put(note, count - 1);
                else { chordNotes.remove(note); if (chordPedal) chordSustained.add(note); }
            }
        }
        updateChord();
    }

    private void chordPedal(boolean down) {
        chordPedal = down;
        if (!down) chordSustained.clear();
        updateChord();
    }

    private void updateChord() {
        // Nothing held or sustained: the display goes back to "–".
        java.util.TreeSet<Integer> sounding = new java.util.TreeSet<>(chordNotes.keySet());
        sounding.addAll(chordSustained);
        String next = sounding.isEmpty() ? "" : BronzeChords.name(sounding);
        if (next.equals(chordDisplay)) return;
        chordDisplay = next;
        if (showChords && chordChanged != null) chordChanged.run();
    }

    void panic() {
        chordNotes.clear();
        chordSustained.clear();
        chordDisplay = "";
        stopKeyboardNotes();
        endEffectTouches();
        if (engine == Engine.READY) BronzeEngine.nativeStopAllNotes();
        activePad = null;
        changed();
    }

    void setTempo(double value) {
        tempo = Math.max(60, Math.min(300, Math.round(value * 10) / 10.0));
        if (engine == Engine.READY) BronzeEngine.nativeSetTempo((float) tempo);
        refreshClock();
        applyMetronome(false); changed();
    }

    void tapTempo() {
        long now = android.os.SystemClock.uptimeMillis();
        if (tapCount > 0 && now - tempoTaps[tapCount - 1] > 2000) tapCount = 0;
        if (tapCount == tempoTaps.length) { System.arraycopy(tempoTaps, 1, tempoTaps, 0, tapCount - 1); tapCount--; }
        tempoTaps[tapCount++] = now;
        if (tapCount > 1) setTempo(60000.0 * (tapCount - 1) / (now - tempoTaps[0]));
    }

    void toggleMetronome() { metronome = !metronome; applyMetronome(metronome); changed(); }

    /** BronzeMetronomeDialog: accent on the first beat (A-B), double time (2x) and the click sound. */
    void setMetronomeOptions(boolean accent, boolean doubleTime) {
        this.accent = accent;
        this.doubleTime = doubleTime;
        applyMetronome(false);
        changed();
    }

    void selectClick(int sound) {
        clickSound = clamp(sound, 1, 5);
        applyMetronome(false);
        changed();
    }

    void setTimeSignature(int top, int bottom) {
        numerator = Math.max(1, Math.min(16, top)); denominator = bottom;
        refreshClock();
        applyMetronome(false); changed();
    }

    private void applyMetronome(boolean restart) {
        if (engine != Engine.READY) return;
        float volume = metronome && busEnabled[3] ? (float) Math.pow(10, busDb(busLevels[3]) / 20) : 0;
        BronzeEngine.nativeConfigureMetronome(metronome, (float) tempo, volume, clickSound, accent, doubleTime,
            numerator, denominator, restart);
    }

    void selectBank(int index) {
        if (index < 0 || index >= BANK_COUNT || applyingPreset) return;
        bank = index;
        changed();
        preparePresetSounds();
    }

    // MARK: presets (BronzeNativeAppModel recallPreset / savePreset / copyPreset / pasteBank)

    private static JSONObject emptySlot(int index) {
        try { return new JSONObject().put("name", "Empty").put("color", index % 8); }
        catch (Exception error) { return new JSONObject(); }
    }

    private void setSlot(int index, JSONObject slot) {
        presetSlots[index] = slot;
        presetNames[index] = slot.optString("name", "Empty");
        presetColors[index] = clamp(slot.optInt("color", index % 8), 0, 15);
    }

    boolean presetHasSound(int index) { return presetSlots[index].optJSONArray("modules") != null; }

    /** An unused slot shows "Preset" in its palette colour. */
    boolean presetEmpty(int index) { return !presetHasSound(index) && "Empty".equals(presetNames[index]); }

    static final int[] PRESET_ORDER = {2, 7, 4, 12, 0, 9, 5, 14, 3, 11, 6, 15, 1, 10, 8, 13};

    int presetColor(int index) { return presetEmpty(index) ? PRESET_ORDER[index % 16] : presetColors[index]; }

    boolean sharesVolumes(int bank) { return bankFaderMode[bank].equals("master") || bankFaderMode[bank].equals("remap2"); }

    /** One module as the session stores it: the strip, the sound and every editor page. */
    private JSONObject moduleJson(int i, JSONObject base) throws Exception {
        JSONObject module = base == null ? new JSONObject() : base;
        module.put("fader", faders[i]);
        module.put("enabled", enabled[i]);
        if (i < NORMAL_MODULES) {
            if (soundKey[i] == null) { module.remove("soundFontKey"); module.remove("androidSoundName"); }
            else { module.put("soundFontKey", soundKey[i]); module.put("androidSoundName", soundName[i]); }
        }
        performance(i);
        for (String key : BronzeModuleSettings.KEYS) module.put(key, BronzeModuleSettings.copy(settings[i].getJSONObject(key)));
        if (i == SYNTH) module.put("synth", synthSound(synth, synthHold, synthOptions));
        return module;
    }

    private JSONArray moduleSnapshot() {
        JSONArray modules = new JSONArray();
        try {
            JSONArray stored = session.optJSONArray("modules");
            for (int i = 0; i < 8; i++) {
                JSONObject base = stored == null ? null : stored.optJSONObject(i);
                modules.put(moduleJson(i, base == null ? null : new JSONObject(base.toString())));
            }
        } catch (Exception error) {
            Log.e(TAG, "Module snapshot failed", error);
        }
        return modules;
    }

    private JSONArray modulesForSavingPreset(int index) {
        JSONArray modules = moduleSnapshot();
        if (sharesVolumes(index / SLOTS_PER_BANK)) {
            // Shared bank volumes never overwrite the preset's own levels.
            JSONArray saved = presetSlots[index].optJSONArray("modules");
            for (int i = 0; i < 8; i++) {
                JSONObject module = modules.optJSONObject(i), previous = saved == null ? null : saved.optJSONObject(i);
                try { module.put("fader", previous == null ? 1 : previous.optDouble("fader", 1)); } catch (Exception ignored) { }
            }
        }
        return modules;
    }

    /** The current sound always lives in the active slot; a legacy session adopts a free one. */
    private void storeActivePreset() {
        if (applyingPreset) return;
        if (activePreset == null) {
            for (int i = bank * SLOTS_PER_BANK; i < (bank + 1) * SLOTS_PER_BANK && activePreset == null; i++) if (!presetHasSound(i)) activePreset = i;
            for (int i = 0; i < BANK_COUNT * SLOTS_PER_BANK && activePreset == null; i++) if (!presetHasSound(i)) activePreset = i;
        }
        if (activePreset == null) return;
        int index = activePreset;
        try {
            JSONObject slot = presetSlots[index];
            if (!presetHasSound(index) && "Empty".equals(slot.optString("name", "Empty"))) slot.put("color", PRESET_ORDER[index % 16]);
            slot.put("modules", modulesForSavingPreset(index));
            if ("Empty".equals(slot.optString("name", "Empty"))) slot.put("name", "Preset");
            setSlot(index, slot);
        } catch (Exception error) {
            Log.e(TAG, "Active preset could not be stored", error);
        }
    }

    void recallPreset(int index) { recallPreset(index, null, false, null, null); }

    /**
     * Applies a slot inside one engine transition: SoundFonts and effects on the audio thread, then
     * the strips, then commit. Held notes keep the old preset until they end (seamless switching).
     */
    private void recallPreset(int index, JSONObject replacement, boolean customFaders, double[] customVolumes, Runnable onApplied) {
        if (index < 0 || index >= BANK_COUNT * SLOTS_PER_BANK || applyingPreset || loadingModule >= 0 || engine != Engine.READY) return;
        storeActivePreset();
        if (activePreset != null && activePreset == index && replacement == null) { scheduleSave(); return; }
        JSONObject target = replacement != null ? replacement : presetSlots[index];
        JSONArray local = target.optJSONArray("modules");
        int targetBank = index / SLOTS_PER_BANK;
        // BronzeBankFaders.playbackModules: a bank that shares volumes plays its own levels.
        final double[] shared = customFaders ? customVolumes : sharesVolumes(targetBank) ? bankVolumes[targetBank] : null;
        // Validate everything before the engine is touched.
        final JSONObject[][] pages = new JSONObject[8][];
        final String[] keys = new String[8], names = new String[8];
        final File[] files = new File[8];
        final double[] levels = new double[8];
        final boolean[] on = new boolean[8];
        double[] patch = synthCatalog.presets[0].values.clone();
        double hold = synthCatalog.presets[0].holdMs;
        int options = 0;
        try {
            for (int i : MODULE_IDS) {
                JSONObject module = local == null ? null : local.optJSONObject(i);
                pages[i] = new JSONObject[BronzeModuleSettings.KEYS.length];
                for (int k = 0; k < pages[i].length; k++) {
                    String key = BronzeModuleSettings.KEYS[k];
                    pages[i][k] = BronzeModuleSettings.merged(module == null ? null : module.optJSONObject(key), factory[i].getJSONObject(key), key, i);
                }
                levels[i] = module == null ? 1 : Math.max(0, Math.min(MAX_FADER, module.optDouble("fader", 1)));
                if (shared != null) levels[i] = shared[i];
                on[i] = module != null && module.optBoolean("enabled", false);
                if (i < NORMAL_MODULES && module != null && module.has("soundFontKey") && !module.isNull("soundFontKey")) {
                    keys[i] = module.optString("soundFontKey");
                    names[i] = module.optString("androidSoundName", null);
                    files[i] = soundFile(keys[i]);
                    if (files[i] == null || !files[i].isFile()) {
                        message("Não foi possível abrir o preset: SF2 ausente" + (names[i] == null ? "" : " (" + names[i] + ")") + ". O preset anterior continua ativo.");
                        return;
                    }
                }
                if (i == SYNTH && module != null) {
                    JSONObject sound = module.optJSONObject("synth");
                    double[] values = sound == null ? null : BronzeSynthCatalog.values(sound.optJSONArray("catPatch"));
                    if (values != null && synthCatalog.valid(values, sound.optDouble("holdMs", 0))) { patch = values; hold = sound.optDouble("holdMs", 0); options = synthOptions(sound); }
                }
            }
        } catch (Exception error) {
            message("Não foi possível abrir o preset. O preset anterior continua ativo.");
            return;
        }
        final double[] nextSynth = patch;
        final double nextHold = hold;
        final int nextOptions = options;
        final String[] previousKeys = soundKey.clone();
        applyingPreset = true;
        changed();
        audio.execute(() -> {
            String error = null;
            if (!BronzeEngine.nativeBeginNativePresetTransition()) error = "Aguarde as notas anteriores terminarem e tente novamente.";
            for (int i = 0; error == null && i < NORMAL_MODULES; i++) {
                if (keys[i] == null) BronzeEngine.nativeUnloadSoundFont(i);
                else if (!keys[i].equals(previousKeys[i]) && !BronzeEngine.nativeLoadSoundFont(i, files[i].getAbsolutePath())) {
                    error = "Não foi possível carregar o timbre " + (names[i] == null ? files[i].getName() : names[i]) + " no módulo " + (i + 1) + ".";
                }
            }
            for (int i : MODULE_IDS) if (error == null && !sendEffects(i, pages[i])) error = "O motor de áudio recusou os efeitos no módulo " + moduleNumber(i) + ".";
            if (error != null) BronzeEngine.nativeCancelPresetTransition();
            final String failure = error;
            main.post(() -> {
                if (failure != null) {
                    applyingPreset = false;
                    message("Não foi possível abrir o preset: " + failure + " O preset anterior continua ativo.");
                    changed();
                    finishPresetRecall();
                    return;
                }
                for (int i : MODULE_IDS) {
                    for (int k = 0; k < BronzeModuleSettings.KEYS.length; k++) put(i, BronzeModuleSettings.KEYS[k], pages[i][k]);
                    readPerformance(i, pages[i][snapshotIndex("performance")]);
                    faders[i] = levels[i];
                    enabled[i] = on[i];
                    if (i < NORMAL_MODULES) { soundKey[i] = keys[i]; soundName[i] = keys[i] == null ? null : names[i] == null ? "SF2" : names[i]; }
                }
                synth = nextSynth;
                synthHold = nextHold;
                synthOptions = nextOptions;
                solo = null;
                for (int i : MODULE_IDS) { configure(i); if (i != ORGAN) sendVoice(i); }
                configureSynth();
                int mask = 0;
                for (int i : MODULE_IDS) if (receivesNotes(i)) mask |= 1 << i;
                BronzeEngine.nativeSetModuleEnabledMask(mask);
                BronzeEngine.nativeSetTempo((float) tempo);
                if (!BronzeEngine.nativeCommitPresetTransition()) Log.w(TAG, "Preset commit refused");
                // The B3 generator is shared: its envelope changes only after commit.
                sendVoice(ORGAN);
                try { setSlot(index, replacement != null ? new JSONObject(target.toString()) : target); } catch (Exception ignored) { }
                activePreset = index;
                applyingPreset = false;
                if (onApplied != null) onApplied.run();
                changed();
                saveNow();
                preparePresetSounds();
                finishPresetRecall();
            });
        });
    }

    private void finishPresetRecall() {
        Integer next = queuedMidiPreset;
        queuedMidiPreset = null;
        if (next != null && next / SLOTS_PER_BANK == bank && (activePreset == null || activePreset != next) && compatibility != 0) recallPreset(next);
    }

    static int moduleNumber(int module) {
        for (int i = 0; i < MODULE_IDS.length; i++) if (MODULE_IDS[i] == module) return i + 1;
        return module + 1;
    }

    private static String presetName(String name, int index) {
        String trimmed = name == null ? "" : name.trim();
        if (trimmed.length() > 40) trimmed = trimmed.substring(0, 40);
        return trimmed;
    }

    /** OK on an empty slot: the current sound is stored there and it becomes active. */
    void savePreset(int index, String name, int color) {
        if (applyingPreset || loadingModule >= 0 || engine != Engine.READY) return;
        storeActivePreset();
        String trimmed = presetName(name, index);
        try {
            JSONObject slot = new JSONObject().put("name", trimmed.isEmpty() ? "Preset " + (index % 16 + 1) : trimmed)
                .put("color", clamp(color, 0, 15)).put("modules", modulesForSavingPreset(index));
            JSONObject mappings = presetSlots[index].optJSONObject("faderMappings");
            if (mappings != null) slot.put("faderMappings", mappings);
            setSlot(index, slot);
        } catch (Exception error) { return; }
        activePreset = index;
        int target = index / SLOTS_PER_BANK;
        if (sharesVolumes(target)) for (int i : MODULE_IDS) if (faders[i] != bankVolumes[target][i]) setFader(i, bankVolumes[target][i]);
        changed();
        saveNow();
        preparePresetSounds();
    }

    void renamePreset(int index, String name, int color) {
        if (applyingPreset) return;
        String trimmed = presetName(name, index);
        try {
            JSONObject slot = presetSlots[index];
            if (!trimmed.isEmpty()) slot.put("name", trimmed);
            slot.put("color", clamp(color, 0, 15));
            setSlot(index, slot);
        } catch (Exception ignored) { }
        changed();
        saveNow();
    }

    /** A copy of a slot with a sound, or null for an empty one. */
    JSONObject copyPreset(int index) {
        if (applyingPreset) return null;
        if (activePreset != null && activePreset == index) storeActivePreset();
        if (!presetHasSound(index)) return null;
        try { return new JSONObject(presetSlots[index].toString()); } catch (Exception error) { return null; }
    }

    void pastePreset(JSONObject preset, int index, Runnable onApplied) {
        if (preset == null || preset.optJSONArray("modules") == null || applyingPreset || loadingModule >= 0) return;
        recallPreset(index, preset, false, null, onApplied);
    }

    String bankName(int bank) { return bankNames[bank]; }

    void renameBank(int bank, String name) {
        String fallback = new String[]{"A", "B", "C", "D", "E", "F"}[bank];
        String trimmed = name == null ? "" : name.trim();
        if (trimmed.isEmpty()) trimmed = fallback;
        if (trimmed.length() > 12) trimmed = trimmed.substring(0, 12);
        bankNames[bank] = trimmed;
        changed();
    }

    void setBankFaderMode(String mode, int bank) {
        if (applyingPreset || mode.equals(bankFaderMode[bank])) return;
        storeActivePreset();
        Integer current = activePreset != null && activePreset / SLOTS_PER_BANK == bank ? activePreset : null;
        boolean shares = mode.equals("master") || mode.equals("remap2");
        if (shares && !sharesVolumes(bank) && current != null) bankVolumes[bank] = faders.clone();
        boolean restore = sharesVolumes(bank) && !shares;
        bankFaderMode[bank] = mode;
        if (restore && current != null) {
            JSONArray local = presetSlots[current].optJSONArray("modules");
            if (local != null) for (int i : MODULE_IDS) {
                JSONObject module = local.optJSONObject(i);
                if (module != null) setFader(i, module.optDouble("fader", 1));
            }
        }
        changed();
        saveNow();
    }

    /** BronzeBankClipboard: the bank's slots, name and fader settings. */
    static final class BankCopy {
        final int source; final String name, mode; final double[] volumes; final JSONObject[] slots;
        BankCopy(int source, String name, String mode, double[] volumes, JSONObject[] slots) {
            this.source = source; this.name = name; this.mode = mode; this.volumes = volumes; this.slots = slots;
        }
    }

    BankCopy copyBank(int bank) {
        if (applyingPreset) return null;
        storeActivePreset();
        JSONObject[] slots = new JSONObject[SLOTS_PER_BANK];
        try { for (int i = 0; i < SLOTS_PER_BANK; i++) slots[i] = new JSONObject(presetSlots[bank * SLOTS_PER_BANK + i].toString()); }
        catch (Exception error) { return null; }
        return new BankCopy(bank, bankNames[bank], bankFaderMode[bank], bankVolumes[bank].clone(), slots);
    }

    void pasteBank(BankCopy copy, int bank) {
        if (copy == null || copy.source == bank || applyingPreset || loadingModule >= 0) return;
        int start = bank * SLOTS_PER_BANK;
        Runnable commit = () -> {
            for (int i = 0; i < SLOTS_PER_BANK; i++) {
                try { setSlot(start + i, new JSONObject(copy.slots[i].toString())); } catch (Exception ignored) { }
            }
            bankFaderMode[bank] = copy.mode;
            bankVolumes[bank] = copy.volumes.clone();
            String[] defaults = {"A", "B", "C", "D", "E", "F"};
            renameBank(bank, copy.name.equals(defaults[copy.source]) ? defaults[bank] : copy.name);
        };
        if (activePreset != null && activePreset / SLOTS_PER_BANK == bank && copy.slots[activePreset % SLOTS_PER_BANK].optJSONArray("modules") != null) {
            boolean shares = copy.mode.equals("master") || copy.mode.equals("remap2");
            recallPreset(activePreset, copy.slots[activePreset % SLOTS_PER_BANK], true, shares ? copy.volumes : null, commit);
        } else {
            commit.run();
            changed();
            saveNow();
            preparePresetSounds();
        }
    }

    /** Seamless switching keeps the bank's SoundFonts and the Organ warm (preparePresetSounds). */
    private void preparePresetSounds() {
        if (engine != Engine.READY || applyingPreset || !seamless) return;
        java.util.LinkedHashSet<String> paths = new java.util.LinkedHashSet<>();
        boolean usesOrgan = false;
        for (int i = bank * SLOTS_PER_BANK; i < (bank + 1) * SLOTS_PER_BANK; i++) {
            JSONArray modules = presetSlots[i].optJSONArray("modules");
            if (modules == null) continue;
            for (int m = 0; m < NORMAL_MODULES; m++) {
                JSONObject module = modules.optJSONObject(m);
                String key = module == null || module.isNull("soundFontKey") ? null : module.optString("soundFontKey", null);
                File file = key == null ? null : soundFile(key);
                if (file != null && file.isFile()) paths.add(file.getAbsolutePath());
            }
            JSONObject organ = modules.optJSONObject(ORGAN);
            if (organ != null && organ.optBoolean("enabled", false)) usesOrgan = true;
        }
        final String[] list = paths.toArray(new String[0]);
        final boolean organ = usesOrgan && !liteMode;
        audio.execute(() -> BronzeEngine.nativeSetPresetBankSounds(list, organ));
    }

    // MARK: keyboard

    void keyboardNote(int note, boolean pressed, int velocity) {
        if (engine != Engine.READY || note < 0 || note > 127) return;
        if (pressed) {
            acceptRangeNote(note);
            if (heldNotes.put(note, true) != null) return;
            BronzeEngine.nativeSendMidi(0, 0x90, note, Math.max(1, Math.min(127, velocity)), 0);
        } else if (heldNotes.remove(note) != null) {
            BronzeEngine.nativeSendMidi(0, 0x80, note, 0, 0);
        }
    }

    void stopKeyboardNotes() {
        if (engine == Engine.READY) for (int note : heldNotes.keySet()) BronzeEngine.nativeSendMidi(0, 0x80, note, 0, 0);
        heldNotes.clear();
    }

    void setPitch(double value) {
        pitch = Math.max(0, Math.min(1, value));
        int bend = (int) Math.round(pitch * 16383);
        if (engine == Engine.READY) BronzeEngine.nativeSendMidi(0, 0xE0, bend & 0x7f, (bend >> 7) & 0x7f, 0);
    }

    void setModWheel(double value) {
        modWheel = Math.max(0, Math.min(1, value));
        if (engine == Engine.READY) BronzeEngine.nativeSendMidi(0, 0xB0, 1, (int) Math.round(modWheel * 127), 0);
    }

    /** Reads engine peaks: 8 modules × L/R, then master, playlist, click, pads and effects. */
    void pollMeters() {
        if (engine != Engine.READY) return;
        float[] values = BronzeEngine.nativeModuleMeterLevels();
        if (values == null || values.length < 24) return;
        for (int i = 0; i < 16; i++) moduleLevels[i] = smooth(values[i], moduleLevels[i]);
        int[] sources = {18, 22, 24, 20, 16};
        for (int bus = 0; bus < 5; bus++) {
            float value = sources[bus] + 1 >= values.length ? 0 : Math.max(values[sources[bus]], values[sources[bus] + 1]);
            busPeaks[bus] = smooth(value, busPeaks[bus]);
        }
        refreshTrackPosition();
        if (padsVisible) {
            boolean[] activity = BronzeEngine.nativeEffectActivity();
            for (int i = 0; i < 12; i++) {
                int sample = fxBank * 12 + i;
                effectLevels[i] = activity != null && sample < activity.length && activity[sample] ? 1 : 0;
            }
        }
    }

    private static float smooth(float peak, float previous) {
        float released = previous * (float) Math.pow(10, -(3.0 / 0.09) * (1.0 / 30) / 20);
        float value = Math.max(Math.max(0, peak), released);
        return value < 3.16e-5f ? 0 : value;
    }

    static double meterPosition(double peak) {
        if (!(peak > 0)) return 0;
        double db = Math.min(0, Math.max(-90, 20 * Math.log10(peak)));
        double[][] points = {{-90, 0}, {-60, 0.06}, {-36, 0.18}, {-18, 0.37}, {-9, 0.65}, {0, 1}};
        for (int i = 1; i < points.length; i++) {
            if (db <= points[i][0]) {
                double[] a = points[i - 1], b = points[i];
                return a[1] + (db - a[0]) / (b[0] - a[0]) * (b[1] - a[1]);
            }
        }
        return 1;
    }

    // MARK: session

    private void applyFactory() {
        JSONObject factory;
        try { factory = BronzeAssets.json(context, "ModuleFactory.json"); } catch (Exception error) { factory = new JSONObject(); }
        JSONObject organEntry = factory.optJSONObject("organ");
        readOrgan(organEntry == null ? null : organEntry.optJSONObject("organ"), "drawbars", "rotary", "cabinet");
        for (int i = 0; i < 8; i++) {
            this.factory[i] = BronzeModuleSettings.factory(factory, i, floats(synthCatalog.presets[0].values), (float) synthCatalog.presets[0].holdMs);
            settings[i] = BronzeModuleSettings.copy(this.factory[i]);
            faders[i] = 1;
            enabled[i] = i == ORGAN;
            readPerformance(i, settings[i].optJSONObject("performance"));
        }
    }

    private void readPerformance(int i, JSONObject value) {
        lowNote[i] = clamp(value.optInt("lowNote", 0), 0, 127);
        highNote[i] = clamp(value.optInt("highNote", 127), lowNote[i], 127);
        octave[i] = clamp(value.optInt("octave", 0), -3, 3);
        sustain[i] = value.optBoolean("sustain", true);
        modulation[i] = value.optBoolean("modulation", true);
        noSens[i] = value.optBoolean("noSens", i == ORGAN);
        polyphony[i] = clamp(value.optInt("polyphony", 64), 1, 128);
        JSONArray curve = value.optJSONArray("velocityCurve");
        velocityCurve[i] = new int[]{0, 32, 64, 96, 127};
        if (curve != null && curve.length() == 5) for (int k = 0; k < 5; k++) velocityCurve[i][k] = clamp(curve.optInt(k), 0, 127);
    }

    private static int clamp(int value, int min, int max) { return Math.max(min, Math.min(max, value)); }

    private void restoreSession() {
        if (!sessionFile.isFile()) return;
        try {
            session = new JSONObject(new String(Files.readAllBytes(sessionFile.toPath()), StandardCharsets.UTF_8));
            JSONArray modules = session.optJSONArray("modules");
            for (int i = 0; modules != null && i < Math.min(8, modules.length()); i++) {
                JSONObject module = modules.getJSONObject(i);
                snapshots[i] = module;
                faders[i] = Math.max(0, Math.min(MAX_FADER, module.optDouble("fader", 1)));
                enabled[i] = module.optBoolean("enabled", i == ORGAN);
                for (String key : BronzeModuleSettings.KEYS) {
                    settings[i].put(key, BronzeModuleSettings.merged(module.optJSONObject(key), factory[i].getJSONObject(key), key, i));
                }
                readPerformance(i, settings[i].getJSONObject("performance"));
                JSONObject sound = i == SYNTH ? module.optJSONObject("synth") : null;
                double[] patch = sound == null ? null : BronzeSynthCatalog.values(sound.optJSONArray("catPatch"));
                if (patch != null && synthCatalog.valid(patch, sound.optDouble("holdMs", 0))) {
                    synth = patch;
                    synthHold = sound.optDouble("holdMs", 0);
                    synthOptions = synthOptions(sound);
                }
                if (i < NORMAL_MODULES && module.has("soundFontKey")) {
                    soundKey[i] = module.optString("soundFontKey");
                    soundName[i] = module.optString("androidSoundName", null);
                }
            }
            solo = session.has("soloModule") && !session.isNull("soloModule") ? session.optInt("soloModule") : null;
            bank = clamp(session.optInt("bank", 0), 0, BANK_COUNT - 1);
            activePreset = session.has("activePreset") && !session.isNull("activePreset") ? session.optInt("activePreset") : null;
            tempo = Math.max(60, Math.min(300, session.optDouble("tempo", 120)));
            numerator = clamp(session.optInt("numerator", 4), 1, 16);
            denominator = session.optInt("denominator", 4);
            clickSound = clamp(session.optInt("clickSound", 1), 1, 5);
            accent = session.optBoolean("metronomeAccent", false);
            doubleTime = session.optBoolean("metronomeDoubleTime", false);
            readOrgan(session, "organDrawbars", "organRotary", "organCabinetEnabled");
            if (!session.has("organRotary") && session.has("organRotaryFast")) rotarySpeed = session.optBoolean("organRotaryFast") ? 2 : 1;
            JSONArray presets = session.optJSONArray("presets");
            for (int i = 0; presets != null && i < Math.min(96, presets.length()); i++) {
                JSONObject slot = presets.optJSONObject(i);
                if (slot == null) continue;
                if (!slot.has("name")) slot.put("name", "Empty");
                setSlot(i, slot);
            }
            JSONObject workspace = session.optJSONObject("workspace");
            JSONObject mixer = workspace == null ? null : workspace.optJSONObject("mixer");
            if (mixer != null) {
                JSONArray levels = mixer.optJSONArray("levels"), on = mixer.optJSONArray("enabled");
                for (int b = 0; b < 5; b++) {
                    if (levels != null && levels.length() == 5) busLevels[b] = Math.max(0, Math.min(1, levels.optDouble(b, 1)));
                    if (on != null && on.length() == 5) busEnabled[b] = on.optBoolean(b, true);
                }
                JSONArray starts = mixer.optJSONArray("channelStarts"), counts = mixer.optJSONArray("channelCounts");
                if (starts != null && counts != null && starts.length() == 5 && counts.length() == 5) for (int b = 0; b < 5; b++) {
                    int start = starts.optInt(b, 0), count = counts.optInt(b, 2);
                    if (start >= 0 && (count == 1 || count == 2) && start + count <= 32) { busStart[b] = start; busCount[b] = count; }
                }
                globalOctave = clamp(mixer.optInt("octave", 0), -3, 3);
                globalTranspose = clamp(mixer.optInt("transpose", 0), -12, 12);
                mono = mixer.optBoolean("mono", false);
            }
            JSONObject midi = workspace == null ? null : workspace.optJSONObject("midi");
            if (midi != null) compatibility = midi.has("presetCompatibilityMode")
                ? clamp(midi.optInt("presetCompatibilityMode", 0), 0, 2) : midi.optBoolean("compatibility", false) ? 1 : 0;
            JSONArray stored = workspace == null ? null : workspace.optJSONArray("synthPresets");
            if (stored != null && stored.length() == 16) {
                for (int p = 0; p < 16; p++) {
                    JSONObject preset = stored.optJSONObject(p);
                    if (preset == null) continue;
                    if (preset.has("sound") && presetPatch(preset) == null) preset.remove("sound");
                    synthPresets[p] = preset;
                }
                activeSynthPreset = workspace.has("activeSynthPreset") && !workspace.isNull("activeSynthPreset")
                    ? Integer.valueOf(clamp(workspace.optInt("activeSynthPreset"), 0, 15)) : null;
            }
            readBankFaders(workspace == null ? null : workspace.opt("bankFaders"));
            readFXBanks(workspace);
            playlists.read(workspace);
            padBank = clamp(session.optInt("padBank", 0), 0, 1);
            double low = session.optDouble("padLow", 0), high = session.optDouble("padHigh", 1);
            padLow = Double.isFinite(low) ? Math.max(0, Math.min(1, low)) : 0;
            padHigh = Double.isFinite(high) ? Math.max(0, Math.min(1, high)) : 1;
            JSONArray names = workspace == null ? null : workspace.optJSONArray("presetBankNames");
            for (int b = 0; names != null && b < Math.min(6, names.length()); b++) bankNames[b] = names.optString(b, bankNames[b]);
        } catch (Exception error) {
            Log.e(TAG, "Session could not be read; the original file is kept", error);
            session = new JSONObject();
        }
    }

    /** Swift encodes [Int: BronzeBankFaders] as [key, value, key, value]; an object keyed by number is read too. */
    private void readBankFaders(Object value) {
        Map<Integer, JSONObject> entries = new HashMap<>();
        if (value instanceof JSONArray) {
            JSONArray list = (JSONArray) value;
            for (int i = 0; i + 1 < list.length(); i += 2) {
                JSONObject entry = list.optJSONObject(i + 1);
                if (entry != null) entries.put(list.optInt(i, -1), entry);
            }
        } else if (value instanceof JSONObject) {
            JSONObject map = (JSONObject) value;
            java.util.Iterator<String> names = map.keys();
            while (names.hasNext()) {
                String name = names.next();
                try { entries.put(Integer.parseInt(name), map.getJSONObject(name)); } catch (Exception ignored) { }
            }
        }
        for (Map.Entry<Integer, JSONObject> entry : entries.entrySet()) {
            int b = entry.getKey();
            if (b < 0 || b >= BANK_COUNT) continue;
            String mode = entry.getValue().optString("mode", "default");
            if (mode.equals("default") || mode.equals("master") || mode.equals("bank2") || mode.equals("remap2")) bankFaderMode[b] = mode;
            JSONArray volumes = entry.getValue().optJSONArray("volumes");
            if (volumes != null && volumes.length() == 8) for (int i = 0; i < 8; i++) bankVolumes[b][i] = Math.max(0, Math.min(MAX_FADER, volumes.optDouble(i, 1)));
        }
    }

    private void readOrgan(JSONObject source, String drawbarsKey, String rotaryKey, String cabinetKey) {
        if (source == null) return;
        JSONArray drawbars = source.optJSONArray(drawbarsKey);
        if (drawbars != null && drawbars.length() == 9) for (int d = 0; d < 9; d++) organDrawbars[d] = clamp(drawbars.optInt(d, organDrawbars[d]), 0, 8);
        JSONObject rotary = source.optJSONObject(rotaryKey);
        if (rotary != null) {
            rotarySpeed = clamp(rotary.optInt("speed", rotarySpeed), 0, 2);
            rotarySlowHz = range(rotary.optDouble("slowHz", rotarySlowHz), 0.2, 2);
            rotaryFastHz = range(rotary.optDouble("fastHz", rotaryFastHz), 2, 10);
            rotaryRampSeconds = range(rotary.optDouble("rampSeconds", rotaryRampSeconds), 0.1, 10);
            rotaryDepth = range(rotary.optDouble("depth", rotaryDepth), 0, 1);
        }
        organCabinet = source.optBoolean(cabinetKey, organCabinet);
    }

    private static double range(double value, double min, double max) {
        return Double.isFinite(value) ? Math.max(min, Math.min(max, value)) : min;
    }

    // MARK: organ (BronzeNativeAppModel setOrganDrawbar / setOrganRotary / toggleOrganCabinet)

    private void sendOrgan() {
        for (int d = 0; d < 9; d++) BronzeEngine.nativeSetOrganDrawbarPosition(d, organDrawbars[d]);
        sendRotary();
        BronzeEngine.nativeSetOrganCabinet(organCabinet);
    }

    private boolean sendRotary() {
        return BronzeEngine.nativeSetOrganRotary(rotarySpeed, (float) rotarySlowHz, (float) rotaryFastHz,
            (float) rotaryRampSeconds, (float) rotaryDepth);
    }

    void setOrganDrawbar(int index, int position) {
        if (index < 0 || index >= 9) return;
        position = clamp(position, 0, 8);
        if (organDrawbars[index] == position) return;
        organDrawbars[index] = position;
        if (engine == Engine.READY) BronzeEngine.nativeSetOrganDrawbarPosition(index, position);
        scheduleSave();
        changed();
    }

    void setOrganRotary(int speed, double slowHz, double fastHz, double rampSeconds, double depth) {
        rotarySpeed = clamp(speed, 0, 2);
        rotarySlowHz = range(slowHz, 0.2, 2);
        rotaryFastHz = range(fastHz, 2, 10);
        rotaryRampSeconds = range(rampSeconds, 0.1, 10);
        rotaryDepth = range(depth, 0, 1);
        if (engine == Engine.READY) sendRotary();
        scheduleSave();
        changed();
    }

    void setOrganRotarySpeed(int speed) {
        setOrganRotary(speed, rotarySlowHz, rotaryFastHz, rotaryRampSeconds, rotaryDepth);
    }

    void toggleOrganRotarySpeed() { setOrganRotarySpeed(rotarySpeed == 2 ? 1 : 2); }

    void toggleOrganCabinet() {
        organCabinet = !organCabinet;
        if (engine == Engine.READY) BronzeEngine.nativeSetOrganCabinet(organCabinet);
        scheduleSave();
        changed();
    }

    private void scheduleSave() {
        main.removeCallbacks(saver);
        main.postDelayed(saver, 700);
    }

    private void saveNow() {
        storeActivePreset();
        try {
            JSONArray modules = session.optJSONArray("modules");
            if (modules == null) modules = new JSONArray();
            for (int i = 0; i < 8; i++) {
                JSONObject module = modules.optJSONObject(i);
                if (module == null) module = new JSONObject();
                module.put("fader", faders[i]);
                module.put("enabled", enabled[i]);
                if (i < NORMAL_MODULES) {
                    if (soundKey[i] == null) { module.remove("soundFontKey"); module.remove("androidSoundName"); }
                    else { module.put("soundFontKey", soundKey[i]); module.put("androidSoundName", soundName[i]); }
                }
                performance(i);
                for (String key : BronzeModuleSettings.KEYS) module.put(key, settings[i].get(key));
                if (i == SYNTH) module.put("synth", synthSound(synth, synthHold, synthOptions));
                modules.put(i, module);
            }
            session.put("modules", modules);
            session.put("soloModule", solo == null ? JSONObject.NULL : solo);
            session.put("bank", bank);
            session.put("activePreset", activePreset == null ? JSONObject.NULL : activePreset);
            session.put("tempo", tempo).put("numerator", numerator).put("denominator", denominator)
                .put("clickSound", clickSound).put("metronomeAccent", accent).put("metronomeDoubleTime", doubleTime);
            JSONArray drawbars = new JSONArray();
            for (int position : organDrawbars) drawbars.put(position);
            session.put("organDrawbars", drawbars).put("organRotaryFast", rotarySpeed == 2)
                .put("organCabinetEnabled", organCabinet)
                .put("organRotary", new JSONObject().put("speed", rotarySpeed).put("slowHz", rotarySlowHz)
                    .put("fastHz", rotaryFastHz).put("rampSeconds", rotaryRampSeconds).put("depth", rotaryDepth));
            JSONObject workspace = session.optJSONObject("workspace");
            if (workspace == null) workspace = new JSONObject();
            JSONObject mixer = workspace.optJSONObject("mixer");
            if (mixer == null) mixer = new JSONObject();
            JSONArray levels = new JSONArray(), on = new JSONArray();
            for (int b = 0; b < 5; b++) { levels.put(busLevels[b]); on.put(busEnabled[b]); }
            JSONArray starts = new JSONArray(), counts = new JSONArray();
            for (int b = 0; b < 5; b++) { starts.put(busStart[b]); counts.put(busCount[b]); }
            mixer.put("levels", levels).put("enabled", on).put("octave", globalOctave)
                .put("transpose", globalTranspose).put("mono", mono)
                .put("channelStarts", starts).put("channelCounts", counts);
            workspace.put("mixer", mixer);
            JSONArray slots = new JSONArray();
            for (JSONObject slot : presetSlots) slots.put(slot);
            session.put("presets", slots);
            JSONArray faderSettings = new JSONArray();
            for (int b = 0; b < BANK_COUNT; b++) {
                if (bankFaderMode[b].equals("default") && allUnity(bankVolumes[b])) continue;
                JSONArray volumes = new JSONArray();
                for (double volume : bankVolumes[b]) volumes.put(volume);
                faderSettings.put(b).put(new JSONObject().put("mode", bankFaderMode[b]).put("volumes", volumes));
            }
            workspace.put("bankFaders", faderSettings);
            JSONArray names = new JSONArray();
            for (String name : bankNames) names.put(name);
            workspace.put("presetBankNames", names);
            JSONObject midi = workspace.optJSONObject("midi");
            if (midi == null) midi = new JSONObject().put("controls", new JSONObject()).put("notes", new JSONArray());
            midi.put("presetCompatibilityMode", compatibility).put("compatibility", compatibility == 1);
            workspace.put("midi", midi);
            JSONArray presetList = new JSONArray();
            for (JSONObject preset : synthPresets) presetList.put(preset);
            workspace.put("synthPresets", presetList);
            workspace.put("fxBanks", fxBanksJson(workspace.optJSONArray("fxBanks"))).put("fxBank", fxBank);
            playlists.write(workspace);
            session.put("padBank", padBank).put("padLow", padLow).put("padHigh", padHigh);
            if (activeSynthPreset == null) workspace.remove("activeSynthPreset");
            else workspace.put("activeSynthPreset", activeSynthPreset);
            session.put("workspace", workspace);
            byte[] bytes = session.toString().getBytes(StandardCharsets.UTF_8);
            audio.execute(() -> write(bytes));
        } catch (Exception error) {
            Log.e(TAG, "Session could not be encoded", error);
        }
    }

    private static boolean allUnity(double[] values) {
        for (double value : values) if (value != 1) return false;
        return true;
    }

    private void write(byte[] bytes) {
        File temporary = new File(sessionFile.getParentFile(), sessionFile.getName() + ".part");
        try (FileOutputStream output = new FileOutputStream(temporary)) {
            output.write(bytes);
            output.getFD().sync();
        } catch (IOException error) {
            Log.e(TAG, "Session could not be written", error);
            temporary.delete();
            return;
        }
        if (!temporary.renameTo(sessionFile)) { temporary.delete(); Log.e(TAG, "Session could not be replaced"); }
    }

    private void changed() {
        scheduleSave();
        if (listener != null) listener.deckChanged();
    }

    private void message(String text) {
        if (listener != null) listener.deckMessage(text);
    }

    static String noteName(int note) {
        String[] names = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        return names[note % 12] + (note / 12 - 2);
    }

    static final class BronzeAssets {
        private BronzeAssets() {}

        static JSONObject json(Context context, String name) throws Exception {
            try (InputStream input = context.getAssets().open(name)) {
                return new JSONObject(new String(input.readAllBytes(), StandardCharsets.UTF_8));
            }
        }

        static boolean loadOrgan(Context context) {
            for (int index = 0; index < 9; index++) {
                File file = copy(context, "hook-b3", "hook-b3-v1", "drawbar-" + index + ".sf2");
                if (file == null || !BronzeEngine.nativeLoadOrganVoice(index, file.getAbsolutePath())) return false;
            }
            return true;
        }

        static final String[] FX_FILES = {"01-kick.mp3", "02-bump.mp3", "03-sine-drop.mp3", "04-bourine-fx.mp3", "05-clap-fx.mp3",
            "06-clap-verb.mp3", "07-clap-bourine.mp3", "08-pluck-fx.mp3", "09-clip-verb.mp3", "10-carillon.mp3", "11-doup-fx.mp3", "12-reverse.mp3"};

        static boolean loadPads(Context context) {
            for (int index = 0; index < 2; index++) {
                File file = copy(context, "pads", "hook-pads-v2", "pads-" + (index + 1) + ".sf2");
                if (file == null || !BronzeEngine.nativeLoadPadBank(index, file.getAbsolutePath())) return false;
            }
            return true;
        }

        /** Copies a packaged asset into app storage once; the engine reads files by path. */
        static File copy(Context context, String folder, String target, String name) {
            File directory = new File(context.getFilesDir(), target);
            if (!directory.isDirectory() && !directory.mkdirs()) return null;
            File destination = new File(directory, name);
            try (InputStream input = context.getAssets().open(folder + "/" + name)) {
                long packaged = input.available();
                if (destination.isFile() && destination.length() == packaged) return destination;
                File temporary = new File(directory, name + ".part");
                try (FileOutputStream output = new FileOutputStream(temporary)) {
                    byte[] buffer = new byte[256 * 1024];
                    int count;
                    while ((count = input.read(buffer)) >= 0) output.write(buffer, 0, count);
                    output.getFD().sync();
                }
                if ((destination.exists() && !destination.delete()) || !temporary.renameTo(destination)) {
                    temporary.delete();
                    return null;
                }
                return destination;
            } catch (IOException error) {
                Log.e(TAG, "Asset copy failed: " + name, error);
                return null;
            }
        }
    }
}
