package com.hookdeveloper.hookkeys;

import android.app.AlertDialog;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.LayerDrawable;
import android.text.InputFilter;
import android.text.TextUtils;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.ArrayList;
import java.util.List;

/**
 * BronzeNativePlaylistSidebar: the side list opened by the Bronze Keys logo, with the
 * set menu, Repeat, Auto, Add-BL blocks and Edit (drag to reorder).
 */
final class BronzePlaylistSidebar extends FrameLayout {
    private static final int SURFACE = 0xff0f0f0f, SECONDARY = 0x99ffffff;
    private static final int DIALOG = android.R.style.Theme_Material_Dialog_Alert;
    private final BronzeDeck deck;
    private final float d;
    private final Typeface font;
    private final LinearLayout content;
    private boolean setsOpen;
    private boolean editing;
    private LinearLayout rows;
    private ScrollView rowsScroll;
    private View dragged;
    private float dragOffset;

    BronzePlaylistSidebar(Context context, BronzeDeck deck) {
        super(context);
        this.deck = deck;
        d = getResources().getDisplayMetrics().density;
        font = Typeface.createFromAsset(context.getAssets(), "fonts/JetBrainsMono-ExtraBold.ttf");
        GradientDrawable surface = new GradientDrawable();
        surface.setColor(SURFACE);
        surface.setCornerRadius(5 * d);
        setBackground(surface);
        setClipToOutline(true);
        setClickable(true);
        content = new LinearLayout(context);
        content.setOrientation(LinearLayout.VERTICAL);
        addView(content, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
        setContentDescription("Playlist lateral");
    }

    void shown() {
        setsOpen = false;
        editing = false;
        rebuild();
    }

    void deckChanged() {
        // A drag keeps its own views until the finger lifts.
        if (getVisibility() != VISIBLE || dragged != null) return;
        rebuild();
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        if (w != oldw || h != oldh) post(this::rebuild);
    }

    private BronzePlaylists model() { return deck.playlists; }
    private boolean busy() { return deck.importingMedia || deck.loadingTrack; }

    void rebuild() {
        int scroll = rowsScroll != null ? rowsScroll.getScrollY() : 0;
        content.removeAllViews();
        rows = null;
        rowsScroll = null;
        boolean compact = getHeight() > 0 && getHeight() < 500 * d;
        int pad = dp(8);
        content.setPadding(pad, pad, pad, pad);
        BronzePlaylists.Playlist playlist = model().scopePlaylist();
        String scope = model().scope;

        TextView sets = button((playlist == null ? "All" : playlist.name), BronzePlayerView.GREY, 12);
        sets.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
        sets.setPadding(dp(10), 0, dp(10), 0);
        sets.setCompoundDrawablesRelativeWithIntrinsicBounds(null, null, new Chevron(), null);
        sets.setOnClickListener(v -> { setsOpen = !setsOpen; rebuild(); });
        content.addView(sets, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(compact ? 34 : 40)));

        boolean repeat = playlist != null ? playlist.repeatEnabled : model().sidebarRepeat;
        boolean auto = playlist != null ? playlist.autoAdvance : model().sidebarAuto;
        LinearLayout options = new LinearLayout(getContext());
        LinearLayout.LayoutParams optionsParams = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(compact ? 38 : 48));
        optionsParams.topMargin = dp(8);
        content.addView(options, optionsParams);
        TextView repeatButton = button("", repeat ? BronzePlayerView.GREEN : BronzePlayerView.RED, 12);
        repeatButton.setBackground(new LayerDrawable(new Drawable[]{repeatButton.getBackground(), new RepeatGlyph()}));
        repeatButton.setContentDescription("Repetir música");
        repeatButton.setOnClickListener(v -> deck.setPlaylistOptions(!repeat, auto));
        TextView autoButton = button("Auto", auto ? BronzePlayerView.YELLOW : BronzePlayerView.RED, compact ? 11 : 12);
        autoButton.setOnClickListener(v -> deck.setPlaylistOptions(repeat, !auto));
        TextView block = button("Add-BL", BronzePlayerView.PURPLE, compact ? 11 : 12);
        block.setOnClickListener(v -> addBlock());
        TextView edit = button("Edit", editing ? BronzePlayerView.GREEN : BronzePlayerView.RED, compact ? 11 : 12);
        edit.setOnClickListener(v -> { editing = !editing; rebuild(); });
        TextView[] optionViews = {repeatButton, autoButton, block, edit};
        for (int i = 0; i < optionViews.length; i++) {
            LinearLayout.LayoutParams params = i == 0
                ? new LinearLayout.LayoutParams(dp(compact ? 36 : 44), LinearLayout.LayoutParams.MATCH_PARENT)
                : new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1);
            if (i < optionViews.length - 1) params.rightMargin = dp(5);
            options.addView(optionViews[i], params);
        }

        FrameLayout stack = new FrameLayout(getContext());
        LinearLayout.LayoutParams stackParams = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 0, 1);
        stackParams.topMargin = dp(8);
        content.addView(stack, stackParams);
        rowsScroll = new ScrollView(getContext());
        rowsScroll.setVerticalScrollBarEnabled(false);
        rows = new LinearLayout(getContext());
        rows.setOrientation(LinearLayout.VERTICAL);
        rowsScroll.addView(rows);
        stack.addView(rowsScroll, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
        List<Object[]> tracks = model().sidebarTracks();
        List<BronzePlaylists.Block> blocks = model().scopeBlocks();
        int rowHeight = dp(compact ? 38 : 48);
        int number = 0;
        for (String id : model().sidebarItems()) {
            View row = null;
            for (BronzePlaylists.Block entry : blocks) if (entry.id.equals(id)) row = blockRow(entry, scope);
            if (row == null) for (Object[] entry : tracks) {
                BronzePlaylists.Track track = (BronzePlaylists.Track) entry[1];
                if (track.id.equals(id)) row = trackRow((BronzePlaylists.Playlist) entry[0], track, ++number, scope);
            }
            if (row == null) continue;
            row.setTag(id);
            if (editing) dragOnTouch(row);
            LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, rowHeight);
            params.bottomMargin = dp(5);
            rows.addView(row, params);
        }
        if (rows.getChildCount() == 0) {
            TextView empty = text("Nenhuma música adicionada.", 12, SECONDARY);
            empty.setGravity(Gravity.CENTER);
            empty.setPadding(0, dp(24), 0, dp(24));
            rows.addView(empty, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        }
        rowsScroll.post(() -> { if (rowsScroll != null) rowsScroll.scrollTo(0, scroll); });

        if (setsOpen) {
            ScrollView menuScroll = new ScrollView(getContext());
            GradientDrawable menuFace = new GradientDrawable();
            menuFace.setColor(SURFACE);
            menuFace.setCornerRadius(dp(8));
            menuFace.setStroke(Math.max(1, dp(1)), 0x33ffffff);
            menuScroll.setBackground(menuFace);
            LinearLayout menu = new LinearLayout(getContext());
            menu.setOrientation(LinearLayout.VERTICAL);
            menu.setPadding(dp(7), dp(7), dp(7), dp(7));
            menuScroll.addView(menu);
            int setHeight = dp(compact ? 34 : 40);
            menu.addView(setButton("All", "all"), new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, setHeight));
            View divider = new View(getContext());
            divider.setBackgroundColor(0x33ffffff);
            LinearLayout.LayoutParams dividerParams = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, Math.max(1, dp(0.5f)));
            dividerParams.setMargins(0, dp(5), 0, dp(5));
            menu.addView(divider, dividerParams);
            for (BronzePlaylists.Playlist list : model().playlists) {
                LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, setHeight);
                params.bottomMargin = dp(5);
                menu.addView(setButton(list.name, list.id), params);
            }
            stack.addView(menuScroll, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.WRAP_CONTENT, Gravity.TOP));
        }
        if (busy()) {
            TextView progress = text("Carregando…", 11, 0xfff0ad66);
            progress.setGravity(Gravity.CENTER);
            LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, dp(18));
            params.topMargin = dp(4);
            content.addView(progress, params);
        }
    }

    // MARK: rows

    private View trackRow(BronzePlaylists.Playlist list, BronzePlaylists.Track track, int number, String scope) {
        boolean selected = track.id.equals(deck.trackId);
        LinearLayout row = row(String.valueOf(number), track.name, selected ? BronzePlayerView.GREEN : BronzePlayerView.GREY);
        if (!editing) {
            row.setOnClickListener(v -> {
                if (busy()) return;
                deck.selectPlaylist(list.id, true);
                deck.selectUserTrack(track.id, false);
            });
            row.setOnLongClickListener(v -> {
                if (busy()) return true;
                boolean all = "all".equals(scope);
                new AlertDialog.Builder(getContext(), DIALOG).setTitle(track.name)
                    .setNegativeButton("Cancelar", null)
                    .setPositiveButton(all ? "Apagar música da biblioteca" : "Retirar da playlist", (dialog, which) -> {
                        if (all) deck.removeLibraryTrack(track.id); else deck.removeTrack(track.id, list.id);
                    }).show();
                return true;
            });
        }
        return row;
    }

    private View blockRow(BronzePlaylists.Block block, String scope) {
        LinearLayout row = row("–", block.name, BronzePlayerView.PURPLE);
        if (!editing) {
            row.setOnClickListener(v -> renameBlock(block));
            row.setOnLongClickListener(v -> {
                new AlertDialog.Builder(getContext(), DIALOG).setTitle(block.name)
                    .setItems(new String[]{"Renomear", "Apagar bloco"}, (dialog, which) -> {
                        if (which == 0) { renameBlock(block); return; }
                        model().blocks.removeIf(entry -> entry.id.equals(block.id));
                        List<String> order = model().order.get(scope);
                        if (order != null) order.remove(block.id);
                        deck.sidebarChanged();
                    }).show();
                return true;
            });
        }
        return row;
    }

    private LinearLayout row(String number, String name, int[] palette) {
        LinearLayout row = new LinearLayout(getContext());
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setPadding(dp(9), 0, dp(9), 0);
        row.setBackground(face(palette, palette == BronzePlayerView.GREEN));
        TextView index = text(number, 12, SECONDARY);
        row.addView(index, new LinearLayout.LayoutParams(dp(27), LinearLayout.LayoutParams.WRAP_CONTENT));
        TextView title = text(name, 12, 0xffffffff);
        title.setSingleLine(true);
        title.setEllipsize(TextUtils.TruncateAt.END);
        LinearLayout.LayoutParams titleParams = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1);
        titleParams.leftMargin = dp(7);
        row.addView(title, titleParams);
        if (editing) {
            TextView handle = text("≡", 16, SECONDARY);
            LinearLayout.LayoutParams handleParams = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            handleParams.leftMargin = dp(7);
            row.addView(handle, handleParams);
        }
        pressable(row);
        return row;
    }

    /** Edit mode: a row follows the finger and the others make room; the order is kept on release. */
    private void dragOnTouch(View row) {
        row.setOnTouchListener((v, event) -> {
            switch (event.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    dragged = v;
                    dragOffset = v.getTop() + event.getY() - event.getRawY();
                    v.setAlpha(0.6f);
                    v.getParent().requestDisallowInterceptTouchEvent(true);
                    return true;
                case MotionEvent.ACTION_MOVE: {
                    if (dragged != v || rows == null) return true;
                    // The finger's place in the list; rows share one height, so slots follow it.
                    float y = event.getRawY() + dragOffset;
                    int from = rows.indexOfChild(v);
                    int to = from;
                    for (int i = 0; i < rows.getChildCount(); i++) {
                        View child = rows.getChildAt(i);
                        if (y >= child.getTop() && y < child.getBottom()) { to = i; break; }
                    }
                    if (y < 0) to = 0;
                    if (y >= rows.getHeight()) to = rows.getChildCount() - 1;
                    // Removing the touched row would cancel its touch: its neighbours move instead.
                    while (from != to) {
                        int next = from + (to > from ? 1 : -1);
                        View neighbour = rows.getChildAt(next);
                        rows.removeViewAt(next);
                        rows.addView(neighbour, from);
                        from = next;
                    }
                    return true;
                }
                case MotionEvent.ACTION_UP:
                case MotionEvent.ACTION_CANCEL:
                    v.setAlpha(1);
                    if (dragged == v) {
                        // Rebuilding inside this touch would drop the views it is still using.
                        post(() -> { dragged = null; commitOrder(); });
                    }
                    return true;
            }
            return false;
        });
    }

    private void commitOrder() {
        if (rows == null) return;
        List<String> order = new ArrayList<>();
        for (int i = 0; i < rows.getChildCount(); i++) {
            Object tag = rows.getChildAt(i).getTag();
            if (tag instanceof String) order.add((String) tag);
        }
        String scope = model().scope;
        model().order.put(scope, order);
        BronzePlaylists.Playlist list = model().scopePlaylist();
        if (list != null) {
            List<BronzePlaylists.Track> sorted = new ArrayList<>();
            for (String id : order) for (BronzePlaylists.Track track : list.tracks) if (track.id.equals(id)) sorted.add(track);
            for (BronzePlaylists.Track track : list.tracks) if (!sorted.contains(track)) sorted.add(track);
            list.tracks = sorted;
        }
        deck.sidebarChanged();
    }

    private void addBlock() {
        String scope = model().scope;
        List<String> current = model().sidebarItems();
        BronzePlaylists.Block block = new BronzePlaylists.Block();
        block.scope = scope;
        block.name = "Bloco " + (model().scopeBlocks().size() + 1);
        model().blocks.add(block);
        current.add(block.id);
        model().order.put(scope, current);
        deck.sidebarChanged();
    }

    private void renameBlock(BronzePlaylists.Block block) {
        EditText field = new EditText(getContext());
        field.setSingleLine(true);
        field.setText(block.name);
        field.setSelectAllOnFocus(true);
        field.setFilters(new InputFilter[]{new InputFilter.LengthFilter(120)});
        FrameLayout frame = new FrameLayout(getContext());
        frame.setPadding(dp(20), dp(8), dp(20), 0);
        frame.addView(field);
        new AlertDialog.Builder(getContext(), DIALOG).setTitle("Nome do bloco").setView(frame)
            .setNegativeButton("Cancelar", null)
            .setPositiveButton("Salvar", (dialog, which) -> {
                block.name = BronzePlaylists.name(field.getText().toString(), "Bloco");
                deck.sidebarChanged();
            }).show();
    }

    private TextView setButton(String title, String id) {
        boolean selected = id.equals(model().scope);
        TextView view = button(title, selected ? BronzePlayerView.GREEN : BronzePlayerView.GREY, 12);
        view.setOnClickListener(v -> {
            if (busy()) return;
            setsOpen = false;
            editing = false;
            deck.selectPlaylist("all".equals(id) ? BronzePlaylists.LIBRARY : id, false);
            rebuild();
        });
        return view;
    }

    // MARK: styles

    private TextView button(String label, int[] palette, float size) {
        TextView view = text(label, size, 0xffffffff);
        view.setGravity(Gravity.CENTER);
        view.setSingleLine(true);
        view.setEllipsize(TextUtils.TruncateAt.END);
        view.setPadding(dp(1), 0, dp(1), 0);
        view.setBackground(face(palette, false));
        pressable(view);
        return view;
    }

    private GradientDrawable face(int[] palette, boolean bright) {
        GradientDrawable face = new GradientDrawable(GradientDrawable.Orientation.TL_BR, new int[]{palette[0], palette[1]});
        face.setCornerRadius(dp(7));
        face.setStroke(Math.max(1, dp(bright ? 1.5f : 1)), bright ? 0xff41ea77 : palette[2]);
        return face;
    }

    private void pressable(View view) {
        view.setOnTouchListener((v, event) -> {
            if (!v.isEnabled()) return false;
            if (event.getActionMasked() == MotionEvent.ACTION_DOWN) v.setAlpha(0.75f);
            else if (event.getActionMasked() == MotionEvent.ACTION_UP || event.getActionMasked() == MotionEvent.ACTION_CANCEL) v.setAlpha(1);
            return false;
        });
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

    /** The chevron.down of the set menu. */
    private final class Chevron extends Drawable {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        Chevron() {
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(2 * d);
            paint.setStrokeCap(Paint.Cap.ROUND);
            paint.setStrokeJoin(Paint.Join.ROUND);
            paint.setColor(0xffffffff);
        }
        @Override public int getIntrinsicWidth() { return dp(12); }
        @Override public int getIntrinsicHeight() { return dp(8); }
        @Override public void draw(Canvas canvas) {
            RectF b = new RectF(getBounds());
            b.inset(d, d);
            Path path = new Path();
            path.moveTo(b.left, b.top);
            path.lineTo(b.centerX(), b.bottom);
            path.lineTo(b.right, b.top);
            canvas.drawPath(path, paint);
        }
        @Override public void setAlpha(int alpha) { paint.setAlpha(alpha); }
        @Override public void setColorFilter(ColorFilter filter) { paint.setColorFilter(filter); }
        @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
    }

    /** The SF "repeat" symbol: a loop of two arrows, centred in the button. */
    private final class RepeatGlyph extends Drawable {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        RepeatGlyph() {
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(2 * d);
            paint.setStrokeCap(Paint.Cap.ROUND);
            paint.setStrokeJoin(Paint.Join.ROUND);
            paint.setColor(0xffffffff);
        }
        @Override public void draw(Canvas canvas) {
            float cx = getBounds().exactCenterX(), cy = getBounds().exactCenterY();
            float w = 9 * d, h = 5.5f * d, r = 3 * d, a = 3 * d;
            Path path = new Path();
            // Top: left corner up to the right with an arrow.
            path.moveTo(cx - w, cy);
            path.lineTo(cx - w, cy - h + r);
            path.quadTo(cx - w, cy - h, cx - w + r, cy - h);
            path.lineTo(cx + w, cy - h);
            path.moveTo(cx + w - a, cy - h - a);
            path.lineTo(cx + w, cy - h);
            path.lineTo(cx + w - a, cy - h + a);
            // Bottom: right corner down to the left with an arrow.
            path.moveTo(cx + w, cy);
            path.lineTo(cx + w, cy + h - r);
            path.quadTo(cx + w, cy + h, cx + w - r, cy + h);
            path.lineTo(cx - w, cy + h);
            path.moveTo(cx - w + a, cy + h - a);
            path.lineTo(cx - w, cy + h);
            path.lineTo(cx - w + a, cy + h + a);
            canvas.drawPath(path, paint);
        }
        @Override public void setAlpha(int alpha) { paint.setAlpha(alpha); }
        @Override public void setColorFilter(ColorFilter filter) { paint.setColorFilter(filter); }
        @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
    }
}
