package com.hookdeveloper.hookkeys.nativo;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.util.Base64;
import android.webkit.JavascriptInterface;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import java.io.ByteArrayInputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.function.Consumer;
import java.util.zip.Deflater;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/**
 * Atualização do app antigo (WebView) para o nativo: uma página na mesma origem do antigo lê bancos, presets,
 * SF2, efeitos, músicas, gravações e o desbloqueio, e o player importa tudo ao abrir (AppModel::adoptMigration).
 * Os dados do usuário no app antigo não são apagados; só as cópias de fábrica.
 */
final class Migration {
    private static final String ORIGIN = "https://localhost/";
    private static final long SILENCE = 45_000;

    private final Activity activity;
    private final Consumer<String> status, failed;
    private final Runnable finished;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final Runnable timeout = () -> stop("O app antigo não respondeu.");
    private final File folder;
    private WebView web;
    private ZipOutputStream zip;
    private OutputStream file;
    private boolean toZip, over;

    Migration(Activity activity, Consumer<String> status, Runnable finished, Consumer<String> failed) {
        this.activity = activity;
        this.status = status;
        this.finished = finished;
        this.failed = failed;
        folder = new File(activity.getFilesDir(), "native/migration");
    }

    private static File mark(Context context) { return new File(context.getFilesDir(), "native/migrated"); }

    /** O app antigo foi usado neste aparelho e os dados ainda não vieram. */
    static boolean pending(Context context) {
        File old = new File(context.getDataDir(), "app_webview/Default");
        return !mark(context).exists() && (new File(old, "Local Storage").isDirectory() || new File(old, "IndexedDB").isDirectory());
    }

    static void markDone(Context context) {
        try {
            File mark = mark(context);
            Files.createDirectories(mark.getParentFile().toPath());
            Files.write(mark.toPath(), new byte[] {'1'});
        } catch (IOException ignored) { /* tenta de novo na próxima abertura */ }
    }

    @SuppressLint({"SetJavaScriptEnabled", "AddJavascriptInterface"})
    void start() {
        try {
            clear(folder);
            Files.createDirectories(new File(folder, "sounds").toPath());
            zip = new ZipOutputStream(new java.io.BufferedOutputStream(new FileOutputStream(new File(folder, "backup.zip")), 1 << 18));
            // O áudio não comprime: vai como está.
            zip.setLevel(Deflater.NO_COMPRESSION);
            web = new WebView(activity);
        } catch (Exception error) {
            stop(String.valueOf(error.getMessage()));
            return;
        }
        web.getSettings().setJavaScriptEnabled(true);
        web.getSettings().setDomStorageEnabled(true);
        web.addJavascriptInterface(new Bridge(), "BronzeMigration");
        web.setWebViewClient(new WebViewClient() {
            @Override
            public WebResourceResponse shouldInterceptRequest(WebView view, WebResourceRequest request) {
                String url = request.getUrl().toString();
                try {
                    if (url.equals(ORIGIN + "migration.html")) {
                        byte[] page = "<!doctype html><meta charset=utf-8><script src=/migration.js></script>".getBytes(StandardCharsets.UTF_8);
                        return new WebResourceResponse("text/html", "utf-8", new ByteArrayInputStream(page));
                    }
                    if (url.equals(ORIGIN + "migration.js"))
                        return new WebResourceResponse("text/javascript", "utf-8", activity.getAssets().open("migration/migration.js"));
                } catch (IOException ignored) { /* resposta vazia abaixo */ }
                // Nada desta página vai para a rede.
                return new WebResourceResponse("text/plain", "utf-8", new ByteArrayInputStream(new byte[0]));
            }
        });
        alive();
        web.loadUrl(ORIGIN + "migration.html");
    }

    private void alive() {
        main.removeCallbacks(timeout);
        main.postDelayed(timeout, SILENCE);
    }

    private static void clear(File target) throws IOException {
        File[] children = target.listFiles();
        if (children != null) for (File child : children) clear(child);
        Files.deleteIfExists(target.toPath());
    }

    /** As cópias de fábrica do app antigo (uns 370 MB): este app traz as suas. Nada do usuário fica aqui. */
    private void clearFactory() {
        File files = activity.getFilesDir();
        File[] copies = {new File(files, "hook-b3-v1"), new File(files, "felt-v1"), new File(files, "hook-pads-v2"),
            new File(activity.getCacheDir(), "bronze-playlist")};
        new Thread(() -> {
            for (File copy : copies) {
                try {
                    clear(copy);
                } catch (IOException ignored) { /* só ocupa espaço */ }
            }
        }).start();
    }

    /** `error` nulo: terminou bem. */
    private void stop(String error) {
        main.post(() -> {
            if (over) return;
            over = true;
            main.removeCallbacks(timeout);
            if (web != null) {
                web.destroy();
                web = null;
            }
            if (error == null) {
                markDone(activity);
                clearFactory();
                finished.run();
                return;
            }
            try {
                if (zip != null) zip.close();
            } catch (IOException ignored) { /* o arquivo sai logo abaixo */ }
            try {
                clear(folder);
            } catch (IOException ignored) { /* a próxima tentativa limpa de novo */ }
            failed.accept(error);
        });
    }

    private final class Bridge {
        @JavascriptInterface
        public String session() {
            String saved = activity.getSharedPreferences("com.hookdeveloper.hookkeys.session", Context.MODE_PRIVATE).getString("session", null);
            return saved != null ? saved : "";
        }

        @JavascriptInterface
        public void begin(String target, String name) throws IOException {
            if (!name.matches("(assets/)?[A-Za-z0-9]+\\.[A-Za-z0-9]+")) throw new IOException("Nome inválido.");
            toZip = target.equals("zip");
            if (toZip) zip.putNextEntry(new ZipEntry(name));
            else file = new FileOutputStream(new File(folder, "sounds/" + name));
        }

        @JavascriptInterface
        public void chunk(String base64) throws IOException {
            main.post(Migration.this::alive);
            (toZip ? zip : file).write(Base64.decode(base64, Base64.DEFAULT));
        }

        @JavascriptInterface
        public void end() throws IOException {
            if (toZip) zip.closeEntry();
            else file.close();
        }

        @JavascriptInterface
        public void progress(String text) {
            main.post(() -> {
                if (over) return;
                alive();
                status.accept(text);
            });
        }

        @JavascriptInterface
        public void finish(String info) throws IOException {
            zip.close();
            zip = null;
            // O info.json por último: sem ele o player ignora a pasta.
            File partial = new File(folder, "info.part");
            Files.write(partial.toPath(), info.getBytes(StandardCharsets.UTF_8));
            if (!partial.renameTo(new File(folder, "info.json"))) throw new IOException("Sem espaço livre no aparelho.");
            stop(null);
        }

        @JavascriptInterface
        public void fail(String message) { stop(message); }
    }
}
