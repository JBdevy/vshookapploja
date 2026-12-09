package com.hookdeveloper.hookkeys;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.app.AlertDialog;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothManager;
import android.bluetooth.le.BluetoothLeScanner;
import android.bluetooth.le.ScanCallback;
import android.bluetooth.le.ScanFilter;
import android.bluetooth.le.ScanResult;
import android.bluetooth.le.ScanSettings;
import android.media.midi.MidiDevice;
import android.media.midi.MidiManager;
import android.os.Handler;
import android.os.ParcelUuid;
import android.widget.ArrayAdapter;

import java.io.IOException;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.Map;

/** Owns the BLE MIDI device while Android publishes its MIDI ports. All calls run on the main looper. */
@SuppressLint("MissingPermission")
final class BluetoothMidiPicker {
    /** The search ended: error is null when it was connected or cancelled. */
    interface Done { void finished(String error); }

    private static final ParcelUuid MIDI_SERVICE = ParcelUuid.fromString("03b80e5a-ede8-4b33-a751-6ce34ec4c700");
    private final Activity activity;
    private final MidiManager midi;
    private final Handler handler;
    private final Runnable devicesChanged;
    private final Map<String, MidiDevice> connections = new HashMap<>();
    private final ArrayList<BluetoothDevice> devices = new ArrayList<>();
    private Done pending;
    private AlertDialog dialog;
    private BluetoothLeScanner scanner;
    private ScanCallback callback;
    private Runnable timeout;

    BluetoothMidiPicker(Activity activity, MidiManager midi, Handler handler, Runnable devicesChanged) {
        this.activity = activity;
        this.midi = midi;
        this.handler = handler;
        this.devicesChanged = devicesChanged;
    }

    void show(Done call) {
        if (pending != null) { call.finished("Já existe uma busca MIDI Bluetooth aberta."); return; }
        BluetoothManager manager = activity.getSystemService(BluetoothManager.class);
        BluetoothAdapter adapter = manager == null ? null : manager.getAdapter();
        if (midi == null || adapter == null || !adapter.isEnabled() || (scanner = adapter.getBluetoothLeScanner()) == null) {
            call.finished("Ative o Bluetooth para buscar controladores MIDI.");
            return;
        }
        pending = call;
        devices.clear();
        ArrayAdapter<String> names = new ArrayAdapter<>(activity, android.R.layout.simple_list_item_1);
        dialog = new AlertDialog.Builder(activity)
            .setTitle("Buscando dispositivos MIDI Bluetooth…")
            .setAdapter(names, (ignored, which) -> connect(call, devices.get(which)))
            .setNegativeButton("Cancelar", (ignored, which) -> finish(call, null))
            .setOnCancelListener(ignored -> finish(call, null))
            .show();
        callback = new ScanCallback() {
            @Override public void onScanResult(int type, ScanResult result) {
                if (pending != call || callback != this || result == null) return;
                BluetoothDevice device = result.getDevice();
                if (devices.contains(device)) return;
                String name = result.getScanRecord() == null ? null : result.getScanRecord().getDeviceName();
                if (name == null) name = device.getName();
                devices.add(device);
                names.add(name == null || name.isEmpty() ? device.getAddress() : name);
            }
            @Override public void onScanFailed(int error) {
                if (callback == this) finish(call, "A busca MIDI Bluetooth falhou (" + error + ").");
            }
        };
        try {
            scanner.startScan(Collections.singletonList(new ScanFilter.Builder().setServiceUuid(MIDI_SERVICE).build()),
                new ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build(), callback);
            setTimeout(() -> {
                stopScan();
                if (dialog != null) dialog.setTitle(devices.isEmpty() ? "Nenhum dispositivo MIDI Bluetooth encontrado" : "Selecione o dispositivo MIDI");
            }, 12000);
        } catch (RuntimeException error) { finish(call, "Não foi possível iniciar a busca MIDI Bluetooth."); }
    }

    private void connect(Done call, BluetoothDevice device) {
        stopScan();
        if (connections.containsKey(device.getAddress())) { finish(call, null); return; }
        setTimeout(() -> finish(call, "O controlador MIDI Bluetooth não respondeu."), 15000);
        try {
            midi.openBluetoothDevice(device, opened -> {
                if (pending != call) { close(opened); return; }
                if (opened == null) { finish(call, "Não foi possível abrir o controlador MIDI Bluetooth."); return; }
                connections.put(device.getAddress(), opened);
                devicesChanged.run();
                finish(call, null);
            }, handler);
        } catch (RuntimeException error) { finish(call, "Não foi possível conectar o controlador MIDI Bluetooth."); }
    }

    void removed(int id) {
        connections.values().removeIf(device -> {
            if (device.getInfo().getId() != id) return false;
            close(device);
            return true;
        });
    }

    void destroy() {
        if (pending != null) finish(pending, null);
        for (MidiDevice device : connections.values()) close(device);
        connections.clear();
    }

    private void setTimeout(Runnable action, int milliseconds) {
        if (timeout != null) handler.removeCallbacks(timeout);
        timeout = action;
        handler.postDelayed(action, milliseconds);
    }

    private void stopScan() {
        if (timeout != null) handler.removeCallbacks(timeout);
        timeout = null;
        ScanCallback current = callback;
        callback = null;
        if (scanner != null && current != null) {
            try { scanner.stopScan(current); } catch (SecurityException | IllegalStateException ignored) {}
        }
        scanner = null;
    }

    private void finish(Done call, String error) {
        if (call != pending) return;
        pending = null;
        stopScan();
        if (dialog != null) dialog.dismiss();
        dialog = null;
        call.finished(error);
    }

    private static void close(MidiDevice device) {
        if (device != null) try { device.close(); } catch (IOException ignored) {}
    }
}
