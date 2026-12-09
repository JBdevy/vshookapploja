package com.hookdeveloper.hookkeys;

import android.app.Dialog;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.view.MotionEvent;
import android.view.View;
import android.view.Window;
import android.view.WindowManager;

/**
 * BronzeKnobFocusPanel: tapping a knob opens a floating panel with + and − (held
 * to repeat), the large dial, a relative slider and the value. It closes two
 * seconds after the last touch, or on a tap outside.
 */
final class BronzeKnobFocus extends View {
    interface Source {
        double value();
        String text();
        void set(double normalized);
    }

    static void show(Context context, String label, int tint, Source source) {
        Dialog dialog = new Dialog(context, android.R.style.Theme_Translucent_NoTitleBar_Fullscreen);
        BronzeKnobFocus panel = new BronzeKnobFocus(context, dialog, label, tint, source);
        dialog.requestWindowFeature(Window.FEATURE_NO_TITLE);
        dialog.setContentView(panel);
        Window window = dialog.getWindow();
        if (window != null) {
            window.setLayout(WindowManager.LayoutParams.MATCH_PARENT, WindowManager.LayoutParams.MATCH_PARENT);
            window.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
        }
        dialog.setOnDismissListener(d -> panel.stop());
        dialog.show();
        panel.scheduleClose();
    }

    private static final double STEP = 0.01;
    private final Dialog dialog;
    private final String label;
    private final int tint;
    private final Source source;
    private final float d;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG), text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF panel = new RectF(), plus = new RectF(), minus = new RectF(), dial = new RectF(), slider = new RectF();
    private int pressed; // 1 plus, -1 minus, 2 slider
    private float slideStartY;
    private double slideFrom;
    private final Runnable close = this::dismiss;
    private final Runnable repeat = new Runnable() {
        @Override public void run() {
            if (pressed != 1 && pressed != -1) return;
            adjust(pressed);
            postDelayed(this, 60);
        }
    };

    private BronzeKnobFocus(Context context, Dialog dialog, String label, int tint, Source source) {
        super(context);
        this.dialog = dialog;
        this.label = label;
        this.tint = tint;
        this.source = source;
        d = getResources().getDisplayMetrics().density;
        text.setTypeface(Typeface.createFromAsset(context.getAssets(), "fonts/JetBrainsMono-ExtraBold.ttf"));
        setContentDescription(label);
    }

    private void dismiss() { if (dialog.isShowing()) dialog.dismiss(); }

    private void stop() {
        removeCallbacks(close);
        removeCallbacks(repeat);
        pressed = 0;
    }

    private void scheduleClose() {
        removeCallbacks(close);
        postDelayed(close, 2000);
    }

    private void adjust(int direction) {
        source.set(Math.max(0, Math.min(1, source.value() + STEP * direction)));
        invalidate();
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        float width = (28 + 34 + 14 + 118 + 14 + 34 + 28) * d, height = (22 + 26 + 12 + 118 + 12 + 22 + 18) * d;
        panel.set((w - width) / 2, (h - height) / 2, (w + width) / 2, (h + height) / 2);
        float row = panel.top + (22 + 26 + 12) * d;
        float x = panel.left + 28 * d;
        plus.set(x, row + 8 * d, x + 34 * d, row + 54 * d);
        minus.set(x, row + 64 * d, x + 34 * d, row + 110 * d);
        x += (34 + 14) * d;
        dial.set(x, row, x + 118 * d, row + 118 * d);
        x += (118 + 14) * d;
        slider.set(x, row, x + 34 * d, row + 118 * d);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        float radius = 22 * d;
        paint.setShader(null);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(0xb3000000);
        paint.setShadowLayer(25 * d, 0, 16 * d, 0xb3000000);
        canvas.drawRoundRect(panel, radius, radius, paint);
        paint.clearShadowLayer();
        paint.setColor(0xf50d0c10);
        canvas.drawRoundRect(panel, radius, radius, paint);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(1.5f * d);
        paint.setColor(withAlpha(tint, 0.8f));
        canvas.drawRoundRect(panel, radius, radius, paint);
        paint.setStyle(Paint.Style.FILL);
        drawText(canvas, label, new RectF(panel.left + 12 * d, panel.top + 22 * d, panel.right - 12 * d, panel.top + 48 * d), 0xffffffff, 18);
        drawStep(canvas, plus, "+", pressed == 1);
        drawStep(canvas, minus, "−", pressed == -1);
        drawDial(canvas, dial, (float) source.value());
        float track = 8 * d;
        RectF lane = new RectF(slider.centerX() - track / 2, slider.top, slider.centerX() + track / 2, slider.bottom);
        paint.setColor(0xff0b0c10);
        canvas.drawRoundRect(lane, 3 * d, 3 * d, paint);
        paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(d); paint.setColor(0x99808080);
        canvas.drawRoundRect(lane, 3 * d, 3 * d, paint);
        paint.setStyle(Paint.Style.FILL);
        float top = slider.top + (float) ((1 - source.value()) * 98 * d);
        RectF handle = new RectF(slider.centerX() - 15 * d, top, slider.centerX() + 15 * d, top + 20 * d);
        paint.setShadowLayer(5 * d, 0, 0, withAlpha(tint, 0.45f));
        paint.setShader(new LinearGradient(0, handle.top, 0, handle.bottom, new int[]{0xff444b55, 0xff000000, 0xff353b44}, null, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(handle, 3 * d, 3 * d, paint);
        paint.clearShadowLayer();
        paint.setShader(null);
        paint.setStyle(Paint.Style.STROKE); paint.setColor(0xff808080);
        canvas.drawRoundRect(handle, 3 * d, 3 * d, paint);
        paint.setStyle(Paint.Style.FILL);
        drawText(canvas, source.text(), new RectF(panel.left, dial.bottom + 12 * d, panel.right, dial.bottom + 34 * d), tint, 16);
    }

    private void drawStep(Canvas canvas, RectF r, String value, boolean down) {
        float radius = 7 * d;
        paint.setShader(new LinearGradient(0, r.top, 0, r.bottom, down ? 0xff4d5462 : 0xff343943, down ? 0xff22262f : 0xff121419, Shader.TileMode.CLAMP));
        canvas.drawRoundRect(r, radius, radius, paint);
        paint.setShader(null);
        paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(d); paint.setColor(withAlpha(tint, 0.7f));
        canvas.drawRoundRect(r, radius, radius, paint);
        paint.setStyle(Paint.Style.FILL);
        drawText(canvas, value, r, 0xffffffff, 22);
    }

    /** BronzeDialFace at full size. */
    private void drawDial(Canvas canvas, RectF r, float value) {
        float side = r.width() - 6 * d;
        float cx = r.centerX(), cy = r.centerY();
        paint.setColor(0xff282a2f);
        canvas.drawCircle(cx, cy, side / 2, paint);
        float clamped = Math.max(0, Math.min(1, value));
        float stroke = side * 0.18f, inset = side * 0.1f + stroke / 2;
        RectF arc = new RectF(cx - side / 2 + inset, cy - side / 2 + inset, cx + side / 2 - inset, cy + side / 2 - inset);
        paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(stroke); paint.setColor(withAlpha(tint, 0.9f));
        paint.setStrokeCap(Paint.Cap.BUTT);
        if (clamped > 0) canvas.drawArc(arc, 135, clamped * 270, false, paint);
        paint.setStyle(Paint.Style.FILL);
        float knob = side / 2 - side * 0.2f;
        paint.setShader(new RadialGradient(cx - knob, cy - knob, side * 0.84f, new int[]{0xff34373c, 0xff020304, 0xff000000}, null, Shader.TileMode.CLAMP));
        canvas.drawCircle(cx, cy, knob, paint);
        paint.setShader(null);
        paint.setStyle(Paint.Style.STROKE); paint.setStrokeWidth(d); paint.setColor(0x29ffffff);
        canvas.drawCircle(cx, cy, knob, paint);
        paint.setStrokeWidth(2 * d); paint.setColor(0xff000000);
        canvas.drawCircle(cx, cy, knob + 1.5f * d, paint);
        paint.setStyle(Paint.Style.FILL);
        canvas.save();
        canvas.rotate(-135 + clamped * 270, cx, cy);
        float w = Math.max(d, side * 0.035f), h = side * 0.3f;
        paint.setColor(withAlpha(tint, 0.85f));
        canvas.drawRoundRect(cx - w / 2, cy - side * 0.18f - h / 2, cx + w / 2, cy - side * 0.18f + h / 2, w / 2, w / 2, paint);
        canvas.restore();
    }

    private void drawText(Canvas canvas, String value, RectF r, int color, float size) {
        text.setColor(color);
        text.setTextSize(size * d);
        float width = text.measureText(value);
        if (width > r.width() && width > 0) { text.setTextSize(size * d * Math.max(0.5f, r.width() / width)); width = text.measureText(value); }
        canvas.drawText(value, r.centerX() - width / 2, r.centerY() - (text.descent() + text.ascent()) / 2, text);
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        float x = event.getX(), y = event.getY();
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN: {
                removeCallbacks(close);
                RectF grow = new RectF(slider.left - 10 * d, slider.top - 10 * d, slider.right + 10 * d, slider.bottom + 10 * d);
                if (inside(plus, x, y)) { pressed = 1; adjust(1); postDelayed(repeat, 280); }
                else if (inside(minus, x, y)) { pressed = -1; adjust(-1); postDelayed(repeat, 280); }
                else if (grow.contains(x, y)) { pressed = 2; slideStartY = y; slideFrom = source.value(); }
                else if (!panel.contains(x, y)) { dismiss(); return true; }
                invalidate();
                return true;
            }
            case MotionEvent.ACTION_MOVE:
                if (pressed == 2) {
                    // Relative movement: touching the track never jumps the value.
                    source.set(Math.max(0, Math.min(1, slideFrom - (y - slideStartY) / (98 * d))));
                    invalidate();
                }
                return true;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                removeCallbacks(repeat);
                pressed = 0;
                invalidate();
                scheduleClose();
                return true;
            default:
                return true;
        }
    }

    private boolean inside(RectF r, float x, float y) {
        return x >= r.left - 6 * d && x <= r.right + 6 * d && y >= r.top - 4 * d && y <= r.bottom + 4 * d;
    }

    private static int withAlpha(int color, float alpha) {
        return (Math.round(alpha * ((color >>> 24) & 0xff)) << 24) | (color & 0xffffff);
    }
}
