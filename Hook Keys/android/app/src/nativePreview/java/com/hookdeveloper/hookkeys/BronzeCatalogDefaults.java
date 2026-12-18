package com.hookdeveloper.hookkeys;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.util.Arrays;
import java.util.Iterator;
import java.util.List;

/**
 * The catalog's module defaults ("modules1To6" in InstrumentCatalog.json) turned into
 * editor pages, as BronzeModuleSettings.fromPortable does on iOS.
 */
final class BronzeCatalogDefaults {
    private BronzeCatalogDefaults() {}

    private static final List<String> CURVE_MODES = Arrays.asList("soft", "middle", "hard", "fixed", "user");
    private static final List<String> MODULATION = Arrays.asList("user", "lfo", "tremolo", "pan", "rotary");
    private static final List<String> FILTERS = Arrays.asList("lowpass2", "lowpass4", "highpass2", "highpass4");
    private static final List<String> BANDS = Arrays.asList("low-cut", "low-shelf", "band", "high-shelf", "high-cut");
    private static final List<String> ARP_MODES = Arrays.asList("up", "down", "up-down", "played", "random");
    private static final List<String> SPACES = Arrays.asList("room1", "room2", "hall1", "hall2", "shimmer");
    private static final List<String> DELAY_DIVISIONS = Arrays.asList(BronzeModuleSettings.DELAY_DIVISIONS);
    private static final List<String> PULSE_DIVISIONS = Arrays.asList(BronzeModuleSettings.PULSE_DIVISIONS);

    /** Objects merge key by key; any other value replaces the one below it. */
    static JSONObject merge(JSONObject base, JSONObject overrides) throws JSONException {
        JSONObject result = base == null ? new JSONObject() : new JSONObject(base.toString());
        if (overrides == null) return result;
        for (Iterator<String> keys = overrides.keys(); keys.hasNext();) {
            String key = keys.next();
            Object value = overrides.get(key);
            Object old = result.opt(key);
            if (value instanceof JSONObject && old instanceof JSONObject) result.put(key, merge((JSONObject) old, (JSONObject) value));
            else result.put(key, value);
        }
        return result;
    }

    private static double number(JSONObject values, String key, double fallback, double min, double max) {
        Object raw = values == null ? null : values.opt(key);
        if (!(raw instanceof Number)) return fallback;
        double value = ((Number) raw).doubleValue();
        return Double.isFinite(value) ? Math.max(min, Math.min(max, value)) : fallback;
    }

    private static boolean bool(JSONObject values, String key, boolean fallback) {
        Object raw = values == null ? null : values.opt(key);
        return raw instanceof Boolean ? (Boolean) raw : fallback;
    }

    private static String string(JSONObject values, String key, String fallback) {
        Object raw = values == null ? null : values.opt(key);
        return raw instanceof String ? (String) raw : fallback;
    }

    private static int index(List<String> list, String value, int fallback) {
        int found = value == null ? -1 : list.indexOf(value);
        return found < 0 ? fallback : found;
    }

    private static JSONArray points(JSONObject curve, String key) {
        JSONArray raw = curve.optJSONArray(key);
        if (raw == null || raw.length() != 5) return null;
        JSONArray result = new JSONArray();
        for (int i = 0; i < 5; i++) {
            Object value = raw.opt(i);
            if (!(value instanceof Number) || !Double.isFinite(((Number) value).doubleValue())) return null;
            result.put((int) Math.round(Math.max(0, Math.min(127, ((Number) value).doubleValue()))));
        }
        return result;
    }

    /** The module's factory pages with the catalog values written in. */
    static JSONObject fromPortable(JSONObject values, JSONObject factory, int moduleIndex) throws JSONException {
        JSONObject settings = new JSONObject(factory.toString());
        JSONObject envelope = settings.getJSONObject("envelope");
        envelope.put("attackMs", number(values, "attackMs", envelope.optDouble("attackMs"), 0, 15000));
        envelope.put("holdMs", number(values, "holdMs", envelope.optDouble("holdMs"), 0, 15000));
        envelope.put("decayMs", number(values, "decayMs", envelope.optDouble("decayMs"), 0, 25000));
        envelope.put("releaseMs", number(values, "releaseMs", envelope.optDouble("releaseMs"), 0, 25000));
        if (values.has("releaseBeforeDrumMs")) envelope.put("releaseBeforeDrumMs", number(values, "releaseBeforeDrumMs", envelope.optDouble("releaseMs"), 0, 25000));
        envelope.put("sustainDb", number(values, "sustainDb", envelope.optDouble("sustainDb"), -60, 0));
        JSONObject equalizer = settings.getJSONObject("equalizer");
        equalizer.put("enabled", bool(values, "eqEnabled", equalizer.optBoolean("enabled")));

        JSONObject p = settings.getJSONObject("performance");
        p.put("polyphony", (int) number(values, "polyphony", p.optInt("polyphony", 64), 1, 128));
        p.put("mode", "mono".equals(string(values, "voiceMode", null)) ? 1 : 0);
        p.put("glideMs", number(values, "glideMs", p.optDouble("glideMs"), 0, 5000));
        p.put("glideSync", bool(values, "glideSync", p.optBoolean("glideSync")));
        boolean portamento = "portamento".equals(string(values, "glideMode", null));
        p.put("portamento", portamento);
        if (portamento) p.put("mode", 1);
        p.put("glideVelocityGate", bool(values, "glideVelocityEnabled", false));
        p.put("glideVelocityInverted", bool(values, "glideVelocityInverted", false));
        p.put("glideVelocityThreshold", (int) number(values, "glideVelocityThreshold", 64, 0, 127));
        p.put("noSens", bool(values, "noVelocitySensitivity", p.optBoolean("noSens")));
        if (values.has("velocityAmpDepth")) BronzeModuleSettings.setAmpDepth(p, Math.round(number(values, "velocityAmpDepth", 50, 0, 100)));
        String modulation = string(values, "modulationMode", "user");
        p.put("modulationIntensity", number(values, "pan".equals(modulation) ? "panIntensity" : "tremoloIntensity", 100, 0, 100) / 100);
        p.put("velocityCeiling", (int) number(values, "velocityCeiling", 127, 1, 127));
        p.put("velocityIgnoreAbove", (int) number(values, "velocityLimit", 127, 0, 127));
        p.put("modulationMode", index(MODULATION, modulation, 0));
        p.put("modulationRate", number(values, "modulationRateHz", p.optDouble("modulationRate", 6.85), 0.1, 20));
        JSONObject ampCurve = values.optJSONObject("ampVelocityCurve");
        if (ampCurve != null) {
            JSONArray curve = points(ampCurve, "points");
            if (curve != null) p.put("ampCurve", curve);
            int mode = CURVE_MODES.indexOf(string(ampCurve, "mode", ""));
            if (mode >= 0) p.put("ampMode", mode); else p.remove("ampMode");
            JSONArray user = points(ampCurve, "userPoints");
            if (user != null) p.put("ampUserCurve", user);
            if (ampCurve.has("fixedValue")) p.put("ampFixedValue", (int) number(ampCurve, "fixedValue", 100, 0, 127));
        }
        JSONObject velocity = values.optJSONObject("velocityCurve");
        if (velocity != null) {
            JSONArray curve = points(velocity, "points");
            if (curve != null) p.put("velocityCurve", curve);
            int mode = CURVE_MODES.indexOf(string(velocity, "mode", ""));
            if (mode >= 0) p.put("velocityMode", mode); else p.remove("velocityMode");
            JSONArray user = points(velocity, "userPoints");
            if (user != null) p.put("velocityUserCurve", user);
            else if (mode == 4) p.put("velocityUserCurve", p.getJSONArray("velocityCurve"));
            p.put("velocityFixedValue", (int) number(velocity, "fixedValue", 100, 0, 127));
        }

        JSONObject tone = settings.getJSONObject("tone");
        JSONArray toneValues = tone.getJSONArray("values");
        toneValues.put(BronzeModuleSettings.TONE_GAIN, number(values, "gainDb", toneValues.optDouble(BronzeModuleSettings.TONE_GAIN), -36, 12));
        toneValues.put(BronzeModuleSettings.CUTOFF, number(values, "cutoffHz", toneValues.optDouble(BronzeModuleSettings.CUTOFF), 20, 20000));
        tone.put("type", index(FILTERS, string(values, "cutoffFilterType", "lowpass2"), 0));
        tone.put("velocityEnabled", bool(values, "filterVelocityEnabled", false));
        tone.put("velocityCutoffHz", number(values, "filterVelocityCutoffHz", 100, 20, 20000));
        JSONObject filterCurve = values.optJSONObject("filterVelocityCurve");
        if (filterCurve != null) {
            int mode = CURVE_MODES.indexOf(string(filterCurve, "mode", ""));
            if (mode >= 0) tone.put("velocityMode", mode); else tone.remove("velocityMode");
            JSONArray curve = points(filterCurve, "points");
            if (curve != null) tone.put("velocity", curve);
            JSONArray user = points(filterCurve, "userPoints");
            if (user != null) tone.put("velocityUserCurve", user);
            tone.put("velocityFixedValue", (int) number(filterCurve, "fixedValue", 127, 0, 127));
        }
        JSONObject cutoffEnvelope = values.optJSONObject("cutoffEnvelope");
        if (cutoffEnvelope != null) {
            tone.put("envelopeEnabled", bool(cutoffEnvelope, "enabled", false));
            toneValues.put(2, number(cutoffEnvelope, "attackMs", 5, 0, 15000));
            toneValues.put(3, number(cutoffEnvelope, "decayMs", 200, 0, 25000));
            toneValues.put(4, number(cutoffEnvelope, "sustain", 100, 0, 100) / 100);
            toneValues.put(5, number(cutoffEnvelope, "releaseMs", 200, 0, 25000));
            toneValues.put(6, number(cutoffEnvelope, "depthOctaves", 4, 0, 8));
        }

        JSONArray eqBands = values.optJSONArray("eqBands");
        if (eqBands != null && eqBands.length() == 5) {
            JSONArray bands = equalizer.getJSONArray("bands");
            for (int i = 0; i < 5; i++) {
                JSONObject band = eqBands.optJSONObject(i), target = bands.getJSONObject(i);
                if (band == null) band = new JSONObject();
                target.put("type", index(BANDS, string(band, "type", "band"), 2));
                target.put("frequency", number(band, "frequency", target.optDouble("frequency"), 20, 20000));
                target.put("gain", number(band, "gain", 0, -24, 24));
                target.put("quality", number(band, "q", 1, 0.1, 12));
                target.put("cutStages", (int) number(band, "cutStages", 1, 1, 8));
            }
        }

        JSONObject delay = values.optJSONObject("delay");
        if (delay != null) {
            settings.put("delay", new JSONObject()
                .put("enabled", bool(delay, "enabled", false))
                .put("sync", bool(delay, "sync", false))
                .put("division", index(DELAY_DIVISIONS, string(delay, "division", "1/4"), 2))
                .put("milliseconds", number(delay, "milliseconds", 500, 1, 2000))
                .put("feedback", number(delay, "feedback", 35, 0, 95) / 100)
                .put("mix", number(delay, "mix", 25, 0, 100) / 100));
        }

        JSONObject arpeggiator = values.optJSONObject("arpeggiator");
        if (arpeggiator != null) {
            JSONObject arp = settings.getJSONObject("arpeggiator");
            arp.put("enabled", moduleIndex != BronzeDeck.ORGAN && bool(arpeggiator, "enabled", false));
            arp.put("sync", bool(arpeggiator, "sync", true));
            arp.put("mode", index(ARP_MODES, string(arpeggiator, "mode", "up"), 0));
            arp.put("division", index(PULSE_DIVISIONS, string(arpeggiator, "division", "1/16"), 2));
            arp.put("rateMs", number(arpeggiator, "rateMs", 125, 20, 2000));
            arp.put("octaves", (int) number(arpeggiator, "octaves", 1, 1, 4));
            arp.put("gate", number(arpeggiator, "gate", 72, 10, 100) / 100);
            arp.put("swing", number(arpeggiator, "swing", 0, 0, 75) / 100);
            arp.put("autoFaderEnabled", bool(arpeggiator, "autoFaderEnabled", false));
            arp.put("autoFaderHalf", "1/2".equals(string(arpeggiator, "autoFaderDivision", null)));
            arp.put("autoFaderDepthDb", number(arpeggiator, "autoFaderDepthDb", 5, 0, 40));
        }

        JSONObject gate = values.optJSONObject("tranceGate");
        if (gate != null) {
            JSONObject pulse = settings.getJSONObject("pulse");
            pulse.put("enabled", bool(gate, "enabled", false));
            pulse.put("sync", bool(gate, "sync", true));
            pulse.put("division", index(PULSE_DIVISIONS, string(gate, "division", "1/16"), 2));
            pulse.put("rateMs", number(gate, "rateMs", 125, 20, 2000));
            pulse.put("length", (int) number(gate, "length", 16, 1, 16));
            pulse.put("gate", number(gate, "gate", 50, 5, 100) / 100);
            pulse.put("depth", number(gate, "depth", 100, 0, 100) / 100);
            pulse.put("attack", number(gate, "attackMs", 3, 0.1, 100));
            pulse.put("release", number(gate, "releaseMs", 3, 0.1, 100));
            pulse.put("swing", number(gate, "swing", 0, 0, 75) / 100);
            JSONArray steps = gate.optJSONArray("steps");
            if (steps != null && steps.length() == 16) {
                int mask = 0;
                for (int i = 0; i < 16; i++) if (steps.optBoolean(i)) mask |= 1 << i;
                pulse.put("steps", mask);
            }
        }

        JSONObject reverbValues = values.optJSONObject("reverb");
        if (reverbValues == null) reverbValues = new JSONObject();
        JSONObject reverb = settings.getJSONObject("reverb");
        reverb.put("enabled", bool(reverbValues, "enabled", reverb.optBoolean("enabled")));
        double lowCut = number(reverbValues, "lowCutHz", 20, 20, 1000);
        if (lowCut <= 20.5) reverb.remove("lowCutHz"); else reverb.put("lowCutHz", lowCut);
        double mod = number(reverbValues, "mod", 0, 0, 100) / 100;
        if (mod <= 0) reverb.remove("modulation"); else reverb.put("modulation", mod);
        reverb.put("impulse", index(SPACES, string(values, "reverbSpace", "room1"), 0));
        JSONObject spaces = values.optJSONObject("reverbSpaces");
        JSONArray decays = new JSONArray(), mixes = new JSONArray();
        for (String space : SPACES) {
            JSONObject saved = spaces == null ? null : spaces.optJSONObject(space);
            decays.put(number(saved, "decay", 100, 10, 100) / 100);
            mixes.put(number(saved, "mix", number(reverbValues, "mix", 50, 0, 100), 0, 100) / 100);
        }
        reverb.put("decays", decays).put("mixes", mixes);

        JSONObject effects = settings.getJSONObject("soundEffects");
        String[][] processors = {
            {"compressor", "compressor", "thresholdDb", "ratio", "attackMs", "releaseMs", "gainDb", "mix"},
            {"chorus", "chorus", "rateHz", "depth", "mix"},
            {"vibes", "lofi", "rateHz", "amountSemitones", "noiseDb"}};
        for (String[] entry : processors) {
            JSONObject raw = values.optJSONObject(entry[1]);
            if (raw == null) continue;
            JSONObject processor = effects.getJSONObject(entry[0]);
            processor.put("enabled", bool(raw, "enabled", processor.optBoolean("enabled")));
            processor.put("vinylEnabled", bool(raw, "vinylEnabled", processor.optBoolean("vinylEnabled", true)));
            BronzeModuleSettings.Param[] parameters = BronzeModuleSettings.processor(entry[0]);
            JSONArray list = processor.getJSONArray("values");
            for (int i = 0; i < parameters.length; i++) {
                String name = entry[i + 2];
                double multiplier = name.equals("mix") || name.equals("depth") ? 100 : 1;
                list.put(i, number(raw, name, list.optDouble(i) * multiplier,
                    parameters[i].minimum * multiplier, parameters[i].maximum * multiplier) / multiplier);
            }
        }
        if (moduleIndex == BronzeDeck.ORGAN) {
            effects.getJSONObject("compressor").put("enabled", false);
            effects.getJSONObject("vibes").put("enabled", false);
        }
        return settings;
    }
}
