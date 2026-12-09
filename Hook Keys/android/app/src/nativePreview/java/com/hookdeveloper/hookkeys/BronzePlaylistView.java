package com.hookdeveloper.hookkeys;

import android.app.AlertDialog;
import android.content.Context;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.text.InputFilter;
import android.text.TextUtils;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.BaseAdapter;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.GridView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/** BronzeNativePlaylistLibrary: All and the playlists, their songs, importing and the playlist editor. */
final class BronzePlaylistView extends FrameLayout {
    interface Host {
        void closePlaylist();
        void addMusic(String playlistId);
    }

    private static final int SURFACE = 0xff0f0f0f, BRONZE_LIGHT = 0xfff0ad66, FIELD = 0xc2494949;
    private static final int DIALOG = android.R.style.Theme_Material_Dialog_Alert;
    private final BronzeDeck deck;
    private final Host host;
    private final float d;
    private final Typeface font;
    private final LinearLayout content;
    private boolean compact;
    /** 0 closed, 2 name, 3 songs (the phone skips the type choice). */
    private int editorStage;
    private String editorId;
    private String editorName = "";
    private final Set<String> chosen = new HashSet<>();
    private GridView grid;

    BronzePlaylistView(Context context, BronzeDeck deck, Host host) {
        super(context);
        this.deck = deck;
        this.host = host;
        d = getResources().getDisplayMetrics().density;
        font = Typeface.createFromAsset(context.getAssets(), "fonts/JetBrainsMono-ExtraBold.ttf");
        setBackgroundColor(SURFACE);
        setClickable(true);
        content = new LinearLayout(context);
        content.setOrientation(LinearLayout.VERTICAL);
        addView(content, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
        setContentDescription("Playlist");
    }

    void open() {
        editorStage = 0;
        if (deck.playlists.selected() == null) deck.selectPlaylist(BronzePlaylists.LIBRARY, false);
        rebuild();
    }

    /** Voltar: the editor steps back, the library closes. */
    void back() {
        if (editorStage == 3) { editorStage = 2; rebuild(); }
        else if (editorStage == 2) { editorStage = 0; rebuild(); }
        else host.closePlaylist();
    }

    void deckChanged() {
        if (getVisibility() != VISIBLE) return;
        // Typing a name must not lose focus: the editor rebuilds only on its own actions.
        if (editorStage == 2) return;
        rebuild();
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        if (w != oldw || h != oldh) post(this::rebuild);
    }

    private boolean busy() { return deck.importingMedia || deck.loadingTrack; }

    private String shownPlaylist;
    private int shownStage = -1;

    void rebuild() {
        // The song list keeps its scroll position while the same list is rebuilt.
        int keep = grid != null && editorStage == shownStage
            && (editorStage != 0 || deck.playlists.selectedPlaylist.equals(shownPlaylist)) ? grid.getFirstVisiblePosition() : 0;
        shownPlaylist = deck.playlists.selectedPlaylist;
        shownStage = editorStage;
        content.removeAllViews();
        grid = null;
        compact = getHeight() > 0 && getHeight() < 500 * d;
        int pad = dp(10);
        // The frame already keeps the cutout padding; the content adds only its margin.
        content.setPadding(pad, pad, pad, pad);
        if (editorStage > 0) { buildEditor(); if (grid != null) grid.setSelection(keep); return; }
        TextView title = text("Playlist", compact ? 15 : 22, 0xffffffff);
        title.setGravity(Gravity.CENTER);
        content.addView(title, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(compact ? 20 : 30)));
        LinearLayout body = new LinearLayout(getContext());
        LinearLayout.LayoutParams bodyParams = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 0, 1);
        bodyParams.topMargin = dp(compact ? 5 : 10);
        content.addView(body, bodyParams);
        // Sets: All, then the user playlists (hold to edit).
        ScrollView setsScroll = new ScrollView(getContext());
        setsScroll.setBackground(fill(0x33000000, 6));
        LinearLayout sets = new LinearLayout(getContext());
        sets.setOrientation(LinearLayout.VERTICAL);
        sets.setPadding(dp(5), dp(5), dp(5), dp(5));
        setsScroll.addView(sets);
        int setHeight = dp(compact ? 32 : 44);
        sets.addView(setButton("All", BronzePlaylists.LIBRARY), new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, setHeight));
        View divider = new View(getContext());
        divider.setBackgroundColor(0x33ffffff);
        LinearLayout.LayoutParams dividerParams = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, Math.max(1, dp(0.5f)));
        dividerParams.setMargins(0, dp(5), 0, dp(5));
        sets.addView(divider, dividerParams);
        for (BronzePlaylists.Playlist list : deck.playlists.playlists) {
            TextView button = setButton(list.name, list.id);
            button.setOnLongClickListener(v -> { if (!busy()) edit(list); return true; });
            LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, setHeight);
            params.bottomMargin = dp(5);
            sets.addView(button, params);
        }
        body.addView(setsScroll, new LinearLayout.LayoutParams(dp(compact ? 120 : 190), LinearLayout.LayoutParams.MATCH_PARENT));
        FrameLayout songs = new FrameLayout(getContext());
        songs.setBackground(fill(0x33000000, 6));
        LinearLayout.LayoutParams songsParams = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1);
        songsParams.leftMargin = dp(compact ? 5 : 10);
        body.addView(songs, songsParams);
        BronzePlaylists.Playlist playlist = deck.playlists.selected();
        boolean all = BronzePlaylists.LIBRARY.equals(deck.playlists.selectedPlaylist);
        List<BronzePlaylists.Track> tracks = playlist == null ? new ArrayList<>() : playlist.tracks;
        if (tracks.isEmpty()) {
            TextView empty = text(all ? "Nenhuma música adicionada." : "Esta playlist ainda não possui músicas.", 12, 0x99ffffff);
            empty.setGravity(Gravity.CENTER_HORIZONTAL);
            empty.setPadding(dp(20), dp(20), dp(20), dp(20));
            songs.addView(empty, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT));
        } else {
            grid = songGrid(tracks, track -> track.id.equals(deck.trackId) && playlist.id.equals(deck.trackPlaylist),
                track -> { if (!busy()) deck.selectUserTrack(track.id, false); },
                track -> confirmRemove(track, all, playlist));
            songs.addView(grid, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
            grid.setSelection(keep);
        }
        if (busy()) {
            TextView progress = text(deck.importingMedia ? "Adicionando músicas…" : "Carregando…", 11, BRONZE_LIGHT);
            progress.setGravity(Gravity.CENTER);
            LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(18));
            params.topMargin = dp(4);
            content.addView(progress, params);
        }
        LinearLayout actions = new LinearLayout(getContext());
        LinearLayout.LayoutParams actionsParams = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(compact ? 36 : 50));
        actionsParams.topMargin = dp(compact ? 5 : 10);
        content.addView(actions, actionsParams);
        TextView back = action("Voltar", 0);
        back.setOnClickListener(v -> back());
        TextView deleteAll = action("Delete All", 2);
        deleteAll.setOnClickListener(v -> confirmDeleteAll(playlist, all));
        enable(deleteAll, !busy() && !tracks.isEmpty());
        TextView add = action("Add música", 1);
        add.setOnClickListener(v -> host.addMusic(playlist == null ? BronzePlaylists.LIBRARY : playlist.id));
        enable(add, !busy());
        TextView create = action("Create playlist", 3);
        create.setOnClickListener(v -> { editorId = null; editorName = ""; chosen.clear(); editorStage = 2; rebuild(); });
        enable(create, !busy());
        int gap = dp(compact ? 5 : 10);
        for (TextView view : new TextView[]{back, deleteAll, add, create}) {
            LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1);
            if (view != create) params.rightMargin = gap;
            actions.addView(view, params);
        }
    }

    private interface TrackAction { void run(BronzePlaylists.Track track); }
    private interface TrackTest { boolean test(BronzePlaylists.Track track); }

    /** Four columns of song buttons (BronzePlaylistMusicStyle). */
    private GridView songGrid(List<BronzePlaylists.Track> tracks, TrackTest selected, TrackAction tap, TrackAction hold) {
        GridView view = new GridView(getContext());
        view.setNumColumns(4);
        view.setHorizontalSpacing(dp(5));
        view.setVerticalSpacing(dp(5));
        view.setPadding(dp(5), dp(5), dp(5), dp(5));
        view.setClipToPadding(false);
        view.setSelector(new android.graphics.drawable.ColorDrawable(0));
        int height = dp(compact ? 44 : 56);
        view.setAdapter(new BaseAdapter() {
            @Override public int getCount() { return tracks.size(); }
            @Override public Object getItem(int position) { return tracks.get(position); }
            @Override public long getItemId(int position) { return position; }
            @Override public View getView(int position, View convert, ViewGroup parent) {
                TextView cell = convert instanceof TextView ? (TextView) convert : text("", 12, 0xffffffff);
                BronzePlaylists.Track track = tracks.get(position);
                boolean on = selected.test(track);
                cell.setText(track.name);
                cell.setMaxLines(2);
                cell.setEllipsize(TextUtils.TruncateAt.END);
                cell.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
                cell.setPadding(dp(8), 0, dp(8), 0);
                GradientDrawable face = new GradientDrawable(GradientDrawable.Orientation.TL_BR,
                    on ? new int[]{0xff168b3d, 0xff063c1a} : new int[]{0xff2f2f33, 0xff0f0f11});
                face.setCornerRadius(dp(7));
                face.setStroke(Math.max(1, dp(1.5f)), on ? 0xff41ea77 : 0xff65564c);
                cell.setBackground(face);
                cell.setLayoutParams(new GridView.LayoutParams(GridView.LayoutParams.MATCH_PARENT, height));
                return cell;
            }
        });
        view.setOnItemClickListener((parent, item, position, id) -> tap.run(tracks.get(position)));
        view.setOnItemLongClickListener((parent, item, position, id) -> { if (hold != null && !busy()) hold.run(tracks.get(position)); return true; });
        return view;
    }

    private void confirmRemove(BronzePlaylists.Track track, boolean all, BronzePlaylists.Playlist playlist) {
        new AlertDialog.Builder(getContext(), DIALOG).setTitle(track.name)
            .setNegativeButton("Cancelar", null)
            .setPositiveButton(all ? "Apagar música da biblioteca" : "Retirar da playlist", (dialog, which) -> {
                if (all) deck.removeLibraryTrack(track.id); else deck.removeTrack(track.id, playlist.id);
            }).show();
    }

    private void confirmDeleteAll(BronzePlaylists.Playlist playlist, boolean all) {
        if (playlist == null) return;
        new AlertDialog.Builder(getContext(), DIALOG)
            .setTitle(all ? "Apagar todas as músicas da biblioteca e das playlists?" : "Retirar todas as músicas desta playlist?")
            .setNegativeButton("Cancelar", null)
            .setPositiveButton("Confirmar", (dialog, which) -> {
                for (BronzePlaylists.Track track : new ArrayList<>(playlist.tracks)) {
                    if (all) deck.removeLibraryTrack(track.id); else deck.removeTrack(track.id, playlist.id);
                }
            }).show();
    }

    private void edit(BronzePlaylists.Playlist list) {
        editorId = list.id;
        editorName = list.name;
        chosen.clear();
        Set<String> keys = new HashSet<>();
        for (BronzePlaylists.Track track : list.tracks) keys.add(track.key);
        for (BronzePlaylists.Track track : deck.playlists.allLibrary()) if (keys.contains(track.key)) chosen.add(track.id);
        editorStage = 2;
        rebuild();
    }

    private void buildEditor() {
        TextView title = text(editorId == null ? "Nova playlist" : "Editar playlist", compact ? 18 : 26, 0xffffffff);
        title.setGravity(Gravity.CENTER);
        content.addView(title, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(compact ? 26 : 36)));
        EditText field = null;
        if (editorStage == 2) {
            content.addView(new View(getContext()), new LinearLayout.LayoutParams(1, 0, 1));
            field = new EditText(getContext());
            field.setSingleLine(true);
            field.setHint("Nome da playlist");
            field.setHintTextColor(0x66ffffff);
            field.setTextColor(0xffffffff);
            field.setTypeface(font);
            field.setTextSize(TypedValue.COMPLEX_UNIT_DIP, 20);
            field.setFilters(new InputFilter[]{new InputFilter.LengthFilter(40)});
            field.setText(editorName);
            field.setSelection(field.getText().length());
            field.setBackground(fill(FIELD, 8));
            field.setPadding(dp(12), dp(8), dp(12), dp(8));
            content.addView(field, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
            content.addView(new View(getContext()), new LinearLayout.LayoutParams(1, 0, 1));
        } else {
            TextView name = text(editorName, 18, BRONZE_LIGHT);
            name.setGravity(Gravity.CENTER);
            content.addView(name, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
            List<BronzePlaylists.Track> library = deck.playlists.allLibrary();
            FrameLayout songs = new FrameLayout(getContext());
            LinearLayout.LayoutParams songsParams = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 0, 1);
            songsParams.topMargin = dp(8);
            content.addView(songs, songsParams);
            if (library.isEmpty()) {
                TextView empty = text("Nenhuma música adicionada. Você pode criar a playlist vazia.", 12, 0xffffffff);
                empty.setGravity(Gravity.CENTER_HORIZONTAL);
                empty.setPadding(dp(20), dp(20), dp(20), dp(20));
                songs.addView(empty, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT));
            } else {
                grid = songGrid(library, track -> chosen.contains(track.id), track -> {
                    if (!chosen.remove(track.id)) chosen.add(track.id);
                    if (grid != null) ((BaseAdapter) grid.getAdapter()).notifyDataSetChanged();
                }, null);
                songs.addView(grid, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
            }
        }
        LinearLayout actions = new LinearLayout(getContext());
        LinearLayout.LayoutParams actionsParams = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(compact ? 36 : 48));
        actionsParams.topMargin = dp(12);
        content.addView(actions, actionsParams);
        final EditText nameField = field;
        List<TextView> buttons = new ArrayList<>();
        TextView cancel = action(editorStage == 3 ? "Voltar" : "Cancelar", 0);
        cancel.setOnClickListener(v -> { hideKeyboard(nameField); back(); });
        buttons.add(cancel);
        if (editorStage == 2 && editorId != null) {
            TextView delete = action("Apagar playlist", 2);
            delete.setOnClickListener(v -> new AlertDialog.Builder(getContext(), DIALOG)
                .setTitle("Apagar esta playlist? As músicas continuam na biblioteca All.")
                .setNegativeButton("Cancelar", null)
                .setPositiveButton("Apagar playlist", (dialog, which) -> {
                    hideKeyboard(nameField);
                    String id = editorId;
                    editorStage = 0;
                    deck.deletePlaylist(id);
                    deck.selectPlaylist(BronzePlaylists.LIBRARY, false);
                    rebuild();
                }).show());
            buttons.add(delete);
        }
        TextView next = action(editorStage == 3 ? "Salvar" : "Continuar", 1);
        next.setOnClickListener(v -> {
            if (editorStage == 2) {
                editorName = nameField == null ? editorName : nameField.getText().toString();
                if (editorName.trim().isEmpty()) return;
                hideKeyboard(nameField);
                editorStage = 3;
                rebuild();
            } else {
                editorStage = 0;
                deck.savePlaylist(editorId, editorName, new HashSet<>(chosen));
                rebuild();
            }
        });
        buttons.add(next);
        if (nameField != null) {
            enable(next, !editorName.trim().isEmpty());
            nameField.addTextChangedListener(new android.text.TextWatcher() {
                @Override public void beforeTextChanged(CharSequence text, int start, int count, int after) { }
                @Override public void onTextChanged(CharSequence text, int start, int before, int count) {
                    editorName = text.toString();
                    enable(next, !editorName.trim().isEmpty());
                }
                @Override public void afterTextChanged(android.text.Editable text) { }
            });
        }
        for (int i = 0; i < buttons.size(); i++) {
            LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1);
            if (i < buttons.size() - 1) params.rightMargin = dp(10);
            actions.addView(buttons.get(i), params);
        }
    }

    private void hideKeyboard(View view) {
        if (view == null) return;
        android.view.inputmethod.InputMethodManager input =
            (android.view.inputmethod.InputMethodManager) getContext().getSystemService(Context.INPUT_METHOD_SERVICE);
        if (input != null) input.hideSoftInputFromWindow(view.getWindowToken(), 0);
    }

    // MARK: styles

    private TextView setButton(String title, String id) {
        boolean selected = id.equals(deck.playlists.selectedPlaylist);
        int[] palette = selected ? BronzePlayerView.GREEN : BronzePlayerView.GREY;
        TextView view = text(title, compact ? 11 : 13, 0xffffffff);
        view.setGravity(Gravity.CENTER);
        view.setSingleLine(true);
        view.setEllipsize(TextUtils.TruncateAt.END);
        view.setPadding(dp(6), 0, dp(6), 0);
        GradientDrawable face = new GradientDrawable(GradientDrawable.Orientation.TL_BR, new int[]{palette[0], palette[1]});
        face.setCornerRadius(dp(7));
        face.setStroke(Math.max(1, dp(selected ? 2 : 1)), selected ? 0xffffffff : palette[2]);
        view.setBackground(face);
        view.setOnClickListener(v -> { if (!busy()) deck.selectPlaylist(id, false); });
        pressable(view);
        return view;
    }

    /** BronzeConfigActionStyle: 0 back, 1 on, 2 off, 3 reset. */
    private TextView action(String label, int kind) {
        int[][] colors = {{0xffaaa6b0, 0xff77737e}, {0xff38d97b, 0xff087438}, {0xfff15a50, 0xff891c18}, {0xff322720, 0xff100c0a}};
        TextView view = text(label, compact ? 12 : 15, kind == 0 ? 0xff000000 : kind == 3 ? BRONZE_LIGHT : 0xffffffff);
        view.setGravity(Gravity.CENTER);
        view.setSingleLine(true);
        view.setEllipsize(TextUtils.TruncateAt.END);
        GradientDrawable face = new GradientDrawable(GradientDrawable.Orientation.TL_BR, colors[kind]);
        face.setCornerRadius(dp(7));
        if (kind != 3) face.setStroke(Math.max(1, dp(1)), 0x4dffffff);
        view.setBackground(face);
        pressable(view);
        return view;
    }

    private static void enable(View view, boolean enabled) {
        view.setEnabled(enabled);
        view.setAlpha(enabled ? 1 : 0.5f);
    }

    private void pressable(View view) {
        view.setOnTouchListener((v, event) -> {
            if (!v.isEnabled()) return false;
            if (event.getActionMasked() == MotionEvent.ACTION_DOWN) v.setAlpha(0.75f);
            else if (event.getActionMasked() == MotionEvent.ACTION_UP || event.getActionMasked() == MotionEvent.ACTION_CANCEL) v.setAlpha(1);
            return false;
        });
    }

    private GradientDrawable fill(int color, float radius) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(color);
        shape.setCornerRadius(dp(radius));
        return shape;
    }

    private TextView text(String value, float size, int color) {
        TextView view = new TextView(getContext());
        view.setText(value);
        view.setTextSize(TypedValue.COMPLEX_UNIT_DIP, size);
        view.setTextColor(color);
        view.setTypeface(font);
        view.setIncludeFontPadding(false);
        return view;
    }

    private int dp(float value) { return Math.round(value * d); }
}
