package com.hookdeveloper.hookkeys;

import android.app.Activity;
import android.app.AlertDialog;
import android.graphics.Insets;
import android.os.Bundle;
import android.text.InputType;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.View;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.EditText;
import android.widget.Toast;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.File;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.Comparator;
import java.util.List;
import java.util.Locale;
import java.util.UUID;

/** Native Android host of Bronze Keys: the player screen over the shared C++ engine, without a WebView. */
public final class NativePreviewActivity extends Activity implements BronzeDeck.Listener, BronzePlayerView.Host, BronzeModuleEditorView.Host,
        BronzeLibraryView.Host, BronzeSettingsView.Host, BronzeMidi.Listener, BronzePlaylistView.Host {
    private static final int DIALOG = android.R.style.Theme_Material_Dialog_Alert;
    private BronzeDeck deck;
    private BronzePlayerView player;
    private BronzeModuleEditorView editor;
    private static final int PICK_SOUNDFONT = 41;
    private CatalogSoundFiles files;
    private BronzeLibrary library;
    private BronzeLibraryView libraryView;
    private int importModule = -1;
    private static final int BLUETOOTH_PERMISSION = 42;
    private static final int PICK_EFFECT = 43;
    private static final int PICK_MUSIC = 44;
    private String importPlaylist;
    private BronzePlaylistView playlistView;
    private BronzePlaylistSidebar sidebar;
    private FrameLayout root;
    private int[] importEffect;
    private Runnable effectRefresh;
    private BronzeMidi midi;
    private BronzeSettingsView settingsView;
    private Toast toast;

    @Override
    protected void onCreate(Bundle savedState) {
        super.onCreate(savedState);
        files = new CatalogSoundFiles(getFilesDir());
        deck = new BronzeDeck(this);
        deck.setListener(this);
        player = new BronzePlayerView(this, deck, this);
        editor = new BronzeModuleEditorView(this, deck, this);
        editor.setVisibility(View.GONE);
        library = new BronzeLibrary(this, files);
        deck.pedalNoiseSounds = library::pedalNoise;
        library.addListener(new BronzeLibrary.Listener() {
            @Override public void libraryChanged() { deck.resendPedalNoise(); }
            @Override public void libraryProgress() {}
        });
        libraryView = new BronzeLibraryView(this, deck, library, this);
        libraryView.setVisibility(View.GONE);
        midi = new BronzeMidi(this);
        midi.setListener(this);
        settingsView = new BronzeSettingsView(this, deck, midi, library, this);
        settingsView.setVisibility(View.GONE);
        playlistView = new BronzePlaylistView(this, deck, this);
        playlistView.setVisibility(View.GONE);
        sidebar = new BronzePlaylistSidebar(this, deck);
        sidebar.setVisibility(View.GONE);
        for (View view : new View[]{player, editor, libraryView, settingsView, playlistView, sidebar}) {
            view.setOnApplyWindowInsetsListener((target, insets) -> {
                Insets cutout = insets.getInsetsIgnoringVisibility(WindowInsets.Type.displayCutout());
                // BronzePhoneLandscapeLayout.margins: the camera side keeps its cutout less 8 dp
                // (at least 1 dp); a side without a camera reports no cutout and stays at the edge.
                int left = cameraMargin(cutout.left), right = cameraMargin(cutout.right);
                // Beside the sidebar the player has no screen edge on its left, the sidebar none on its right.
                if (target == player && sidebar.getVisibility() == View.VISIBLE) left = 0;
                if (target == sidebar) right = 0;
                target.setPadding(left, cutout.top, right, cutout.bottom);
                if (target == player) player.rebuild();
                return insets;
            });
        }
        root = new FrameLayout(this);
        root.setBackgroundColor(0xff000000);
        root.addView(sidebar, new FrameLayout.LayoutParams(0, FrameLayout.LayoutParams.MATCH_PARENT));
        root.addView(player, new FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
        root.addOnLayoutChangeListener((v, left, top, right, bottom, oldLeft, oldTop, oldRight, oldBottom) -> {
            if (right - left != oldRight - oldLeft) v.post(this::layoutSidebar);
        });
        root.addView(editor, new FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
        root.addView(libraryView, new FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
        root.addView(settingsView, new FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
        root.addView(playlistView, new FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
        getWindow().setDecorFitsSystemWindows(false);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        getWindow().getAttributes().layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
        setContentView(root);
        hideSystemBars();
        deck.start();
        midi.start();
    }

    // MARK: deck

    @Override
    public void deckChanged() {
        player.rebuild();
        if (editor.getVisibility() == View.VISIBLE) editor.rebuild();
        libraryView.deckChanged();
        settingsView.deckChanged();
        if (metronomeRefresh != null) metronomeRefresh.run();
        if (effectRefresh != null) effectRefresh.run();
        playlistView.deckChanged();
        sidebar.deckChanged();
    }

    // MARK: external MIDI

    @Override
    public void midiDevicesChanged() {
        settingsView.midiDevicesChanged();
    }

    @Override
    public void midiMessage(int slot, String device, int status, int data1, int data2) {
        deck.midiMessage(slot, device, status, data1, data2);
    }

    @Override
    public void deckMessage(String text) {
        show(text);
    }

    private void show(String text) {
        if (toast != null) toast.cancel();
        toast = Toast.makeText(this, text, Toast.LENGTH_SHORT);
        toast.show();
    }

    // MARK: host

    @Override
    public void notYet(String feature) {
        show(feature + " chega nas próximas etapas da versão nativa.");
    }

    @Override
    public void openModule(int module) {
        if (deck.engine != BronzeDeck.Engine.READY) { show("Aguarde o motor ficar pronto."); return; }
        deck.stopKeyboardNotes();
        editor.open(module);
        editor.setVisibility(View.VISIBLE);
        editor.requestApplyInsets();
    }

    // MARK: module editor

    @Override
    public void closeModuleEditor() {
        editor.setVisibility(View.GONE);
        player.rebuild();
    }

    @Override
    public void onBackPressed() {
        if (playlistView.getVisibility() == View.VISIBLE) playlistView.back();
        else if (settingsView.getVisibility() == View.VISIBLE) settingsView.back();
        else if (libraryView.getVisibility() == View.VISIBLE) { if (!libraryView.back()) closeLibrary(); }
        else if (editor.getVisibility() == View.VISIBLE) editor.back();
        else super.onBackPressed();
    }

    private void editPerformance(int module, Edit change) {
        JSONObject value = deck.page(module, "performance");
        try { change.apply(value); } catch (Exception error) { return; }
        deck.setPage(module, "performance", value);
    }

    private interface Edit { void apply(JSONObject value) throws Exception; }

    @Override
    public void chooseModuleInput(int module) {
        String[] names = {"Todos os dispositivos ativos", "MIDI 1", "MIDI 2", "MIDI 3"};
        int selected = deck.page(module, "performance").optInt("input", -1) + 1;
        new AlertDialog.Builder(this, DIALOG)
            .setTitle("Dispositivo MIDI")
            .setSingleChoiceItems(names, selected, (dialog, which) -> {
                editPerformance(module, v -> v.put("input", which - 1));
                dialog.dismiss();
            })
            .setNegativeButton("Voltar", null)
            .show();
    }

    @Override
    public void chooseModuleOutput(int module) {
        int channels = Math.max(1, Math.min(32, BronzeEngine.nativeOutputChannels()));
        List<int[]> routes = new ArrayList<>();
        for (int start = 0; start + 1 < channels; start += 2) routes.add(new int[]{start, 2});
        for (int start = 0; start < channels; start++) routes.add(new int[]{start, 1});
        String[] names = new String[routes.size() + 1];
        names[0] = "Padrão";
        for (int i = 0; i < routes.size(); i++) {
            int[] route = routes.get(i);
            names[i + 1] = route[1] == 2 ? (route[0] + 1) + " + " + (route[0] + 2) : (route[0] + 1) + " · Mono";
        }
        JSONObject current = deck.page(module, "performance");
        String title = BronzeModuleEditorView.outputTitle(current);
        int selected = 0;
        for (int i = 0; i < names.length; i++) if (names[i].equals(title)) selected = i;
        new AlertDialog.Builder(this, DIALOG)
            .setTitle("Saída do módulo")
            .setSingleChoiceItems(names, selected, (dialog, which) -> {
                editPerformance(module, v -> {
                    v.put("outputUsesDefault", which == 0);
                    int[] route = which == 0 ? new int[]{0, 2} : routes.get(which - 1);
                    v.put("outputStart", route[0]).put("outputCount", route[1]);
                });
                dialog.dismiss();
            })
            .setNegativeButton("Voltar", null)
            .show();
    }

    @Override
    public void editPolyphony(int module) {
        EditText field = new EditText(this);
        field.setInputType(InputType.TYPE_CLASS_NUMBER);
        field.setText(String.valueOf(deck.page(module, "performance").optInt("polyphony", 64)));
        field.setSelectAllOnFocus(true);
        new AlertDialog.Builder(this, DIALOG)
            .setTitle("Polifonia")
            .setMessage("Escolha entre 1 e 128 vozes simultâneas para este módulo.")
            .setView(field)
            .setNegativeButton("Voltar", null)
            .setPositiveButton("OK", (dialog, which) -> {
                int count;
                try { count = Integer.parseInt(field.getText().toString().trim()); } catch (NumberFormatException error) { count = 0; }
                if (count < 1 || count > 128) { show("Escolha entre 1 e 128 vozes."); return; }
                int value = count;
                editPerformance(module, v -> v.put("polyphony", value));
            })
            .show();
    }

    @Override
    public void chooseCutSlope(int module, int band) {
        String[] names = new String[8];
        for (int i = 0; i < 8; i++) names[i] = BronzeModuleSettings.cutSlope(i + 1);
        JSONObject eq = deck.page(module, "equalizer");
        int selected = eq.optJSONArray("bands").optJSONObject(band).optInt("cutStages", 1) - 1;
        new AlertDialog.Builder(this, DIALOG)
            .setTitle("Inclinação do corte")
            .setSingleChoiceItems(names, selected, (dialog, which) -> {
                JSONObject next = deck.page(module, "equalizer");
                try { next.getJSONArray("bands").getJSONObject(band).put("cutStages", which + 1); } catch (Exception error) { return; }
                deck.setPage(module, "equalizer", next);
                dialog.dismiss();
            })
            .setNegativeButton("Voltar", null)
            .show();
    }

    @Override
    public void confirmPageReset(Runnable reset) {
        new AlertDialog.Builder(this, DIALOG)
            .setTitle("Restaurar os parâmetros desta página?")
            .setNegativeButton("Cancelar", null)
            .setPositiveButton("Restaurar", (dialog, which) -> reset.run())
            .show();
    }

    // MARK: Bronze Synth presets (BronzeNativeSynthPresetEditor)

    @Override
    public void editSynthPreset(int index) {
        BronzeSynthCatalog catalog = deck.synthCatalog;
        float density = getResources().getDisplayMetrics().density;
        int pad = Math.round(20 * density);
        android.widget.LinearLayout layout = new android.widget.LinearLayout(this);
        layout.setOrientation(android.widget.LinearLayout.VERTICAL);
        layout.setPadding(pad, Math.round(8 * density), pad, 0);
        EditText name = new EditText(this);
        name.setSingleLine(true);
        name.setHint("Nome do preset");
        name.setText(deck.synthPresetName(index));
        name.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_WORDS);
        layout.addView(name);
        android.widget.TextView colorTitle = new android.widget.TextView(this);
        colorTitle.setPadding(0, Math.round(12 * density), 0, Math.round(6 * density));
        layout.addView(colorTitle);
        android.widget.LinearLayout swatches = new android.widget.LinearLayout(this);
        int[] color = {deck.synthPresetColor(index)};
        View[] views = new View[catalog.colors.length];
        Runnable paint = () -> {
            colorTitle.setText("Cor do preset · " + catalog.colorName(color[0]));
            for (int i = 0; i < views.length; i++) {
                android.graphics.drawable.GradientDrawable face = new android.graphics.drawable.GradientDrawable();
                face.setColor(catalog.colors[i]);
                face.setCornerRadius(7 * density);
                if (i == color[0]) face.setStroke(Math.round(3 * density), 0xffffffff);
                views[i].setBackground(face);
            }
        };
        for (int i = 0; i < views.length; i++) {
            int choice = i;
            View swatch = new View(this);
            swatch.setContentDescription(catalog.colorName(i));
            swatch.setOnClickListener(v -> { color[0] = choice; paint.run(); });
            android.widget.LinearLayout.LayoutParams params = new android.widget.LinearLayout.LayoutParams(0, Math.round(42 * density), 1);
            params.setMargins(Math.round(3 * density), 0, Math.round(3 * density), 0);
            swatches.addView(swatch, params);
            views[i] = swatch;
        }
        layout.addView(swatches);
        paint.run();
        boolean active = deck.activeSynth() == index;
        AlertDialog.Builder builder = new AlertDialog.Builder(this, DIALOG)
            .setTitle("Bronze Synth · Preset " + (index + 1))
            .setView(layout)
            .setNegativeButton("Cancelar", null)
            .setPositiveButton(active ? "Salvar" : "Salvar nome e cor",
                (dialog, which) -> deck.saveSynthPreset(index, name.getText().toString(), color[0], false));
        if (!active) builder.setNeutralButton("Copiar o som atual", (dialog, which) -> {
            if (!deck.synthPresetHasSound(index)) { deck.saveSynthPreset(index, name.getText().toString(), color[0], true); return; }
            new AlertDialog.Builder(this, DIALOG)
                .setTitle("Substituir este preset do Bronze Synth?")
                .setNegativeButton("Cancelar", null)
                .setPositiveButton("Substituir", (d, w) -> deck.saveSynthPreset(index, name.getText().toString(), color[0], true))
                .show();
        });
        builder.show();
    }

    // MARK: presets and banks (BronzeNativePresetEditor, bankEditor)

    private BronzeDeck.BankCopy copiedBank;

    /** Name, preview and one of the 16 colours; OK stores the current sound in an empty slot. */
    @Override
    public void editPreset(int index) {
        float density = getResources().getDisplayMetrics().density;
        int pad = Math.round(20 * density);
        android.widget.LinearLayout layout = new android.widget.LinearLayout(this);
        layout.setOrientation(android.widget.LinearLayout.VERTICAL);
        layout.setPadding(pad, Math.round(8 * density), pad, 0);
        EditText name = new EditText(this);
        name.setSingleLine(true);
        name.setHint("Nome do preset");
        name.setFilters(new android.text.InputFilter[]{new android.text.InputFilter.LengthFilter(20)});
        String current = deck.presetNames[index];
        name.setText("Empty".equals(current) ? "Preset" : current);
        name.setSelectAllOnFocus(true);
        layout.addView(name);
        android.widget.TextView preview = new android.widget.TextView(this);
        preview.setGravity(android.view.Gravity.CENTER);
        preview.setTextColor(0xff000000);
        preview.setTextSize(16);
        preview.setTypeface(android.graphics.Typeface.createFromAsset(getAssets(), "fonts/JetBrainsMono-ExtraBold.ttf"));
        android.widget.LinearLayout.LayoutParams previewParams = new android.widget.LinearLayout.LayoutParams(
            android.widget.LinearLayout.LayoutParams.MATCH_PARENT, Math.round(44 * density));
        previewParams.setMargins(0, Math.round(8 * density), 0, Math.round(8 * density));
        layout.addView(preview, previewParams);
        int[] color = {deck.presetColor(index)};
        View[] views = new View[16];
        Runnable paint = () -> {
            int value = BronzePlayerView.PRESET_COLORS[color[0]];
            android.graphics.drawable.GradientDrawable face = new android.graphics.drawable.GradientDrawable(
                android.graphics.drawable.GradientDrawable.Orientation.TL_BR, new int[]{value, (value & 0x00ffffff) | 0xad000000});
            face.setCornerRadius(6 * density);
            preview.setBackground(face);
            preview.setText(String.format(Locale.US, "%02d  %s", index % 16 + 1, name.getText()));
            for (int i = 0; i < 16; i++) {
                android.graphics.drawable.GradientDrawable swatch = new android.graphics.drawable.GradientDrawable();
                swatch.setColor(BronzePlayerView.PRESET_COLORS[i]);
                swatch.setCornerRadius(7 * density);
                if (i == color[0]) swatch.setStroke(Math.round(2 * density), 0xffffffff);
                views[i].setBackground(swatch);
            }
        };
        for (int row = 0; row < 2; row++) {
            android.widget.LinearLayout line = new android.widget.LinearLayout(this);
            for (int column = 0; column < 8; column++) {
                int choice = row * 8 + column;
                View swatch = new View(this);
                swatch.setContentDescription("Cor " + (choice + 1));
                swatch.setOnClickListener(v -> { color[0] = choice; paint.run(); });
                android.widget.LinearLayout.LayoutParams params = new android.widget.LinearLayout.LayoutParams(0, Math.round(30 * density), 1);
                params.setMargins(Math.round(4 * density), Math.round(4 * density), Math.round(4 * density), Math.round(4 * density));
                line.addView(swatch, params);
                views[choice] = swatch;
            }
            layout.addView(line);
        }
        name.addTextChangedListener(new android.text.TextWatcher() {
            @Override public void beforeTextChanged(CharSequence text, int start, int count, int after) { }
            @Override public void onTextChanged(CharSequence text, int start, int before, int count) { paint.run(); }
            @Override public void afterTextChanged(android.text.Editable text) { }
        });
        paint.run();
        new AlertDialog.Builder(this, DIALOG)
            .setTitle("Preset " + (index % 16 + 1) + " · Banco " + deck.bankName(index / 16))
            .setView(layout)
            .setNegativeButton("Voltar", null)
            .setPositiveButton("OK", (dialog, which) -> {
                if (deck.applyingPreset) return;
                if (!deck.presetHasSound(index)) deck.savePreset(index, name.getText().toString(), color[0]);
                else deck.renamePreset(index, name.getText().toString(), color[0]);
            })
            .show();
    }

    // MARK: playlist

    @Override
    public void togglePlaylistSidebar() {
        boolean open = sidebar.getVisibility() != View.VISIBLE;
        sidebar.setVisibility(open ? View.VISIBLE : View.GONE);
        if (open) sidebar.shown();
        layoutSidebar();
    }

    private int cameraMargin(int cutout) {
        if (cutout <= 0) return 0;
        float density = getResources().getDisplayMetrics().density;
        return Math.max(Math.round(density), cutout - Math.round(8 * density));
    }

    /** BronzeNativePlayerView.deck: the sidebar takes 30% and the panel the rest, 2 dp apart. */
    private void layoutSidebar() {
        if (root == null) return;
        boolean open = sidebar.getVisibility() == View.VISIBLE;
        int width = root.getWidth();
        int side = open ? Math.round(width * 0.30f) : 0;
        FrameLayout.LayoutParams sideParams = (FrameLayout.LayoutParams) sidebar.getLayoutParams();
        sideParams.width = Math.max(0, side);
        sidebar.setLayoutParams(sideParams);
        FrameLayout.LayoutParams playerParams = (FrameLayout.LayoutParams) player.getLayoutParams();
        playerParams.leftMargin = open ? side + Math.round(2 * getResources().getDisplayMetrics().density) : 0;
        player.setLayoutParams(playerParams);
        player.setSplit(open);
        player.requestApplyInsets();
        sidebar.requestApplyInsets();
    }

    @Override
    public void openPlaylist() {
        playlistView.open();
        playlistView.setVisibility(View.VISIBLE);
        playlistView.requestApplyInsets();
    }

    @Override
    public void closePlaylist() {
        playlistView.setVisibility(View.GONE);
        player.rebuild();
    }

    @Override
    public void addMusic(String playlistId) {
        if (deck.importingMedia) return;
        importPlaylist = playlistId;
        android.content.Intent intent = new android.content.Intent(android.content.Intent.ACTION_OPEN_DOCUMENT)
            .addCategory(android.content.Intent.CATEGORY_OPENABLE).setType("audio/*")
            .putExtra(android.content.Intent.EXTRA_ALLOW_MULTIPLE, true);
        try { startActivityForResult(intent, PICK_MUSIC); }
        catch (android.content.ActivityNotFoundException error) { importPlaylist = null; show("Nenhum gerenciador de arquivos disponível."); }
    }

    /** BronzeTrackPositionDialog: the needle moves only while the song is stopped. */
    @Override
    public void editTrackPosition() {
        float density = getResources().getDisplayMetrics().density;
        android.widget.LinearLayout layout = new android.widget.LinearLayout(this);
        layout.setOrientation(android.widget.LinearLayout.VERTICAL);
        int pad = Math.round(16 * density);
        layout.setPadding(pad, Math.round(8 * density), pad, 0);
        android.widget.TextView name = new android.widget.TextView(this);
        name.setText(deck.trackName == null ? "Selecione uma música na playlist" : deck.trackName);
        name.setTextSize(16);
        name.setTextColor(0xffffffff);
        name.setSingleLine(true);
        name.setGravity(android.view.Gravity.CENTER);
        layout.addView(name);
        android.widget.TextView time = new android.widget.TextView(this);
        View needle = new View(this) {
            private final android.graphics.Paint paint = new android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG);
            @Override protected void onDraw(android.graphics.Canvas canvas) {
                float w = getWidth(), h = getHeight();
                paint.setColor(0xff1a1a1a);
                canvas.drawRoundRect(0, 0, w, h, 6 * density, 6 * density, paint);
                paint.setColor(0x40ffffff);
                for (int tick = 0; tick <= 20; tick++) {
                    float x = w * tick / 20;
                    canvas.drawRect(x, tick % 5 == 0 ? 15 * density : 35 * density, x + density, h - 15 * density, paint);
                }
                float x = (float) (w * Math.min(1, deck.trackPosition / Math.max(1, deck.trackDuration)));
                paint.setColor(0xfff0ad66);
                canvas.drawRect(x - density, 0, x + density, h, paint);
                android.graphics.Path arrow = new android.graphics.Path();
                arrow.moveTo(x - 7 * density, 2 * density); arrow.lineTo(x + 7 * density, 2 * density); arrow.lineTo(x, 14 * density); arrow.close();
                canvas.drawPath(arrow, paint);
                time.setText(String.format(Locale.US, "%.1f / %.1f s", deck.trackPosition, deck.trackDuration));
                if (deck.trackPlaying) postInvalidateDelayed(100);
            }
            @Override public boolean onTouchEvent(android.view.MotionEvent event) {
                deck.seekTrack(Math.max(0, Math.min(1, event.getX() / Math.max(1, getWidth()))) * deck.trackDuration);
                invalidate();
                return true;
            }
        };
        android.widget.LinearLayout.LayoutParams needleParams = new android.widget.LinearLayout.LayoutParams(
            android.widget.LinearLayout.LayoutParams.MATCH_PARENT, Math.round(100 * density));
        needleParams.setMargins(0, Math.round(12 * density), 0, Math.round(8 * density));
        layout.addView(needle, needleParams);
        time.setTextSize(12);
        time.setTextColor(0xffffffff);
        time.setGravity(android.view.Gravity.CENTER);
        layout.addView(time);
        if (deck.trackPlaying) {
            android.widget.TextView hint = new android.widget.TextView(this);
            hint.setText("Pare a música para mover a agulha.");
            hint.setTextSize(11);
            hint.setTextColor(0x99ffffff);
            hint.setGravity(android.view.Gravity.CENTER);
            layout.addView(hint);
        }
        new AlertDialog.Builder(this, DIALOG).setTitle("Posição da música").setView(layout)
            .setPositiveButton("Fechar", null).show();
    }

    private String displayName(android.net.Uri uri) {
        try (android.database.Cursor cursor = getContentResolver().query(uri,
                new String[]{android.provider.OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (cursor != null && cursor.moveToFirst() && !cursor.isNull(0)) return cursor.getString(0);
        } catch (RuntimeException ignored) { }
        String last = uri.getLastPathSegment();
        return last == null ? "" : last.substring(last.lastIndexOf('/') + 1);
    }

    /** BronzeNativeFXEditor: name, color, Learn Note, and for the user banks the mode and the audio file. */
    @Override
    public void editFX(int index) {
        int bank = deck.fxBank;
        float density = getResources().getDisplayMetrics().density;
        int pad = Math.round(16 * density);
        android.widget.LinearLayout layout = new android.widget.LinearLayout(this);
        layout.setOrientation(android.widget.LinearLayout.VERTICAL);
        layout.setPadding(pad, Math.round(8 * density), pad, 0);
        EditText name = new EditText(this);
        name.setSingleLine(true);
        name.setHint("Nome do efeito");
        name.setFilters(new android.text.InputFilter[]{new android.text.InputFilter.LengthFilter(12)});
        name.setText(deck.fxNames[bank][index]);
        name.setSelectAllOnFocus(true);
        if (bank != 0) layout.addView(name);
        android.widget.TextView preview = new android.widget.TextView(this);
        preview.setGravity(android.view.Gravity.CENTER);
        preview.setTextColor(0xffffffff);
        preview.setTextSize(19);
        preview.setTypeface(android.graphics.Typeface.createFromAsset(getAssets(), "fonts/JetBrainsMono-ExtraBold.ttf"));
        android.widget.LinearLayout.LayoutParams previewParams = new android.widget.LinearLayout.LayoutParams(
            android.widget.LinearLayout.LayoutParams.MATCH_PARENT, Math.round(56 * density));
        previewParams.setMargins(0, Math.round(8 * density), 0, Math.round(6 * density));
        layout.addView(preview, previewParams);
        int[] color = {deck.fxColor[bank][index]};
        String[] mode = {deck.fxTrigger[bank][index] == null ? "toggle" : deck.fxTrigger[bank][index]};
        String[] release = {deck.fxRelease[bank][index] == null ? "infinite" : deck.fxRelease[bank][index]};
        boolean[] showMode = {false};
        android.widget.LinearLayout swatches = new android.widget.LinearLayout(this);
        layout.addView(swatches);
        android.widget.LinearLayout dynamic = new android.widget.LinearLayout(this);
        dynamic.setOrientation(android.widget.LinearLayout.VERTICAL);
        layout.addView(dynamic);
        String target = "note:2:" + bank + ":" + index;
        String[] stored = {deck.fxNames[bank][index]};
        Runnable[] build = new Runnable[1];
        build[0] = () -> {
            // An imported file renames the effect: OK must not write the old name back.
            if (!deck.fxNames[bank][index].equals(stored[0])) {
                stored[0] = deck.fxNames[bank][index];
                name.setText(stored[0].substring(0, Math.min(12, stored[0].length())));
            }
            int value = BronzePlayerView.PRESET_COLORS[color[0]];
            android.graphics.drawable.GradientDrawable face = new android.graphics.drawable.GradientDrawable(
                android.graphics.drawable.GradientDrawable.Orientation.TL_BR, new int[]{value, (value & 0x00ffffff) | 0x59000000});
            face.setCornerRadius(8 * density);
            preview.setBackground(face);
            preview.setText(bank == 0 ? deck.fxNames[bank][index] : name.getText());
            swatches.removeAllViews();
            for (int i = 0; i < 8; i++) {
                int choice = i;
                View swatch = new View(this);
                android.graphics.drawable.GradientDrawable fill = new android.graphics.drawable.GradientDrawable();
                fill.setColor(BronzePlayerView.PRESET_COLORS[i]);
                fill.setCornerRadius(7 * density);
                if (i == color[0]) fill.setStroke(Math.round(2 * density), 0xffffffff);
                swatch.setBackground(fill);
                swatch.setContentDescription("Cor " + (i + 1));
                swatch.setOnClickListener(v -> { color[0] = choice; build[0].run(); });
                android.widget.LinearLayout.LayoutParams params = new android.widget.LinearLayout.LayoutParams(0, Math.round(30 * density), 1);
                params.setMargins(Math.round(3 * density), Math.round(3 * density), Math.round(3 * density), Math.round(3 * density));
                swatches.addView(swatch, params);
            }
            dynamic.removeAllViews();
            android.widget.LinearLayout learnRow = new android.widget.LinearLayout(this);
            learnRow.setPadding(0, Math.round(8 * density), 0, 0);
            android.widget.TextView learn = deckButton("Learn Note\n" + deck.noteMappingText(2, bank, index), BronzePlayerView.BRONZE, 12);
            learn.setSingleLine(false);
            learn.setIncludeFontPadding(false);
            learn.setTextSize(11);
            learn.setTextColor(0xff000000);
            learn.setOnClickListener(v -> learnMidi(target, deck.fxBankNames[bank] + " · Efeito " + (index + 1)));
            android.widget.TextView clean = deckButton("Clean", BronzePlayerView.RED, 12);
            clean.setOnClickListener(v -> new AlertDialog.Builder(this, DIALOG).setTitle("Limpar mapeamento?")
                .setNegativeButton("Cancelar", null)
                .setPositiveButton("Limpar", (d, w) -> clearMidiMapping(target)).show());
            learnRow.addView(learn, new android.widget.LinearLayout.LayoutParams(0, Math.round(50 * density), 1));
            android.widget.LinearLayout.LayoutParams cleanParams = new android.widget.LinearLayout.LayoutParams(Math.round(90 * density), Math.round(50 * density));
            cleanParams.leftMargin = Math.round(8 * density);
            learnRow.addView(clean, cleanParams);
            dynamic.addView(learnRow);
            if (bank == 0) return;
            android.widget.LinearLayout actions = new android.widget.LinearLayout(this);
            actions.setPadding(0, Math.round(8 * density), 0, 0);
            android.widget.TextView modeButton = deckButton("Modo · " + ("gate".equals(mode[0]) ? "Gate" : "Toggle"), BronzePlayerView.GREY, 12);
            modeButton.setOnClickListener(v -> { showMode[0] = !showMode[0]; build[0].run(); });
            android.widget.TextView choose = deckButton(deck.importingMedia ? "Importando…" : "Escolher FX", BronzePlayerView.GREY, 12);
            choose.setOnClickListener(v -> {
                if (deck.importingMedia || deck.loadingFXBank) return;
                importEffect = new int[]{bank, index};
                android.content.Intent intent = new android.content.Intent(android.content.Intent.ACTION_OPEN_DOCUMENT)
                    .addCategory(android.content.Intent.CATEGORY_OPENABLE).setType("audio/*");
                try { startActivityForResult(intent, PICK_EFFECT); }
                catch (android.content.ActivityNotFoundException error) { importEffect = null; show("Nenhum gerenciador de arquivos disponível."); }
            });
            actions.addView(modeButton, new android.widget.LinearLayout.LayoutParams(0, Math.round(40 * density), 1));
            android.widget.LinearLayout.LayoutParams chooseParams = new android.widget.LinearLayout.LayoutParams(0, Math.round(40 * density), 1);
            chooseParams.leftMargin = Math.round(8 * density);
            actions.addView(choose, chooseParams);
            dynamic.addView(actions);
            if (showMode[0]) {
                String[][] rows = "gate".equals(mode[0])
                    ? new String[][]{{"toggle", "gate"}, {"infinite", "continue-press"}} : new String[][]{{"toggle", "gate"}};
                for (int r = 0; r < rows.length; r++) {
                    boolean releaseRow = r == 1;
                    android.widget.LinearLayout line = new android.widget.LinearLayout(this);
                    line.setPadding(0, Math.round(6 * density), 0, 0);
                    for (int k = 0; k < 2; k++) {
                        String option = rows[r][k];
                        boolean selected = option.equals(releaseRow ? release[0] : mode[0]);
                        String label = option.equals("gate") ? "Gate" : option.equals("toggle") ? "Toggle"
                            : option.equals("infinite") ? "Infinite Release" : "Continue Press";
                        android.widget.TextView choice = deckButton(label, selected ? BronzePlayerView.GREEN : BronzePlayerView.GREY, releaseRow ? 10 : 12);
                        choice.setOnClickListener(v -> { if (releaseRow) release[0] = option; else mode[0] = option; build[0].run(); });
                        android.widget.LinearLayout.LayoutParams params = new android.widget.LinearLayout.LayoutParams(0, Math.round(36 * density), 1);
                        if (k == 1) params.leftMargin = Math.round(8 * density);
                        line.addView(choice, params);
                    }
                    dynamic.addView(line);
                }
            }
            android.widget.TextView file = new android.widget.TextView(this);
            file.setText(deck.fxKeys[bank][index] == null ? "Nenhum arquivo" : "Arquivo importado");
            file.setTextSize(11);
            file.setTextColor(0x99ebebf5);
            file.setGravity(android.view.Gravity.CENTER);
            file.setPadding(0, Math.round(8 * density), 0, 0);
            dynamic.addView(file);
            android.widget.TextView rename = new android.widget.TextView(this);
            rename.setText("Renomear banco");
            rename.setTextSize(12);
            rename.setTextColor(0xfff0ad66);
            rename.setGravity(android.view.Gravity.CENTER);
            rename.setPadding(0, Math.round(8 * density), 0, Math.round(4 * density));
            rename.setOnClickListener(v -> renameFXBank(bank));
            dynamic.addView(rename);
        };
        name.addTextChangedListener(new android.text.TextWatcher() {
            @Override public void beforeTextChanged(CharSequence text, int start, int count, int after) { }
            @Override public void onTextChanged(CharSequence text, int start, int before, int count) {
                preview.setText(text);
            }
            @Override public void afterTextChanged(android.text.Editable text) { }
        });
        build[0].run();
        android.widget.ScrollView scroll = new android.widget.ScrollView(this);
        scroll.addView(layout);
        AlertDialog dialog = new AlertDialog.Builder(this, DIALOG)
            .setTitle(deck.fxBankNames[bank] + " · Efeito " + (index + 1))
            .setView(scroll)
            .setNegativeButton("Voltar", null)
            .setPositiveButton("OK", (d, which) -> deck.editFX(bank, index, name.getText().toString(), color[0], mode[0], release[0]))
            .create();
        effectRefresh = build[0];
        dialog.setOnDismissListener(d -> effectRefresh = null);
        dialog.show();
    }

    private void renameFXBank(int bank) {
        EditText field = new EditText(this);
        field.setSingleLine(true);
        field.setFilters(new android.text.InputFilter[]{new android.text.InputFilter.LengthFilter(12)});
        field.setText(deck.fxBankNames[bank]);
        field.setSelectAllOnFocus(true);
        new AlertDialog.Builder(this, DIALOG).setTitle("Nome do banco").setView(field)
            .setNegativeButton("Cancelar", null)
            .setPositiveButton("OK", (d, w) -> deck.renameFXBank(bank, field.getText().toString()))
            .show();
    }

    private void learnMidi(String target, String title) {
        notYet("O MIDI Learn");
    }

    private void clearMidiMapping(String target) {
        notYet("O MIDI Learn");
    }

    @Override
    public void confirmPresetPaste(int index, Runnable paste) {
        new AlertDialog.Builder(this, DIALOG)
            .setTitle("Substituir o preset " + (index % 16 + 1) + "?")
            .setMessage("“" + deck.presetNames[index] + "” será trocado pelo preset copiado.")
            .setNegativeButton("Cancelar", null)
            .setPositiveButton("Colar", (dialog, which) -> paste.run())
            .show();
    }

    /** Name, fader mode and copy/paste of the 16 presets of a bank. */
    @Override
    public void editBank(int bank) {
        if (deck.applyingPreset) return;
        float density = getResources().getDisplayMetrics().density;
        int pad = Math.round(20 * density);
        android.widget.LinearLayout layout = new android.widget.LinearLayout(this);
        layout.setOrientation(android.widget.LinearLayout.VERTICAL);
        layout.setPadding(pad, Math.round(8 * density), pad, 0);
        EditText name = new EditText(this);
        name.setSingleLine(true);
        name.setHint("Nome");
        name.setFilters(new android.text.InputFilter[]{new android.text.InputFilter.LengthFilter(12)});
        name.setText(deck.bankName(bank));
        name.setSelectAllOnFocus(true);
        layout.addView(name);
        android.widget.TextView modeTitle = new android.widget.TextView(this);
        modeTitle.setText("Modo dos faders");
        modeTitle.setPadding(0, Math.round(12 * density), 0, Math.round(4 * density));
        layout.addView(modeTitle);
        String[] modes = {"default", "master", "bank2", "remap2"}, labels = {"Default", "Master", "Remap 1", "Remap 2"};
        android.widget.RadioGroup group = new android.widget.RadioGroup(this);
        group.setOrientation(android.widget.LinearLayout.HORIZONTAL);
        for (int i = 0; i < modes.length; i++) {
            android.widget.RadioButton option = new android.widget.RadioButton(this);
            option.setText(labels[i]);
            option.setId(View.generateViewId());
            option.setChecked(modes[i].equals(deck.bankFaderMode[bank]));
            String mode = modes[i];
            option.setOnClickListener(v -> deck.setBankFaderMode(mode, bank));
            group.addView(option);
        }
        android.widget.HorizontalScrollView modeScroll = new android.widget.HorizontalScrollView(this);
        modeScroll.addView(group);
        layout.addView(modeScroll);
        android.widget.LinearLayout actions = new android.widget.LinearLayout(this);
        actions.setPadding(0, Math.round(10 * density), 0, 0);
        android.widget.Button copy = new android.widget.Button(this);
        copy.setText("Copiar banco");
        android.widget.Button paste = new android.widget.Button(this);
        paste.setText("Colar banco");
        paste.setEnabled(copiedBank != null && copiedBank.source != bank);
        actions.addView(copy, new android.widget.LinearLayout.LayoutParams(0, android.widget.LinearLayout.LayoutParams.WRAP_CONTENT, 1));
        actions.addView(paste, new android.widget.LinearLayout.LayoutParams(0, android.widget.LinearLayout.LayoutParams.WRAP_CONTENT, 1));
        android.widget.Button learn = new android.widget.Button(this);
        learn.setText("Learn CC");
        actions.addView(learn, new android.widget.LinearLayout.LayoutParams(0, android.widget.LinearLayout.LayoutParams.WRAP_CONTENT, 1));
        layout.addView(actions);
        AlertDialog dialog = new AlertDialog.Builder(this, DIALOG)
            .setTitle("Banco " + deck.bankName(bank))
            .setView(layout)
            .setNegativeButton("Voltar", null)
            .setPositiveButton("Salvar", (d, which) -> deck.renameBank(bank, name.getText().toString()))
            .create();
        copy.setOnClickListener(v -> {
            BronzeDeck.BankCopy value = deck.copyBank(bank);
            if (value != null) { copiedBank = value; show("Banco " + deck.bankName(bank) + " copiado."); dialog.dismiss(); }
        });
        paste.setOnClickListener(v -> new AlertDialog.Builder(this, DIALOG)
            .setTitle("Substituir os presets do banco " + deck.bankName(bank) + "?")
            .setNegativeButton("Cancelar", null)
            .setPositiveButton("Colar banco", (d, which) -> { deck.pasteBank(copiedBank, bank); dialog.dismiss(); })
            .show());
        learn.setOnClickListener(v -> learnMidi("bank:" + bank, "Banco " + deck.bankName(bank)));
        dialog.show();
    }

    @Override
    public void confirmSynthReset(int index) {
        new AlertDialog.Builder(this, DIALOG)
            .setTitle("Restaurar o preset “" + deck.synthPresetName(index) + "”?")
            .setMessage("O som, o nome e a cor deste preset voltarão aos valores de fábrica.")
            .setNegativeButton("Cancelar", null)
            .setPositiveButton("Restaurar", (dialog, which) -> deck.resetSynthPreset(index))
            .show();
    }

    @Override
    public void openSettings() {
        deck.stopKeyboardNotes();
        settingsView.open();
        settingsView.setVisibility(View.VISIBLE);
        settingsView.requestApplyInsets();
    }

    @Override
    public void closeSettings() {
        settingsView.close();
        settingsView.setVisibility(View.GONE);
        player.rebuild();
    }

    /** Android asks for nearby devices (or location before Android 12) before a BLE scan. */
    @Override
    public void searchBluetoothMidi() {
        String[] permissions = android.os.Build.VERSION.SDK_INT >= 31
            ? new String[]{android.Manifest.permission.BLUETOOTH_SCAN, android.Manifest.permission.BLUETOOTH_CONNECT}
            : new String[]{android.Manifest.permission.ACCESS_FINE_LOCATION};
        for (String permission : permissions) {
            if (checkSelfPermission(permission) != android.content.pm.PackageManager.PERMISSION_GRANTED) {
                requestPermissions(permissions, BLUETOOTH_PERMISSION);
                return;
            }
        }
        midi.searchBluetooth(this, error -> { if (error != null) show(error); settingsView.midiDevicesChanged(); });
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(requestCode, permissions, results);
        if (requestCode != BLUETOOTH_PERMISSION) return;
        for (int result : results) {
            if (result != android.content.pm.PackageManager.PERMISSION_GRANTED) {
                show("Autorize a busca de dispositivos próximos para conectar MIDI Bluetooth.");
                return;
            }
        }
        if (results.length > 0) searchBluetoothMidi();
    }

    @Override
    public void openSound(int module) {
        if (module >= BronzeDeck.NORMAL_MODULES) {
            if (deck.engine != BronzeDeck.Engine.READY) { show("Aguarde o motor ficar pronto."); return; }
            deck.stopKeyboardNotes();
            if (module == BronzeDeck.ORGAN) editor.openOrgan(); else editor.openSynth();
            editor.setVisibility(View.VISIBLE);
            editor.requestApplyInsets();
            return;
        }
        if (deck.engine != BronzeDeck.Engine.READY) { show("Aguarde o motor ficar pronto para selecionar o timbre."); return; }
        if (deck.loadingModule >= 0) { show("Aguarde o timbre atual."); return; }
        deck.stopKeyboardNotes();
        libraryView.setVisibility(View.VISIBLE);
        libraryView.open(module);
        libraryView.requestApplyInsets();
    }

    // MARK: library (BronzeNativeSoundFontLibrary)

    @Override
    public void closeLibrary() {
        libraryView.close();
        libraryView.setVisibility(View.GONE);
        player.rebuild();
    }

    /** BronzeLibraryUnlockView: the e-mail and CPF of the purchase or registration. */
    @Override
    public void unlockLibrary() {
        if (library.unlocked) return;
        float density = getResources().getDisplayMetrics().density;
        int pad = Math.round(20 * density);
        android.widget.LinearLayout layout = new android.widget.LinearLayout(this);
        layout.setOrientation(android.widget.LinearLayout.VERTICAL);
        layout.setPadding(pad, Math.round(8 * density), pad, 0);
        android.widget.TextView hint = new android.widget.TextView(this);
        hint.setText("Use o e-mail e o CPF da sua compra ou cadastro.");
        layout.addView(hint);
        EditText email = new EditText(this);
        email.setHint("E-mail cadastrado");
        email.setSingleLine(true);
        email.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_EMAIL_ADDRESS);
        layout.addView(email);
        EditText cpf = new EditText(this);
        cpf.setHint("CPF · 11 dígitos");
        cpf.setSingleLine(true);
        cpf.setInputType(InputType.TYPE_CLASS_PHONE);
        layout.addView(cpf);
        android.widget.TextView message = new android.widget.TextView(this);
        message.setTextColor(0xffff9f0a);
        layout.addView(message);
        AlertDialog dialog = new AlertDialog.Builder(this, DIALOG)
            .setTitle("Desbloquear biblioteca")
            .setView(layout)
            .setNegativeButton("Cancelar", null)
            .setPositiveButton("Desbloquear", null)
            .create();
        dialog.setOnShowListener(shown -> {
            android.widget.Button submit = dialog.getButton(AlertDialog.BUTTON_POSITIVE);
            submit.setOnClickListener(v -> {
                if (email.getText().toString().trim().isEmpty() || cpf.getText().toString().trim().isEmpty()) {
                    message.setText("Preencha o e-mail e o CPF.");
                    return;
                }
                submit.setEnabled(false);
                submit.setText("Validando…");
                message.setText("");
                dialog.setCancelable(false);
                library.activate(email.getText().toString(), cpf.getText().toString(), error -> {
                    dialog.setCancelable(true);
                    submit.setEnabled(true);
                    submit.setText("Desbloquear");
                    if (error == null) { dialog.dismiss(); show("Biblioteca desbloqueada."); settingsView.deckChanged(); }
                    else message.setText(error);
                });
            });
        });
        dialog.show();
    }

    @Override
    public void addSoundFont(int module) {
        importModule = module;
        android.content.Intent intent = new android.content.Intent(android.content.Intent.ACTION_OPEN_DOCUMENT)
            .addCategory(android.content.Intent.CATEGORY_OPENABLE)
            .setType("*/*");
        try { startActivityForResult(intent, PICK_SOUNDFONT); }
        catch (android.content.ActivityNotFoundException error) {
            libraryView.importCancelled();
            show("Nenhum gerenciador de arquivos disponível.");
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, android.content.Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == PICK_MUSIC) {
            String target = importPlaylist;
            importPlaylist = null;
            if (resultCode != RESULT_OK || data == null || target == null) return;
            java.util.List<android.net.Uri> uris = new java.util.ArrayList<>();
            if (data.getClipData() != null) {
                for (int i = 0; i < data.getClipData().getItemCount(); i++) uris.add(data.getClipData().getItemAt(i).getUri());
            } else if (data.getData() != null) uris.add(data.getData());
            java.util.List<String> names = new java.util.ArrayList<>();
            for (android.net.Uri uri : uris) names.add(displayName(uri));
            if (!uris.isEmpty()) deck.importTracks(uris, names, target);
            return;
        }
        if (requestCode == PICK_EFFECT) {
            android.net.Uri uri = resultCode == RESULT_OK && data != null ? data.getData() : null;
            int[] target = importEffect;
            importEffect = null;
            if (uri != null && target != null) deck.importFX(uri, displayName(uri), target[0], target[1]);
            return;
        }
        if (requestCode != PICK_SOUNDFONT) return;
        android.net.Uri uri = resultCode == RESULT_OK && data != null ? data.getData() : null;
        if (uri == null || importModule < 0) { libraryView.importCancelled(); return; }
        library.importFont(uri, (font, error) -> libraryView.imported(font, error));
    }

    @Override
    public void editTempo() {
        EditText field = new EditText(this);
        field.setInputType(InputType.TYPE_CLASS_NUMBER | InputType.TYPE_NUMBER_FLAG_DECIMAL);
        field.setText(String.format(Locale.US, "%.1f", deck.tempo));
        field.setSelectAllOnFocus(true);
        new AlertDialog.Builder(this, DIALOG)
            .setTitle("BPM")
            .setView(field)
            .setNegativeButton("Cancelar", null)
            .setPositiveButton("Salvar", (dialog, which) -> {
                try { deck.setTempo(Double.parseDouble(field.getText().toString().replace(',', '.'))); }
                catch (NumberFormatException ignored) { show("Digite um BPM entre 60 e 300."); }
            })
            .show();
    }

    /** A BronzeDeckButtonStyle face for the dialogs: the palette's gradient and outline. */
    private android.widget.TextView deckButton(String label, int[] palette, float size) {
        float density = getResources().getDisplayMetrics().density;
        android.widget.TextView view = new android.widget.TextView(this);
        view.setText(label);
        view.setTextSize(size);
        view.setTextColor(0xffffffff);
        view.setGravity(android.view.Gravity.CENTER);
        view.setSingleLine(true);
        view.setTypeface(android.graphics.Typeface.createFromAsset(getAssets(), "fonts/JetBrainsMono-ExtraBold.ttf"));
        android.graphics.drawable.GradientDrawable face = new android.graphics.drawable.GradientDrawable(
            android.graphics.drawable.GradientDrawable.Orientation.TL_BR, new int[]{palette[0], palette[1]});
        face.setCornerRadius(7 * density);
        face.setStroke(Math.max(1, Math.round(density)), palette[2]);
        view.setBackground(face);
        return view;
    }

    /** BronzeMetronomeDialog: A-B accent, time signature, 2x, the five clicks and the ON/OFF mapping. */
    @Override
    public void editMetronome() {
        float density = getResources().getDisplayMetrics().density;
        int pad = Math.round(16 * density);
        android.widget.LinearLayout layout = new android.widget.LinearLayout(this);
        layout.setOrientation(android.widget.LinearLayout.VERTICAL);
        layout.setPadding(pad, Math.round(8 * density), pad, 0);
        Runnable[] build = new Runnable[1];
        build[0] = () -> {
            layout.removeAllViews();
            android.widget.LinearLayout top = new android.widget.LinearLayout(this);
            top.setGravity(android.view.Gravity.CENTER_VERTICAL);
            android.widget.TextView accent = deckButton("A-B", deck.accent ? BronzePlayerView.BRONZE : BronzePlayerView.GREY, 15);
            accent.setOnClickListener(v -> { deck.setMetronomeOptions(!deck.accent, deck.doubleTime); build[0].run(); });
            android.widget.TextView top1 = deckButton(String.valueOf(deck.numerator), BronzePlayerView.GREY, 18);
            top1.setOnClickListener(v -> chooseNumerator());
            android.widget.TextView slash = new android.widget.TextView(this);
            slash.setText("/");
            slash.setTextSize(24);
            slash.setTextColor(0xfff0ad66);
            slash.setGravity(android.view.Gravity.CENTER);
            android.widget.TextView bottom = deckButton(String.valueOf(deck.denominator), BronzePlayerView.GREY, 18);
            bottom.setOnClickListener(v -> chooseDenominator());
            android.widget.TextView twice = deckButton("2x", deck.doubleTime ? BronzePlayerView.BRONZE : BronzePlayerView.GREY, 15);
            twice.setOnClickListener(v -> { deck.setMetronomeOptions(deck.accent, !deck.doubleTime); build[0].run(); });
            int height = Math.round(48 * density);
            top.addView(accent, new android.widget.LinearLayout.LayoutParams(0, height, 1.2f));
            android.widget.LinearLayout.LayoutParams signature = new android.widget.LinearLayout.LayoutParams(0, height, 1);
            signature.leftMargin = Math.round(12 * density);
            top.addView(top1, signature);
            top.addView(slash, new android.widget.LinearLayout.LayoutParams(Math.round(28 * density), height));
            top.addView(bottom, new android.widget.LinearLayout.LayoutParams(0, height, 1));
            android.widget.LinearLayout.LayoutParams twiceParams = new android.widget.LinearLayout.LayoutParams(0, height, 1.2f);
            twiceParams.leftMargin = Math.round(12 * density);
            top.addView(twice, twiceParams);
            layout.addView(top);
            android.widget.LinearLayout clicks = new android.widget.LinearLayout(this);
            clicks.setPadding(0, Math.round(12 * density), 0, 0);
            for (int sound = 1; sound <= 5; sound++) {
                int choice = sound;
                android.widget.TextView click = deckButton("Click " + sound, deck.clickSound == sound ? BronzePlayerView.BRONZE : BronzePlayerView.GREY, 12);
                click.setOnClickListener(v -> { deck.selectClick(choice); build[0].run(); });
                android.widget.LinearLayout.LayoutParams params = new android.widget.LinearLayout.LayoutParams(0, Math.round(40 * density), 1);
                if (sound > 1) params.leftMargin = Math.round(4 * density);
                clicks.addView(click, params);
            }
            layout.addView(clicks);
            android.widget.LinearLayout learnRow = new android.widget.LinearLayout(this);
            learnRow.setPadding(0, Math.round(12 * density), 0, 0);
            android.widget.TextView learn = deckButton("Learn CC · ON / OFF", BronzePlayerView.GREY, 12);
            learn.setOnClickListener(v -> learnMidi("click", "Metrônomo ON/OFF"));
            android.widget.TextView clean = deckButton("Clean", BronzePlayerView.GREY, 12);
            clean.setOnClickListener(v -> clearMidiMapping("click"));
            learnRow.addView(learn, new android.widget.LinearLayout.LayoutParams(0, Math.round(44 * density), 1));
            android.widget.LinearLayout.LayoutParams cleanParams = new android.widget.LinearLayout.LayoutParams(Math.round(76 * density), Math.round(44 * density));
            cleanParams.leftMargin = Math.round(8 * density);
            learnRow.addView(clean, cleanParams);
            layout.addView(learnRow);
        };
        build[0].run();
        AlertDialog dialog = new AlertDialog.Builder(this, DIALOG)
            .setTitle("Metrônomo")
            .setView(layout)
            .setPositiveButton("Voltar", null)
            .create();
        metronomeRefresh = build[0];
        dialog.setOnDismissListener(d -> metronomeRefresh = null);
        dialog.show();
    }

    private Runnable metronomeRefresh;

    @Override
    public void chooseNumerator() {
        String[] values = new String[16];
        for (int i = 0; i < 16; i++) values[i] = String.valueOf(i + 1);
        new AlertDialog.Builder(this, DIALOG).setTitle("Compasso")
            .setSingleChoiceItems(values, deck.numerator - 1, (dialog, which) -> {
                deck.setTimeSignature(which + 1, deck.denominator);
                dialog.dismiss();
            }).show();
    }

    @Override
    public void chooseDenominator() {
        int[] options = {2, 4, 8, 16};
        String[] values = {"2", "4", "8", "16"};
        int selected = 1;
        for (int i = 0; i < options.length; i++) if (options[i] == deck.denominator) selected = i;
        new AlertDialog.Builder(this, DIALOG).setTitle("Compasso")
            .setSingleChoiceItems(values, selected, (dialog, which) -> {
                deck.setTimeSignature(deck.numerator, options[which]);
                dialog.dismiss();
            }).show();
    }

    @Override
    public void chooseRangeNote(int module, boolean low) {
        int[] notes = {0, 24, 36, 48, 60, 72, 84, 96, 127};
        String[] names = new String[notes.length];
        for (int i = 0; i < notes.length; i++) names[i] = "Nota " + notes[i] + " · " + BronzeDeck.noteName(notes[i]);
        new AlertDialog.Builder(this, DIALOG).setTitle(low ? "Nota inicial" : "Nota final")
            .setItems(names, (dialog, which) -> {
                int note = notes[which];
                if (low) deck.lowNote[module] = Math.min(note, deck.highNote[module]);
                else deck.highNote[module] = Math.max(note, deck.lowNote[module]);
                deck.shiftModuleOctave(module, 0);
            }).show();
    }

    // MARK: lifecycle

    private void hideSystemBars() {
        WindowInsetsController controller = getWindow().getInsetsController();
        if (controller != null) {
            controller.hide(WindowInsets.Type.systemBars());
            controller.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        }
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) hideSystemBars();
        else player.releaseKeyboard();
    }

    @Override
    protected void onPause() {
        player.releaseKeyboard();
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        settingsView.close();
        midi.close();
        library.close();
        files.close();
        deck.stop();
        super.onDestroy();
    }
}
