package com.hookdeveloper.hookkeys;

import org.json.JSONArray;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;
import java.util.UUID;

/**
 * BronzeUserWorkspace playlists, in the iOS session format: the library (All),
 * user playlists, the sidebar settings and the selection. Phones only use
 * normal playlists (no loop playlists, as BronzePlayerLayout.mobile on iOS).
 */
final class BronzePlaylists {
    static final String LIBRARY = "00000000-0000-0000-0000-000000000001";

    static final class Track {
        final String id;
        String name;
        final String key;
        Track(String id, String name, String key) { this.id = id; this.name = name; this.key = key; }
        Track(String name, String key) { this(newId(), name, key); }
    }

    static final class Playlist {
        String id = newId(), name = "Playlist";
        boolean isLoop, repeatEnabled, autoAdvance;
        int numerator = 4, denominator = 4;
        List<Track> tracks = new ArrayList<>();
    }

    static final class Block {
        String id = newId(), scope, name;
    }

    final List<Track> library = new ArrayList<>();
    final List<Playlist> playlists = new ArrayList<>();
    // BronzePlaylistSidebarSettings.
    boolean hasSidebar;
    String scope = "all";
    boolean sidebarRepeat, sidebarAuto;
    final List<Block> blocks = new ArrayList<>();
    final Map<String, List<String>> order = new LinkedHashMap<>();
    String selectedPlaylist = LIBRARY, selectedTrack;

    static String newId() { return UUID.randomUUID().toString().toUpperCase(Locale.ROOT); }

    static String name(String value, String fallback) {
        String trimmed = value == null ? "" : value.trim();
        if (trimmed.isEmpty()) return fallback;
        return trimmed.length() > 120 ? trimmed.substring(0, 120) : trimmed;
    }

    /** libraryTracks plus every playlist file, each key once (BronzeUserWorkspace.allLibraryTracks). */
    List<Track> allLibrary() {
        Set<String> keys = new HashSet<>();
        List<Track> result = new ArrayList<>();
        for (Track track : library) if (keys.add(track.key)) result.add(track);
        for (Playlist list : playlists) for (Track track : list.tracks) if (keys.add(track.key)) result.add(track);
        return result;
    }

    /** The library is a virtual playlist named All; its repeat and auto come from the sidebar. */
    Playlist playlist(String id) {
        if (LIBRARY.equals(id)) {
            Playlist all = new Playlist();
            all.id = LIBRARY; all.name = "All"; all.tracks = allLibrary();
            all.repeatEnabled = sidebarRepeat; all.autoAdvance = sidebarAuto;
            return all;
        }
        for (Playlist list : playlists) if (list.id.equals(id)) return list;
        return null;
    }

    Playlist selected() { return playlist(selectedPlaylist); }

    // MARK: sidebar order (BronzeNativePlaylistSidebar items)

    /** Tracks of the sidebar scope with their playlists, in the sidebar order for All. */
    List<Object[]> sidebarTracks() {
        List<Object[]> result = new ArrayList<>();
        Playlist list = scopePlaylist();
        if (list != null) { for (Track track : list.tracks) result.add(new Object[]{list, track}); return result; }
        Playlist all = playlist(LIBRARY);
        List<String> ranks = order.get("all");
        List<Track> tracks = new ArrayList<>(all.tracks);
        if (ranks != null && !ranks.isEmpty()) {
            Map<String, Integer> rank = new HashMap<>();
            for (int i = 0; i < ranks.size(); i++) rank.put(ranks.get(i), i);
            List<Integer> positions = new ArrayList<>();
            for (int i = 0; i < tracks.size(); i++) positions.add(i);
            final List<Track> source = tracks;
            positions.sort((a, b) -> Integer.compare(
                rank.getOrDefault(source.get(a).id, ranks.size() + a), rank.getOrDefault(source.get(b).id, ranks.size() + b)));
            List<Track> sorted = new ArrayList<>();
            for (int position : positions) sorted.add(source.get(position));
            tracks = sorted;
        }
        for (Track track : tracks) result.add(new Object[]{all, track});
        return result;
    }

    Playlist scopePlaylist() {
        for (Playlist list : playlists) if (list.id.equals(scope)) return list;
        return null;
    }

    List<Block> scopeBlocks() {
        List<Block> result = new ArrayList<>();
        for (Block block : blocks) if (scope.equals(block.scope)) result.add(block);
        return result;
    }

    /** Track and block ids of the scope in their stored order; new ones follow. */
    List<String> sidebarItems() {
        List<String> available = new ArrayList<>();
        for (Object[] entry : sidebarTracks()) available.add(((Track) entry[1]).id);
        for (Block block : scopeBlocks()) available.add(block.id);
        List<String> result = new ArrayList<>();
        List<String> stored = order.get(scope);
        if (stored != null) for (String id : stored) if (available.contains(id) && !result.contains(id)) result.add(id);
        for (String id : available) if (!result.contains(id)) result.add(id);
        return result;
    }

    // MARK: session

    void read(JSONObject workspace) {
        library.clear(); playlists.clear(); blocks.clear(); order.clear();
        if (workspace == null) return;
        JSONArray tracks = workspace.optJSONArray("libraryTracks");
        if (tracks != null) for (int i = 0; i < tracks.length() && library.size() < 10000; i++) {
            Track track = track(tracks.optJSONObject(i));
            if (track != null) library.add(track);
        }
        JSONArray lists = workspace.optJSONArray("playlists");
        Set<String> ids = new HashSet<>();
        if (lists != null) for (int i = 0; i < lists.length() && playlists.size() < 256; i++) {
            JSONObject object = lists.optJSONObject(i);
            if (object == null) continue;
            Playlist list = new Playlist();
            list.id = object.optString("id", newId());
            if (!ids.add(list.id) || LIBRARY.equals(list.id)) continue;
            list.name = name(object.optString("name"), "Playlist");
            // Loop playlists are an iPad and Mac feature: phones play them as normal playlists.
            list.isLoop = false;
            list.repeatEnabled = object.optBoolean("repeatEnabled", false);
            list.autoAdvance = object.optBoolean("autoAdvance", false);
            list.numerator = Math.max(1, Math.min(16, object.optInt("numerator", 4)));
            int denominator = object.optInt("denominator", 4);
            list.denominator = denominator == 2 || denominator == 8 || denominator == 16 ? denominator : 4;
            JSONArray entries = object.optJSONArray("tracks");
            if (entries != null) for (int k = 0; k < entries.length() && list.tracks.size() < 2000; k++) {
                Track track = track(entries.optJSONObject(k));
                if (track != null) list.tracks.add(track);
            }
            playlists.add(list);
        }
        JSONObject sidebar = workspace.optJSONObject("playlistSidebar");
        hasSidebar = sidebar != null;
        if (sidebar != null) {
            scope = sidebar.optString("scope", "all");
            if ("bundled".equals(scope)) scope = "all";
            sidebarRepeat = sidebar.optBoolean("repeatEnabled", false);
            sidebarAuto = sidebar.optBoolean("autoAdvance", false);
            JSONArray stored = sidebar.optJSONArray("blocks");
            if (stored != null) for (int i = 0; i < stored.length() && blocks.size() < 2000; i++) {
                JSONObject object = stored.optJSONObject(i);
                if (object == null) continue;
                Block block = new Block();
                block.id = object.optString("id", newId());
                block.scope = object.optString("scope", "all");
                block.name = name(object.optString("name"), "Bloco");
                blocks.add(block);
            }
            Object orders = sidebar.opt("order");
            if (orders instanceof JSONObject) {
                JSONObject map = (JSONObject) orders;
                Iterator<String> keys = map.keys();
                while (keys.hasNext()) { String key = keys.next(); putOrder(key, map.optJSONArray(key)); }
            } else if (orders instanceof JSONArray) {
                // Swift writes [String: [String]] as an object; tolerate the array form too.
                JSONArray pairs = (JSONArray) orders;
                for (int i = 0; i + 1 < pairs.length(); i += 2) putOrder(pairs.optString(i), pairs.optJSONArray(i + 1));
            }
        }
        if (scope.length() > 64 || (!"all".equals(scope) && scopePlaylist() == null)) scope = "all";
        String selected = workspace.isNull("selectedPlaylist") ? null : workspace.optString("selectedPlaylist", null);
        selectedPlaylist = selected != null && playlist(selected) != null ? selected : LIBRARY;
        String track = workspace.isNull("selectedTrack") ? null : workspace.optString("selectedTrack", null);
        Playlist list = playlist(selectedPlaylist);
        selectedTrack = null;
        if (track != null && list != null) for (Track entry : list.tracks) if (entry.id.equals(track)) selectedTrack = track;
    }

    private void putOrder(String key, JSONArray ids) {
        if (key == null || ids == null || key.length() > 64) return;
        List<String> list = new ArrayList<>();
        for (int i = 0; i < ids.length() && list.size() < 10000; i++) {
            String id = ids.optString(i, "");
            if (!id.isEmpty() && id.length() <= 64 && !list.contains(id)) list.add(id);
        }
        order.put(key, list);
    }

    private static Track track(JSONObject object) {
        if (object == null) return null;
        String key = object.optString("key", "");
        if (key.isEmpty()) return null;
        return new Track(object.optString("id", newId()), name(object.optString("name"), "Audio"), key);
    }

    void write(JSONObject workspace) throws Exception {
        JSONArray tracks = new JSONArray();
        for (Track track : allLibrary()) tracks.put(json(track));
        workspace.put("libraryTracks", tracks);
        JSONArray lists = new JSONArray();
        for (Playlist list : playlists) {
            JSONArray entries = new JSONArray();
            for (Track track : list.tracks) entries.put(json(track));
            lists.put(new JSONObject().put("id", list.id).put("name", list.name).put("isLoop", list.isLoop)
                .put("tracks", entries).put("repeatEnabled", list.repeatEnabled).put("autoAdvance", list.autoAdvance)
                .put("numerator", list.numerator).put("denominator", list.denominator));
        }
        workspace.put("playlists", lists);
        if (hasSidebar) {
            JSONArray stored = new JSONArray();
            for (Block block : blocks) stored.put(new JSONObject().put("id", block.id).put("scope", block.scope).put("name", block.name));
            JSONObject orders = new JSONObject();
            for (Map.Entry<String, List<String>> entry : order.entrySet()) orders.put(entry.getKey(), new JSONArray(entry.getValue()));
            workspace.put("playlistSidebar", new JSONObject().put("scope", scope).put("repeatEnabled", sidebarRepeat)
                .put("autoAdvance", sidebarAuto).put("blocks", stored).put("order", orders));
        }
        if (selectedPlaylist == null) workspace.remove("selectedPlaylist"); else workspace.put("selectedPlaylist", selectedPlaylist);
        if (selectedTrack == null) workspace.remove("selectedTrack"); else workspace.put("selectedTrack", selectedTrack);
    }

    private static JSONObject json(Track track) throws Exception {
        return new JSONObject().put("id", track.id).put("name", track.name).put("key", track.key);
    }
}
