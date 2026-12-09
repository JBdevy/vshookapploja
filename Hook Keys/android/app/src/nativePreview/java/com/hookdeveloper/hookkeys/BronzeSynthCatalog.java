package com.hookdeveloper.hookkeys;

import android.content.Context;
import android.util.Log;

import org.json.JSONArray;
import org.json.JSONObject;

/**
 * CatSynth.json, the Bronze Synth bank shared with iOS (BronzeCatSynthCatalog):
 * the 34 patch controls, the editor sections, the factory presets and their colours.
 */
final class BronzeSynthCatalog {
    static final int PATCH_SIZE = 34;

    static final class Control {
        final String name, unit;
        final double min, max, scale;
        final String[] choices;

        Control(JSONObject value) {
            name = value.optString("name");
            unit = value.optString("unit");
            min = value.optDouble("min", 0);
            max = value.optDouble("max", 1);
            scale = value.optDouble("scale", 1);
            JSONArray list = value.optJSONArray("choices");
            if (list == null) choices = null;
            else {
                choices = new String[list.length()];
                for (int i = 0; i < choices.length; i++) choices[i] = list.optString(i);
            }
        }

        BronzeModuleSettings.Param definition(double initial) {
            BronzeModuleSettings.Unit display;
            switch (unit) {
                case "frequency": display = BronzeModuleSettings.Unit.FREQUENCY; break;
                case "hertz": display = BronzeModuleSettings.Unit.HERTZ; break;
                case "milliseconds": display = BronzeModuleSettings.Unit.MILLISECONDS; break;
                case "rawCents": display = BronzeModuleSettings.Unit.RAW_CENTS; break;
                case "amplitude": display = BronzeModuleSettings.Unit.AMPLITUDE; break;
                case "semitones": case "bend": display = BronzeModuleSettings.Unit.SEMITONES; break;
                default: display = BronzeModuleSettings.Unit.PERCENT;
            }
            return new BronzeModuleSettings.Param(name, min * scale, max * scale, initial * scale, display);
        }

        double quantize(double value) {
            double v = Math.min(max, Math.max(min, value));
            return choices != null || unit.equals("semitones") || unit.equals("rawCents") ? Math.rint(v) : v;
        }
    }

    static final class Section {
        final String name, tab;
        final int[] indices;

        Section(JSONObject value) {
            name = value.optString("name");
            tab = value.has("tab") ? value.optString("tab") : null;
            JSONArray list = value.optJSONArray("indices");
            indices = new int[list == null ? 0 : list.length()];
            for (int i = 0; i < indices.length; i++) indices[i] = list.optInt(i);
        }
    }

    static final class Preset {
        final String name;
        final int color;
        final double holdMs;
        final double[] values;

        Preset(String name, int color, double holdMs, double[] values) {
            this.name = name; this.color = color; this.holdMs = holdMs; this.values = values;
        }
    }

    final int bankRevision;
    final Preset[] presets;
    final String[] colorNames;
    final int[] colors;
    final Control[] controls;
    final Section[] sections;

    private BronzeSynthCatalog(int bankRevision, Preset[] presets, String[] colorNames, int[] colors, Control[] controls, Section[] sections) {
        this.bankRevision = bankRevision; this.presets = presets; this.colorNames = colorNames;
        this.colors = colors; this.controls = controls; this.sections = sections;
    }

    static BronzeSynthCatalog load(Context context) {
        try {
            JSONObject json = BronzeDeck.BronzeAssets.json(context, "CatSynth.json");
            JSONArray colorList = json.getJSONArray("presetColors"), presetList = json.getJSONArray("presets");
            JSONArray controlList = json.getJSONArray("controls"), sectionList = json.getJSONArray("sections");
            String[] names = new String[colorList.length()];
            int[] colors = new int[names.length];
            for (int i = 0; i < names.length; i++) {
                JSONObject color = colorList.getJSONObject(i);
                names[i] = color.optString("name");
                colors[i] = 0xff000000 | Integer.parseInt(color.optString("hex", "#66d88c").substring(1), 16);
            }
            Control[] controls = new Control[controlList.length()];
            for (int i = 0; i < controls.length; i++) controls[i] = new Control(controlList.getJSONObject(i));
            Section[] sections = new Section[sectionList.length()];
            for (int i = 0; i < sections.length; i++) sections[i] = new Section(sectionList.getJSONObject(i));
            Preset[] presets = new Preset[presetList.length()];
            for (int i = 0; i < presets.length; i++) {
                JSONObject preset = presetList.getJSONObject(i);
                double[] values = values(preset.optJSONArray("values"));
                double hold = preset.optDouble("holdMs", 0);
                int color = preset.optInt("color", 0);
                if (values == null || hold < 0 || hold > 15000 || color < 0 || color >= colors.length) throw new IllegalStateException("preset " + i);
                presets[i] = new Preset(preset.optString("name"), color, hold, values);
            }
            if (controls.length != PATCH_SIZE || presets.length != 8 || colors.length != 8) throw new IllegalStateException("bank size");
            return new BronzeSynthCatalog(json.optInt("bankRevision", 1), presets, names, colors, controls, sections);
        } catch (Exception error) {
            Log.e("BronzeSynth", "CatSynth bank unavailable, using the fallback preset", error);
            double[] fallback = {0, 1, -12, 0, 0, 1, 0, 0, 0, 1, 12, 0, 0, 18000, 0.22, 0, 0, 0.4,
                0.008, 25, 0.72, 0.03, 0.011, 0.28, 0.4, 0.24, 0, 6.38, 0.05, 0, 0.035, 0, 1, 1};
            return new BronzeSynthCatalog(1, new Preset[]{new Preset("Sine moog", 3, 15000, fallback)},
                new String[]{"Verde"}, new int[]{0xff66d88c}, new Control[0], new Section[0]);
        }
    }

    /** A 34-value patch, or null when the list is not one. */
    static double[] values(JSONArray list) {
        if (list == null || list.length() != PATCH_SIZE) return null;
        double[] values = new double[PATCH_SIZE];
        for (int i = 0; i < PATCH_SIZE; i++) {
            values[i] = list.optDouble(i, Double.NaN);
            if (!Double.isFinite(values[i])) return null;
        }
        return values;
    }

    boolean valid(double[] patch, double holdMs) {
        if (patch == null || patch.length != PATCH_SIZE || !Double.isFinite(holdMs) || holdMs < 0 || holdMs > 15000) return false;
        for (int i = 0; i < controls.length; i++) if (!(patch[i] >= controls[i].min && patch[i] <= controls[i].max)) return false;
        return true;
    }

    int color(int index) { return colors[index >= 0 && index < colors.length ? index : 0]; }

    String colorName(int index) { return colorNames[index >= 0 && index < colorNames.length ? index : 0]; }
}
