package com.hookdeveloper.hookkeys;

import android.content.Context;
import android.content.Intent;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.media.AudioDeviceCallback;
import android.media.AudioDeviceInfo;
import android.media.AudioManager;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.text.TextUtils;
import android.util.TypedValue;
import android.view.ContextThemeWrapper;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.PopupMenu;
import android.widget.ProgressBar;
import android.widget.TextView;

import java.util.ArrayList;
import java.util.List;

/** BronzeNativeSettingsView: the settings page, MIDI devices and the audio device. */
final class BronzeSettingsView extends FrameLayout implements BronzeMidi.Listener {
    interface Host {
        void closeSettings();
        void unlockLibrary();
        void searchBluetoothMidi();
        void notYet(String feature);
    }

    private static final int SURFACE = 0xff0f0f0f, BRONZE = 0xffcc6b2e, BRONZE_LIGHT = 0xfff0ad66, FIELD = 0xc2494949;
    private static final String[] BUS_NAMES = {"Playlist", "Pads", "Effects", "Metrônomo", "Módulos"};
    private static final int[] BUS_ORDER = {4, 0, 1, 2, 3};
    private static final int[] BUFFERS = {64, 128, 256, 512};
    private static final String[] COMPATIBILITY = {"Desligado", "Modo 1 · CC 91", "Modo 2 · MX61"};

    private final BronzeDeck deck;
    private final BronzeMidi midi;
    private final BronzeLibrary library;
    private final Host host;
    private final float d;
    private final Typeface font;
    private final AudioManager audioManager;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final LinearLayout content;
    private int page;
    private boolean compact, busy;
    private String audioError = "";
    private TextView effectiveBuffer;

    private final Runnable ticker = new Runnable() {
        @Override public void run() {
            if (effectiveBuffer != null && !busy) effectiveBuffer.setText(deck.effectiveBuffer());
            main.postDelayed(this, 1000);
        }
    };

    private final AudioDeviceCallback audioDevices = new AudioDeviceCallback() {
        @Override public void onAudioDevicesAdded(AudioDeviceInfo[] devices) { if (page == 2) rebuild(); }
        @Override public void onAudioDevicesRemoved(AudioDeviceInfo[] devices) { if (page == 2) rebuild(); }
    };

    BronzeSettingsView(Context context, BronzeDeck deck, BronzeMidi midi, BronzeLibrary library, Host host) {
        super(context);
        this.deck = deck;
        this.midi = midi;
        this.library = library;
        this.host = host;
        d = getResources().getDisplayMetrics().density;
        font = Typeface.createFromAsset(context.getAssets(), "fonts/JetBrainsMono-ExtraBold.ttf");
        audioManager = (AudioManager) context.getSystemService(Context.AUDIO_SERVICE);
        setBackgroundColor(SURFACE);
        setClickable(true);
        content = new LinearLayout(context);
        content.setOrientation(LinearLayout.VERTICAL);
        content.setGravity(Gravity.CENTER_HORIZONTAL);
        addView(content, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
        setContentDescription("Settings");
    }

    void open() {
        page = 0;
        audioError = "";
        if (audioManager != null) audioManager.registerAudioDeviceCallback(audioDevices, main);
        main.post(ticker);
        rebuild();
    }

    void close() {
        if (audioManager != null) audioManager.unregisterAudioDeviceCallback(audioDevices);
        main.removeCallbacks(ticker);
    }

    /** Voltar: a sub-page returns to the settings page; the settings page closes. */
    void back() {
        if (page == 0) host.closeSettings();
        else { page = 0; audioError = ""; rebuild(); }
    }

    void deckChanged() { if (getVisibility() == VISIBLE && !busy) rebuild(); }

    @Override public void midiDevicesChanged() { if (getVisibility() == VISIBLE && page == 1) rebuild(); }
    @Override public void midiMessage(int slot, String device, int status, int data1, int data2) { }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        if (w != oldw || h != oldh) post(this::rebuild);
    }

    // MARK: pages

    void rebuild() {
        content.removeAllViews();
        effectiveBuffer = null;
        int height = getHeight() - getPaddingTop() - getPaddingBottom();
        compact = height > 0 && height < 500 * d;
        int pad = dp(12);
        content.setPadding(pad, pad, pad, pad);
        TextView title = text(page == 0 ? "Settings" : page == 1 ? "Dispositivos MIDI" : "Dispositivo de áudio",
            compact ? 20 : 30, BRONZE_LIGHT);
        content.addView(title, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        content.addView(new View(getContext()), new LinearLayout.LayoutParams(1, 0, 1));
        LinearLayout body = new LinearLayout(getContext());
        body.setOrientation(LinearLayout.VERTICAL);
        int maxWidth = dp(page == 0 ? 1000 : 760);
        int width = Math.min(maxWidth, Math.max(0, getWidth() - getPaddingLeft() - getPaddingRight() - 2 * pad));
        content.addView(body, new LinearLayout.LayoutParams(width, LinearLayout.LayoutParams.WRAP_CONTENT));
        if (page == 0) buildSettings(body);
        else if (page == 1) buildMidi(body);
        else buildAudio(body);
        content.addView(new View(getContext()), new LinearLayout.LayoutParams(1, 0, 1));
        if (page == 0) {
            LinearLayout links = row();
            links.setGravity(Gravity.CENTER);
            TextView privacy = text("Privacidade", compact ? 12 : 14, 0xff3f8cff);
            privacy.setPadding(dp(12), dp(4), dp(12), dp(4));
            privacy.setContentDescription("Política de privacidade");
            privacy.setOnClickListener(v -> {
                try { getContext().startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse("https://www.privacidade.vshook.app/hook-keys/"))); }
                catch (RuntimeException ignored) { }
            });
            links.addView(privacy);
            content.addView(links);
        }
        TextView back = action("Voltar");
        back.setOnClickListener(v -> back());
        LinearLayout.LayoutParams backParams = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(compact ? 36 : 50));
        backParams.topMargin = dp(compact ? 6 : 12);
        content.addView(back, backParams);
    }

    private void buildSettings(LinearLayout body) {
        int card = dp(compact ? 56 : 76), gap = dp(8);
        LinearLayout first = row();
        first.addView(navigation("Dispositivos MIDI", "Teclados e controladores MIDI conectados", true, () -> { page = 1; rebuild(); }), weight(gap));
        first.addView(navigation("Dispositivo de áudio", "Placa de áudio, buffer e canais de saída", true, () -> { page = 2; rebuild(); }), weight(0));
        body.addView(first, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, card));
        LinearLayout second = row();
        LinearLayout compatibility = card();
        compatibility.setOrientation(LinearLayout.VERTICAL);
        compatibility.setGravity(Gravity.CENTER_VERTICAL);
        compatibility.addView(text("Modo de compatibilidade", compact ? 12 : 15, 0xffffffff));
        TextView picker = menu(COMPATIBILITY[deck.compatibility]);
        picker.setContentDescription("Modo de compatibilidade");
        picker.setOnClickListener(v -> choose(v, COMPATIBILITY, deck.compatibility, deck::setCompatibility));
        LinearLayout.LayoutParams pickerParams = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(compact ? 28 : 36));
        pickerParams.topMargin = dp(4);
        compatibility.addView(picker, pickerParams);
        second.addView(compatibility, weight(gap));
        second.addView(toggle("Troca de preset sem corte", "Maior consumo de RAM.", deck.seamless, () -> deck.setSeamless(!deck.seamless)), weight(0));
        body.addView(second, spaced(card, gap));
        LinearLayout third = row();
        third.addView(toggle("Modo Lite", "Desativa o Organ e libera a memória das amostras.", deck.liteMode,
            () -> deck.setLiteMode(!deck.liteMode)), weight(gap));
        LinearLayout unlock = navigation(library.unlocked ? "Biblioteca desbloqueada" : "Desbloquear biblioteca",
            "Acesse uma compra existente com e-mail e CPF.", !library.unlocked, host::unlockLibrary);
        third.addView(unlock, weight(0));
        body.addView(third, spaced(card, gap));
        LinearLayout backup = row();
        TextView export = button("Exportar backup");
        export.setOnClickListener(v -> host.notYet("O backup"));
        TextView restore = button("Importar backup");
        restore.setOnClickListener(v -> host.notYet("O backup"));
        backup.addView(export, weight(gap));
        backup.addView(restore, weight(0));
        body.addView(backup, spaced(dp(compact ? 30 : 48), gap));
    }

    private void buildMidi(LinearLayout body) {
        List<BronzeMidi.Device> devices = midi.devices();
        String[] names = new String[devices.size() + 1];
        names[0] = "Nenhum";
        for (int i = 0; i < devices.size(); i++) names[i + 1] = devices.get(i).name;
        List<View> cells = new ArrayList<>();
        for (int slot = 0; slot < BronzeMidi.SLOTS; slot++) {
            final int index = slot;
            int selected = 0;
            for (int i = 0; i < devices.size(); i++) if (devices.get(i).id.equals(midi.selected(slot))) selected = i + 1;
            TextView picker = menu(midi.selectedName(slot));
            final int current = selected;
            picker.setOnClickListener(v -> choose(v, names, current,
                which -> midi.select(index, which == 0 ? null : devices.get(which - 1).id)));
            cells.add(field("Dispositivo MIDI " + (slot + 1), picker, null));
        }
        TextView bluetooth = button("Buscar MIDI Bluetooth");
        bluetooth.setOnClickListener(v -> host.searchBluetoothMidi());
        FrameLayout cell = new FrameLayout(getContext());
        cell.addView(bluetooth, new LayoutParams(LayoutParams.MATCH_PARENT, dp(compact ? 30 : 48), Gravity.CENTER_VERTICAL));
        cells.add(cell);
        grid(body, cells, dp(compact ? 12 : 24), LinearLayout.LayoutParams.WRAP_CONTENT);
    }

    private void buildAudio(LinearLayout body) {
        List<String[]> devices = audioDevices();
        String[] names = new String[devices.size()];
        int selectedDevice = -1;
        for (int i = 0; i < devices.size(); i++) {
            names[i] = devices.get(i)[1];
            if (devices.get(i)[0].equals(deck.audioDevice)) selectedDevice = i;
        }
        List<View> cells = new ArrayList<>();
        TextView device = menu(selectedDevice >= 0 ? names[selectedDevice] : "Saída do sistema");
        final int currentDevice = selectedDevice;
        device.setOnClickListener(v -> choose(v, names, currentDevice, which -> {
            String[] chosen = devices.get(which);
            changeAudio(chosen[0], Integer.parseInt(chosen[2]), deck.bufferFrames, deck.sampleRate);
        }));
        cells.add(field("Dispositivo de áudio", device, null));
        TextView buffer = menu(Integer.toString(deck.bufferFrames));
        String[] bufferNames = {"64", "128", "256", "512"};
        int bufferIndex = -1;
        for (int i = 0; i < BUFFERS.length; i++) if (BUFFERS[i] == deck.bufferFrames) bufferIndex = i;
        final int currentBuffer = bufferIndex;
        buffer.setOnClickListener(v -> choose(v, bufferNames, currentBuffer,
            which -> changeAudio(deck.audioDevice, deck.audioDeviceChannels, BUFFERS[which], deck.sampleRate)));
        effectiveBuffer = text(deck.effectiveBuffer(), compact ? 8 : 10, 0x99ffffff);
        effectiveBuffer.setSingleLine(true);
        effectiveBuffer.setEllipsize(TextUtils.TruncateAt.END);
        cells.add(field("Buffer Size", buffer, effectiveBuffer));
        List<int[]> routes = new ArrayList<>();
        for (int start = 0; start + 1 < deck.outputChannels; start += 2) routes.add(new int[]{start, 2});
        for (int start = 0; start < deck.outputChannels; start++) routes.add(new int[]{start, 1});
        String[] routeNames = new String[routes.size()];
        for (int i = 0; i < routes.size(); i++) routeNames[i] = routeTitle(routes.get(i)[0], routes.get(i)[1]);
        for (int bus : BUS_ORDER) {
            int selected = -1;
            for (int i = 0; i < routes.size(); i++) if (routes.get(i)[0] == deck.busStart[bus] && routes.get(i)[1] == deck.busCount[bus]) selected = i;
            TextView route = menu(selected >= 0 ? routeNames[selected] : "Indisponível");
            final int current = selected;
            route.setOnClickListener(v -> choose(v, routeNames, current,
                which -> deck.setBusRoute(bus, routes.get(which)[0], routes.get(which)[1])));
            cells.add(field("Saídas - " + BUS_NAMES[bus], route, null));
        }
        String[] rates = {"44.100 Hz", "48.000 Hz"};
        TextView rate = menu(deck.sampleRate == 44100 ? rates[0] : rates[1]);
        rate.setOnClickListener(v -> choose(v, rates, deck.sampleRate == 44100 ? 0 : 1,
            which -> changeAudio(deck.audioDevice, deck.audioDeviceChannels, deck.bufferFrames, which == 0 ? 44100 : 48000)));
        cells.add(field("Sample Rate", rate, null));
        grid(body, cells, dp(compact ? 6 : 16), LinearLayout.LayoutParams.WRAP_CONTENT);
        if (busy) {
            LinearLayout progress = row();
            progress.setGravity(Gravity.CENTER);
            ProgressBar spinner = new ProgressBar(getContext());
            progress.addView(spinner, new LinearLayout.LayoutParams(dp(20), dp(20)));
            TextView label = text("Ajustando áudio…", 12, 0xffffffff);
            label.setPadding(dp(8), 0, 0, 0);
            progress.addView(label);
            body.addView(progress, spaced(LinearLayout.LayoutParams.WRAP_CONTENT, dp(8)));
        }
        if (!audioError.isEmpty()) {
            TextView error = text(audioError, 11, 0xffff9f0a);
            error.setGravity(Gravity.CENTER);
            body.addView(error, spaced(LinearLayout.LayoutParams.WRAP_CONTENT, dp(6)));
        }
        setEnabled(body, !busy);
    }

    private void changeAudio(String device, int channels, int frames, int rate) {
        if (busy) return;
        busy = true;
        audioError = "";
        rebuild();
        deck.changeAudio(device, channels, frames, rate, error -> {
            busy = false;
            audioError = error == null ? "" : error;
            if (getVisibility() == VISIBLE) rebuild();
        });
    }

    /** Outputs that play music, as listAudioOutputDevices of the WebView app: {id, name, channels}. */
    private List<String[]> audioDevices() {
        List<String[]> result = new ArrayList<>();
        result.add(new String[]{"", "Saída do sistema", "2"});
        if (audioManager == null) return result;
        for (AudioDeviceInfo info : audioManager.getDevices(AudioManager.GET_DEVICES_OUTPUTS)) {
            if (!musicOutput(info.getType())) continue;
            int channels = 0;
            for (int count : info.getChannelCounts()) channels = Math.max(channels, count);
            if (channels <= 0) channels = 2;
            result.add(new String[]{Integer.toString(info.getId()), deviceName(info), Integer.toString(Math.min(32, channels))});
        }
        return result;
    }

    private static boolean musicOutput(int type) {
        switch (type) {
            case AudioDeviceInfo.TYPE_BUILTIN_SPEAKER: case AudioDeviceInfo.TYPE_WIRED_HEADSET:
            case AudioDeviceInfo.TYPE_WIRED_HEADPHONES: case AudioDeviceInfo.TYPE_USB_DEVICE:
            case AudioDeviceInfo.TYPE_USB_HEADSET: case AudioDeviceInfo.TYPE_USB_ACCESSORY:
            case AudioDeviceInfo.TYPE_BLUETOOTH_A2DP: case AudioDeviceInfo.TYPE_BLE_HEADSET:
            case AudioDeviceInfo.TYPE_BLE_SPEAKER: case AudioDeviceInfo.TYPE_HDMI:
            case AudioDeviceInfo.TYPE_LINE_ANALOG: case AudioDeviceInfo.TYPE_LINE_DIGITAL:
            case AudioDeviceInfo.TYPE_AUX_LINE: case AudioDeviceInfo.TYPE_DOCK:
                return true;
            default:
                return false;
        }
    }

    private static String deviceName(AudioDeviceInfo info) {
        CharSequence productName = info.getProductName();
        String product = productName == null ? "" : productName.toString().trim();
        switch (info.getType()) {
            // The speaker comes with the phone's model name, which confuses.
            case AudioDeviceInfo.TYPE_BUILTIN_SPEAKER: return "Alto-falante";
            case AudioDeviceInfo.TYPE_WIRED_HEADSET:
            case AudioDeviceInfo.TYPE_WIRED_HEADPHONES: return "Fone com fio";
            default: return product.isEmpty() ? "Saída de áudio" : product;
        }
    }

    static String routeTitle(int start, int count) {
        return count == 2 ? (start + 1) + " + " + (start + 2) : (start + 1) + " · Mono";
    }

    // MARK: widgets

    private interface Choice { void chosen(int index); }

    /** BronzeStableMenu: the choices drop from the field, with the current one checked. */
    private void choose(View anchor, String[] choices, int selected, Choice choice) {
        if (busy || choices.length == 0) return;
        PopupMenu popup = new PopupMenu(new ContextThemeWrapper(getContext(), android.R.style.Theme_Material), anchor);
        for (int i = 0; i < choices.length; i++) popup.getMenu().add(0, i, i, choices[i]).setCheckable(true).setChecked(i == selected);
        popup.getMenu().setGroupCheckable(0, true, true);
        popup.setOnMenuItemClickListener(item -> { if (item.getItemId() != selected || selected < 0) choice.chosen(item.getItemId()); return true; });
        popup.show();
    }

    private void grid(LinearLayout body, List<View> cells, int spacing, int height) {
        for (int i = 0; i < cells.size(); i += 2) {
            LinearLayout line = row();
            line.addView(cells.get(i), weight(dp(12)));
            if (i + 1 < cells.size()) line.addView(cells.get(i + 1), weight(0));
            else line.addView(new View(getContext()), weight(0));
            body.addView(line, i == 0 ? new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, height) : spaced(height, spacing));
        }
    }

    private LinearLayout field(String title, View control, View detail) {
        LinearLayout field = new LinearLayout(getContext());
        field.setOrientation(LinearLayout.VERTICAL);
        field.setPadding(dp(6), dp(compact ? 2 : 4), dp(6), dp(compact ? 2 : 4));
        field.setBackground(fill(FIELD, 7));
        field.addView(text(title, compact ? 10 : 15, BRONZE_LIGHT));
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(compact ? 30 : 48));
        params.topMargin = dp(4);
        field.addView(control, params);
        if (detail != null) {
            LinearLayout.LayoutParams detailParams = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            detailParams.topMargin = dp(3);
            field.addView(detail, detailParams);
        }
        return field;
    }

    private LinearLayout card() {
        LinearLayout card = new LinearLayout(getContext());
        card.setPadding(dp(10), 0, dp(10), 0);
        card.setBackground(fill(FIELD, 7));
        return card;
    }

    private LinearLayout navigation(String title, String detail, boolean enabled, Runnable action) {
        LinearLayout card = card();
        card.setOrientation(LinearLayout.VERTICAL);
        card.setGravity(Gravity.CENTER_VERTICAL);
        card.addView(text(title, compact ? 14 : 16, 0xffffffff));
        TextView detailText = text(detail, 10, 0xffe0e0e0);
        detailText.setMaxLines(2);
        detailText.setEllipsize(TextUtils.TruncateAt.END);
        detailText.setPadding(0, dp(5), 0, 0);
        card.addView(detailText);
        card.setContentDescription(title);
        if (enabled) { card.setOnClickListener(v -> action.run()); pressable(card); }
        else card.setAlpha(0.5f);
        return card;
    }

    private LinearLayout toggle(String title, String detail, boolean on, Runnable action) {
        LinearLayout card = card();
        card.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout labels = new LinearLayout(getContext());
        labels.setOrientation(LinearLayout.VERTICAL);
        labels.addView(text(title, 14, 0xffffffff));
        TextView detailText = text(detail, 10, 0xffe0e0e0);
        detailText.setMaxLines(2);
        detailText.setEllipsize(TextUtils.TruncateAt.END);
        detailText.setPadding(0, dp(5), 0, 0);
        labels.addView(detailText);
        card.addView(labels, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1));
        FrameLayout capsule = new FrameLayout(getContext());
        capsule.setBackground(fill(on ? BRONZE : 0x668e8e93, 14));
        View knob = new View(getContext());
        GradientDrawable circle = new GradientDrawable();
        circle.setShape(GradientDrawable.OVAL);
        circle.setColor(0xffffffff);
        knob.setBackground(circle);
        capsule.addView(knob, new LayoutParams(dp(22), dp(22), Gravity.CENTER_VERTICAL | (on ? Gravity.END : Gravity.START)));
        capsule.setPadding(dp(3), 0, dp(3), 0);
        LinearLayout.LayoutParams capsuleParams = new LinearLayout.LayoutParams(dp(46), dp(28));
        capsuleParams.leftMargin = dp(12);
        card.addView(capsule, capsuleParams);
        card.setContentDescription(title + (on ? ", Ativado" : ", Desativado"));
        card.setOnClickListener(v -> action.run());
        pressable(card);
        return card;
    }

    private TextView menu(String title) {
        TextView view = text(title, 12, 0xffffffff);
        view.setGravity(Gravity.CENTER);
        view.setSingleLine(true);
        view.setEllipsize(TextUtils.TruncateAt.MIDDLE);
        view.setPadding(dp(6), 0, dp(6), 0);
        view.setBackground(fill(FIELD, 6));
        pressable(view);
        return view;
    }

    /** BronzeDeckButtonStyle grey. */
    private TextView button(String label) {
        TextView view = text(label, compact ? 11 : 13, 0xffffffff);
        view.setGravity(Gravity.CENTER);
        view.setSingleLine(true);
        view.setEllipsize(TextUtils.TruncateAt.END);
        GradientDrawable face = new GradientDrawable(GradientDrawable.Orientation.TL_BR, new int[]{BronzePlayerView.GREY[0], BronzePlayerView.GREY[1]});
        face.setCornerRadius(dp(7));
        face.setStroke(Math.max(1, dp(1)), BronzePlayerView.GREY[2]);
        view.setBackground(face);
        pressable(view);
        return view;
    }

    /** BronzeConfigActionStyle back. */
    private TextView action(String label) {
        TextView view = text(label, 15, 0xff000000);
        view.setGravity(Gravity.CENTER);
        GradientDrawable face = new GradientDrawable(GradientDrawable.Orientation.TL_BR, new int[]{0xffaaa6b0, 0xff77737e});
        face.setCornerRadius(dp(7));
        face.setStroke(Math.max(1, dp(1)), 0x4dffffff);
        view.setBackground(face);
        pressable(view);
        return view;
    }

    private void pressable(View view) {
        view.setOnTouchListener((v, event) -> {
            if (event.getActionMasked() == MotionEvent.ACTION_DOWN) v.setAlpha(0.75f);
            else if (event.getActionMasked() == MotionEvent.ACTION_UP || event.getActionMasked() == MotionEvent.ACTION_CANCEL) v.setAlpha(1);
            return false;
        });
    }

    private static void setEnabled(View view, boolean enabled) {
        view.setEnabled(enabled);
        if (view instanceof LinearLayout) {
            LinearLayout group = (LinearLayout) view;
            for (int i = 0; i < group.getChildCount(); i++) setEnabled(group.getChildAt(i), enabled);
        }
    }

    private Drawable fill(int color, float radius) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(color);
        shape.setCornerRadius(dp(radius));
        return shape;
    }

    private LinearLayout row() {
        LinearLayout row = new LinearLayout(getContext());
        row.setOrientation(LinearLayout.HORIZONTAL);
        return row;
    }

    private LinearLayout.LayoutParams weight(int rightMargin) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1);
        params.rightMargin = rightMargin;
        return params;
    }

    private LinearLayout.LayoutParams spaced(int height, int top) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, height);
        params.topMargin = top;
        return params;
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
