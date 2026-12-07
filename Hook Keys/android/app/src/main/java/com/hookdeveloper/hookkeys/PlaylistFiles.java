package com.hookdeveloper.hookkeys;

import java.io.Closeable;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.HashMap;
import java.util.Map;
import java.util.UUID;

// All access is serialized on the playlist I/O executor.
final class PlaylistFiles implements Closeable {
    private final File directory;
    private final Map<String, PendingFile> uploads = new HashMap<>();

    PlaylistFiles(File cache) {
        directory = new File(cache, "bronze-playlist");
    }

    File file(String key, String extension) throws IOException {
        if (key == null || key.isEmpty() || key.length() > 1024 || extension == null ||
                !extension.matches("[a-zA-Z0-9]{1,10}")) throw new IOException("Arquivo de música inválido.");
        return new File(directory, UUID.nameUUIDFromBytes(key.getBytes(StandardCharsets.UTF_8))
                + "." + extension.toLowerCase(java.util.Locale.ROOT));
    }

    boolean begin(String key, String extension, long size) throws IOException {
        if (size <= 0) throw new IOException("Arquivo de música vazio.");
        File destination = file(key, extension);
        discard(key);
        if (destination.isFile() && destination.length() == size) return true;
        if (!directory.isDirectory() && !directory.mkdirs()) throw new IOException("Falha ao abrir o cache da playlist.");
        uploads.put(key, new PendingFile(destination, size));
        return false;
    }

    void append(String key, byte[] data) throws IOException {
        PendingFile upload = uploads.get(key);
        if (upload == null) throw new IOException("Transferência da música não iniciada.");
        try {
            if (data.length > upload.expected - upload.written) throw new IOException("Tamanho da música inválido.");
            upload.stream.write(data);
            upload.written += data.length;
        } catch (IOException e) {
            discard(key);
            throw e;
        }
    }

    void finish(String key) throws IOException {
        PendingFile upload = uploads.get(key);
        if (upload == null) throw new IOException("Transferência da música não iniciada.");
        try {
            upload.stream.close();
            if (upload.written != upload.expected) throw new IOException("A música chegou incompleta.");
            Files.move(upload.partial.toPath(), upload.destination.toPath(),
                    StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE);
        } finally {
            discard(key);
        }
    }

    void delete(String key, String extension) throws IOException {
        discard(key);
        Files.deleteIfExists(file(key, extension).toPath());
    }

    private void discard(String key) {
        PendingFile upload = uploads.remove(key);
        if (upload == null) return;
        try { upload.stream.close(); } catch (IOException ignored) {}
        upload.partial.delete();
    }

    @Override public void close() {
        for (String key : uploads.keySet().toArray(new String[0])) discard(key);
    }

    private static final class PendingFile {
        final File destination, partial;
        final FileOutputStream stream;
        final long expected;
        long written;

        PendingFile(File destination, long expected) throws IOException {
            this.destination = destination;
            this.expected = expected;
            partial = new File(destination.getParentFile(), destination.getName() + ".part");
            stream = new FileOutputStream(partial);
        }
    }
}
