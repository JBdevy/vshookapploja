package com.hookdeveloper.hookkeys;

import android.app.Activity;
import android.content.Context;
import android.content.SharedPreferences;
import android.media.midi.MidiDevice;
import android.media.midi.MidiDeviceInfo;
import android.media.midi.MidiDeviceStatus;
import android.media.midi.MidiManager;
import android.media.midi.MidiOutputPort;
import android.media.midi.MidiReceiver;
import android.os.Handler;
import android.os.Looper;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/**
 * External MIDI of the native host: three input slots, as in the iOS settings (bronze.midiDevices).
 * Notes and controls go straight to the engine from the MIDI thread; the deck hears them on the main thread.
 */
final class BronzeMidi {
    static final int SLOTS = 3;
    private static final String PREFERENCES = "bronze.native.settings";

    interface Listener {
        void midiDevicesChanged();
        /** One parsed message, on the main thread, after the engine already received it. */
        void midiMessage(int slot, String device, int status, int data1, int data2);
    }

    static final class Device {
        final String id, name;
        Device(String id, String name) { this.id = id; this.name = name; }
    }

    private final Context context;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final MidiManager manager;
    private final SharedPreferences preferences;
    private final String[] selected = new String[SLOTS];
    private final MidiDevice[] devices = new MidiDevice[SLOTS];
    private final MidiOutputPort[] ports = new MidiOutputPort[SLOTS];
    private BluetoothMidiPicker bluetooth;
    private Listener listener;
    private int generation;
    /** Program changes reach the engine only while compatibility mode is off (as on iOS and the WebView app). */
    volatile boolean blockProgramChange;

    private final MidiManager.DeviceCallback callback = new MidiManager.DeviceCallback() {
        @Override public void onDeviceAdded(MidiDeviceInfo device) { changed(); reconnect(); }
        @Override public void onDeviceRemoved(MidiDeviceInfo device) {
            if (bluetooth != null) bluetooth.removed(device.getId());
            changed();
            reconnect();
        }
        @Override public void onDeviceStatusChanged(MidiDeviceStatus status) { changed(); }
    };

    BronzeMidi(Context context) {
        this.context = context.getApplicationContext();
        manager = (MidiManager) this.context.getSystemService(Context.MIDI_SERVICE);
        preferences = this.context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE);
        org.json.JSONArray saved = null;
        try { String value = preferences.getString("midiInputs", null); if (value != null) saved = new org.json.JSONArray(value); }
        catch (org.json.JSONException ignored) { }
        if (saved == null) {
            // First run: like iOS, the first connected controllers fill the slots.
            List<Device> available = devices();
            for (int i = 0; i < SLOTS && i < available.size(); i++) selected[i] = available.get(i).id;
            save();
        } else {
            for (int i = 0; i < SLOTS && i < saved.length(); i++) {
                String id = saved.optString(i, "").trim();
                selected[i] = id.isEmpty() ? null : id;
            }
        }
        if (manager != null) manager.registerDeviceCallback(callback, main);
    }

    void setListener(Listener listener) { this.listener = listener; }

    /** Opens the selected inputs; call once the engine is running. */
    void start() { reconnect(); }

    void close() {
        if (manager != null) manager.unregisterDeviceCallback(callback);
        if (bluetooth != null) bluetooth.destroy();
        disconnect();
    }

    List<Device> devices() {
        List<Device> result = new ArrayList<>();
        if (manager == null) return result;
        for (MidiDeviceInfo info : manager.getDevices()) {
            if (info.getOutputPortCount() > 0) result.add(new Device(id(info), name(info)));
        }
        return result;
    }

    String selected(int slot) { return selected[slot]; }

    /** The slot's title: "Nenhum", the device name, or a device that is not connected now. */
    String selectedName(int slot) {
        if (selected[slot] == null) return "Nenhum";
        for (Device device : devices()) if (device.id.equals(selected[slot])) return device.name;
        return "Dispositivo indisponível";
    }

    void select(int slot, String id) {
        selected[slot] = id == null || id.isEmpty() ? null : id;
        save();
        reconnect();
        changed();
    }

    /** CABTMIDICentralViewController on iOS: a BLE scan that hands the device to Android MIDI. */
    void searchBluetooth(Activity activity, BluetoothMidiPicker.Done done) {
        if (manager == null) { done.finished("Este aparelho não oferece MIDI."); return; }
        if (bluetooth == null) bluetooth = new BluetoothMidiPicker(activity, manager, main, this::changed);
        bluetooth.show(done);
    }

    private void save() {
        org.json.JSONArray value = new org.json.JSONArray();
        for (int i = 0; i < SLOTS; i++) value.put(selected[i] == null ? "" : selected[i]);
        preferences.edit().remove("midiDevices").putString("midiInputs", value.toString()).apply();
    }

    private void changed() { if (listener != null) listener.midiDevicesChanged(); }

    private void disconnect() {
        generation++;
        for (int slot = 0; slot < SLOTS; slot++) {
            closeQuietly(ports[slot]);
            closeQuietly(devices[slot]);
            ports[slot] = null;
            devices[slot] = null;
        }
    }

    private void reconnect() {
        disconnect();
        if (manager == null) return;
        final int current = generation;
        Map<String, MidiDeviceInfo> available = new HashMap<>();
        for (MidiDeviceInfo info : manager.getDevices()) available.put(id(info), info);
        for (int slot = 0; slot < SLOTS; slot++) {
            MidiDeviceInfo info = selected[slot] == null ? null : available.get(selected[slot]);
            if (info == null || info.getOutputPortCount() <= 0) continue;
            final int input = slot;
            final String id = selected[slot];
            manager.openDevice(info, device -> {
                if (current != generation || device == null || !id.equals(selected[input])) { closeQuietly(device); return; }
                MidiOutputPort port = device.openOutputPort(0);
                if (port == null) { closeQuietly(device); return; }
                devices[input] = device;
                ports[input] = port;
                port.connect(new Receiver(input, id));
            }, main);
        }
    }

    static String id(MidiDeviceInfo info) {
        if (info.getType() == MidiDeviceInfo.TYPE_BLUETOOTH) {
            android.bluetooth.BluetoothDevice device = info.getProperties().getParcelable(MidiDeviceInfo.PROPERTY_BLUETOOTH_DEVICE);
            if (device != null) return "ble:" + device.getAddress();
        }
        return Integer.toString(info.getId());
    }

    private static String name(MidiDeviceInfo info) {
        Object name = info.getProperties().get(MidiDeviceInfo.PROPERTY_NAME);
        Object manufacturer = info.getProperties().get(MidiDeviceInfo.PROPERTY_MANUFACTURER);
        String result = name == null ? "" : name.toString().trim();
        if (result.isEmpty() && manufacturer != null) result = manufacturer.toString().trim();
        return result.isEmpty() ? "Controlador MIDI" : result;
    }

    private static void closeQuietly(AutoCloseable closeable) {
        if (closeable == null) return;
        try { closeable.close(); } catch (Exception ignored) {}
    }

    /** Running-status parser of HookKeysNativePlugin: realtime bytes and SysEx are skipped. */
    private final class Receiver extends MidiReceiver {
        private final int slot;
        private final String device;
        private int running;
        private int first = -1;

        Receiver(int slot, String device) { this.slot = slot; this.device = device; }

        @Override
        public void onSend(byte[] data, int offset, int count, long timestamp) {
            int end = Math.min(data.length, offset + count);
            for (int i = Math.max(0, offset); i < end; i++) parse(data[i] & 0xff, timestamp);
        }

        private void parse(int value, long timestamp) {
            if (value >= 0xf8) return;
            if ((value & 0x80) != 0) { running = value < 0xf0 ? value : 0; first = -1; return; }
            if (running == 0) return;
            int type = running & 0xf0;
            if (type == 0xc0 || type == 0xd0) { dispatch(running, value, 0, timestamp); return; }
            if (first < 0) { first = value; return; }
            dispatch(running, first, value, timestamp);
            first = -1;
        }

        private void dispatch(int status, int data1, int data2, long timestamp) {
            int type = status & 0xf0;
            boolean program = type == 0xc0 && blockProgramChange;
            // Channel 10 belongs to Pads/FX, as in the web keyboard.
            boolean pad = (type == 0x80 || type == 0x90) && (status & 0x0f) == 9;
            if (!program && !pad) BronzeEngine.nativeSendMidi(slot, status, data1, data2, timestamp);
            // Only what the deck reads: notes (range learn), bank select, CC 91 and program changes.
            boolean wanted = type == 0x80 || type == 0x90 || type == 0xc0 || (type == 0xb0 && (data1 == 0 || data1 == 32 || data1 == 91));
            if (wanted && listener != null) main.post(() -> { if (listener != null) listener.midiMessage(slot, device, status, data1, data2); });
        }
    }
}
