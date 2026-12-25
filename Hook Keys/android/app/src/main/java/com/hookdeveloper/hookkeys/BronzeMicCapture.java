package com.hookdeveloper.hookkeys;

import android.annotation.SuppressLint;
import android.media.AudioDeviceInfo;
import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioRecord;
import android.media.AudioTimestamp;
import android.media.MediaRecorder;
import com.getcapacitor.JSArray;
import com.getcapacitor.JSObject;
import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/**
 * Microfone do CAM gravado pelo Android num WAV mono 48 kHz. Escolhe a entrada (o microfone do aparelho ou a
 * de uma placa de áudio): sem isso, com uma placa USB ligada, o sistema grava da entrada da placa.
 * Os canais com sinal são somados; um canal vazio da placa não baixa o volume (igual ao iPhone).
 */
final class BronzeMicCapture {
    private static final int RATE = 48000;
    private final AudioManager audioManager;
    private AudioRecord record;
    private Thread thread;
    private volatile boolean running;
    private File file;
    private volatile double startedAtEpochMs;
    private volatile String failure;

    BronzeMicCapture(AudioManager audioManager) {
        this.audioManager = audioManager;
    }

    private static boolean isExternal(AudioDeviceInfo device) {
        switch (device.getType()) {
            case AudioDeviceInfo.TYPE_USB_DEVICE:
            case AudioDeviceInfo.TYPE_USB_HEADSET:
            case AudioDeviceInfo.TYPE_USB_ACCESSORY:
            case AudioDeviceInfo.TYPE_WIRED_HEADSET:
            case AudioDeviceInfo.TYPE_LINE_ANALOG:
            case AudioDeviceInfo.TYPE_LINE_DIGITAL:
                return true;
            default:
                return false;
        }
    }

    private AudioDeviceInfo builtIn() {
        if (audioManager == null) return null;
        for (AudioDeviceInfo device : audioManager.getDevices(AudioManager.GET_DEVICES_INPUTS)) {
            if (device.getType() == AudioDeviceInfo.TYPE_BUILTIN_MIC) return device;
        }
        return null;
    }

    private AudioDeviceInfo external() {
        if (audioManager == null) return null;
        for (AudioDeviceInfo device : audioManager.getDevices(AudioManager.GET_DEVICES_INPUTS)) {
            if (isExternal(device)) return device;
        }
        return null;
    }

    /** O microfone do aparelho e a entrada da placa (se houver). */
    JSArray inputs() {
        JSArray list = new JSArray();
        if (builtIn() != null) {
            JSObject item = new JSObject();
            item.put("id", "device");
            item.put("name", "Microfone do aparelho");
            item.put("builtIn", true);
            list.put(item);
        }
        AudioDeviceInfo external = external();
        if (external != null) {
            JSObject item = new JSObject();
            CharSequence product = external.getProductName();
            item.put("id", "external");
            item.put("name", product != null && product.length() > 0 ? product.toString() : "Placa de áudio");
            item.put("builtIn", false);
            list.put(item);
        }
        return list;
    }

    @SuppressLint("MissingPermission")
    synchronized boolean start(File target, boolean wantsExternal) {
        stopQuietly();
        int source = audioManager != null && "true".equals(audioManager.getProperty(AudioManager.PROPERTY_SUPPORT_AUDIO_SOURCE_UNPROCESSED))
                ? MediaRecorder.AudioSource.UNPROCESSED : MediaRecorder.AudioSource.MIC;
        AudioRecord next = open(source, AudioFormat.CHANNEL_IN_STEREO);
        if (next == null) next = open(source, AudioFormat.CHANNEL_IN_MONO);
        if (next == null && source != MediaRecorder.AudioSource.MIC) next = open(MediaRecorder.AudioSource.MIC, AudioFormat.CHANNEL_IN_MONO);
        if (next == null) return false;
        AudioDeviceInfo device = wantsExternal ? external() : builtIn();
        if (device == null) device = wantsExternal ? builtIn() : external();
        if (device != null) next.setPreferredDevice(device);
        final RandomAccessFile out;
        try {
            if (target.exists() && !target.delete()) throw new IOException("delete");
            out = new RandomAccessFile(target, "rw");
            out.write(new byte[44]);
        } catch (IOException error) {
            next.release();
            return false;
        }
        try {
            next.startRecording();
        } catch (IllegalStateException error) {
            next.release();
            try { out.close(); } catch (IOException ignored) {}
            return false;
        }
        record = next;
        file = target;
        failure = null;
        startedAtEpochMs = System.currentTimeMillis();
        running = true;
        final AudioRecord active = next;
        thread = new Thread(() -> pump(active, out), "bronze-cam-mic");
        thread.start();
        return true;
    }

    @SuppressLint("MissingPermission")
    private static AudioRecord open(int source, int channelMask) {
        int min = AudioRecord.getMinBufferSize(RATE, channelMask, AudioFormat.ENCODING_PCM_16BIT);
        if (min <= 0) return null;
        try {
            AudioRecord record = new AudioRecord(source, RATE, channelMask, AudioFormat.ENCODING_PCM_16BIT, Math.max(min * 2, RATE / 5 * 4));
            if (record.getState() == AudioRecord.STATE_INITIALIZED) return record;
            record.release();
        } catch (IllegalArgumentException | SecurityException ignored) {
        }
        return null;
    }

    private void pump(AudioRecord active, RandomAccessFile out) {
        final int channels = active.getChannelCount();
        final short[] input = new short[1024 * channels];
        long frames = 0;
        boolean stamped = false;
        AudioTimestamp stamp = new AudioTimestamp();
        try {
            while (running) {
                int read = active.read(input, 0, input.length);
                if (read < 0) { failure = "read " + read; break; }
                int count = read / channels;
                if (count == 0) continue;
                if (!stamped && active.getTimestamp(stamp, AudioTimestamp.TIMEBASE_MONOTONIC) == AudioRecord.SUCCESS) {
                    // Hora (relógio de parede) do primeiro quadro gravado, para alinhar com o vídeo.
                    long firstFrameNanos = stamp.nanoTime - stamp.framePosition * 1_000_000_000L / RATE;
                    startedAtEpochMs = System.currentTimeMillis() - (System.nanoTime() - firstFrameNanos) / 1e6;
                    stamped = true;
                }
                int active1 = 0;
                for (int lane = 0; lane < channels; lane++) {
                    double energy = 0;
                    for (int frame = 0; frame < count; frame++) {
                        double value = input[frame * channels + lane] / 32768.0;
                        energy += value * value;
                    }
                    if (Math.sqrt(energy / count) > 0.0005) active1++;
                }
                double gain = 1.0 / Math.max(1, active1);
                ByteBuffer bytes = ByteBuffer.allocate(count * 2).order(ByteOrder.LITTLE_ENDIAN);
                for (int frame = 0; frame < count; frame++) {
                    double sum = 0;
                    for (int lane = 0; lane < channels; lane++) sum += input[frame * channels + lane];
                    bytes.putShort((short) Math.max(-32768, Math.min(32767, Math.round(sum * gain))));
                }
                out.write(bytes.array());
                frames += count;
            }
            writeHeader(out, frames);
        } catch (IOException error) {
            failure = error.getMessage();
        } finally {
            try { out.close(); } catch (IOException ignored) {}
        }
    }

    private static void writeHeader(RandomAccessFile out, long frames) throws IOException {
        long data = frames * 2;
        ByteBuffer header = ByteBuffer.allocate(44).order(ByteOrder.LITTLE_ENDIAN);
        header.put(new byte[] { 'R', 'I', 'F', 'F' }).putInt((int) (36 + data)).put(new byte[] { 'W', 'A', 'V', 'E' });
        header.put(new byte[] { 'f', 'm', 't', ' ' }).putInt(16).putShort((short) 1).putShort((short) 1)
                .putInt(RATE).putInt(RATE * 2).putShort((short) 2).putShort((short) 16);
        header.put(new byte[] { 'd', 'a', 't', 'a' }).putInt((int) data);
        out.seek(0);
        out.write(header.array());
    }

    /** Para e devolve o arquivo e a hora do primeiro quadro; null se nada foi gravado. */
    synchronized JSObject stop() {
        if (record == null) return null;
        File done = file;
        stopQuietly();
        if (failure != null || done == null || done.length() <= 44) return null;
        JSObject result = new JSObject();
        result.put("path", done.getAbsolutePath());
        result.put("startedAt", startedAtEpochMs);
        return result;
    }

    synchronized void stopQuietly() {
        running = false;
        if (thread != null) {
            try { thread.join(2000); } catch (InterruptedException ignored) { Thread.currentThread().interrupt(); }
            thread = null;
        }
        if (record != null) {
            try { record.stop(); } catch (IllegalStateException ignored) {}
            record.release();
            record = null;
        }
        file = null;
    }
}
