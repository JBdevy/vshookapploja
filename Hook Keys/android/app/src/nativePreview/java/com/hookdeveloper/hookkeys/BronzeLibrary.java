package com.hookdeveloper.hookkeys;

import android.content.Context;
import android.content.SharedPreferences;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.provider.OpenableColumns;
import android.util.Log;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.UUID;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * The SoundFont library of the native player (BronzeNativeAccount and the library
 * parts of BronzeNativeAppModel on iOS): the bundled catalog, the email/CPF unlock
 * used by the Android app, the download queue and the user's own SF2 files.
 */
final class BronzeLibrary {
    static final String USER_PREFIX = "user-";
    private static final String TAG = "BronzeLibrary";
    private static final String PREFERENCES = "bronze.native.library", UNLOCKED = "libraryUnlocked";
    private static final String ACTIVATION = "https://hookupdate7.up.railway.app/api/orangekey/library/activate";

    interface Listener {
        void libraryChanged();
        void libraryProgress();
    }

    static final class Category {
        final String id, name;
        final int color, order, module;
        final boolean applyDefaults;
        final JSONObject defaults;
        final List<Sound> sounds = new ArrayList<>();
        /** Library folder that gathers this category with others (Pro); null when it is its own folder. */
        final String groupId, groupName;
        final int groupColor;

        Category(JSONObject value, int index) {
            applyDefaults = value.optBoolean("applyModuleDefaults", false);
            JSONObject settings = value.optJSONObject("defaultSettings");
            defaults = settings == null ? null : settings.optJSONObject("modules1To6");
            id = value.optString("id", "category-" + index);
            name = value.optString("name", "Categoria");
            order = value.optInt("order", index + 1);
            module = value.isNull("visibleModule") ? 0 : value.optInt("visibleModule", 0);
            color = color(value.optString("color"), 0xffcd7f32);
            JSONObject group = value.optJSONObject("group");
            groupId = group == null ? null : group.optString("id");
            groupName = group == null ? null : group.optString("name");
            groupColor = group == null ? color : color(group.optString("color"), color);
        }
    }

    /** A band of the library; without a name its sounds are listed without one. */
    static final class Section {
        final String name;
        final int color;
        final List<Sound> sounds = new ArrayList<>();

        Section(String name, int color) { this.name = name; this.color = color; }
    }

    /**
     * BronzeLibraryFolder: what the library shows (Premium, Pro, Lite), with the sounds split by bands.
     * Presentation only: every sound stays in its own catalog category.
     */
    static final class Folder {
        final String id, name;
        final int color;
        final Set<String> categories = new HashSet<>();
        final List<Section> sections = new ArrayList<>();

        Folder(String id, String name, int color) { this.id = id; this.name = name; this.color = color; }

        int count() {
            int total = 0;
            for (Section section : sections) total += section.sounds.size();
            return total;
        }
    }

    static final class Sound {
        final String id, name, url, key, published, category, section;
        final long bytes;
        final int order, color;
        final JSONObject defaults;

        Sound(JSONObject value, Category category, int index) throws Exception {
            JSONObject settings = value.optJSONObject("moduleSettings");
            defaults = settings == null ? null : settings.optJSONObject("modules1To6");
            id = value.getString("id");
            name = value.getString("name");
            order = value.optInt("order", index + 1);
            url = value.getString("sf2Url");
            String hash = value.optString("sha256", "");
            bytes = value.optLong("byteSize", 0);
            published = value.optString("publishedAt", "");
            this.category = category.id;
            section = value.isNull("section") ? null : value.optString("section");
            color = section == null ? category.color : color(value.optString("color"), category.color);
            // Preserve the file keys used by earlier native builds.
            String identity = new JSONArray().put(id).put(value.optInt("assetVersion")).put(url).put(hash).put(bytes).toString();
            byte[] digest = MessageDigest.getInstance("SHA-256").digest(identity.getBytes(StandardCharsets.UTF_8));
            StringBuilder hexadecimal = new StringBuilder(digest.length * 2);
            for (byte item : digest) {
                hexadecimal.append(Character.forDigit((item >>> 4) & 15, 16));
                hexadecimal.append(Character.forDigit(item & 15, 16));
            }
            key = hexadecimal.toString();
        }
    }

    static final class UserFont {
        final String key, name;
        final File file;
        final long bytes;

        UserFont(String key, File file) {
            this.key = key;
            this.file = file;
            String fileName = file.getName();
            name = fileName.toLowerCase(java.util.Locale.ROOT).endsWith(".sf2") ? fileName.substring(0, fileName.length() - 4) : fileName;
            bytes = file.length();
        }
    }

    private final Context context;
    private final CatalogSoundFiles files;
    private final SharedPreferences preferences;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private final List<Listener> listeners = new ArrayList<>();
    private final Map<String, Sound> byKey = new HashMap<>();
    private final Set<String> free = new HashSet<>();
    private List<UserFont> userFonts = new ArrayList<>();
    List<Category> categories = Collections.emptyList();
    private final Map<String, Category> byCategory = new HashMap<>();
    private JSONObject globalDefaults;
    boolean unlocked;
    String catalogMessage = "Carregando…";

    // Download queue (downloadCatalogSounds).
    private final ArrayDeque<Sound> queue = new ArrayDeque<>();
    Sound downloading;
    private String downloadId;
    long received, expected;
    int total, completed;
    String error;
    String downloaded;

    BronzeLibrary(Context context, CatalogSoundFiles files) {
        this.context = context.getApplicationContext();
        this.files = files;
        preferences = this.context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE);
        unlocked = preferences.getBoolean(UNLOCKED, false);
        worker.execute(() -> {
            List<Category> result;
            String failure = null;
            try { result = read(); }
            catch (Exception exception) {
                Log.e(TAG, "Catalog could not be opened", exception);
                result = Collections.emptyList();
                failure = "Não foi possível ler a biblioteca instalada.";
            }
            List<UserFont> fonts = scanUserFonts();
            List<Category> loaded = result;
            String message = failure;
            main.post(() -> {
                install(loaded);
                userFonts = fonts;
                catalogMessage = message == null ? "" : message;
                changed();
            });
        });
    }

    void addListener(Listener listener) { listeners.add(listener); }

    void removeListener(Listener listener) { listeners.remove(listener); }

    void close() {
        cancel();
        worker.shutdownNow();
    }

    private void changed() { for (Listener listener : new ArrayList<>(listeners)) listener.libraryChanged(); }

    private void progressed() { for (Listener listener : new ArrayList<>(listeners)) listener.libraryProgress(); }

    // MARK: catalog

    private List<Category> read() throws Exception {
        try (InputStream input = context.getAssets().open("InstrumentCatalog.json")) {
            JSONObject payload = new JSONObject(new String(input.readAllBytes(), StandardCharsets.UTF_8));
            JSONObject settings = payload.optJSONObject("defaultSettings");
            globalDefaults = settings == null ? null : settings.optJSONObject("modules1To6");
            JSONArray list = payload.getJSONArray("categories");
            List<Category> result = new ArrayList<>();
            for (int i = 0; i < list.length(); i++) {
                JSONObject value = list.getJSONObject(i);
                Category category = new Category(value, i);
                JSONArray sounds = value.optJSONArray("sounds");
                for (int j = 0; sounds != null && j < sounds.length(); j++) {
                    JSONObject sound = sounds.getJSONObject(j);
                    if (sound.optBoolean("localOnly") || sound.optString("sf2Url").isEmpty()) continue;
                    category.sounds.add(new Sound(sound, category, j));
                }
                category.sounds.sort(Comparator.comparingInt(sound -> sound.order));
                if (!category.sounds.isEmpty()) result.add(category);
            }
            result.sort(Comparator.comparingInt(category -> category.order));
            return result;
        }
    }

    private void install(List<Category> list) {
        categories = list;
        byKey.clear();
        free.clear();
        byCategory.clear();
        for (Category category : list) {
            byCategory.put(category.id, category);
            if (!category.sounds.isEmpty()) free.add(category.sounds.get(0).id);
            for (Sound sound : category.sounds) byKey.put(sound.key, sound);
        }
    }

    private static int color(String hex, int fallback) {
        if (hex == null || hex.length() != 7 || hex.charAt(0) != '#') return fallback;
        try { return 0xff000000 | Integer.parseInt(hex.substring(1), 16); } catch (NumberFormatException error) { return fallback; }
    }

    List<Category> categories(int module) {
        List<Category> result = new ArrayList<>();
        for (Category category : categories) if (category.module == 0 || category.module == module + 1) result.add(category);
        return result;
    }

    List<Folder> folders(int module) {
        List<Folder> result = new ArrayList<>();
        for (Category category : categories(module)) {
            String id = category.groupId == null ? category.id : category.groupId;
            Folder folder = null;
            for (Folder value : result) if (value.id.equals(id)) folder = value;
            if (folder == null) {
                folder = new Folder(id, category.groupName == null ? category.name : category.groupName, category.groupColor);
                result.add(folder);
            }
            folder.categories.add(category.id);
            int first = folder.sections.size();
            for (Sound sound : category.sounds) {
                String name = sound.section != null ? sound.section : category.groupId == null ? null : category.name;
                Section section = null;
                for (Section value : folder.sections.subList(first, folder.sections.size()))
                    if (java.util.Objects.equals(value.name, name)) section = value;
                if (section == null) {
                    section = new Section(name, sound.color);
                    folder.sections.add(section);
                }
                section.sounds.add(sound);
            }
        }
        return result;
    }

    Sound sound(String key) { return key == null ? null : byKey.get(key); }

    /** BronzePedalNoise / BronzeReleaseNoise: Grand Piano and Upright, and the Grand Pianos and Upright bands of Premium. */
    private static final Set<String> PEDAL_CATEGORIES = new HashSet<>(java.util.Arrays.asList("category-01", "category-02"));
    private static final Set<String> PEDAL_NAMES = new HashSet<>(java.util.Arrays.asList(
        "grand piano", "grand pianos", "upright", "upright piano", "upright pianos"));
    private static final Set<String> PREMIUM_PIANO_SECTIONS = new HashSet<>(java.util.Arrays.asList("grand pianos", "grand piano", "upright"));

    boolean pedalNoise(String key) {
        Sound sound = sound(key);
        if (sound == null) return false;
        if (PEDAL_CATEGORIES.contains(sound.category)) return true;
        Category category = byCategory.get(sound.category);
        String name = category == null ? "" : category.name.toLowerCase(java.util.Locale.ROOT);
        if (PEDAL_NAMES.contains(name)) return true;
        if (!sound.category.equals("category-20") && !name.equals("premium")) return false;
        return sound.section != null && PREMIUM_PIANO_SECTIONS.contains(sound.section.toLowerCase(java.util.Locale.ROOT));
    }

    boolean releaseNoise(String key) { return pedalNoise(key); }

    /**
     * selectingLibrarySound: a module that had no sound, or changes category, takes the catalog
     * defaults of the new sound (or the factory pages); otherwise its pages stay. Null keeps them.
     */
    JSONObject moduleDefaults(int module, String previousKey, String nextKey, JSONObject factory) {
        Sound previous = sound(previousKey), next = sound(nextKey);
        String before = previous == null ? null : previous.category, after = next == null ? null : next.category;
        if (previousKey != null && java.util.Objects.equals(before, after)) return null;
        Category category = next == null ? null : byCategory.get(next.category);
        if (category == null || !category.applyDefaults) return factory;
        try {
            JSONObject values = BronzeCatalogDefaults.merge(BronzeCatalogDefaults.merge(globalDefaults, category.defaults), next.defaults);
            return BronzeCatalogDefaults.fromPortable(values, factory, module);
        } catch (Exception error) {
            Log.e(TAG, "Catalog defaults could not be read", error);
            return factory;
        }
    }

    /** Without the unlock only the first sound of each category is available (the web player's demo sounds). */
    boolean canAccess(Sound sound) { return unlocked || free.contains(sound.id); }

    List<Sound> available() {
        List<Sound> result = new ArrayList<>();
        for (Category category : categories) for (Sound sound : category.sounds) if (canAccess(sound)) result.add(sound);
        return result;
    }

    long availableBytes() {
        long bytes = 0;
        for (Sound sound : available()) bytes += Math.max(0, sound.bytes);
        return bytes;
    }

    File file(Sound sound) { return files.file(sound.key); }

    boolean installed(Sound sound) { return file(sound).isFile(); }

    boolean allInstalled() {
        List<Sound> sounds = available();
        if (sounds.isEmpty()) return false;
        for (Sound sound : sounds) if (!installed(sound)) return false;
        return true;
    }

    // MARK: unlock (BronzeNativeAccount.unlockLibrary)

    interface Result { void done(String error); }

    void activate(String email, String cpf, Result result) {
        worker.execute(() -> {
            String failure = null;
            HttpURLConnection connection = null;
            try {
                connection = (HttpURLConnection) new URL(ACTIVATION).openConnection();
                connection.setRequestMethod("POST");
                connection.setConnectTimeout(25000);
                connection.setReadTimeout(25000);
                connection.setUseCaches(false);
                connection.setInstanceFollowRedirects(false);
                connection.setDoOutput(true);
                connection.setRequestProperty("Content-Type", "application/json");
                connection.setRequestProperty("Accept", "application/json");
                byte[] body = new JSONObject().put("email", email.trim()).put("cpf", cpf.trim()).toString().getBytes(StandardCharsets.UTF_8);
                try (OutputStream output = connection.getOutputStream()) { output.write(body); }
                int status = connection.getResponseCode();
                InputStream stream = status >= 200 && status < 300 ? connection.getInputStream() : connection.getErrorStream();
                String text = "";
                if (stream != null) try (InputStream input = stream) { text = new String(input.readAllBytes(), StandardCharsets.UTF_8); }
                JSONObject response = text.isEmpty() ? new JSONObject() : new JSONObject(text);
                if (status < 200 || status >= 300 || !response.optBoolean("ok") || !response.optBoolean("libraryUnlocked")) {
                    failure = response.optString("error", "Não foi possível validar o cadastro agora.");
                    if (failure.isEmpty()) failure = "Não foi possível validar o cadastro agora.";
                }
            } catch (Exception exception) {
                failure = "Não foi possível conectar. Tente novamente.";
            } finally {
                if (connection != null) connection.disconnect();
            }
            String message = failure;
            main.post(() -> {
                if (message == null) {
                    preferences.edit().putBoolean(UNLOCKED, true).apply();
                    unlocked = true;
                    changed();
                }
                result.done(message);
            });
        });
    }

    // MARK: downloads (downloadCatalogSounds / cancelCatalogDownload)

    boolean queued(Sound sound) {
        if (downloading != null && downloading.id.equals(sound.id)) return true;
        for (Sound item : queue) if (item.id.equals(sound.id)) return true;
        return false;
    }

    void download(List<Sound> sounds) {
        error = null;
        int added = 0;
        for (Sound sound : sounds) {
            if (!canAccess(sound) || queued(sound) || installed(sound)) continue;
            queue.add(sound);
            added++;
        }
        if (added == 0) { changed(); return; }
        if (downloading != null) total += added;
        else { total = added; completed = 0; next(); }
        changed();
    }

    private void next() {
        downloading = queue.poll();
        received = 0;
        if (downloading == null) { downloadId = null; total = 0; completed = 0; changed(); return; }
        Sound sound = downloading;
        expected = 0;
        String id = UUID.randomUUID().toString();
        downloadId = id;
        try {
            files.start(id, sound.key, sound.url, new CatalogSoundFiles.Callback() {
                @Override public void progress(long bytes, long size) {
                    main.post(() -> {
                        if (!id.equals(downloadId)) return;
                        received = bytes;
                        if (size > 0) expected = size;
                        progressed();
                    });
                }
                @Override public void complete(long bytes, String sha256) {
                    main.post(() -> {
                        if (!id.equals(downloadId)) return;
                        completed++;
                        downloaded = sound.id;
                        next();
                    });
                }
                @Override public void fail(String reason) {
                    main.post(() -> {
                        if (!id.equals(downloadId)) return;
                        if (!"sound_download_cancelled".equals(reason)) error = sound.name + ": " + failure(reason);
                        queue.clear();
                        next();
                    });
                }
            });
        } catch (IllegalArgumentException exception) {
            error = sound.name + ": " + failure(exception.getMessage());
            queue.clear();
            downloading = null;
            downloadId = null;
            total = 0;
        }
        changed();
    }

    private static String failure(String reason) {
        if (reason == null) return "Não foi possível baixar o timbre. Tente novamente.";
        if (reason.equals("sound_storage_full")) return "Espaço insuficiente para baixar o timbre.";
        if (reason.equals("sound_integrity_failed")) return "O arquivo recebido não é um timbre SF2 válido.";
        if (reason.equals("sound_download_incomplete")) return "O download do timbre veio incompleto. Tente baixar novamente.";
        if (reason.startsWith("sound_download_failed:")) return "O servidor do arquivo respondeu HTTP " + reason.substring(22) + ". Tente baixar novamente.";
        if (reason.equals("sound_catalog_url_invalid")) return "Este timbre não está disponível para download.";
        return "Não foi possível baixar o timbre. Tente novamente.";
    }

    void cancel() {
        queue.clear();
        if (downloadId != null) files.cancel(downloadId);
    }

    double overall() {
        if (total <= 0) return 0;
        double current = expected > 0 ? Math.min(1, received / (double) expected) : 0;
        return Math.min(1, (completed + current) / total);
    }

    /** Deletes downloaded catalog files; returns the keys of the removed sounds. */
    Set<String> remove(List<Sound> sounds) {
        Set<String> keys = new HashSet<>();
        for (Sound sound : sounds) {
            File file = file(sound);
            if (file.isFile() && !file.delete()) { error = "Não foi possível apagar o timbre " + sound.name + "."; continue; }
            keys.add(sound.key);
            if (sound.id.equals(downloaded)) downloaded = null;
        }
        changed();
        return keys;
    }

    // MARK: user SF2 (importSoundFont / removeUserSoundFont)

    static File userDirectory(Context context) {
        return new File(new File(context.getFilesDir(), "BronzeKeys"), "UserSoundFonts");
    }

    static File userFile(Context context, String key) {
        String id = key.substring(USER_PREFIX.length());
        if (!id.matches("[a-f0-9-]{36}")) return null;
        File[] list = new File(userDirectory(context), id).listFiles((dir, name) -> name.toLowerCase(java.util.Locale.ROOT).endsWith(".sf2"));
        return list != null && list.length > 0 ? list[0] : null;
    }

    private List<UserFont> scanUserFonts() {
        List<UserFont> result = new ArrayList<>();
        File[] directories = userDirectory(context).listFiles(File::isDirectory);
        if (directories == null) return result;
        for (File directory : directories) {
            String key = USER_PREFIX + directory.getName();
            File file = userFile(context, key);
            if (file != null) result.add(new UserFont(key, file));
        }
        result.sort(Comparator.comparing(font -> font.name.toLowerCase(java.util.Locale.ROOT)));
        return result;
    }

    List<UserFont> userFonts() { return userFonts; }

    /** A backup wrote new SF2 folders: the list is read again. */
    void rescanUserFonts() {
        worker.execute(() -> {
            List<UserFont> fonts = scanUserFonts();
            main.post(() -> { userFonts = fonts; changed(); });
        });
    }

    /** The catalog sound with this id (backups name catalog sounds by id). */
    Sound soundById(String id) {
        for (Category category : categories) for (Sound sound : category.sounds) if (sound.id.equals(id)) return sound;
        return null;
    }

    long userBytes() {
        long bytes = 0;
        for (UserFont font : userFonts) bytes += font.bytes;
        return bytes;
    }

    UserFont userFont(String key) {
        for (UserFont font : userFonts) if (font.key.equals(key)) return font;
        return null;
    }

    interface Imported { void done(UserFont font, String error); }

    /** Copies a chosen .sf2 into the app's own storage; the original stays where it is. */
    void importFont(Uri uri, Imported result) {
        worker.execute(() -> {
            String name = displayName(uri);
            UserFont font = null;
            String failure = null;
            File directory = new File(userDirectory(context), UUID.randomUUID().toString());
            try {
                if (name == null || !name.toLowerCase(java.util.Locale.ROOT).endsWith(".sf2")) throw new IOException("Selecione um arquivo .sf2.");
                String safe = name.replaceAll("[\\\\/:*?\"<>|\\u0000]", "_").trim();
                if (safe.length() > 120) safe = safe.substring(safe.length() - 120);
                if (!directory.mkdirs()) throw new IOException("Não foi possível guardar o SF2.");
                File destination = new File(directory, safe);
                try (InputStream input = context.getContentResolver().openInputStream(uri);
                     OutputStream output = new FileOutputStream(destination)) {
                    if (input == null) throw new IOException("Não foi possível abrir o arquivo.");
                    byte[] header = new byte[12];
                    int read = 0;
                    while (read < 12) { int n = input.read(header, read, 12 - read); if (n < 0) break; read += n; }
                    if (read != 12 || header[0] != 'R' || header[1] != 'I' || header[2] != 'F' || header[3] != 'F'
                        || header[8] != 's' || header[9] != 'f' || header[10] != 'b' || header[11] != 'k') {
                        throw new IOException("O arquivo não é um timbre SF2 válido.");
                    }
                    output.write(header);
                    byte[] buffer = new byte[256 * 1024];
                    for (int n; (n = input.read(buffer)) != -1;) output.write(buffer, 0, n);
                }
                font = new UserFont(USER_PREFIX + directory.getName(), destination);
            } catch (Exception exception) {
                failure = exception instanceof IOException && exception.getMessage() != null
                    && !exception.getMessage().contains("ENOSPC") ? exception.getMessage() : "Não foi possível copiar o SF2.";
                File[] leftovers = directory.listFiles();
                if (leftovers != null) for (File leftover : leftovers) leftover.delete();
                directory.delete();
            }
            UserFont imported = font;
            String message = failure;
            main.post(() -> {
                if (imported != null) {
                    List<UserFont> next = new ArrayList<>(userFonts);
                    next.add(imported);
                    next.sort(Comparator.comparing(item -> item.name.toLowerCase(java.util.Locale.ROOT)));
                    userFonts = next;
                    changed();
                }
                result.done(imported, message);
            });
        });
    }

    private String displayName(Uri uri) {
        try (android.database.Cursor cursor = context.getContentResolver().query(uri, new String[]{OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (cursor != null && cursor.moveToFirst()) return cursor.getString(0);
        } catch (Exception ignored) { }
        String path = uri.getLastPathSegment();
        return path == null ? null : path.substring(path.lastIndexOf('/') + 1);
    }

    boolean removeUser(UserFont font) {
        File[] list = font.file.getParentFile() == null ? null : font.file.getParentFile().listFiles();
        if (list != null) for (File file : list) file.delete();
        if (font.file.getParentFile() != null) font.file.getParentFile().delete();
        if (font.file.exists()) return false;
        List<UserFont> next = new ArrayList<>(userFonts);
        next.remove(font);
        userFonts = next;
        changed();
        return true;
    }
}
