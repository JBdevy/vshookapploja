package com.hookdeveloper.hookkeys;

import android.Manifest;
import android.app.Activity;
import android.app.ActivityManager;
import android.content.Context;
import android.content.pm.ActivityInfo;
import android.content.Intent;
import android.media.midi.MidiDevice;
import android.media.midi.MidiDeviceInfo;
import android.media.midi.MidiDeviceStatus;
import android.media.midi.MidiManager;
import android.media.midi.MidiOutputPort;
import android.media.midi.MidiReceiver;
import android.media.AudioDeviceCallback;
import android.media.AudioDeviceInfo;
import android.media.AudioManager;
import android.os.Handler;
import android.os.Looper;
import android.os.Build;
import android.net.Uri;
import android.graphics.Rect;
import android.util.Base64;
import android.view.DisplayCutout;
import android.view.HapticFeedbackConstants;
import android.view.View;
import android.view.WindowInsets;
import com.getcapacitor.JSArray;
import com.getcapacitor.JSObject;
import com.getcapacitor.Plugin;
import com.getcapacitor.PluginCall;
import com.getcapacitor.PluginMethod;
import com.getcapacitor.annotation.CapacitorPlugin;
import com.getcapacitor.annotation.ActivityCallback;
import com.getcapacitor.annotation.Permission;
import com.getcapacitor.annotation.PermissionCallback;
import com.getcapacitor.PermissionState;
import androidx.activity.result.ActivityResult;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.Locale;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

@CapacitorPlugin(
    name = "HookKeysNative",
    permissions = {
        @Permission(
            alias = "bluetoothMidi",
            strings = { Manifest.permission.BLUETOOTH_CONNECT, Manifest.permission.BLUETOOTH_SCAN }
        ),
        @Permission(alias = "legacyMidiDiscovery", strings = { Manifest.permission.ACCESS_FINE_LOCATION }),
        @Permission(alias = "microphone", strings = { Manifest.permission.RECORD_AUDIO })
    }
)
public class HookKeysNativePlugin extends Plugin {
    private static final int MIDI_SLOT_COUNT = 3;
    private static final int MODULE_COUNT = 8;
    private static final int ROUTABLE_MIDI_INPUT_COUNT = 4 + MODULE_COUNT;
    // Última entrada do motor: os teclados das telas do B3 (14 e 15) e do Synth (16), em EngineTypes.hpp.
    private static final int LAST_MIDI_INPUT = 16;
    private static final int ALL_MIDI_INPUTS = 0xff;

    static {
        System.loadLibrary("hook_keys_native");
    }

    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final MidiDevice[] openDevices = new MidiDevice[MIDI_SLOT_COUNT];
    private final MidiOutputPort[] openPorts = new MidiOutputPort[MIDI_SLOT_COUNT];
    private final Map<Integer, UploadSession> uploads = new HashMap<>();
    private final ExecutorService playlistExecutor = Executors.newSingleThreadExecutor();
    private PlaylistFiles playlistFiles;
    private CatalogSoundFiles catalogSoundFiles;
    private MidiManager midiManager;
    private BluetoothMidiPicker bluetoothPicker;
    private String[] selectedDeviceIds = new String[MIDI_SLOT_COUNT];
    private int connectionGeneration = 0;
    private volatile boolean compatibilityMode = false;
    /** Modo Learn Note: Note On que não chega ao motor (trocado inteiro, lido na thread do MIDI). */
    private volatile BlockedNotes blockedNotes = new BlockedNotes(false, new String[0], new int[0], new int[0]);

    private static final class BlockedNotes {
        final boolean learning;
        final String[] inputIds; // null = qualquer entrada
        final int[] channels;    // 1-16; 0 = qualquer canal
        final int[] notes;
        BlockedNotes(boolean learning, String[] inputIds, int[] channels, int[] notes) {
            this.learning = learning; this.inputIds = inputIds; this.channels = channels; this.notes = notes;
        }
        boolean blocks(String inputId, int status, int note, int velocity) {
            if ((status & 0xf0) != 0x90 || velocity == 0 || (status & 0x0f) == 9) return false;
            if (learning) return true;
            int channel = (status & 0x0f) + 1;
            for (int i = 0; i < notes.length; i++) {
                if (notes[i] == note && (channels[i] == 0 || channels[i] == channel)
                        && (inputIds[i] == null || inputIds[i].equals(inputId))) return true;
            }
            return false;
        }
    }
    private int currentBufferSize = 128;
    private int currentSampleRate = 48000;
    // Últimos eventos de dispositivos de áudio, exibidos no app para diagnóstico.
    private final List<String> audioRouteEvents = new ArrayList<>();
    private AudioManager audioManager;
    private BronzeMicCapture micCapture;
    // Ler a memória percorre os mapas do processo: fica fora da thread principal.
    private final ExecutorService memoryExecutor = Executors.newSingleThreadExecutor();
    private final ExecutorService organExecutor = Executors.newSingleThreadExecutor();
    private volatile boolean organVoicesLoaded = false;
    private volatile boolean padBankLoaded = false;
    private volatile boolean feltLoaded = false;
    // Entrada de voz do Vocoder: abrir e fechar o microfone fica fora da thread principal.
    private final ExecutorService voiceExecutor = Executors.newSingleThreadExecutor();
    private volatile boolean voiceWanted = false;
    private volatile String voiceDeviceId = "";
    private volatile int voiceChannel = -1;
    // Placa religada ou stream derrubado pelo sistema: confere a cada 2 s enquanto o Vocoder está em uso.
    private final Runnable voiceWatch = new Runnable() {
        @Override
        public void run() {
            if (!voiceWanted) return;
            voiceExecutor.execute(BronzeEngine::nativeRefreshVoiceCapture);
            mainHandler.postDelayed(this, 2000);
        }
    };

    private final AudioDeviceCallback audioDeviceCallback = new AudioDeviceCallback() {
        @Override
        public void onAudioDevicesAdded(AudioDeviceInfo[] devices) {
            boolean inputs = false;
            for (AudioDeviceInfo device : devices) {
                if (device.isSink()) recordAudioRouteEvent("conectou: " + describeAudioDevice(device));
                if (device.isSource()) inputs = true;
            }
            if (inputs) {
                notifyListeners("micInputsChanged", new JSObject());
                applyVoiceCapture();
            }
        }

        @Override
        public void onAudioDevicesRemoved(AudioDeviceInfo[] devices) {
            boolean inputs = false;
            for (AudioDeviceInfo device : devices) {
                if (device.isSink()) recordAudioRouteEvent("saiu: " + describeAudioDevice(device));
                if (device.isSource()) inputs = true;
            }
            if (inputs) {
                notifyListeners("micInputsChanged", new JSObject());
                applyVoiceCapture();
            }
        }
    };

    private final MidiManager.DeviceCallback deviceCallback = new MidiManager.DeviceCallback() {
        @Override
        public void onDeviceAdded(MidiDeviceInfo device) {
            notifyMidiDevicesChanged();
        }

        @Override
        public void onDeviceRemoved(MidiDeviceInfo device) {
            if (bluetoothPicker != null) bluetoothPicker.removed(device.getId());
            notifyMidiDevicesChanged();
            reconnectSelectedDevices();
        }

        @Override
        public void onDeviceStatusChanged(MidiDeviceStatus status) {
            notifyMidiDevicesChanged();
        }
    };

    @Override
    public void load() {
        catalogSoundFiles = new CatalogSoundFiles(getContext().getFilesDir());
        playlistFiles = new PlaylistFiles(getContext().getCacheDir());
        midiManager = (MidiManager) getContext().getSystemService(Context.MIDI_SERVICE);
        if (midiManager != null) midiManager.registerDeviceCallback(deviceCallback, mainHandler);
        audioManager = (AudioManager) getContext().getSystemService(Context.AUDIO_SERVICE);
        if (audioManager != null) audioManager.registerAudioDeviceCallback(audioDeviceCallback, mainHandler);
        micCapture = new BronzeMicCapture(audioManager);
    }

    @Override
    protected void handleOnDestroy() {
        if (midiManager != null) midiManager.unregisterDeviceCallback(deviceCallback);
        if (audioManager != null) audioManager.unregisterAudioDeviceCallback(audioDeviceCallback);
        if (bluetoothPicker != null) bluetoothPicker.destroy();
        if (micCapture != null) micCapture.stopQuietly();
        closeMidiConnections();
        closeUploads();
        try { closeBackupOutput(); } catch (IOException ignored) {}
        playlistExecutor.execute(playlistFiles::close);
        playlistExecutor.shutdown();
        memoryExecutor.shutdownNow();
        organExecutor.shutdownNow();
        voiceWanted = false;
        mainHandler.removeCallbacks(voiceWatch);
        voiceExecutor.shutdown();
        catalogSoundFiles.close();
        BronzeEngine.nativeStop();
        organVoicesLoaded = false;
        padBankLoaded = false;
        super.handleOnDestroy();
    }

    // ---- Vocoder ---------------------------------------------------------------

    private static boolean isVoiceInput(int type) {
        switch (type) {
            case AudioDeviceInfo.TYPE_BUILTIN_MIC:
            case AudioDeviceInfo.TYPE_WIRED_HEADSET:
            case AudioDeviceInfo.TYPE_USB_DEVICE:
            case AudioDeviceInfo.TYPE_USB_HEADSET:
            case AudioDeviceInfo.TYPE_USB_ACCESSORY:
            case AudioDeviceInfo.TYPE_BLE_HEADSET:
            case AudioDeviceInfo.TYPE_LINE_ANALOG:
            case AudioDeviceInfo.TYPE_LINE_DIGITAL:
            case AudioDeviceInfo.TYPE_AUX_LINE:
            case AudioDeviceInfo.TYPE_DOCK:
                return true;
            default:
                return false;
        }
    }

    /** O id do Android muda a cada conexão: o app guarda o tipo e o nome da entrada. */
    private static String voiceInputId(AudioDeviceInfo info) {
        CharSequence product = info.getProductName();
        return info.getType() + ":" + (product == null ? "" : product.toString().trim());
    }

    private static int voiceInputChannels(AudioDeviceInfo info) {
        if (info.getType() == AudioDeviceInfo.TYPE_BUILTIN_MIC) return 1;
        int channels = 0;
        for (int count : info.getChannelCounts()) channels = Math.max(channels, count);
        return channels <= 0 ? 1 : Math.min(32, channels);
    }

    /** As entradas do aparelho, sem repetir (o celular anuncia mais de um microfone interno). */
    private Map<String, AudioDeviceInfo> voiceInputs() {
        Map<String, AudioDeviceInfo> inputs = new java.util.LinkedHashMap<>();
        if (audioManager == null) return inputs;
        boolean builtIn = false;
        for (AudioDeviceInfo info : audioManager.getDevices(AudioManager.GET_DEVICES_INPUTS)) {
            if (!isVoiceInput(info.getType())) continue;
            if (info.getType() == AudioDeviceInfo.TYPE_BUILTIN_MIC) {
                if (builtIn) continue;
                builtIn = true;
            }
            inputs.putIfAbsent(voiceInputId(info), info);
        }
        return inputs;
    }

    @PluginMethod
    public void listAudioInputDevices(PluginCall call) {
        JSArray devices = new JSArray();
        for (Map.Entry<String, AudioDeviceInfo> entry : voiceInputs().entrySet()) {
            AudioDeviceInfo info = entry.getValue();
            JSObject device = new JSObject();
            device.put("id", entry.getKey());
            device.put("name", info.getType() == AudioDeviceInfo.TYPE_BUILTIN_MIC ? "Microfone do aparelho" : audioDeviceName(info));
            device.put("channels", voiceInputChannels(info));
            devices.put(device);
        }
        JSObject result = new JSObject();
        result.put("devices", devices);
        call.resolve(result);
    }

    @PluginMethod
    public void requestVoiceInput(PluginCall call) {
        if (getPermissionState("microphone") != PermissionState.GRANTED && Boolean.TRUE.equals(call.getBoolean("prompt", true))) {
            requestPermissionForAlias("microphone", call, "voiceInputPermission");
            return;
        }
        voiceInputPermission(call);
    }

    @PermissionCallback
    private void voiceInputPermission(PluginCall call) {
        JSObject result = new JSObject();
        result.put("granted", getPermissionState("microphone") == PermissionState.GRANTED);
        call.resolve(result);
    }

    @PluginMethod
    public void openAppSettings(PluginCall call) {
        Intent intent = new Intent(android.provider.Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                Uri.fromParts("package", getContext().getPackageName(), null));
        try {
            getActivity().startActivity(intent);
            call.resolve();
        } catch (RuntimeException error) {
            call.reject("Não foi possível abrir os Ajustes.");
        }
    }

    @PluginMethod
    public void setVoiceCapture(PluginCall call) {
        String deviceId = call.getString("deviceId", "");
        voiceDeviceId = deviceId == null ? "" : deviceId;
        voiceChannel = Math.max(-1, Math.min(31, call.getInt("channel", -1)));
        voiceWanted = Boolean.TRUE.equals(call.getBoolean("enabled", false));
        mainHandler.removeCallbacks(voiceWatch);
        if (voiceWanted) mainHandler.postDelayed(voiceWatch, 2000);
        applyVoiceCapture();
        call.resolve();
    }

    private void applyVoiceCapture() {
        if (voiceExecutor.isShutdown()) return;
        voiceExecutor.execute(() -> {
            boolean enabled = voiceWanted && getPermissionState("microphone") == PermissionState.GRANTED;
            AudioDeviceInfo device = null;
            if (enabled) {
                Map<String, AudioDeviceInfo> inputs = voiceInputs();
                device = inputs.get(voiceDeviceId);
                // Padrão do sistema (ou a escolhida está desligada): a placa ligada, senão o microfone do aparelho.
                if (device == null) {
                    for (AudioDeviceInfo info : inputs.values()) {
                        if (device == null || device.getType() == AudioDeviceInfo.TYPE_BUILTIN_MIC) device = info;
                    }
                }
            }
            BronzeEngine.nativeSetVoiceCapture(enabled, device == null ? 0 : device.getId(),
                    device == null ? 1 : voiceInputChannels(device), voiceChannel);
        });
    }

    @PluginMethod
    public void setVoiceIsolation(PluginCall call) {
        BronzeEngine.nativeSetVoiceIsolation(Boolean.TRUE.equals(call.getBoolean("enabled", false)));
        call.resolve();
    }

    @PluginMethod
    public void setVocoder(PluginCall call) {
        int moduleIndex = call.getInt("moduleIndex", -1);
        if (moduleIndex < 0 || moduleIndex >= 8) {
            call.reject("Módulo inválido.");
            return;
        }
        JSArray patch = call.getArray("catPatch");
        float[] values = {
            call.getFloat("voice", 0f), call.getFloat("formant", 0f), call.getFloat("attack", 4f), call.getFloat("release", 28f),
            call.getFloat("consonants", 0.5f), call.getFloat("mix", 1f), call.getFloat("gate", -52f), call.getFloat("ensemble", 0.6f),
        };
        if (BronzeEngine.nativeSetVocoder(moduleIndex, call.getInt("bands", 32), call.getInt("carrier", 4),
                patch != null && patch.length() == 34 ? floatArray(patch, 34, Float.NaN) : null,
                call.getFloat("holdMs", 0f), call.getInt("options", 0), values)) call.resolve();
        else call.reject("O motor não pôde ligar o Vocoder.");
    }

    @PluginMethod
    public void removeVocoder(PluginCall call) {
        BronzeEngine.nativeRemoveVocoder(call.getInt("moduleIndex", -1));
        call.resolve();
    }

    @PluginMethod
    public void vocoderLevels(PluginCall call) {
        JSArray values = new JSArray();
        for (float value : BronzeEngine.nativeVocoderLevels(call.getInt("moduleIndex", -1))) values.put(Double.valueOf(finiteLevel(value)));
        JSObject result = new JSObject();
        result.put("values", values);
        call.resolve(result);
    }

    // ---- Microfone do CAM ------------------------------------------------------

    /** Pede a permissão do microfone (só na primeira vez) e lista as entradas: aparelho e placa. */
    @PluginMethod
    public void prepareMicCapture(PluginCall call) {
        if (getPermissionState("microphone") != PermissionState.GRANTED) {
            requestPermissionForAlias("microphone", call, "micCapturePermission");
            return;
        }
        resolveMicInputs(call);
    }

    @PermissionCallback
    private void micCapturePermission(PluginCall call) {
        if (getPermissionState("microphone") != PermissionState.GRANTED) {
            JSObject result = new JSObject();
            result.put("granted", false);
            result.put("inputs", new JSArray());
            call.resolve(result);
            return;
        }
        resolveMicInputs(call);
    }

    private void resolveMicInputs(PluginCall call) {
        JSObject result = new JSObject();
        result.put("granted", true);
        result.put("inputs", micCapture.inputs());
        call.resolve(result);
    }

    @PluginMethod
    public void startMicCapture(PluginCall call) {
        if (getPermissionState("microphone") != PermissionState.GRANTED) {
            call.reject("Sem acesso ao microfone.");
            return;
        }
        File target = new File(getContext().getCacheDir(), "bronze-cam-mic.wav");
        if (!micCapture.start(target, Boolean.TRUE.equals(call.getBoolean("external", false)))) {
            call.reject("Não foi possível abrir o microfone.");
            return;
        }
        call.resolve();
    }

    @PluginMethod
    public void stopMicCapture(PluginCall call) {
        JSObject result = micCapture.stop();
        call.resolve(result != null ? result : new JSObject());
    }

    @PluginMethod
    public void initialize(PluginCall call) {
        int bufferSize = Math.max(64, Math.min(512, call.getInt("bufferSize", 128)));
        currentBufferSize = bufferSize;
        currentSampleRate = call.getInt("sampleRate", currentSampleRate) == 44100 ? 44100 : 48000;
        if (!BronzeEngine.nativeStart(bufferSize, currentSampleRate)) {
            call.reject("Não foi possível iniciar o áudio nativo.");
            return;
        }
        finishOrganInitialization(call, true);
    }

    @PluginMethod
    public void setAudioOutputDevice(PluginCall call) {
        String requestedId = call.getString("deviceId", "");
        int deviceId = 0;
        if (requestedId != null && !requestedId.isBlank()) {
            try { deviceId = Integer.parseInt(requestedId); }
            catch (NumberFormatException error) { call.reject("Dispositivo de áudio inválido."); return; }
        }
        currentBufferSize = Math.max(64, Math.min(512, call.getInt("bufferSize", currentBufferSize)));
        currentSampleRate = call.getInt("sampleRate", currentSampleRate) == 44100 ? 44100 : 48000;
        int channels = Math.max(1, Math.min(32, call.getInt("channels", 2)));
        boolean preserveEngine = Boolean.TRUE.equals(call.getBoolean("preserveEngine", false));
        if (!BronzeEngine.nativeRestart(currentBufferSize, deviceId, channels, currentSampleRate, preserveEngine)) {
            call.reject("Não foi possível abrir o dispositivo de áudio selecionado.");
            return;
        }
        if (!preserveEngine) organVoicesLoaded = false;
        if (!preserveEngine) padBankLoaded = false;
        if (!preserveEngine) feltLoaded = false;
        finishOrganInitialization(call, false);
    }

    private void finishOrganInitialization(PluginCall call, boolean initializationResult) {
        organExecutor.execute(() -> {
            if (!organVoicesLoaded && !loadBundledOrganVoices()) {
                BronzeEngine.nativeStop();
                call.reject("Não foi possível carregar os bancos SF2 do Organ.");
                return;
            }
            organVoicesLoaded = true;
            if (!padBankLoaded && !loadBundledPadBanks()) {
                BronzeEngine.nativeStop();
                call.reject("Não foi possível carregar os bancos SF2 dos Pads.");
                return;
            }
            padBankLoaded = true;
            // Felt: sem o arquivo só o botão Felt fica mudo; o resto do motor segue normal.
            if (!feltLoaded) feltLoaded = loadBundledFelt();
            reconnectSelectedDevices();
            if (initializationResult) {
                JSObject result = new JSObject();
                result.put("ready", true);
                call.resolve(result);
            } else {
                call.resolve();
            }
        });
    }

    private boolean loadBundledOrganVoices() {
        File directory = new File(getContext().getFilesDir(), "hook-b3-v1");
        if (!directory.exists() && !directory.mkdirs()) return false;
        byte[] buffer = new byte[256 * 1024];
        for (int index = 0; index < 9; index += 1) {
            File destination = new File(directory, "drawbar-" + index + ".sf2");
            try (InputStream input = getContext().getAssets().open("hook-b3/" + destination.getName())) {
                long packagedLength = input.available();
                if (!destination.isFile() || destination.length() != packagedLength) {
                File temporary = new File(directory, destination.getName() + ".part");
                if (temporary.exists() && !temporary.delete()) return false;
                try (FileOutputStream output = new FileOutputStream(temporary)) {
                    int count;
                    while ((count = input.read(buffer)) >= 0) {
                        if (count > 0) output.write(buffer, 0, count);
                    }
                    output.getFD().sync();
                } catch (IOException error) {
                    temporary.delete();
                    return false;
                }
                if ((destination.exists() && !destination.delete()) || !temporary.renameTo(destination)) {
                    temporary.delete();
                    return false;
                }
                }
            } catch (IOException error) {
                return false;
            }
            if (!BronzeEngine.nativeLoadOrganVoice(index, destination.getAbsolutePath())) return false;
        }
        return true;
    }

    private boolean loadBundledFelt() {
        File directory = new File(getContext().getFilesDir(), "felt-v1");
        if (!directory.exists() && !directory.mkdirs()) return false;
        File destination = new File(directory, "Felt.sf2");
        if (!copyBundledSoundFont("felt/Felt.sf2", destination)) return false;
        // O Release Noise é opcional: o motor o carrega da mesma pasta do Felt; sem ele usa o barulho interno.
        copyBundledSoundFont("felt/ReleaseNoise.sf2", new File(directory, "ReleaseNoise.sf2"));
        return BronzeEngine.nativeLoadFeltSoundFont(destination.getAbsolutePath());
    }

    private boolean copyBundledSoundFont(String assetPath, File destination) {
        byte[] buffer = new byte[256 * 1024];
        try (InputStream input = getContext().getAssets().open(assetPath)) {
            long packagedLength = input.available();
            if (!destination.isFile() || destination.length() != packagedLength) {
                File temporary = new File(destination.getParentFile(), destination.getName() + ".part");
                if (temporary.exists() && !temporary.delete()) return false;
                try (FileOutputStream output = new FileOutputStream(temporary)) {
                    int count;
                    while ((count = input.read(buffer)) >= 0) {
                        if (count > 0) output.write(buffer, 0, count);
                    }
                    output.getFD().sync();
                } catch (IOException error) {
                    temporary.delete();
                    return false;
                }
                if ((destination.exists() && !destination.delete()) || !temporary.renameTo(destination)) {
                    temporary.delete();
                    return false;
                }
            }
            return true;
        } catch (IOException error) {
            return false;
        }
    }

    private boolean loadBundledPadBanks() {
        File directory = new File(getContext().getFilesDir(), "hook-pads-v2");
        if (!directory.exists() && !directory.mkdirs()) return false;
        for (int bankIndex = 0; bankIndex < 2; bankIndex++) {
            String fileName = "pads-" + (bankIndex + 1) + ".sf2";
            File destination = new File(directory, fileName);
            try (InputStream input = getContext().getAssets().open("pads/" + fileName)) {
                long packagedLength = input.available();
                if (!destination.isFile() || destination.length() != packagedLength) {
                    File temporary = new File(directory, fileName + ".part");
                    if (temporary.exists() && !temporary.delete()) return false;
                    try (FileOutputStream output = new FileOutputStream(temporary)) {
                        byte[] buffer = new byte[256 * 1024];
                        int count;
                        while ((count = input.read(buffer)) >= 0) {
                            if (count > 0) output.write(buffer, 0, count);
                        }
                        output.getFD().sync();
                    } catch (IOException error) {
                        temporary.delete();
                        return false;
                    }
                    if ((destination.exists() && !destination.delete()) || !temporary.renameTo(destination)) {
                        temporary.delete();
                        return false;
                    }
                }
            } catch (IOException error) {
                return false;
            }
            if (!BronzeEngine.nativeLoadPadBank(bankIndex, destination.getAbsolutePath())) return false;
        }
        return true;
    }

    @PluginMethod
    public void audioOutputStatus(PluginCall call) {
        boolean ready = BronzeEngine.nativeAudioOutputReady();
        JSObject result = new JSObject();
        result.put("ready", ready);
        result.put("failed", !ready);
        result.put("outputChannels", BronzeEngine.nativeOutputChannels());
        call.resolve(result);
    }

    @PluginMethod
    public void setMidiInputEnabled(PluginCall call) {
        BronzeEngine.nativeSetMidiInputEnabled(call.getBoolean("enabled", false));
        call.resolve();
    }

    private interface PlaylistFileAction {
        void run() throws IOException;
    }

    private void onPlaylistIO(PluginCall call, PlaylistFileAction action) {
        playlistExecutor.execute(() -> {
            try { action.run(); }
            catch (IOException | IllegalArgumentException error) { call.reject(error.getMessage(), error); }
        });
    }

    @PluginMethod
    public void beginTrackUpload(PluginCall call) {
        onPlaylistIO(call, () -> {
            boolean cached = playlistFiles.begin(call.getString("key"), call.getString("extension"),
                    call.getData().optLong("size", -1));
            call.resolve(new JSObject().put("cached", cached));
        });
    }

    @PluginMethod
    public void appendTrackChunk(PluginCall call) {
        onPlaylistIO(call, () -> {
            String chunk = call.getString("base64", "");
            playlistFiles.append(call.getString("key"), Base64.decode(chunk, Base64.DEFAULT));
            call.resolve();
        });
    }

    @PluginMethod
    public void finishTrackUpload(PluginCall call) {
        onPlaylistIO(call, () -> {
            playlistFiles.finish(call.getString("key"));
            call.resolve();
        });
    }

    @PluginMethod
    public void deleteTrackFile(PluginCall call) {
        onPlaylistIO(call, () -> {
            playlistFiles.delete(call.getString("key"), call.getString("extension"));
            call.resolve();
        });
    }

    // ---- Rec (tablet): WAV L/R 24-bit em files/bronze-recordings/rec-<uuid>.wav.
    private String activeRecording;
    private File recordingsDirectory() { return new File(getContext().getFilesDir(), "bronze-recordings"); }
    private File recordingFile(String id) throws IOException {
        if (id == null || !id.matches("rec-[0-9a-f-]{36}")) throw new IOException("Gravação inválida.");
        return new File(recordingsDirectory(), id + ".wav");
    }

    @PluginMethod
    public synchronized void startRecording(PluginCall call) {
        if (activeRecording != null && BronzeEngine.nativeIsRecording()) { call.reject("Já existe uma gravação ativa."); return; }
        try {
            File directory = recordingsDirectory();
            if (!directory.isDirectory() && !directory.mkdirs()) throw new IOException("Pasta das gravações indisponível.");
            String id = "rec-" + java.util.UUID.randomUUID();
            if (!BronzeEngine.nativeStartRecording(recordingFile(id).getAbsolutePath(), call.getInt("sources", 31))) {
                call.reject("Não foi possível iniciar a gravação."); return;
            }
            activeRecording = id;
            call.resolve(new JSObject().put("id", id));
        } catch (IOException error) { call.reject(error.getMessage(), error); }
    }

    @PluginMethod
    public synchronized void stopRecording(PluginCall call) {
        String id = activeRecording;
        activeRecording = null;
        double seconds = BronzeEngine.nativeStopRecording();
        JSObject result = new JSObject();
        try {
            File file = id == null ? null : recordingFile(id);
            long size = file != null && file.isFile() ? file.length() : 0;
            result.put("id", id).put("seconds", seconds).put("size", size);
            if (file != null && (seconds < 0 || size <= 44)) { file.delete(); result.put("size", 0); }
        } catch (IOException ignored) { result.put("size", 0); }
        call.resolve(result);
    }

    @PluginMethod
    public void recordingStatus(PluginCall call) {
        call.resolve(new JSObject().put("recording", BronzeEngine.nativeIsRecording()));
    }

    @PluginMethod
    public void deleteRecording(PluginCall call) {
        onPlaylistIO(call, () -> {
            Files.deleteIfExists(recordingFile(call.getString("id")).toPath());
            call.resolve();
        });
    }

    @PluginMethod
    public void exportRecording(PluginCall call) {
        try { recordingFile(call.getString("id")); }
        catch (IOException error) { call.reject(error.getMessage()); return; }
        boolean mp3 = "mp3".equals(call.getString("format"));
        String name = call.getString("fileName", "Rec");
        name = name.replaceAll("[\\\\/:*?\"<>|\\p{Cntrl}]", " ").replaceAll("\\s+", " ").trim();
        if (name.isEmpty()) name = "Rec";
        Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType(mp3 ? "audio/mpeg" : "audio/wav");
        intent.putExtra(Intent.EXTRA_TITLE, name + (mp3 ? ".mp3" : ".wav"));
        startActivityForResult(call, intent, "exportRecordingResult");
    }

    @ActivityCallback
    private void exportRecordingResult(PluginCall call, ActivityResult result) {
        if (call == null) return;
        Uri uri = result.getData() == null ? null : result.getData().getData();
        if (result.getResultCode() != Activity.RESULT_OK || uri == null) { call.resolve(new JSObject().put("saved", false)); return; }
        boolean mp3 = "mp3".equals(call.getString("format"));
        onPlaylistIO(call, () -> {
            File source = recordingFile(call.getString("id"));
            File encoded = mp3 ? new File(getContext().getCacheDir(), "rec-export-" + java.util.UUID.randomUUID() + ".mp3") : null;
            try {
                if (mp3 && !BronzeEngine.nativeEncodeMp3(source.getAbsolutePath(), encoded.getAbsolutePath()))
                    throw new IOException("Não foi possível gerar o MP3.");
                try (InputStream input = new java.io.FileInputStream(mp3 ? encoded : source);
                     OutputStream output = getContext().getContentResolver().openOutputStream(uri, "wt")) {
                    if (output == null) throw new IOException("Destino indisponível.");
                    byte[] buffer = new byte[1 << 16];
                    for (int read; (read = input.read(buffer)) > 0;) output.write(buffer, 0, read);
                }
                call.resolve(new JSObject().put("saved", true));
            } finally {
                if (encoded != null) encoded.delete();
            }
        });
    }

    // ---- CAM: o WebView monta o MP4 (vídeo da câmera + WAV do motor) e aqui só se grava.
    // Os pedaços chegam com a posição (o cabeçalho é corrigido no fim); pronto, vai para a galeria.
    private java.io.RandomAccessFile videoFile;
    private File videoTemp() { return new File(getContext().getCacheDir(), "bronze-cam.mp4"); }

    @PluginMethod
    public void readRecordingChunk(PluginCall call) {
        onPlaylistIO(call, () -> {
            File file = recordingFile(call.getString("id"));
            long size = file.length();
            long offset = Math.max(0, Math.min(size, call.getData().optLong("offset", 0)));
            int length = (int) Math.min(Math.min(call.getData().optLong("length", 0), 8L << 20), size - offset);
            byte[] buffer = new byte[Math.max(0, length)];
            try (java.io.RandomAccessFile input = new java.io.RandomAccessFile(file, "r")) {
                input.seek(offset);
                input.readFully(buffer);
            }
            call.resolve(new JSObject().put("base64", Base64.encodeToString(buffer, Base64.NO_WRAP)).put("size", size));
        });
    }

    @PluginMethod
    public void beginVideoSave(PluginCall call) {
        onPlaylistIO(call, () -> {
            if (videoFile != null) videoFile.close();
            File temp = videoTemp();
            temp.delete();
            videoFile = new java.io.RandomAccessFile(temp, "rw");
            call.resolve();
        });
    }

    @PluginMethod
    public void writeVideoChunk(PluginCall call) {
        onPlaylistIO(call, () -> {
            if (videoFile == null) throw new IOException("Nenhum vídeo sendo gravado.");
            byte[] bytes = Base64.decode(call.getString("base64", ""), Base64.DEFAULT);
            videoFile.seek(call.getData().optLong("position", 0));
            videoFile.write(bytes);
            call.resolve();
        });
    }

    @PluginMethod
    public void finishVideoSave(PluginCall call) {
        onPlaylistIO(call, () -> {
            if (videoFile == null) throw new IOException("Nenhum vídeo sendo gravado.");
            videoFile.close();
            videoFile = null;
            File temp = videoTemp();
            String name = call.getString("fileName", "Bronze Keys");
            name = name.replaceAll("\\.mp4$", "").replaceAll("[\\\\/:*?\"<>|\\p{Cntrl}]", " ").replaceAll("\\s+", " ").trim();
            if (name.isEmpty()) name = "Bronze Keys";
            android.content.ContentResolver resolver = getContext().getContentResolver();
            android.content.ContentValues values = new android.content.ContentValues();
            values.put(android.provider.MediaStore.Video.Media.DISPLAY_NAME, name + ".mp4");
            values.put(android.provider.MediaStore.Video.Media.MIME_TYPE, "video/mp4");
            values.put(android.provider.MediaStore.Video.Media.RELATIVE_PATH, android.os.Environment.DIRECTORY_MOVIES + "/Bronze Keys");
            values.put(android.provider.MediaStore.Video.Media.IS_PENDING, 1);
            Uri uri = resolver.insert(android.provider.MediaStore.Video.Media.getContentUri(android.provider.MediaStore.VOLUME_EXTERNAL_PRIMARY), values);
            if (uri == null) throw new IOException("Galeria indisponível.");
            try (InputStream input = new java.io.FileInputStream(temp); OutputStream output = resolver.openOutputStream(uri, "w")) {
                if (output == null) throw new IOException("Galeria indisponível.");
                byte[] buffer = new byte[1 << 16];
                for (int read; (read = input.read(buffer)) > 0;) output.write(buffer, 0, read);
            } catch (IOException error) {
                resolver.delete(uri, null, null);
                throw error;
            } finally {
                temp.delete();
            }
            values.clear();
            values.put(android.provider.MediaStore.Video.Media.IS_PENDING, 0);
            resolver.update(uri, values, null, null);
            call.resolve(new JSObject().put("saved", true));
        });
    }

    @PluginMethod
    public void discardVideoSave(PluginCall call) {
        onPlaylistIO(call, () -> {
            if (videoFile != null) videoFile.close();
            videoFile = null;
            videoTemp().delete();
            call.resolve();
        });
    }

    @PluginMethod
    public void loadTrack(PluginCall call) {
        onPlaylistIO(call, () -> {
            String trackKey = call.getString("key", "");
            File file = trackKey.startsWith("rec-") ? recordingFile(trackKey)
                : playlistFiles.file(call.getString("key"), call.getString("extension"));
            double duration = BronzeEngine.nativeLoadTrack(call.getInt("sourceId", 0), file.getAbsolutePath());
            if (duration <= 0) call.reject("Não foi possível ler a música.");
            else call.resolve(new JSObject().put("durationSeconds", duration));
        });
    }

    @PluginMethod
    public void controlTrack(PluginCall call) {
        boolean ok = BronzeEngine.nativeControlTrack(call.getInt("sourceId", 0), call.getString("action", ""),
                call.getData().optDouble("seconds", 0), call.getBoolean("loop", false),
                (float) call.getData().optDouble("playbackRate", 1), call.getBoolean("syncMetronome", false));
        if (ok) call.resolve();
        else call.reject("Música não carregada.", "track_not_loaded");
    }

    @PluginMethod
    public void trackStatus(PluginCall call) {
        double[] s = BronzeEngine.nativeTrackStatus();
        JSObject result = new JSObject();
        result.put("activeId", (int) s[0]);
        result.put("playing", s[1] != 0);
        result.put("ended", s[2] != 0);
        result.put("positionSeconds", s[3]);
        call.resolve(result);
    }

    @PluginMethod
    public void configureTrackOutput(PluginCall call) {
        if (BronzeEngine.nativeSetTrackOutput(call.getInt("channelStart", 0), call.getInt("channelCount", 2),
                (float) call.getData().optDouble("db", 0), call.getBoolean("enabled", true))) call.resolve();
        else call.reject("Motor de áudio indisponível.");
    }


    @PluginMethod
    public void commitPresetTransition(PluginCall call) {
        if (BronzeEngine.nativeCommitPresetTransition()) call.resolve();
        else call.reject("Não foi possível aplicar o novo preset.");
    }
    @PluginMethod
    public void beginPresetTransition(PluginCall call) {
        if (BronzeEngine.nativeBeginPresetTransition()) call.resolve();
        else call.reject("Não foi possível preparar o preset sem interromper as notas anteriores.");
    }

    // JSArray.put(double) lança JSONException (recusa NaN/infinito); como objeto
    // não lança, e um nível inválido vira silêncio em vez de quebrar o JSON.
    private static double finiteLevel(float value) {
        return Float.isNaN(value) || Float.isInfinite(value) ? 0.0 : value;
    }

    @PluginMethod
    public void moduleMeterLevels(PluginCall call) {
        JSArray levels = new JSArray();
        for (float peak : BronzeEngine.nativeModuleMeterLevels()) levels.put(Double.valueOf(finiteLevel(peak)));
        JSObject result = new JSObject();
        result.put("levels", levels);
        call.resolve(result);
    }

    @PluginMethod
    public void eqSpectrum(PluginCall call) {
        int moduleIndex = call.getInt("moduleIndex", -1);
        if (moduleIndex < 0 || moduleIndex >= 8) {
            call.reject("Módulo inválido.");
            return;
        }
        float[] levels = BronzeEngine.nativeEqSpectrum(moduleIndex);
        ByteBuffer packed = ByteBuffer.allocate(levels.length * Float.BYTES).order(ByteOrder.LITTLE_ENDIAN);
        packed.asFloatBuffer().put(levels);
        JSObject result = new JSObject();
        result.put("packed", Base64.encodeToString(packed.array(), Base64.NO_WRAP));
        call.resolve(result);
    }

    @PluginMethod
    public void moduleAnalysis(PluginCall call) {
        int moduleIndex = call.getInt("moduleIndex", -1);
        if (moduleIndex < 0 || moduleIndex >= 8) {
            call.reject("Módulo inválido.");
            return;
        }
        JSArray values = new JSArray();
        for (float value : BronzeEngine.nativeModuleAnalysis(moduleIndex)) values.put(Double.valueOf(finiteLevel(value)));
        JSObject result = new JSObject();
        result.put("values", values);
        call.resolve(result);
    }

    @PluginMethod
    public void listMidiDevices(PluginCall call) {
        // MIDI USB e MIDI virtual não podem depender da autorização de busca
        // Bluetooth. O sistema já expõe aqui somente endpoints disponíveis;
        // pedir BLUETOOTH_SCAN antes da enumeração fazia controladores com fio
        // desaparecerem quando essa permissão era negada.
        resolveMidiDevices(call);
    }

    @PluginMethod
    public void discoverBluetoothMidi(PluginCall call) {
        String permission = Build.VERSION.SDK_INT >= 31 ? "bluetoothMidi" : "legacyMidiDiscovery";
        if (getPermissionState(permission) == PermissionState.GRANTED) {
            showBluetoothMidi(call);
        } else {
            requestPermissionForAlias(permission, call, "bluetoothMidiPermission");
        }
    }

    @PermissionCallback
    private void bluetoothMidiPermission(PluginCall call) {
        String permission = Build.VERSION.SDK_INT >= 31 ? "bluetoothMidi" : "legacyMidiDiscovery";
        if (getPermissionState(permission) != PermissionState.GRANTED) {
            call.reject("Autorize a busca de dispositivos próximos para conectar MIDI Bluetooth.");
            return;
        }
        showBluetoothMidi(call);
    }

    private void showBluetoothMidi(PluginCall call) {
        mainHandler.post(() -> {
            if (bluetoothPicker == null) bluetoothPicker = new BluetoothMidiPicker(getActivity(), midiManager, mainHandler, this::notifyMidiDevicesChanged);
            bluetoothPicker.show(error -> { if (error == null) call.resolve(); else call.reject(error); });
        });
    }

    private static String midiDeviceId(MidiDeviceInfo info) {
        if (info.getType() == MidiDeviceInfo.TYPE_BLUETOOTH) {
            android.bluetooth.BluetoothDevice device = info.getProperties().getParcelable(MidiDeviceInfo.PROPERTY_BLUETOOTH_DEVICE);
            if (device != null) return "ble:" + device.getAddress();
        }
        return Integer.toString(info.getId());
    }

    private void resolveMidiDevices(PluginCall call) {
        JSArray devices = new JSArray();
        if (midiManager != null) {
            for (MidiDeviceInfo info : midiManager.getDevices()) {
                if (info.getOutputPortCount() <= 0) continue;
                JSObject device = new JSObject();
                device.put("id", midiDeviceId(info));
                device.put("name", midiDeviceName(info));
                devices.put(device);
            }
        }
        JSObject result = new JSObject();
        result.put("devices", devices);
        call.resolve(result);
    }

    @PluginMethod
    public void listAudioOutputDevices(PluginCall call) {
        JSArray devices = new JSArray();
        AudioManager manager = (AudioManager) getContext().getSystemService(Context.AUDIO_SERVICE);
        if (manager != null) {
            for (AudioDeviceInfo info : manager.getDevices(AudioManager.GET_DEVICES_OUTPUTS)) {
                // Telefonia, barramento, earpiece etc. aparecem como saída mas
                // não tocam música: escolhê-los deixava o app mudo.
                if (!isMusicOutput(info.getType())) continue;
                int channels = 0;
                for (int count : info.getChannelCounts()) channels = Math.max(channels, count);
                if (channels <= 0) channels = 2;
                JSObject device = new JSObject();
                device.put("id", Integer.toString(info.getId()));
                device.put("name", audioDeviceName(info));
                device.put("channels", Math.min(32, channels));
                devices.put(device);
            }
        }
        JSObject result = new JSObject();
        result.put("devices", devices);
        call.resolve(result);
    }

    // Paisagem dos dois lados, seguindo o sensor: dá para usar com a USB de
    // qualquer lado. O plugin de orientação só trava uma paisagem.
    // "free": câmera aberta, gira também para a vertical. "locked": gravando, fica como está.
    @PluginMethod
    public void lockOrientation(PluginCall call) {
        final String mode = call.getString("mode", "portrait");
        final int orientation;
        if ("landscape".equals(mode)) orientation = ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE;
        else if ("free".equals(mode)) orientation = ActivityInfo.SCREEN_ORIENTATION_SENSOR;
        else if ("locked".equals(mode)) orientation = ActivityInfo.SCREEN_ORIENTATION_LOCKED;
        else orientation = ActivityInfo.SCREEN_ORIENTATION_PORTRAIT;
        getActivity().runOnUiThread(() -> {
            getActivity().setRequestedOrientation(orientation);
            call.resolve();
        });
    }

    // Lê o recorte físico real, sem deduzir pelo ângulo. Alguns aparelhos
    // informam safe-area dos dois lados, embora o notch exista em apenas um.
    @PluginMethod
    public void displayCutoutSide(PluginCall call) {
        getActivity().runOnUiThread(() -> {
            String side = "none";
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
                View decor = getActivity().getWindow().getDecorView();
                WindowInsets insets = decor.getRootWindowInsets();
                DisplayCutout cutout = insets == null ? null : insets.getDisplayCutout();
                if (cutout != null && !cutout.getBoundingRects().isEmpty()) {
                    Rect largest = null;
                    long largestArea = -1;
                    for (Rect bounds : cutout.getBoundingRects()) {
                        long area = (long) bounds.width() * (long) bounds.height();
                        if (area > largestArea) {
                            largestArea = area;
                            largest = bounds;
                        }
                    }
                    if (largest != null) {
                        int width = Math.max(1, decor.getWidth());
                        int height = Math.max(1, decor.getHeight());
                        int leftDistance = Math.max(0, largest.left);
                        int rightDistance = Math.max(0, width - largest.right);
                        int topDistance = Math.max(0, largest.top);
                        int bottomDistance = Math.max(0, height - largest.bottom);
                        int nearest = Math.min(Math.min(leftDistance, rightDistance), Math.min(topDistance, bottomDistance));
                        if (nearest == leftDistance) side = "left";
                        else if (nearest == rightDistance) side = "right";
                        else if (nearest == topDistance) side = "top";
                    }
                }
            }
            JSObject result = new JSObject();
            result.put("side", side);
            call.resolve(result);
        });
    }

    // RAM do app (PSS, inclui a memória nativa dos SF2) contra a RAM do aparelho.
    @PluginMethod
    public void memoryUsage(PluginCall call) {
        memoryExecutor.execute(() -> {
            // RAM do aparelho inteiro, não só a do app: o que o Android informa
            // como disponível já desconta o cache que ele devolve sozinho.
            long used = 0;
            long total = 0;
            ActivityManager activityManager = (ActivityManager) getContext().getSystemService(Context.ACTIVITY_SERVICE);
            if (activityManager != null) {
                ActivityManager.MemoryInfo memory = new ActivityManager.MemoryInfo();
                activityManager.getMemoryInfo(memory);
                total = memory.totalMem;
                used = Math.max(0, memory.totalMem - memory.availMem);
            }
            JSObject result = new JSObject();
            result.put("usedBytes", used);
            result.put("limitBytes", total);
            result.put("percent", total > 0 ? Math.min(100.0, used * 100.0 / total) : 0.0);
            call.resolve(result);
        });
    }

    @PluginMethod
    public void audioRouteLog(PluginCall call) {
        JSObject result = new JSObject();
        result.put("current", BronzeEngine.nativeAudioDiagnostics());
        JSArray events = new JSArray();
        synchronized (audioRouteEvents) {
            for (String event : audioRouteEvents) events.put(event);
        }
        result.put("events", events);
        call.resolve(result);
    }

    private void recordAudioRouteEvent(String text) {
        String time = new SimpleDateFormat("HH:mm:ss", Locale.US).format(new Date());
        synchronized (audioRouteEvents) {
            audioRouteEvents.add(time + " " + text);
            while (audioRouteEvents.size() > 12) audioRouteEvents.remove(0);
        }
    }

    private static boolean isMusicOutput(int type) {
        switch (type) {
            case AudioDeviceInfo.TYPE_BUILTIN_SPEAKER:
            case AudioDeviceInfo.TYPE_WIRED_HEADSET:
            case AudioDeviceInfo.TYPE_WIRED_HEADPHONES:
            case AudioDeviceInfo.TYPE_USB_DEVICE:
            case AudioDeviceInfo.TYPE_USB_HEADSET:
            case AudioDeviceInfo.TYPE_USB_ACCESSORY:
            case AudioDeviceInfo.TYPE_BLUETOOTH_A2DP:
            case AudioDeviceInfo.TYPE_BLE_HEADSET:
            case AudioDeviceInfo.TYPE_BLE_SPEAKER:
            case AudioDeviceInfo.TYPE_HDMI:
            case AudioDeviceInfo.TYPE_LINE_ANALOG:
            case AudioDeviceInfo.TYPE_LINE_DIGITAL:
            case AudioDeviceInfo.TYPE_AUX_LINE:
            case AudioDeviceInfo.TYPE_DOCK:
                return true;
            default:
                return false;
        }
    }

    private static String audioDeviceName(AudioDeviceInfo info) {
        CharSequence productName = info.getProductName();
        String product = productName == null ? "" : productName.toString().trim();
        switch (info.getType()) {
            // O alto-falante vem com o nome do modelo do celular, que confunde.
            case AudioDeviceInfo.TYPE_BUILTIN_SPEAKER: return "Alto-falante";
            case AudioDeviceInfo.TYPE_WIRED_HEADSET:
            case AudioDeviceInfo.TYPE_WIRED_HEADPHONES: return "Fone com fio";
            default: return product.isEmpty() ? "Saída de áudio" : product;
        }
    }

    private static String describeAudioDevice(AudioDeviceInfo info) {
        int channels = 0;
        for (int count : info.getChannelCounts()) channels = Math.max(channels, count);
        return audioDeviceName(info) + " [id " + info.getId() + ", tipo " + info.getType() + ", " + channels + "ch]";
    }

    @PluginMethod
    public void setMidiInputs(PluginCall call) {
        JSArray ids = call.getArray("deviceIds", new JSArray());
        String[] next = new String[MIDI_SLOT_COUNT];
        for (int index = 0; index < MIDI_SLOT_COUNT && index < ids.length(); index++) {
            try {
                String id = ids.getString(index);
                next[index] = id == null || id.isBlank() ? null : id;
            } catch (Exception ignored) {
                next[index] = null;
            }
        }
        selectedDeviceIds = next;
        reconnectSelectedDevices();
        call.resolve();
    }

    @PluginMethod
    public void performHaptic(PluginCall call) {
        final String strength = call.getString("strength", "light");
        getActivity().runOnUiThread(() -> {
            int feedback = "medium".equals(strength)
                ? HapticFeedbackConstants.LONG_PRESS
                : HapticFeedbackConstants.CLOCK_TICK;
            getActivity().getWindow().getDecorView().performHapticFeedback(feedback);
            call.resolve();
        });
    }

    private OutputStream backupOutput;
    private String backupToken;
    private boolean choosingBackup;

    @PluginMethod
    public synchronized void beginBackupZip(PluginCall call) {
        if (choosingBackup || backupOutput != null) { call.reject("Uma exportação já está em andamento."); return; }
        choosingBackup = true;
        Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("application/zip");
        // Backup completo, ou "Preset …"/"Banco …" do Export preset/banco.
        intent.putExtra(Intent.EXTRA_TITLE, safeZipFileName(call.getString("fileName", "Bronze Keys.zip")));
        startActivityForResult(call, intent, "beginBackupZipResult");
    }

    @ActivityCallback
    private synchronized void beginBackupZipResult(PluginCall call, ActivityResult result) {
        choosingBackup = false;
        if (call == null) return;
        JSObject response = new JSObject();
        Uri uri = result.getData() == null ? null : result.getData().getData();
        if (result.getResultCode() != Activity.RESULT_OK || uri == null) { call.resolve(response); return; }
        try {
            backupOutput = getContext().getContentResolver().openOutputStream(uri, "wt");
            if (backupOutput == null) throw new IOException("Destino indisponível.");
            backupToken = java.util.UUID.randomUUID().toString();
            response.put("token", backupToken);
            call.resolve(response);
        } catch (IOException | SecurityException error) { call.reject("Não foi possível abrir o destino do backup.", error); }
    }

    @PluginMethod
    public synchronized void appendBackupZip(PluginCall call) {
        if (backupToken == null || !backupToken.equals(call.getString("token"))) { call.reject("Exportação encerrada."); return; }
        String data = call.getString("base64");
        try {
            if (data == null || data.length() > 400000) throw new IOException("Bloco de backup inválido.");
            backupOutput.write(Base64.decode(data, Base64.DEFAULT));
            call.resolve();
        } catch (IOException | IllegalArgumentException error) {
            try { closeBackupOutput(); } catch (IOException ignored) {}
            call.reject("Falha na gravação do ZIP.", error);
        }
    }

    @PluginMethod
    public synchronized void finishBackupZip(PluginCall call) {
        if (backupToken == null || !backupToken.equals(call.getString("token"))) { call.reject("Exportação encerrada."); return; }
        try { closeBackupOutput(); call.resolve(); }
        catch (IOException error) { call.reject("Não foi possível concluir o backup.", error); }
    }

    private synchronized void closeBackupOutput() throws IOException {
        OutputStream stream = backupOutput;
        backupOutput = null;
        backupToken = null;
        if (stream != null) stream.close();
    }

    @PluginMethod
    public void saveBackup(PluginCall call) {
        String content = call.getString("content");
        if (content == null || content.isEmpty()
                || content.getBytes(StandardCharsets.UTF_8).length > 16 * 1024 * 1024) {
            call.reject("O arquivo de backup é inválido ou muito grande.");
            return;
        }
        String fileName = safeBackupFileName(call.getString("fileName", "Bronze Keys Backup.json"));
        Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("application/json");
        intent.putExtra(Intent.EXTRA_TITLE, fileName);
        startActivityForResult(call, intent, "saveBackupResult");
    }

    @ActivityCallback
    private void saveBackupResult(PluginCall call, ActivityResult result) {
        if (call == null) return;
        JSObject response = new JSObject();
        if (result.getResultCode() != Activity.RESULT_OK || result.getData() == null) {
            response.put("saved", false);
            call.resolve(response);
            return;
        }
        Uri uri = result.getData().getData();
        String content = call.getString("content");
        if (uri == null || content == null) {
            call.reject("O destino do backup é inválido.");
            return;
        }
        try (OutputStream output = getContext().getContentResolver().openOutputStream(uri, "wt")) {
            if (output == null) throw new IOException("Não foi possível abrir o arquivo selecionado.");
            output.write(content.getBytes(StandardCharsets.UTF_8));
            output.flush();
            response.put("saved", true);
            call.resolve(response);
        } catch (IOException error) {
            call.reject("Não foi possível salvar o backup.", error);
        }
    }

    private static String safeZipFileName(String value) {
        String name = value == null ? "" : value.trim().replaceAll("(?i)\\.zip$", "");
        name = name.replaceAll("[\\\\/:*?\"<>|\\p{Cntrl}]", " ").replaceAll("\\s+", " ").trim();
        if (name.length() > 80) name = name.substring(0, 80).trim();
        return (name.isEmpty() ? "Bronze Keys" : name) + ".zip";
    }

    private static String safeBackupFileName(String value) {
        String name = value == null ? "" : value.trim().replaceAll("(?i)\\.json$", "");
        name = name.replaceAll("[^A-Za-z0-9 _-]", "-").replaceAll("^[ _-]+|[ _-]+$", "");
        return (name.isEmpty() ? "Bronze Keys Backup" : name) + ".json";
    }

    @PluginMethod
    public void configureModule(PluginCall call) {
        int moduleIndex = call.getInt("moduleIndex", -1);
        if (moduleIndex < 0 || moduleIndex >= MODULE_COUNT) {
            call.reject("Módulo inválido.");
            return;
        }
        int requestedInputSlot = call.getInt("inputSlot", ALL_MIDI_INPUTS);
        int inputSlot = requestedInputSlot >= 0 && requestedInputSlot < ROUTABLE_MIDI_INPUT_COUNT
            ? requestedInputSlot
            : ALL_MIDI_INPUTS;
        boolean ok = BronzeEngine.nativeConfigureModule(
            moduleIndex,
            call.getBoolean("enabled", true),
            inputSlot,
            Math.max(0, Math.min(127, call.getInt("lowNote", 0))),
            Math.max(0, Math.min(127, call.getInt("highNote", 127))),
            Math.max(-3, Math.min(3, call.getInt("octave", 0))),
            call.getBoolean("sustain", true),
            call.getBoolean("modulation", true),
            call.getBoolean("gmDrumHiHatChoke", false),
            call.getInt("drumZeroReleaseMask0", 0),
            call.getInt("drumZeroReleaseMask1", 0),
            call.getInt("drumZeroReleaseMask2", 0),
            call.getInt("drumZeroReleaseMask3", 0),
            call.getFloat("volumeDb", 0.0f),
            Math.max(1, Math.min(128, call.getInt("polyphony", 128))),
            Math.max(0, Math.min(127, call.getInt("velocityCurve0", 0))),
            Math.max(0, Math.min(127, call.getInt("velocityCurve1", 32))),
            Math.max(0, Math.min(127, call.getInt("velocityCurve2", 64))),
            Math.max(0, Math.min(127, call.getInt("velocityCurve3", 96))),
            Math.max(0, Math.min(127, call.getInt("velocityCurve4", 127))),
            call.getBoolean("noVelocitySensitivity", false),
            call.getBoolean("mono", false),
            call.getBoolean("legato", false),
            Math.max(0, Math.min(31, call.getInt("outputChannelStart", 0))),
            call.getInt("outputChannelCount", 2) == 1 ? 1 : 2,
            call.getBoolean("outputDualMono", false),
            // BEND do módulo (segurar o MOD): ligado por padrão.
            call.getBoolean("pitchBend", true)
        );
        if (ok) call.resolve();
        else call.reject("O motor ainda não foi inicializado.");
    }

    @PluginMethod
    public void configureOrgan(PluginCall call) {
        JSArray drawbars = call.getArray("drawbars", new JSArray());
        if (drawbars.length() != 9) {
            call.reject("A configuração do Organ precisa ter nove drawbars.");
            return;
        }
        for (int index = 0; index < 9; index += 1) {
            BronzeEngine.nativeSetOrganDrawbarPosition(index, Math.max(0, Math.min(8, drawbars.optInt(index, 0))));
        }
        // Bronze B3 de dois manuais: o Lower vem todo fechado e os dois seguem o dispositivo do módulo.
        JSArray lower = call.getArray("lowerDrawbars", new JSArray());
        for (int index = 0; index < 9; index += 1) {
            int position = lower.length() == 9 ? lower.optInt(index, 0) : 0;
            BronzeEngine.nativeSetOrganLowerDrawbarPosition(index, Math.max(0, Math.min(8, position)));
        }
        BronzeEngine.nativeSetOrganManualInputs(call.getInt("upperInput", -2), call.getInt("lowerInput", -2));
        call.resolve();
    }

    @PluginMethod
    public void setModuleGain(PluginCall call) {
        int moduleIndex = call.getInt("moduleIndex", -1);
        if (moduleIndex < 0 || moduleIndex >= MODULE_COUNT) {
            call.reject("Módulo inválido.");
            return;
        }
        if (BronzeEngine.nativeSetModuleGain(moduleIndex, call.getFloat("db", 0.0f))) call.resolve();
        else call.reject("O motor ainda não foi inicializado.");
    }

    @PluginMethod
    public void configureModuleEffects(PluginCall call) {
        int moduleIndex = call.getInt("moduleIndex", -1);
        if (moduleIndex < 0 || moduleIndex >= MODULE_COUNT) {
            call.reject("Módulo inválido.");
            return;
        }
        boolean ok = BronzeEngine.nativeConfigureModuleEffects(
            moduleIndex,
            call.getFloat("cutoffHz", 20000.0f),
            new int[] {
                call.getInt("cutoffVelocity0", 127), call.getInt("cutoffVelocity1", 127),
                call.getInt("cutoffVelocity2", 127), call.getInt("cutoffVelocity3", 127),
                call.getInt("cutoffVelocity4", 127)
            },
            call.getInt("cutoffFilterType", 0),
            call.getBoolean("cutoffEnvelopeEnabled", false),
            call.getFloat("cutoffEnvelopeAttackMs", 5.0f),
            call.getFloat("cutoffEnvelopeDecayMs", 200.0f),
            call.getFloat("cutoffEnvelopeSustain", 1.0f),
            call.getFloat("cutoffEnvelopeReleaseMs", 200.0f),
            call.getFloat("cutoffEnvelopeDepthOctaves", 4.0f),
            intArray(call.getArray("eqTypes", new JSArray()), 5, 2),
            floatArray(call.getArray("eqFrequencies", new JSArray()), 5, 1000.0f),
            floatArray(call.getArray("eqGains", new JSArray()), 5, 0.0f),
            floatArray(call.getArray("eqQualities", new JSArray()), 5, 0.7071f),
            intArray(call.getArray("eqCutStages", new JSArray()), 5, 1),
            call.getFloat("compressorThresholdDb", -18.0f),
            call.getFloat("compressorRatio", 4.0f),
            call.getFloat("compressorAttackMs", 10.0f),
            call.getFloat("compressorReleaseMs", 160.0f),
            call.getFloat("compressorGainDb", 0.0f),
            call.getFloat("compressorMix", 0.0f),
            call.getBoolean("delaySync", false),
            call.getFloat("delayMs", 500.0f),
            call.getFloat("delayBeatMultiplier", 1.0f),
            call.getFloat("delayFeedback", 0.35f),
            call.getFloat("delayMix", 0.0f),
            call.getFloat("reverbDecay", 0.5f),
            call.getFloat("reverbDampen", 0.5f),
            call.getFloat("reverbMod", 0.0f),
            call.getFloat("reverbLowCut", 20.0f),
            call.getFloat("reverbSize", 0.6f),
            call.getFloat("reverbMix", 0.0f),
            call.getInt("reverbImpulse", 0),
            call.getBoolean("rotaryEnabled", false),
            call.getInt("rotarySpeed", 1),
            call.getFloat("rotarySlowHz", 0.8f),
            call.getFloat("rotaryFastHz", 6.4f),
            call.getFloat("rotaryRampSeconds", 1.2f),
            call.getFloat("rotaryDepth", 0.7f),
            call.getFloat("rotaryMix", 1.0f),
            call.getBoolean("rotaryModulationEnabled", false),
            call.getBoolean("rotaryCabinetEnabled", true),
            call.getBoolean("chorusEnabled", false),
            call.getFloat("chorusRateHz", 0.6f),
            call.getFloat("chorusDepth", 0.5f),
            call.getFloat("chorusMix", 0.35f),
            call.getBoolean("loFiEnabled", false),
            call.getFloat("loFiBitDepth", 0.25f),
            call.getFloat("loFiSampleRateHz", 1.0f),
            call.getFloat("loFiMix", 1.0f),
            call.getBoolean("loFiVinylEnabled", true),
            call.getFloat("loFiNoise", -24.0f),
            call.getBoolean("autoFaderEnabled", false),
            call.getFloat("autoFaderBeats", 4.0f),
            call.getFloat("autoFaderDepthDb", 6.0f),
            call.getFloat("inputGainDb", 0.0f)
        );
        // Limiter/Clipper do Gain (-0.1 dBFS) chega pelo seu próprio comando.
        // O limiter -0.1 dBFS do Gain fica sempre ligado, menos no Órgão (módulo 6),
        // que trabalha com sinal quente antes do fader.
        ok = ok && BronzeEngine.nativeConfigureGainLimiter(moduleIndex, moduleIndex != 6);
        // Wah, Phaser e Amp têm comando próprio no motor (o resto do módulo os preserva).
        ok = ok && BronzeEngine.nativeConfigureStompEffects(moduleIndex,
            call.getBoolean("wahEnabled", false), new float[] {
                call.getFloat("wahRateHz", 1.5f), call.getFloat("wahDepth", 0.7f),
                call.getFloat("wahResonance", 0.6f), call.getFloat("wahEnvelope", 0.0f),
                call.getFloat("wahMix", 1.0f)},
            call.getBoolean("phaserEnabled", false), new float[] {
                call.getFloat("phaserRateHz", 0.4f), call.getFloat("phaserDepth", 0.7f),
                call.getFloat("phaserFeedback", 0.5f), call.getFloat("phaserMix", 0.5f)},
            call.getBoolean("ampEnabled", false), new float[] {
                call.getFloat("ampDrive", 0.35f), call.getFloat("ampTone", 0.5f),
                call.getFloat("ampLevelDb", 0.0f), call.getFloat("ampMix", 1.0f)});
        if (ok) call.resolve();
        else call.reject("O motor ainda não foi inicializado.");
    }

    @PluginMethod
    public void configureModuleEnvelope(PluginCall call) {
        boolean ok = BronzeEngine.nativeConfigureModuleEnvelope(
            call.getInt("moduleIndex", -1),
            call.getFloat("attackMs", 0.0f),
            call.getFloat("holdMs", 15000.0f),
            call.getFloat("decayMs", 25000.0f),
            call.getFloat("releaseMs", 300.0f),
            call.getFloat("glideMs", 0.0f),
            call.getFloat("sustainDb", 0.0f)
        );
        if (ok) call.resolve();
        else call.reject("O motor ainda não foi inicializado.");
    }

    // Tuner, Trs e Low Cut dos módulos 1-4 (envelope e botões Oct/Trs).
    @PluginMethod
    public void configureModulePitch(PluginCall call) {
        int moduleIndex = call.getInt("moduleIndex", -1);
        if (moduleIndex < 0 || moduleIndex >= 8) {
            call.reject("Módulo inválido.");
            return;
        }
        if (BronzeEngine.nativeConfigureModulePitch(
                moduleIndex, call.getFloat("tuning", 0.0f), call.getInt("transpose", 0),
                call.getFloat("lowCutHz", 20.0f))) call.resolve();
        else call.reject("O motor ainda não foi inicializado.");
    }

    // Amp: % do amplificador que segue o velocity e a curva dele (5 alturas).
    @PluginMethod
    public void configureModuleAmp(PluginCall call) {
        int moduleIndex = call.getInt("moduleIndex", -1);
        JSArray curve = call.getArray("curve", new JSArray());
        if (moduleIndex < 0 || moduleIndex >= 8 || curve.length() != 5) {
            call.reject("Configuração do Amp inválida.");
            return;
        }
        int[] points = new int[5];
        for (int index = 0; index < 5; index += 1) points[index] = Math.max(0, Math.min(127, curve.optInt(index, index * 32)));
        if (BronzeEngine.nativeConfigureModuleAmp(
                moduleIndex, Math.max(0.0f, Math.min(100.0f, call.getFloat("depth", 50.0f))), points)) call.resolve();
        else call.reject("O motor ainda não foi inicializado.");
    }

    // Pontos livres das curvas de velocity e do Amp: as cinco posições de entrada de cada uma.
    @PluginMethod
    public void configureModuleVelocityInputs(PluginCall call) {
        int moduleIndex = call.getInt("moduleIndex", -1);
        JSArray velocity = call.getArray("velocity", new JSArray());
        JSArray amp = call.getArray("amp", new JSArray());
        if (moduleIndex < 0 || moduleIndex >= 8 || velocity.length() != 5 || amp.length() != 5) {
            call.reject("Pontos da curva inválidos.");
            return;
        }
        int[] velocityInputs = new int[5];
        int[] ampInputs = new int[5];
        for (int index = 0; index < 5; index += 1) {
            int grid = index == 4 ? 127 : index * 32;
            velocityInputs[index] = Math.max(0, Math.min(127, velocity.optInt(index, grid)));
            ampInputs[index] = Math.max(0, Math.min(127, amp.optInt(index, grid)));
        }
        if (BronzeEngine.nativeConfigureModuleVelocityInputs(moduleIndex, velocityInputs, ampInputs)) call.resolve();
        else call.reject("O motor ainda não foi inicializado.");
    }

    @PluginMethod
    public void configureModuleNoise(PluginCall call) {
        int moduleIndex = call.getInt("moduleIndex", -1);
        if (moduleIndex < 0 || moduleIndex >= 8) {
            call.reject("Módulo inválido.");
            return;
        }
        if (BronzeEngine.nativeConfigureModuleNoise(
                moduleIndex, call.getBoolean("pedal", false), call.getFloat("pedalDb", -14.0f),
                call.getBoolean("release", false), call.getFloat("releaseDb", -29.0f),
                call.getBoolean("felt", false), call.getFloat("feltDb", -10.0f),
                call.getInt("sameKeyMode", 0), call.getBoolean("rePedaling", true))) call.resolve();
        else call.reject("O motor ainda não foi inicializado.");
    }

    @PluginMethod
    public void configureModuleModulation(PluginCall call) {
        int moduleIndex = call.getInt("moduleIndex", -1);
        if (moduleIndex < 0 || moduleIndex >= 8) {
            call.reject("Módulo inválido.");
            return;
        }
        // mode: 0 User, 1 LFO de pitch, 2 Tremolo.
        if (BronzeEngine.nativeConfigureModuleModulation(
                moduleIndex, call.getInt("mode", 1), call.getFloat("rateHz", 6.85f),
                call.getFloat("intensity", 1.0f))) call.resolve();
        else call.reject("O motor ainda não foi inicializado.");
    }

    @PluginMethod
    public void configureVelocityLimits(PluginCall call) {
        int moduleIndex = call.getInt("moduleIndex", -1);
        if (moduleIndex < 0 || moduleIndex >= 8) {
            call.reject("Módulo inválido.");
            return;
        }
        if (BronzeEngine.nativeConfigureVelocityLimits(
                moduleIndex,
                Math.max(0, Math.min(127, call.getInt("ignoreAbove", 127))),
                Math.max(0, Math.min(127, call.getInt("ceiling", 127))),
                Math.max(0, Math.min(127, call.getInt("oscillator1Limit", 127))),
                Math.max(0, Math.min(127, call.getInt("oscillator2Limit", 127))),
                Math.max(0, Math.min(127, call.getInt("oscillator3Limit", 127))),
                Math.max(0, Math.min(127, call.getInt("ignoreBelow", 0))))) call.resolve();
        else call.reject("O motor ainda não foi inicializado.");
    }

    @PluginMethod
    public void configureGlide(PluginCall call) {
        int moduleIndex = call.getInt("moduleIndex", -1);
        if (moduleIndex < 0 || moduleIndex >= 8) {
            call.reject("Módulo inválido.");
            return;
        }
        if (BronzeEngine.nativeConfigureGlide(
                moduleIndex,
                Boolean.TRUE.equals(call.getBoolean("portamento", false)),
                Boolean.TRUE.equals(call.getBoolean("velocityGateEnabled", false)),
                Boolean.TRUE.equals(call.getBoolean("velocityGateInverted", false)),
                Math.max(0, Math.min(127, call.getInt("velocityThreshold", 64))))) call.resolve();
        else call.reject("O motor ainda não foi inicializado.");
    }

    @PluginMethod
    public void configureSynth(PluginCall call) {
        JSArray patch = call.getArray("catPatch");
        if (patch == null || patch.length() != 34) {
            call.reject("Patch Bronze Synth inválido.");
            return;
        }
        // options: bits 0-2 desligam OSC 1-3, bit 3 liga o Glide Auto (igual ao Swift).
        Integer options = call.getInt("options", 0);
        if (BronzeEngine.nativeConfigureSynthOptions(floatArray(patch, 34, Float.NaN), call.getFloat("holdMs", 0f),
                options == null ? 0 : options)) call.resolve();
        else call.reject("O motor não pôde aplicar o patch do Bronze Synth.");
    }

    @PluginMethod
    public void sendMidi(PluginCall call) {
        boolean ok = BronzeEngine.nativeSendMidi(
            Math.max(0, Math.min(LAST_MIDI_INPUT, call.getInt("inputSlot", 0))),
            call.getInt("status", 0),
            call.getInt("data1", 0),
            call.getInt("data2", 0),
            0L
        );
        if (ok) call.resolve();
        else call.reject("A fila MIDI não está disponível.");
    }

    @PluginMethod
    public void setPadNote(PluginCall call) {
        int note = call.getInt("note", -1);
        if (note < 60 || note > 71) {
            call.reject("A nota do Pad 1 precisa estar entre C3 e B3.");
            return;
        }
        int bankIndex = call.getInt("bankIndex", -1);
        if (bankIndex < 0 || bankIndex > 1) {
            call.reject("Banco de Pads inválido.");
            return;
        }
        if (BronzeEngine.nativeSetPadNote(bankIndex, note, call.getBoolean("enabled", false),
                Math.max(1, Math.min(127, call.getInt("velocity", 127))))) call.resolve();
        else call.reject("A fila de áudio dos Pads está ocupada.");
    }

    @PluginMethod
    public void configurePadOutput(PluginCall call) {
        if (BronzeEngine.nativeSetPadOutput(
                call.getFloat("db", 0.0f), call.getBoolean("enabled", true),
                call.getInt("channelStart", 0), call.getInt("channelCount", 2),
                Math.max(20.0f, Math.min(20000.0f, call.getFloat("lowCutHz", 20.0f))),
                Math.max(20.0f, Math.min(20000.0f, call.getFloat("highCutHz", 20000.0f))))) call.resolve();
        else call.reject("O motor ainda não foi inicializado.");
    }

    @PluginMethod
    public void setTempo(PluginCall call) {
        if (BronzeEngine.nativeSetTempo(call.getFloat("bpm", 120.0f))) call.resolve();
        else call.reject("O motor ainda não foi inicializado.");
    }

    @PluginMethod
    public void setGlobalTranspose(PluginCall call) {
        if (BronzeEngine.nativeSetGlobalTranspose(call.getInt("semitones", 0))) call.resolve();
        else call.reject("O motor ainda não foi inicializado.");
    }

    @PluginMethod
    public void setMetronomeOutput(PluginCall call) {
        boolean ok = BronzeEngine.nativeSetMetronomeOutput(
            Math.max(0, Math.min(31, call.getInt("channelStart", 0))),
            call.getInt("channelCount", 2) == 1 ? 1 : 2
        );
        if (ok) call.resolve();
        else call.reject("O motor ainda não foi inicializado.");
    }

    @PluginMethod
    public void configureMetronome(PluginCall call) {
        int denominator = call.getInt("timeSignatureDenominator", 4);
        if (denominator < 1 || denominator > 16) denominator = 4;
        boolean ok = BronzeEngine.nativeConfigureMetronome(
            call.getBoolean("enabled", false),
            call.getFloat("bpm", 120.0f),
            Math.max(0.0f, Math.min(1.0f, call.getFloat("volume", 1.0f))),
            Math.max(1, Math.min(5, call.getInt("clickSound", 1))),
            call.getBoolean("accentEnabled", false),
            call.getBoolean("doubleTimeEnabled", false),
            Math.max(1, Math.min(16, call.getInt("timeSignatureNumerator", 4))),
            denominator,
            call.getBoolean("restart", false)
        );
        if (ok) call.resolve();
        else call.reject("O motor ainda não foi inicializado.");
    }

    @PluginMethod
    public void setOutputGain(PluginCall call) {
        if (BronzeEngine.nativeSetOutputGain(
                call.getFloat("db", 0.0f), call.getBoolean("enabled", true),
                call.getInt("channelStart", 0), call.getInt("channelCount", 2))) call.resolve();
        else call.reject("O motor ainda não foi inicializado.");
    }

    @PluginMethod
    public void setBlockedNotes(PluginCall call) {
        JSArray list = call.getArray("notes", new JSArray());
        int count = list.length();
        String[] inputIds = new String[count];
        int[] channels = new int[count];
        int[] notes = new int[count];
        for (int i = 0; i < count; i++) {
            org.json.JSONObject item = list.optJSONObject(i);
            if (item == null) { notes[i] = -1; continue; }
            inputIds[i] = item.isNull("inputId") ? null : item.optString("inputId", null);
            channels[i] = item.optInt("channel", 0);
            notes[i] = item.optInt("note", -1);
        }
        blockedNotes = new BlockedNotes(call.getBoolean("learning", false), inputIds, channels, notes);
        call.resolve();
    }

    @PluginMethod
    public void setCompatibilityMode(PluginCall call) {
        compatibilityMode = call.getBoolean("enabled", false);
        BronzeEngine.nativeSetCompatibilityMode(compatibilityMode);
        call.resolve();
    }


    @PluginMethod
    public void setSeamlessPresetSwitching(PluginCall call) {
        BronzeEngine.nativeSetSeamlessPresetSwitching(call.getBoolean("enabled", false));
        call.resolve();
    }


    @PluginMethod
    public void setLiteMode(PluginCall call) {
        BronzeEngine.nativeSetLiteMode(call.getBoolean("enabled", false));
        call.resolve();
    }


    @PluginMethod
    public void stopAllNotes(PluginCall call) {
        BronzeEngine.nativeStopAllNotes();
        call.resolve();
    }


    @PluginMethod
    public void downloadCatalogSound(PluginCall call) {
        String id = call.getString("transferId", "");
        if (!id.matches("[a-fA-F0-9-]{36}")) {
            call.reject("sound_transfer_id_invalid");
            return;
        }
        try {
            catalogSoundFiles.start(id, call.getString("key", ""), call.getString("url", ""), new CatalogSoundFiles.Callback() {
                    @Override
                    public void progress(long received, long total) {
                        JSObject event = new JSObject();
                        event.put("transferId", id);
                        event.put("received", received);
                        event.put("total", total);
                        notifyListeners("catalogDownloadProgress", event);
                    }

                    @Override
                    public void complete(long bytes, String sha256) {
                        JSObject result = new JSObject();
                        result.put("byteSize", bytes);
                        result.put("sha256", sha256);
                        call.resolve(result);
                    }

                    @Override
                    public void fail(String message) { call.reject(message); }
                });
        } catch (IllegalArgumentException error) {
            call.reject(error.getMessage());
        }
    }

    /** Loop da playlist Loops (R2 23-Loops): o R2 não manda CORS, então o WAV vem por aqui em base64. */
    @PluginMethod
    public void fetchCatalogLoop(PluginCall call) {
        String url = call.getString("url", "");
        if (!url.startsWith("https://pub-1b271ca25cc347ce82f835a8125d6d93.r2.dev/23-Loops/")) {
            call.reject("loop_url_invalid");
            return;
        }
        new Thread(() -> {
            java.net.HttpURLConnection connection = null;
            try {
                connection = (java.net.HttpURLConnection) new java.net.URL(url).openConnection();
                connection.setInstanceFollowRedirects(false);
                connection.setConnectTimeout(15000);
                connection.setReadTimeout(30000);
                connection.setRequestProperty("Accept-Encoding", "identity");
                int status = connection.getResponseCode();
                if (status != java.net.HttpURLConnection.HTTP_OK) throw new java.io.IOException("loop_download_failed:" + status);
                java.io.ByteArrayOutputStream output = new java.io.ByteArrayOutputStream();
                try (java.io.InputStream input = connection.getInputStream()) {
                    byte[] buffer = new byte[64 * 1024];
                    int count;
                    while ((count = input.read(buffer)) != -1) {
                        output.write(buffer, 0, count);
                        if (output.size() > 64 * 1024 * 1024) throw new java.io.IOException("loop_too_large");
                    }
                }
                byte[] data = output.toByteArray();
                if (data.length < 12 || data[0] != 'R' || data[1] != 'I' || data[2] != 'F' || data[3] != 'F'
                        || data[8] != 'W' || data[9] != 'A' || data[10] != 'V' || data[11] != 'E') {
                    throw new java.io.IOException("loop_not_wave");
                }
                JSObject result = new JSObject();
                result.put("data", android.util.Base64.encodeToString(data, android.util.Base64.NO_WRAP));
                call.resolve(result);
            } catch (Exception error) {
                call.reject(error.getMessage() == null ? "loop_download_io_failed" : error.getMessage());
            } finally {
                if (connection != null) connection.disconnect();
            }
        }, "bronze-loop-download").start();
    }

    @PluginMethod
    public void cancelCatalogDownload(PluginCall call) {
        catalogSoundFiles.cancel(call.getString("transferId", ""));
        call.resolve();
    }

    @PluginMethod
    public void existingCatalogSounds(PluginCall call) {
        JSArray keys = call.getArray("keys", new JSArray());
        JSArray existing = new JSArray();
        try {
            for (int index = 0; index < keys.length(); index++) {
                String key = keys.optString(index);
                if (catalogSoundFiles.file(key).isFile()) existing.put(key);
            }
            JSObject result = new JSObject();
            result.put("keys", existing);
            call.resolve(result);
        } catch (IllegalArgumentException error) {
            call.reject(error.getMessage());
        }
    }

    @PluginMethod
    public void removeCatalogSound(PluginCall call) {
        try {
            File file = catalogSoundFiles.file(call.getString("key", ""));
            if (file.isFile() && !file.delete()) {
                call.reject("sound_storage_unavailable");
                return;
            }
            call.resolve();
        } catch (IllegalArgumentException error) {
            call.reject(error.getMessage());
        }
    }

    @PluginMethod
    public void loadCatalogSound(PluginCall call) {
        int moduleIndex = call.getInt("moduleIndex", -1);
        if (moduleIndex < 0 || moduleIndex >= MODULE_COUNT) {
            call.reject("invalid_module");
            return;
        }
        try {
            File file = catalogSoundFiles.file(call.getString("key", ""));
            new Thread(() -> {
                if (file.isFile() && BronzeEngine.nativeLoadSoundFont(moduleIndex, file.getAbsolutePath())) call.resolve();
                else call.reject("sound_storage_unavailable");
            }, "HookKeys-Catalog-Loader").start();
        } catch (IllegalArgumentException error) {
            call.reject(error.getMessage());
        }
    }

    @PluginMethod
    public void setPresetBankAssets(PluginCall call) {
        JSArray ids = call.getArray("keys", new JSArray());
        File dir = new File(getContext().getFilesDir(), "soundfonts");
        List<String> paths = new ArrayList<>();
        JSArray missing = new JSArray();
        for (int i = 0; i < ids.length(); ++i) {
            String id = ids.optString(i);
            if (!id.matches("[a-f0-9]{64}")) { call.reject("Identificador de timbre inválido."); return; }
            File file = new File(dir, "asset-" + id + ".sf2");
            if (file.isFile()) paths.add(file.getAbsolutePath());
            else missing.put(id);
        }
        BronzeEngine.nativeSetPresetBankSounds(paths.toArray(new String[0]), call.getBoolean("usesOrgan", false));
        JSObject result = new JSObject();
        result.put("missing", missing);
        call.resolve(result);
    }

    @PluginMethod
    public synchronized void cancelBankUpload(PluginCall call) {
        closeUpload(MODULE_COUNT, true);
        call.resolve();
    }

    @PluginMethod
    public synchronized void beginSoundFontUpload(PluginCall call) {
        int moduleIndex = call.getInt("moduleIndex", -1);
        if (moduleIndex < 0 || moduleIndex > MODULE_COUNT) {
            call.reject("Módulo inválido.");
            return;
        }
        closeUpload(moduleIndex, true);
        File directory = new File(getContext().getFilesDir(), "soundfonts");
        if (!directory.exists() && !directory.mkdirs()) {
            call.reject("Não foi possível preparar o armazenamento do timbre.");
            return;
        }
        File temporary = new File(directory, "module-" + moduleIndex + ".sf2.part");
        String assetKey = call.getString("assetKey", "");
        if (assetKey == null || !assetKey.matches("[a-fA-F0-9]{64}")) {
            call.reject("Identificador de timbre inválido.");
            return;
        }
        File destination = new File(directory, "asset-" + assetKey + ".sf2");
        if (destination.isFile()) {
            if (moduleIndex == MODULE_COUNT) {
                JSObject result = new JSObject();
                result.put("cached", true);
                call.resolve(result);
                return;
            }
            new Thread(() -> {
                if (BronzeEngine.nativeLoadSoundFont(moduleIndex, destination.getAbsolutePath())) {
                    JSObject result = new JSObject();
                    result.put("cached", true);
                    call.resolve(result);
                } else {
                    // Rebuild an incomplete/invalid cache from the original
                    // file instead of making every later selection fail.
                    synchronized (HookKeysNativePlugin.this) {
                        try {
                            uploads.put(moduleIndex, new UploadSession(temporary, destination, new FileOutputStream(temporary, false)));
                            JSObject result = new JSObject();
                            result.put("cached", false);
                            call.resolve(result);
                        } catch (IOException error) {
                            call.reject("Não foi possível iniciar o carregamento do timbre.", error);
                        }
                    }
                }
            }, "HookKeys-SF2-Cache").start();
            return;
        }
        try {
            uploads.put(moduleIndex, new UploadSession(temporary, destination, new FileOutputStream(temporary, false)));
            JSObject result = new JSObject();
            result.put("cached", false);
            call.resolve(result);
        } catch (IOException error) {
            call.reject("Não foi possível iniciar o carregamento do timbre.", error);
        }
    }

    @PluginMethod
    public synchronized void appendSoundFontChunk(PluginCall call) {
        int moduleIndex = call.getInt("moduleIndex", -1);
        UploadSession session = uploads.get(moduleIndex);
        String encoded = call.getString("base64", "");
        if (session == null || encoded.isEmpty()) {
            call.reject("Carregamento de timbre inválido.");
            return;
        }
        try {
            session.output.write(Base64.decode(encoded, Base64.NO_WRAP));
            call.resolve();
        } catch (IOException | IllegalArgumentException error) {
            closeUpload(moduleIndex, true);
            call.reject("Falha ao gravar o timbre.", error);
        }
    }

    @PluginMethod
    public synchronized void finishSoundFontUpload(PluginCall call) {
        int moduleIndex = call.getInt("moduleIndex", -1);
        UploadSession session = uploads.remove(moduleIndex);
        if (session == null) {
            call.reject("Nenhum timbre está sendo carregado.");
            return;
        }
        try {
            session.output.flush();
            session.output.close();
            if (!session.temporary.renameTo(session.destination)) {
                throw new IOException("Falha ao finalizar o arquivo do timbre.");
            }
        } catch (IOException error) {
            session.temporary.delete();
            call.reject("Falha ao finalizar o timbre.", error);
            return;
        }
        if (moduleIndex == MODULE_COUNT) { call.resolve(); return; }
        new Thread(() -> {
            boolean loaded = BronzeEngine.nativeLoadSoundFont(moduleIndex, session.destination.getAbsolutePath());
            if (loaded) call.resolve();
            else call.reject("O arquivo SF2 não pôde ser carregado.");
        }, "HookKeys-SF2-Loader").start();
    }

    @PluginMethod
    public void cloneSoundFont(PluginCall call) {
        int sourceModuleIndex = call.getInt("sourceModuleIndex", -1);
        int targetModuleIndex = call.getInt("targetModuleIndex", -1);
        if (sourceModuleIndex < 0 || sourceModuleIndex >= 7 || targetModuleIndex < 0 ||
            targetModuleIndex >= 7 || sourceModuleIndex == targetModuleIndex) {
            call.reject("Módulos de timbre inválidos.");
            return;
        }
        new Thread(() -> {
            if (BronzeEngine.nativeCloneSoundFont(sourceModuleIndex, targetModuleIndex)) call.resolve();
            else call.reject("O timbre compartilhado não pôde ser preparado.");
        }, "HookKeys-SF2-Cloner").start();
    }

    @PluginMethod
    public void unloadSoundFont(PluginCall call) {
        int moduleIndex = call.getInt("moduleIndex", -1);
        if (moduleIndex < 0 || moduleIndex >= 7) {
            call.reject("Módulo de timbre inválido.");
            return;
        }
        new Thread(() -> {
            BronzeEngine.nativeUnloadSoundFont(moduleIndex);
            call.resolve();
        }, "HookKeys-SF2-Unloader").start();
    }

    private void notifyMidiDevicesChanged() {
        notifyListeners("midiDevicesChanged", new JSObject(), true);
    }

    private void reconnectSelectedDevices() {
        closeMidiConnections();
        final int generation = connectionGeneration;
        if (midiManager == null) return;
        Map<String, MidiDeviceInfo> available = new HashMap<>();
        for (MidiDeviceInfo info : midiManager.getDevices()) {
            available.put(midiDeviceId(info), info);
            available.put(Integer.toString(info.getId()), info); // selections from earlier versions
        }
        for (int slot = 0; slot < MIDI_SLOT_COUNT; slot++) {
            MidiDeviceInfo info = available.get(selectedDeviceIds[slot]);
            if (info == null || info.getOutputPortCount() <= 0) continue;
            final int inputSlot = slot;
            final String selectedId = selectedDeviceIds[slot];
            midiManager.openDevice(info, device -> {
                if (generation != connectionGeneration || device == null ||
                    !selectedId.equals(selectedDeviceIds[inputSlot])) {
                    closeQuietly(device);
                    return;
                }
                MidiOutputPort port = device.openOutputPort(0);
                if (port == null) {
                    closeQuietly(device);
                    return;
                }
                openDevices[inputSlot] = device;
                openPorts[inputSlot] = port;
                port.connect(new HookKeysMidiReceiver(inputSlot, selectedId));
            }, mainHandler);
        }
    }

    private void closeMidiConnections() {
        connectionGeneration++;
        for (int slot = 0; slot < MIDI_SLOT_COUNT; slot++) {
            closeQuietly(openPorts[slot]);
            closeQuietly(openDevices[slot]);
            openPorts[slot] = null;
            openDevices[slot] = null;
        }
    }

    private void closeUploads() {
        for (Integer moduleIndex : new ArrayList<>(uploads.keySet())) closeUpload(moduleIndex, true);
    }

    private synchronized void closeUpload(int moduleIndex, boolean deleteTemporary) {
        UploadSession session = uploads.remove(moduleIndex);
        if (session == null) return;
        closeQuietly(session.output);
        if (deleteTemporary) session.temporary.delete();
    }

    private String midiDeviceName(MidiDeviceInfo info) {
        Object name = info.getProperties().get(MidiDeviceInfo.PROPERTY_NAME);
        Object manufacturer = info.getProperties().get(MidiDeviceInfo.PROPERTY_MANUFACTURER);
        String result = name == null ? "" : name.toString().trim();
        if (result.isEmpty() && manufacturer != null) result = manufacturer.toString().trim();
        return result.isEmpty() ? "Controlador MIDI" : result;
    }

    private static int[] intArray(JSArray source, int length, int fallback) {
        int[] result = new int[length];
        for (int index = 0; index < length; index++) result[index] = source.optInt(index, fallback);
        return result;
    }

    private static float[] floatArray(JSArray source, int length, float fallback) {
        float[] result = new float[length];
        for (int index = 0; index < length; index++) {
            result[index] = (float) source.optDouble(index, fallback);
        }
        return result;
    }

    private static void closeQuietly(AutoCloseable closeable) {
        if (closeable == null) return;
        try {
            closeable.close();
        } catch (Exception ignored) {}
    }

    private final class HookKeysMidiReceiver extends MidiReceiver {
        private final int inputSlot;
        private final String deviceId;
        private int runningStatus = 0;
        private int firstData = -1;

        HookKeysMidiReceiver(int inputSlot, String deviceId) {
            this.inputSlot = inputSlot;
            this.deviceId = deviceId;
        }

        @Override
        public void onSend(byte[] data, int offset, int count, long timestamp) {
            int end = Math.min(data.length, offset + count);
            for (int index = Math.max(0, offset); index < end; index++) parseByte(data[index] & 0xff, timestamp);
        }

        private void parseByte(int value, long timestamp) {
            if (value >= 0xf8) return;
            if ((value & 0x80) != 0) {
                runningStatus = value < 0xf0 ? value : 0;
                firstData = -1;
                return;
            }
            if (runningStatus == 0) return;
            int type = runningStatus & 0xf0;
            int required = type == 0xc0 || type == 0xd0 ? 1 : 2;
            if (required == 1) {
                dispatchMidi(runningStatus, value, 0, timestamp);
                return;
            }
            if (firstData < 0) {
                firstData = value;
                return;
            }
            dispatchMidi(runningStatus, firstData, value, timestamp);
            firstData = -1;
        }

        private void dispatchMidi(int status, int data1, int data2, long timestamp) {
            int type = status & 0xf0;
            boolean blockedProgramChange = type == 0xc0 && compatibilityMode;
            boolean reservedPadNote = (type == 0x80 || type == 0x90) && (status & 0x0f) == 9;
            // Modo Learn Note: a nota do preset só troca o preset; a interface recebe a cópia abaixo.
            boolean blockedNote = blockedNotes.blocks(deviceId, status, data1, data2);
            if (!blockedProgramChange && !reservedPadNote && !blockedNote) {
                BronzeEngine.nativeSendMidi(inputSlot, status, data1, data2, timestamp);
            }
            if (type == 0x80 || type == 0x90) {
                JSObject event = new JSObject();
                event.put("channel", (status & 0x0f) + 1);
                event.put("inputId", deviceId);
                event.put("noteNumber", data1);
                event.put("velocity", type == 0x90 ? data2 : 0);
                notifyListeners("midiNote", event, false);
            } else if (type == 0xb0) {
                JSObject event = new JSObject();
                event.put("channel", (status & 0x0f) + 1);
                event.put("inputId", deviceId);
                event.put("controller", data1);
                event.put("value", data2);
                notifyListeners("midiControlChange", event, false);
            } else if (type == 0xc0) {
                JSObject event = new JSObject();
                event.put("channel", (status & 0x0f) + 1);
                event.put("inputId", deviceId);
                event.put("program", data1);
                notifyListeners("midiProgramChange", event, false);
            } else if (type == 0xe0) {
                JSObject event = new JSObject();
                event.put("channel", (status & 0x0f) + 1);
                event.put("inputId", deviceId);
                event.put("value", (data1 & 0x7f) | ((data2 & 0x7f) << 7));
                notifyListeners("midiPitchBend", event, false);
            }
        }
    }

    private static final class UploadSession {
        final File temporary;
        final File destination;
        final FileOutputStream output;

        UploadSession(File temporary, File destination, FileOutputStream output) {
            this.temporary = temporary;
            this.destination = destination;
            this.output = output;
        }
    }


    @PluginMethod
    public void configureTranceGate(PluginCall call) {
        boolean ok = BronzeEngine.nativeConfigureTranceGate(call.getInt("moduleIndex", -1), call.getBoolean("enabled", false),
            call.getInt("steps", 65535), call.getInt("length", 16), call.getFloat("beatMultiplier", 0.25f),
            call.getFloat("measureBeats", 0.0f),
            call.getFloat("gate", 0.5f), call.getFloat("depth", 1.0f), call.getFloat("attackMs", 3.0f),
            call.getFloat("releaseMs", 3.0f), call.getFloat("swing", 0.0f));
        if (ok) call.resolve(); else call.reject("Não foi possível configurar o Trance Gate.");
    }
}
