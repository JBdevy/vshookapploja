package com.hookdeveloper.hookkeys.nativo;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Color;
import android.os.Bundle;
import android.view.Gravity;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * Abertura: na primeira vez (ou depois de atualizar) prepara os sons e, vindo do app antigo, traz os dados
 * dele; depois passa direto para o player.
 */
public final class StartActivity extends Activity {
    private TextView label;
    private LinearLayout box, buttons;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (Resources.ready(this) && !Migration.pending(this)) {
            open();
            return;
        }
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        label = new TextView(this);
        label.setGravity(Gravity.CENTER);
        label.setTextColor(Color.rgb(0xE0, 0xA8, 0x60));
        label.setTextSize(18);
        buttons = new LinearLayout(this);
        buttons.setGravity(Gravity.CENTER);
        box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setGravity(Gravity.CENTER);
        box.setBackgroundColor(Color.BLACK);
        box.setPadding(48, 24, 48, 24);
        box.addView(label);
        box.addView(buttons);
        setContentView(box);
        prepare();
    }

    private void prepare() {
        if (Resources.ready(this)) {
            migrate();
            return;
        }
        label.setText("Preparando os sons…");
        new Thread(() -> {
            int[] last = {-1};
            try {
                Resources.install(getApplicationContext(), value -> {
                    if (value == last[0]) return;
                    last[0] = value;
                    runOnUiThread(() -> label.setText("Preparando os sons… " + value + "%"));
                });
                runOnUiThread(this::migrate);
            } catch (Exception error) {
                runOnUiThread(() -> label.setText("Não foi possível preparar os sons. Confira o espaço livre do aparelho.\n" + error.getMessage()));
            }
        }, "bronze-resources").start();
    }

    private void migrate() {
        if (isDestroyed()) return;
        if (!Migration.pending(this)) {
            open();
            return;
        }
        buttons.removeAllViews();
        label.setText("Trazendo seus presets e músicas…");
        new Migration(this, label::setText, this::open, error -> {
            label.setText("Não foi possível trazer seus presets e músicas do app anterior. Eles continuam guardados.\n" + error + "\n");
            button("Tentar de novo", this::migrate);
            button("Abrir sem eles", () -> {
                Migration.markDone(this);
                open();
            });
        }).start();
    }

    private void button(String title, Runnable action) {
        Button button = new Button(this);
        button.setText(title);
        button.setAllCaps(false);
        button.setOnClickListener(view -> action.run());
        buttons.addView(button);
    }

    private void open() {
        if (isDestroyed()) return;
        startActivity(new Intent(this, BronzeActivity.class));
        overridePendingTransition(0, 0);
        finish();
    }
}
