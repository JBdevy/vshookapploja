package com.hookdeveloper.hookkeys;

import android.app.AlertDialog;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.RectF;
import android.graphics.SweepGradient;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.LayerDrawable;
import android.text.TextUtils;
import android.text.format.Formatter;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;

import org.json.JSONObject;

import java.time.Instant;
import java.time.ZoneId;
import java.time.format.DateTimeFormatter;
import java.time.format.FormatStyle;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/** BronzeNativeSoundFontLibrary: categories, sounds, downloads and the user's SF2 for one module. */
final class BronzeLibraryView extends FrameLayout implements BronzeLibrary.Listener {
    interface Host {
        void closeLibrary();
        void unlockLibrary();
        void addSoundFont(int module);
    }

    private static final int USER_COLOR = 0xff7254bb, BRONZE_LIGHT = 0xfff0ad66, SURFACE = 0xff0f0f0f;
    private static final int DIALOG = android.R.style.Theme_Material_Dialog_Alert;
    private static final String USER = "User";

    private final BronzeDeck deck;
    private final BronzeLibrary library;
    private final Host host;
    private final float d;
    private final Typeface font;
    private int module;
    private String category = USER;
    private BronzeLibrary.Sound preview;
    private boolean selecting;
    private boolean compact;

    private final LinearLayout content;
    private final ScrollView categoryScroll, soundScroll;
    private final LinearLayout categoryList, soundList;
    private final LinearLayout header, status, right;
    private final FrameLayout overlay;
    private TextView statusName, statusPercent, statusBytes;
    private ProgressBar statusBar, statusOverall;
    private final Map<String, TextView> soundStatus = new HashMap<>();

    BronzeLibraryView(Context context, BronzeDeck deck, BronzeLibrary library, Host host) {
        super(context);
        this.deck = deck;
        this.library = library;
        this.host = host;
        d = getResources().getDisplayMetrics().density;
        font = Typeface.createFromAsset(context.getAssets(), "fonts/JetBrainsMono-ExtraBold.ttf");
        setBackgroundColor(SURFACE);
        setClickable(true);
        content = new LinearLayout(context);
        content.setOrientation(LinearLayout.VERTICAL);
        addView(content, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
        header = row();
        status = new LinearLayout(context);
        status.setOrientation(LinearLayout.VERTICAL);
        categoryScroll = new ScrollView(context);
        categoryList = new LinearLayout(context);
        categoryList.setOrientation(LinearLayout.VERTICAL);
        categoryScroll.addView(categoryList);
        soundScroll = new ScrollView(context);
        soundList = new LinearLayout(context);
        soundList.setOrientation(LinearLayout.VERTICAL);
        soundScroll.addView(soundList);
        right = new LinearLayout(context);
        right.setOrientation(LinearLayout.VERTICAL);
        overlay = new FrameLayout(context);
        overlay.setVisibility(GONE);
        overlay.setBackgroundColor(0xbf000000);
        overlay.setClickable(true);
        addView(overlay, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
        setContentDescription("Biblioteca");
    }

    void open(int module) {
        this.module = module;
        preview = null;
        selecting = false;
        BronzeLibrary.Sound current = library.sound(deck.soundKey[module]);
        List<BronzeLibrary.Folder> folders = library.folders(module);
        category = USER;
        if (current != null) {
            for (BronzeLibrary.Folder folder : folders) if (folder.categories.contains(current.category)) category = folder.id;
        } else if (deck.soundKey[module] == null && !folders.isEmpty()) category = folders.get(0).id;
        library.addListener(this);
        rebuild();
    }

    void close() {
        library.removeListener(this);
        overlay.setVisibility(GONE);
        overlay.removeAllViews();
    }

    boolean back() {
        if (preview != null) { preview = null; rebuild(); return true; }
        return false;
    }

    /** The module finished loading: the library closes once the chosen sound is in place. */
    void deckChanged() {
        if (getVisibility() != VISIBLE) return;
        if (selecting && deck.loadingModule < 0) {
            selecting = false;
            host.closeLibrary();
            return;
        }
        rebuild();
    }

    @Override public void libraryChanged() { if (getVisibility() == VISIBLE) rebuild(); }

    @Override public void libraryProgress() { if (getVisibility() == VISIBLE) updateProgress(); }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        post(this::rebuild);
    }

    // MARK: layout

    private void rebuild() {
        int height = getHeight() - getPaddingTop() - getPaddingBottom();
        compact = height <= 0 || height / d < 500;
        soundStatus.clear();
        content.removeAllViews();
        int pad = dp(12);
        content.setPadding(pad, pad, pad, pad);
        buildHeader();
        content.addView(header, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(compact ? 38 : 48)));
        if (library.downloading != null) {
            buildStatus(status);
            LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            params.topMargin = dp(8);
            content.addView(status, params);
        }
        if (library.error != null) {
            TextView error = text(library.error, 11, 0xffff9f0a);
            error.setMaxLines(3);
            LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            params.topMargin = dp(6);
            content.addView(error, params);
        }
        LinearLayout body = row();
        body.setGravity(Gravity.TOP);
        buildCategories();
        body.addView(detach(categoryScroll), new LinearLayout.LayoutParams(dp(compact ? 125 : 200), LinearLayout.LayoutParams.MATCH_PARENT));
        buildRight();
        LinearLayout.LayoutParams rightParams = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1);
        rightParams.leftMargin = dp(compact ? 6 : 12);
        body.addView(detach(right), rightParams);
        LinearLayout.LayoutParams bodyParams = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 0, 1);
        bodyParams.topMargin = dp(8);
        content.addView(body, bodyParams);
        TextView back = button("Voltar", new int[]{0xffaaa6b0, 0xff77737e, 0}, 0xff000000, compact ? 13 : 15);
        back.setOnClickListener(v -> host.closeLibrary());
        LinearLayout.LayoutParams backParams = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(compact ? 36 : 50));
        backParams.topMargin = dp(8);
        content.addView(back, backParams);
        buildOverlay();
    }

    private static View detach(View view) {
        if (view.getParent() instanceof ViewGroup) ((ViewGroup) view.getParent()).removeView(view);
        return view;
    }

    private void buildHeader() {
        header.removeAllViews();
        header.setGravity(Gravity.CENTER_VERTICAL);
        TextView title = text("Biblioteca", compact ? 18 : 24, BRONZE_LIGHT);
        header.addView(title, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        LinearLayout totals = new LinearLayout(getContext());
        totals.setOrientation(LinearLayout.VERTICAL);
        totals.setGravity(Gravity.CENTER);
        List<BronzeLibrary.Sound> all = library.available();
        totals.addView(text("Total - " + gigabytes(library.userBytes() + library.availableBytes()), compact ? 14 : 19, 0xffffffff));
        totals.addView(text(all.size() + " timbres", compact ? 10 : 13, BRONZE_LIGHT));
        for (int i = 0; i < totals.getChildCount(); i++) ((TextView) totals.getChildAt(i)).setGravity(Gravity.CENTER);
        header.addView(totals, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1));
        if (!library.unlocked) {
            TextView unlock = button(compact ? "Desbloquear" : "Desbloquear biblioteca", BronzePlayerView.BLUE, 0xffffffff, 12);
            unlock.setOnClickListener(v -> host.unlockLibrary());
            LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(dp(compact ? 120 : 200), LinearLayout.LayoutParams.MATCH_PARENT);
            params.rightMargin = dp(10);
            header.addView(unlock, params);
        }
        boolean finished = library.allInstalled();
        String label = library.downloading != null ? "Baixado " + library.completed + "/" + library.total
            : finished ? "Apagar biblioteca" : "Baixar tudo";
        TextView all1 = button(label, finished ? BronzePlayerView.RED : BronzePlayerView.GREEN, 0xffffffff, 12);
        boolean enabled = !all.isEmpty() && library.downloading == null;
        all1.setEnabled(enabled);
        all1.setAlpha(enabled ? 1 : 0.5f);
        all1.setOnClickListener(v -> {
            if (finished) confirmDeleteAll(all);
            else confirmDownloadAll(all);
        });
        header.addView(all1, new LinearLayout.LayoutParams(dp(compact ? 105 : 150), LinearLayout.LayoutParams.MATCH_PARENT));
    }

    private void confirmDownloadAll(List<BronzeLibrary.Sound> sounds) {
        new AlertDialog.Builder(getContext(), DIALOG)
            .setTitle("Baixar biblioteca?")
            .setMessage(sounds.size() + " timbres · Total - " + gigabytes(library.userBytes() + library.availableBytes())
                + ". Os timbres já instalados serão mantidos.")
            .setNegativeButton("Cancelar", null)
            .setPositiveButton("Baixar tudo", (dialog, which) -> library.download(sounds))
            .show();
    }

    private void confirmDeleteAll(List<BronzeLibrary.Sound> sounds) {
        new AlertDialog.Builder(getContext(), DIALOG)
            .setTitle("Apagar todos os timbres baixados?")
            .setMessage("Os timbres oficiais serão apagados deste aparelho. Módulos e presets que os usam ficarão sem esses timbres. Seus SF2 de User serão mantidos.")
            .setNegativeButton("Cancelar", null)
            .setPositiveButton("Apagar biblioteca", (dialog, which) -> remove(sounds))
            .show();
    }

    private void remove(List<BronzeLibrary.Sound> sounds) {
        if (deck.loadingModule >= 0 || library.downloading != null) {
            library.error = "Aguarde a operação atual terminar para apagar os timbres.";
            rebuild();
            return;
        }
        deck.forgetSounds(library.remove(sounds));
    }

    private void buildStatus(LinearLayout target) {
        target.removeAllViews();
        LinearLayout top = row();
        top.setGravity(Gravity.CENTER_VERTICAL);
        statusName = text(library.downloading.name, 11, 0xffffffff);
        statusName.setSingleLine(true);
        statusName.setEllipsize(TextUtils.TruncateAt.END);
        top.addView(statusName, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1));
        statusPercent = text("", 11, 0xffffffff);
        top.addView(statusPercent);
        TextView cancel = text("Cancelar", 11, BRONZE_LIGHT);
        cancel.setPadding(dp(10), dp(4), 0, dp(4));
        cancel.setOnClickListener(v -> library.cancel());
        top.addView(cancel);
        target.addView(top);
        statusBar = bar(0xff30d158);
        target.addView(statusBar, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(4)));
        statusBytes = text("", 9, 0x99ffffff);
        target.addView(statusBytes);
        statusOverall = null;
        if (library.total > 1) {
            statusOverall = bar(0xffcd7f32);
            target.addView(statusOverall, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(4)));
        }
        updateProgress();
    }

    private ProgressBar bar(int color) {
        ProgressBar bar = new ProgressBar(getContext(), null, android.R.attr.progressBarStyleHorizontal);
        bar.setMax(1000);
        bar.setProgressTintList(android.content.res.ColorStateList.valueOf(color));
        bar.setProgressBackgroundTintList(android.content.res.ColorStateList.valueOf(0x40ffffff));
        return bar;
    }

    private void updateProgress() {
        BronzeLibrary.Sound sound = library.downloading;
        if (sound == null || statusBar == null) return;
        double fraction = library.expected > 0 ? Math.min(1, library.received / (double) library.expected) : 0;
        String percent = library.expected > 0 ? Math.round(fraction * 100) + "%" : "Baixando…";
        statusPercent.setText(percent);
        statusBar.setProgress((int) Math.round(fraction * 1000));
        String bytes = Formatter.formatFileSize(getContext(), library.received)
            + (library.expected > 0 ? " / " + Formatter.formatFileSize(getContext(), library.expected) : "");
        if (library.total > 1) bytes += "   " + library.completed + "/" + library.total + " timbres · Total " + Math.round(library.overall() * 100) + "%";
        statusBytes.setText(bytes);
        if (statusOverall != null) statusOverall.setProgress((int) Math.round(library.overall() * 1000));
        TextView tile = soundStatus.get(sound.id);
        if (tile != null) tile.setText(percent);
        if (preview != null && preview.id.equals(sound.id)) {
            TextView previewStatus = soundStatus.get("preview");
            if (previewStatus != null) previewStatus.setText(percent + "   " + bytes);
        }
    }

    private void buildCategories() {
        categoryList.removeAllViews();
        int height = dp(compact ? 34 : 42);
        categoryList.addView(categoryButton(USER, USER, USER_COLOR), new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, height));
        View divider = new View(getContext());
        divider.setBackgroundColor(0xff808080);
        LinearLayout.LayoutParams line = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, Math.max(1, dp(1) / 2));
        line.topMargin = dp(5);
        categoryList.addView(divider, line);
        List<BronzeLibrary.Folder> folders = library.folders(module);
        for (int i = 0; i < folders.size(); i++) {
            BronzeLibrary.Folder value = folders.get(i);
            LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, height);
            params.topMargin = dp(5);
            categoryList.addView(categoryButton((i + 1) + " - " + value.name, value.id, value.color), params);
        }
        if (folders.isEmpty()) {
            TextView empty = text(library.catalogMessage.isEmpty() ? "Carregando…" : library.catalogMessage, 10, 0x99ffffff);
            empty.setPadding(0, dp(8), 0, 0);
            categoryList.addView(empty);
        }
    }

    private TextView categoryButton(String title, String id, int color) {
        boolean selected = id.equals(category);
        TextView view = text(title, 12, selected ? 0xff000000 : 0xffffffff);
        view.setGravity(Gravity.CENTER);
        view.setMaxLines(2);
        view.setPadding(dp(4), 0, dp(4), 0);
        view.setBackground(catalogSurface(selected ? 0xff2cf604 : color, selected));
        view.setOnClickListener(v -> { category = id; soundScroll.scrollTo(0, 0); rebuild(); });
        return view;
    }

    private void buildRight() {
        right.removeAllViews();
        int pad = dp(8);
        right.setPadding(pad, pad, pad, pad);
        GradientDrawable background = new GradientDrawable();
        background.setColor(0x38000000);
        background.setCornerRadius(dp(6));
        right.setBackground(background);
        boolean user = USER.equals(category);
        BronzeLibrary.Folder chosen = null;
        for (BronzeLibrary.Folder value : library.folders(module)) if (value.id.equals(category)) chosen = value;
        if (!user && chosen == null) { category = USER; user = true; }
        LinearLayout title = row();
        title.setGravity(Gravity.CENTER_VERTICAL);
        TextView name = text(user ? USER : chosen.name, compact ? 16 : 22, 0xffffffff);
        name.setSingleLine(true);
        name.setEllipsize(TextUtils.TruncateAt.END);
        title.addView(name, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1));
        title.addView(text(user ? "Total - " + gigabytes(library.userBytes()) : chosen.count() + " timbres", 11, 0x99ffffff));
        TextView clean = button("Clean", BronzePlayerView.RED, 0xffffffff, 12);
        clean.setOnClickListener(v -> {
            if (deck.loadingModule >= 0) return;
            deck.clearSound(module);
            host.closeLibrary();
        });
        LinearLayout.LayoutParams cleanParams = new LinearLayout.LayoutParams(dp(70), dp(30));
        cleanParams.leftMargin = dp(8);
        title.addView(clean, cleanParams);
        right.addView(title);
        soundList.removeAllViews();
        LinearLayout.LayoutParams scrollParams = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 0, 1);
        scrollParams.topMargin = dp(6);
        right.addView(detach(soundScroll), scrollParams);
        if (user) buildUser(); else buildSounds(chosen);
    }

    private void buildUser() {
        List<BronzeLibrary.UserFont> fonts = library.userFonts();
        List<View> tiles = new ArrayList<>();
        for (BronzeLibrary.UserFont entry : fonts) {
            LinearLayout tile = tile(USER_COLOR, entry.key.equals(deck.soundKey[module]));
            TextView name = text(entry.name, compact ? 11 : 14, 0xff000000);
            name.setGravity(Gravity.CENTER);
            name.setMaxLines(2);
            tile.addView(name);
            tile.setOnClickListener(v -> select(entry.key, entry.name, entry.file));
            tile.setOnLongClickListener(v -> { confirmRemoveUser(entry); return true; });
            tiles.add(tile);
        }
        grid(tiles, dp(compact ? 40 : 46));
        if (fonts.isEmpty()) {
            TextView empty = text("Nenhum SF2 adicionado.", 12, 0x99ffffff);
            empty.setGravity(Gravity.CENTER);
            empty.setPadding(0, dp(20), 0, dp(20));
            soundList.addView(empty);
        }
        LinearLayout add = row();
        add.setGravity(Gravity.CENTER_VERTICAL);
        add.setPadding(dp(14), 0, dp(14), 0);
        add.setBackground(deckSurface(BronzePlayerView.GREEN));
        TextView label = text("Add SF2", 14, 0xffffffff);
        add.addView(label, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1));
        add.addView(text("+", 24, 0xffffffff));
        add.setOnClickListener(v -> {
            if (deck.loadingModule >= 0) return;
            selecting = true;
            host.addSoundFont(module);
        });
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(compact ? 34 : 46));
        params.topMargin = dp(6);
        right.addView(add, params);
    }

    private void confirmRemoveUser(BronzeLibrary.UserFont entry) {
        new AlertDialog.Builder(getContext(), DIALOG)
            .setTitle("Apagar SF2?")
            .setMessage("O SF2 será apagado deste dispositivo e retirado dos presets que o utilizam.")
            .setNegativeButton("Cancelar", null)
            .setPositiveButton("Apagar", (dialog, which) -> {
                if (deck.loadingModule >= 0) return;
                java.util.Set<String> keys = java.util.Collections.singleton(entry.key);
                deck.forgetSounds(keys);
                if (!library.removeUser(entry)) { library.error = "Não foi possível apagar o SF2."; rebuild(); }
            })
            .show();
    }

    private void buildSounds(BronzeLibrary.Folder chosen) {
        int height = dp(soundScroll.getHeight() > 0 && soundScroll.getHeight() < dp(300) ? 40 : 46);
        for (BronzeLibrary.Section section : chosen.sections) {
            if (section.name != null) addBand(section);
            else if (soundList.getChildCount() > 0) addGap();
            grid(soundTiles(section.sounds), height);
        }
        if (chosen.sections.isEmpty()) {
            TextView empty = text("Nenhum timbre nesta categoria.", 12, 0x99ffffff);
            empty.setGravity(Gravity.CENTER);
            empty.setPadding(0, dp(20), 0, dp(20));
            soundList.addView(empty);
        }
    }

    private void addGap() {
        soundList.addView(new View(getContext()), new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(6)));
    }

    /** The band with the category name that separates the sounds of a folder. */
    private void addBand(BronzeLibrary.Section section) {
        if (soundList.getChildCount() > 0) addGap();
        // Name on an orange tag lying down (rounded left, pointed right), then a dotted line.
        LinearLayout band = row();
        band.setGravity(Gravity.CENTER_VERTICAL);
        TextView name = text(section.name, compact ? 12 : 15, 0xff000000);
        name.setSingleLine(true);
        name.setEllipsize(TextUtils.TruncateAt.END);
        name.setGravity(Gravity.CENTER_VERTICAL);
        final int point = dp(compact ? 11 : 14);
        name.setPadding(dp(10), 0, dp(6) + point, 0);
        name.setBackground(new android.graphics.drawable.Drawable() {
            private final android.graphics.Paint paint = new android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG);
            private final android.graphics.Path tag = new android.graphics.Path();
            { paint.setColor(0xfff5821f); }
            @Override public void draw(android.graphics.Canvas canvas) {
                android.graphics.Rect b = getBounds();
                float w = b.width(), h = b.height(), r = Math.min(dp(5), h / 2f);
                tag.reset();
                tag.moveTo(r, 0);
                tag.lineTo(w - point, 0);
                tag.lineTo(w, h / 2f);
                tag.lineTo(w - point, h);
                tag.lineTo(r, h);
                tag.arcTo(new android.graphics.RectF(0, h - 2 * r, 2 * r, h), 90, 90);
                tag.lineTo(0, r);
                tag.arcTo(new android.graphics.RectF(0, 0, 2 * r, 2 * r), 180, 90);
                tag.close();
                canvas.save();
                canvas.translate(b.left, b.top);
                canvas.drawPath(tag, paint);
                canvas.restore();
            }
            @Override public void setAlpha(int alpha) { paint.setAlpha(alpha); }
            @Override public void setColorFilter(android.graphics.ColorFilter filter) { paint.setColorFilter(filter); }
            @Override public int getOpacity() { return android.graphics.PixelFormat.TRANSLUCENT; }
        });
        band.addView(name, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.MATCH_PARENT));
        View dots = new View(getContext()) {
            private final android.graphics.Paint paint = new android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG);
            {
                paint.setColor(0xfff5821f);
                paint.setStrokeWidth(dp(2));
                paint.setStrokeCap(android.graphics.Paint.Cap.ROUND);
                paint.setPathEffect(new android.graphics.DashPathEffect(new float[] { 0.1f, dp(5) }, 0));
            }
            @Override protected void onDraw(android.graphics.Canvas canvas) {
                canvas.drawLine(dp(8), getHeight() / 2f, getWidth() - dp(1), getHeight() / 2f, paint);
            }
        };
        band.addView(dots, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1));
        soundList.addView(band, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(compact ? 22 : 28)));
        addGap();
    }

    private List<View> soundTiles(List<BronzeLibrary.Sound> sounds) {
        List<View> tiles = new ArrayList<>();
        for (BronzeLibrary.Sound sound : sounds) {
            boolean installed = library.installed(sound), locked = !library.canAccess(sound);
            boolean current = !locked && installed && sound.key.equals(deck.soundKey[module]);
            LinearLayout tile = tile(sound.color, current);
            if (!current && sound.id.equals(library.downloaded)) tile.setForeground(highlight(0xffffffff));
            TextView name = text(sound.name, 12, 0xff000000);
            name.setGravity(Gravity.CENTER);
            name.setMaxLines(2);
            tile.addView(name);
            String label;
            int color = 0xffffffff;
            if (locked) label = "🔒 Desbloquear";
            else if (library.downloading != null && library.downloading.id.equals(sound.id)) label = "Baixando…";
            else if (library.queued(sound)) label = "Aguardando";
            else if (installed) { label = "No dispositivo"; color = 0xff8dffb4; }
            else { label = "Baixar"; color = 0xb3ffffff; }
            TextView state = text(label, 9, color);
            state.setGravity(Gravity.CENTER);
            state.setSingleLine(true);
            tile.addView(state);
            soundStatus.put(sound.id, state);
            tile.setOnClickListener(v -> {
                if (locked) { host.unlockLibrary(); return; }
                library.downloaded = null;
                if (installed) select(sound.key, sound.name, library.file(sound));
                else { preview = sound; rebuild(); }
            });
            tile.setOnLongClickListener(v -> {
                if (locked) host.unlockLibrary(); else { preview = sound; rebuild(); }
                return true;
            });
            tiles.add(tile);
        }
        return tiles;
    }

    private void grid(List<View> tiles, int height) {
        for (int start = 0; start < tiles.size(); start += 4) {
            LinearLayout line = row();
            for (int i = 0; i < 4; i++) {
                LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(0, height, 1);
                if (i > 0) params.leftMargin = dp(6);
                if (start + i < tiles.size()) line.addView(tiles.get(start + i), params);
                else line.addView(new View(getContext()), params);
            }
            LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, height);
            if (start > 0) params.topMargin = dp(6);
            soundList.addView(line, params);
        }
    }

    private void select(String key, String name, java.io.File file) {
        if (deck.loadingModule >= 0 || file == null || !file.isFile()) return;
        if (key.equals(deck.soundKey[module])) { host.closeLibrary(); return; }
        library.downloaded = null;
        selecting = true;
        JSONObject defaults = library.moduleDefaults(module, deck.soundKey[module], key, deck.factorySettings(module));
        deck.loadSound(module, key, name, file, defaults, () -> { });
    }

    /** The added SF2 was copied: it is chosen for the module like a tapped one. */
    void imported(BronzeLibrary.UserFont entry, String error) {
        if (entry == null) {
            selecting = false;
            if (error != null) {
                new AlertDialog.Builder(getContext(), DIALOG).setTitle("Biblioteca SF2").setMessage(error)
                    .setPositiveButton("OK", null).show();
            }
            return;
        }
        category = USER;
        select(entry.key, entry.name, entry.file);
    }

    void importCancelled() { selecting = false; }

    // MARK: preview and loading overlays

    private void buildOverlay() {
        overlay.removeAllViews();
        if (deck.loadingModule == module) {
            TextView loading = text("Carregando timbre…", 16, 0xffffffff);
            loading.setPadding(dp(30), dp(30), dp(30), dp(30));
            GradientDrawable box = new GradientDrawable();
            box.setColor(0xff171717);
            box.setCornerRadius(dp(8));
            loading.setBackground(box);
            overlay.addView(loading, new LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT, Gravity.CENTER));
            overlay.setVisibility(VISIBLE);
            return;
        }
        if (preview == null) { overlay.setVisibility(GONE); return; }
        BronzeLibrary.Sound sound = preview;
        boolean installed = library.installed(sound);
        LinearLayout panel = new LinearLayout(getContext());
        panel.setOrientation(LinearLayout.VERTICAL);
        int pad = dp(18);
        panel.setPadding(pad, pad, pad, pad);
        GradientDrawable box = new GradientDrawable();
        box.setColor(0xff171717);
        box.setCornerRadius(dp(10));
        panel.setBackground(box);
        panel.setClickable(true);
        LinearLayout top = row();
        top.setGravity(Gravity.CENTER_VERTICAL);
        View capsule = new View(getContext());
        GradientDrawable pill = new GradientDrawable();
        pill.setColor(sound.color);
        pill.setCornerRadius(dp(5));
        capsule.setBackground(pill);
        top.addView(capsule, new LinearLayout.LayoutParams(dp(10), dp(46)));
        LinearLayout names = new LinearLayout(getContext());
        names.setOrientation(LinearLayout.VERTICAL);
        names.setPadding(dp(10), 0, 0, 0);
        names.addView(text(installed ? "Salvo neste dispositivo" : "Disponível para download", 11, 0x99ffffff));
        names.addView(text(sound.name, 22, 0xffffffff));
        top.addView(names);
        panel.addView(top);
        int gap = dp(compact ? 8 : 18);
        String date = date(sound.published);
        if (date != null) panel.addView(spaced(text(date, 12, 0x99ffffff), gap));
        if (sound.bytes > 0) panel.addView(spaced(text(Formatter.formatFileSize(getContext(), sound.bytes), 14, BRONZE_LIGHT), date == null ? gap : dp(4)));
        LinearLayout actions = row();
        if (installed) {
            TextView choose = button("Selecionar", BronzePlayerView.GREEN, 0xffffffff, 14);
            boolean ready = deck.loadingModule < 0 && deck.engine == BronzeDeck.Engine.READY;
            choose.setEnabled(ready);
            choose.setAlpha(ready ? 1 : 0.5f);
            choose.setOnClickListener(v -> { preview = null; select(sound.key, sound.name, library.file(sound)); });
            actions.addView(choose, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1));
            TextView delete = button("Apagar", BronzePlayerView.RED, 0xffffffff, 14);
            delete.setOnClickListener(v -> remove(java.util.Collections.singletonList(sound)));
            LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1);
            params.leftMargin = dp(12);
            actions.addView(delete, params);
        } else {
            boolean active = library.downloading != null && library.downloading.id.equals(sound.id);
            TextView download = button(active ? "Baixando…" : library.queued(sound) ? "Na fila" : "Baixar", BronzePlayerView.GREEN, 0xffffffff, 14);
            download.setOnClickListener(v -> library.download(java.util.Collections.singletonList(sound)));
            boolean enabled = !library.queued(sound);
            download.setEnabled(enabled);
            download.setAlpha(enabled ? 1 : 0.6f);
            actions.addView(download, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1));
        }
        LinearLayout.LayoutParams actionParams = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(compact ? 42 : 52));
        actionParams.topMargin = gap;
        panel.addView(actions, actionParams);
        if (library.downloading != null && library.downloading.id.equals(sound.id)) {
            TextView state = text("", 11, 0xffffffff);
            soundStatus.put("preview", state);
            panel.addView(spaced(state, dp(8)));
        }
        if (library.error != null) {
            TextView error = text(library.error, 11, 0xffff9f0a);
            error.setMaxLines(3);
            panel.addView(spaced(error, dp(8)));
        }
        TextView back = button("Voltar", new int[]{0xffaaa6b0, 0xff77737e, 0}, 0xff000000, 13);
        back.setOnClickListener(v -> { preview = null; rebuild(); });
        LinearLayout.LayoutParams backParams = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(36));
        backParams.topMargin = gap;
        panel.addView(back, backParams);
        ScrollView scroll = new ScrollView(getContext());
        scroll.addView(panel);
        LayoutParams params = new LayoutParams(Math.min(dp(640), getWidth() - dp(48)), LayoutParams.WRAP_CONTENT, Gravity.CENTER);
        overlay.addView(scroll, params);
        overlay.setVisibility(VISIBLE);
        updateProgress();
    }

    private View spaced(View view, int top) {
        view.setPadding(view.getPaddingLeft(), top, view.getPaddingRight(), view.getPaddingBottom());
        return view;
    }

    private static String date(String iso) {
        if (iso == null || iso.isEmpty()) return null;
        try {
            return DateTimeFormatter.ofLocalizedDate(FormatStyle.LONG).withLocale(Locale.getDefault())
                .format(Instant.parse(iso).atZone(ZoneId.systemDefault()));
        } catch (Exception error) {
            return null;
        }
    }

    // MARK: widgets

    private int dp(float value) { return Math.round(value * d); }

    private LinearLayout row() {
        LinearLayout row = new LinearLayout(getContext());
        row.setOrientation(LinearLayout.HORIZONTAL);
        return row;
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

    private TextView button(String label, int[] palette, int textColor, float size) {
        TextView view = text(label, size, textColor);
        view.setGravity(Gravity.CENTER);
        view.setSingleLine(true);
        view.setEllipsize(TextUtils.TruncateAt.END);
        view.setPadding(dp(6), 0, dp(6), 0);
        view.setBackground(deckSurface(palette));
        view.setOnTouchListener((v, event) -> {
            if (event.getActionMasked() == MotionEvent.ACTION_DOWN) v.setAlpha(v.isEnabled() ? 0.75f : v.getAlpha());
            else if (event.getActionMasked() == MotionEvent.ACTION_UP || event.getActionMasked() == MotionEvent.ACTION_CANCEL) v.setAlpha(v.isEnabled() ? 1 : 0.5f);
            return false;
        });
        return view;
    }

    private Drawable deckSurface(int[] palette) {
        GradientDrawable face = new GradientDrawable(GradientDrawable.Orientation.TL_BR, new int[]{palette[0], palette[1]});
        face.setCornerRadius(dp(7));
        if (palette.length > 2 && palette[2] != 0) face.setStroke(Math.max(1, dp(1)), palette[2]);
        return face;
    }

    private LinearLayout tile(int color, boolean current) {
        LinearLayout tile = new LinearLayout(getContext());
        tile.setOrientation(LinearLayout.VERTICAL);
        tile.setGravity(Gravity.CENTER);
        tile.setPadding(dp(4), dp(2), dp(4), dp(2));
        tile.setBackground(catalogSurface(color, false));
        if (current) tile.setForeground(new RainbowBorder(dp(3), dp(7)));
        return tile;
    }

    /** BronzeCatalogSurface: the colour under a light-to-dark diagonal sheen, with a matching edge. */
    private Drawable catalogSurface(int color, boolean selected) {
        GradientDrawable base = new GradientDrawable();
        base.setColor(color);
        base.setCornerRadius(dp(7));
        GradientDrawable sheen = new GradientDrawable(GradientDrawable.Orientation.TL_BR, new int[]{0x3dffffff, 0x0affffff, 0x9e000000});
        sheen.setCornerRadius(dp(7));
        sheen.setStroke(selected ? dp(2) : Math.max(1, dp(1)), selected ? 0xffffffff : (color & 0x00ffffff) | 0xcc000000);
        return new LayerDrawable(new Drawable[]{base, sheen});
    }

    private Drawable highlight(int color) {
        GradientDrawable ring = new GradientDrawable();
        ring.setColor(Color.TRANSPARENT);
        ring.setCornerRadius(dp(7));
        ring.setStroke(dp(2), color);
        return ring;
    }

    private static String gigabytes(long bytes) { return String.format(Locale.US, "%.2f GB", bytes / 1073741824.0); }

    /** BronzePresetHighlight: a turning rainbow edge around the module's current sound. */
    private static final class RainbowBorder extends Drawable {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final RectF rect = new RectF();
        private final float width, radius;

        RainbowBorder(float width, float radius) {
            this.width = width;
            this.radius = radius;
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(width);
        }

        @Override
        public void draw(Canvas canvas) {
            rect.set(getBounds());
            rect.inset(width / 2, width / 2);
            long time = android.os.SystemClock.uptimeMillis();
            float phase = (time % 3000) / 3000f;
            SweepGradient gradient = new SweepGradient(rect.centerX(), rect.centerY(),
                new int[]{0xffff3b30, 0xffffcc00, 0xff34c759, 0xff32ade6, 0xff007aff, 0xffaf52de, 0xffff3b30}, null);
            android.graphics.Matrix matrix = new android.graphics.Matrix();
            matrix.setRotate(phase * 360, rect.centerX(), rect.centerY());
            gradient.setLocalMatrix(matrix);
            paint.setShader(gradient);
            paint.setAlpha(Math.round(255 * (0.72f + 0.28f * (float) Math.cos(phase * Math.PI * 2))));
            canvas.drawRoundRect(rect, radius, radius, paint);
            scheduleSelf(this::invalidateSelf, android.os.SystemClock.uptimeMillis() + 50);
        }

        @Override public void setAlpha(int alpha) { }
        @Override public void setColorFilter(ColorFilter filter) { }
        @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
    }
}
