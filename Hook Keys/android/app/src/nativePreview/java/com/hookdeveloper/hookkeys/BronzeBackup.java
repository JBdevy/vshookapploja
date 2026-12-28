package com.hookdeveloper.hookkeys;

import android.content.Context;
import android.util.Base64;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Enumeration;
import java.util.HashMap;
import java.util.HashSet;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.TreeSet;
import java.util.UUID;
import java.util.zip.CRC32;
import java.util.zip.Deflater;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;
import java.util.zip.ZipOutputStream;

/**
 * BronzePortableBackup: the "bronze-keys" v1 ZIP shared by the iOS app and the Android
 * players (manifest.json plus the user's SF2, FX and playlist files). Paths in the ZIP are
 * logical names, never destinations: every file is written under a new folder of the app.
 */
final class BronzeBackup {
    static final String FILENAME = "Bronze Keys.zip";
    static final String[] BANK_IDS = {"A", "B", "C", "D", "E", "F"};
    private static final Set<String> ANDROID_VIEW_KEYS = new HashSet<>(Arrays.asList("bottomView", "keyboardMidiSlot", "keyboardStyle", "padBankSelections"));
    private static final String[] NOTES = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    private static final String[][] OUTPUT_BUSES = {{"0", "music"}, {"1", "pads"}, {"2", "effects"}, {"4", "master"}};
    private static final long MAX_TOTAL = 32L * 1024 * 1024 * 1024, MAX_MANIFEST = 32L * 1024 * 1024;

    private BronzeBackup() {}

    /** BronzeMIDITarget.globalPrefixes: comandos que o Remap não separa por preset. */
    static final Set<String> GLOBAL_MIDI_PREFIXES = new HashSet<>(Arrays.asList("tempo", "tap", "click", "transport", "output",
        "padLow", "padHigh", "preset-slot", "bank", "bank-step", "note"));

    /** BronzePortableBackup.remapKeys: os controles de módulo que o Remap guarda por preset (fora o volume). */
    static boolean isRemapTarget(String target) {
        String prefix = target.split(":", 2)[0];
        return !target.isEmpty() && !GLOBAL_MIDI_PREFIXES.contains(prefix) && !target.startsWith("fader:");
    }

    /** BronzePortableBackup.remapBase: "remap:A:3:module:..." → "module:...". */
    static String remapBase(String key) {
        String[] parts = key.split(":", 4);
        return parts.length == 4 && parts[0].equals("remap") ? parts[3] : null;
    }

    /** BronzePortableBackup.midiKeys: Apple MIDI targets and their portable names. */
    static Map<String, String> midiKeys(int synthControls) {
        Map<String, String> keys = new LinkedHashMap<>();
        keys.put("tempo:-", "metronome:decrease"); keys.put("tempo:+", "metronome:increase"); keys.put("tap", "metronome:tap");
        keys.put("click", "metronome:toggle"); keys.put("padLow", "pads:low-cutoff"); keys.put("padHigh", "pads:high-cutoff");
        keys.put("rotary", "module-control:7:rotary:toggle"); keys.put("bank-step:-1", "bank-step:-1"); keys.put("bank-step:1", "bank-step:1");
        String[] outputs = {"output:music", "output:pads", "output:effects", "metronome:volume", "output:master"};
        for (int i = 0; i < outputs.length; i++) keys.put("output:" + i, outputs[i]);
        String[][] groups = {{"env", "attackMs", "releaseMs", "holdMs", "decayMs"}, {"reverb", "reverb:mix", "reverb:decay"},
            {"delay", "delay:milliseconds", "delay:feedback", "delay:mix"}};
        String[][] processors = {{"Compressor", "compressor", "thresholdDb", "ratio", "attackMs", "releaseMs", "gainDb", "mix"},
            {"Chorus", "chorus", "rateHz", "depth", "mix"}, {"Vibes", "lofi", "rateHz", "amountSemitones", "noiseDb"}};
        String[][] pulse = {{"Gate", "gate"}, {"Depth", "depth"}, {"Attack", "attackMs"}, {"Release", "releaseMs"}, {"Swing", "swing"}};
        String[] tone = {"cutoff", "", "cutoffEnvelope:attackMs", "cutoffEnvelope:decayMs", "cutoffEnvelope:sustain", "cutoffEnvelope:releaseMs", "cutoffEnvelope:depthOctaves"};
        for (int module = 0; module < 8; module++) {
            int n = module + 1;
            String prefix = "module-control:" + n + ":";
            keys.put("fader:" + module, "module:" + n);
            keys.put("on:" + module, "power:" + n);
            keys.put("solo:" + module, "solo:" + n);
            for (String[] group : groups) for (int i = 1; i < group.length; i++) keys.put(group[0] + ":" + module + ":" + (i - 1), prefix + group[i]);
            for (String[] processor : processors) for (int i = 2; i < processor.length; i++) {
                keys.put("fx:" + module + ":" + processor[0] + ":" + (i - 2), prefix + processor[1] + ":" + processor[i]);
            }
            for (String key : new String[]{"gate", "swing"}) keys.put("arp:" + module + ":" + key, prefix + "arpeggiator:" + key);
            for (String[] entry : pulse) keys.put("pulse:" + module + ":" + entry[0], prefix + "tranceGate:" + entry[1]);
            for (int i = 0; i < tone.length; i++) if (!tone[i].isEmpty()) keys.put("tone:" + module + ":" + i, prefix + tone[i]);
        }
        for (int i = 0; i < BANK_IDS.length; i++) keys.put("bank:" + i, "bank:" + BANK_IDS[i]);
        for (int i = 0; i < 16; i++) keys.put("preset-slot:" + i, "preset:" + (i + 1));
        for (int i = 0; i < 9; i++) keys.put("drawbar:" + i, "module-control:7:organ:drawbar:" + i);
        for (String[] entry : new String[][]{{"Slow", "slowHz"}, {"Fast", "fastHz"}, {"Acceleration", "rampSeconds"}, {"Depth", "depth"}}) {
            keys.put("rotaryParam:0:" + entry[0], "module-control:7:rotary:" + entry[1]);
        }
        for (int i = 0; i < synthControls; i++) keys.put("catsynth:" + i, "module-control:8:synth:cat" + i);
        return keys;
    }

    static double db(double fader) { return fader <= 0 ? -90 : 36 * fader - 36; }
    static double fader(double db) { return Math.min(BronzeDeck.MAX_FADER, Math.max(0, (db + 36) / 36)); }

    static boolean isFileName(String name) {
        if (name == null || name.isEmpty() || name.equals(".") || name.equals("..")) return false;
        if (name.getBytes(StandardCharsets.UTF_8).length > 240) return false;
        for (int i = 0; i < name.length(); i++) {
            char c = name.charAt(i);
            if (c == '/' || c == '\\' || c == ':' || Character.isISOControl(c)) return false;
        }
        return true;
    }

    private static String extension(String name) {
        int dot = name.lastIndexOf('.');
        return dot < 0 ? "" : name.substring(dot + 1).toLowerCase(Locale.ROOT);
    }

    private static boolean validAssetName(String name, boolean font) {
        String ext = extension(name);
        return font ? ext.equals("sf2") : Arrays.asList(BronzeDeck.MEDIA_EXTENSIONS).contains(ext);
    }

    /** What the deck and the library tell the backup about files. */
    interface Files {
        /** The SF2 of a module key: catalog files answer their catalog id, other files are user assets. */
        File soundFile(String key);
        String catalogId(String key);
        File mediaFile(String key);
        int synthBankRevision();
        int synthControls();
    }

    // MARK: export

    static void export(JSONObject session, Files files, boolean seamless, boolean liteMode, OutputStream output) throws Exception {
        JSONObject workspace = session.optJSONObject("workspace");
        if (workspace == null) workspace = new JSONObject();
        JSONObject assets = new JSONObject();
        Map<String, File> sources = new LinkedHashMap<>();
        Map<String, String> userRefs = new HashMap<>();

        JSONObject android = new JSONObject();
        String stored = workspace.optString("portableAndroidSettings", "");
        if (!stored.isEmpty()) {
            try { android = new JSONObject(new String(Base64.decode(stored, Base64.DEFAULT), StandardCharsets.UTF_8)); }
            catch (Exception ignored) { android = new JSONObject(); }
        }
        JSONObject numbers = copy(android.optJSONObject("ccMappings"));
        JSONObject mappingSources = copy(android.optJSONObject("ccMappingSources"));
        JSONObject mappingOptions = copy(android.optJSONObject("ccMappingOptions"));
        JSONObject midi = workspace.optJSONObject("midi");
        if (midi == null) midi = new JSONObject().put("presetCompatibilityMode", 0).put("compatibility", false)
            .put("controls", new JSONObject()).put("notes", new JSONArray());
        Map<String, String> midiKeys = midiKeys(files.synthControls());
        JSONObject controls = midi.optJSONObject("controls");
        if (controls != null) for (Iterator<String> it = controls.keys(); it.hasNext();) {
            String target = it.next();
            String key = midiKeys.get(target);
            JSONObject mapping = controls.optJSONObject(target);
            if (key != null && mapping != null) addMapping(mapping, key, numbers, mappingSources, mappingOptions);
        }
        JSONArray notes = midi.optJSONArray("notes");
        for (int i = 0; notes != null && i < notes.length(); i++) {
            JSONObject note = notes.optJSONObject(i);
            if (note == null) continue;
            int item = note.optInt("item"), bank = note.optInt("bank");
            String key = note.optInt("kind") == 1
                ? "pad:" + (bank == 0 ? "A" : "B") + ":" + NOTES[Math.max(0, Math.min(11, item))]
                : "effect:" + (bank + 1) + ":" + (item + 1);
            numbers.put(key, note.optInt("note"));
        }

        Map<Integer, JSONObject> faders = bankFaders(workspace.opt("bankFaders"));
        JSONArray bankNames = workspace.optJSONArray("presetBankNames");
        JSONArray presets = session.optJSONArray("presets");
        Integer active = session.isNull("activePreset") || !session.has("activePreset") ? null : session.optInt("activePreset");
        JSONObject banks = new JSONObject();
        for (int b = 0; b < BANK_IDS.length; b++) {
            String id = BANK_IDS[b];
            JSONObject bankFaders = faders.get(b);
            JSONArray rows = new JSONArray();
            for (int s = 0; s < 16; s++) {
                JSONObject slot = presets == null ? null : presets.optJSONObject(b * 16 + s);
                if (slot == null) slot = new JSONObject().put("name", "Empty").put("color", 0);
                JSONArray modules = new JSONArray();
                JSONArray stored2 = slot.optJSONArray("modules");
                for (int m = 0; stored2 != null && m < stored2.length(); m++) {
                    JSONObject module = stored2.optJSONObject(m);
                    if (module == null) module = new JSONObject();
                    JSONObject row = portableModule(module, m, files.synthBankRevision());
                    String key = module.isNull("soundFontKey") ? null : module.optString("soundFontKey", null);
                    File file = key == null ? null : files.soundFile(key);
                    if (file != null && file.isFile()) {
                        String catalog = files.catalogId(key);
                        String ref;
                        if (catalog != null) ref = "fixed:" + catalog;
                        else {
                            ref = userRefs.get(key);
                            if (ref == null) {
                                // Android keeps user SF2 in UserSoundFonts/<uuid>/: the folder is the shared id.
                                String folder = file.getParentFile() == null ? "" : file.getParentFile().getName();
                                ref = "user:" + (folder.matches("[a-fA-F0-9-]{36}") ? folder.toUpperCase(Locale.ROOT) : UUID.randomUUID().toString().toUpperCase(Locale.ROOT));
                                userRefs.put(key, ref);
                            }
                            addAsset(ref, file, assets, sources);
                        }
                        row.put("timbreId", ref);
                        String name = module.optString("androidSoundName", "");
                        row.put("timbreName", name.isEmpty() ? stripExtension(file.getName()) : name);
                    }
                    modules.put(row);
                }
                JSONObject row = new JSONObject().put("name", slot.optString("name", "Empty"))
                    .put("colorIndex", slot.optInt("color", 0)).put("modules", modules);
                JSONObject mappings = slot.optJSONObject("faderMappings");
                if (mappings != null) {
                    row.put("appleFaders", mappings);
                    for (int number = 0; number < 8; number++) {
                        JSONObject mapping = mappings.optJSONObject("fader:" + number);
                        if (mapping != null) addMapping(mapping, "module-bank:" + id + ":" + (s + 1) + ":" + (number + 1), numbers, mappingSources, mappingOptions);
                    }
                    for (Iterator<String> it = mappings.keys(); it.hasNext();) {
                        String target = it.next();
                        String key = isRemapTarget(target) ? midiKeys.get(target) : null;
                        JSONObject mapping = key == null ? null : mappings.optJSONObject(target);
                        if (mapping != null) addMapping(mapping, "remap:" + id + ":" + (s + 1) + ":" + key, numbers, mappingSources, mappingOptions);
                    }
                }
                rows.put(row);
            }
            JSONArray volumes = new JSONArray();
            JSONArray storedVolumes = bankFaders == null ? null : bankFaders.optJSONArray("volumes");
            for (int i = 0; i < 8; i++) volumes.put(db(storedVolumes != null && storedVolumes.length() == 8 ? storedVolumes.optDouble(i, 1) : 1));
            String name = bankNames != null && b < bankNames.length() ? bankNames.optString(b, id) : id;
            JSONObject bank = new JSONObject().put("name", name)
                .put("faderMode", bankFaders == null ? "default" : bankFaders.optString("mode", "default"))
                .put("masterVolumes", volumes).put("presets", rows);
            if (active != null && active / 16 == b) bank.put("selectedPreset", active % 16 + 1);
            banks.put(id, bank);
        }

        JSONObject fxNames = new JSONObject(), fxPads = new JSONObject();
        JSONArray fxBanks = workspace.optJSONArray("fxBanks");
        for (int b = 0; fxBanks != null && b < fxBanks.length(); b++) {
            JSONObject entry = fxBanks.optJSONObject(b);
            if (entry == null) continue;
            String id = String.valueOf(b + 1);
            fxNames.put(id, entry.optString("name", "FX " + id));
            JSONArray pads = entry.optJSONArray("pads"), rows = new JSONArray();
            for (int i = 0; pads != null && i < pads.length(); i++) {
                JSONObject pad = pads.optJSONObject(i);
                if (pad == null) pad = new JSONObject();
                String key = pad.isNull("key") ? null : pad.optString("key", null);
                if (key != null) {
                    File file = files.mediaFile(key);
                    if (file != null && file.isFile()) addAsset("fx:" + id + ":" + (i + 1), file, assets, sources);
                }
                rows.put(new JSONObject().put("name", pad.optString("name", "FX " + (i + 1)))
                    .put("triggerMode", pad.isNull("triggerMode") ? "toggle" : pad.optString("triggerMode", "toggle"))
                    .put("gateRelease", pad.isNull("gateRelease") ? "infinite" : pad.optString("gateRelease", "infinite"))
                    .put("volumeDb", pad.optDouble("gainDb", 0)).put("colorIndex", pad.optInt("color", 0)));
            }
            fxPads.put(id, rows);
        }

        JSONObject organ = new JSONObject();
        JSONArray drawbars = session.optJSONArray("organDrawbars");
        boolean cabinet = session.optBoolean("organCabinetEnabled", true);
        organ.put("organ", new JSONObject().put("drawbars", drawbars == null ? new JSONArray("[8,8,8,0,0,0,0,0,0]") : drawbars).put("cabinetEnabled", cabinet));
        JSONObject rotary = session.optJSONObject("organRotary");
        int speed = rotary != null ? rotary.optInt("speed", 1) : session.optBoolean("organRotaryFast", false) ? 2 : 1;
        organ.put("rotary", new JSONObject().put("speed", new String[]{"brake", "slow", "fast"}[Math.max(0, Math.min(2, speed))])
            .put("slowHz", rotary == null ? 1.12 : rotary.optDouble("slowHz", 1.12)).put("fastHz", rotary == null ? 7.75 : rotary.optDouble("fastHz", 7.75))
            .put("rampSeconds", rotary == null ? 1.2 : rotary.optDouble("rampSeconds", 1.2))
            .put("depth", (rotary == null ? 1 : rotary.optDouble("depth", 1)) * 100).put("cabinetEnabled", cabinet));

        int bankIndex = Math.max(0, Math.min(BANK_IDS.length - 1, session.optInt("bank", 0)));
        JSONObject state = new JSONObject().put("version", 1).put("activeBank", BANK_IDS[bankIndex]).put("banks", banks)
            .put("organModuleSettings", organ).put("effectBankNames", fxNames).put("effectPads", fxPads)
            .put("activeEffectBank", String.valueOf(workspace.optInt("fxBank", 0) + 1));
        for (String key : ANDROID_VIEW_KEYS) if (android.has(key)) state.put(key, android.get(key));
        state.put("ccMappings", numbers).put("ccMappingSources", mappingSources).put("ccMappingOptions", mappingOptions);
        state.put("presetCompatibilityMode", midi.optInt("presetCompatibilityMode", midi.optBoolean("compatibility") ? 1 : 0));
        state.put("appleMidi", midi);

        // Playlists: every library file is an asset; the lists name them by library id.
        BronzePlaylists playlists = new BronzePlaylists();
        playlists.read(workspace);
        List<BronzePlaylists.Track> library = playlists.allLibrary();
        for (BronzePlaylists.Track track : library) {
            File file = files.mediaFile(track.key);
            if (file == null || !file.isFile()) throw new IOException("A música " + track.name + " não foi encontrada no app.");
            addAsset("track:" + track.id, file, assets, sources);
        }
        state.put("playlistLibrary", playlistLibrary(playlists, library));
        BronzePlaylists.Playlist selected = playlists.playlist(playlists.selectedPlaylist);
        if (selected != null) {
            state.put("tracksActivePlaylistId", BronzePlaylists.LIBRARY.equals(selected.id) ? "all" : selected.id);
            state.put("tracksAutoEnabled", selected.autoAdvance);
            state.put("tracksLoopEnabled", selected.repeatEnabled);
            for (BronzePlaylists.Track song : selected.tracks) if (song.id.equals(playlists.selectedTrack)) {
                for (BronzePlaylists.Track file : library) if (file.key.equals(song.key)) { state.put("tracksSelectedId", file.id); break; }
            }
        }
        exportPerformance(session, workspace, state);
        state.put("seamlessPresetSwitching", seamless).put("liteMode", liteMode);

        byte[] manifest = new JSONObject().put("format", "bronze-keys").put("version", 1).put("state", state).put("assets", assets)
            .toString().getBytes(StandardCharsets.UTF_8);
        if (manifest.length > MAX_MANIFEST) throw new IOException("O backup ficou grande demais.");
        ZipOutputStream zip = new ZipOutputStream(output);
        zip.setLevel(Deflater.DEFAULT_COMPRESSION);
        zip.putNextEntry(new ZipEntry("manifest.json"));
        zip.write(manifest);
        zip.closeEntry();
        // Audio and SF2 hardly compress: they are stored as they are.
        zip.setLevel(Deflater.NO_COMPRESSION);
        byte[] buffer = new byte[256 * 1024];
        for (Map.Entry<String, File> source : sources.entrySet()) {
            zip.putNextEntry(new ZipEntry(source.getKey()));
            try (InputStream input = new FileInputStream(source.getValue())) {
                int count;
                while ((count = input.read(buffer)) >= 0) zip.write(buffer, 0, count);
            }
            zip.closeEntry();
        }
        zip.finish();
        output.flush();
    }

    private static String stripExtension(String name) {
        int dot = name.lastIndexOf('.');
        return dot <= 0 ? name : name.substring(0, dot);
    }

    private static JSONObject copy(JSONObject value) throws JSONException {
        return value == null ? new JSONObject() : new JSONObject(value.toString());
    }

    private static void addAsset(String id, File file, JSONObject assets, Map<String, File> sources) throws Exception {
        if (assets.has(id)) return;
        if (!isFileName(file.getName()) || !file.isFile()) throw new IOException("Arquivo inválido: " + file.getName());
        String path = "assets/" + sources.size() + "." + extension(file.getName());
        sources.put(path, file);
        assets.put(id, new JSONObject().put("path", path).put("name", file.getName()));
    }

    private static void addMapping(JSONObject mapping, String key, JSONObject numbers, JSONObject sources, JSONObject options) throws JSONException {
        numbers.put(key, mapping.optInt("controller"));
        int channel = mapping.optInt("channel", 0);
        if (channel > 0) {
            String device = mapping.optString("device", "");
            sources.put(key, new JSONObject().put("channel", channel).put("device", device.isEmpty() ? JSONObject.NULL : device));
        }
        JSONObject option = new JSONObject().put("minimumPercent", mapping.optDouble("minimum", 0) * 100)
            .put("maximumPercent", mapping.optDouble("maximum", 1) * 100).put("inverted", mapping.optBoolean("inverted", false));
        if (mapping.optBoolean("program", false)) option.put("program", true);
        options.put(key, option);
    }

    /** Swift encodes [Int: BronzeBankFaders] as [key, value, key, value]. */
    static Map<Integer, JSONObject> bankFaders(Object value) {
        Map<Integer, JSONObject> entries = new HashMap<>();
        if (value instanceof JSONArray) {
            JSONArray list = (JSONArray) value;
            for (int i = 0; i + 1 < list.length(); i += 2) {
                JSONObject entry = list.optJSONObject(i + 1);
                if (entry != null) entries.put(list.optInt(i, -1), entry);
            }
        } else if (value instanceof JSONObject) {
            JSONObject map = (JSONObject) value;
            for (Iterator<String> names = map.keys(); names.hasNext();) {
                String name = names.next();
                try { entries.put(Integer.parseInt(name), map.getJSONObject(name)); } catch (Exception ignored) { }
            }
        }
        return entries;
    }

    /**
     * portableModule: the exact module travels as appleModule (iOS and this player restore it);
     * the portable header keeps what every player reads (power, volume, range and inputs).
     */
    static JSONObject portableModule(JSONObject module, int index, int synthRevision) throws JSONException {
        JSONObject p = module.optJSONObject("performance");
        if (p == null) p = new JSONObject();
        JSONObject settings = new JSONObject();
        if (index == 7) {
            settings.put("synthBankRevision", synthRevision);
            JSONObject synth = module.optJSONObject("synth");
            if (synth != null) settings.put("synth", new JSONObject().put("catPatch", synth.opt("catPatch"))
                .put("holdMs", synth.optDouble("holdMs", 0)).put("noVelocitySensitivity", BronzeModuleSettings.ampDepth(p) == 0));
        }
        JSONObject exact = new JSONObject(module.toString());
        exact.remove("soundFontKey");
        exact.remove("androidSoundName");
        return new JSONObject().put("enabled", module.optBoolean("enabled", false))
            .put("volumeDb", db(module.optDouble("fader", 1)))
            .put("lowNote", p.optInt("lowNote", 0)).put("highNote", p.optInt("highNote", 127))
            .put("octaveShift", p.optInt("octave", 0)).put("modulationInputEnabled", p.optBoolean("modulation", true))
            .put("sustainInputEnabled", p.optBoolean("sustain", true)).put("settings", settings).put("appleModule", exact);
    }

    private static JSONObject playlistLibrary(BronzePlaylists playlists, List<BronzePlaylists.Track> library) throws JSONException {
        Map<String, String> fileIds = new HashMap<>();
        JSONArray tracks = new JSONArray();
        for (BronzePlaylists.Track track : library) {
            fileIds.put(track.key, track.id);
            String name = track.key.substring(track.key.lastIndexOf('/') + 1);
            tracks.put(new JSONObject().put("id", track.id).put("name", track.name).put("fileName", name));
        }
        JSONArray lists = new JSONArray();
        Map<String, List<BronzePlaylists.Track>> rowsByScope = new HashMap<>();
        rowsByScope.put("all", library);
        for (BronzePlaylists.Playlist list : playlists.playlists) {
            JSONArray ids = new JSONArray();
            for (BronzePlaylists.Track track : list.tracks) if (fileIds.containsKey(track.key)) ids.put(fileIds.get(track.key));
            lists.put(new JSONObject().put("id", list.id).put("name", list.name).put("kind", list.isLoop ? "loop" : "normal")
                .put("trackIds", ids).put("autoAdvance", list.autoAdvance).put("repeatEnabled", list.repeatEnabled)
                .put("numerator", list.numerator).put("denominator", list.denominator));
            rowsByScope.put(list.id, list.tracks);
        }
        JSONArray blocks = new JSONArray();
        Map<String, List<String>> blockIds = new HashMap<>();
        for (int i = 0; i < playlists.blocks.size(); i++) {
            BronzePlaylists.Block block = playlists.blocks.get(i);
            if (!rowsByScope.containsKey(block.scope)) continue;
            blocks.put(new JSONObject().put("id", block.id).put("name", block.name).put("scopeId", block.scope).put("sequence", i));
            blockIds.computeIfAbsent(block.scope, key -> new ArrayList<>()).add(block.id);
        }
        JSONObject layouts = new JSONObject();
        for (Map.Entry<String, List<String>> entry : playlists.order.entrySet()) {
            List<BronzePlaylists.Track> members = rowsByScope.get(entry.getKey());
            if (members == null) continue;
            Map<String, String> ids = new HashMap<>();
            List<String> scopeBlocks = blockIds.get(entry.getKey());
            if (scopeBlocks != null) for (String id : scopeBlocks) ids.put(id, id);
            for (BronzePlaylists.Track row : members) if (fileIds.containsKey(row.key)) ids.put(row.id, fileIds.get(row.key));
            JSONArray order = new JSONArray();
            Set<String> seen = new HashSet<>();
            for (String id : entry.getValue()) {
                String mapped = ids.get(id);
                if (mapped != null && seen.add(mapped)) order.put(mapped);
            }
            layouts.put(entry.getKey(), order);
        }
        return new JSONObject().put("tracks", tracks).put("playlists", lists).put("blocks", blocks).put("layouts", layouts);
    }

    private static void exportPerformance(JSONObject session, JSONObject workspace, JSONObject state) throws JSONException {
        JSONObject mixer = workspace.optJSONObject("mixer");
        if (mixer == null) mixer = new JSONObject().put("levels", new JSONArray("[1,1,1,1,1]")).put("enabled", new JSONArray("[true,true,true,true,true]"))
            .put("octave", 0).put("transpose", 0).put("mono", false);
        JSONArray levels = mixer.optJSONArray("levels"), enabled = mixer.optJSONArray("enabled");
        JSONObject outputLevels = new JSONObject(), outputEnabled = new JSONObject();
        for (String[] bus : OUTPUT_BUSES) {
            int index = Integer.parseInt(bus[0]);
            outputLevels.put(bus[1], (levels == null ? 1 : levels.optDouble(index, 1)) * 90 - 90);
            outputEnabled.put(bus[1], enabled == null || enabled.optBoolean(index, true));
        }
        state.put("outputLevels", outputLevels).put("outputEnabled", outputEnabled);
        state.put("globalOctaveShift", mixer.optInt("octave", 0)).put("globalTransposeSemitones", mixer.optInt("transpose", 0))
            .put("moduleOutputMono", mixer.optBoolean("mono", false));
        state.put("activePadBank", session.optInt("padBank", 0) == 0 ? "A" : "B");
        state.put("padLowCutHz", 20 * Math.pow(1000, session.optDouble("padLow", 0)));
        state.put("padHighCutHz", 20 * Math.pow(1000, session.optDouble("padHigh", 1)));
        state.put("loopClickEnabled", session.optBoolean("loopClickEnabled", true));
        double click = levels == null ? 1 : levels.optDouble(3, 1);
        state.put("metronome", new JSONObject().put("bpm", session.optDouble("tempo", 120)).put("clickSound", session.optInt("clickSound", 1))
            .put("accentEnabled", session.optBoolean("metronomeAccent", false)).put("doubleTimeEnabled", session.optBoolean("metronomeDoubleTime", false))
            .put("timeSignatureNumerator", session.optInt("numerator", 4)).put("timeSignatureDenominator", session.optInt("denominator", 4))
            .put("volume", click == 0 ? 0 : Math.pow(10, (click * 90 - 90) / 20)));
        JSONObject sidebar = workspace.optJSONObject("playlistSidebar");
        JSONObject apple = new JSONObject().put("selectedModule", session.optInt("selectedModule", 0))
            .put("synthPresets", workspace.optJSONArray("synthPresets") == null ? new JSONArray() : workspace.optJSONArray("synthPresets"))
            .put("mixer", mixer).put("allAuto", sidebar != null && sidebar.optBoolean("autoAdvance", false))
            .put("allRepeat", sidebar != null && sidebar.optBoolean("repeatEnabled", false));
        if (workspace.has("activeSynthPreset") && !workspace.isNull("activeSynthPreset")) apple.put("activeSynthPreset", workspace.optInt("activeSynthPreset"));
        state.put("appleSettings", apple);
        String[][] defaults = {{"velocityCurveDefault", "soft-v2"}, {"fixedModuleVelocityDefault", "v2"}, {"filterVelocityDefault", "fixed-v1"},
            {"moduleGlideDefault", "ms-v1"}, {"modulationRateDefault", "6.85"}, {"organTranceGateDefault", "off-v1"},
            {"organModulationDefault", "rotary-r-tg-v1"}, {"moduleReverbDefault", "room-v1"}};
        for (String[] entry : defaults) state.put(entry[0], entry[1]);
    }

    // MARK: import

    static final class Archive implements AutoCloseable {
        final ZipFile zip;
        final JSONObject state, banks, assets;
        final Map<String, ZipEntry> entries = new HashMap<>();
        final JSONObject playlistLibrary;

        /** Opens and checks a backup as BronzePortableBackup.init does; nothing is written. */
        Archive(File file) throws Exception {
            zip = new ZipFile(file);
            try {
                long total = 0;
                for (Enumeration<? extends ZipEntry> list = zip.entries(); list.hasMoreElements();) {
                    ZipEntry entry = list.nextElement();
                    if (entry.isDirectory()) continue;
                    long size = entry.getSize();
                    if (entries.size() >= 4096 || entries.containsKey(entry.getName()) || size < 0 || size > MAX_TOTAL - total) throw invalid();
                    total += size;
                    entries.put(entry.getName(), entry);
                }
                ZipEntry meta = entries.get("manifest.json");
                if (meta == null || meta.getSize() > MAX_MANIFEST) throw invalid();
                JSONObject manifest = new JSONObject(new String(read(meta, (int) meta.getSize()), StandardCharsets.UTF_8));
                if (!"bronze-keys".equals(manifest.optString("format")) || manifest.optInt("version") != 1) throw invalid();
                state = manifest.getJSONObject("state");
                banks = state.getJSONObject("banks");
                assets = manifest.getJSONObject("assets");
                if (banks.length() == 0) throw invalid();
                for (Iterator<String> it = banks.keys(); it.hasNext();) {
                    String id = it.next();
                    if (!Arrays.asList(BANK_IDS).contains(id)) throw invalid();
                    JSONArray slots = banks.getJSONObject(id).optJSONArray("presets");
                    if (slots == null || slots.length() != 16) throw invalid();
                    for (int s = 0; s < 16; s++) {
                        JSONArray modules = slots.getJSONObject(s).optJSONArray("modules");
                        if (modules == null || (modules.length() != 0 && modules.length() != 8)) throw invalid();
                    }
                }
                for (Iterator<String> it = assets.keys(); it.hasNext();) {
                    String id = it.next();
                    JSONObject asset = assets.getJSONObject(id);
                    String path = asset.optString("path", ""), name = asset.optString("name", "");
                    if (!path.startsWith("assets/") || !entries.containsKey(path) || !isFileName(name)
                        || !validAssetName(name, id.startsWith("user:"))
                        || !(id.startsWith("user:") || id.startsWith("fx:") || id.startsWith("track:"))) throw invalid();
                }
                playlistLibrary = state.optJSONObject("playlistLibrary");
                Set<String> songs = new HashSet<>();
                if (playlistLibrary != null) {
                    validateLibrary(playlistLibrary, assets);
                    JSONArray tracks = playlistLibrary.getJSONArray("tracks");
                    for (int i = 0; i < tracks.length(); i++) songs.add("track:" + tracks.getJSONObject(i).getString("id"));
                }
                Set<String> trackAssets = new HashSet<>();
                for (Iterator<String> it = assets.keys(); it.hasNext();) { String id = it.next(); if (id.startsWith("track:")) trackAssets.add(id); }
                if (!trackAssets.equals(songs)) throw invalid();
                for (String id : songs) {
                    ZipEntry entry = entries.get(assets.getJSONObject(id).getString("path"));
                    if (entry == null || entry.getSize() <= 0) throw invalid();
                }
            } catch (Exception error) {
                zip.close();
                throw error;
            }
        }

        private byte[] read(ZipEntry entry, int size) throws IOException {
            byte[] data = new byte[size];
            CRC32 crc = new CRC32();
            try (InputStream input = zip.getInputStream(entry)) {
                int offset = 0, count;
                while (offset < size && (count = input.read(data, offset, size - offset)) > 0) offset += count;
                if (offset != size || input.read() >= 0) throw invalid();
            }
            crc.update(data);
            if (entry.getCrc() != -1 && crc.getValue() != entry.getCrc()) throw invalid();
            return data;
        }

        @Override public void close() throws IOException { zip.close(); }

        /** Catalog ("fixed:") and user ("user:") sounds the presets use. */
        Set<String> soundIDs() {
            Set<String> ids = new TreeSet<>();
            for (Iterator<String> it = banks.keys(); it.hasNext();) {
                JSONArray slots = banks.optJSONObject(it.next()).optJSONArray("presets");
                for (int s = 0; slots != null && s < slots.length(); s++) {
                    JSONArray modules = slots.optJSONObject(s).optJSONArray("modules");
                    for (int m = 0; modules != null && m < modules.length(); m++) {
                        String id = modules.optJSONObject(m) == null ? "" : modules.optJSONObject(m).optString("timbreId", "");
                        if (id.startsWith("fixed:") || id.startsWith("user:")) ids.add(id);
                    }
                }
            }
            return ids;
        }

        /** Writes one asset under a new folder; the stored key, or an exception (the folder is removed). */
        String extract(String id, Context context, Files files) throws Exception {
            JSONObject asset = assets.getJSONObject(id);
            ZipEntry entry = entries.get(asset.getString("path"));
            String name = asset.getString("name");
            if (entry == null) throw invalid();
            File target;
            String key;
            if (id.startsWith("user:")) {
                String original = id.substring(5).toLowerCase(Locale.ROOT);
                File root = BronzeLibrary.userDirectory(context);
                boolean reuse = original.matches("[a-f0-9-]{36}") && !new File(root, original).exists();
                String folder = reuse ? original : UUID.randomUUID().toString();
                target = new File(new File(root, folder), name);
                key = BronzeLibrary.USER_PREFIX + folder;
            } else {
                key = UUID.randomUUID().toString().toUpperCase(Locale.ROOT) + "/" + name;
                target = files.mediaFile(key);
                if (target == null) throw invalid();
            }
            File directory = target.getParentFile();
            if (directory == null || !directory.mkdirs()) throw new IOException("Não foi possível criar a pasta do arquivo.");
            try {
                if (directory.getUsableSpace() < entry.getSize() + 4L * 1024 * 1024) throw new IOException("Espaço insuficiente no aparelho.");
                CRC32 crc = new CRC32();
                long written = 0;
                byte[] buffer = new byte[256 * 1024];
                try (InputStream input = zip.getInputStream(entry); FileOutputStream output = new FileOutputStream(target)) {
                    int count;
                    while ((count = input.read(buffer)) >= 0) { output.write(buffer, 0, count); crc.update(buffer, 0, count); written += count; }
                    output.getFD().sync();
                }
                if (written != entry.getSize() || (entry.getCrc() != -1 && crc.getValue() != entry.getCrc())) throw invalid();
                return key;
            } catch (Exception error) {
                deleteTree(directory);
                throw error;
            }
        }

        /** BronzePortableBackup.restored: the current session with the backup written over it. */
        JSONObject restored(JSONObject original, Map<String, String> soundKeys, Map<String, String> effectKeys,
                            Map<String, String> trackKeys, Set<String> skippedEffects, List<String> skipped,
                            BronzeDeck deck) throws Exception {
            JSONObject result = new JSONObject(original.toString());
            JSONObject ws = result.optJSONObject("workspace");
            if (ws == null) ws = new JSONObject();
            JSONObject numbers = state.optJSONObject("ccMappings");
            JSONObject sources = state.optJSONObject("ccMappingSources");
            JSONObject options = state.optJSONObject("ccMappingOptions");
            if (sources == null) sources = new JSONObject();
            if (options == null) options = new JSONObject();
            Map<String, String> midiKeys = midiKeys(deck.synthCatalog.controls.length);

            JSONObject android = new JSONObject();
            for (String key : ANDROID_VIEW_KEYS) if (state.has(key)) android.put(key, state.get(key));
            if (numbers != null) {
                Set<String> supported = new HashSet<>(midiKeys.values());
                JSONObject other = new JSONObject(), otherSources = new JSONObject(), otherOptions = new JSONObject();
                for (Iterator<String> it = numbers.keys(); it.hasNext();) {
                    String key = it.next();
                    if (supported.contains(key) || key.startsWith("module-bank:") || key.startsWith("pad:") || key.startsWith("effect:")) continue;
                    String remapBase = remapBase(key);
                    if (remapBase != null && supported.contains(remapBase)) continue;
                    other.put(key, numbers.get(key));
                    if (sources.has(key)) otherSources.put(key, sources.get(key));
                    if (options.has(key)) otherOptions.put(key, options.get(key));
                }
                if (other.length() > 0) android.put("ccMappings", other).put("ccMappingSources", otherSources).put("ccMappingOptions", otherOptions);
            }
            if (numbers != null || android.length() > 0) {
                if (android.length() == 0) ws.remove("portableAndroidSettings");
                else ws.put("portableAndroidSettings", Base64.encodeToString(android.toString().getBytes(StandardCharsets.UTF_8), Base64.NO_WRAP));
            }

            JSONObject midi = state.optJSONObject("appleMidi");
            if (midi == null) midi = ws.optJSONObject("midi");
            midi = midi == null ? new JSONObject().put("controls", new JSONObject()).put("notes", new JSONArray()) : new JSONObject(midi.toString());
            if (state.has("presetCompatibilityMode")) {
                int mode = state.optInt("presetCompatibilityMode", 0);
                if (mode < 0 || mode > 2) mode = 0;
                midi.put("presetCompatibilityMode", mode).put("compatibility", mode == 1);
            }
            if (numbers != null) {
                JSONObject controls = new JSONObject();
                for (Map.Entry<String, String> entry : midiKeys.entrySet()) {
                    JSONObject mapping = mapping(entry.getValue(), numbers, sources, options);
                    if (mapping != null) controls.put(entry.getKey(), mapping);
                }
                midi.put("controls", controls);
                JSONArray notes = new JSONArray();
                for (Iterator<String> it = numbers.keys(); it.hasNext();) {
                    String key = it.next();
                    String[] parts = key.split(":", -1);
                    if (parts.length != 3) continue;
                    int value = numbers.optInt(key);
                    if (parts[0].equals("pad")) {
                        int bank = Arrays.asList("A", "B").indexOf(parts[1]), item = Arrays.asList(NOTES).indexOf(parts[2]);
                        if (bank >= 0 && item >= 0) notes.put(new JSONObject().put("note", value).put("kind", 1).put("bank", bank).put("item", item));
                    } else if (parts[0].equals("effect")) {
                        try {
                            int bank = Integer.parseInt(parts[1]), item = Integer.parseInt(parts[2]);
                            if (bank >= 1 && bank <= 8 && item >= 1 && item <= 12)
                                notes.put(new JSONObject().put("note", value).put("kind", 2).put("bank", bank - 1).put("item", item - 1));
                        } catch (NumberFormatException ignored) { }
                    }
                }
                midi.put("notes", notes);
            }
            ws.put("midi", midi);

            JSONArray names = new JSONArray();
            JSONArray storedNames = ws.optJSONArray("presetBankNames");
            for (int b = 0; b < BANK_IDS.length; b++) names.put(storedNames != null && b < storedNames.length() ? storedNames.optString(b, BANK_IDS[b]) : BANK_IDS[b]);
            Map<Integer, JSONObject> faders = bankFaders(ws.opt("bankFaders"));
            JSONArray presets = result.optJSONArray("presets");
            if (presets == null || presets.length() != 96) {
                presets = new JSONArray();
                for (int i = 0; i < 96; i++) presets.put(new JSONObject().put("name", "Empty").put("color", i % 8));
            }
            Set<Integer> skippedSlots = new HashSet<>();
            for (int b = 0; b < BANK_IDS.length; b++) {
                String id = BANK_IDS[b];
                JSONObject bank = banks.optJSONObject(id);
                JSONArray rows = bank == null ? null : bank.optJSONArray("presets");
                if (rows == null) continue;
                String bankName = bank.optString("name", id);
                bankName = bankName.length() > 12 ? bankName.substring(0, 12) : bankName;
                names.put(b, bankName.isEmpty() ? id : bankName);
                String mode = bank.optString("faderMode", "");
                if (!Arrays.asList("default", "master", "bank2", "remap2").contains(mode)) mode = "default";
                JSONArray volumes = bank.optJSONArray("masterVolumes"), levels = new JSONArray();
                for (int i = 0; i < 8; i++) levels.put(volumes != null && volumes.length() == 8 ? fader(volumes.optDouble(i, 0)) : 1);
                faders.put(b, new JSONObject().put("mode", mode).put("volumes", levels));
                for (int s = 0; s < rows.length() && s < 16; s++) {
                    JSONObject row = rows.getJSONObject(s);
                    int position = b * 16 + s;
                    JSONArray modules = row.optJSONArray("modules");
                    String name = row.optString("name", "Empty");
                    if (name.length() > 40) name = name.substring(0, 40);
                    boolean missing = false;
                    for (int m = 0; modules != null && m < modules.length(); m++) {
                        String ref = modules.getJSONObject(m).optString("timbreId", "");
                        if ((ref.startsWith("user:") || ref.startsWith("fixed:")) && !soundKeys.containsKey(ref)) missing = true;
                    }
                    if (missing) {
                        skipped.add(names.optString(b) + " · " + (s + 1) + " · " + name);
                        skippedSlots.add(position);
                        continue;
                    }
                    JSONObject slotMappings = row.optJSONObject("appleFaders");
                    slotMappings = slotMappings == null ? new JSONObject() : new JSONObject(slotMappings.toString());
                    if (numbers != null) for (int n = 0; n < 8; n++) {
                        JSONObject mapping = mapping("module-bank:" + id + ":" + (s + 1) + ":" + (n + 1), numbers, sources, options);
                        if (mapping == null) slotMappings.remove("fader:" + n); else slotMappings.put("fader:" + n, mapping);
                    }
                    if (numbers != null) for (Map.Entry<String, String> entry : midiKeys.entrySet()) {
                        if (!isRemapTarget(entry.getKey())) continue;
                        JSONObject mapping = mapping("remap:" + id + ":" + (s + 1) + ":" + entry.getValue(), numbers, sources, options);
                        if (mapping == null) slotMappings.remove(entry.getKey()); else slotMappings.put(entry.getKey(), mapping);
                    }
                    JSONObject slot = new JSONObject().put("name", name.isEmpty() ? "Empty" : name)
                        .put("color", Math.max(0, Math.min(15, row.optInt("colorIndex", 0))));
                    if (modules != null && modules.length() > 0) {
                        JSONArray list = new JSONArray();
                        for (int m = 0; m < modules.length(); m++) list.put(module(modules.getJSONObject(m), m, soundKeys, deck));
                        slot.put("modules", list);
                    }
                    if (slotMappings.length() > 0) slot.put("faderMappings", slotMappings);
                    presets.put(position, slot);
                }
            }
            result.put("presets", presets);
            ws.put("presetBankNames", names);
            JSONArray faderList = new JSONArray();
            for (Map.Entry<Integer, JSONObject> entry : new java.util.TreeMap<>(faders).entrySet()) faderList.put(entry.getKey()).put(entry.getValue());
            ws.put("bankFaders", faderList);

            JSONObject labels = state.optJSONObject("effectBankNames");
            JSONObject effectPads = state.optJSONObject("effectPads");
            JSONArray fxBanks = ws.optJSONArray("fxBanks");
            if (fxBanks == null || fxBanks.length() != BronzeDeck.FX_BANKS) {
                fxBanks = new JSONArray();
                for (int b = 0; b < BronzeDeck.FX_BANKS; b++) {
                    JSONArray pads = new JSONArray();
                    for (int i = 0; i < 12; i++) pads.put(new JSONObject().put("name", "FX " + (i + 1)).put("gainDb", 0).put("color", i % 8));
                    fxBanks.put(new JSONObject().put("name", b == 0 ? "Church" : "FX " + (b + 1)).put("pads", pads));
                }
            }
            if (effectPads != null) for (Iterator<String> it = effectPads.keys(); it.hasNext();) {
                String id = it.next();
                int n;
                try { n = Integer.parseInt(id); } catch (NumberFormatException error) { throw invalid(); }
                JSONArray pads = effectPads.optJSONArray(id);
                if (n < 1 || n > fxBanks.length() || pads == null || pads.length() != 12) throw invalid();
                JSONObject bank = fxBanks.getJSONObject(n - 1);
                String label = labels == null ? "" : labels.optString(id, "");
                if (label.length() > 12) label = label.substring(0, 12);
                bank.put("name", n == 1 ? "Church" : BronzePlaylists.name(label, "FX " + id));
                JSONArray list = new JSONArray();
                JSONArray old = bank.optJSONArray("pads");
                for (int i = 0; i < 12; i++) {
                    String key = "fx:" + id + ":" + (i + 1);
                    if (skippedEffects.contains(key)) { list.put(old == null || old.optJSONObject(i) == null ? new JSONObject() : old.optJSONObject(i)); continue; }
                    JSONObject pad = pads.getJSONObject(i);
                    String padName = pad.optString("name", "");
                    if (padName.length() > 40) padName = padName.substring(0, 40);
                    JSONObject entry = new JSONObject().put("name", BronzePlaylists.name(padName, "FX " + (i + 1)))
                        .put("gainDb", Math.min(0, Math.max(-36, pad.optDouble("volumeDb", 0))))
                        .put("color", Math.min(7, Math.max(0, pad.optInt("colorIndex", 0))));
                    if (pad.has("triggerMode") && !pad.isNull("triggerMode")) entry.put("triggerMode", pad.getString("triggerMode"));
                    if (pad.has("gateRelease") && !pad.isNull("gateRelease")) entry.put("gateRelease", pad.getString("gateRelease"));
                    if (n != 1 && effectKeys.containsKey(key)) entry.put("key", effectKeys.get(key));
                    list.put(entry);
                }
                bank.put("pads", list);
            }
            ws.put("fxBanks", fxBanks);
            String activeEffect = state.optString("activeEffectBank", "");
            try {
                int n = Integer.parseInt(activeEffect);
                if (n >= 1 && n <= BronzeDeck.FX_SHOWN) ws.put("fxBank", n - 1);
            } catch (NumberFormatException ignored) { }

            if (playlistLibrary != null) restorePlaylists(ws, trackKeys);
            restorePerformance(result, ws);
            result.put("workspace", ws);

            JSONObject organ = state.optJSONObject("organModuleSettings");
            if (organ != null) {
                JSONObject raw = organ.optJSONObject("organ");
                JSONArray bars = raw == null ? null : raw.optJSONArray("drawbars");
                if (bars != null && bars.length() == 9) result.put("organDrawbars", bars);
                JSONObject rotary = organ.optJSONObject("rotary");
                if (rotary != null) {
                    int speed = Math.max(0, Arrays.asList("brake", "slow", "fast").indexOf(rotary.optString("speed", "slow")));
                    if (!rotary.has("speed")) speed = 1;
                    result.put("organRotary", new JSONObject().put("speed", speed).put("slowHz", rotary.optDouble("slowHz", 1.2))
                        .put("fastHz", rotary.optDouble("fastHz", 10)).put("rampSeconds", rotary.optDouble("rampSeconds", 1.2))
                        .put("depth", rotary.optDouble("depth", 100) / 100));
                    result.put("organRotaryFast", speed == 2).put("organCabinetEnabled", rotary.optBoolean("cabinetEnabled", true));
                }
            }

            int bankIndex = Arrays.asList(BANK_IDS).indexOf(state.optString("activeBank", ""));
            if (bankIndex >= 0 && bankIndex < BronzeDeck.BANK_COUNT) {
                JSONObject bank = banks.optJSONObject(BANK_IDS[bankIndex]);
                int selected = bank == null ? 0 : bank.optInt("selectedPreset", 0);
                Integer slot = selected >= 1 && selected <= 16 ? bankIndex * 16 + selected - 1 : null;
                if (slot != null && skippedSlots.contains(slot)) {
                    // The current sound stays when the requested instrument could not be restored.
                    if (!original.isNull("activePreset") && original.has("activePreset")) {
                        JSONArray saved = presets.getJSONObject(original.optInt("activePreset")).optJSONArray("modules");
                        if (saved != null) result.put("modules", saved);
                    }
                } else {
                    result.put("bank", bankIndex);
                    result.put("activePreset", slot == null ? JSONObject.NULL : slot);
                    JSONArray modules = slot == null ? null : presets.getJSONObject(slot).optJSONArray("modules");
                    if (modules != null) result.put("modules", new JSONArray(modules.toString()));
                }
            }
            // A bank sharing its volumes plays every preset at those levels.
            if (result.has("activePreset") && !result.isNull("activePreset")) {
                JSONObject levels = faders.get(result.optInt("activePreset") / 16);
                JSONArray modules = result.optJSONArray("modules");
                if (levels != null && modules != null && Arrays.asList("master", "remap2").contains(levels.optString("mode"))) {
                    JSONArray volumes = levels.optJSONArray("volumes");
                    for (int m = 0; volumes != null && m < Math.min(modules.length(), volumes.length()); m++) {
                        modules.getJSONObject(m).put("fader", volumes.optDouble(m, 1));
                    }
                }
            }
            // prepareForPlayer: the phone shows four banks and six FX banks.
            if (result.optInt("bank", 0) >= BronzeDeck.BANK_COUNT) result.put("bank", 0);
            if (result.has("activePreset") && !result.isNull("activePreset") && result.optInt("activePreset") >= BronzeDeck.BANK_COUNT * 16) result.put("activePreset", JSONObject.NULL);
            if (ws.optInt("fxBank", 0) >= BronzeDeck.FX_SHOWN) ws.put("fxBank", 0);
            return result;
        }

        private static JSONObject mapping(String key, JSONObject numbers, JSONObject sources, JSONObject options) throws JSONException {
            if (numbers == null || !numbers.has(key)) return null;
            JSONObject option = options.optJSONObject(key), source = sources.optJSONObject(key);
            String device = source == null || source.isNull("device") ? "" : source.optString("device", "");
            JSONObject result = new JSONObject().put("device", device).put("channel", source == null ? 0 : source.optInt("channel", 0))
                .put("controller", numbers.optInt(key)).put("minimum", (option == null ? 0 : option.optDouble("minimumPercent", 0)) / 100)
                .put("maximum", (option == null ? 100 : option.optDouble("maximumPercent", 100)) / 100)
                .put("inverted", option != null && option.optBoolean("inverted", false));
            if (option != null && option.optBoolean("program", false)) result.put("program", true);
            return result;
        }

        private JSONObject module(JSONObject row, int index, Map<String, String> keys, BronzeDeck deck) throws Exception {
            JSONObject settings = row.optJSONObject("settings");
            if (settings == null) settings = new JSONObject();
            boolean oldSynth = index == 7 && settings.optInt("synthBankRevision", 0) < deck.synthCatalog.bankRevision;
            JSONObject m;
            JSONObject exact = row.optJSONObject("appleModule");
            if (exact != null) m = new JSONObject(exact.toString());
            else {
                // Backups of the Android web player: the portable settings over the factory pages.
                JSONObject organ = state.optJSONObject("organModuleSettings");
                JSONObject source = index == 6 && organ != null ? organ : settings;
                JSONObject pages = BronzeCatalogDefaults.fromPortable(source, deck.factorySettings(index), index);
                m = new JSONObject();
                for (String key : BronzeModuleSettings.KEYS) if (pages.has(key)) m.put(key, pages.get(key));
                JSONObject synth = settings.optJSONObject("synth");
                if (index == 7 && !oldSynth && synth != null && synth.optJSONArray("catPatch") != null) {
                    m.put("synth", new JSONObject().put("catPatch", synth.getJSONArray("catPatch")).put("holdMs", synth.optDouble("holdMs", 0)));
                }
            }
            if (oldSynth) m.remove("synth");
            m.put("enabled", row.optBoolean("enabled", false));
            m.put("fader", fader(row.optDouble("volumeDb", 0)));
            JSONObject p = m.optJSONObject("performance");
            if (p == null) {
                JSONObject factory = deck.factorySettings(index).optJSONObject("performance");
                p = factory == null ? new JSONObject() : factory;
            }
            p.put("lowNote", row.optInt("lowNote", 0)).put("highNote", row.optInt("highNote", 127))
                .put("octave", row.optInt("octaveShift", 0)).put("sustain", row.optBoolean("sustainInputEnabled", true))
                .put("modulation", row.optBoolean("modulationInputEnabled", true));
            m.put("performance", p);
            String ref = row.optString("timbreId", "");
            String key = keys.get(ref);
            m.remove("soundFontKey");
            m.remove("androidSoundName");
            if (key != null) {
                m.put("soundFontKey", key);
                String name = row.optString("timbreName", "");
                m.put("androidSoundName", name.isEmpty() ? "SF2" : name);
            }
            return m;
        }

        private void restorePlaylists(JSONObject ws, Map<String, String> keys) throws Exception {
            JSONArray tracks = playlistLibrary.getJSONArray("tracks");
            Map<String, String[]> files = new HashMap<>();
            JSONArray library = new JSONArray();
            Map<String, Map<String, String>> entries = new HashMap<>();
            Map<String, String> all = new HashMap<>();
            for (int i = 0; i < tracks.length(); i++) {
                JSONObject row = tracks.getJSONObject(i);
                String key = keys.get("track:" + row.getString("id"));
                if (key == null) throw invalid();
                String id = BronzePlaylists.newId(), name = BronzePlaylists.name(row.optString("name"), "Audio");
                files.put(row.getString("id"), new String[]{name, key});
                all.put(row.getString("id"), id);
                library.put(new JSONObject().put("id", id).put("name", name).put("key", key));
            }
            entries.put("all", all);
            Map<String, String> scopeIds = new HashMap<>();
            scopeIds.put("all", "all");
            JSONArray lists = new JSONArray();
            JSONArray rows = playlistLibrary.optJSONArray("playlists");
            for (int i = 0; rows != null && i < rows.length(); i++) {
                JSONObject row = rows.getJSONObject(i);
                // The phone has no loop playlists (BronzePlayerLayout.mobile).
                if ("loop".equals(row.optString("kind"))) continue;
                String id = BronzePlaylists.newId();
                scopeIds.put(row.getString("id"), id);
                Map<String, String> members = new HashMap<>();
                JSONArray list = new JSONArray();
                JSONArray ids = row.optJSONArray("trackIds");
                for (int t = 0; ids != null && t < ids.length(); t++) {
                    String[] file = files.get(ids.getString(t));
                    if (file == null) continue;
                    String entryId = BronzePlaylists.newId();
                    members.putIfAbsent(ids.getString(t), entryId);
                    list.put(new JSONObject().put("id", entryId).put("name", file[0]).put("key", file[1]));
                }
                entries.put(row.getString("id"), members);
                lists.put(new JSONObject().put("id", id).put("name", BronzePlaylists.name(row.optString("name"), "Playlist")).put("isLoop", false)
                    .put("tracks", list).put("repeatEnabled", row.optBoolean("repeatEnabled", false))
                    .put("autoAdvance", row.optBoolean("autoAdvance", false))
                    .put("numerator", row.optInt("numerator", 4)).put("denominator", row.optInt("denominator", 4)));
            }
            JSONArray blockRows = playlistLibrary.optJSONArray("blocks");
            List<JSONObject> sortedBlocks = new ArrayList<>();
            for (int i = 0; blockRows != null && i < blockRows.length(); i++) sortedBlocks.add(blockRows.getJSONObject(i));
            sortedBlocks.sort((a, b) -> Integer.compare(a.optInt("sequence"), b.optInt("sequence")));
            JSONArray blocks = new JSONArray();
            for (JSONObject row : sortedBlocks) {
                String scope = scopeIds.get(row.optString("scopeId"));
                if (scope == null) continue;
                String id = BronzePlaylists.newId();
                Map<String, String> members = entries.get(row.optString("scopeId"));
                if (members != null) members.put(row.getString("id"), id);
                blocks.put(new JSONObject().put("id", id).put("scope", scope).put("name", BronzePlaylists.name(row.optString("name"), "Bloco")));
            }
            JSONObject order = new JSONObject();
            JSONObject layouts = playlistLibrary.optJSONObject("layouts");
            if (layouts != null) for (Iterator<String> it = layouts.keys(); it.hasNext();) {
                String scope = it.next();
                String key = scopeIds.get(scope);
                Map<String, String> members = entries.get(scope);
                if (key == null || members == null) continue;
                JSONArray ids = layouts.getJSONArray(scope), mapped = new JSONArray();
                for (int i = 0; i < ids.length(); i++) if (members.containsKey(ids.getString(i))) mapped.put(members.get(ids.getString(i)));
                order.put(key, mapped);
            }
            String raw = state.optString("tracksActivePlaylistId", "all");
            String scope = scopeIds.containsKey(raw) ? scopeIds.get(raw) : "all";
            boolean auto = state.optBoolean("tracksAutoEnabled", false), loop = state.optBoolean("tracksLoopEnabled", false);
            JSONObject sidebar = new JSONObject().put("scope", scope).put("blocks", blocks).put("order", order)
                .put("repeatEnabled", false).put("autoAdvance", false);
            if (!scope.equals("all")) {
                for (int i = 0; i < lists.length(); i++) if (lists.getJSONObject(i).getString("id").equals(scope)) {
                    if (state.has("tracksAutoEnabled")) lists.getJSONObject(i).put("autoAdvance", auto);
                    if (state.has("tracksLoopEnabled")) lists.getJSONObject(i).put("repeatEnabled", loop);
                }
            } else sidebar.put("autoAdvance", auto).put("repeatEnabled", loop);
            ws.put("libraryTracks", library).put("playlists", lists).put("playlistSidebar", sidebar);
            ws.put("selectedPlaylist", scope.equals("all") ? BronzePlaylists.LIBRARY : scope);
            Map<String, String> members = entries.get(raw);
            String selected = state.optString("tracksSelectedId", "");
            if (members != null && members.containsKey(selected)) ws.put("selectedTrack", members.get(selected));
            else ws.remove("selectedTrack");
        }

        private void restorePerformance(JSONObject session, JSONObject ws) throws Exception {
            JSONObject apple = state.optJSONObject("appleSettings");
            if (apple == null) apple = new JSONObject();
            JSONArray synthPresets = apple.optJSONArray("synthPresets");
            if (synthPresets != null && synthPresets.length() == 16) {
                ws.put("synthPresets", synthPresets);
                if (apple.has("activeSynthPreset") && !apple.isNull("activeSynthPreset")) ws.put("activeSynthPreset", apple.optInt("activeSynthPreset"));
                else ws.remove("activeSynthPreset");
            }
            if (apple.has("selectedModule")) session.put("selectedModule", apple.optInt("selectedModule"));
            JSONObject mixer = apple.optJSONObject("mixer");
            if (mixer == null) mixer = ws.optJSONObject("mixer");
            mixer = mixer == null ? new JSONObject() : new JSONObject(mixer.toString());
            JSONArray levels = mixer.optJSONArray("levels"), enabled = mixer.optJSONArray("enabled");
            if (levels == null || levels.length() != 5) levels = new JSONArray("[1,1,1,1,1]");
            if (enabled == null || enabled.length() != 5) enabled = new JSONArray("[true,true,true,true,true]");
            JSONObject outputLevels = state.optJSONObject("outputLevels"), outputEnabled = state.optJSONObject("outputEnabled");
            for (String[] bus : OUTPUT_BUSES) {
                int i = Integer.parseInt(bus[0]);
                if (outputLevels != null && outputLevels.has(bus[1])) levels.put(i, Math.min(1, Math.max(0, (outputLevels.optDouble(bus[1]) + 90) / 90)));
                if (outputEnabled != null && outputEnabled.has(bus[1])) enabled.put(i, outputEnabled.optBoolean(bus[1]));
            }
            if (state.has("globalOctaveShift")) mixer.put("octave", Math.min(3, Math.max(-3, state.optInt("globalOctaveShift"))));
            if (state.has("globalTransposeSemitones")) mixer.put("transpose", Math.min(12, Math.max(-12, state.optInt("globalTransposeSemitones"))));
            if (state.has("moduleOutputMono")) mixer.put("mono", state.optBoolean("moduleOutputMono"));
            if (state.has("activePadBank")) session.put("padBank", "B".equals(state.optString("activePadBank")) ? 1 : 0);
            if (state.has("padLowCutHz")) session.put("padLow", Math.min(1, Math.max(0, Math.log10(Math.max(20, state.optDouble("padLowCutHz")) / 20) / 3)));
            if (state.has("padHighCutHz")) session.put("padHigh", Math.min(1, Math.max(0, Math.log10(Math.max(20, state.optDouble("padHighCutHz")) / 20) / 3)));
            if (state.has("loopClickEnabled")) session.put("loopClickEnabled", state.optBoolean("loopClickEnabled"));
            JSONObject metronome = state.optJSONObject("metronome");
            if (metronome != null) {
                if (metronome.has("bpm")) session.put("tempo", Math.min(300, Math.max(60, metronome.optDouble("bpm", 120))));
                if (metronome.has("clickSound")) session.put("clickSound", metronome.optInt("clickSound", 1));
                if (metronome.has("timeSignatureNumerator")) session.put("numerator", metronome.optInt("timeSignatureNumerator", 4));
                if (metronome.has("timeSignatureDenominator")) session.put("denominator", metronome.optInt("timeSignatureDenominator", 4));
                if (metronome.has("accentEnabled")) session.put("metronomeAccent", metronome.optBoolean("accentEnabled"));
                if (metronome.has("doubleTimeEnabled")) session.put("metronomeDoubleTime", metronome.optBoolean("doubleTimeEnabled"));
                if (metronome.has("volume")) {
                    double volume = metronome.optDouble("volume", 1);
                    levels.put(3, volume <= 0 ? 0 : Math.min(1, Math.max(0, (90 + 20 * Math.log10(volume)) / 90)));
                }
            }
            mixer.put("levels", levels).put("enabled", enabled);
            ws.put("mixer", mixer);
            JSONObject sidebar = ws.optJSONObject("playlistSidebar");
            if (sidebar != null) {
                if (apple.has("allAuto")) sidebar.put("autoAdvance", apple.optBoolean("allAuto"));
                if (apple.has("allRepeat")) sidebar.put("repeatEnabled", apple.optBoolean("allRepeat"));
            }
        }
    }

    private static void validateLibrary(JSONObject library, JSONObject assets) throws Exception {
        Set<String> ids = new HashSet<>();
        ids.add("all");
        JSONArray tracks = library.getJSONArray("tracks"), lists = library.optJSONArray("playlists"), blocks = library.optJSONArray("blocks");
        if (tracks.length() > 10000 || (lists != null && lists.length() > 256) || (blocks != null && blocks.length() > 2000)) throw invalid();
        Set<String> files = new HashSet<>();
        for (int i = 0; i < tracks.length(); i++) {
            JSONObject row = tracks.getJSONObject(i);
            check(row.optString("id"), row.optString("name"), ids);
            JSONObject asset = assets.optJSONObject("track:" + row.optString("id"));
            if (asset == null || !asset.optString("name").equals(row.optString("fileName"))) throw invalid();
            files.add(row.optString("id"));
        }
        Map<String, Set<String>> members = new HashMap<>();
        members.put("all", new HashSet<>(files));
        for (int i = 0; lists != null && i < lists.length(); i++) {
            JSONObject row = lists.getJSONObject(i);
            check(row.optString("id"), row.optString("name"), ids);
            JSONArray trackIds = row.optJSONArray("trackIds");
            if (!Arrays.asList("normal", "loop").contains(row.optString("kind")) || trackIds == null || trackIds.length() > 2000) throw invalid();
            Set<String> set = new HashSet<>();
            for (int t = 0; t < trackIds.length(); t++) { if (!files.contains(trackIds.getString(t))) throw invalid(); set.add(trackIds.getString(t)); }
            members.put(row.optString("id"), set);
        }
        for (int i = 0; blocks != null && i < blocks.length(); i++) {
            JSONObject row = blocks.getJSONObject(i);
            check(row.optString("id"), row.optString("name"), ids);
            Set<String> set = members.get(row.optString("scopeId"));
            if (set == null) throw invalid();
            set.add(row.optString("id"));
        }
        JSONObject layouts = library.optJSONObject("layouts");
        if (layouts != null) for (Iterator<String> it = layouts.keys(); it.hasNext();) {
            String scope = it.next();
            Set<String> valid = members.get(scope);
            JSONArray order = layouts.getJSONArray(scope);
            Set<String> seen = new HashSet<>();
            if (valid == null || order.length() > 10000) throw invalid();
            for (int i = 0; i < order.length(); i++) if (!valid.contains(order.getString(i)) || !seen.add(order.getString(i))) throw invalid();
        }
    }

    private static void check(String id, String name, Set<String> ids) throws IOException {
        if (id.isEmpty() || id.getBytes(StandardCharsets.UTF_8).length > 120 || !id.matches("[A-Za-z0-9_-]+") || !ids.add(id)
            || name.trim().isEmpty() || name.length() > 240) throw invalid();
    }

    static IOException invalid() { return new IOException("O arquivo não é um backup válido do Bronze Keys."); }

    static void deleteTree(File file) {
        if (file == null) return;
        File[] children = file.listFiles();
        if (children != null) for (File child : children) deleteTree(child);
        //noinspection ResultOfMethodCallIgnored
        file.delete();
    }
}
