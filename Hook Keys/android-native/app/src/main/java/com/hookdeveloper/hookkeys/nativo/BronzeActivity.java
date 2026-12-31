package com.hookdeveloper.hookkeys.nativo;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import com.rmsl.juce.Java;

/** O player: a tela inteira é do C++ (JUCE + Skia). */
public final class BronzeActivity extends Activity {
    private static boolean started;

    @Override
    protected void onCreate(Bundle state) {
        if (!Resources.ready(this) || Migration.pending(this)) {
            // O sistema reabriu direto aqui depois de uma atualização.
            super.onCreate(state);
            startActivity(new Intent(this, StartActivity.class));
            finish();
            return;
        }
        if (!started) {
            started = true;
            Java.initialiseJUCE(getApplicationContext());
        }
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        hideBars();
    }

    @Override
    public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused) hideBars();
    }

    private void hideBars() {
        getWindow().setDecorFitsSystemWindows(false);
        WindowInsetsController bars = getWindow().getDecorView().getWindowInsetsController();
        if (bars == null) return;
        bars.hide(WindowInsets.Type.systemBars());
        bars.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
    }
}
