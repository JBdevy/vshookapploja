package com.hookdeveloper.hookkeys.nativo;

import android.content.Context;
import android.content.pm.PackageInfo;
import java.io.BufferedReader;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.function.IntConsumer;

/** Sons de fábrica e imagens: saem do pacote para o disco, porque o motor C++ lê arquivos. */
final class Resources {
    private Resources() {}

    static File folder(Context context) { return new File(context.getFilesDir(), "resources"); }

    private static String stamp(Context context) throws Exception {
        PackageInfo info = context.getPackageManager().getPackageInfo(context.getPackageName(), 0);
        return info.getLongVersionCode() + "/" + info.lastUpdateTime;
    }

    static boolean ready(Context context) {
        try {
            File mark = new File(folder(context), "ready");
            return mark.isFile() && stamp(context).equals(new String(Files.readAllBytes(mark.toPath()), StandardCharsets.UTF_8));
        } catch (Exception error) {
            return false;
        }
    }

    /** Copia só o que falta ou mudou de tamanho; `percent` recebe 0 a 100. */
    static void install(Context context, IntConsumer percent) throws Exception {
        File target = folder(context);
        Files.deleteIfExists(new File(target, "ready").toPath());
        java.util.List<String> names = new java.util.ArrayList<>();
        java.util.List<Long> sizes = new java.util.ArrayList<>();
        long total = 0, done = 0;
        try (BufferedReader list = new BufferedReader(new InputStreamReader(context.getAssets().open("resources/files.txt"), StandardCharsets.UTF_8))) {
            for (String line; (line = list.readLine()) != null; ) {
                int tab = line.indexOf('\t');
                if (tab <= 0) continue;
                sizes.add(Long.parseLong(line.substring(0, tab)));
                names.add(line.substring(tab + 1));
                total += sizes.get(sizes.size() - 1);
            }
        }
        byte[] buffer = new byte[1 << 20];
        for (int index = 0; index < names.size(); ++index) {
            File file = new File(target, names.get(index));
            long size = sizes.get(index);
            // Arquivos grandes do mesmo tamanho são os mesmos sons; os pequenos são sempre recopiados.
            if (size > 4_000_000 && file.length() == size) {
                done += size;
            } else {
                File parent = file.getParentFile();
                if (parent != null && !parent.isDirectory() && !parent.mkdirs()) throw new IOException("Sem espaço para " + parent);
                File partial = new File(file.getPath() + ".part");
                try (InputStream in = context.getAssets().open("resources/" + names.get(index)); OutputStream out = new FileOutputStream(partial)) {
                    for (int count; (count = in.read(buffer)) > 0; ) {
                        out.write(buffer, 0, count);
                        done += count;
                        percent.accept((int) (100 * done / Math.max(1, total)));
                    }
                }
                if (partial.length() != size || !partial.renameTo(file)) throw new IOException("Cópia incompleta: " + names.get(index));
            }
            percent.accept((int) (100 * done / Math.max(1, total)));
        }
        Files.write(new File(target, "ready").toPath(), stamp(context).getBytes(StandardCharsets.UTF_8));
    }
}
