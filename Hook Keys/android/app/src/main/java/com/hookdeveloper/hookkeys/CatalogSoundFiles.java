package com.hookdeveloper.hookkeys;

import android.os.StatFs;

import java.io.DataInputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.net.HttpURLConnection;
import java.net.URI;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

final class CatalogSoundFiles {
    private static final String HOST = "pub-1b271ca25cc347ce82f835a8125d6d93.r2.dev";
    private static final long MAX_SOUND_BYTES = 1024L * 1024 * 1024;
    private static final long STORAGE_RESERVE = 64L * 1024 * 1024;

    interface Callback {
        void progress(long received, long total);
        void complete(long bytes, String sha256);
        void fail(String message);
    }

    private static final class Download {
        volatile boolean cancelled;
        volatile HttpURLConnection connection;
    }

    private final File filesDirectory;
    private final File soundFonts;
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private final ConcurrentHashMap<String, Download> downloads = new ConcurrentHashMap<>();

    CatalogSoundFiles(File filesDirectory) {
        this.filesDirectory = filesDirectory;
        soundFonts = new File(filesDirectory, "soundfonts");
        worker.execute(() -> {
            File[] partials = soundFonts.listFiles((dir, name) -> name.startsWith("catalog-") && name.endsWith(".part"));
            if (partials != null) for (File partial : partials) partial.delete();
        });
    }

    File file(String key) {
        if (key == null || !key.matches("[a-f0-9]{64}")) throw new IllegalArgumentException("sound_asset_key_invalid");
        return new File(soundFonts, "asset-" + key + ".sf2");
    }

    long availableBytes() {
        return Math.max(0L, new StatFs(filesDirectory.getAbsolutePath()).getAvailableBytes() - STORAGE_RESERVE);
    }

    void start(String id, String key, String reference, long expectedBytes, String expectedHash, Callback callback) {
        final File destination = file(key);
        final URI url = URI.create(reference);
        if (!"https".equals(url.getScheme()) || !HOST.equals(url.getHost()) || url.getUserInfo() != null
                || (url.getPort() != -1 && url.getPort() != 443)) {
            throw new IllegalArgumentException("sound_catalog_url_invalid");
        }
        if (expectedBytes < 0 || expectedBytes > MAX_SOUND_BYTES) throw new IllegalArgumentException("sound_too_large");
        if (!expectedHash.isEmpty() && !expectedHash.matches("[a-f0-9]{64}")) {
            throw new IllegalArgumentException("sound_integrity_failed");
        }
        Download download = new Download();
        if (downloads.putIfAbsent(id, download) != null) throw new IllegalArgumentException("sound_download_in_progress");
        worker.execute(() -> download(id, download, url, destination, expectedBytes, expectedHash, callback));
    }

    void cancel(String id) {
        Download download = downloads.get(id);
        if (download == null) return;
        download.cancelled = true;
        HttpURLConnection connection = download.connection;
        if (connection != null) connection.disconnect();
    }

    void close() {
        for (String id : downloads.keySet()) cancel(id);
        worker.shutdownNow();
    }

    private void download(String id, Download request, URI uri, File destination, long expectedBytes,
                          String expectedHash, Callback callback) {
        File partial = null;
        try {
            checkCancellation(request);
            if (expectedBytes > availableBytes()) throw new IOException("sound_storage_full");
            if (!soundFonts.isDirectory() && !soundFonts.mkdirs() && !soundFonts.isDirectory()) {
                throw new IOException("sound_storage_unavailable");
            }
            HttpURLConnection connection = (HttpURLConnection) uri.toURL().openConnection();
            request.connection = connection;
            connection.setConnectTimeout(15000);
            connection.setReadTimeout(15000);
            connection.setInstanceFollowRedirects(false);
            connection.setUseCaches(false);
            connection.setRequestProperty("Accept-Encoding", "identity");
            checkCancellation(request);
            final int status = connection.getResponseCode();
            if (status != HttpURLConnection.HTTP_OK) throw new IOException("sound_download_failed:" + status);
            final long responseBytes = connection.getContentLengthLong();
            if (responseBytes > MAX_SOUND_BYTES) throw new IOException("sound_too_large");
            if (expectedBytes > 0 && responseBytes > 0 && expectedBytes != responseBytes) {
                throw new IOException("sound_size_mismatch");
            }
            final long total = expectedBytes > 0 ? expectedBytes : responseBytes;
            if (total > availableBytes()) throw new IOException("sound_storage_full");
            partial = File.createTempFile("catalog-", ".part", soundFonts);
            final MessageDigest digest = MessageDigest.getInstance("SHA-256");
            long received = 0;
            try (DataInputStream input = new DataInputStream(connection.getInputStream());
                 FileOutputStream output = new FileOutputStream(partial)) {
                final byte[] header = new byte[12];
                input.readFully(header);
                if (header[0] != 'R' || header[1] != 'I' || header[2] != 'F'
                        || header[3] != 'F' || header[8] != 's' || header[9] != 'f' || header[10] != 'b' || header[11] != 'k') {
                    throw new IOException("sound_integrity_failed");
                }
                output.write(header);
                digest.update(header);
                received = header.length;
                long lastProgress = 0;
                byte[] buffer = new byte[128 * 1024];
                for (int bytes; (bytes = input.read(buffer)) != -1;) {
                    checkCancellation(request);
                    received += bytes;
                    if (received > MAX_SOUND_BYTES) throw new IOException("sound_too_large");
                    if (total > 0 && received > total) throw new IOException("sound_size_mismatch");
                    output.write(buffer, 0, bytes);
                    digest.update(buffer, 0, bytes);
                    long now = android.os.SystemClock.elapsedRealtime();
                    if (now - lastProgress >= 150) {
                        lastProgress = now;
                        callback.progress(received, total);
                    }
                }
                if (total > 0 && received != total) throw new IOException("sound_download_incomplete");
                output.getFD().sync();
            }
            checkCancellation(request);
            StringBuilder digestHex = new StringBuilder(64);
            for (byte item : digest.digest()) {
                digestHex.append(Character.forDigit((item & 0xff) >>> 4, 16));
                digestHex.append(Character.forDigit(item & 15, 16));
            }
            String sha256 = digestHex.toString();
            if (!expectedHash.isEmpty() && !expectedHash.equals(sha256)) throw new IOException("sound_integrity_failed");
            Files.move(partial.toPath(), destination.toPath(), StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
            callback.complete(received, sha256);
        } catch (Exception error) {
            final String message = error.getMessage();
            callback.fail(request.cancelled ? "sound_download_cancelled"
                    : message != null && message.contains("ENOSPC") ? "sound_storage_full"
                    : message != null && message.startsWith("sound_") ? message : "sound_download_io_failed");
        } finally {
            if (partial != null) partial.delete();
            if (request.connection != null) request.connection.disconnect();
            downloads.remove(id, request);
        }
    }

    private static void checkCancellation(Download download) throws IOException {
        if (download.cancelled) throw new IOException("sound_download_cancelled");
    }
}
