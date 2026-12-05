package com.hookdeveloper.catlive.remote;

import android.view.MenuItem;
import android.view.View;
import android.widget.PopupMenu;
import android.widget.TextView;
import org.json.JSONArray;
import org.json.JSONObject;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.Shadows;
import org.robolectric.android.controller.ActivityController;
import org.robolectric.annotation.Config;
import org.robolectric.shadows.ShadowPopupMenu;

import java.util.ArrayList;
import java.util.concurrent.atomic.AtomicReference;
import static org.junit.Assert.*;

@RunWith(RobolectricTestRunner.class)
@Config(sdk=31, qualifiers="w393dp-h851dp-port")
public class RemoteOutputPatchTest {
    private ActivityController<MainActivity> controller;
    private MainActivity app;
    private JSONObject state, track;
    private RemoteOutputPatchDialog dialog;
    private final AtomicReference<JSONArray> sent = new AtomicReference<>();

    @Before public void setUp() throws Exception {
        controller = Robolectric.buildActivity(MainActivity.class).setup();
        app = controller.get();
        state = new JSONObject().put("patchOutputChannels", 4).put("masterOutputRoutes", new JSONArray());
        track = new JSONObject().put("name", "VOZ").put("parentTrack", "group")
                .put("outputRoutes", new JSONArray().put(new JSONObject().put("firstChannel", 1)
                        .put("channelCount", 2).put("sourceChannel", 1)));
    }

    @After public void tearDown() {
        if (dialog != null) dialog.dismiss();
        controller.pause().stop().destroy();
    }

    private void open(JSONObject selected) {
        dialog = new RemoteOutputPatchDialog(app, state, selected, sent::set);
        dialog.show();
    }

    private View find(String caption) {
        String text = RemoteText.ui(caption);
        ArrayList<View> found = new ArrayList<>();
        dialog.getWindow().getDecorView().findViewsWithText(found, text,
                View.FIND_VIEWS_WITH_TEXT | View.FIND_VIEWS_WITH_CONTENT_DESCRIPTION);
        for (View view : found) {
            if (text.contentEquals(view.getContentDescription() == null ? "" : view.getContentDescription())
                    || (view instanceof TextView && text.contentEquals(((TextView)view).getText()))) return view;
        }
        return null;
    }

    private void tap(String caption) {
        View view = find(caption);
        assertNotNull(caption, view);
        assertTrue(caption, view.performClick());
    }

    private MenuItem option(PopupMenu menu, String title) {
        for (int i = 0; i < menu.getMenu().size(); i++) {
            MenuItem item = menu.getMenu().getItem(i);
            if (title.contentEquals(item.getTitle())) return item;
        }
        return null;
    }

    @Test public void changingDestinationKeepsSourceAndOnlyApplySends() throws Exception {
        open(track);
        assertNotNull(find("VOZ"));
        assertNotNull(find("L"));
        assertNotNull(((TextView)find("1+2")).getCompoundDrawablesRelative()[2]);
        tap("1+2");
        PopupMenu popup = ShadowPopupMenu.getLatestPopupMenu();
        assertTrue(option(popup, "1+2").isChecked());
        assertNotNull(option(popup, "Main Group"));
        assertNotNull(option(popup, "Main"));
        Shadows.shadowOf(popup).getOnMenuItemClickListener().onMenuItemClick(option(popup, "3+4"));
        assertNotNull(find("3+4"));
        assertNull(sent.get());
        assertEquals(1, track.getJSONArray("outputRoutes").getJSONObject(0).getInt("firstChannel"));
        tap("Apply");
        JSONObject route = sent.get().getJSONObject(0);
        assertEquals(3, route.getInt("firstChannel"));
        assertEquals(2, route.getInt("channelCount"));
        assertEquals(1, route.getInt("sourceChannel"));
        assertFalse(dialog.isShowing());
    }

    @Test @Config(qualifiers="sw800dp-w1280dp-h800dp-land")
    public void mainAddsStereoCyclesSourcesAndKeepsRoutesIndependent() throws Exception {
        open(null);
        tap("Add output");
        tap("L-R");
        tap("L");
        assertNotNull(find("R"));
        tap("Add output");
        tap("None");
        PopupMenu popup = ShadowPopupMenu.getLatestPopupMenu();
        assertNull(option(popup, "Main"));
        assertNull(option(popup, "Main Group"));
        popup.dismiss();
        tap("Apply");
        assertEquals(2, sent.get().length());
        assertEquals(2, sent.get().getJSONObject(0).getInt("sourceChannel"));
        assertFalse(sent.get().getJSONObject(1).has("sourceChannel"));
    }

    @Test public void unavailableDestinationAndLegacyStereoSurviveReopenAndCancel() throws Exception {
        JSONObject route = track.getJSONArray("outputRoutes").getJSONObject(0);
        route.remove("sourceChannel");
        route.put("firstChannel", 9);
        open(track);
        assertNotNull(find("9+10 — " + RemoteText.ui("Unavailable")));
        tap("L-R");
        tap("L");
        tap("R");
        assertNotNull(find("L-R"));
        tap("Remove output");
        tap("Close");
        assertNull(sent.get());
        open(track);
        assertNotNull(find("9+10 — " + RemoteText.ui("Unavailable")));
        tap("Apply");
        assertEquals(9, sent.get().getJSONObject(0).getInt("firstChannel"));
        assertFalse(sent.get().getJSONObject(0).has("sourceChannel"));
    }

    @Test public void legacyHostShowsReadOnlySheetAndFullListCanRemoveThenAdd() throws Exception {
        state.remove("patchOutputChannels");
        open(track);
        assertNotNull(find("Update CatLive on the connected computer to edit outputs."));
        assertNull(find("Apply"));
        tap("Close");
        state.put("patchOutputChannels", 4);
        JSONArray routes = track.getJSONArray("outputRoutes");
        while (routes.length() < 64) routes.put(routes.getJSONObject(0));
        open(track);
        assertFalse(find("Add output").isEnabled());
        tap("Remove output");
        assertTrue(find("Add output").isEnabled());
        tap("Add output");
        assertFalse(find("Add output").isEnabled());
        tap("Apply");
        assertEquals(64, sent.get().length());
    }
}
