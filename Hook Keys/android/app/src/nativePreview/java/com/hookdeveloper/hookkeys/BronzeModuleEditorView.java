package com.hookdeveloper.hookkeys;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.DashPathEffect;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.os.SystemClock;
import android.util.SparseArray;
import android.view.MotionEvent;
import android.view.View;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.List;
import java.util.function.DoubleConsumer;

/**
 * The module editor, mirroring the iOS moduleEditor of BronzeNativeRootView:
 * routing header, page tabs, the page, the performance cards and the
 * Voltar / ON-OFF / Reset row. Sizes follow iOS (compact under 480 dp tall).
 */
final class BronzeModuleEditorView extends View {
    interface Host {
        void closeModuleEditor();
        void chooseModuleInput(int module);
        void chooseModuleOutput(int module);
        void editPolyphony(int module);
        void chooseCutSlope(int module, int band);
        void confirmPageReset(Runnable reset);
        void notYet(String feature);
        void editSynthPreset(int index);
        void confirmSynthReset(int index);
    }

    enum Page { ENVELOPE, GENERAL, TONE, PERFORMANCE, EQ, COMPRESSOR, CHORUS, VIBES, REVERB, DELAY, ARP, PULSE, ORGAN, SYNTH }

    // SwiftUI dark-mode system colors used as tints on iOS.
    private static final int PINK = 0xffff375f, ORANGE = 0xffff9f0a, GREEN = 0xff30d158, PURPLE = 0xffbf5af2,
        CYAN = 0xff64d2ff, YELLOW = 0xffffd60a, RED = 0xffff453a, BLUE = 0xff0a84ff, MINT = 0xff63e6e2;
    private static final int[] BAND_COLORS = {GREEN, CYAN, PINK, RED, PURPLE};
    private static final int FIELD = 0xc2494949, BRONZE_LIGHT = 0xfff0ad66, SURFACE = 0xff0f0f0f, PANEL = 0xff171717;

    private final BronzeDeck deck;
    private final Host host;
    private final float d;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Typeface font;
    private final List<Control> controls = new ArrayList<>();
    private final SparseArray<Control> pointers = new SparseArray<>();
    private final RectF scratch = new RectF();
    private boolean compact;
    private int module;
    private Page page = Page.ENVELOPE;
    private int performanceSection = 1, toneTab, selectedBand;
    private double lastDelayTap = -1;

    BronzeModuleEditorView(Context context, BronzeDeck deck, Host host) {
        super(context);
        this.deck = deck;
        this.host = host;
        d = getResources().getDisplayMetrics().density;
        font = Typeface.createFromAsset(context.getAssets(), "fonts/JetBrainsMono-ExtraBold.ttf");
        text.setTypeface(font);
        setContentDescription("Editor do módulo");
    }

    void open(int module) {
        this.module = module;
        page = initialPage();
        performanceSection = 1; toneTab = 0; selectedBand = 0; lastDelayTap = -1;
        rebuild();
    }

    /** The Organ · Bronze B3 page (BronzeNativeOrganEditor): drawbars, rotary and cabinet. */
    void openOrgan() {
        module = BronzeDeck.ORGAN;
        page = Page.ORGAN;
        rebuild();
    }

    /** The Bronze Synth sound page (BronzeNativeSynthEditor): presets and the CatSynth patch. */
    void openSynth() {
        module = BronzeDeck.SYNTH;
        page = Page.SYNTH;
        rebuild();
    }

    int module() { return module; }

    private Page initialPage() { return module == BronzeDeck.SYNTH ? Page.GENERAL : Page.ENVELOPE; }

    /** Voltar: the Tone and Performance pages return to the first page, any other closes. */
    void back() {
        if (page == Page.ORGAN || page == Page.SYNTH) host.closeModuleEditor();
        else if (page == Page.PERFORMANCE || page == Page.TONE) { page = initialPage(); rebuild(); }
        else host.closeModuleEditor();
    }

    // MARK: controls

    private enum Kind { BUTTON, CARD, SLIDER, VSLIDER, EQPAD, CURVE, SURFACE, TEXT, DRAWBAR, SYNTH_ENVELOPE }
    private enum Style { DECK, TAB, BACK, ON, OFF, RESET, VELOCITY, PRESET }

    private static final class Control {
        Kind kind = Kind.BUTTON;
        Style style = Style.DECK;
        final RectF r = new RectF();
        String label = "", title = "", detail = "";
        int[] palette = BronzePlayerView.GREY;
        boolean selected, enabled = true, pressed, held, leading;
        float size = 12;
        int tint = CYAN, border, color = 0xffffffff, fill, fillEnd;
        double value;
        DoubleConsumer set;
        Runnable tap, hold, holdTask;
        String topAction;
        Runnable topTap;
        final RectF top = new RectF();
        boolean topPressed;
        /** Top button as an on/off switch: grey off, purple on (null keeps the cyan action). */
        Boolean topSelected;
        int[] points;
        /** Velocity curve point positions (BronzeVelocityInputs); null is the fixed grid. */
        int[] inputs;
        int ceiling = -1, point = -1;
        float dragStart;
        double valueStart;
        boolean moved;
    }

    private Control add(Kind kind, float l, float t, float r, float b) {
        Control control = new Control();
        control.kind = kind;
        control.r.set(l, t, r, b);
        controls.add(control);
        return control;
    }

    private Control button(String label, int[] palette, boolean selected, float size, float l, float t, float r, float b, Runnable tap) {
        Control c = add(Kind.BUTTON, l, t, r, b);
        c.label = label; c.palette = palette; c.selected = selected; c.size = size; c.tap = tap;
        return c;
    }

    private Control styled(Style style, String label, float l, float t, float r, float b, Runnable tap) {
        Control c = add(Kind.BUTTON, l, t, r, b);
        c.style = style; c.label = label; c.tap = tap; c.size = 15;
        return c;
    }

    private Control label(String value, float size, int color, boolean leading, float l, float t, float r, float b) {
        Control c = add(Kind.TEXT, l, t, r, b);
        c.label = value; c.size = size; c.color = color; c.leading = leading;
        return c;
    }

    private void surface(int fill, int fillEnd, int stroke, float radius, float l, float t, float r, float b) {
        Control c = add(Kind.SURFACE, l, t, r, b);
        c.fill = fill; c.fillEnd = fillEnd; c.border = stroke; c.size = radius;
    }

    /** BronzeEffectSurface: a rounded gradient panel with 8 dp of padding inside. */
    private RectF effectSurface(int tint, int fill, float l, float t, float r, float b) {
        surface(0xff000000 | fill, 0xff100b10, tint, 12, l, t, r, b);
        return new RectF(l + 8 * d, t + 8 * d, r - 8 * d, b - 8 * d);
    }

    /** BronzeParameterCard: title, dial and value; dragging up or down turns the dial. */
    private Control card(String title, String detail, double value, int tint, int border, float l, float t, float r, float b, DoubleConsumer set) {
        Control c = add(Kind.CARD, l, t, r, b);
        c.title = title; c.detail = detail; c.value = value; c.tint = tint; c.border = border; c.set = set;
        return c;
    }

    private Control slider(double value, int tint, float l, float t, float r, float b, DoubleConsumer set) {
        Control c = add(Kind.SLIDER, l, t, r, b);
        c.value = value; c.tint = tint; c.set = set;
        return c;
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) { rebuild(); }

    // MARK: editing

    private interface Change { void apply(JSONObject value) throws JSONException; }

    private JSONObject view(String key) { return deck.settings[module].optJSONObject(key); }

    private void edit(String key, Change change) {
        JSONObject value = deck.page(module, key);
        try { change.apply(value); } catch (JSONException error) { return; }
        deck.setPage(module, key, value);
    }

    private void editProcessor(String kind, Change change) {
        edit("soundEffects", effects -> change.apply(effects.getJSONObject(kind)));
    }

    private void editBand(int band, Change change) {
        edit("equalizer", eq -> change.apply(eq.getJSONArray("bands").getJSONObject(band)));
    }

    private static double clamp01(double value) { return Math.max(0, Math.min(1, value)); }

    // MARK: layout

    void rebuild() {
        controls.clear();
        float w = getWidth() - getPaddingLeft() - getPaddingRight(), h = getHeight() - getPaddingTop() - getPaddingBottom();
        if (w <= 0 || h <= 0) { invalidate(); return; }
        compact = h / d < 480;
        float pad = 10 * d, gap = (compact ? 4 : 10) * d;
        float l = getPaddingLeft() + pad, r = getPaddingLeft() + w - pad;
        float y = getPaddingTop() + pad, bottom = getPaddingTop() + h - pad;
        if (page == Page.ORGAN) { buildOrgan(l, y, r, bottom, h / d); invalidate(); return; }
        if (page == Page.SYNTH) { buildSynth(l, y, r, bottom); invalidate(); return; }
        String name = module == BronzeDeck.ORGAN ? "Organ" : module == BronzeDeck.SYNTH ? "Bronze Synth"
            : deck.soundName[module] != null ? deck.soundName[module] : "Módulo " + (module + 1);
        float titleHeight = (compact ? 16 : 24) * d;
        label(name, compact ? 12 : 17, 0xffffffff, false, l, y, r, y + titleHeight);
        y += titleHeight + gap;
        float header = (compact ? 46 : 76) * d;
        buildRoutingHeader(l, y, r, y + header);
        y += header + gap;
        float tabs = (compact ? 28 : 34) * d;
        buildTabs(l, y, r, y + tabs);
        y += tabs + gap;
        float actions = (compact ? 38 : 54) * d;
        float actionTop = bottom - actions;
        buildActions(l, actionTop, r, bottom);
        float workBottom = actionTop - gap;
        if (module != BronzeDeck.ORGAN && page != Page.PERFORMANCE && page != Page.EQ) {
            float cards = (compact ? 62 : 82) * d;
            buildPerformanceCards(l, workBottom - cards, r, workBottom);
            workBottom -= cards + gap;
        }
        buildPage(l, y, r, Math.max(y + 40 * d, workBottom));
        invalidate();
    }

    private void buildRoutingHeader(float l, float t, float r, float b) {
        surface(PANEL, PANEL, 0x33ffffff, 7, l, t, r, b);
        float inset = (compact ? 3 : 8) * d, spacing = 4 * d;
        float buttonWidth = (compact ? 76 : 110) * d, buttonHeight = (compact ? 40 : 60) * d;
        JSONObject p = deck.page(module, "performance");
        int buttons = module == BronzeDeck.SYNTH ? 1 : 2;
        float fieldsRight = r - inset - buttons * (buttonWidth + spacing);
        float fieldWidth = (fieldsRight - (l + inset) - spacing) / 2;
        float top = t + inset, bottom = b - inset;
        int input = p.optInt("input", -1);
        field("Dispositivo MIDI", input < 0 ? "Todos os dispositivos ativos" : "MIDI " + (input + 1),
            l + inset, top, l + inset + fieldWidth, bottom, () -> host.chooseModuleInput(module));
        field("Saída do módulo", outputTitle(p), l + inset + fieldWidth + spacing, top, fieldsRight, bottom,
            () -> host.chooseModuleOutput(module));
        float x = fieldsRight + spacing, center = (t + b) / 2;
        Control poly = button("Polifonia\n" + p.optInt("polyphony", 64), BronzePlayerView.BRONZE, false, compact ? 9 : 12,
            x, center - buttonHeight / 2, x + buttonWidth, center + buttonHeight / 2, () -> host.editPolyphony(module));
        poly.detail = String.valueOf(p.optInt("polyphony", 64));
        poly.label = "Polifonia";
        if (module != BronzeDeck.SYNTH) {
            x += buttonWidth + spacing;
            boolean polyMode = p.optInt("mode") == 0;
            Control mode = button("Modo", polyMode ? BronzePlayerView.BLUE : BronzePlayerView.PURPLE, false, compact ? 9 : 12,
                x, center - buttonHeight / 2, x + buttonWidth, center + buttonHeight / 2,
                () -> edit("performance", v -> v.put("mode", v.optInt("mode") == 0 ? 1 : 0)));
            mode.detail = polyMode ? "Poly" : "Mono";
        }
    }

    static String outputTitle(JSONObject p) {
        boolean usesDefault = p.has("outputUsesDefault") ? p.optBoolean("outputUsesDefault")
            : p.optInt("outputStart") == 0 && p.optInt("outputCount", 2) == 2;
        if (usesDefault) return "Padrão";
        int start = p.optInt("outputStart");
        return p.optInt("outputCount", 2) == 2 ? (start + 1) + " + " + (start + 2) : (start + 1) + " · Mono";
    }

    private void field(String title, String value, float l, float t, float r, float b, Runnable tap) {
        Control c = add(Kind.BUTTON, l, t, r, b);
        c.style = Style.DECK; c.palette = null; c.title = title; c.label = value; c.tap = tap; c.size = 13;
    }

    private void buildTabs(float l, float t, float r, float b) {
        List<Object[]> tabs = new ArrayList<>();
        boolean organ = module == BronzeDeck.ORGAN;
        tabs.add(module == BronzeDeck.SYNTH ? new Object[]{"Geral", Page.GENERAL, BronzePlayerView.BRONZE}
            : new Object[]{"Envelope", Page.ENVELOPE, BronzePlayerView.BRONZE});
        tabs.add(new Object[]{"EQ", Page.EQ, BronzePlayerView.CYAN});
        if (!organ) tabs.add(new Object[]{"Compressor", Page.COMPRESSOR, BronzePlayerView.YELLOW});
        tabs.add(new Object[]{"Chorus", Page.CHORUS, BronzePlayerView.PURPLE});
        if (!organ) tabs.add(new Object[]{"Vibes", Page.VIBES, BronzePlayerView.BRONZE});
        tabs.add(new Object[]{"Reverb", Page.REVERB, BronzePlayerView.GREEN});
        tabs.add(new Object[]{"Delay", Page.DELAY, BronzePlayerView.PURPLE});
        if (!organ) tabs.add(new Object[]{"Arpeggiator", Page.ARP, BronzePlayerView.PINK});
        tabs.add(new Object[]{"Pulse", Page.PULSE, BronzePlayerView.RED});
        float spacing = 2 * d, width = (r - l - spacing * (tabs.size() - 1)) / tabs.size();
        for (int i = 0; i < tabs.size(); i++) {
            Object[] tab = tabs.get(i);
            Page target = (Page) tab[1];
            float x = l + i * (width + spacing);
            Control c = styled(Style.TAB, (String) tab[0], x, t, x + width, b, () -> { page = target; rebuild(); });
            c.palette = (int[]) tab[2];
            c.selected = page == target;
            c.size = 10;
        }
    }

    private String pageKey() {
        switch (page) {
            case EQ: return "equalizer";
            case REVERB: return "reverb";
            case DELAY: return "delay";
            case COMPRESSOR: case CHORUS: case VIBES: return "soundEffects";
            case PULSE: return "pulse";
            case ARP: return "arpeggiator";
            default: return null;
        }
    }

    private String processorKind() {
        return page == Page.COMPRESSOR ? "compressor" : page == Page.CHORUS ? "chorus" : "vibes";
    }

    private Boolean pageEnabled() {
        String key = pageKey();
        if (key == null) return null;
        JSONObject value = view(key);
        if (key.equals("soundEffects")) value = value.optJSONObject(processorKind());
        return value != null && value.optBoolean("enabled");
    }

    private void buildActions(float l, float t, float r, float b) {
        Boolean enabled = pageEnabled();
        int count = enabled == null ? 2 : 3;
        float spacing = (compact ? 6 : 12) * d, width = (r - l - spacing * (count - 1)) / count;
        float x = l;
        styled(Style.BACK, "Voltar", x, t, x + width, b, this::back);
        x += width + spacing;
        if (enabled != null) {
            boolean on = enabled;
            styled(on ? Style.ON : Style.OFF, on ? "ON" : "OFF", x, t, x + width, b, () -> setPageEnabled(!on));
            x += width + spacing;
        }
        styled(Style.RESET, "Reset", x, t, x + width, b, () -> host.confirmPageReset(this::resetPage));
    }

    private void setPageEnabled(boolean enabled) {
        String key = pageKey();
        if (key == null) return;
        if (key.equals("soundEffects")) editProcessor(processorKind(), v -> v.put("enabled", enabled));
        else edit(key, v -> v.put("enabled", enabled));
    }

    /** resetModulePage on iOS: the page returns to the module's factory values. */
    private void resetPage() {
        switch (page) {
            case EQ: deck.setPage(module, "equalizer", deck.factoryPage(module, "equalizer")); break;
            case REVERB: deck.setPage(module, "reverb", deck.factoryPage(module, "reverb")); break;
            case DELAY: deck.setPage(module, "delay", deck.factoryPage(module, "delay")); break;
            case PULSE: deck.setPage(module, "pulse", deck.factoryPage(module, "pulse")); break;
            case ARP: deck.setPage(module, "arpeggiator", deck.factoryPage(module, "arpeggiator")); break;
            case TONE: deck.setPage(module, "tone", deck.factoryPage(module, "tone")); break;
            case COMPRESSOR: case CHORUS: case VIBES: {
                String kind = processorKind();
                JSONObject initial = deck.factoryPage(module, "soundEffects").optJSONObject(kind);
                edit("soundEffects", v -> v.put(kind, initial));
                break;
            }
            case GENERAL: {
                JSONObject initial = deck.factoryPage(module, "tone");
                edit("tone", v -> {
                    JSONArray values = v.getJSONArray("values");
                    values.put(BronzeModuleSettings.CUTOFF, BronzeModuleSettings.toneValue(initial, BronzeModuleSettings.CUTOFF));
                    values.put(BronzeModuleSettings.TONE_GAIN, BronzeModuleSettings.toneValue(initial, BronzeModuleSettings.TONE_GAIN));
                });
                int limit = deck.factoryPage(module, "performance").optInt("velocityIgnoreAbove", 127);
                edit("performance", v -> v.put("velocityIgnoreAbove", limit));
                break;
            }
            case ENVELOPE: deck.setPage(module, "envelope", deck.factoryPage(module, "envelope")); break;
            case PERFORMANCE: {
                JSONObject initial = deck.factoryPage(module, "performance");
                edit("performance", v -> {
                    if (performanceSection == 1) {
                        v.put("velocityCurve", initial.getJSONArray("velocityCurve"));
                        if (initial.has("velocityMode")) v.put("velocityMode", initial.getInt("velocityMode")); else v.remove("velocityMode");
                        v.put("velocityCeiling", initial.getInt("velocityCeiling"));
                    } else if (performanceSection == 2) {
                        v.put("modulationMode", initial.getInt("modulationMode"));
                        v.put("modulationRate", initial.getDouble("modulationRate"));
                        v.put("modulationIntensity", initial.getDouble("modulationIntensity"));
                    } else if (performanceSection == 4) {
                        for (String key : new String[]{"noSens", "noSensDepth", "ampCurve", "ampMode", "ampInputs"}) {
                            if (initial.has(key)) v.put(key, initial.get(key)); else v.remove(key);
                        }
                    } else {
                        for (String key : new String[]{"glideMs", "glideSync", "portamento", "glideVelocityGate"}) v.put(key, initial.get(key));
                    }
                });
                break;
            }
            default: break;
        }
    }

    private void buildPage(float l, float t, float r, float b) {
        switch (page) {
            case ENVELOPE: case GENERAL: buildEnvelopeGrid(l, t, r, b); break;
            case TONE: buildTone(l, t, r, b); break;
            case PERFORMANCE: buildPerformance(l, t, r, b); break;
            case EQ: buildEqualizer(l, t, r, b); break;
            case COMPRESSOR: case CHORUS: case VIBES: buildProcessor(l, t, r, b); break;
            case REVERB: buildReverb(l, t, r, b); break;
            case DELAY: buildDelay(l, t, r, b); break;
            case ARP: buildArpeggiator(l, t, r, b); break;
            default: buildPulse(l, t, r, b);
        }
    }

    // MARK: organ (BronzeNativeOrganEditor)

    private static final String[] FOOTAGES = {"16", "5⅓", "8", "4", "2⅔", "2", "1⅗", "1⅓", "1"};
    private float organViewport = 768;

    private void buildOrgan(float l, float t, float r, float b, float heightDp) {
        organViewport = heightDp + 80;
        float titleHeight = (compact ? 30 : 44) * d, spacing = (compact ? 4 : 8) * d;
        float backWidth = (compact ? 90 : 130) * d;
        label("Organ · Bronze B3", compact ? 13 : 18, 0xffffffff, true, l, t, r - backWidth - spacing, t + titleHeight);
        styled(Style.BACK, "Voltar", r - backWidth, t, r, t + titleHeight, this::back).size = compact ? 12 : 15;
        float top = t + titleHeight + spacing;
        surface(SURFACE, SURFACE, 0, 14, l, top, r, b);
        float inner = 6 * d;
        l += inner; r -= inner; top += inner; b -= inner;
        float rotaryHeight = (compact ? 68 : 124) * d;
        buildRotary(l, top, r, top + rotaryHeight);
        top += rotaryHeight + 2 * d;
        float available = Math.max(60 * d, b - top);
        float wanted = compact ? available : Math.min(available, Math.min(470, Math.max(150, organViewport * 0.52f)) * d);
        float width = Math.min(r - l, 760 * d), cx = (l + r) / 2, cy = (top + b) / 2;
        float panelTop = cy - wanted / 2, panelBottom = cy + wanted / 2;
        surface(0xb3000000, 0xb3000000, 0, 9, cx - width / 2, panelTop, cx + width / 2, panelBottom);
        float bar = (compact ? 3 : 9) * d, between = Math.min(3, Math.max(1, (r - l) / d * 0.0015f)) * d;
        float left = cx - width / 2 + bar, right = cx + width / 2 - bar;
        float barTop = panelTop + bar, barBottom = panelBottom - bar;
        float barWidth = (right - left - 8 * between) / 9;
        for (int i = 0; i < 9; i++) {
            int index = i;
            float x = left + i * (barWidth + between);
            Control c = add(Kind.DRAWBAR, x, barTop, x + barWidth, barBottom);
            c.point = index;
            c.value = deck.organDrawbars[index] / 8.0;
            c.set = n -> deck.setOrganDrawbar(index, (int) Math.round(n * 8));
        }
    }

    private void buildRotary(float l, float t, float r, float b) {
        surface(0x8c000000, 0x8c000000, 0x8030d158, 10, l, t, r, b);
        float inset = (compact ? 4 : 10) * d, spacing = 5 * d;
        l += inset; r -= inset; t += inset; b -= inset;
        float column = (r - l - 4 * spacing) / 5;
        float group = (compact ? 48 : 74) * d, gt = (t + b) / 2 - group / 2;
        float bw = (column - spacing) / 2, bh = (group - 8 * d) / 2, size = compact ? 9 : 12;
        speedButton("Brake", 0, l, gt, l + bw, gt + bh, size);
        speedButton("Slow", 1, l + bw + spacing, gt, l + column, gt + bh, size);
        speedButton("Fast", 2, l, gt + bh + 8 * d, l + bw, gt + group, size);
        button("Gabinet", deck.organCabinet ? BronzePlayerView.GREEN : BronzePlayerView.GREY, deck.organCabinet, size,
            l + bw + spacing, gt + bh + 8 * d, l + column, gt + group, deck::toggleOrganCabinet);
        int[] tints = {YELLOW, ORANGE, PURPLE, MINT};
        String[] titles = {"Slow", "Fast", "Acceleration", "Depth"};
        for (int i = 0; i < 4; i++) {
            int knob = i;
            float x = l + (i + 1) * (column + spacing);
            double value = rotaryValue(knob);
            card(titles[knob], rotaryText(knob, value), rotaryNormalized(knob, value), tints[knob], 0x4d30d158,
                x, t, x + column, b, n -> setRotaryKnob(knob, n));
        }
    }

    private void speedButton(String title, int speed, float l, float t, float r, float b, float size) {
        boolean selected = deck.rotarySpeed == speed;
        button(title, selected ? BronzePlayerView.GREEN : BronzePlayerView.GREY, selected, size, l, t, r, b,
            () -> deck.setOrganRotarySpeed(speed));
    }

    // Slow 0.2…2 Hz, Fast 2…10 Hz, Acceleration 100…10000 ms (logarithmic), Depth 0…1.
    private static final double[][] ROTARY = {{0.2, 2}, {2, 10}, {100, 10000}, {0, 1}};

    private double rotaryValue(int knob) {
        switch (knob) {
            case 0: return deck.rotarySlowHz;
            case 1: return deck.rotaryFastHz;
            case 2: return deck.rotaryRampSeconds * 1000;
            default: return deck.rotaryDepth;
        }
    }

    private static double rotaryNormalized(int knob, double value) {
        double min = ROTARY[knob][0], max = ROTARY[knob][1];
        return clamp01(knob < 3 ? Math.log(value / min) / Math.log(max / min) : (value - min) / (max - min));
    }

    private static String rotaryText(int knob, double value) {
        if (knob < 2) return String.format(java.util.Locale.US, "%.2f Hz", value);
        if (knob == 2) return value >= 1000 ? String.format(java.util.Locale.US, "%.1f s", value / 1000)
            : String.format(java.util.Locale.US, "%.0f ms", value);
        return String.format(java.util.Locale.US, "%.0f%%", value * 100);
    }

    private void setRotaryKnob(int knob, double n) {
        double min = ROTARY[knob][0], max = ROTARY[knob][1];
        double value = knob < 3 ? min * Math.pow(max / min, n) : min + n * (max - min);
        deck.setOrganRotary(deck.rotarySpeed, knob == 0 ? value : deck.rotarySlowHz, knob == 1 ? value : deck.rotaryFastHz,
            knob == 2 ? value / 1000 : deck.rotaryRampSeconds, knob == 3 ? value : deck.rotaryDepth);
    }

    // MARK: Bronze Synth (BronzeNativeSynthEditor)

    private int selectedOscillator;

    private void buildSynth(float l, float t, float r, float b) {
        BronzeSynthCatalog catalog = deck.synthCatalog;
        boolean small = (b - t) / d < 400;
        float gap = (small ? 4 : 8) * d, height = (small ? 32 : 44) * d;
        float titleHeight = (small ? 30 : 44) * d, backWidth = (small ? 90 : 130) * d;
        label("Bronze Synth", small ? 13 : 18, 0xffffffff, true, l, t, r - backWidth - gap, t + titleHeight);
        styled(Style.BACK, "Voltar", r - backWidth, t, r, t + titleHeight, this::back).size = small ? 12 : 15;
        float y = t + titleHeight + gap;
        int count = catalog.presets.length, columns = (r - l) / d < 540 ? 4 : 8;
        int rows = (count + columns - 1) / columns;
        float spacing = 4 * d, width = (r - l - (columns - 1) * spacing) / columns;
        for (int i = 0; i < count; i++) {
            int index = i;
            float x = l + (i % columns) * (width + spacing), top = y + (i / columns) * (height + spacing);
            Control c = button(deck.synthPresetName(index), null, deck.activeSynth() == index, small ? 10 : 14,
                x, top, x + width, top + height, () -> deck.recallSynthPreset(index));
            c.style = Style.PRESET;
            c.tint = catalog.color(deck.synthPresetColor(index));
            c.hold = () -> host.editSynthPreset(index);
        }
        y += rows * height + (rows - 1) * spacing + gap;
        float resetTop = b - height;
        float resetWidth = 135 * d;
        // Same row: ON/OFF of the open OSC on the left, Reset Preset in the right corner.
        if (selectedOscillator < 3) {
            int oscillator = selectedOscillator;
            boolean on = deck.oscillatorOn(oscillator);
            styled(on ? Style.ON : Style.OFF, on ? "ON" : "OFF", l, resetTop, l + resetWidth, b,
                () -> { deck.toggleOscillator(oscillator); rebuild(); }).size = small ? 12 : 15;
        }
        Control reset = button("Reset Preset", BronzePlayerView.GREY, false, small ? 12 : 15, r - resetWidth, resetTop,
            r, b, () -> host.confirmSynthReset(deck.activeSynth()));
        reset.size = small ? 12 : 15;
        float boardBottom = resetTop - gap;
        if (catalog.sections.length < 4 || selectedOscillator >= Math.min(3, catalog.sections.length)) {
            label("Controles indisponíveis", 14, 0xffffffff, false, l, y, r, boardBottom);
            return;
        }
        float boardWidth = r - l, boardHeight = Math.max(40 * d, boardBottom - y);
        int boardColumns = boardWidth >= 640 * d || boardWidth > boardHeight ? 3 : 2;
        int cards = 1 + catalog.sections.length - 3;
        int boardRows = (cards + boardColumns - 1) / boardColumns;
        float cardWidth = (boardWidth - (boardColumns - 1) * gap) / boardColumns;
        float cardHeight = Math.max(d, (boardHeight - (boardRows - 1) * gap) / boardRows);
        for (int card = 0; card < cards; card++) {
            int section = card == 0 ? selectedOscillator : card + 2;
            float x = l + (card % boardColumns) * (cardWidth + gap), top = y + (card / boardColumns) * (cardHeight + gap);
            buildSynthSection(catalog, section, card == 0, x, top, x + cardWidth, top + cardHeight);
        }
    }

    private void buildSynthSection(BronzeSynthCatalog catalog, int index, boolean oscillator, float l, float t, float r, float b) {
        BronzeSynthCatalog.Section section = catalog.sections[index];
        boolean small = (b - t) < 168 * d;
        surface(FIELD, FIELD, withAlpha(PURPLE, 0.65f), 8, l, t, r, b);
        float pad = (small ? 3 : 7) * d, spacing = (small ? 3 : 6) * d;
        l += pad; r -= pad; t += pad; b -= pad;
        float y = t;
        if (oscillator) {
            float tabs = (small ? 23 : 32) * d, gap = 3 * d, width = (r - l - 2 * gap) / 3;
            for (int i = 0; i < 3; i++) {
                int target = i;
                BronzeSynthCatalog.Section group = catalog.sections[i];
                float x = l + i * (width + gap);
                button(group.tab != null ? group.tab : group.name, i == selectedOscillator ? BronzePlayerView.PURPLE : BronzePlayerView.GREY,
                    i == selectedOscillator, small ? 10 : 14, x, y, x + width, y + tabs, () -> { selectedOscillator = target; rebuild(); });
            }
            y += tabs + spacing;
        } else {
            float title = (small ? 14 : 20) * d;
            label(section.name, small ? 10 : 15, 0xffffffff, true, l, y, r, y + title);
            y += title + spacing;
        }
        if (section.indices.length > 0 && (section.indices[0] == 18 || section.indices[0] == 22)) {
            float graph = Math.min(84 * d, (b - t + 2 * pad) * 0.19f);
            Control c = add(Kind.SYNTH_ENVELOPE, l, y, r, y + graph);
            c.point = section.indices[0];
            c.enabled = false;
            y += graph + spacing;
        }
        List<Integer> parameters = new ArrayList<>();
        for (int i : section.indices) {
            BronzeSynthCatalog.Control control = catalog.controls[i];
            if (control.choices == null) { parameters.add(i); continue; }
            float row = (small ? 22 : 32) * d, gap = 4 * d;
            int choices = control.choices.length;
            float width = (r - l - (choices - 1) * gap) / choices;
            for (int choice = 0; choice < choices; choice++) {
                int value = choice;
                float x = l + choice * (width + gap);
                button(control.choices[choice], BronzePlayerView.GREY, (int) Math.round(deck.synth[i]) == choice, small ? 10 : 14,
                    x, y, x + width, y + row, () -> deck.setSynthValue(i, value));
            }
            y += row + spacing;
        }
        // Hold is stored apart from the indexed patch, between Attack and Decay.
        int decay = parameters.indexOf(19);
        if (decay >= 0) parameters.add(decay, -1);
        if (parameters.isEmpty() || b - y < 4 * d) return;
        float gridWidth = r - l, gridHeight = b - y, gap = 4 * d;
        int columns = Math.max(1, gridWidth < 450 * d && gridHeight > gridWidth * 0.7f ? Math.min(3, parameters.size()) : parameters.size());
        int rows = (parameters.size() + columns - 1) / columns;
        float width = (gridWidth - (columns - 1) * gap) / columns, height = Math.max(d, (gridHeight - (rows - 1) * gap) / rows);
        JSONObject envelope = view("envelope");
        for (int k = 0; k < parameters.size(); k++) {
            int i = parameters.get(k);
            float x = l + (k % columns) * (width + gap), top = y + (k / columns) * (height + gap);
            if (i == -1) { envelopeCard(envelope, 2, PURPLE, x, top, x + width, top + height); continue; }
            if (i >= 18 && i <= 21) {
                int[] order = {0, 3, 4, 1};
                envelopeCard(envelope, order[i - 18], PURPLE, x, top, x + width, top + height);
                continue;
            }
            BronzeSynthCatalog.Control control = deck.synthCatalog.controls[i];
            BronzeModuleSettings.Param definition = control.definition(deck.synthCatalog.presets[0].values[i]);
            double value = deck.synth[i] * control.scale;
            Control c = card(control.name, definition.text(value), clamp01(definition.normalized(value)), PURPLE, PURPLE, x, top, x + width, top + height,
                n -> deck.setSynthValue(i, definition.value(n) / control.scale));
            if (i == 30) {
                // Glide Auto: only slides when the new note comes in legato.
                c.topAction = "Auto";
                c.topSelected = deck.glideAuto();
                c.topTap = () -> { deck.toggleGlideAuto(); rebuild(); };
            }
        }
    }

    private void drawSynthEnvelope(Canvas canvas, Control c) {
        double[] v = deck.synth;
        int i = c.point;
        double hold = i == 18 ? deck.synthHold / 1000 : 0;
        double duration = Math.max(0.001, v[i] + hold + v[i + 1] + v[i + 3] + 0.3);
        double[][] points = {{0, 0}, {v[i], 1}, {v[i] + hold, 1}, {v[i] + hold + v[i + 1], v[i + 2]},
            {duration - v[i + 3], v[i + 2]}, {duration, 0}};
        float sx = (float) (c.r.width() / duration), h = c.r.height();
        Path path = new Path();
        for (int j = 0; j < points.length; j++) {
            float x = c.r.left + (float) points[j][0] * sx, y = c.r.top + (float) (1 - points[j][1]) * (h - 2) + 1;
            if (j == 0) path.moveTo(x, y); else path.lineTo(x, y);
        }
        paint.setShader(null);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(2 * d);
        paint.setColor(PURPLE);
        canvas.drawPath(path, paint);
        paint.setStyle(Paint.Style.FILL);
    }

    /** BronzeSynthPresetFace: the colour tints a dark face; the selected preset has a white border. */
    private void drawPresetFace(Canvas canvas, Control c) {
        float radius = 8 * d;
        paint.setShader(null);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(0xff18191d);
        canvas.drawRoundRect(c.r, radius, radius, paint);
        paint.setColor(withAlpha(c.tint, c.pressed ? 0.55f : 0.38f));
        canvas.drawRoundRect(c.r, radius, radius, paint);
        float stroke = (c.selected ? 2.5f : 1) * d;
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(stroke);
        paint.setColor(c.selected ? 0xffffffff : withAlpha(c.tint, 0.85f));
        scratch.set(c.r.left + stroke / 2, c.r.top + stroke / 2, c.r.right - stroke / 2, c.r.bottom - stroke / 2);
        canvas.drawRoundRect(scratch, radius, radius, paint);
        paint.setStyle(Paint.Style.FILL);
        scratch.set(c.r.left + 5 * d, c.r.top, c.r.right - 5 * d, c.r.bottom);
        drawText(canvas, c.label, new RectF(scratch), 0xffffffff, c.size, false);
    }

    // MARK: envelope / general (BronzeModuleEnvelopeGrid)

    private void buildEnvelopeGrid(float l, float t, float r, float b) {
        float spacing = 2 * d;
        float rowTop = t;
        JSONObject envelope = view("envelope");
        if (module != BronzeDeck.SYNTH) {
            float half = (b - t - spacing) / 2, width = (r - l - 3 * spacing) / 4;
            int[] order = {0, 1, 2, 3};
            int[] colors = {PINK, ORANGE, GREEN, PURPLE};
            for (int i = 0; i < 4; i++) {
                float x = l + i * (width + spacing);
                envelopeCard(envelope, order[i], colors[i], x, t, x + width, t + half);
            }
            rowTop = t + half + spacing;
        }
        int columns = module == BronzeDeck.SYNTH ? 3 : 4;
        float width = (r - l - (columns - 1) * spacing) / columns;
        float x = l;
        if (module != BronzeDeck.SYNTH) {
            envelopeCard(envelope, 4, CYAN, x, rowTop, x + width, b);
            x += width + spacing;
        }
        JSONObject tone = view("tone");
        JSONObject performance = view("performance");
        if (module == BronzeDeck.ORGAN) {
            buildModulationCard(performance, x, rowTop, x + 2 * width + spacing, b, false);
            x += 2 * (width + spacing);
        } else {
            BronzeModuleSettings.Param cutoff = BronzeModuleSettings.TONE[BronzeModuleSettings.CUTOFF];
            double value = BronzeModuleSettings.toneValue(tone, BronzeModuleSettings.CUTOFF);
            Control c = card("Cutoff", cutoff.text(value), cutoff.normalized(value), CYAN, CYAN, x, rowTop, x + width, b,
                n -> edit("tone", v -> v.getJSONArray("values").put(BronzeModuleSettings.CUTOFF, cutoff.value(n))));
            if (module != BronzeDeck.SYNTH) { c.topAction = "Envelope"; c.topTap = () -> { page = Page.TONE; rebuild(); }; }
            x += width + spacing;
            int limit = performance.optInt("velocityIgnoreAbove", 127);
            card("Limite Velocity", String.valueOf(limit), limit / 127.0, PURPLE, PURPLE, x, rowTop, x + width, b,
                n -> edit("performance", v -> v.put("velocityIgnoreAbove", (int) Math.round(clamp01(n) * 127))));
            x += width + spacing;
        }
        BronzeModuleSettings.Param gain = BronzeModuleSettings.TONE[BronzeModuleSettings.TONE_GAIN];
        double value = BronzeModuleSettings.toneValue(tone, BronzeModuleSettings.TONE_GAIN);
        card("Gain", gain.text(value), gain.normalized(value), ORANGE, PURPLE, x, rowTop, x + width, b,
            n -> edit("tone", v -> v.getJSONArray("values").put(BronzeModuleSettings.TONE_GAIN, gain.value(n))));
    }

    private void envelopeCard(JSONObject envelope, int parameter, int color, float l, float t, float r, float b) {
        card(BronzeModuleSettings.ENVELOPE_NAMES[parameter], BronzeModuleSettings.envelopeText(envelope, parameter),
            BronzeModuleSettings.envelopeNormalized(envelope, parameter), color, color, l, t, r, b,
            n -> edit("envelope", v -> v.put(BronzeModuleSettings.ENVELOPE_KEYS[parameter], BronzeModuleSettings.envelopeValue(parameter, n))));
    }

    /** BronzeModuleModulationCard: modulation mode buttons and the rate dial. */
    private void buildModulationCard(JSONObject p, float l, float t, float r, float b, boolean advanced) {
        surface(0xff0b0e18, 0xff0b0e18, withAlpha(PURPLE, 0.8f), 4, l, t, r, b);
        boolean small = (b - t) < 100 * d;
        float inset = 6 * d, spacing = 3 * d;
        float left = l + inset, top = t + inset, bottom = b - inset;
        float labelWidth = (small ? 26 : 34) * d;
        Control mod = label("Mod", small ? 9 : 12, 0xffffffff, false, left, top, left + labelWidth, bottom);
        if (advanced) mod.tap = () -> openPerformance(2);
        left += labelWidth + 4 * d;
        boolean synth = module == BronzeDeck.SYNTH, organ = module == BronzeDeck.ORGAN;
        float dialWidth = synth ? 0 : (small ? 40 : 52) * d;
        float gridRight = r - inset - (synth ? 0 : dialWidth + 4 * d);
        int rows = synth ? 1 : 2;
        float rowHeight = (bottom - top - (rows - 1) * spacing) / rows;
        float colWidth = (gridRight - left - spacing) / 2;
        int modeValue = p.optInt("modulationMode");
        modeButton(organ ? "Wheel Rotary" : "User", organ ? 4 : 0, modeValue, left, top, left + colWidth, top + rowHeight);
        if (organ) {
            button("Toggle Rotary", deck.rotarySpeed == 2 ? BronzePlayerView.GREEN : BronzePlayerView.GREY, false, small ? 9 : 12, left + colWidth + spacing, top, gridRight, top + rowHeight,
                deck::toggleOrganRotarySpeed);
        } else modeButton("LFO", 1, modeValue, left + colWidth + spacing, top, gridRight, top + rowHeight);
        if (!synth) {
            float row = top + rowHeight + spacing;
            modeButton("Tremolo", 2, modeValue, left, row, left + colWidth, row + rowHeight);
            modeButton("Pan", 3, modeValue, left + colWidth + spacing, row, gridRight, row + rowHeight);
            double rate = p.optDouble("modulationRate", 6.85);
            float x = r - inset - dialWidth;
            Control dial = card("Rate do Mod", BronzeModuleSettings.format("%.2f Hz", rate), (rate - 0.1) / 19.9, ORANGE, 0, x, top, x + dialWidth, bottom,
                n -> edit("performance", v -> v.put("modulationRate", 0.1 + clamp01(n) * 19.9)));
            dial.style = Style.VELOCITY; // compact dial without a field behind it
            dial.enabled = modeValue != 0 && modeValue != 4;
            if (advanced) dial.hold = () -> openPerformance(2);
        }
    }

    private void modeButton(String title, int value, int current, float l, float t, float r, float b) {
        button(title, current == value ? BronzePlayerView.GREEN : BronzePlayerView.GREY, current == value, compact ? 9 : 11, l, t, r, b,
            () -> edit("performance", v -> v.put("modulationMode", value)));
    }

    private void openPerformance(int section) {
        performanceSection = section;
        page = Page.PERFORMANCE;
        rebuild();
    }

    // MARK: performance cards (BronzeModulePerformanceCards)

    private void buildPerformanceCards(float l, float t, float r, float b) {
        JSONObject p = deck.page(module, "performance");
        boolean glide = module < BronzeDeck.NORMAL_MODULES;
        int columns = glide ? 3 : 2;
        float spacing = 4 * d;
        if (glide) {
            // Pedal Noise: pedal noise on the sustain, only with Grand Piano and Upright sounds.
            boolean available = deck.pedalNoiseAvailable(module), on = available && p.optBoolean("pedalNoise");
            float pedalWidth = (compact ? 54 : 76) * d;
            Control pedal = button("Pedal\nNoise\n" + (on ? "ON" : "OFF"), on ? BronzePlayerView.GREEN : BronzePlayerView.RED, false, compact ? 9 : 12,
                l, t, l + pedalWidth, b, () -> edit("performance", v -> { if (v.optBoolean("pedalNoise")) v.remove("pedalNoise"); else v.put("pedalNoise", true); }));
            pedal.enabled = available;
            // Long press: the pedal volume (-40..+12 dB) in the knob panel.
            pedal.hold = () -> BronzeKnobFocus.show(getContext(), "Pedal Noise", GREEN, new BronzeKnobFocus.Source() {
                private double db() { return deck.page(module, "performance").optDouble("pedalNoiseDb", BronzeModuleSettings.PEDAL_NOISE_DEFAULT_DB); }
                @Override public double value() { return (db() + 40) / 52; }
                @Override public String text() { return String.format(java.util.Locale.US, "%+.0f dB", db()); }
                @Override public void set(double normalized) {
                    long db = Math.round(-40 + clamp01(normalized) * 52);
                    edit("performance", v -> { if (db == BronzeModuleSettings.PEDAL_NOISE_DEFAULT_DB) v.remove("pedalNoiseDb"); else v.put("pedalNoiseDb", db); });
                }
            });
            l += pedalWidth + spacing;
        }
        if (module < BronzeDeck.RELEASE_NOISE_MODULES) {
            // Release Noise: the damper noise on every note off, at the timbre amplifier level.
            // Only with Grand Piano, Upright and Premium sounds.
            boolean available = deck.releaseNoiseAvailable(module), on = available && p.optBoolean("releaseNoise");
            float releaseWidth = (compact ? 54 : 76) * d;
            Control release = button("Release\nNoise\n" + (on ? "ON" : "OFF"), on ? BronzePlayerView.GREEN : BronzePlayerView.RED, false, compact ? 9 : 12,
                l, t, l + releaseWidth, b, () -> edit("performance", v -> { if (v.optBoolean("releaseNoise")) v.remove("releaseNoise"); else v.put("releaseNoise", true); }));
            release.enabled = available;
            // Long press: the release noise volume (-40..+12 dB) in the knob panel.
            release.hold = () -> BronzeKnobFocus.show(getContext(), "Release Noise", GREEN, new BronzeKnobFocus.Source() {
                private double db() { return deck.page(module, "performance").optDouble("releaseNoiseDb", BronzeModuleSettings.PEDAL_NOISE_DEFAULT_DB); }
                @Override public double value() { return (db() + 40) / 52; }
                @Override public String text() { return String.format(java.util.Locale.US, "%+.0f dB", db()); }
                @Override public void set(double normalized) {
                    long db = Math.round(-40 + clamp01(normalized) * 52);
                    edit("performance", v -> { if (db == BronzeModuleSettings.PEDAL_NOISE_DEFAULT_DB) v.remove("releaseNoiseDb"); else v.put("releaseNoiseDb", db); });
                }
            });
            l += releaseWidth + spacing;
        }
        float width = (r - l - (columns - 1) * spacing) / columns;
        Control velocity = add(Kind.BUTTON, l, t, l + width, b);
        velocity.style = Style.VELOCITY;
        velocity.label = "Velocity";
        velocity.detail = BronzeModuleSettings.VELOCITY_MODES[Math.max(0, Math.min(4, p.optInt("velocityMode", 4)))];
        velocity.points = BronzeModuleSettings.intArray(p.optJSONArray("velocityCurve"), 0);
        velocity.inputs = BronzeModuleSettings.velocityInputs(p, "velocityInputs");
        velocity.tap = () -> openPerformance(1);
        float x = l + width + spacing;
        if (glide) {
            surface(PANEL, PANEL, 0x33ffffff, 3, x, t, x + width, b);
            float inset = (compact ? 3 : 8) * d, dialColumn = (compact ? 52 : 88) * d, gap = 2 * d;
            float bl = x + inset, br = x + width - inset - dialColumn - 3 * d, bt = t + inset, bb = b - inset;
            float half = (bb - bt - gap) / 2, colWidth = (br - bl - gap) / 2;
            boolean sync = p.optBoolean("glideSync"), portamento = p.optBoolean("portamento");
            float fontSize = compact ? 9 : 11;
            button("Sync", sync ? BronzePlayerView.GREEN : BronzePlayerView.RED, false, fontSize, bl, bt, bl + colWidth, bt + half,
                () -> edit("performance", v -> v.put("glideSync", !v.optBoolean("glideSync"))));
            button(portamento ? "Portamento" : "Auto", portamento ? BronzePlayerView.GREEN : BronzePlayerView.GREY, false, fontSize,
                bl + colWidth + gap, bt, br, bt + half, () -> edit("performance", v -> {
                    boolean next = !v.optBoolean("portamento");
                    v.put("portamento", next).put("mode", next ? 1 : 0);
                }));
            button("Settings", BronzePlayerView.GREY, false, fontSize, bl, bt + half + gap, bl + colWidth, bb, () -> openPerformance(3));
            // Amp (antigo No Sens): o toque abre a tela do amplificador (curva e %). 0% = o antigo No Sens.
            button("Amp", BronzePlayerView.YELLOW, false, fontSize, bl + colWidth + gap, bt + half + gap, br, bb, () -> openPerformance(4));
            double time = BronzeModuleSettings.glideTime(p, deck.tempo);
            float dl = br + 3 * d;
            Control dial = card(portamento ? "Portamento" : "Glide", BronzeModuleSettings.format("%.0f ms", time), time / 5000, CYAN, 0,
                dl, bt, dl + dialColumn, bb, n -> edit("performance", v -> v.put("glideMs", clamp01(n) * 5000)));
            dial.enabled = !sync;
            x += width + spacing;
        }
        buildModulationCard(p, x, t, r, b, true);
    }

    // MARK: tone (BronzeNativeToneEditor)

    private void buildTone(float l, float t, float r, float b) {
        RectF area = effectSurface(CYAN, 0x12343d, l, t, r, b);
        JSONObject tone = view("tone");
        float spacing = 6 * d, tabHeight = 28 * d;
        float half = (area.width() - 5 * d) / 2;
        Control a = styled(Style.TAB, "Velocity", area.left, area.top, area.left + half, area.top + tabHeight, () -> { toneTab = 0; rebuild(); });
        a.palette = BronzePlayerView.PURPLE; a.selected = toneTab == 0; a.size = 10;
        Control e = styled(Style.TAB, "Env-Filter", area.right - half, area.top, area.right, area.top + tabHeight, () -> { toneTab = 1; rebuild(); });
        e.palette = BronzePlayerView.CYAN; e.selected = toneTab == 1; e.size = 10;
        float y = area.top + tabHeight + spacing;
        if (toneTab == 1) {
            String[] types = {"Lowpass 2", "Lowpass 4", "Highpass 2", "Highpass 4"};
            float width = (area.width() - 4 * 4 * d) / 5;
            for (int i = 0; i < 4; i++) {
                int type = i;
                float x = area.left + i * (width + 4 * d);
                button(types[i], tone.optInt("type") == i ? BronzePlayerView.GREEN : BronzePlayerView.GREY, tone.optInt("type") == i, 11,
                    x, y, x + width, y + 28 * d, () -> edit("tone", v -> v.put("type", type)));
            }
            boolean env = tone.optBoolean("envelopeEnabled");
            button(env ? "ON" : "OFF", env ? BronzePlayerView.GREEN : BronzePlayerView.RED, false, 12, area.right - width, y, area.right, y + 28 * d,
                () -> edit("tone", v -> v.put("envelopeEnabled", !v.optBoolean("envelopeEnabled"))));
            y += 28 * d + spacing;
            int[] params = {0, 2, 3, 4, 5, 6};
            float cardWidth = (area.width() - 5 * 3 * d) / 6;
            for (int i = 0; i < params.length; i++) {
                int parameter = params[i];
                BronzeModuleSettings.Param p = BronzeModuleSettings.TONE[parameter];
                double value = BronzeModuleSettings.toneValue(tone, parameter);
                float x = area.left + i * (cardWidth + 3 * d);
                card(p.name, p.text(value), p.normalized(value), i == 0 ? CYAN : PURPLE, 0, x, y, x + cardWidth, area.bottom,
                    n -> edit("tone", v -> v.getJSONArray("values").put(parameter, p.value(n))));
            }
            return;
        }
        int mode = BronzeModuleSettings.velocityMode(tone, "velocity");
        float width = (area.width() - 4 * 5 * d) / 5;
        for (int i = 0; i < 5; i++) {
            int index = i;
            float x = area.left + i * (width + 5 * d);
            button(BronzeModuleSettings.VELOCITY_MODES[i], BronzePlayerView.PURPLE, mode == i, 11, x, y, x + width, y + 30 * d,
                () -> edit("tone", v -> {
                    v.put("velocityMode", index);
                    int fixed = v.optInt("velocityFixedValue", 127);
                    int[] curve = index < 3 ? BronzeModuleSettings.VELOCITY_CURVES[index]
                        : index == 3 ? new int[]{fixed, fixed, fixed, fixed, fixed}
                        : v.has("velocityUserCurve") ? BronzeModuleSettings.intArray(v.getJSONArray("velocityUserCurve"), 0) : BronzeModuleSettings.VELOCITY_CURVES[1];
                    v.put("velocity", BronzeModuleSettings.ints(curve));
                    userInputs(v, index);
                }));
        }
        y += 30 * d + spacing;
        float graphBottom = mode == 3 ? area.bottom - 28 * d - spacing : area.bottom;
        float column = Math.min(150 * d, area.width() * 0.3f);
        Control curve = add(Kind.CURVE, area.left, y, area.right - column - 8 * d, graphBottom);
        curve.points = BronzeModuleSettings.intArray(tone.optJSONArray("velocity"), 127);
        curve.inputs = BronzeModuleSettings.velocityInputs(tone, "velocityInputs");
        curve.set = packed -> edit("tone", v -> moveCurvePoint(v, "velocity", (int) packed));
        boolean on = tone.optBoolean("velocityEnabled", true);
        BronzeModuleSettings.Param cutoff = BronzeModuleSettings.TONE[BronzeModuleSettings.CUTOFF];
        double hz = tone.optDouble("velocityCutoffHz", 100);
        float cl = area.right - column;
        card("Cutoff", cutoff.text(hz), cutoff.normalized(hz), CYAN, 0, cl, y, area.right, graphBottom - 35 * d,
            n -> edit("tone", v -> { v.put("velocityCutoffHz", cutoff.value(n)); if (!v.has("velocityEnabled")) v.put("velocityEnabled", true); }));
        button(on ? "ON" : "OFF", on ? BronzePlayerView.GREEN : BronzePlayerView.RED, false, 12, cl, graphBottom - 30 * d, area.right, graphBottom,
            () -> edit("tone", v -> v.put("velocityEnabled", !v.optBoolean("velocityEnabled", true))));
        if (mode == 3) {
            int fixed = curve.points[0];
            fixedSlider(fixed, area.left, area.bottom - 28 * d, area.right, area.bottom,
                n -> edit("tone", v -> { int value = (int) Math.round(clamp01(n) * 127); v.put("velocityFixedValue", value); v.put("velocity", BronzeModuleSettings.ints(value, value, value, value, value)); }));
        }
    }

    /** Only User mode keeps its own point positions; the presets use the fixed grid. */
    private static void userInputs(JSONObject v, int mode) throws org.json.JSONException {
        if (mode == 4 && v.has("velocityUserInputs")) v.put("velocityInputs", new JSONArray(v.getJSONArray("velocityUserInputs").toString()));
        else v.remove("velocityInputs");
    }

    /** A dragged point (packed: point, position, height) turns the curve into User with free positions. */
    private static void moveCurvePoint(JSONObject v, String key, int packed) throws org.json.JSONException {
        int point = packed >> 16, input = (packed >> 8) & 0xff, value = packed & 0xff;
        JSONArray points = v.getJSONArray(key);
        points.put(point, value);
        v.put("velocityMode", 4);
        v.put("velocityUserCurve", new JSONArray(points.toString()));
        int[] inputs = BronzeModuleSettings.movingInput(BronzeModuleSettings.velocityInputs(v, "velocityInputs"), point, input);
        v.put("velocityInputs", BronzeModuleSettings.ints(inputs));
        v.put("velocityUserInputs", BronzeModuleSettings.ints(inputs));
    }

    private void fixedSlider(int value, float l, float t, float r, float b, DoubleConsumer set) {
        float labelWidth = 92 * d;
        label("Fixed: " + value, 12, 0xffffffff, true, l, t, l + labelWidth, b);
        slider(value / 127.0, PURPLE, l + labelWidth, t, r, b, set);
    }

    // MARK: performance page (BronzeNativePerformanceEditor)

    private void buildPerformance(float l, float t, float r, float b) {
        JSONObject p = deck.page(module, "performance");
        if (performanceSection == 1) { buildVelocity(p, l, t, r, b); return; }
        if (performanceSection == 4) { buildAmpCurve(p, l, t, r, b); return; }
        if (performanceSection == 3) {
            RectF area = effectSurface(CYAN, 0x12343d, l, t, r, b);
            boolean gate = p.optBoolean("glideVelocityGate"), inverted = p.optBoolean("glideVelocityInverted");
            int threshold = p.optInt("glideVelocityThreshold", 64);
            float y = area.top, half = (area.width() - 8 * d) / 2;
            button(gate ? "ON" : "OFF", gate ? BronzePlayerView.GREEN : BronzePlayerView.RED, false, 12, area.left, y, area.left + half, y + 32 * d,
                () -> edit("performance", v -> v.put("glideVelocityGate", !v.optBoolean("glideVelocityGate"))));
            button("Inverter", inverted ? BronzePlayerView.GREEN : BronzePlayerView.GREY, inverted, 12, area.right - half, y, area.right, y + 32 * d,
                () -> edit("performance", v -> v.put("glideVelocityInverted", !v.optBoolean("glideVelocityInverted"))));
            y += 40 * d;
            float barBottom = area.bottom - 3 * 26 * d;
            float split = area.left + area.width() * threshold / 127f;
            float opacity = gate ? 1 : 0.4f;
            surface(withAlpha(inverted ? RED : GREEN, 0.7f * opacity), withAlpha(inverted ? RED : GREEN, 0.7f * opacity), 0, 0, area.left, y, split, barBottom);
            surface(withAlpha(inverted ? GREEN : RED, 0.7f * opacity), withAlpha(inverted ? GREEN : RED, 0.7f * opacity), 0, 0, split, y, area.right, barBottom);
            surface(0xffffffff, 0xffffffff, 0, 0, split - d, y, split + d, barBottom);
            y = barBottom;
            label("0", 10, 0xffffffff, true, area.left, y, area.left + 40 * d, y + 20 * d);
            label("127", 10, 0xffffffff, false, area.right - 40 * d, y, area.right, y + 20 * d);
            y += 22 * d;
            label("Limite de velocity", 12, 0xffffffff, true, area.left, y, area.left + 170 * d, y + 26 * d);
            slider(threshold / 127.0, ORANGE, area.left + 175 * d, y, area.right - 42 * d, y + 26 * d,
                n -> edit("performance", v -> v.put("glideVelocityThreshold", (int) Math.round(clamp01(n) * 127))));
            label(String.valueOf(threshold), 16, 0xffffffff, false, area.right - 40 * d, y, area.right, y + 26 * d);
            y += 28 * d;
            String note = !gate ? "Desligado: o Glide atua em todas as notas."
                : inverted ? "Notas com velocity abaixo de " + threshold + " tocam sem Glide."
                : "Notas com velocity " + threshold + " ou mais tocam sem Glide.";
            label(note, 11, 0xffffffff, true, area.left, y, area.right, area.bottom);
            return;
        }
        // Section 2: modulation mode, rate and intensity.
        float inset = 8 * d, spacing = 14 * d;
        float left = l + inset, top = t + inset, bottom = b - inset;
        int[] modes = module == BronzeDeck.ORGAN ? new int[]{4, 2, 3} : new int[]{0, 1, 2, 3};
        float column = (r - l - 2 * inset - 2 * spacing) / 3;
        float rowHeight = Math.min(44 * d, (bottom - top - (modes.length - 1) * 4 * d) / modes.length);
        int current = p.optInt("modulationMode");
        for (int i = 0; i < modes.length; i++) {
            int mode = modes[i];
            float y = top + i * (rowHeight + 4 * d);
            button(BronzeModuleSettings.MODULATION_MODES[mode], current == mode ? BronzePlayerView.GREEN : BronzePlayerView.GREY, current == mode, 12,
                left, y, left + column, y + rowHeight, () -> edit("performance", v -> v.put("modulationMode", mode)));
        }
        BronzeModuleSettings.Param rate = new BronzeModuleSettings.Param("Rate", 0.1, 20, 6.85, BronzeModuleSettings.Unit.HERTZ);
        BronzeModuleSettings.Param intensity = new BronzeModuleSettings.Param("Intensity", 0, 1, 1, BronzeModuleSettings.Unit.PERCENT);
        double rateValue = p.optDouble("modulationRate", 6.85), intensityValue = p.optDouble("modulationIntensity", 1);
        float x = left + column + spacing;
        card("Rate", rate.text(rateValue), rate.normalized(rateValue), BRONZE_LIGHT, 0, x, top, x + column, bottom,
            n -> edit("performance", v -> v.put("modulationRate", rate.value(n))));
        x += column + spacing;
        card("Intensity", intensity.text(intensityValue), intensity.normalized(intensityValue), BRONZE_LIGHT, 0, x, top, x + column, bottom,
            n -> edit("performance", v -> v.put("modulationIntensity", intensity.value(n))));
    }

    private void buildVelocity(JSONObject p, float l, float t, float r, float b) {
        int mode = BronzeModuleSettings.velocityMode(p, "velocityCurve");
        float width = (r - l - 4 * 5 * d) / 5;
        for (int i = 0; i < 5; i++) {
            int index = i;
            float x = l + i * (width + 5 * d);
            button(BronzeModuleSettings.VELOCITY_MODES[i], BronzePlayerView.PURPLE, mode == i, 11, x, t, x + width, t + 30 * d,
                () -> edit("performance", v -> {
                    v.put("velocityMode", index);
                    int fixed = v.optInt("velocityFixedValue", 100);
                    int[] curve = index < 3 ? BronzeModuleSettings.VELOCITY_CURVES[index]
                        : index == 3 ? new int[]{fixed, fixed, fixed, fixed, fixed}
                        : v.has("velocityUserCurve") ? BronzeModuleSettings.intArray(v.getJSONArray("velocityUserCurve"), 0) : BronzeModuleSettings.VELOCITY_CURVES[1];
                    v.put("velocityCurve", BronzeModuleSettings.ints(curve));
                    userInputs(v, index);
                }));
        }
        float y = t + 35 * d;
        float graphBottom = mode == 3 ? b - 35 * d : b;
        float column = (r - l) * 0.18f;
        Control curve = add(Kind.CURVE, l, y, r - column - 8 * d, graphBottom);
        curve.points = BronzeModuleSettings.intArray(p.optJSONArray("velocityCurve"), 0);
        curve.inputs = BronzeModuleSettings.velocityInputs(p, "velocityInputs");
        curve.ceiling = p.optInt("velocityCeiling", 127);
        curve.set = packed -> edit("performance", v -> moveCurvePoint(v, "velocityCurve", (int) packed));
        float cl = r - column, middle = (y + graphBottom) / 2;
        label("Limitador", 12, 0xffffffff, false, cl, middle - 46 * d, r, middle - 20 * d);
        int ceiling = p.optInt("velocityCeiling", 127);
        slider((ceiling - 1) / 126.0, PURPLE, cl, middle - 16 * d, r, middle + 16 * d,
            n -> edit("performance", v -> v.put("velocityCeiling", 1 + (int) Math.round(clamp01(n) * 126))));
        label(String.valueOf(ceiling), 16, 0xffffffff, false, cl, middle + 20 * d, r, middle + 46 * d);
        if (mode == 3) {
            fixedSlider(curve.points[0], l, b - 30 * d, r, b,
                n -> edit("performance", v -> { int value = (int) Math.round(clamp01(n) * 127); v.put("velocityFixedValue", value); v.put("velocityCurve", BronzeModuleSettings.ints(value, value, value, value, value)); }));
        }
    }

    /**
     * Tela do No Sens: curva do amplificador (Soft/Middle/Hard/Fixed/User, campos amp* como no iOS)
     * e a % dele, que vale com o No Sens desligado.
     */
    private void buildAmpCurve(JSONObject p, float l, float t, float r, float b) {
        int[] points = p.has("ampCurve") ? BronzeModuleSettings.intArray(p.optJSONArray("ampCurve"), 0) : BronzeModuleSettings.VELOCITY_CURVES[1].clone();
        int mode = p.has("ampMode") ? p.optInt("ampMode", 1) : -1;
        if (mode < 0) {
            mode = 4;
            for (int i = 0; i < 3; i++) if (java.util.Arrays.equals(points, BronzeModuleSettings.VELOCITY_CURVES[i])) mode = i;
            boolean flat = true; for (int point : points) if (point != points[0]) flat = false;
            if (mode == 4 && flat) mode = 3;
        }
        float width = (r - l - 4 * 5 * d) / 5;
        for (int i = 0; i < 5; i++) {
            int index = i;
            float x = l + i * (width + 5 * d);
            button(BronzeModuleSettings.VELOCITY_MODES[i], BronzePlayerView.YELLOW, mode == i, 11, x, t, x + width, t + 30 * d,
                () -> edit("performance", v -> {
                    v.put("ampMode", index);
                    int fixed = v.optInt("ampFixedValue", 100);
                    int[] curve = index < 3 ? BronzeModuleSettings.VELOCITY_CURVES[index]
                        : index == 3 ? new int[]{fixed, fixed, fixed, fixed, fixed}
                        : v.has("ampUserCurve") ? BronzeModuleSettings.intArray(v.getJSONArray("ampUserCurve"), 0) : BronzeModuleSettings.VELOCITY_CURVES[1];
                    if (java.util.Arrays.equals(curve, BronzeModuleSettings.VELOCITY_CURVES[1])) v.remove("ampCurve");
                    else v.put("ampCurve", BronzeModuleSettings.ints(curve));
                    if (index == 4 && v.has("ampUserInputs")) v.put("ampInputs", new JSONArray(v.getJSONArray("ampUserInputs").toString()));
                    else v.remove("ampInputs");
                }));
        }
        float y = t + 35 * d;
        float graphBottom = mode == 3 ? b - 35 * d : b;
        float column = (r - l) * 0.18f;
        Control curve = add(Kind.CURVE, l, y, r - column - 8 * d, graphBottom);
        curve.points = points;
        curve.inputs = BronzeModuleSettings.velocityInputs(p, "ampInputs");
        curve.set = packed -> edit("performance", v -> {
            int point = (int) packed >> 16, input = ((int) packed >> 8) & 0xff, value = (int) packed & 0xff;
            int[] next = v.has("ampCurve") ? BronzeModuleSettings.intArray(v.getJSONArray("ampCurve"), 0) : BronzeModuleSettings.VELOCITY_CURVES[1].clone();
            next[point] = value;
            v.put("ampCurve", BronzeModuleSettings.ints(next)).put("ampMode", 4).put("ampUserCurve", BronzeModuleSettings.ints(next));
            int[] inputs = BronzeModuleSettings.movingInput(BronzeModuleSettings.velocityInputs(v, "ampInputs"), point, input);
            v.put("ampInputs", BronzeModuleSettings.ints(inputs)).put("ampUserInputs", BronzeModuleSettings.ints(inputs));
        });
        float cl = r - column, middle = (y + graphBottom) / 2;
        int depth = BronzeModuleSettings.ampDepth(p);
        label("Amplificador", 12, 0xffffffff, false, cl, middle - 46 * d, r, middle - 20 * d);
        slider(depth / 100.0, YELLOW, cl, middle - 16 * d, r, middle + 16 * d,
            n -> edit("performance", v -> BronzeModuleSettings.setAmpDepth(v, Math.round(clamp01(n) * 100))));
        label(depth + "%", 16, 0xffffffff, false, cl, middle + 20 * d, r, middle + 46 * d);
        label(depth == 0 ? "Volume igual em qualquer toque" : "Volume segue o velocity", 9, 0xffffffff, false,
            cl, middle + 48 * d, r, middle + 64 * d);
        if (mode == 3) {
            fixedSlider(points[0], l, b - 30 * d, r, b,
                n -> edit("performance", v -> { int value = (int) Math.round(clamp01(n) * 127); v.put("ampFixedValue", value); v.put("ampCurve", BronzeModuleSettings.ints(value, value, value, value, value)); }));
        }
    }

    // MARK: equalizer (BronzeNativeEqualizerEditor)

    private void buildEqualizer(float l, float t, float r, float b) {
        RectF area = effectSurface(CYAN, 0x12343d, l, t, r, b);
        boolean small = area.height() < 270 * d;
        float readouts = (small ? 68 : 94) * d;
        add(Kind.EQPAD, area.left, area.top, area.right, area.bottom - readouts - 6 * d);
        JSONArray bands = view("equalizer").optJSONArray("bands");
        float spacing = 2 * d, width = (area.width() - 4 * spacing) / 5, top = area.bottom - readouts;
        for (int i = 0; i < 5; i++) {
            JSONObject band = bands.optJSONObject(i);
            int index = i;
            float x = area.left + i * (width + spacing), right = x + width;
            Control panel = add(Kind.SURFACE, x, top, right, area.bottom);
            panel.fill = FIELD; panel.fillEnd = FIELD; panel.size = 5; panel.border = selectedBand == i ? 0xd9ffffff : 0;
            float inset = 5 * d, line = (small ? 10 : 12) * d;
            label(String.valueOf(i + 1), small ? 13 : 18, BRONZE_LIGHT, true, x + inset, top + inset, x + inset + 18 * d, top + inset + 2 * line);
            label(BronzeModuleSettings.bandText(band, 0), small ? 8 : 10, 0xffffffff, true, x + inset + 20 * d, top + inset, right - inset, top + inset + line);
            label(BronzeModuleSettings.bandIsCut(band) ? "—" : BronzeModuleSettings.bandText(band, 1), small ? 8 : 10, 0xffffffff, true,
                x + inset + 20 * d, top + inset + line, right - inset, top + inset + 2 * line);
            boolean edge = i == 0 || i == 4;
            float typeHeight = (small ? 20 : 26) * d;
            float qBottom = edge ? area.bottom - inset - typeHeight - 2 * d : area.bottom - inset;
            float qTop = qBottom - (small ? 18 : 22) * d;
            boolean cut = BronzeModuleSettings.bandIsCut(band);
            float slopeWidth = cut ? 52 * d : 0;
            label("Q", 8, 0xffffffff, true, x + inset, qTop, x + inset + 10 * d, qBottom);
            slider(BronzeModuleSettings.bandNormalized(band, 2), BAND_COLORS[i], x + inset + 11 * d, qTop, right - inset - 28 * d - slopeWidth, qBottom,
                n -> { selectedBand = index; editBand(index, v -> BronzeModuleSettings.setBandNormalized(v, 2, n)); });
            label(BronzeModuleSettings.bandText(band, 2), 9, 0xffffffff, false, right - inset - 27 * d - slopeWidth, qTop, right - inset - slopeWidth, qBottom);
            if (cut) {
                button(BronzeModuleSettings.cutSlope(band.optInt("cutStages", 1)), BronzePlayerView.GREY, false, 8,
                    right - inset - slopeWidth + 2 * d, qTop, right - inset, qBottom, () -> host.chooseCutSlope(module, index));
            }
            if (edge) {
                int[] types = {2, i == 0 ? 0 : 4, i == 0 ? 1 : 3};
                float typeWidth = (width - 2 * inset - 4 * d) / 3, y = area.bottom - inset - typeHeight;
                for (int k = 0; k < 3; k++) {
                    int type = types[k];
                    String title = type == 2 ? "Band" : (type == 0 || type == 4) ? (i == 0 ? "Low Cut" : "High Cut") : "Shelf";
                    float bx = x + inset + k * (typeWidth + 2 * d);
                    boolean on = band.optInt("type") == type;
                    button(title, on ? BronzePlayerView.GREEN : BronzePlayerView.GREY, on, small ? 7 : 9, bx, y, bx + typeWidth, y + typeHeight,
                        () -> { selectedBand = index; editBand(index, v -> v.put("type", type)); });
                }
            }
        }
    }

    // MARK: processors (BronzeNativeProcessorEditor)

    private void buildProcessor(float l, float t, float r, float b) {
        String kind = processorKind();
        boolean chorus = kind.equals("chorus");
        RectF area = effectSurface(chorus ? PURPLE : 0, chorus ? 0x291d41 : 0x403629, l, t, r, b);
        JSONObject settings = view("soundEffects").optJSONObject(kind);
        JSONArray values = settings.optJSONArray("values");
        BronzeModuleSettings.Param[] params = BronzeModuleSettings.processor(kind);
        float left = area.left;
        if (kind.equals("compressor")) {
            float panel = Math.min(180 * d, area.width() * 0.22f);
            surface(0xff4a4650, 0xff17151a, 0, 24, left, area.top, left + panel, area.bottom);
            label("Ratio", 14, 0xffffffff, false, left, area.top + 6 * d, left + panel, area.top + 28 * d);
            float middle = area.centerY();
            surface(0xff142431, 0xff142431, 0, 18, left + 10 * d, middle - 24 * d, left + panel - 10 * d, middle + 24 * d);
            label(BronzeModuleSettings.format("%.1f:1", values.optDouble(1, 4)), 26, 0xffffffff, false, left + 14 * d, middle - 22 * d, left + panel - 14 * d, middle + 22 * d);
            surface(ORANGE, ORANGE, 0, 1.5f, left + panel / 2 - 32 * d, area.bottom - 14 * d, left + panel / 2 + 33 * d, area.bottom - 11 * d);
            left += panel + 10 * d;
        }
        int[][] rows = kind.equals("compressor") ? new int[][]{{0, 1, 4}, {2, 3, 5}} : new int[][]{{0, 1, 2}};
        int[] colors = kind.equals("compressor") ? new int[]{PINK, ORANGE, CYAN, PURPLE, GREEN, YELLOW} : new int[]{PINK, YELLOW, PURPLE};
        float spacing = 2 * d, rowHeight = (area.height() - (rows.length - 1) * spacing) / rows.length;
        for (int row = 0; row < rows.length; row++) {
            float width = (area.right - left - 2 * spacing) / 3, top = area.top + row * (rowHeight + spacing);
            for (int column = 0; column < 3; column++) {
                int index = rows[row][column];
                BronzeModuleSettings.Param p = params[index];
                double value = values.optDouble(index, p.initial);
                float x = left + column * (width + spacing);
                boolean vinyl = kind.equals("vibes") && index == 2;
                float bottom = vinyl ? top + rowHeight - 29 * d : top + rowHeight;
                card(vinyl ? "Noise" : p.name, p.text(value), p.normalized(value), colors[index], 0, x, top, x + width, bottom,
                    n -> editProcessor(kind, v -> v.getJSONArray("values").put(index, p.value(n))));
                if (vinyl) {
                    boolean on = settings.optBoolean("vinylEnabled", true);
                    button(on ? "ON" : "OFF", on ? BronzePlayerView.GREEN : BronzePlayerView.RED, false, 12, x, bottom + 3 * d, x + width, top + rowHeight,
                        () -> editProcessor(kind, v -> v.put("vinylEnabled", !v.optBoolean("vinylEnabled", true))));
                }
            }
        }
    }

    // MARK: reverb and delay

    private void buildReverb(float l, float t, float r, float b) {
        JSONObject reverb = view("reverb");
        float rowHeight = ((b - t) < 250 * d ? 30 : 44) * d, spacing = 6 * d;
        int spaces = BronzeModuleSettings.REVERB_NAMES.length;
        float width = (r - l - (spaces - 1) * spacing) / spaces;
        int impulse = reverb.optInt("impulse");
        for (int i = 0; i < spaces; i++) {
            int index = i;
            float x = l + i * (width + spacing);
            button(BronzeModuleSettings.REVERB_NAMES[i], impulse == i ? BronzePlayerView.GREEN : BronzePlayerView.GREY, impulse == i, 12,
                x, t, x + width, t + rowHeight, () -> edit("reverb", v -> {
                    JSONArray mixes = v.getJSONArray("mixes");
                    mixes.put(index, BronzeModuleSettings.reverbMix(v));
                    v.put("impulse", index);
                }));
        }
        RectF area = effectSurface(BLUE, 0x1b3769, l, t + rowHeight + spacing, r, b);
        label("Convolution", 10, MINT, false, area.right - 90 * d, area.top, area.right, area.top + 14 * d);
        double mix = BronzeModuleSettings.reverbMix(reverb);
        // O Shimmer tem um cartão a mais: Mod, a ondulação do sinal do reverb.
        boolean shimmer = impulse == BronzeModuleSettings.REVERB_SHIMMER;
        int cards = shimmer ? 3 : 2;
        float cell = (area.right - area.left - (cards - 1) * 2 * d) / cards;
        card("Mix", BronzeModuleSettings.format("%.0f%%", mix * 100), mix, GREEN, 0, area.left, area.top + 18 * d, area.left + cell, area.bottom,
            n -> edit("reverb", v -> v.getJSONArray("mixes").put(v.getInt("impulse"), clamp01(n))));
        if (shimmer) {
            double mod = BronzeModuleSettings.reverbMod(reverb);
            float x = area.left + cell + 2 * d;
            card("Mod", mod <= 0 ? "Off" : BronzeModuleSettings.format("%.0f%%", mod * 100), mod, GREEN, 0, x, area.top + 18 * d, x + cell, area.bottom,
                n -> edit("reverb", v -> {
                    double value = clamp01(n);
                    if (value <= 0) v.remove("modulation"); else v.put("modulation", value);
                }));
        }
        // Low Cut: passa-altas do reverb, 20 Hz (Off) a 1 kHz em escala logarítmica.
        double lowCut = BronzeModuleSettings.reverbLowCut(reverb);
        double span = Math.log(BronzeModuleSettings.REVERB_LOW_CUT_MAX / BronzeModuleSettings.REVERB_LOW_CUT_MIN);
        String lowCutText = lowCut <= 20.5 ? "Off" : lowCut >= 1000 ? "1.0 kHz" : BronzeModuleSettings.format("%.0f Hz", lowCut);
        card("Low Cut", lowCutText, Math.log(lowCut / BronzeModuleSettings.REVERB_LOW_CUT_MIN) / span, GREEN, 0,
            area.right - cell, area.top + 18 * d, area.right, area.bottom,
            n -> edit("reverb", v -> {
                double hz = BronzeModuleSettings.REVERB_LOW_CUT_MIN * Math.exp(clamp01(n) * span);
                if (hz <= 20.5) v.remove("lowCutHz"); else v.put("lowCutHz", Math.round(hz));
            }));
    }

    private void buildDelay(float l, float t, float r, float b) {
        JSONObject delay = view("delay");
        boolean sync = delay.optBoolean("sync");
        boolean small = (b - t) < 250 * d;
        float rowHeight = (small ? 30 : 46) * d, spacing = 5 * d;
        int count = BronzeModuleSettings.DELAY_DIVISIONS.length + 1;
        float width = (r - l - (count - 1) * spacing) / count;
        int division = delay.optInt("division", 2);
        for (int i = 0; i < count - 1; i++) {
            int index = i;
            float x = l + i * (width + spacing);
            button(BronzeModuleSettings.DELAY_DIVISIONS[i], division == i ? BronzePlayerView.GREEN : BronzePlayerView.GREY, division == i, 12,
                x, t, x + width, t + rowHeight, () -> edit("delay", v -> v.put("division", index)));
        }
        button("Sync", sync ? BronzePlayerView.GREEN : BronzePlayerView.GREY, sync, 12, r - width, t, r, t + rowHeight,
            () -> { lastDelayTap = -1; edit("delay", v -> v.put("sync", !v.optBoolean("sync"))); });
        RectF area = effectSurface(0, 0x642f08, l, t + rowHeight + 6 * d, r, b);
        float column = Math.max(80 * d, area.width() * 0.29f - 20 * d);
        float readout = (small ? 26 : 44) * d;
        Control tap = styled(Style.RESET, "Tap", area.left, area.top, area.left + column, area.bottom - readout - 6 * d, this::tapDelay);
        tap.enabled = !sync;
        surface(0xff060d11, 0xff060d11, 0, 7, area.left, area.bottom - readout, area.left + column, area.bottom);
        String time = sync ? BronzeModuleSettings.format("%.0f BPM", deck.tempo) : BronzeModuleSettings.format("%.0f ms", delay.optDouble("milliseconds", 500));
        label(time, small ? 16 : 23, BRONZE_LIGHT, false, area.left, area.bottom - readout, area.left + column, area.bottom);
        float x = area.left + column + 12 * d, cardWidth = (area.right - x - 4 * d) / 3;
        double feedback = delay.optDouble("feedback", 0.35), mix = delay.optDouble("mix", 0.25), ms = delay.optDouble("milliseconds", 500);
        card("Feedback", BronzeModuleSettings.format("%.0f%%", feedback * 100), feedback / 0.95, PINK, 0, x, area.top, x + cardWidth, area.bottom,
            n -> edit("delay", v -> v.put("feedback", clamp01(n) * 0.95)));
        x += cardWidth + 2 * d;
        card("Mix", BronzeModuleSettings.format("%.0f%%", mix * 100), mix, YELLOW, 0, x, area.top, x + cardWidth, area.bottom,
            n -> edit("delay", v -> v.put("mix", clamp01(n))));
        x += cardWidth + 2 * d;
        Control time2 = card("Delay", sync ? BronzeModuleSettings.format("%.0f BPM", deck.tempo) : BronzeModuleSettings.milliseconds(ms),
            Math.log(ms) / Math.log(2000), PURPLE, 0, x, area.top, area.right, area.bottom,
            n -> edit("delay", v -> { if (!v.optBoolean("sync")) v.put("milliseconds", Math.max(1, Math.min(2000, Math.pow(2000, clamp01(n))))); }));
        time2.enabled = !sync;
    }

    /** BronzeDelayTap: two taps between 1 ms and 2 s set the delay time. */
    private void tapDelay() {
        double now = SystemClock.uptimeMillis();
        double previous = lastDelayTap;
        lastDelayTap = now;
        if (previous < 0) return;
        double interval = now - previous;
        if (interval < 1 || interval > 2000) return;
        long value = Math.round(interval);
        edit("delay", v -> v.put("milliseconds", (double) value));
    }

    // MARK: arpeggiator and pulse

    private void buildArpeggiator(float l, float t, float r, float b) {
        RectF area = effectSurface(PINK, 0x38212f, l, t, r, b);
        JSONObject arp = view("arpeggiator");
        boolean small = area.height() < 240 * d, sync = arp.optBoolean("sync", true);
        float spacing = 3 * d, modeHeight = (small ? 24 : 36) * d, divisionHeight = (small ? 44 : 72) * d;
        String[] modes = {"Up", "Down", "Up/Down", "Ordem", "Random"};
        float width = (area.width() - 4 * spacing) / 5, y = area.top;
        int mode = arp.optInt("mode");
        for (int i = 0; i < 5; i++) {
            int value = i;
            float x = area.left + i * (width + spacing);
            button(modes[i], mode == i ? BronzePlayerView.GREEN : BronzePlayerView.DARK, mode == i, 10, x, y, x + width, y + modeHeight,
                () -> edit("arpeggiator", v -> v.put("mode", value)));
        }
        y += modeHeight + 4 * d;
        if (sync) {
            divisionGrid(arp.optInt("division", 2), area.left, y, area.right, y + divisionHeight, 10,
                index -> edit("arpeggiator", v -> v.put("division", index)),
                () -> edit("arpeggiator", v -> v.put("sync", false)));
        } else {
            double rate = arp.optDouble("rateMs", 125);
            card("Rate", BronzeModuleSettings.format("%.0f ms", rate), (rate - 20) / 1980, PINK, 0, area.left, y, area.right - 88 * d, y + divisionHeight,
                n -> edit("arpeggiator", v -> v.put("rateMs", 20 + clamp01(n) * 1980)));
            button("Sync", BronzePlayerView.GREY, false, 12, area.right - 80 * d, y, area.right, y + divisionHeight,
                () -> edit("arpeggiator", v -> v.put("sync", true)));
        }
        y += divisionHeight + 4 * d;
        float dot = (area.width() - 15 * spacing) / 16;
        for (int i = 0; i < 16; i++) {
            float x = area.left + i * (dot + spacing);
            surface(withAlpha(PURPLE, 0.3f), withAlpha(PURPLE, 0.3f), 0, 1.5f, x, y + 3 * d, x + dot, y + 6 * d);
        }
        y += 10 * d;
        float bottom = area.bottom, gap = 2 * d;
        float octaves = area.width() * 0.30f, fader = area.width() * 0.34f, cards = (area.width() - octaves - fader - 3 * gap) / 2;
        float x = area.left;
        surface(0xff170f1e, 0xff170f1e, withAlpha(PURPLE, 0.6f), 4, x, y, x + octaves, bottom);
        label("Oitavas", 10, 0xffffffff, false, x, y + 4 * d, x + octaves, y + 20 * d);
        int count = arp.optInt("octaves", 1);
        float ow = (octaves - 10 * d - 12 * d) / 4, oy = y + 24 * d;
        for (int i = 1; i <= 4; i++) {
            int value = i;
            float bx = x + 5 * d + (i - 1) * (ow + 4 * d);
            button(String.valueOf(i), count == i ? BronzePlayerView.GREEN : BronzePlayerView.DARK, count == i, 12, bx, oy, bx + ow, bottom - 5 * d,
                () -> edit("arpeggiator", v -> v.put("octaves", value)));
        }
        x += octaves + gap;
        double gate = arp.optDouble("gate", 0.72), swing = arp.optDouble("swing", 0);
        card("Gate", BronzeModuleSettings.format("%.0f%%", gate * 100), (gate - 0.1) / 0.9, GREEN, GREEN, x, y, x + cards, bottom,
            n -> edit("arpeggiator", v -> v.put("gate", 0.1 + clamp01(n) * 0.9)));
        x += cards + gap;
        card("Swing", BronzeModuleSettings.format("%.0f%%", swing * 100), swing / 0.75, CYAN, CYAN, x, y, x + cards, bottom,
            n -> edit("arpeggiator", v -> v.put("swing", clamp01(n) * 0.75)));
        x += cards + gap;
        surface(0x66000000, 0x66000000, 0, 4, x, y, area.right, bottom);
        boolean auto = arp.optBoolean("autoFaderEnabled"), half = arp.optBoolean("autoFaderHalf");
        float faderWidth = (small ? 28 : 42) * d, inner = area.right - 5 * d - faderWidth - 6 * d;
        float bx = x + 5 * d, rowHeight = (bottom - y - 10 * d - 4 * d) / 2;
        button("Auto Fader", auto ? BronzePlayerView.GREEN : BronzePlayerView.GREY, false, 10, bx, y + 5 * d, inner, y + 5 * d + rowHeight,
            () -> edit("arpeggiator", v -> v.put("autoFaderEnabled", !v.optBoolean("autoFaderEnabled"))));
        float hw = (inner - bx - 3 * d) / 2, hy = y + 5 * d + rowHeight + 4 * d;
        button("1/1", half ? BronzePlayerView.BLUE : BronzePlayerView.GREEN, false, 10, bx, hy, bx + hw, hy + rowHeight,
            () -> edit("arpeggiator", v -> v.put("autoFaderHalf", false)));
        button("1/2", half ? BronzePlayerView.GREEN : BronzePlayerView.BLUE, false, 10, bx + hw + 3 * d, hy, inner, hy + rowHeight,
            () -> edit("arpeggiator", v -> v.put("autoFaderHalf", true)));
        double depth = arp.optDouble("autoFaderDepthDb", 5);
        float fl = inner + 6 * d;
        Control vertical = add(Kind.VSLIDER, fl, y + 5 * d, fl + faderWidth, bottom - 16 * d);
        vertical.value = depth / 40; vertical.tint = CYAN;
        vertical.set = n -> edit("arpeggiator", v -> v.put("autoFaderDepthDb", Math.round(clamp01(n) * 80) / 2.0));
        label(BronzeModuleSettings.format("−%.1f dB", depth), 8, CYAN, false, fl - 8 * d, bottom - 15 * d, fl + faderWidth + 8 * d, bottom - 3 * d);
    }

    private interface IndexAction { void run(int index); }

    private void divisionGrid(int selected, float l, float t, float r, float b, float size, IndexAction choose, Runnable hold) {
        float spacing = 3 * d, width = (r - l - 3 * spacing) / 4, height = (b - t - spacing) / 2;
        for (int row = 0; row < 2; row++) {
            for (int column = 0; column < 4; column++) {
                int division = row * 4 + column;
                float x = l + column * (width + spacing), y = t + row * (height + spacing);
                Control c = button(BronzeModuleSettings.PULSE_DIVISIONS[division], selected == division ? BronzePlayerView.GREEN : BronzePlayerView.DARK,
                    selected == division, size, x, y, x + width, y + height, () -> choose.run(division));
                c.hold = hold;
            }
        }
    }

    private void buildPulse(float l, float t, float r, float b) {
        RectF area = effectSurface(0, 0x36261c, l, t, r, b);
        JSONObject pulse = view("pulse");
        boolean small = area.height() < 250 * d, sync = pulse.optBoolean("sync", true);
        float topHeight = (small ? 56 : 88) * d, stepsHeight = (small ? 38 : 62) * d, spacing = 6 * d;
        float half = (area.width() - spacing) / 2;
        divisionGrid(sync ? pulse.optInt("division", 2) : -1, area.left, area.top, area.left + half, area.top + topHeight, 9,
            index -> edit("pulse", v -> v.put("division", index).put("sync", true)), null);
        float x = area.left + half + spacing, unit = (half - 4 * 5 * d) / 5.5f;
        int length = pulse.optInt("length", 16);
        for (int value : new int[]{4, 8, 16}) {
            button(String.valueOf(value), length == value ? BronzePlayerView.GREEN : BronzePlayerView.DARK, length == value, 12,
                x, area.top, x + unit, area.top + topHeight, () -> edit("pulse", v -> v.put("length", value)));
            x += unit + 5 * d;
        }
        button("Sync", sync ? BronzePlayerView.GREEN : BronzePlayerView.DARK, sync, 12, x, area.top, x + unit, area.top + topHeight,
            () -> edit("pulse", v -> v.put("sync", !v.optBoolean("sync", true))));
        x += unit + 5 * d;
        double rate = pulse.optDouble("rateMs", 125);
        Control rateCard = card("Rate", sync ? BronzeModuleSettings.format("%.0f BPM", deck.tempo) : BronzeModuleSettings.format("%.0f ms", rate),
            (rate - 20) / 1980, GREEN, 0, x, area.top, area.right, area.top + topHeight,
            n -> edit("pulse", v -> v.put("rateMs", 20 + clamp01(n) * 1980)));
        rateCard.enabled = !sync;
        float y = area.top + topHeight + 4 * d;
        int steps = pulse.optInt("steps", 65535);
        float stepWidth = (area.width() - 7 * 3 * d) / 8, stepHeight = (stepsHeight - 3 * d) / 2;
        for (int row = 0; row < 2; row++) {
            for (int column = 0; column < 8; column++) {
                int index = row * 8 + column;
                boolean on = (steps & (1 << index)) != 0;
                float sx = area.left + column * (stepWidth + 3 * d), sy = y + row * (stepHeight + 3 * d);
                Control c = button(String.format(java.util.Locale.US, "%02d", index + 1), on ? BronzePlayerView.GREEN : BronzePlayerView.DARK, on, 9,
                    sx, sy, sx + stepWidth, sy + stepHeight, () -> edit("pulse", v -> v.put("steps", v.optInt("steps", 65535) ^ (1 << index))));
                c.enabled = index < length;
            }
        }
        y += stepsHeight + 4 * d;
        int[] colors = {ORANGE, GREEN, CYAN, PINK, PURPLE};
        float width = (area.width() - 4 * 2 * d) / 5;
        for (int i = 0; i < 5; i++) {
            BronzeModuleSettings.Param p = BronzeModuleSettings.PULSE[i];
            String key = BronzeModuleSettings.PULSE_KEYS[i];
            double value = pulse.optDouble(key, p.initial);
            float cx = area.left + i * (width + 2 * d);
            card(p.name, p.text(value), p.normalized(value), colors[i], 0, cx, y, cx + width, area.bottom,
                n -> edit("pulse", v -> v.put(key, p.value(n))));
        }
    }

    // MARK: drawing

    @Override
    protected void onDraw(Canvas canvas) {
        paint.setShader(null);
        canvas.drawColor(SURFACE);
        for (Control c : controls) {
            switch (c.kind) {
                case SURFACE: drawSurface(canvas, c); break;
                case TEXT: drawText(canvas, c.label, c.r, c.color, c.size, c.leading); break;
                case CARD: drawCard(canvas, c); break;
                case SLIDER: drawSlider(canvas, c); break;
                case VSLIDER: drawVerticalSlider(canvas, c); break;
                case EQPAD: drawEqualizer(canvas, c); break;
                case CURVE: drawCurve(canvas, c); break;
                case DRAWBAR: drawDrawbar(canvas, c); break;
                case SYNTH_ENVELOPE: drawSynthEnvelope(canvas, c); break;
                default: drawButton(canvas, c);
            }
        }
    }

    private void drawSurface(Canvas canvas, Control c) {
        float radius = c.size * d;
        paint.setStyle(Paint.Style.FILL);
        if (c.fill != c.fillEnd) paint.setShader(new LinearGradient(c.r.left, c.r.top, c.r.right, c.r.bottom, c.fill, c.fillEnd, Shader.TileMode.CLAMP));
        else paint.setColor(c.fill);
        canvas.drawRoundRect(c.r, radius, radius, paint);
        paint.setShader(null);
        if (c.border != 0) {
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(1.5f * d);
            paint.setColor(withAlpha(c.border, c.border == 0x33ffffff || c.border == 0xd9ffffff ? 1 : 0.7f));
            canvas.drawRoundRect(c.r, radius, radius, paint);
            paint.setStyle(Paint.Style.FILL);
        }
    }

    private void drawButton(Canvas canvas, Control c) {
        if (c.style == Style.PRESET) { drawPresetFace(canvas, c); return; }
        float radius = 7 * d;
        paint.setStyle(Paint.Style.FILL);
        paint.setShader(null);
        int alphaLayer = c.enabled ? -1 : canvas.saveLayerAlpha(c.r.left - 2 * d, c.r.top - 2 * d, c.r.right + 2 * d, c.r.bottom + 2 * d, 128);
        if (c.palette == null) {
            // Routing field: a labelled value inside the configuration field color.
            paint.setColor(FIELD);
            canvas.drawRoundRect(c.r, radius, radius, paint);
            float inset = 6 * d, titleHeight = 14 * d;
            scratch.set(c.r.left + inset, c.r.top + 3 * d, c.r.right - inset, c.r.top + 3 * d + titleHeight);
            drawText(canvas, c.title, scratch, 0x99ffffff, 11, true);
            scratch.set(c.r.left + inset, c.r.top + 3 * d + titleHeight, c.r.right - inset, c.r.bottom - 3 * d);
            drawText(canvas, c.label + "  ▾", scratch, 0xffffffff, c.size, true);
        } else if (c.style == Style.VELOCITY && c.kind == Kind.BUTTON) {
            drawVelocityCard(canvas, c);
        } else if (c.style == Style.TAB) {
            int color = tabColor(c.palette);
            int start = c.selected ? withAlpha(color, 0.85f) : withAlpha(color, 0.32f), end = c.selected ? color : 0xff0c090e;
            paint.setShader(new LinearGradient(0, c.r.top, 0, c.r.bottom, start, end, Shader.TileMode.CLAMP));
            canvas.drawRoundRect(c.r, radius, radius, paint);
            paint.setShader(null);
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth((c.selected ? 2 : 1) * d);
            paint.setColor(c.selected ? 0xffffffff : c.palette == BronzePlayerView.BRONZE ? 0 : withAlpha(color, 0.7f));
            canvas.drawRoundRect(c.r, radius, radius, paint);
            paint.setStyle(Paint.Style.FILL);
            if (c.pressed) { paint.setColor(0x1fffffff); canvas.drawRoundRect(c.r, radius, radius, paint); }
            scratch.set(c.r.left + 3 * d, c.r.top, c.r.right - 3 * d, c.r.bottom);
            drawText(canvas, c.label, scratch, 0xffffffff, c.size, false);
        } else if (c.style != Style.DECK) {
            int[] colors;
            int textColor;
            switch (c.style) {
                case BACK: colors = new int[]{0xffaaa6b0, 0xff77737e}; textColor = 0xff000000; break;
                case ON: colors = new int[]{0xff38d97b, 0xff087438}; textColor = 0xffffffff; break;
                case OFF: colors = new int[]{0xfff15a50, 0xff891c18}; textColor = 0xffffffff; break;
                default: colors = new int[]{0xff322720, 0xff100c0a}; textColor = BRONZE_LIGHT;
            }
            paint.setShader(new LinearGradient(c.r.left, c.r.top, c.r.right, c.r.bottom, colors[0], colors[1], Shader.TileMode.CLAMP));
            canvas.drawRoundRect(c.r, radius, radius, paint);
            paint.setShader(null);
            if (c.style != Style.RESET) {
                paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(d); paint.setColor(0x4dffffff);
                canvas.drawRoundRect(c.r, radius, radius, paint);
                paint.setStyle(Paint.Style.FILL);
            }
            if (c.pressed) { paint.setColor(0x1affffff); canvas.drawRoundRect(c.r, radius, radius, paint); }
            drawText(canvas, c.label, c.r, textColor, c.size, false);
        } else {
            int[] palette = c.palette;
            paint.setColor(0xff202020);
            canvas.drawRoundRect(c.r, radius, radius, paint);
            paint.setShader(new LinearGradient(c.r.left, c.r.top, c.r.right, c.r.bottom, palette[0], palette[1], Shader.TileMode.CLAMP));
            canvas.drawRoundRect(c.r, radius, radius, paint);
            paint.setShader(null);
            if (c.pressed) { paint.setColor(0x26ffffff); canvas.drawRoundRect(c.r, radius, radius, paint); }
            paint.setStyle(Paint.Style.STROKE);
            if (c.selected) { paint.setStrokeWidth(2 * d); paint.setColor(0xffffffff); canvas.drawRoundRect(c.r, radius, radius, paint); }
            else if (palette != BronzePlayerView.BRONZE) { paint.setStrokeWidth(d); paint.setColor(palette[2]); canvas.drawRoundRect(c.r, radius, radius, paint); }
            paint.setStyle(Paint.Style.FILL);
            int color = palette == BronzePlayerView.BRONZE || palette == BronzePlayerView.YELLOW ? 0xff000000 : 0xffffffff;
            if (!c.detail.isEmpty()) {
                // Two lines: caption and value (Polifonia, Modo).
                scratch.set(c.r.left + 3 * d, c.r.top + 2 * d, c.r.right - 3 * d, c.r.centerY());
                drawText(canvas, c.label, scratch, color, c.size, false);
                scratch.set(c.r.left + 3 * d, c.r.centerY() - 2 * d, c.r.right - 3 * d, c.r.bottom - 2 * d);
                drawText(canvas, c.detail, scratch, color, compact ? 14 : 20, false);
            } else {
                scratch.set(c.r.left + 3 * d, c.r.top, c.r.right - 3 * d, c.r.bottom);
                drawText(canvas, c.label, scratch, color, c.size, false);
            }
        }
        if (alphaLayer >= 0) canvas.restoreToCount(alphaLayer);
    }

    private static int tabColor(int[] palette) {
        if (palette == BronzePlayerView.CYAN) return 0xff2fb8e6;
        if (palette == BronzePlayerView.YELLOW) return 0xffd8a33a;
        if (palette == BronzePlayerView.PURPLE) return 0xff9a6bf0;
        if (palette == BronzePlayerView.GREEN) return 0xff3fd07a;
        if (palette == BronzePlayerView.PINK) return 0xffef5da8;
        if (palette == BronzePlayerView.RED) return 0xffff5f45;
        if (palette == BronzePlayerView.BLUE) return 0xff2f7ce6;
        return 0xffcd8836;
    }

    private void drawVelocityCard(Canvas canvas, Control c) {
        float radius = 3 * d;
        paint.setShader(new LinearGradient(c.r.left, c.r.top, c.r.right, c.r.bottom, 0xff7763ff, 0xff31227c, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(c.r, radius, radius, paint);
        paint.setShader(null);
        if (c.pressed) { paint.setColor(0x1fffffff); canvas.drawRoundRect(c.r, radius, radius, paint); }
        float inset = (compact ? 4 : 12) * d;
        float labelWidth = Math.min(c.r.width() * 0.34f, (compact ? 64 : 84) * d);
        scratch.set(c.r.left + inset, c.r.top, c.r.left + inset + labelWidth, c.r.bottom);
        drawText(canvas, c.label, scratch, 0xff000000, compact ? 11 : 15, true);
        float modeWidth = 44 * d;
        scratch.set(scratch.right + 3 * d, c.r.top, scratch.right + 3 * d + modeWidth, c.r.bottom);
        drawText(canvas, c.detail, scratch, 0xffffffff, 9, true);
        float gl = scratch.right + 3 * d, gr = c.r.right - inset, gt = c.r.centerY() - 16 * d, gb = c.r.centerY() + 16 * d;
        if (gr - gl < 10 * d) return;
        Path curve = new Path();
        for (int i = 0; i < 5; i++) {
            float x = gl + inputAt(c, i) / 127f * (gr - gl), y = gt + (1 - c.points[i] / 127f) * (gb - gt);
            if (i == 0) curve.moveTo(x, y); else curve.lineTo(x, y);
        }
        paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(2 * d); paint.setColor(0xffffffff);
        canvas.drawPath(curve, paint);
        paint.setStyle(Paint.Style.FILL);
    }

    private void drawCard(Canvas canvas, Control c) {
        int layer = c.enabled ? -1 : canvas.saveLayerAlpha(c.r.left, c.r.top, c.r.right, c.r.bottom, 110);
        boolean bare = c.style == Style.VELOCITY;
        boolean small = c.r.height() < 120 * d;
        float labelSize = small ? 9 : 12;
        if (!bare) {
            paint.setStyle(Paint.Style.FILL); paint.setShader(null); paint.setColor(FIELD);
            canvas.drawRoundRect(c.r, 4 * d, 4 * d, paint);
            if (c.border != 0) {
                paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(d); paint.setColor(withAlpha(c.border, 0.6f));
                canvas.drawRoundRect(c.r, 4 * d, 4 * d, paint);
                paint.setStyle(Paint.Style.FILL);
            }
        }
        float inset = bare ? 0 : 5 * d;
        float top = c.r.top + inset, bottom = c.r.bottom - inset;
        float titleHeight;
        if (c.topAction != null) {
            titleHeight = (small ? 22 : 28) * d;
            c.top.set(c.r.left + inset, top, c.r.right - inset, top + titleHeight);
            Control fake = new Control();
            fake.r.set(c.top); fake.label = c.topAction; fake.size = 10; fake.pressed = c.topPressed;
            fake.palette = c.topSelected == null ? BronzePlayerView.CYAN : c.topSelected ? BronzePlayerView.PURPLE : BronzePlayerView.GREY;
            fake.selected = c.topSelected != null && c.topSelected;
            drawButton(canvas, fake);
        } else {
            titleHeight = (bare ? 0 : labelSize + 4) * d;
            if (!bare) {
                scratch.set(c.r.left + inset, top, c.r.right - inset, top + titleHeight);
                drawText(canvas, c.title, scratch, 0xccffffff, labelSize, false);
            }
        }
        float valueHeight = bare ? 12 * d : (labelSize + 3) * d;
        float reserved = titleHeight + valueHeight + 6 * d;
        float dial = Math.max(d, Math.min(70 * d, Math.min(c.r.height() - 2 * inset - reserved, c.r.width() - 16 * d)));
        if (bare) dial = Math.max(d, Math.min(c.r.width(), c.r.height() - valueHeight - 2 * d));
        float areaTop = top + titleHeight, areaBottom = bottom - valueHeight;
        float dialTop = (areaTop + areaBottom) / 2 - dial / 2;
        drawDial(canvas, c.r.centerX() - dial / 2, dialTop, dial, (float) clamp01(c.value), c.tint);
        scratch.set(c.r.left + 2 * d, bottom - valueHeight, c.r.right - 2 * d, bottom);
        drawText(canvas, c.detail, scratch, bare ? c.tint : BRONZE_LIGHT, bare ? 8 : labelSize - 1, false);
        if (layer >= 0) canvas.restoreToCount(layer);
    }

    private void drawDial(Canvas canvas, float left, float top, float outer, float value, int tint) {
        float side = outer - 6 * d;
        if (side <= 0) return;
        float cx = left + outer / 2, cy = top + outer / 2;
        paint.setShader(null); paint.setStyle(Paint.Style.FILL); paint.setColor(0xff282a2f);
        canvas.drawCircle(cx, cy, side / 2, paint);
        float stroke = side * 0.18f, inset = side * 0.1f + stroke / 2;
        scratch.set(cx - side / 2 + inset, cy - side / 2 + inset, cx + side / 2 - inset, cy + side / 2 - inset);
        paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(stroke); paint.setColor(withAlpha(tint, 0.9f));
        paint.setStrokeCap(Paint.Cap.BUTT);
        if (value > 0) canvas.drawArc(scratch, 135, value * 270, false, paint);
        paint.setStyle(Paint.Style.FILL);
        float knob = side / 2 - side * 0.2f;
        paint.setShader(new RadialGradient(cx - knob, cy - knob, side * 0.84f,
            new int[]{0xff34373c, 0xff020304, 0xff000000}, null, Shader.TileMode.CLAMP));
        canvas.drawCircle(cx, cy, knob, paint);
        paint.setShader(null);
        paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(d); paint.setColor(0x29ffffff);
        canvas.drawCircle(cx, cy, knob, paint);
        paint.setStrokeWidth(2 * d); paint.setColor(0xff000000);
        canvas.drawCircle(cx, cy, knob + 1.5f * d, paint);
        paint.setStyle(Paint.Style.FILL);
        canvas.save();
        canvas.rotate(-135 + value * 270, cx, cy);
        float w = Math.max(d, side * 0.035f), h = side * 0.3f;
        scratch.set(cx - w / 2, cy - side * 0.18f - h / 2, cx + w / 2, cy - side * 0.18f + h / 2);
        paint.setColor(withAlpha(tint, 0.85f));
        canvas.drawRoundRect(scratch, w / 2, w / 2, paint);
        canvas.restore();
    }

    private void drawSlider(Canvas canvas, Control c) {
        float cy = c.r.centerY(), track = 4 * d, knob = Math.min(11 * d, c.r.height() / 2 - d);
        float left = c.r.left + knob, right = c.r.right - knob;
        if (right <= left) return;
        float x = left + (float) clamp01(c.value) * (right - left);
        paint.setStyle(Paint.Style.FILL); paint.setShader(null);
        paint.setColor(0x40ffffff);
        canvas.drawRoundRect(left, cy - track / 2, right, cy + track / 2, track / 2, track / 2, paint);
        paint.setColor(c.tint);
        canvas.drawRoundRect(left, cy - track / 2, x, cy + track / 2, track / 2, track / 2, paint);
        paint.setColor(0xffffffff);
        canvas.drawCircle(x, cy, knob, paint);
    }

    private void drawVerticalSlider(Canvas canvas, Control c) {
        float cx = c.r.centerX(), track = 4 * d, knob = Math.min(c.r.width() / 2 - d, 10 * d);
        float top = c.r.top + knob, bottom = c.r.bottom - knob;
        if (bottom <= top) return;
        float y = bottom - (float) clamp01(c.value) * (bottom - top);
        paint.setStyle(Paint.Style.FILL); paint.setShader(null);
        paint.setColor(0x40ffffff);
        canvas.drawRoundRect(cx - track / 2, top, cx + track / 2, bottom, track / 2, track / 2, paint);
        paint.setColor(c.tint);
        canvas.drawRoundRect(cx - track / 2, y, cx + track / 2, bottom, track / 2, track / 2, paint);
        paint.setColor(0xffdddddd);
        canvas.drawRoundRect(cx - knob, y - knob * 0.6f, cx + knob, y + knob * 0.6f, 3 * d, 3 * d, paint);
    }

    /** Footage label, travel area and value of a drawbar: {labelHeight, top, height, handle}. */
    private float[] drawbarMetrics(Control c) {
        float label = (compact ? 11 : 18) * d;
        float top = c.r.top + label + 3 * d, height = Math.max(1, c.r.bottom - label - 3 * d - top);
        float vp = organViewport;
        float handle = Math.min(height * 0.5f, (compact ? Math.min(34, Math.max(22, vp * 0.042f)) : Math.min(86, Math.max(52, vp * 0.095f))) * d);
        return new float[]{label, top, height, handle};
    }

    private void drawDrawbar(Canvas canvas, Control c) {
        int index = c.point;
        float[] m = drawbarMetrics(c);
        float label = m[0], top = m[1], height = m[2], handle = m[3], bottom = top + height;
        scratch.set(c.r.left, c.r.top, c.r.right, c.r.top + label);
        drawText(canvas, FOOTAGES[index], scratch, 0xfff6e6d2, compact ? 7 : 12, false);
        float vp = organViewport;
        float travel = Math.max(1, height - handle);
        float position = (float) clamp01(c.value);
        float led = Math.min(Math.max(3 * d, (height - 30 * d) / 16), (compact ? Math.min(7, Math.max(5, vp * 0.01f)) : Math.min(17, Math.max(12, vp * 0.019f))) * d);
        float areaRight = c.r.right - led - 5 * d;
        float trackWidth = Math.max(12 * d, (areaRight - c.r.left) * 0.74f);
        float cx = (c.r.left + areaRight) / 2, tl = cx - trackWidth / 2, tr = cx + trackWidth / 2;
        paint.setShader(null); paint.setStyle(Paint.Style.FILL);
        canvas.save();
        canvas.clipRect(c.r.left, top, areaRight, bottom);
        paint.setColor(0x24ffffff);
        canvas.drawRect(cx - trackWidth * 0.06f, top, cx + trackWidth * 0.06f, bottom, paint);
        float shown = position * travel;
        if (shown > 0) {
            canvas.save();
            canvas.clipRect(tl, top, tr, top + shown);
            paint.setColor(0xffe8e2d6);
            canvas.drawRect(tl, top, tl + trackWidth * 0.2f, top + travel, paint);
            canvas.drawRect(tr - trackWidth * 0.2f, top, tr, top + travel, paint);
            paint.setColor(0xff0a0a0a);
            canvas.drawRect(tl + trackWidth * 0.2f, top, tr - trackWidth * 0.2f, top + travel, paint);
            float row = travel / 8;
            for (int i = 0; i < 8; i++) {
                scratch.set(tl, top + i * row, tr, top + (i + 1) * row);
                drawText(canvas, String.valueOf(8 - i), scratch, 0xffff9e2e, compact ? 6 : 9, false);
            }
            canvas.restore();
        }
        int tint = index < 2 ? 0xff7a1f1f : (index == 4 || index == 6 || index == 7) ? 0xff17161a : 0xffc7c7c7;
        float gy = top + shown;
        paint.setColor(0x8c000000);
        canvas.drawPath(drawbarGrip(tl, gy + 3 * d, trackWidth, handle), paint);
        paint.setColor(tint);
        canvas.drawPath(drawbarGrip(tl, gy, trackWidth, handle), paint);
        paint.setColor(0x8cffffff);
        canvas.drawRect(tl + Math.min(3 * d, trackWidth / 2), gy, tr - Math.min(3 * d, trackWidth / 2), gy + Math.max(1, d / 2), paint);
        paint.setColor(tint == 0xff17161a ? 0x38ffffff : 0x59000000);
        float gm = gy + handle / 2;
        canvas.drawRect(cx - trackWidth * 0.35f, gm - d, cx + trackWidth * 0.35f, gm + d, paint);
        canvas.restore();
        int lit = Math.round(position * 8) * 2;
        float stack = 16 * led + 15 * 2 * d, ly = top + height / 2 - stack / 2, lx = c.r.right - led;
        for (int segment = 0; segment < 16; segment++) {
            float y = ly + segment * (led + 2 * d);
            boolean on = segment < lit;
            if (on) paint.setShader(new RadialGradient(lx + led / 2, y + led / 2, Math.max(1, led * 0.7f),
                0xffd4ffb0, 0xff6de23a, Shader.TileMode.CLAMP));
            else paint.setColor(0xff10151f);
            canvas.drawRoundRect(lx, y, lx + led, y + led, 2 * d, 2 * d, paint);
            paint.setShader(null);
        }
        scratch.set(c.r.left, bottom + 3 * d, c.r.right, c.r.bottom);
        drawText(canvas, String.valueOf(Math.round(position * 8)), scratch, 0xffffb45c, compact ? 7 : 11, false);
    }

    /** BronzeDrawbarGrip: square top corners rounded a little, the bottom tapering into curves. */
    private Path drawbarGrip(float x, float y, float width, float height) {
        float top = Math.min(3 * d, width / 2), bottomX = width * 0.3f, bottomY = height * 0.24f;
        Path path = new Path();
        path.moveTo(x + top, y);
        path.lineTo(x + width - top, y);
        path.quadTo(x + width, y, x + width, y + top);
        path.lineTo(x + width, y + height - bottomY);
        path.quadTo(x + width, y + height, x + width - bottomX, y + height);
        path.lineTo(x + bottomX, y + height);
        path.quadTo(x, y + height, x, y + height - bottomY);
        path.lineTo(x, y + top);
        path.quadTo(x, y, x + top, y);
        path.close();
        return path;
    }

    private void dragDrawbar(Control c, float y) {
        float[] m = drawbarMetrics(c);
        double position = (y - m[1] - m[3] / 2) / Math.max(1, m[2] - m[3]);
        double snapped = Math.round(clamp01(position) * 8) / 8.0;
        if (snapped == c.value) return;
        c.value = snapped;
        c.set.accept(snapped);
        invalidate();
    }

    private static int inputAt(Control c, int i) {
        return c.inputs == null ? BronzeModuleSettings.VELOCITY_GRID[i] : c.inputs[i];
    }

    private void drawCurve(Canvas canvas, Control c) {
        paint.setStyle(Paint.Style.FILL); paint.setShader(null); paint.setColor(0x66000000);
        canvas.drawRoundRect(c.r, 6 * d, 6 * d, paint);
        float m = 14 * d, width = Math.max(1, c.r.width() - 2 * m), height = Math.max(1, c.r.height() - 2 * m);
        paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(d); paint.setColor(0x26ffffff);
        for (int i = 0; i <= 4; i++) {
            float x = c.r.left + m + width * i / 4, y = c.r.top + m + height * i / 4;
            canvas.drawLine(x, c.r.top + m, x, c.r.top + m + height, paint);
            canvas.drawLine(c.r.left + m, y, c.r.left + m + width, y, paint);
        }
        Path curve = new Path();
        for (int i = 0; i < 5; i++) {
            float x = c.r.left + m + width * inputAt(c, i) / 127f, y = c.r.top + m + height * (1 - c.points[i] / 127f);
            if (i == 0) curve.moveTo(x, y); else curve.lineTo(x, y);
        }
        paint.setStrokeWidth(3 * d); paint.setColor(PURPLE);
        canvas.drawPath(curve, paint);
        if (c.ceiling >= 0) {
            float y = c.r.top + m + height * (1 - c.ceiling / 127f);
            paint.setStrokeWidth(d); paint.setColor(ORANGE);
            paint.setPathEffect(new DashPathEffect(new float[]{5 * d, 4 * d}, 0));
            canvas.drawLine(c.r.left + m, y, c.r.left + m + width, y, paint);
            paint.setPathEffect(null);
        }
        for (int i = 0; i < 5; i++) {
            float x = c.r.left + m + width * inputAt(c, i) / 127f, y = c.r.top + m + height * (1 - c.points[i] / 127f);
            paint.setStyle(Paint.Style.FILL); paint.setColor(PURPLE);
            canvas.drawCircle(x, y, 10 * d, paint);
            paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(2 * d); paint.setColor(0xffffffff);
            canvas.drawCircle(x, y, 10 * d, paint);
        }
        paint.setStyle(Paint.Style.FILL);
    }

    private void drawEqualizer(Canvas canvas, Control c) {
        paint.setStyle(Paint.Style.FILL); paint.setShader(null); paint.setColor(0xff19171d);
        canvas.drawRoundRect(c.r, 6 * d, 6 * d, paint);
        float m = 14 * d, width = Math.max(1, c.r.width() - 2 * m), height = Math.max(1, c.r.height() - 2 * m);
        float left = c.r.left + m, top = c.r.top + m;
        paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(d); paint.setColor(0x17ffffff);
        double[] grid = {20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000};
        for (double frequency : grid) {
            float x = left + width * (float) (Math.log(frequency / 20) / Math.log(1000));
            canvas.drawLine(x, top, x, top + height, paint);
        }
        for (int db = -24; db <= 24; db += 6) {
            float y = top + height * (24 - db) / 48f;
            canvas.drawLine(left, y, left + width, y, paint);
        }
        text.setColor(0xa6ffffff); text.setTextSize(8 * d); text.setTextAlign(Paint.Align.CENTER);
        for (double frequency : grid) {
            float x = left + width * (float) (Math.log(frequency / 20) / Math.log(1000));
            canvas.drawText(frequency >= 1000 ? (int) (frequency / 1000) + "k" : String.valueOf((int) frequency), x, c.r.bottom - 3 * d, text);
        }
        text.setTextAlign(Paint.Align.LEFT); text.setColor(0xb3ffffff);
        for (int db : new int[]{-24, -12, 0, 12, 24}) {
            float y = top + height * (24 - db) / 48f;
            canvas.drawText(db > 0 ? "+" + db : String.valueOf(db), c.r.left + 3 * d, y + 3 * d, text);
        }
        JSONArray bands = view("equalizer").optJSONArray("bands");
        int steps = (int) Math.min(350, Math.max(120, width / (2 * d)));
        Path response = new Path();
        Path[] lines = new Path[5];
        for (int i = 0; i < 5; i++) lines[i] = new Path();
        for (int step = 0; step <= steps; step++) {
            double fraction = (double) step / steps, frequency = 20 * Math.pow(1000, fraction);
            float x = left + width * (float) fraction;
            double total = 0;
            for (int i = 0; i < 5; i++) {
                double gain = BronzeModuleSettings.responseDb(bands.optJSONObject(i), frequency);
                total += gain;
                float y = top + height * (float) ((24 - Math.min(24, Math.max(-24, gain))) / 48);
                if (step == 0) lines[i].moveTo(x, y); else lines[i].lineTo(x, y);
            }
            float y = top + height * (float) ((24 - Math.min(24, Math.max(-24, total))) / 48);
            if (step == 0) response.moveTo(x, y); else response.lineTo(x, y);
        }
        for (int i = 0; i < 5; i++) {
            Path fill = new Path(lines[i]);
            fill.lineTo(left + width, top + height / 2); fill.lineTo(left, top + height / 2); fill.close();
            paint.setStyle(Paint.Style.FILL); paint.setColor(withAlpha(BAND_COLORS[i], 0.11f));
            canvas.drawPath(fill, paint);
            paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(d); paint.setColor(withAlpha(BAND_COLORS[i], 0.65f));
            canvas.drawPath(lines[i], paint);
        }
        paint.setStrokeWidth(2 * d); paint.setColor(0xffffc52a);
        canvas.drawPath(response, paint);
        for (int i = 0; i < 5; i++) {
            float[] center = bandCenter(c, bands.optJSONObject(i));
            paint.setStyle(Paint.Style.FILL); paint.setColor(BAND_COLORS[i]);
            canvas.drawCircle(center[0], center[1], 7 * d, paint);
            paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth((i == selectedBand ? 2 : 1) * d);
            paint.setColor(i == selectedBand ? 0xffffffff : 0xa6ffffff);
            canvas.drawCircle(center[0], center[1], 7 * d, paint);
        }
        paint.setStyle(Paint.Style.FILL);
    }

    private float[] bandCenter(Control pad, JSONObject band) {
        float m = 14 * d, width = Math.max(1, pad.r.width() - 2 * m), height = Math.max(1, pad.r.height() - 2 * m);
        float x = pad.r.left + m + width * (float) BronzeModuleSettings.bandNormalized(band, 0);
        float y = pad.r.top + m + height * (float) (BronzeModuleSettings.bandIsCut(band) ? 0.5 : 1 - BronzeModuleSettings.bandNormalized(band, 1));
        return new float[]{x, y};
    }

    private void drawText(Canvas canvas, String value, RectF r, int color, float size, boolean leading) {
        if (value == null || value.isEmpty() || r.width() <= 0) return;
        if (value.indexOf('\n') >= 0) {
            // Stacked lines (the Pedal Noise button), centred as a block.
            String[] lines = value.split("\n");
            float line = Math.min(r.height() / lines.length, size * d * 1.25f), top = r.centerY() - line * lines.length / 2;
            RectF row = new RectF();
            for (int i = 0; i < lines.length; i++) {
                row.set(r.left, top + i * line, r.right, top + (i + 1) * line);
                drawText(canvas, lines[i], row, color, size, leading);
            }
            return;
        }
        text.setTextAlign(Paint.Align.LEFT);
        text.setColor(color);
        text.setTextSize(size * d);
        float width = text.measureText(value);
        if (width > r.width() && width > 0) {
            text.setTextSize(size * d * Math.max(0.55f, r.width() / width));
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

    // MARK: touch

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        int action = event.getActionMasked();
        int index = event.getActionIndex();
        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN:
                begin(event.getPointerId(index), event.getX(index), event.getY(index));
                break;
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; i < event.getPointerCount(); i++) move(event.getPointerId(i), event.getX(i), event.getY(i));
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP:
                end(event.getPointerId(index), false);
                break;
            case MotionEvent.ACTION_CANCEL:
                for (int i = 0; i < event.getPointerCount(); i++) end(event.getPointerId(i), true);
                break;
            default:
                break;
        }
        return true;
    }

    private Control hit(float x, float y) {
        for (int i = controls.size() - 1; i >= 0; i--) {
            Control c = controls.get(i);
            boolean interactive = c.kind != Kind.SURFACE && (c.kind != Kind.TEXT || c.tap != null);
            if (!interactive || !c.enabled) continue;
            float slop = c.kind == Kind.BUTTON ? 2 * d : 0;
            if (x >= c.r.left - slop && x <= c.r.right + slop && y >= c.r.top - slop && y <= c.r.bottom + slop) return c;
        }
        return null;
    }

    private void begin(int pointer, float x, float y) {
        Control c = hit(x, y);
        if (c == null) return;
        pointers.put(pointer, c);
        switch (c.kind) {
            case CARD:
                if (c.topAction != null && c.top.contains(x, y)) { c.topPressed = true; invalidate(); break; }
                c.dragStart = y; c.valueStart = c.value; c.moved = false;
                if (c.hold != null) { c.holdTask = () -> fireHold(pointer); postDelayed(c.holdTask, 500); }
                break;
            case SLIDER: dragSlider(c, x); break;
            case VSLIDER: dragVertical(c, y); break;
            case DRAWBAR: dragDrawbar(c, y); break;
            case EQPAD: pickBand(c, x, y); break;
            case CURVE: {
                float m = 14 * d, width = Math.max(1, c.r.width() - 2 * m), height = Math.max(1, c.r.height() - 2 * m);
                double best = Double.MAX_VALUE;
                for (int i = 0; i < 5; i++) {
                    float px = c.r.left + m + width * inputAt(c, i) / 127f, py = c.r.top + m + height * (1 - c.points[i] / 127f);
                    double gap = Math.hypot(px - x, py - y);
                    if (gap < best) { best = gap; c.point = i; }
                }
                dragCurve(c, x, y);
                break;
            }
            default:
                c.pressed = true; c.held = false;
                if (c.hold != null) { c.holdTask = () -> fireHold(pointer); postDelayed(c.holdTask, 500); }
                invalidate();
        }
    }

    private void fireHold(int pointer) {
        Control c = pointers.get(pointer);
        if (c == null || c.hold == null) return;
        c.holdTask = null; c.held = true; c.pressed = false;
        performHapticFeedback(android.view.HapticFeedbackConstants.LONG_PRESS);
        c.hold.run();
        invalidate();
    }

    private void move(int pointer, float x, float y) {
        Control c = pointers.get(pointer);
        if (c == null) return;
        switch (c.kind) {
            case CARD: {
                if (c.topPressed || c.held) break;
                float delta = (c.dragStart - y) / (140 * d);
                if (Math.abs(c.dragStart - y) > 6 * d) {
                    c.moved = true;
                    if (c.holdTask != null) { removeCallbacks(c.holdTask); c.holdTask = null; }
                }
                if (c.moved) c.set.accept(clamp01(c.valueStart + delta));
                break;
            }
            case SLIDER: dragSlider(c, x); break;
            case VSLIDER: dragVertical(c, y); break;
            case DRAWBAR: dragDrawbar(c, y); break;
            case EQPAD: dragBand(c, x, y); break;
            case CURVE: dragCurve(c, x, y); break;
            default: {
                boolean inside = x >= c.r.left - 12 * d && x <= c.r.right + 12 * d && y >= c.r.top - 12 * d && y <= c.r.bottom + 12 * d;
                if (!inside && c.holdTask != null) { removeCallbacks(c.holdTask); c.holdTask = null; }
                if (c.pressed != (inside && !c.held)) { c.pressed = inside && !c.held; invalidate(); }
            }
        }
    }

    private void end(int pointer, boolean cancelled) {
        Control c = pointers.get(pointer);
        pointers.remove(pointer);
        if (c == null) return;
        if (c.holdTask != null) { removeCallbacks(c.holdTask); c.holdTask = null; }
        if (c.kind == Kind.CARD) {
            if (c.topPressed) { c.topPressed = false; invalidate(); if (!cancelled && c.topTap != null) c.topTap.run(); }
            else if (!c.moved && !c.held && !cancelled && c.set != null) focus(c);
            return;
        }
        if (c.kind != Kind.BUTTON && c.kind != Kind.TEXT) return;
        boolean fire = c.pressed && !c.held && !cancelled && c.tap != null;
        c.pressed = false;
        invalidate();
        if (fire) c.tap.run();
    }

    /** BronzeDial: the card's knob opens the floating panel; it follows the card through rebuilds. */
    private void focus(Control card) {
        String title = card.title;
        int tint = card.tint;
        BronzeKnobFocus.show(getContext(), title, tint, new BronzeKnobFocus.Source() {
            private Control current() {
                for (Control c : controls) if (c.kind == Kind.CARD && title.equals(c.title)) return c;
                return card;
            }
            @Override public double value() { return current().value; }
            @Override public String text() { return current().detail; }
            @Override public void set(double normalized) { current().set.accept(clamp01(normalized)); }
        });
    }

    private void dragSlider(Control c, float x) {
        float knob = Math.min(11 * d, c.r.height() / 2 - d);
        float width = Math.max(1, c.r.width() - 2 * knob);
        c.set.accept(clamp01((x - c.r.left - knob) / width));
    }

    private void dragVertical(Control c, float y) {
        float knob = Math.min(c.r.width() / 2 - d, 10 * d);
        float height = Math.max(1, c.r.height() - 2 * knob);
        c.set.accept(clamp01(1 - (y - c.r.top - knob) / height));
    }

    private void dragCurve(Control c, float x, float y) {
        float m = 14 * d, width = Math.max(1, c.r.width() - 2 * m), height = Math.max(1, c.r.height() - 2 * m);
        int value = (int) Math.max(0, Math.min(127, Math.round(127 * (1 - (y - c.r.top - m) / height))));
        int input = (int) Math.max(0, Math.min(127, Math.round(127 * (x - c.r.left - m) / width)));
        c.set.accept((c.point << 16) | (input << 8) | value);
    }

    private void pickBand(Control pad, float x, float y) {
        JSONArray bands = view("equalizer").optJSONArray("bands");
        int best = selectedBand;
        double distance = Double.MAX_VALUE;
        for (int i = 0; i < 5; i++) {
            float[] center = bandCenter(pad, bands.optJSONObject(i));
            double gap = Math.hypot(center[0] - x, center[1] - y);
            if (gap < distance) { distance = gap; best = i; }
        }
        selectedBand = best;
        pad.point = best;
        invalidate();
    }

    private void dragBand(Control pad, float x, float y) {
        float m = 14 * d, width = Math.max(1, pad.r.width() - 2 * m), height = Math.max(1, pad.r.height() - 2 * m);
        int band = pad.point;
        if (band < 0) return;
        double frequency = (x - pad.r.left - m) / width, gain = 1 - (y - pad.r.top - m) / height;
        editBand(band, v -> {
            BronzeModuleSettings.setBandNormalized(v, 0, frequency);
            if (!BronzeModuleSettings.bandIsCut(v)) BronzeModuleSettings.setBandNormalized(v, 1, gain);
        });
    }
}
