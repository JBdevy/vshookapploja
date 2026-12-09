package com.hookdeveloper.hookkeys;

import android.app.ActivityManager;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.ColorMatrix;
import android.graphics.ColorMatrixColorFilter;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.SweepGradient;
import android.graphics.Typeface;
import android.util.SparseArray;
import android.view.MotionEvent;
import android.view.View;

import org.json.JSONObject;

import java.util.ArrayList;
import java.util.List;

/**
 * The native player: transport, mixer header, module columns and the preset or
 * keyboard panel. Measures follow BronzeNativePlayerView on iOS (iPad sizes on
 * tablets, the compact iPhone sizes when the screen is under 500 dp tall).
 */
final class BronzePlayerView extends View {
    interface Host {
        void openSound(int module);
        void openModule(int module);
        void openSettings();
        void editTempo();
        void chooseNumerator();
        void chooseDenominator();
        void chooseRangeNote(int module, boolean low);
        void editPreset(int index);
        void editMetronome();
        void editBank(int bank);
        void confirmPresetPaste(int index, Runnable paste);
        void editFX(int index);
        void openPlaylist();
        void editTrackPosition();
        void togglePlaylistSidebar();
        void notYet(String feature);
    }

    // BronzeDeckPalette: gradient start, gradient end, outline.
    static final int[] BRONZE = {0xffe8ad70, 0xff6f3518, 0xffc8874a};
    static final int[] BLUE = {0xff174f8e, 0xff061b38, 0xff347bc0};
    static final int[] GREEN = {0xff18874e, 0xff064526, 0xff459a6b};
    static final int[] RED = {0xfff05a4f, 0xff851916, 0xffff887d};
    static final int[] MUSIC = {0xff380d1b, 0xff380d1b, 0xff380d1b};
    static final int[] YELLOW = {0xffffe15a, 0xffc97908, 0xfffff19a};
    static final int[] PURPLE = {0xffbd63ff, 0xff6922a6, 0xffdda5ff};
    static final int[] CYAN = {0xff19c9d8, 0xff075660, 0xff8bf0ff};
    static final int[] PINK = {0xffff5f9e, 0xff8d1450, 0xffffa8cb};
    static final int[] GREY = {0xff343e50, 0xff151c29, 0xff68768e};
    static final int[] PRESET_GREY = {0xff616161, 0xff424242, 0xff494949};
    static final int[] DARK = {0xff2c2334, 0xff110b17, 0xff514558};
    private static final int[][] BANK_PALETTES = {BLUE, PURPLE, GREEN, BRONZE, PINK, CYAN};
    private static final int[] BANK_TEXT = {0xff27b9ff, 0xffbd63ff, 0xff35d273, 0xffe8ad70, 0xffff5f9e, 0xff19c9d8};
    static final int[] PRESET_COLORS = {0xffff453a, 0xffff850a, 0xffffd60a, 0xffb9ed21, 0xff30e66b, 0xff18e0c1,
        0xff24d4ff, 0xff4b8dff, 0xff7478ff, 0xffa866ff, 0xffd14dff, 0xffff45ce, 0xffff4f8f, 0xffff6347, 0xffffb51b, 0xff55e268};
    private static final int[] PRESET_ORDER = {2, 7, 4, 12, 0, 9, 5, 14, 3, 11, 6, 15, 1, 10, 8, 13};
    private static final String[] BUS_NAMES = {"Playlist", "Pads", "Efects", "Click", "Módulos"};
    private static final int[] BUS_COLORS = {0xffff3b5c, 0xff35d36f, 0xffa855f7, 0xff24b8ff, 0xffff8a1f};
    private static final int SURFACE = 0xff0f0f0f, PANEL = 0xff171717, BRONZE_LINE = 0xffcc6b2e, BRONZE_LIGHT = 0xfff0ad66;
    private static final int FIRST_NOTE = 21, LAST_NOTE = 108;
    private static final long HOLD_MS = 500;

    private final BronzeDeck deck;
    private final Host host;
    private final float d;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint layer = new Paint(), unavailableLayer = new Paint();
    private final Typeface font;
    private final Bitmap brand;
    private final List<Control> controls = new ArrayList<>();
    private final SparseArray<Control> pointers = new SparseArray<>();
    private final SparseArray<Integer> pointerNotes = new SparseArray<>();
    private final int[] keyTouches = new int[128];
    private final RectF[] keyRects = new RectF[LAST_NOTE - FIRST_NOTE + 1];
    private final RectF scratch = new RectF();
    private boolean compact, showKeyboard = true;
    private RectF keyboard = new RectF();
    private int memoryPercent = -1;
    private long memoryReadAt;

    BronzePlayerView(Context context, BronzeDeck deck, Host host) {
        super(context);
        this.deck = deck;
        this.host = host;
        deck.chordChanged = this::invalidate;
        d = getResources().getDisplayMetrics().density;
        font = Typeface.createFromAsset(context.getAssets(), "fonts/JetBrainsMono-ExtraBold.ttf");
        text.setTypeface(font);
        brand = BitmapFactory.decodeResource(getResources(), R.drawable.bronze_brand);
        ColorMatrix grey = new ColorMatrix();
        grey.setSaturation(0);
        layer.setColorFilter(new ColorMatrixColorFilter(grey));
        unavailableLayer.setColorFilter(new ColorMatrixColorFilter(grey));
        unavailableLayer.setAlpha(148);
        for (int i = 0; i < keyRects.length; i++) keyRects[i] = new RectF();
        showKeyboard = context.getSharedPreferences("bronze", Context.MODE_PRIVATE).getBoolean("showKeyboard", true);
        setContentDescription("Bronze Keys");
    }

    // MARK: controls

    private enum Kind { BUTTON, FADER, DIAL, KEYBOARD, PITCH, MOD, LABEL, KNOB, EFFECT, SLIDER }

    private static final class Control {
        Kind kind = Kind.BUTTON;
        final RectF r = new RectF();
        String label = "";
        int[] palette = GREY;
        boolean selected, enabled = true, pressed, held, vertical;
        float size = 12, opacity = 1;
        Integer textColor, subtleTint;
        String subtitle;
        float subtitleSize;
        int module = -1, group = -1, index;
        Runnable tap, hold;
        Runnable holdTask;
        float dragStart, valueStart;
        int pointer = -1;
    }

    private Control add(Kind kind, float l, float t, float r, float b) {
        Control control = new Control();
        control.kind = kind;
        control.r.set(l, t, r, b);
        controls.add(control);
        return control;
    }

    private Control button(String label, int[] palette, float size, float l, float t, float r, float b, Runnable tap) {
        Control control = add(Kind.BUTTON, l, t, r, b);
        control.label = label; control.palette = palette; control.size = size; control.tap = tap;
        return control;
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) { rebuild(); }

    /** The playlist sidebar takes 30%: the panel drops what iOS drops (compressForPlaylist). */
    private boolean split;

    void setSplit(boolean split) {
        if (this.split == split) return;
        this.split = split;
        rebuild();
    }

    void rebuild() {
        if (getWidth() == 0) return;
        SparseArray<Control> touching = pointers.clone();
        pointers.clear();
        controls.clear();
        // The padding is the camera margin (BronzePhoneLandscapeLayout); the panel lays out inside it.
        float L = getPaddingLeft(), W = getWidth() - getPaddingRight(), H = getHeight() - getPaddingBottom();
        compact = getHeight() / d < 500;
        float gap = 2 * d;
        float transportHeight = (compact ? 32 : 47) * d;
        float top = getPaddingTop();
        buildTransport(L, top, W, top + transportHeight);
        top += transportHeight + gap;
        float headerHeight = (compact ? 44 : 62) * d;
        buildHeader(L + 1 * d, top, W - 1 * d, top + headerHeight);
        top += headerHeight + gap;
        float presetHeight = compact ? 106 * d : Math.min(172 * d, H * 0.21f);
        float bottom = H - 1 * d;
        // Pads e Efeitos take the place of the modules and the preset panel.
        if (showPads) buildPads(L + 1 * d, top, W - 1 * d, bottom);
        else {
            buildModules(L + 1 * d, top, W - 1 * d, bottom - presetHeight - gap);
            buildPresetPanel(L + 1 * d, bottom - presetHeight, W - 1 * d, bottom);
        }
        // State changes rebuild the controls while fingers are down: each touch keeps
        // following the control in the same place, so drags and held keys continue.
        for (int i = 0; i < touching.size(); i++) {
            Control old = touching.valueAt(i);
            Control replacement = null;
            for (Control control : controls) {
                if (control.kind == old.kind && control.r.equals(old.r) && control.index == old.index && control.module == old.module) {
                    replacement = control;
                    break;
                }
            }
            if (replacement == null) {
                if (old.holdTask != null) removeCallbacks(old.holdTask);
                if (old.kind == Kind.KEYBOARD) releaseKey(touching.keyAt(i));
                if (old.kind == Kind.EFFECT && !effectEditMode) deck.triggerEffect(old.index, false);
                continue;
            }
            replacement.pressed = old.pressed; replacement.held = old.held; replacement.holdTask = old.holdTask;
            replacement.dragStart = old.dragStart; replacement.valueStart = old.valueStart;
            pointers.put(touching.keyAt(i), replacement);
        }
        invalidate();
    }

    private void buildTransport(float l, float t, float r, float b) {
        Control panel = add(Kind.LABEL, l, t, r, b);
        panel.label = "transport";
        boolean tight = compact || split;
        float buttonWidth = (compact ? 35 : 48) * d;
        float brandWidth = (tight ? 138 : 154) * d;
        Control brandControl = add(Kind.LABEL, l, t, l + brandWidth, b);
        brandControl.label = "brand";
        brandControl.tap = host::togglePlaylistSidebar;
        // Long press: the logo itself turns into the chord display of MIDI 1.
        brandControl.hold = deck::toggleChords;
        float right = r - 3 * d;
        float usageWidth = (compact ? 28 : 34) * d;
        Control usage = add(Kind.LABEL, right - usageWidth, t, right, b);
        usage.label = "usage";
        right -= usageWidth + 2 * d + 5 * d;
        float inset = 5 * d;
        float font = compact ? 7 : 9;
        if (!split) {
        Control panic = button("PANIC", RED, font, right - buttonWidth, t + inset, right, b - inset, deck::panic);
        panic.opacity = 0.55f;
        right -= buttonWidth + 3 * d;
        String[] names = {"TRS +", "TRS −", "OCT +", "OCT −"};
        int[][] steps = {{0, 1}, {0, -1}, {1, 0}, {-1, 0}};
        for (int i = 0; i < 4; i++) {
            int[] step = steps[i];
            Control pitch = button(names[i], GREY, font, right - buttonWidth, t + inset, right, b - inset,
                () -> deck.shiftGlobal(step[0], step[1]));
            boolean active = step[0] != 0 ? (step[0] > 0 ? deck.globalOctave > 0 : deck.globalOctave < 0)
                : (step[1] > 0 ? deck.globalTranspose > 0 : deck.globalTranspose < 0);
            if (active) pitch.palette = GREEN;
            right -= buttonWidth + 3 * d;
        }
        right -= 5 * d - 3 * d;
        }
        Control media = add(Kind.LABEL, l + brandWidth + 2 * d, t + 4 * d, right - 2 * d, b - 4 * d);
        media.label = "media";
        // The red area opens the playlist; holding it moves the song's needle.
        media.tap = host::openPlaylist;
        media.hold = host::editTrackPosition;
        float play = (compact ? 34 : 44) * d;
        Control playButton = button(deck.trackPlaying ? "Stop" : "Play", deck.trackPlaying ? RED : GREEN, compact ? 9 : 11,
            media.r.left + 4 * d, media.r.top + 3 * d, media.r.left + 4 * d + play, media.r.bottom - 3 * d, deck::toggleTrackPlayback);
        playButton.enabled = deck.trackKey != null && !deck.loadingTrack;
    }

    private void buildHeader(float l, float t, float r, float b) {
        Control panel = add(Kind.LABEL, l, t, r, b);
        panel.label = "panel";
        float W = r - l;
        float control = (b - t) - (compact ? 6 : 10) * d;
        float ct = t + ((b - t) - control) / 2, cb = ct + control;
        float spacing = (compact || split ? 5 : 8) * d;
        float x = l + 8 * d;
        float padsWidth = (split ? (compact ? 36 : 52) : (compact ? 90 : 132)) * d;
        Control pads = button(split ? "FX" : showPads ? "Módulos" : "Pads - Efects", BRONZE,
            split ? (compact ? 15 : 20) : (compact ? 10 : 13), x, ct, x + padsWidth, cb, this::togglePads);
        pads.selected = showPads;
        x += padsWidth + spacing;
        if (!split) {
            float stereo = (compact ? 35 : 48) * d;
            Control mono = button(deck.mono ? "MONO" : "STEREO", GREY, compact ? 7 : 9, x, ct, x + stereo, cb, deck::toggleMono);
            mono.selected = deck.mono;
            x += stereo + spacing;
        }
        // Right side, laid out from the end.
        float right = r - 8 * d;
        float gear = (compact ? 30 : 40) * d, plus = (compact ? 25 : 34) * d, bpm = (compact ? 57 : 78) * d;
        Control settings = button("gear", YELLOW, 17, right - gear, ct, right, cb, host::openSettings);
        settings.opacity = 0.55f;
        right -= gear + 4 * d;
        button("+", GREY, 18, right - plus, ct, right, cb, () -> deck.setTempo(deck.tempo + 0.5));
        right -= plus + 4 * d;
        Control tempo = button("bpm", YELLOW, 12, right - bpm, ct, right, cb, deck::tapTempo);
        tempo.hold = host::editTempo;
        right -= bpm + 4 * d;
        button("−", GREY, 18, right - plus, ct, right, cb, () -> deck.setTempo(deck.tempo - 0.5));
        right -= plus + spacing;
        float metronome = (compact ? 36 : 52) * d;
        Control click = button("metronome", deck.metronome ? GREEN : CYAN, 24, right - metronome, ct, right, cb, deck::toggleMetronome);
        click.selected = deck.metronome;
        click.hold = host::editMetronome;
        right -= metronome + spacing;
        float signature = compact ? 88 * d : Math.min(144 * d, Math.max(110 * d, W * 0.125f));
        Control sig = add(Kind.LABEL, right - signature, ct, right, cb);
        sig.label = "signature";
        float half = signature / 2;
        Control top = add(Kind.LABEL, sig.r.left, ct, sig.r.left + half, cb);
        top.label = "numerator"; top.tap = host::chooseNumerator;
        Control bottom = add(Kind.LABEL, sig.r.left + half, ct, sig.r.right, cb);
        bottom.label = "denominator"; bottom.tap = host::chooseDenominator;
        right -= signature + spacing;
        // Five buses share the remaining width.
        float busSpacing = (compact ? 3 : 5) * d;
        float busWidth = (right - x - busSpacing * 4) / 5;
        for (int bus = 0; bus < 5; bus++) {
            float bl = x + bus * (busWidth + busSpacing);
            Control dial = add(Kind.DIAL, bl, t, bl + busWidth, b);
            dial.index = bus;
        }
    }

    private void buildModules(float l, float t, float r, float b) {
        int count = BronzeDeck.MODULE_IDS.length;
        float width = (r - l - (count - 1) * 5 * d) / count;
        for (int c = 0; c < count; c++) {
            int index = BronzeDeck.MODULE_IDS[c];
            float cl = l + c * (width + 5 * d), cr = cl + width;
            Control column = add(Kind.LABEL, cl, t, cr, b);
            column.label = "column"; column.module = index; column.group = index;
            if (c < count - 1) {
                Control line = add(Kind.LABEL, cr + 2 * d, t, cr + 3 * d, b);
                line.label = "separator";
            }
            float pad = (compact ? 5 : 10) * d;
            float spacing = (compact ? 3 : 6) * d;
            float il = cl + pad, ir = cr - pad;
            float y = t + pad;
            Control number = add(Kind.LABEL, il, y, ir, y + (compact ? 13 : 18) * d);
            number.label = "number"; number.module = index; number.group = index;
            y = number.r.bottom + spacing;
            float header = (compact ? 25 : 37) * d;
            button("Settings", BRONZE, compact ? 9 : 12, il, y, ir, y + header, () -> host.openModule(index)).group = index;
            y += header + spacing;
            Control sound = button(deck.soundLabel(index), GREEN, deck.soundLabel(index).equals("+") ? 24 : (compact ? 10 : 12),
                il, y, ir, y + (compact ? 26 : 37) * d, () -> host.openSound(index));
            sound.label = deck.soundLabel(index); sound.textColor = 0xff000000; sound.group = index;
            sound.hold = () -> deck.toggleSolo(index);
            sound.module = index; sound.index = -2; sound.vertical = true;
            if (deck.loadingModule == index) sound.label = "…";
            y = sound.r.bottom + spacing;
            float half = (ir - il - 4 * d) / 2;
            // With the sidebar open the fader and ON fill the column (no pairs).
            float leftR = split ? ir : il + half, rightL = leftR + 4 * d;
            float onHeight = (compact ? 23 : 31) * d;
            Control fader = add(Kind.FADER, il, y, leftR, b - pad - onHeight - spacing);
            fader.module = index; fader.group = index;
            boolean on = deck.receivesNotes(index);
            Control onButton = button(on ? "ON" : "OFF", on ? GREEN : MUSIC, compact ? 8 : 11, il, b - pad - onHeight, leftR, b - pad,
                () -> deck.toggleEnabled(index));
            onButton.group = index;
            if (split) continue;
            // Range, octave and HLD/MOD pairs.
            float pairSpacing = compact ? 4 * d : 19 * d;
            float inner = 4 * d;
            float buttonHeight = (b - pad - y - 2 * pairSpacing - 3 * inner) / 6;
            float by = y;
            float font = compact ? 7 : 9;
            for (int pair = 0; pair < 3; pair++) {
                for (int k = 0; k < 2; k++) {
                    boolean low = k == 0;
                    Control action;
                    if (pair == 0) {
                        boolean learning = deck.rangeLearnModule != null && deck.rangeLearnModule == index && deck.rangeLearnLow == low;
                        int note = low ? deck.lowNote[index] : deck.highNote[index];
                        action = button(learning ? "…" : BronzeDeck.noteName(note), learning ? GREEN : DARK, font, rightL, by, ir, by + buttonHeight,
                            () -> deck.learnRange(index, low));
                        action.hold = () -> host.chooseRangeNote(index, low);
                    } else if (pair == 1) {
                        int step = low ? 1 : -1;
                        boolean active = low ? deck.octave[index] > 0 : deck.octave[index] < 0;
                        action = button(low ? "OCT +" : "OCT −", active ? GREEN : DARK, font, rightL, by, ir, by + buttonHeight,
                            () -> deck.shiftModuleOctave(index, step));
                    } else {
                        boolean active = low ? deck.sustain[index] : deck.modulation[index];
                        action = button(low ? "HLD" : "MOD", active ? GREEN : RED, font, rightL, by, ir, by + buttonHeight,
                            () -> { if (low) deck.toggleSustain(index); else deck.toggleModulation(index); });
                    }
                    action.group = index;
                    by += buttonHeight + (k == 0 ? inner : 0);
                }
                by += pairSpacing;
            }
        }
    }

    private void buildPresetPanel(float l, float t, float r, float b) {
        Control panel = add(Kind.LABEL, l, t, r, b);
        panel.label = "surface";
        float pad = (compact ? 5 : 8) * d;
        float rowHeight = (compact ? 26 : 35) * d;
        float spacing = 5 * d;
        int items = BronzeDeck.BANK_COUNT + 2;
        float width = (r - l - 2 * pad - (items - 1) * spacing) / items;
        float x = l + pad, y = t + pad;
        Control copy = button(copiedPreset == null ? "Copy" : "Paste", copiedPreset == null ? RED : YELLOW, compact ? 9 : 12,
            x, y, x + width, y + rowHeight, this::copyOrPaste);
        copy.enabled = !showKeyboard && !deck.applyingPreset;
        if (copiedPreset != null) { copy.textColor = 0xff000000; copy.hold = this::cancelPresetCopy; }
        for (int bank = 0; bank < BronzeDeck.BANK_COUNT; bank++) {
            x += width + spacing;
            int selected = bank;
            Control control = button(deck.bankNames[bank], deck.bank == bank ? BANK_PALETTES[bank] : PRESET_GREY, compact ? 11 : 15,
                x, y, x + width, y + rowHeight, () -> deck.selectBank(selected));
            control.selected = deck.bank == bank;
            if (deck.bank != bank) { control.textColor = BANK_TEXT[bank]; control.subtleTint = BANK_TEXT[bank]; }
            control.hold = () -> host.editBank(selected);
        }
        x += width + spacing;
        Control toggle = button(showKeyboard ? "Presets" : "Keyboard", GREY, compact ? 9 : 12, x, y, x + width, y + rowHeight, () -> {
            showKeyboard = !showKeyboard;
            getContext().getSharedPreferences("bronze", Context.MODE_PRIVATE).edit().putBoolean("showKeyboard", showKeyboard).apply();
            releaseKeyboard();
            rebuild();
        });
        toggle.selected = showKeyboard;
        float top = y + rowHeight + (compact ? 4 : 7) * d, bottom = b - pad;
        if (showKeyboard) {
            float wheel = 44 * d;
            Control pitch = add(Kind.PITCH, l + pad, top, l + pad + wheel, bottom);
            pitch.label = "Pitch";
            Control mod = add(Kind.MOD, pitch.r.right + spacing, top, pitch.r.right + spacing + wheel, bottom);
            mod.label = "Mod";
            Control keys = add(Kind.KEYBOARD, mod.r.right + spacing, top, r - pad, bottom);
            keyboard = keys.r;
            layoutKeys();
        } else {
            float cellWidth = (r - l - 2 * pad - 7 * spacing) / 8;
            float cellHeight = (bottom - top - spacing) / 2;
            for (int row = 0; row < 2; row++) for (int column = 0; column < 8; column++) {
                int index = deck.bank * 16 + row * 8 + column;
                float cl = l + pad + column * (cellWidth + spacing), ct = top + row * (cellHeight + spacing);
                Control cell = add(Kind.BUTTON, cl, ct, cl + cellWidth, ct + cellHeight);
                cell.label = "preset"; cell.index = index;
                cell.tap = () -> selectSlot(index);
                cell.hold = () -> { selectedSlot = index; host.editPreset(index); };
            }
        }
    }

    // MARK: Pads e Efeitos (BronzeNativeRootView performancePads)

    private boolean showPads, effectEditMode;
    private static final String[] PAD_NAMES = {"C", "C♯", "D", "E♭", "E", "F", "F♯", "G", "A♭", "A", "B♭", "B"};
    private static final String[] PAD_RELATIVES = {"Am", "B♭m", "Bm", "Cm", "C♯m", "Dm", "E♭m", "Em", "Fm", "F♯m", "Gm", "A♭m"};

    private void togglePads() {
        showPads = !showPads;
        deck.padsVisible = showPads;
        deck.endEffectTouches();
        effectEditMode = false;
        if (showPads) releaseKeyboard();
        rebuild();
    }

    private void buildPads(float l, float t, float r, float b) {
        boolean small = (b - t) / d < 360;
        float spacing = 10 * d;
        // The pads keep a compact band; every remaining point goes to the effects.
        float topHeight = Math.max((small ? 124 : 160) * d, (b - t) * 0.30f);
        Control surface = add(Kind.LABEL, l, t, r, t + topHeight);
        surface.label = "surface";
        float inset = (small ? 5 : 8) * d;
        float il = l + inset, it = t + inset, ir = r - inset, ib = t + topHeight - inset;
        float column = (small ? 110 : 140) * d;
        float bankHeight = (small ? 32 : 38) * d;
        for (int bank = 0; bank < 2; bank++) {
            int chosen = bank;
            float y = it + bank * (bankHeight + 3 * d);
            Control control = button("Pads " + (bank + 1), bank == 0 ? BRONZE : PURPLE, small ? 8 : 10, il, y, il + column, y + bankHeight,
                () -> deck.selectPadBank(chosen));
            control.selected = deck.padBank == bank;
        }
        float filterTop = it + 2 * bankHeight + 3 * d + 5 * d;
        float half = (column - 4 * d) / 2;
        for (int k = 0; k < 2; k++) {
            Control knob = add(Kind.KNOB, il + k * (half + 4 * d), filterTop, il + k * (half + 4 * d) + half, ib);
            knob.index = k;
            knob.label = k == 0 ? "Low" : "High";
        }
        float gridLeft = il + column + spacing;
        float cellWidth = (ir - gridLeft - 5 * 7 * d) / 6, cellHeight = (ib - it - 7 * d) / 2;
        for (int row = 0; row < 2; row++) for (int c = 0; c < 6; c++) {
            int index = row * 6 + c;
            float cl = gridLeft + c * (cellWidth + 7 * d), ct = it + row * (cellHeight + 7 * d);
            boolean active = deck.isPadActive(index);
            Control pad = button(PAD_NAMES[index], active ? GREEN : deck.padBank == 0 ? BRONZE : PURPLE, small ? 20 : 30,
                cl, ct, cl + cellWidth, ct + cellHeight, () -> deck.togglePad(index));
            pad.subtitle = PAD_RELATIVES[index];
            pad.subtitleSize = small ? 10 : 14;
            pad.selected = active;
            pad.index = index;
            pad.hold = () -> host.notYet("O MIDI Learn");
        }
        float bottomTop = t + topHeight + 2 * d;
        Control lower = add(Kind.LABEL, l, bottomTop, r, b);
        lower.label = "surface";
        float pad = (small ? 5 : 8) * d;
        il = l + pad; ir = r - pad; it = bottomTop + pad; ib = b - pad;
        float rowHeight = (small ? 26 : 38) * d;
        float pencil = 34 * d;
        float bankWidth = (ir - il - pencil - FX_GAP * d * BronzeDeck.FX_SHOWN) / BronzeDeck.FX_SHOWN;
        boolean busy = deck.loadingFXBank || deck.importingMedia;
        for (int bank = 0; bank < BronzeDeck.FX_SHOWN; bank++) {
            int chosen = bank;
            float bl = il + bank * (bankWidth + FX_GAP * d);
            boolean selected = deck.fxBank == bank;
            Control control = button(deck.fxBankNames[bank], selected ? GREEN : PURPLE, small ? 9 : 12, bl, it, bl + bankWidth, it + rowHeight,
                () -> deck.selectFXBank(chosen));
            control.selected = selected;
            control.enabled = !busy;
            control.hold = () -> {
                deck.endEffectTouches();
                deck.selectFXBank(chosen);
                effectEditMode = !effectEditMode;
                rebuild();
            };
            if (effectEditMode && selected) control.label = control.label + "\u0000edit";
        }
        Control edit = button("pencil", effectEditMode ? YELLOW : GREY, 12, ir - pencil, it, ir, it + rowHeight, () -> {
            deck.endEffectTouches();
            effectEditMode = !effectEditMode;
            rebuild();
        });
        edit.enabled = !busy;
        float gridTop = it + rowHeight + 6 * d;
        float sliderHeight = (small ? 20 : 28) * d;
        float fxWidth = (ir - il - 5 * 7 * d) / 6, fxHeight = (ib - gridTop - 5 * d) / 2;
        for (int row = 0; row < 2; row++) for (int c = 0; c < 6; c++) {
            int index = row * 6 + c;
            float cl = il + c * (fxWidth + 7 * d), ct = gridTop + row * (fxHeight + 5 * d);
            Control effect = add(Kind.EFFECT, cl, ct, cl + fxWidth, ct + fxHeight - sliderHeight - 2 * d);
            effect.index = index;
            effect.label = deck.fxNames[deck.fxBank][index];
            effect.size = small ? 11 : 16;
            effect.enabled = !deck.loadingFXBank && (effectEditMode || deck.isFXReady(index));
            Control slider = add(Kind.SLIDER, cl, ct + fxHeight - sliderHeight, cl + fxWidth, ct + fxHeight);
            slider.index = index;
            slider.enabled = !busy;
            slider.size = small ? 8 : 10;
        }
    }

    private static final float FX_GAP = 6;

    private void drawEffect(Canvas canvas, Control c) {
        int bank = deck.fxBank;
        int color = PRESET_COLORS[deck.fxColor[bank][c.index]];
        float radius = 7 * d;
        int save = -1;
        if (!c.enabled) save = canvas.saveLayer(c.r.left - 3 * d, c.r.top - 6 * d, c.r.right + 3 * d, c.r.bottom + 3 * d, unavailableLayer);
        paint.setStyle(Paint.Style.FILL);
        paint.setShader(new LinearGradient(c.r.left, c.r.top, c.r.right, c.r.bottom, color, withAlpha(color, 0.35f), Shader.TileMode.CLAMP));
        canvas.drawRoundRect(c.r, radius, radius, paint);
        paint.setShader(null);
        if (c.pressed) { paint.setColor(0x26ffffff); canvas.drawRoundRect(c.r, radius, radius, paint); }
        drawWrapped(canvas, c.label, c.r, c.size);
        if (deck.effectLevels[c.index] > 0) drawHighlight(canvas, c.r, radius);
        if (effectEditMode) drawEditBadge(canvas, c.r);
        if (save >= 0) canvas.restoreToCount(save);
    }

    /** Two centred lines at most, like the iOS lineLimit(2). */
    private void drawWrapped(Canvas canvas, String value, RectF r, float size) {
        text.setTextSize(size * d);
        float available = r.width() - 6 * d;
        if (text.measureText(value) <= available || !value.contains(" ")) { drawText(canvas, value, r, 0xffffffff, size, false); return; }
        int split = value.lastIndexOf(' ');
        for (int i = value.length() / 2, j = i; i >= 0 || j < value.length(); i--, j++) {
            if (i >= 0 && value.charAt(i) == ' ') { split = i; break; }
            if (j < value.length() && value.charAt(j) == ' ') { split = j; break; }
        }
        float line = text.descent() - text.ascent();
        scratch.set(r.left + 3 * d, r.centerY() - line, r.right - 3 * d, r.centerY());
        drawText(canvas, value.substring(0, split), new RectF(scratch), 0xffffffff, size, false);
        scratch.set(r.left + 3 * d, r.centerY(), r.right - 3 * d, r.centerY() + line);
        drawText(canvas, value.substring(split + 1), new RectF(scratch), 0xffffffff, size, false);
    }

    /** BronzePresetHighlight: a turning rainbow outline while the effect sounds. */
    private void drawHighlight(Canvas canvas, RectF r, float radius) {
        double phase = (android.os.SystemClock.uptimeMillis() % 3000) / 3000.0;
        SweepGradient sweep = new SweepGradient(r.centerX(), r.centerY(),
            new int[]{0xffff0000, 0xffffff00, 0xff00ff00, 0xff00ffff, 0xff0000ff, 0xffaa00ff, 0xffff0000}, null);
        android.graphics.Matrix matrix = new android.graphics.Matrix();
        matrix.setRotate((float) (phase * 360), r.centerX(), r.centerY());
        sweep.setLocalMatrix(matrix);
        paint.setShader(sweep);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(3 * d);
        paint.setAlpha(Math.round(255 * (float) (0.72 + 0.28 * Math.cos(phase * Math.PI * 2))));
        scratch.set(r.left + 1.5f * d, r.top + 1.5f * d, r.right - 1.5f * d, r.bottom - 1.5f * d);
        canvas.drawRoundRect(scratch, radius, radius, paint);
        paint.setShader(null);
        paint.setAlpha(255);
        paint.setStyle(Paint.Style.FILL);
    }

    private void drawEditBadge(Canvas canvas, RectF r) {
        text.setTextSize(8 * d);
        float width = text.measureText("EDIT") + 10 * d, height = text.descent() - text.ascent() + 2 * d;
        scratch.set(r.centerX() - width / 2, r.top - 4 * d, r.centerX() + width / 2, r.top - 4 * d + height);
        paint.setShader(null); paint.setStyle(Paint.Style.FILL); paint.setColor(0xffffff00);
        canvas.drawRoundRect(scratch, 3 * d, 3 * d, paint);
        drawText(canvas, "EDIT", new RectF(scratch), 0xff2a1800, 8, false);
    }

    private void drawSlider(Canvas canvas, Control c) {
        double gain = deck.fxGain[deck.fxBank][c.index];
        float valueWidth = 22 * d;
        int save = -1;
        if (!c.enabled) save = canvas.saveLayerAlpha(c.r.left, c.r.top, c.r.right, c.r.bottom, 110);
        float left = c.r.left + 4 * d, right = c.r.right - valueWidth - 3 * d - 4 * d;
        float y = c.r.centerY();
        float fraction = (float) ((gain + 36) / 36);
        float x = left + fraction * (right - left);
        paint.setShader(null); paint.setStyle(Paint.Style.FILL);
        paint.setColor(0xff3a3a3c);
        canvas.drawRoundRect(left, y - 2 * d, right, y + 2 * d, 2 * d, 2 * d, paint);
        paint.setColor(BRONZE_LIGHT);
        canvas.drawRoundRect(left, y - 2 * d, x, y + 2 * d, 2 * d, 2 * d, paint);
        float knob = Math.min(c.r.height() * 0.38f, 11 * d);
        paint.setColor(0xffffffff);
        canvas.drawCircle(x, y, knob, paint);
        scratch.set(c.r.right - valueWidth, c.r.top, c.r.right, c.r.bottom);
        drawText(canvas, String.format(java.util.Locale.US, "%.0f", gain), new RectF(scratch), BRONZE_LIGHT, c.size, false);
        if (save >= 0) canvas.restoreToCount(save);
    }

    private void dragSlider(Control c, float x) {
        float left = c.r.left + 4 * d, right = c.r.right - 22 * d - 3 * d - 4 * d;
        float fraction = Math.max(0, Math.min(1, (x - left) / Math.max(1, right - left)));
        deck.setEffectGain(deck.fxBank, c.index, Math.round(-36 + fraction * 36));
        invalidate();
    }

    private void drawKnob(Canvas canvas, Control c) {
        boolean low = c.index == 0;
        double value = low ? deck.padLow : deck.padHigh;
        boolean small = compact;
        float side = (small ? 24 : 32) * d;
        text.setTextSize((small ? 8 : 10) * d);
        float title = text.descent() - text.ascent();
        text.setTextSize(10 * d);
        float valueHeight = text.descent() - text.ascent();
        float total = title + 2 * d + side + 2 * d + valueHeight;
        float top = c.r.top + Math.max(0, (c.r.height() - total) / 2);
        scratch.set(c.r.left, top, c.r.right, top + title);
        drawText(canvas, c.label, new RectF(scratch), 0xffffffff, small ? 8 : 10, false);
        drawDial(canvas, c.r.centerX() - side / 2, top + title + 2 * d, side, (float) value, BRONZE_LIGHT, 1);
        scratch.set(c.r.left, top + title + 4 * d + side, c.r.right, top + title + 4 * d + side + valueHeight);
        drawText(canvas, BronzeDeck.filterText(value), new RectF(scratch), 0xffffffff, 10, false);
    }

    // MARK: copy and paste (BronzeNativePlayerView presetPanel)

    private JSONObject copiedPreset;
    private Integer copiedFrom, selectedSlot;
    private boolean choosingPasteTarget;

    private void copyOrPaste() {
        if (copiedPreset == null) {
            Integer index = deck.activePreset;
            if (index == null || index / BronzeDeck.SLOTS_PER_BANK != deck.bank) return;
            JSONObject snapshot = deck.copyPreset(index);
            if (snapshot == null) return;
            copiedPreset = snapshot; copiedFrom = index; selectedSlot = null;
        } else if (selectedSlot != null && selectedSlot / BronzeDeck.SLOTS_PER_BANK == deck.bank && !selectedSlot.equals(copiedFrom)) {
            requestPresetPaste(selectedSlot);
        } else {
            choosingPasteTarget = true;
        }
        rebuild();
    }

    private void selectSlot(int index) {
        selectedSlot = index;
        if (copiedPreset == null) deck.recallPreset(index);
        else if (choosingPasteTarget && (copiedFrom == null || index != copiedFrom)) requestPresetPaste(index);
        rebuild();
    }

    private void requestPresetPaste(int index) {
        choosingPasteTarget = false;
        JSONObject preset = copiedPreset;
        Runnable paste = () -> deck.pastePreset(preset, index, this::cancelPresetCopy);
        if (!deck.presetHasSound(index)) paste.run(); else host.confirmPresetPaste(index, paste);
    }

    void cancelPresetCopy() {
        choosingPasteTarget = false;
        copiedPreset = null; copiedFrom = null; selectedSlot = null;
        rebuild();
    }

    private void layoutKeys() {
        int whites = 0;
        for (int note = FIRST_NOTE; note <= LAST_NOTE; note++) if (!isBlack(note)) whites++;
        float whiteWidth = keyboard.width() / whites;
        float blackWidth = whiteWidth * 0.62f, blackHeight = keyboard.height() * 0.62f;
        int white = 0;
        for (int note = FIRST_NOTE; note <= LAST_NOTE; note++) {
            RectF key = keyRects[note - FIRST_NOTE];
            float x = keyboard.left + white * whiteWidth;
            if (isBlack(note)) key.set(x - blackWidth / 2, keyboard.top, x + blackWidth / 2, keyboard.top + blackHeight);
            else { key.set(x, keyboard.top, x + whiteWidth, keyboard.bottom); white++; }
        }
    }

    private static boolean isBlack(int note) {
        int pitch = note % 12;
        return pitch == 1 || pitch == 3 || pitch == 6 || pitch == 8 || pitch == 10;
    }

    // MARK: drawing

    @Override
    protected void onDraw(Canvas canvas) {
        canvas.drawColor(SURFACE);
        for (Control control : controls) if (control.group < 0 || !columnMuted(control.group)) draw(canvas, control);
        // Solo elsewhere drains a column's color (iOS saturation 0).
        for (int module : BronzeDeck.MODULE_IDS) {
            if (!columnMuted(module)) continue;
            RectF column = columnRect(module);
            // Lite mode also fades the Organ (iOS opacity 0.58).
            canvas.saveLayer(column.left, column.top, column.right, column.bottom, deck.moduleIsAvailable(module) ? layer : unavailableLayer);
            for (Control control : controls) if (control.group == module) draw(canvas, control);
            canvas.restore();
        }
        String message = deck.engine == BronzeDeck.Engine.STARTING ? "Iniciando o áudio…"
            : deck.engine == BronzeDeck.Engine.FAILED ? "Não foi possível iniciar o áudio nativo."
            : deck.applyingPreset ? "Carregando configuração…"
            : choosingPasteTarget ? "Toque no preset de destino" : null;
        if (message != null) {
            text.setTextSize(12 * d);
            float width = text.measureText(message) + 24 * d;
            scratch.set((getWidth() - width) / 2, getHeight() - 52 * d, (getWidth() + width) / 2, getHeight() - 22 * d);
            paint.setShader(null); paint.setStyle(Paint.Style.FILL); paint.setColor(0xe6000000);
            canvas.drawRoundRect(scratch, 15 * d, 15 * d, paint);
            drawText(canvas, message, scratch, 0xffffffff, 12, false);
        }
    }

    private boolean columnMuted(int module) {
        return !deck.moduleIsAvailable(module) || (deck.solo != null && deck.solo != module);
    }

    private RectF columnRect(int module) {
        for (Control control : controls) if ("column".equals(control.label) && control.module == module) return control.r;
        return scratch;
    }

    private void draw(Canvas canvas, Control c) {
        switch (c.kind) {
            case BUTTON:
                if ("preset".equals(c.label)) drawPreset(canvas, c);
                else drawButton(canvas, c);
                break;
            case FADER: drawFader(canvas, c); break;
            case DIAL: drawBus(canvas, c); break;
            case KEYBOARD: drawKeyboard(canvas); break;
            case PITCH: case MOD: drawWheel(canvas, c); break;
            case LABEL: drawLabel(canvas, c); break;
            case KNOB: drawKnob(canvas, c); break;
            case EFFECT: drawEffect(canvas, c); break;
            case SLIDER: drawSlider(canvas, c); break;
        }
    }

    private void drawLabel(Canvas canvas, Control c) {
        paint.setShader(null);
        paint.setStyle(Paint.Style.FILL);
        switch (c.label) {
            case "transport":
            case "panel":
                paint.setColor(PANEL);
                canvas.drawRoundRect(c.r, 8 * d, 8 * d, paint);
                break;
            case "surface":
                paint.setColor(SURFACE);
                canvas.drawRoundRect(c.r, 5 * d, 5 * d, paint);
                break;
            case "column":
                paint.setColor(PANEL);
                float radius = (compact ? 10 : 14) * d;
                canvas.drawRoundRect(c.r, radius, radius, paint);
                break;
            case "separator": {
                paint.setColor(BRONZE_LINE);
                float height = c.r.height() * 0.64f, top = c.r.centerY() - height / 2;
                canvas.drawRect(c.r.left, top, c.r.right, top + height, paint);
                break;
            }
            case "number":
                drawText(canvas, String.valueOf(moduleNumber(c.module)), c.r, 0xffd7dce5, compact ? 10 : 14, false);
                break;
            case "brand": {
                if (deck.showChords) {
                    // The logo's own area becomes the chord display of MIDI 1.
                    scratch.set(c.r.left + 5 * d, c.r.top, c.r.right - 5 * d, c.r.bottom);
                    drawText(canvas, deck.chordDisplay.isEmpty() ? "–" : deck.chordDisplay, scratch, BRONZE_LIGHT, compact ? 16 : 22, false);
                    break;
                }
                float logo = (compact ? 23 : 32) * d;
                text.setTextSize((compact ? 12 : 16) * d);
                float words = text.measureText("Bronze Keys");
                float start = c.r.centerX() - (logo + 4 * d + words) / 2;
                if (brand != null) {
                    float height = logo * brand.getHeight() / brand.getWidth();
                    scratch.set(start, c.r.centerY() - height / 2, start + logo, c.r.centerY() + height / 2);
                    canvas.drawBitmap(brand, null, scratch, paint);
                }
                float baseline = c.r.centerY() - (text.descent() + text.ascent()) / 2;
                text.setColor(BRONZE_LIGHT);
                canvas.drawText("Bronze", start + logo + 4 * d, baseline, text);
                text.setColor(0xffffffff);
                canvas.drawText(" Keys", start + logo + 4 * d + text.measureText("Bronze"), baseline, text);
                break;
            }
            case "media": {
                paint.setColor(0xff380d1b);
                canvas.drawRoundRect(c.r, 7 * d, 7 * d, paint);
                paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(1 * d); paint.setColor(0xb3ff3b5c);
                canvas.drawRoundRect(c.r, 7 * d, 7 * d, paint);
                float play = (compact ? 34 : 44) * d;
                scratch.set(c.r.left + play + 12 * d, c.r.top, c.r.right - 60 * d, c.r.bottom);
                float music = compact ? 9 : 11;
                if (deck.loadingTrack) drawText(canvas, "Carregando…", scratch, 0xffffffff, music, false);
                else if (deck.trackName != null) drawText(canvas, deck.trackName, scratch, 0xffffffff, music, false);
                else drawText(canvas, "Nenhuma música selecionada", scratch, 0xffffffff, music, false);
                scratch.set(c.r.right - 60 * d, c.r.top, c.r.right - 8 * d, c.r.bottom);
                int seconds = (int) Math.max(0, deck.trackDuration - deck.trackPosition);
                drawText(canvas, String.format(java.util.Locale.US, "%02d:%02d", seconds / 60, seconds % 60), scratch, 0xffffffff, music, false);
                if (deck.trackDuration > 0) {
                    float progress = (float) Math.min(1, deck.trackPosition / Math.max(1, deck.trackDuration));
                    paint.setStyle(Paint.Style.FILL); paint.setColor(0xffff2d55);
                    canvas.save();
                    canvas.clipRect(c.r.left, c.r.bottom - 2 * d, c.r.left + c.r.width() * progress, c.r.bottom);
                    canvas.drawRoundRect(c.r, 7 * d, 7 * d, paint);
                    canvas.restore();
                }
                if (c.pressed) { paint.setStyle(Paint.Style.FILL); paint.setColor(0x14ffffff); canvas.drawRoundRect(c.r, 7 * d, 7 * d, paint); }
                break;
            }
            case "usage": {
                long now = android.os.SystemClock.uptimeMillis();
                if (now - memoryReadAt > 2000) { memoryReadAt = now; memoryPercent = readMemory(); }
                scratch.set(c.r.left, c.r.top + c.r.height() * 0.18f, c.r.right, c.r.centerY());
                drawText(canvas, "RAM", scratch, 0xffffffff, compact ? 6 : 7, false);
                scratch.set(c.r.left, c.r.centerY(), c.r.right, c.r.bottom - c.r.height() * 0.18f);
                drawText(canvas, memoryPercent < 0 ? "--" : memoryPercent + "%", scratch, 0xffffffff, compact ? 6 : 8, false);
                break;
            }
            case "signature": {
                paint.setColor(SURFACE);
                canvas.drawRoundRect(c.r, 7 * d, 7 * d, paint);
                scratch.set(c.r.left, c.r.top + 2 * d, c.r.right, c.r.top + c.r.height() * 0.38f);
                drawText(canvas, "Compasso", scratch, 0xffffd27a, compact ? 7 : 9, false);
                scratch.set(c.r.left, c.r.top + c.r.height() * 0.38f, c.r.right, c.r.bottom - 2 * d);
                drawText(canvas, "/", scratch, 0xffffffff, compact ? 11 : 14, false);
                break;
            }
            case "numerator":
            case "denominator": {
                scratch.set(c.r.left, c.r.top + c.r.height() * 0.38f, c.r.right, c.r.bottom - 2 * d);
                String value = ("numerator".equals(c.label) ? deck.numerator : deck.denominator) + " ⌄";
                drawText(canvas, value, scratch, c.pressed ? BRONZE_LIGHT : 0xffffffff, compact ? 11 : 14, false);
                break;
            }
            default:
                break;
        }
    }

    private int moduleNumber(int module) {
        for (int i = 0; i < BronzeDeck.MODULE_IDS.length; i++) if (BronzeDeck.MODULE_IDS[i] == module) return i + 1;
        return module + 1;
    }

    private void drawButton(Canvas canvas, Control c) {
        float radius = 7 * d;
        int[] palette = c.palette;
        int saveCount = -1;
        if (!c.enabled) saveCount = canvas.saveLayer(c.r.left - 2 * d, c.r.top - 2 * d, c.r.right + 2 * d, c.r.bottom + 2 * d, layer);
        paint.setStyle(Paint.Style.FILL);
        paint.setShader(null);
        paint.setColor(0xff202020);
        canvas.drawRoundRect(c.r, radius, radius, paint);
        int start = c.subtleTint != null ? withAlpha(c.subtleTint, 0.20f) : palette[0];
        int end = c.subtleTint != null ? withAlpha(c.subtleTint, 0.08f) : palette[1];
        if (c.vertical) {
            paint.setShader(new LinearGradient(0, c.r.top, 0, c.r.bottom, palette[0], palette[1], Shader.TileMode.CLAMP));
        } else {
            paint.setShader(new LinearGradient(c.r.left, c.r.top, c.r.right, c.r.bottom, start, end, Shader.TileMode.CLAMP));
        }
        paint.setAlpha(Math.round(255 * c.opacity));
        canvas.drawRoundRect(c.r, radius, radius, paint);
        paint.setShader(null);
        paint.setAlpha(255);
        if (c.pressed) { paint.setColor(0x26ffffff); canvas.drawRoundRect(c.r, radius, radius, paint); }
        paint.setStyle(Paint.Style.STROKE);
        if (c.selected) { paint.setStrokeWidth(2 * d); paint.setColor(0xffffffff); canvas.drawRoundRect(c.r, radius, radius, paint); }
        else if (palette != BRONZE) { paint.setStrokeWidth(1 * d); paint.setColor(withAlpha(palette[2], c.opacity)); canvas.drawRoundRect(c.r, radius, radius, paint); }
        paint.setStrokeWidth(1 * d);
        paint.setColor(0x0fffffff);
        scratch.set(c.r.left + 1.5f * d, c.r.top + 1.5f * d, c.r.right - 1.5f * d, c.r.bottom - 1.5f * d);
        canvas.drawRoundRect(scratch, radius - d, radius - d, paint);
        paint.setStyle(Paint.Style.FILL);
        int color = c.textColor != null ? c.textColor : (palette == BRONZE || palette == YELLOW ? 0xff000000 : 0xffffffff);
        switch (c.label) {
            case "gear": drawGear(canvas, c.r, color); break;
            case "pencil": drawPencil(canvas, c.r, color); break;
            case "metronome": drawMetronome(canvas, c.r, color); break;
            case "bpm": {
                String value = deck.tempo % 1 == 0 ? String.valueOf((int) deck.tempo) : String.format(java.util.Locale.US, "%.1f", deck.tempo);
                scratch.set(c.r.left, c.r.top, c.r.right, c.r.bottom - c.r.height() * 0.22f);
                drawText(canvas, value, scratch, 0xff000000, compact ? 19 : 26, false);
                scratch.set(c.r.left, c.r.bottom - c.r.height() * 0.34f, c.r.right, c.r.bottom - 2 * d);
                drawText(canvas, "BPM", scratch, 0xff000000, 9, false);
                break;
            }
            default: {
                String label = c.label;
                boolean badge = label.endsWith("\u0000edit");
                if (badge) label = label.substring(0, label.length() - 5);
                if (c.subtitle != null) {
                    text.setTextSize(c.size * d);
                    float main = text.descent() - text.ascent();
                    text.setTextSize(c.subtitleSize * d);
                    float sub = text.descent() - text.ascent();
                    float top = c.r.centerY() - (main + 5 * d + sub) / 2;
                    RectF line = new RectF(c.r.left + 3 * d, top, c.r.right - 3 * d, top + main);
                    drawText(canvas, label, line, color, c.size, false);
                    line.set(c.r.left + 3 * d, top + main + 5 * d, c.r.right - 3 * d, top + main + 5 * d + sub);
                    drawText(canvas, c.subtitle, line, color, c.subtitleSize, false);
                } else {
                    scratch.set(c.r.left + 3 * d, c.r.top, c.r.right - 3 * d, c.r.bottom);
                    drawText(canvas, label, scratch, color, c.size, false);
                }
                if (badge) drawEditBadge(canvas, c.r);
            }
        }
        if (saveCount >= 0) {
            canvas.restoreToCount(saveCount);
        }
    }

    private void drawPreset(Canvas canvas, Control c) {
        int index = c.index;
        boolean empty = deck.presetEmpty(index);
        int presetColor = PRESET_COLORS[deck.presetColor(index)];
        boolean active = deck.activePreset != null && deck.activePreset == index;
        Integer highlighted = copiedPreset == null ? deck.activePreset : selectedSlot;
        boolean outlined = highlighted != null && highlighted == index;
        float radius = 7 * d;
        paint.setStyle(Paint.Style.FILL);
        paint.setShader(null);
        paint.setColor(0xff202020);
        canvas.drawRoundRect(c.r, radius, radius, paint);
        int start = active ? presetColor : withAlpha(presetColor, 0.20f);
        int end = active ? withAlpha(presetColor, 0.68f) : withAlpha(presetColor, 0.08f);
        paint.setShader(new LinearGradient(c.r.left, c.r.top, c.r.right, c.r.bottom, start, end, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(c.r, radius, radius, paint);
        paint.setShader(null);
        if (c.pressed) { paint.setColor(0x26ffffff); canvas.drawRoundRect(c.r, radius, radius, paint); }
        if (outlined) {
            paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(2 * d); paint.setColor(copiedPreset == null ? 0xffffffff : 0xffffe15a);
            canvas.drawRoundRect(c.r, radius, radius, paint);
            paint.setStyle(Paint.Style.FILL);
        }
        String number = String.format(java.util.Locale.US, "%02d", index % 16 + 1);
        String name = empty ? "Preset" : deck.presetNames[index];
        float numberSize = (compact ? 9 : 12) * d, nameSize = (compact ? 10 : 13) * d;
        text.setTextSize(numberSize);
        float numberWidth = text.measureText(number);
        text.setTextSize(nameSize);
        float available = c.r.width() - 20 * d - numberWidth - 8 * d;
        float scale = Math.max(0.6f, Math.min(1, available / Math.max(1, text.measureText(name))));
        float nameWidth = Math.min(available, text.measureText(name) * scale);
        float startX = c.r.centerX() - (numberWidth + 8 * d + nameWidth) / 2;
        text.setTextSize(numberSize);
        text.setColor(active ? 0xff000000 : 0xffffffff);
        float baseline = c.r.centerY() - (text.descent() + text.ascent()) / 2;
        canvas.drawText(number, startX, baseline, text);
        text.setTextSize(nameSize * scale);
        text.setColor(active ? 0xff000000 : presetColor);
        baseline = c.r.centerY() - (text.descent() + text.ascent()) / 2;
        canvas.save();
        canvas.clipRect(startX + numberWidth + 8 * d, c.r.top, c.r.right - 10 * d, c.r.bottom);
        canvas.drawText(name, startX + numberWidth + 8 * d, baseline, text);
        canvas.restore();
    }

    private void drawBus(Canvas canvas, Control c) {
        int bus = c.index;
        int tint = BUS_COLORS[bus];
        float titleSize = compact ? 8 : 10, valueSize = compact ? 5 : 8;
        float side = (compact ? 24 : 34) * d;
        float meterWidth = (compact ? 5 : 7) * d, gap = (compact ? 2 : 4) * d;
        text.setTextSize(titleSize * d);
        float titleHeight = text.descent() - text.ascent();
        text.setTextSize(valueSize * d);
        float valueHeight = text.descent() - text.ascent();
        float total = titleHeight + d + side + d + valueHeight;
        float top = c.r.centerY() - total / 2;
        scratch.set(c.r.left, top, c.r.right, top + titleHeight);
        drawText(canvas, BUS_NAMES[bus], scratch, 0xffffffff, titleSize, false);
        float dialLeft = c.r.centerX() - (side + gap + meterWidth) / 2;
        float dialTop = top + titleHeight + d;
        drawDial(canvas, dialLeft, dialTop, side, (float) deck.busLevels[bus], tint, deck.busEnabled[bus] ? 1 : 0.35f);
        float meterHeight = Math.min(side, 38 * d);
        scratch.set(dialLeft + side + gap, dialTop + (side - meterHeight) / 2, dialLeft + side + gap + meterWidth, dialTop + (side + meterHeight) / 2);
        drawMeter(canvas, new RectF(scratch), deck.busPeaks[bus], deck.busPeaks[bus], false);
        double level = deck.busLevels[bus];
        String value = level <= 0 ? "−∞ dB" : String.format(java.util.Locale.US, "%.1f dB", BronzeDeck.busDb(level));
        scratch.set(c.r.left, dialTop + side + d, c.r.right, dialTop + side + d + valueHeight);
        drawText(canvas, value, scratch, tint, valueSize, false);
    }

    private void drawDial(Canvas canvas, float left, float top, float outer, float value, int tint, float opacity) {
        int save = canvas.saveLayerAlpha(left, top, left + outer, top + outer, Math.round(255 * opacity));
        float side = outer - 6 * d;
        float cx = left + outer / 2, cy = top + outer / 2;
        paint.setShader(null); paint.setStyle(Paint.Style.FILL); paint.setColor(0xff282a2f);
        canvas.drawCircle(cx, cy, side / 2, paint);
        float clamped = Math.max(0, Math.min(1, value));
        float stroke = side * 0.18f, inset = side * 0.1f + stroke / 2;
        scratch.set(cx - side / 2 + inset, cy - side / 2 + inset, cx + side / 2 - inset, cy + side / 2 - inset);
        paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(stroke); paint.setColor(withAlpha(tint, 0.9f));
        paint.setStrokeCap(Paint.Cap.BUTT);
        if (clamped > 0) canvas.drawArc(scratch, 135, clamped * 270, false, paint);
        paint.setStyle(Paint.Style.FILL);
        float knob = side / 2 - side * 0.2f;
        paint.setShader(new RadialGradient(cx - knob, cy - knob, side * 0.6f * 1.4f,
            new int[]{0xff34373c, 0xff020304, 0xff000000}, null, Shader.TileMode.CLAMP));
        canvas.drawCircle(cx, cy, knob, paint);
        paint.setShader(null);
        paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(1 * d); paint.setColor(0x29ffffff);
        canvas.drawCircle(cx, cy, knob, paint);
        paint.setStrokeWidth(2 * d); paint.setColor(0xff000000);
        canvas.drawCircle(cx, cy, knob + 1.5f * d, paint);
        paint.setStyle(Paint.Style.FILL);
        canvas.save();
        canvas.rotate(-135 + clamped * 270, cx, cy);
        float w = Math.max(d, side * 0.035f), h = side * 0.3f;
        scratch.set(cx - w / 2, cy - side * 0.18f - h / 2, cx + w / 2, cy - side * 0.18f + h / 2);
        paint.setColor(withAlpha(tint, 0.85f));
        canvas.drawRoundRect(scratch, w / 2, w / 2, paint);
        canvas.restore();
        canvas.restoreToCount(save);
    }

    private void drawMeter(Canvas canvas, RectF area, float left, float right, boolean rounded) {
        float lane = Math.max(0, (area.width() - d) / 2);
        for (int i = 0; i < 2; i++) {
            float l = area.left + i * (lane + d);
            RectF outline = new RectF(l, area.top, l + lane, area.bottom);
            float radius = rounded ? lane / 2 : 0;
            paint.setShader(null); paint.setStyle(Paint.Style.FILL); paint.setColor(0xff000000);
            canvas.drawRoundRect(outline, radius, radius, paint);
            float peak = i == 0 ? left : right;
            float height = (float) (area.height() * BronzeDeck.meterPosition(peak));
            if (height > 0) {
                int orange = 0xffff981a;
                paint.setShader(new LinearGradient(0, area.bottom, 0, area.top,
                    new int[]{0xff00e568, 0xff79f52a, 0xffffe633, 0xffffe633, orange, rounded && peak > 1 ? 0xffff3e32 : orange},
                    new float[]{0, 0.767f, 0.767f, 0.883f, 0.883f, 1}, Shader.TileMode.CLAMP));
                canvas.save();
                canvas.clipRect(l, area.bottom - height, l + lane, area.bottom);
                canvas.drawRoundRect(outline, radius, radius, paint);
                canvas.restore();
                paint.setShader(null);
            }
            paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(0.5f * d); paint.setColor(0xb3000000);
            canvas.drawRoundRect(outline, radius, radius, paint);
        }
        paint.setStyle(Paint.Style.FILL);
    }

    private void drawFader(Canvas canvas, Control c) {
        int index = c.module;
        double value = deck.faders[index];
        text.setTextSize(8 * d);
        float label = text.descent() - text.ascent();
        scratch.set(c.r.left, c.r.top, c.r.right, c.r.top + label);
        drawText(canvas, "VOLUME", scratch, 0x99ebebf5, 8, false);
        float capsule = label + 6 * d;
        RectF area = new RectF(c.r.left, c.r.top + label + 4 * d, c.r.right, c.r.bottom - capsule - 4 * d);
        float width = Math.max(d, Math.min(54 * d, area.width() - 2 * d));
        float lane = width * 0.58f, handleWidth = Math.min(20 * d, lane);
        float meterWidth = Math.min(13.75f * d, width * 0.375f);
        float meterGap = Math.min(width * 0.11f, Math.max(0, width - lane - meterWidth));
        float handleHeight = Math.min(40 * d, area.height() * 0.42f);
        float travel = Math.max(1, area.height() - handleHeight);
        float x = area.centerX() - width / 2;
        float laneCenter = x + lane / 2;
        float track = Math.min(12 * d, width * 0.22f);
        paint.setShader(null); paint.setStyle(Paint.Style.FILL); paint.setColor(0xff121314);
        canvas.drawRect(laneCenter - track / 2, area.top, laneCenter + track / 2, area.bottom, paint);
        paint.setColor(0x73ffa500);
        canvas.drawRect(laneCenter - d / 2, area.top, laneCenter + d / 2, area.bottom, paint);
        float handleTop = area.top + (float) ((1 - value / BronzeDeck.MAX_FADER) * travel);
        RectF handle = new RectF(laneCenter - handleWidth / 2, handleTop, laneCenter + handleWidth / 2, handleTop + handleHeight);
        paint.setShader(new LinearGradient(0, handle.top, 0, handle.bottom, new int[]{0xff3a3a3b, 0xff272728, 0xff222223}, null, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(handle, 5 * d, 5 * d, paint);
        paint.setShader(null);
        paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(0.8f * d); paint.setColor(0xff151516);
        canvas.drawRoundRect(handle, 5 * d, 5 * d, paint);
        paint.setStyle(Paint.Style.FILL); paint.setColor(0xffffba45);
        float mark = Math.min(9 * d, Math.max(0, handleWidth - 4 * d));
        canvas.drawRoundRect(handle.centerX() - mark / 2, handle.centerY() - d, handle.centerX() + mark / 2, handle.centerY() + d, d, d, paint);
        drawMeter(canvas, new RectF(x + lane + meterGap, area.top, x + lane + meterGap + meterWidth, area.bottom),
            deck.moduleLevels[index * 2], deck.moduleLevels[index * 2 + 1], true);
        double db = BronzeDeck.gainDb(value);
        String shown = value <= 0 ? "−∞ dB" : String.format(java.util.Locale.US, db >= 0.05 ? "+%.1f dB" : "%.1f dB", Math.abs(db) < 0.05 ? 0 : db);
        text.setTextSize(8 * d);
        float textWidth = text.measureText(shown) + 10 * d;
        RectF pill = new RectF(c.r.centerX() - textWidth / 2, c.r.bottom - capsule, c.r.centerX() + textWidth / 2, c.r.bottom);
        paint.setColor(0xff000000);
        canvas.drawRoundRect(pill, capsule / 2, capsule / 2, paint);
        paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(1 * d); paint.setColor(0x668e8e93);
        canvas.drawRoundRect(pill, capsule / 2, capsule / 2, paint);
        paint.setStyle(Paint.Style.FILL);
        drawText(canvas, shown, pill, 0xffd7dce5, 8, false);
    }

    private void drawWheel(Canvas canvas, Control c) {
        boolean spring = c.kind == Kind.PITCH;
        double value = spring ? deck.pitch : deck.modWheel;
        text.setTextSize(10 * d);
        float title = text.descent() - text.ascent();
        scratch.set(c.r.left, c.r.top, c.r.right, c.r.top + title);
        drawText(canvas, c.label, scratch, 0xffffffff, 10, false);
        RectF body = new RectF(c.r.left, c.r.top + title + 3 * d, c.r.right, c.r.bottom);
        paint.setShader(new LinearGradient(body.left, 0, body.right, 0, new int[]{0xff000000, 0xff383838, 0xff000000}, null, Shader.TileMode.CLAMP));
        paint.setStyle(Paint.Style.FILL);
        canvas.drawRoundRect(body, 5 * d, 5 * d, paint);
        paint.setShader(null);
        if (!spring && value > 0) {
            float top = (float) (body.bottom - body.height() * value);
            paint.setShader(new LinearGradient(0, body.bottom, 0, body.top, 0xffe95b08, 0xffffad45, Shader.TileMode.CLAMP));
            canvas.save(); canvas.clipRect(body.left, top, body.right, body.bottom);
            canvas.drawRoundRect(body, 5 * d, 5 * d, paint);
            canvas.restore(); paint.setShader(null);
        }
        paint.setColor(0x1fffffff);
        for (int i = 0; i < 12; i++) {
            float y = body.top + body.height() * (i + 0.5f) / 12;
            canvas.drawRect(body.left + 5 * d, y, body.right - 5 * d, y + d, paint);
        }
        float thumb = Math.min(34 * d, body.height() * 0.3f);
        float travel = Math.max(1, body.height() - thumb);
        float top = body.top + (float) ((1 - value) * travel);
        RectF knob = new RectF(body.left, top, body.right, top + thumb);
        paint.setShader(new LinearGradient(0, knob.top, 0, knob.bottom, new int[]{0xffb3b3b3, 0xff333333, 0xff808080}, null, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(knob, 4 * d, 4 * d, paint);
        paint.setShader(null);
        drawText(canvas, spring ? "H" : "K", knob, BRONZE_LIGHT, 13, false);
    }

    private void drawKeyboard(Canvas canvas) {
        for (int note = FIRST_NOTE; note <= LAST_NOTE; note++) {
            if (isBlack(note)) continue;
            RectF key = keyRects[note - FIRST_NOTE];
            boolean held = keyTouches[note] > 0;
            scratch.set(key.left + 0.6f * d, key.top + 0.5f * d, key.right - 0.6f * d, key.bottom - 0.5f * d);
            paint.setStyle(Paint.Style.FILL);
            paint.setShader(held
                ? new LinearGradient(key.left, 0, key.right, 0, 0xff69f797, 0xff14a64a, Shader.TileMode.CLAMP)
                : new LinearGradient(key.left, 0, key.right, 0, new int[]{0xff050505, 0xff292929, 0xff060606}, null, Shader.TileMode.CLAMP));
            canvas.drawRect(scratch, paint);
            paint.setShader(null);
            paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(1 * d); paint.setColor(0xff555555);
            canvas.drawRect(scratch, paint);
            if (note % 12 == 0 || note == FIRST_NOTE || note == LAST_NOTE) {
                text.setTextSize(9 * d);
                text.setColor(0xffaaaaaa);
                canvas.drawText(BronzeDeck.noteName(note), key.left + 3 * d, key.bottom - 6 * d, text);
            }
        }
        for (int note = FIRST_NOTE; note <= LAST_NOTE; note++) {
            if (!isBlack(note)) continue;
            RectF key = keyRects[note - FIRST_NOTE];
            boolean held = keyTouches[note] > 0;
            scratch.set(key.left + 0.5f * d, key.top, key.right - 0.5f * d, key.bottom);
            Path path = new Path();
            path.addRoundRect(scratch, new float[]{0, 0, 0, 0, 2 * d, 2 * d, 2 * d, 2 * d}, Path.Direction.CW);
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(held ? 0xff57d678 : 0xffe6e6e6);
            canvas.drawPath(path, paint);
            paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(0.8f * d); paint.setColor(0xff555555);
            canvas.drawPath(path, paint);
        }
        paint.setStyle(Paint.Style.FILL);
    }

    private void drawGear(Canvas canvas, RectF r, int color) {
        float cx = r.centerX(), cy = r.centerY(), radius = Math.min(r.width(), r.height()) * 0.22f;
        paint.setColor(color);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(1.6f * d);
        canvas.drawCircle(cx, cy, radius, paint);
        canvas.drawCircle(cx, cy, radius * 0.42f, paint);
        paint.setStrokeWidth(2.6f * d);
        for (int i = 0; i < 8; i++) {
            double angle = Math.PI * 2 * i / 8;
            float x1 = cx + (float) Math.cos(angle) * radius, y1 = cy + (float) Math.sin(angle) * radius;
            float x2 = cx + (float) Math.cos(angle) * radius * 1.35f, y2 = cy + (float) Math.sin(angle) * radius * 1.35f;
            canvas.drawLine(x1, y1, x2, y2, paint);
        }
        paint.setStyle(Paint.Style.FILL);
    }

    private void drawPencil(Canvas canvas, RectF r, int color) {
        float size = Math.min(r.width(), r.height()) * 0.5f;
        float cx = r.centerX(), cy = r.centerY();
        canvas.save();
        canvas.rotate(45, cx, cy);
        paint.setColor(color);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(1.6f * d);
        float w = size * 0.26f;
        canvas.drawRect(cx - w / 2, cy - size / 2, cx + w / 2, cy + size * 0.28f, paint);
        Path tip = new Path();
        tip.moveTo(cx - w / 2, cy + size * 0.28f);
        tip.lineTo(cx, cy + size / 2);
        tip.lineTo(cx + w / 2, cy + size * 0.28f);
        canvas.drawPath(tip, paint);
        canvas.restore();
        paint.setStyle(Paint.Style.FILL);
    }

    private void drawMetronome(Canvas canvas, RectF r, int color) {
        float size = Math.min(r.width(), r.height()) * 0.52f;
        float cx = r.centerX(), bottom = r.centerY() + size / 2, top = r.centerY() - size / 2;
        Path body = new Path();
        body.moveTo(cx - size * 0.18f, top);
        body.lineTo(cx + size * 0.18f, top);
        body.lineTo(cx + size * 0.42f, bottom);
        body.lineTo(cx - size * 0.42f, bottom);
        body.close();
        paint.setColor(color);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(1.8f * d);
        paint.setStrokeJoin(Paint.Join.ROUND);
        canvas.drawPath(body, paint);
        canvas.drawLine(cx - size * 0.32f, bottom - size * 0.24f, cx + size * 0.32f, bottom - size * 0.24f, paint);
        canvas.drawLine(cx, bottom - size * 0.24f, cx + size * 0.34f, top - size * 0.02f, paint);
        paint.setStyle(Paint.Style.FILL);
    }

    private void drawText(Canvas canvas, String value, RectF r, int color, float size, boolean leading) {
        text.setColor(color);
        text.setTextSize(size * d);
        float width = text.measureText(value);
        if (width > r.width() && width > 0) {
            text.setTextSize(size * d * Math.max(0.6f, r.width() / width));
            width = text.measureText(value);
        }
        float x = leading ? r.left : r.centerX() - width / 2;
        float baseline = r.centerY() - (text.descent() + text.ascent()) / 2;
        canvas.save();
        canvas.clipRect(r);
        canvas.drawText(value, x, baseline, text);
        canvas.restore();
    }

    private static int withAlpha(int color, float alpha) {
        return (Math.round(alpha * ((color >>> 24) & 0xff)) << 24) | (color & 0xffffff);
    }

    private int readMemory() {
        ActivityManager manager = (ActivityManager) getContext().getSystemService(Context.ACTIVITY_SERVICE);
        if (manager == null) return -1;
        ActivityManager.MemoryInfo info = new ActivityManager.MemoryInfo();
        manager.getMemoryInfo(info);
        return info.totalMem <= 0 ? -1 : (int) Math.round(100.0 * (info.totalMem - info.availMem) / info.totalMem);
    }

    // MARK: touch

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        int action = event.getActionMasked();
        int pointerIndex = event.getActionIndex();
        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN:
                begin(event.getPointerId(pointerIndex), event.getX(pointerIndex), event.getY(pointerIndex));
                break;
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; i < event.getPointerCount(); i++) move(event.getPointerId(i), event.getX(i), event.getY(i));
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP:
                end(event.getPointerId(pointerIndex), event.getX(pointerIndex), event.getY(pointerIndex), false);
                break;
            case MotionEvent.ACTION_CANCEL:
                for (int i = 0; i < event.getPointerCount(); i++) end(event.getPointerId(i), 0, 0, true);
                break;
            default:
                break;
        }
        return true;
    }

    private Control hit(float x, float y) {
        for (int i = controls.size() - 1; i >= 0; i--) {
            Control control = controls.get(i);
            boolean interactive = control.kind != Kind.LABEL || control.tap != null;
            if (!interactive || !control.enabled || (control.group >= 0 && !deck.moduleIsAvailable(control.group))) continue;
            RectF r = control.r;
            float slop = control.kind == Kind.FADER || control.kind == Kind.DIAL || control.kind == Kind.SLIDER ? 0 : 2 * d;
            if (x >= r.left - slop && x <= r.right + slop && y >= r.top - slop && y <= r.bottom + slop) {
                if (control.group >= 0 && deck.loadingModule >= 0 && control.kind == Kind.BUTTON && control.index == -2) return null;
                return control;
            }
        }
        return null;
    }

    private void begin(int pointer, float x, float y) {
        Control control = hit(x, y);
        if (control == null) return;
        pointers.put(pointer, control);
        switch (control.kind) {
            case KEYBOARD: pressKey(pointer, x, y); break;
            case FADER: dragFader(control, y); break;
            case DIAL: control.valueStart = (float) deck.busLevels[control.index]; control.dragStart = y; control.held = false; break;
            case PITCH: case MOD: dragWheel(control, y); break;
            case KNOB: control.valueStart = (float) (control.index == 0 ? deck.padLow : deck.padHigh); control.dragStart = y; control.held = false; break;
            case SLIDER: dragSlider(control, x); break;
            case EFFECT:
                control.pressed = true;
                if (effectEditMode) host.editFX(control.index);
                else deck.triggerEffect(control.index, true);
                invalidate();
                break;
            default:
                control.pressed = true;
                control.held = false;
                if (control.hold != null) {
                    control.holdTask = () -> fireHold(pointer);
                    postDelayed(control.holdTask, HOLD_MS);
                }
                invalidate();
        }
    }

    private void fireHold(int pointer) {
        Control control = pointers.get(pointer);
        if (control == null || control.hold == null) return;
        control.holdTask = null;
        control.held = true;
        control.pressed = false;
        performHapticFeedback(android.view.HapticFeedbackConstants.LONG_PRESS);
        control.hold.run();
        invalidate();
    }

    private void move(int pointer, float x, float y) {
        Control control = pointers.get(pointer);
        if (control == null) return;
        switch (control.kind) {
            case KEYBOARD: pressKey(pointer, x, y); break;
            case FADER: dragFader(control, y); break;
            case DIAL: {
                if (Math.abs(control.dragStart - y) > 6 * d) control.held = true;
                if (!control.held) break;
                float delta = (control.dragStart - y) / (140 * d);
                deck.setBusLevel(control.index, control.valueStart + delta);
                break;
            }
            case PITCH: case MOD: dragWheel(control, y); break;
            case KNOB: {
                if (Math.abs(control.dragStart - y) > 6 * d) control.held = true;
                if (!control.held) break;
                float delta = (control.dragStart - y) / (140 * d);
                deck.setPadFilter(control.index == 0, control.valueStart + delta);
                break;
            }
            case SLIDER: dragSlider(control, x); break;
            case EFFECT: break;
            default: {
                RectF r = control.r;
                boolean inside = x >= r.left - 12 * d && x <= r.right + 12 * d && y >= r.top - 12 * d && y <= r.bottom + 12 * d;
                if (!inside && control.holdTask != null) { removeCallbacks(control.holdTask); control.holdTask = null; }
                if (control.pressed != (inside && !control.held)) { control.pressed = inside && !control.held; invalidate(); }
            }
        }
    }

    private void end(int pointer, float x, float y, boolean cancelled) {
        Control control = pointers.get(pointer);
        pointers.remove(pointer);
        if (control == null) return;
        switch (control.kind) {
            case KEYBOARD: releaseKey(pointer); break;
            case PITCH: deck.setPitch(0.5); invalidate(); break;
            case DIAL: case KNOB:
                // A tap without dragging opens the floating knob panel.
                if (!control.held && !cancelled) focus(control);
                break;
            case FADER: case MOD: case SLIDER: break;
            case EFFECT:
                control.pressed = false;
                if (!effectEditMode) deck.triggerEffect(control.index, false);
                invalidate();
                break;
            default: {
                if (control.holdTask != null) removeCallbacks(control.holdTask);
                control.holdTask = null;
                boolean fire = control.pressed && !control.held && !cancelled && control.tap != null;
                control.pressed = false;
                invalidate();
                if (fire) control.tap.run();
            }
        }
    }

    private void focus(Control control) {
        int index = control.index;
        if (control.kind == Kind.KNOB) {
            boolean low = index == 0;
            BronzeKnobFocus.show(getContext(), low ? "Filtro passa-altas dos pads" : "Filtro passa-baixas dos pads", BRONZE_LIGHT,
                new BronzeKnobFocus.Source() {
                    @Override public double value() { return low ? deck.padLow : deck.padHigh; }
                    @Override public String text() { return BronzeDeck.filterText(value()); }
                    @Override public void set(double normalized) { deck.setPadFilter(low, normalized); }
                });
            return;
        }
        BronzeKnobFocus.show(getContext(), BUS_NAMES[index], BUS_COLORS[index], new BronzeKnobFocus.Source() {
            @Override public double value() { return deck.busLevels[index]; }
            @Override public String text() {
                double level = deck.busLevels[index];
                return level <= 0 ? "−∞ dB" : String.format(java.util.Locale.US, "%.1f dB", BronzeDeck.busDb(level));
            }
            @Override public void set(double normalized) { deck.setBusLevel(index, normalized); }
        });
    }

    private void dragFader(Control control, float y) {
        RectF r = control.r;
        text.setTextSize(8 * d);
        float label = text.descent() - text.ascent();
        float top = r.top + label + 4 * d, bottom = r.bottom - label - 10 * d;
        float handle = Math.min(40 * d, (bottom - top) * 0.42f);
        float travel = Math.max(1, bottom - top - handle);
        float position = Math.min(1, Math.max(0, 1 - (y - top - handle / 2) / travel));
        deck.setFader(control.module, position * BronzeDeck.MAX_FADER);
    }

    private void dragWheel(Control control, float y) {
        text.setTextSize(10 * d);
        float title = text.descent() - text.ascent();
        float top = control.r.top + title + 3 * d, height = control.r.bottom - top;
        float thumb = Math.min(34 * d, height * 0.3f);
        float travel = Math.max(1, height - thumb);
        double value = Math.min(1, Math.max(0, 1 - (y - top - thumb / 2) / travel));
        if (control.kind == Kind.PITCH) deck.setPitch(value); else deck.setModWheel(value);
        invalidate();
    }

    private int noteAt(float x, float y) {
        for (int note = FIRST_NOTE; note <= LAST_NOTE; note++) if (isBlack(note) && keyRects[note - FIRST_NOTE].contains(x, y)) return note;
        for (int note = FIRST_NOTE; note <= LAST_NOTE; note++) {
            RectF key = keyRects[note - FIRST_NOTE];
            if (!isBlack(note) && x >= key.left && x < key.right) return note;
        }
        return -1;
    }

    private void pressKey(int pointer, float x, float y) {
        int note = y < keyboard.top || y > keyboard.bottom + 24 * d ? -1 : noteAt(x, y);
        Integer previous = pointerNotes.get(pointer);
        if (previous != null && previous == note) return;
        if (previous != null) releaseKey(pointer);
        if (note < 0) return;
        RectF key = keyRects[note - FIRST_NOTE];
        float ratio = Math.min(1, Math.max(0, (y - key.top) / Math.max(1, key.height())));
        int velocity = Math.min(127, Math.max(1, Math.round(1 + ratio * 126)));
        pointerNotes.put(pointer, note);
        if (keyTouches[note]++ == 0) deck.keyboardNote(note, true, velocity);
        invalidate();
    }

    private void releaseKey(int pointer) {
        Integer note = pointerNotes.get(pointer);
        pointerNotes.remove(pointer);
        if (note == null) return;
        if (keyTouches[note] > 0 && --keyTouches[note] == 0) deck.keyboardNote(note, false, 0);
        invalidate();
    }

    void releaseKeyboard() {
        pointerNotes.clear();
        java.util.Arrays.fill(keyTouches, 0);
        deck.stopKeyboardNotes();
        if (deck.pitch != 0.5) deck.setPitch(0.5);
        invalidate();
    }

    // MARK: meters

    private final Runnable meterTick = new Runnable() {
        @Override public void run() {
            deck.pollMeters();
            invalidate();
            postDelayed(this, 33);
        }
    };

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        post(meterTick);
    }

    @Override
    protected void onDetachedFromWindow() {
        removeCallbacks(meterTick);
        releaseKeyboard();
        deck.endEffectTouches();
        super.onDetachedFromWindow();
    }
}
