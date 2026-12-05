package com.hookdeveloper.catlive.remote;

import android.app.Activity;
import android.app.Dialog;
import android.graphics.Color;
import android.graphics.drawable.ColorDrawable;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.Menu;
import android.view.View;
import android.view.Window;
import android.widget.LinearLayout;
import android.widget.PopupMenu;
import android.widget.ScrollView;
import android.widget.TextView;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.List;
import java.util.function.Consumer;

import static android.view.ViewGroup.LayoutParams.MATCH_PARENT;
import static android.view.ViewGroup.LayoutParams.WRAP_CONTENT;
import static com.hookdeveloper.catlive.remote.RemoteWidgets.*;

final class RemoteOutputPatchDialog extends Dialog {
    private static final int MAX_ROUTES = 64;
    private static final String[] SOURCES = {"L-R", "L", "R"};
    private static final Destination NONE = new Destination(-1, 2);
    private final List<Destination> choices = new ArrayList<>();
    private final List<Route> routes = new ArrayList<>();
    private final Activity owner;
    private final View availableArea;
    private final LinearLayout rows;
    private final ScrollView scroll;
    private final Button add;
    private final View.OnLayoutChangeListener resize =
            (view, l, t, r, b, oldL, oldT, oldR, oldB) -> resizeWindow();

    RemoteOutputPatchDialog(Activity owner, JSONObject state, JSONObject track, Consumer<JSONArray> apply) {
        super(owner);
        this.owner = owner;
        availableArea = owner.findViewById(android.R.id.content);
        rows = column(owner);
        scroll = new ScrollView(owner);
        add = control("+", v -> {
            if (routes.size() < MAX_ROUTES) {
                addRow(new Route(NONE, 0));
                scroll.post(() -> scroll.fullScroll(View.FOCUS_DOWN));
            }
        });
        add.setContentDescription(RemoteText.ui("Add output"));
        add.setTextSize(19);

        requestWindowFeature(Window.FEATURE_NO_TITLE);
        LinearLayout card = column(owner);
        card.setBackground(surface(0xff242424, 0x3dffffff, 12));
        card.setClipToOutline(true);
        card.addView(header(track == null ? "Main" : track.optString("name")), MATCH_PARENT, dp(46));
        View divider = new View(owner);
        divider.setBackgroundColor(0xff494949);
        card.addView(divider, MATCH_PARENT, dp(1));

        LinearLayout body = column(owner);
        pad(body, 18, 18);
        scroll.addView(body);
        card.addView(scroll, new LinearLayout.LayoutParams(MATCH_PARENT, 0, 1));
        JSONArray current = track == null ? state.optJSONArray("masterOutputRoutes") : track.optJSONArray("outputRoutes");
        if (current != null && !state.isNull("patchOutputChannels")) {
            int channels = Math.max(0, Math.min(1024, state.optInt("patchOutputChannels")));
            choices.add(NONE);
            if (track != null) {
                if (!RemoteModel.id(track, "parentTrack").isEmpty()) choices.add(new Destination(-2, 2));
                choices.add(new Destination(0, 2));
            }
            for (int first = 1; first <= channels; first += 2) {
                if (first < channels) choices.add(new Destination(first, 2));
                choices.add(new Destination(first, 1));
                if (first < channels) choices.add(new Destination(first + 1, 1));
            }
            LinearLayout heading = row(owner);
            TextView output = label(owner, "Output", 14, TEXT);
            output.setTypeface(bold);
            heading.addView(output, new LinearLayout.LayoutParams(0, WRAP_CONTENT, 1));
            heading.addView(add, dp(38), dp(36));
            body.addView(heading, MATCH_PARENT, WRAP_CONTENT);
            body.addView(rows, MATCH_PARENT, WRAP_CONTENT);
            for (JSONObject route : RemoteModel.list(current)) {
                addRow(new Route(new Destination(route.optInt("firstChannel"), route.optInt("channelCount")),
                        route.optInt("sourceChannel", 0)));
            }
            LinearLayout footer = row(owner);
            pad(footer, 12, 12);
            footer.setGravity(Gravity.END | Gravity.CENTER_VERTICAL);
            footer.addView(control("Apply", v -> { apply.accept(encodedRoutes()); dismiss(); }), WRAP_CONTENT, dp(36));
            card.addView(footer, MATCH_PARENT, WRAP_CONTENT);
        } else {
            body.addView(label(owner, "Update CatLive on the connected computer to edit outputs.", 13, TEXT));
        }
        setContentView(card);
        getWindow().setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
        getWindow().setDimAmount(.58f);
        setCanceledOnTouchOutside(false);
    }

    @Override protected void onStart() {
        super.onStart();
        availableArea.addOnLayoutChangeListener(resize);
        resizeWindow();
    }

    @Override protected void onStop() {
        availableArea.removeOnLayoutChangeListener(resize);
        super.onStop();
    }

    private void resizeWindow() {
        int width = availableArea.getWidth(), height = availableArea.getHeight();
        if (width <= 0 || height <= 0) {
            width = owner.getResources().getDisplayMetrics().widthPixels;
            height = owner.getResources().getDisplayMetrics().heightPixels;
        }
        getWindow().setLayout(Math.min(dp(350), Math.max(1, width - dp(32))),
                Math.min(dp(300), Math.max(1, height - dp(32))));
    }

    private LinearLayout header(String trackName) {
        LinearLayout header = row(owner);
        pad(header, 16, 5);
        header.setBackgroundColor(0xff212121);
        View accent = new View(owner);
        accent.setBackground(surface(GREEN, Color.TRANSPARENT, 2));
        header.addView(accent, dp(3), dp(20));
        TextView title = label(owner, "Patch", 15, TEXT);
        title.setTypeface(bold);
        LinearLayout.LayoutParams titleSize = new LinearLayout.LayoutParams(WRAP_CONTENT, WRAP_CONTENT);
        titleSize.setMarginStart(dp(12));
        header.addView(title, titleSize);
        TextView subtitle = label(owner, "", 13, SECONDARY);
        subtitle.setText(trackName);
        subtitle.setSingleLine();
        subtitle.setEllipsize(TextUtils.TruncateAt.END);
        pad(subtitle, 12, 0);
        header.addView(subtitle, new LinearLayout.LayoutParams(0, MATCH_PARENT, 1));
        Button close = control("×", v -> dismiss());
        close.setContentDescription(RemoteText.ui("Close"));
        close.setTextSize(20);
        close.setBackgroundColor(Color.TRANSPARENT);
        pad(close, 0, 0);
        header.addView(close, dp(36), dp(36));
        return header;
    }

    private Button control(String text, View.OnClickListener action) {
        Button button = new Button(owner, text);
        pad(button, 12, 0);
        button.setBackground(surface(0xff474747, 0x33ffffff, 6));
        button.setOnClickListener(action);
        return button;
    }

    private void addRow(Route route) {
        routes.add(route);
        LinearLayout line = row(owner);
        Button source = control(route.sourceTitle(), v -> {
            route.source = (route.source + 1) % SOURCES.length;
            ((Button)v).setText(route.sourceTitle());
        });
        line.addView(source, dp(48), dp(36));
        Button picker = control(destinationTitle(route), v -> showChoices((Button)v, route));
        picker.setTextColor(GREEN);
        picker.setBackgroundColor(Color.TRANSPARENT);
        pad(picker, 9, 0);
        picker.setSingleLine();
        picker.setEllipsize(TextUtils.TruncateAt.END);
        picker.setCompoundDrawablesRelativeWithIntrinsicBounds(0, 0, R.drawable.patch_picker_chevrons, 0);
        picker.setCompoundDrawablePadding(dp(5));
        LinearLayout.LayoutParams pickerSize = new LinearLayout.LayoutParams(WRAP_CONTENT, dp(36));
        pickerSize.setMarginStart(dp(8));
        line.addView(picker, pickerSize);
        Button remove = control("", v -> {
            routes.remove(route);
            rows.removeView(line);
            add.setEnabled(routes.size() < MAX_ROUTES);
        });
        remove.setContentDescription(RemoteText.ui("Remove output"));
        pad(remove, 0, 0);
        remove.setForeground(owner.getDrawable(R.drawable.patch_remove_output));
        remove.setForegroundGravity(Gravity.CENTER);
        LinearLayout.LayoutParams removeSize = new LinearLayout.LayoutParams(dp(40), dp(36));
        removeSize.setMarginStart(dp(8));
        line.addView(remove, removeSize);
        line.addOnLayoutChangeListener((v, l, t, r, b, oldL, oldT, oldR, oldB) -> {
            int available = Math.max(1, r - l - dp(104));
            if (picker.getMaxWidth() != available) picker.setMaxWidth(available);
        });
        LinearLayout.LayoutParams size = new LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT);
        size.topMargin = dp(12);
        rows.addView(line, size);
        add.setEnabled(routes.size() < MAX_ROUTES);
    }

    private String destinationTitle(Route route) {
        String title = route.destination.title();
        return choices.contains(route.destination) ? title : title + " — " + RemoteText.ui("Unavailable");
    }

    private void showChoices(Button picker, Route route) {
        PopupMenu popup = new PopupMenu(owner, picker);
        Menu menu = popup.getMenu();
        int selected = choices.indexOf(route.destination);
        if (selected < 0) menu.add(0, Menu.NONE, 0, destinationTitle(route)).setCheckable(true).setChecked(true).setEnabled(false);
        for (int i = 0; i < choices.size(); i++) {
            menu.add(1, i + 1, i + 1, choices.get(i).title()).setCheckable(true).setChecked(i == selected);
        }
        menu.setGroupCheckable(1, true, true);
        popup.setOnMenuItemClickListener(item -> {
            route.destination = choices.get(item.getItemId() - 1);
            picker.setText(route.destination.title());
            return true;
        });
        popup.show();
    }

    private JSONArray encodedRoutes() {
        JSONArray result = new JSONArray();
        try {
            for (Route route : routes) {
                JSONObject value = new JSONObject().put("firstChannel", route.destination.first)
                        .put("channelCount", route.destination.count);
                if (route.source != 0) value.put("sourceChannel", route.source);
                result.put(value);
            }
        } catch (JSONException error) {
            throw new IllegalStateException(error);
        }
        return result;
    }

    private record Destination(int first, int count) {
        String title() {
            if (first == -2) return "Main Group";
            if (first == -1) return RemoteText.ui("None");
            if (first == 0) return "Main";
            return count == 2 ? first + "+" + (first + 1) : Integer.toString(first);
        }
    }

    private static final class Route {
        Destination destination;
        int source;
        Route(Destination destination, int source) {
            this.destination = destination;
            this.source = source;
        }
        String sourceTitle() { return source >= 0 && source < SOURCES.length ? SOURCES[source] : "—"; }
    }
}
