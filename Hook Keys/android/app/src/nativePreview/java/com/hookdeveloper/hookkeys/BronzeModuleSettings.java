package com.hookdeveloper.hookkeys;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.util.Locale;

/**
 * Per-module editor settings in the iOS session format (BronzeNativeSession.swift):
 * envelope, equalizer, reverb, delay, soundEffects, pulse, arpeggiator, performance
 * and tone. Values are JSON objects with the iOS field names, so sessions travel
 * between platforms; this class holds their defaults, ranges, display text and
 * the commands that send them to the shared engine.
 */
final class BronzeModuleSettings {
    private BronzeModuleSettings() {}

    static final String[] KEYS = {"envelope", "equalizer", "reverb", "delay", "soundEffects", "pulse", "arpeggiator", "performance", "tone"};
    static final String[] REVERB_NAMES = {"Room 1", "Room 2", "Hall 1", "Hall 2", "Shimmer"};
    static final String[] DELAY_DIVISIONS = {"1/1", "1/2", "1/4", "1/8", "1/16", "1/8 D", "1/8 T"};
    /** Pedal Noise level while the module keeps no volume of its own. */
    static final double PEDAL_NOISE_DEFAULT_DB = -20;
    static final double[] DELAY_MULTIPLIERS = {4, 2, 1, 0.5, 0.25, 0.75, 1.0 / 3};
    static final String[] PULSE_DIVISIONS = {"1/4", "1/8", "1/16", "1/32", "1/4 T", "1/8 T", "1/16 T", "1/32 T"};
    static final double[] PULSE_MULTIPLIERS = {1, 0.5, 0.25, 0.125, 2.0 / 3, 1.0 / 3, 1.0 / 6, 1.0 / 12};
    static final String[] VELOCITY_MODES = {"Soft", "Middle", "Hard", "Fixed", "User"};
    static final int[][] VELOCITY_CURVES = {{0, 16, 44, 84, 127}, {0, 32, 64, 96, 127}, {0, 52, 84, 108, 127}};
    static final String[] MODULATION_MODES = {"User", "LFO", "Tremolo", "Pan", "Wheel Rotary"};
    static final String[] PROCESSORS = {"compressor", "chorus", "vibes"};

    // MARK: parameters (BronzeProcessorParameter)

    enum Unit { DECIBELS, RATIO, MILLISECONDS, HERTZ, FREQUENCY, PERCENT, CENTS, OCTAVES, RAW_CENTS, AMPLITUDE, SEMITONES }

    static final class Param {
        final String name;
        final double minimum, maximum, initial;
        final Unit unit;

        Param(String name, double minimum, double maximum, double initial, Unit unit) {
            this.name = name; this.minimum = minimum; this.maximum = maximum; this.initial = initial; this.unit = unit;
        }

        private boolean logarithmic() {
            return minimum > 0 && (unit == Unit.HERTZ || unit == Unit.FREQUENCY || unit == Unit.MILLISECONDS);
        }

        double normalized(double value) {
            if (logarithmic()) return Math.log(value / minimum) / Math.log(maximum / minimum);
            return (value - minimum) / (maximum - minimum);
        }

        double value(double normalized) {
            if (!Double.isFinite(normalized)) return initial;
            double n = clamp(normalized, 0, 1);
            if (logarithmic()) return minimum * Math.pow(maximum / minimum, n);
            return minimum + n * (maximum - minimum);
        }

        boolean contains(double value) { return Double.isFinite(value) && value >= minimum && value <= maximum; }

        String text(double value) {
            switch (unit) {
                case DECIBELS: return format("%.1f dB", value);
                case RATIO: return format("%.1f:1", value);
                case OCTAVES: return format("%.1f oct", value);
                case MILLISECONDS: return milliseconds(value);
                case HERTZ: return format("%.2f Hz", value);
                case FREQUENCY: return value >= 1000 ? format("%.1f kHz", value / 1000) : format("%.0f Hz", value);
                case CENTS: return format("%.1f cents", value * 100);
                case RAW_CENTS: return format("%.0f cents", value);
                case AMPLITUDE: return value <= 0 ? "−∞ dB" : format("%.1f dB", 20 * Math.log10(value));
                case SEMITONES: return shortNumber(value) + " st";
                default: return format("%.0f%%", value * 100);
            }
        }
    }

    static final Param[] COMPRESSOR = {
        new Param("Threshold", -60, 0, -18, Unit.DECIBELS), new Param("Ratio", 1, 20, 4, Unit.RATIO),
        new Param("Attack", 1, 250, 10, Unit.MILLISECONDS), new Param("Release", 5, 3000, 160, Unit.MILLISECONDS),
        new Param("Gain", -24, 24, 0, Unit.DECIBELS), new Param("Mix", 0, 1, 1, Unit.PERCENT)};
    static final Param[] CHORUS = {
        new Param("Rate", 0.05, 8, 0.6, Unit.HERTZ), new Param("Depth", 0, 1, 0.5, Unit.PERCENT),
        new Param("Mix", 0, 1, 0.35, Unit.PERCENT)};
    static final Param[] VIBES = {
        new Param("Rate", 0.05, 8, 1, Unit.HERTZ), new Param("Amount", 0, 1, 0.25, Unit.CENTS),
        new Param("Vinyl", -36, 0, -24, Unit.DECIBELS)};
    // BronzeToneParameter order: cutoff, gain, attack, decay, sustain, release, depth.
    static final Param[] TONE = {
        new Param("Cutoff", 20, 20000, 20000, Unit.FREQUENCY), new Param("Gain", -36, 12, 0, Unit.DECIBELS),
        new Param("Attack", 0, 15000, 5, Unit.MILLISECONDS), new Param("Decay", 0, 25000, 200, Unit.MILLISECONDS),
        new Param("Sustain", 0, 1, 1, Unit.PERCENT), new Param("Release", 0, 25000, 200, Unit.MILLISECONDS),
        new Param("Depth", 0, 8, 4, Unit.OCTAVES)};
    static final int CUTOFF = 0, TONE_GAIN = 1;
    // BronzePulseParameter: gate, depth, attack, release, swing.
    static final String[] PULSE_KEYS = {"gate", "depth", "attack", "release", "swing"};
    static final Param[] PULSE = {
        new Param("Gate", 0.05, 1, 0.5, Unit.PERCENT), new Param("Depth", 0, 1, 1, Unit.PERCENT),
        new Param("Attack", 0.1, 100, 3, Unit.MILLISECONDS), new Param("Release", 0.1, 100, 3, Unit.MILLISECONDS),
        new Param("Swing", 0, 0.75, 0, Unit.PERCENT)};
    static final Param DELAY_TIME = new Param("Delay", 1, 2000, 500, Unit.MILLISECONDS);

    static Param[] processor(String kind) {
        return kind.equals("compressor") ? COMPRESSOR : kind.equals("chorus") ? CHORUS : VIBES;
    }

    // MARK: envelope (EnvelopeParameter on iOS)

    static final String[] ENVELOPE_NAMES = {"Attack", "Release", "Hold", "Decay", "Sustain"};
    static final String[] ENVELOPE_KEYS = {"attackMs", "releaseMs", "holdMs", "decayMs", "sustainDb"};

    static double envelopeNormalized(JSONObject envelope, int parameter) {
        double value = envelope.optDouble(ENVELOPE_KEYS[parameter], 0);
        switch (parameter) {
            case 0: case 2: return value / 15000;
            case 4: return (value + 60) / 60;
            default: return value / 25000;
        }
    }

    static double envelopeValue(int parameter, double normalized) {
        double n = clamp(normalized, 0, 1);
        switch (parameter) {
            case 0: case 2: return n * 15000;
            case 4: return -60 + n * 60;
            default: return n * 25000;
        }
    }

    static String envelopeText(JSONObject envelope, int parameter) {
        double value = envelope.optDouble(ENVELOPE_KEYS[parameter], 0);
        if (parameter == 4) return value <= -60 ? "−∞ dB" : format("%.1f dB", value);
        return milliseconds(value);
    }

    // MARK: defaults (BronzeModuleSettings.factory)

    /** Factory settings of a module; module 7 takes its envelope from the Bronze Synth patch. */
    static JSONObject factory(JSONObject bank, int index, float[] synthPatch, float synthHoldMs) {
        try {
            // O Bronze Synth (7) tem entrada própria em ModuleFactory.json; sem
            // ela, cai no padrão antigo montado abaixo.
            if (index < 7 || bank.optJSONObject("synth") != null) {
                JSONObject entry = bank.optJSONObject(index == 7 ? "synth" : index == 6 ? "organ" : "instrument");
                JSONObject apple = entry == null ? null : entry.optJSONObject("apple");
                JSONObject result = new JSONObject();
                for (String key : KEYS) {
                    JSONObject value = apple == null ? null : apple.optJSONObject(key);
                    result.put(key, value != null && valid(key, value, index) ? copy(value) : initial(key, index));
                }
                return result;
            }
            JSONObject result = new JSONObject();
            for (String key : KEYS) result.put(key, initial(key, index));
            result.getJSONObject("equalizer").put("enabled", true);
            JSONObject reverb = result.getJSONObject("reverb");
            reverb.put("enabled", true).put("mixes", doubles(0.5, 0.5, 0.5, 0.5, 0.5));
            result.getJSONObject("pulse").put("enabled", true);
            result.getJSONObject("performance").put("modulationMode", 0);
            if (synthPatch != null && synthPatch.length > 21) {
                result.put("envelope", new JSONObject()
                    .put("attackMs", synthPatch[18] * 1000.0).put("decayMs", synthPatch[19] * 1000.0)
                    .put("sustainDb", Math.max(-60, 20 * Math.log10(Math.max(synthPatch[20], 0.001))))
                    .put("releaseMs", synthPatch[21] * 1000.0).put("holdMs", (double) synthHoldMs));
            }
            return result;
        } catch (JSONException error) {
            throw new IllegalStateException(error);
        }
    }

    /** The Swift struct initializers: what an absent optional field decodes to. */
    static JSONObject initial(String key, int index) throws JSONException {
        switch (key) {
            case "envelope":
                return new JSONObject().put("attackMs", 0.0).put("releaseMs", 300.0).put("holdMs", 15000.0)
                    .put("decayMs", 25000.0).put("sustainDb", 0.0);
            case "equalizer": {
                JSONArray bands = new JSONArray();
                int[] types = {1, 2, 2, 2, 3};
                double[] frequencies = {80, 250, 1000, 4000, 12000};
                for (int i = 0; i < 5; i++) {
                    bands.put(new JSONObject().put("type", types[i]).put("frequency", frequencies[i]).put("gain", 0.0)
                        .put("quality", 0.7071).put("cutStages", 1));
                }
                return new JSONObject().put("enabled", false).put("bands", bands);
            }
            case "reverb":
                return new JSONObject().put("enabled", false).put("impulse", 0)
                    .put("mixes", doubles(0.2, 0.2, 0.2, 0.2, 0.2)).put("decays", doubles(1, 1, 1, 1, 1));
            case "delay":
                return new JSONObject().put("enabled", false).put("sync", false).put("division", 2)
                    .put("milliseconds", 500.0).put("feedback", 0.35).put("mix", 0.25);
            case "soundEffects": {
                JSONObject result = new JSONObject();
                for (String kind : PROCESSORS) {
                    JSONArray values = new JSONArray();
                    for (Param p : processor(kind)) values.put(p.initial);
                    result.put(kind, new JSONObject().put("enabled", false).put("values", values).put("vinylEnabled", true));
                }
                return result;
            }
            case "pulse":
                return new JSONObject().put("enabled", false).put("sync", true).put("division", 2).put("rateMs", 125.0)
                    .put("steps", 65535).put("length", 16).put("gate", 0.5).put("depth", 1.0).put("attack", 3.0)
                    .put("release", 3.0).put("swing", 0.0);
            case "arpeggiator":
                return new JSONObject().put("enabled", false).put("sync", true).put("mode", 0).put("division", 2)
                    .put("rateMs", 125.0).put("octaves", 1).put("gate", 0.72).put("swing", 0.0)
                    .put("autoFaderEnabled", false).put("autoFaderHalf", false).put("autoFaderDepthDb", 5.0);
            case "performance": {
                JSONObject value = new JSONObject().put("input", -1).put("lowNote", 0).put("highNote", 127).put("octave", 0)
                    .put("polyphony", index < 4 || index == 7 ? 64 : 128).put("outputStart", 0).put("outputCount", 2)
                    .put("mode", 0).put("sustain", true).put("modulation", true).put("noSens", index == 6)
                    .put("dualMono", false).put("velocityCurve", ints(0, 32, 64, 96, 127)).put("velocityIgnoreAbove", 127)
                    .put("velocityCeiling", 127).put("modulationMode", index == 6 ? 4 : 1).put("modulationRate", 6.85)
                    .put("modulationIntensity", 1.0).put("glideMs", 0.0).put("glideSync", false).put("portamento", false)
                    .put("glideVelocityGate", false).put("glideVelocityInverted", false).put("glideVelocityThreshold", 64);
                return value;
            }
            default: {
                JSONArray values = new JSONArray();
                for (Param p : TONE) values.put(p.initial);
                return new JSONObject().put("enabled", false).put("type", 0).put("values", values)
                    .put("velocity", ints(127, 127, 127, 127, 127)).put("envelopeEnabled", false);
            }
        }
    }

    // MARK: validation (the Swift validate() functions)

    static boolean valid(String key, JSONObject v, int index) {
        try {
            switch (key) {
                case "envelope":
                    return in(v, "attackMs", 0, 15000) && in(v, "holdMs", 0, 15000) && in(v, "decayMs", 0, 25000)
                        && in(v, "releaseMs", 0, 25000) && in(v, "sustainDb", -60, 0);
                case "equalizer": {
                    JSONArray bands = v.getJSONArray("bands");
                    if (bands.length() != 5) return false;
                    for (int i = 0; i < 5; i++) {
                        JSONObject b = bands.getJSONObject(i);
                        if (!inInt(b, "type", 0, 4) || !inInt(b, "cutStages", 1, 8) || !in(b, "frequency", 20, 20000)
                            || !in(b, "gain", -24, 24) || !in(b, "quality", 0.1, 12)) return false;
                    }
                    return true;
                }
                case "reverb": {
                    int spaces = REVERB_NAMES.length;
                    JSONArray mixes = v.getJSONArray("mixes"), decays = v.getJSONArray("decays");
                    // Presets salvos antes do Shimmer têm quatro ambientes.
                    if (mixes.length() == spaces - 1) mixes.put(0.5);
                    if (decays.length() == spaces - 1) decays.put(1.0);
                    return inInt(v, "impulse", 0, spaces - 1) && all(mixes, spaces, 0, 1) && all(decays, spaces, 0.1, 1);
                }
                case "delay":
                    return inInt(v, "division", 0, DELAY_DIVISIONS.length - 1) && in(v, "milliseconds", 1, 2000)
                        && in(v, "feedback", 0, 0.95) && in(v, "mix", 0, 1);
                case "soundEffects":
                    for (String kind : PROCESSORS) {
                        JSONArray values = v.getJSONObject(kind).getJSONArray("values");
                        Param[] params = processor(kind);
                        if (values.length() != params.length) return false;
                        for (int i = 0; i < params.length; i++) if (!params[i].contains(values.getDouble(i))) return false;
                    }
                    return index != 6 || (!v.getJSONObject("compressor").optBoolean("enabled") && !v.getJSONObject("vibes").optBoolean("enabled"));
                case "pulse":
                    if (!inInt(v, "division", 0, PULSE_DIVISIONS.length - 1) || !inInt(v, "steps", 0, 65535)
                        || !inInt(v, "length", 1, 16) || !in(v, "rateMs", 20, 2000)) return false;
                    for (int i = 0; i < PULSE.length; i++) if (!PULSE[i].contains(v.getDouble(PULSE_KEYS[i]))) return false;
                    return true;
                case "arpeggiator":
                    return (index != 6 || !v.optBoolean("enabled")) && inInt(v, "mode", 0, 4)
                        && inInt(v, "division", 0, PULSE_DIVISIONS.length - 1) && inInt(v, "octaves", 1, 4)
                        && in(v, "rateMs", 20, 2000) && in(v, "gate", 0.1, 1) && in(v, "swing", 0, 0.75)
                        && in(v, "autoFaderDepthDb", 0, 40);
                case "performance": {
                    int low = v.getInt("lowNote");
                    if (!inInt(v, "input", -1, 2) || low < 0 || low > 127 || !inInt(v, "highNote", low, 127)
                        || !inInt(v, "octave", -3, 3) || !inInt(v, "polyphony", 1, 128) || !inInt(v, "outputStart", 0, 31)
                        || !inInt(v, "outputCount", 1, 2) || v.getInt("outputStart") + v.getInt("outputCount") > 32
                        || !inInt(v, "mode", 0, 2) || !allInts(v.getJSONArray("velocityCurve"), 5, 0, 127)
                        || !inInt(v, "velocityIgnoreAbove", 0, 127) || !inInt(v, "velocityCeiling", 1, 127)
                        || !inInt(v, "modulationMode", 0, 4) || !in(v, "modulationRate", 0.1, 20)
                        || !in(v, "modulationIntensity", 0, 1) || !in(v, "glideMs", 0, 5000)
                        || !inInt(v, "glideVelocityThreshold", 0, 127)) return false;
                    if (v.has("velocityMode") && !inInt(v, "velocityMode", 0, 4)) return false;
                    if (v.has("velocityFixedValue") && !inInt(v, "velocityFixedValue", 0, 127)) return false;
                    return !v.has("velocityUserCurve") || allInts(v.getJSONArray("velocityUserCurve"), 5, 0, 127);
                }
                default: {
                    JSONArray values = v.getJSONArray("values");
                    if ((index == 6 && v.optBoolean("enabled")) || !inInt(v, "type", 0, 3) || values.length() != 7
                        || !allInts(v.getJSONArray("velocity"), 5, 0, 127)) return false;
                    for (int i = 0; i < 7; i++) if (!TONE[i].contains(values.getDouble(i))) return false;
                    if (v.has("velocityCutoffHz") && !in(v, "velocityCutoffHz", 20, 20000)) return false;
                    if (v.has("velocityMode") && !inInt(v, "velocityMode", 0, 4)) return false;
                    return !v.has("velocityUserCurve") || allInts(v.getJSONArray("velocityUserCurve"), 5, 0, 127);
                }
            }
        } catch (JSONException | ClassCastException error) {
            return false;
        }
    }

    /**
     * Fills the fields an older or partial session left out from the defaults,
     * the way Swift decodes optional fields, then validates the whole page.
     */
    static JSONObject merged(JSONObject stored, JSONObject fallback, String key, int index) {
        if (stored == null) return copy(fallback);
        JSONObject result = copy(fallback);
        java.util.Iterator<String> names = stored.keys();
        while (names.hasNext()) {
            String name = names.next();
            try { result.put(name, stored.get(name)); } catch (JSONException ignored) { }
        }
        if (key.equals("soundEffects")) {
            for (String kind : PROCESSORS) {
                JSONObject processor = stored.optJSONObject(kind);
                if (processor == null) {
                    try { result.put(kind, fallback.getJSONObject(kind)); } catch (JSONException ignored) { }
                }
            }
        }
        return valid(key, result, index) ? result : copy(fallback);
    }

    // MARK: engine commands (sendX in BronzeNativeAppModel.swift)

    static double glideTime(JSONObject performance, double bpm) {
        if (!performance.optBoolean("glideSync")) return performance.optDouble("glideMs", 0);
        double tempo = Math.min(600, Math.max(60, Double.isFinite(bpm) ? bpm : 120));
        return (double) Math.round(60000 / (double) Math.round(tempo));
    }

    static boolean sendEnvelope(int index, JSONObject envelope, double glideMs) {
        return BronzeEngine.nativeConfigureModuleEnvelope(index, (float) envelope.optDouble("attackMs"),
            (float) envelope.optDouble("holdMs"), (float) envelope.optDouble("decayMs"), (float) envelope.optDouble("releaseMs"),
            (float) glideMs, (float) envelope.optDouble("sustainDb"));
    }

    static boolean sendEqualizer(int index, JSONObject eq) {
        JSONArray bands = eq.optJSONArray("bands");
        if (bands == null || bands.length() != 5) return false;
        float[] types = new float[5], frequencies = new float[5], gains = new float[5], qualities = new float[5], stages = new float[5];
        for (int i = 0; i < 5; i++) {
            JSONObject b = bands.optJSONObject(i);
            if (b == null) return false;
            types[i] = b.optInt("type"); frequencies[i] = (float) b.optDouble("frequency");
            gains[i] = (float) b.optDouble("gain"); qualities[i] = (float) b.optDouble("quality");
            stages[i] = b.optInt("cutStages", 1);
        }
        return BronzeEngine.nativeConfigureEqualizer(index, eq.optBoolean("enabled"), types, frequencies, gains, qualities, stages);
    }

    static final int AMP_DEFAULT_DEPTH = 50;

    /** Amp (antigo No Sens): % do amplificador. Sem valor salvo: 0% com No Sens ligado, 50% nos outros. */
    static int ampDepth(JSONObject performance) {
        int fallback = performance.optBoolean("noSens") ? 0 : AMP_DEFAULT_DEPTH;
        return Math.max(0, Math.min(100, performance.optInt("noSensDepth", fallback)));
    }

    /** Guarda a % do Amp como o iOS: 0% vira o No Sens, 50% fica implícito. */
    static void setAmpDepth(JSONObject performance, long percent) throws JSONException {
        long value = Math.max(0, Math.min(100, percent));
        performance.put("noSens", value == 0);
        if (value == 0 || value == AMP_DEFAULT_DEPTH) performance.remove("noSensDepth"); else performance.put("noSensDepth", value);
    }

    static double reverbMix(JSONObject reverb) {
        JSONArray mixes = reverb.optJSONArray("mixes");
        return mixes == null ? 0.2 : mixes.optDouble(reverb.optInt("impulse"), 0.2);
    }

    static boolean sendReverb(int index, JSONObject reverb) {
        // Mobile uses the full decay of each impulse, as on iPhone and iPad.
        return BronzeEngine.nativeConfigureReverb(index, reverb.optBoolean("enabled"), reverb.optInt("impulse"),
            (float) reverbMix(reverb), 1, (float) reverbLowCut(reverb), (float) reverbMod(reverb));
    }

    static final int REVERB_SHIMMER = 4;

    /** Shimmer modulation, 0 to 1; missing is off and the other spaces ignore it. */
    static double reverbMod(JSONObject reverb) {
        double value = reverb.optDouble("modulation", 0);
        return Double.isFinite(value) ? Math.max(0, Math.min(1, value)) : 0;
    }

    static final double REVERB_LOW_CUT_MIN = 20, REVERB_LOW_CUT_MAX = 1000;

    /** Low Cut of the reverb signal in Hz; 20 Hz (or missing) is off. */
    static double reverbLowCut(JSONObject reverb) {
        double hz = reverb.optDouble("lowCutHz", REVERB_LOW_CUT_MIN);
        return Double.isFinite(hz) ? Math.max(REVERB_LOW_CUT_MIN, Math.min(REVERB_LOW_CUT_MAX, hz)) : REVERB_LOW_CUT_MIN;
    }

    static boolean sendDelay(int index, JSONObject delay) {
        return BronzeEngine.nativeConfigureDelay(index, delay.optBoolean("enabled"), delay.optBoolean("sync"),
            (float) delay.optDouble("milliseconds"), (float) DELAY_MULTIPLIERS[delay.optInt("division", 2)],
            (float) delay.optDouble("feedback"), (float) delay.optDouble("mix"));
    }

    static boolean sendSoundEffects(int index, JSONObject effects) {
        JSONObject compressor = effects.optJSONObject("compressor"), chorus = effects.optJSONObject("chorus"), vibes = effects.optJSONObject("vibes");
        if (compressor == null || chorus == null || vibes == null) return false;
        return BronzeEngine.nativeConfigureSoundEffects(index, compressor.optBoolean("enabled"), floats(compressor.optJSONArray("values")),
            chorus.optBoolean("enabled"), floats(chorus.optJSONArray("values")), vibes.optBoolean("enabled"),
            floats(vibes.optJSONArray("values")), vibes.optBoolean("vinylEnabled", true));
    }

    static double measureBeats(int numerator, int denominator) { return numerator * 4.0 / denominator; }

    static boolean sendPulse(int index, JSONObject pulse, double tempo, int numerator, int denominator) {
        boolean sync = pulse.optBoolean("sync", true);
        double multiplier = sync ? PULSE_MULTIPLIERS[pulse.optInt("division", 2)] : pulse.optDouble("rateMs", 125) * tempo / 60000;
        return BronzeEngine.nativeConfigureTranceGate(index, pulse.optBoolean("enabled"), pulse.optInt("steps", 65535),
            pulse.optInt("length", 16), (float) multiplier, (float) (sync ? measureBeats(numerator, denominator) : 0),
            (float) pulse.optDouble("gate", 0.5), (float) pulse.optDouble("depth", 1), (float) pulse.optDouble("attack", 3),
            (float) pulse.optDouble("release", 3), (float) pulse.optDouble("swing", 0));
    }

    static boolean sendArpeggiator(int index, JSONObject arp, double tempo, int numerator, int denominator) {
        boolean sync = arp.optBoolean("sync", true), enabled = arp.optBoolean("enabled");
        double multiplier = sync ? PULSE_MULTIPLIERS[arp.optInt("division", 2)] : arp.optDouble("rateMs", 125) * tempo / 60000;
        double measure = measureBeats(numerator, denominator);
        return BronzeEngine.nativeConfigureArpeggiator(index, enabled, arp.optInt("mode"), arp.optInt("octaves", 1),
            (float) multiplier, (float) (sync ? measure : 0), (float) arp.optDouble("gate", 0.72), (float) arp.optDouble("swing", 0),
            enabled && arp.optBoolean("autoFaderEnabled"), (float) (measure * (arp.optBoolean("autoFaderHalf") ? 0.5 : 1)),
            (float) arp.optDouble("autoFaderDepthDb", 5));
    }

    static int[] engineVelocity(JSONObject tone) {
        int[] velocity = intArray(tone.optJSONArray("velocity"), 127);
        if (!tone.has("velocityEnabled")) return velocity;
        if (!tone.optBoolean("velocityEnabled")) return new int[]{127, 127, 127, 127, 127};
        double top = toneValue(tone, CUTOFF), floor = Math.min(top, tone.optDouble("velocityCutoffHz", 100));
        double span = Math.log(top / 20);
        int[] result = new int[5];
        for (int i = 0; i < 5; i++) {
            if (!(span > 0)) { result[i] = 127; continue; }
            double frequency = floor * Math.pow(top / floor, velocity[i] / 127.0);
            result[i] = (int) Math.max(0, Math.min(127, Math.round(127 * Math.log(frequency / 20) / span)));
        }
        return result;
    }

    static double toneValue(JSONObject tone, int parameter) {
        JSONArray values = tone.optJSONArray("values");
        return values == null ? TONE[parameter].initial : values.optDouble(parameter, TONE[parameter].initial);
    }

    static boolean sendTone(int index, JSONObject tone) {
        boolean active = index != 6 && (tone.optBoolean("enabled") || toneValue(tone, CUTOFF) < 20000
            || tone.optBoolean("envelopeEnabled") || tone.optBoolean("velocityEnabled", false));
        int[] velocity = engineVelocity(tone);
        int[] inputs = velocityInputs(tone, "velocityInputs");
        float[] curve = new float[10];
        for (int i = 0; i < 5; i++) { curve[i] = velocity[i]; curve[5 + i] = inputs[i]; }
        return BronzeEngine.nativeConfigureTone(index, active, tone.optInt("type"), floats(tone.optJSONArray("values")),
            curve, tone.optBoolean("envelopeEnabled"));
    }

    /** Set by BronzeDeck: whether a module's sound takes the pedal noise. */
    static java.util.function.IntPredicate pedalNoiseAllowed = index -> false;
    /** Set by BronzeDeck: whether a module's sound takes the release noise. */
    static java.util.function.IntPredicate releaseNoiseAllowed = index -> false;

    static final int[] VELOCITY_GRID = {0, 32, 64, 96, 127};

    /** BronzeVelocityInputs: five non-decreasing positions 0-127; anything else is the fixed grid. */
    static int[] velocityInputs(JSONObject page, String key) {
        JSONArray values = page == null ? null : page.optJSONArray(key);
        if (values == null || values.length() != 5) return VELOCITY_GRID.clone();
        int[] result = new int[5];
        for (int i = 0; i < 5; i++) {
            int value = values.optInt(i, -1);
            if (value < 0 || value > 127 || (i > 0 && value < result[i - 1])) return VELOCITY_GRID.clone();
            result[i] = value;
        }
        return result;
    }

    /** BronzeVelocityInputs.moving: a dragged point stays between its neighbours. */
    static int[] movingInput(int[] inputs, int point, int value) {
        int[] next = inputs.clone();
        int low = point == 0 ? 0 : next[point - 1], high = point == 4 ? 127 : next[point + 1];
        next[point] = Math.min(high, Math.max(low, value));
        return next;
    }

    static boolean sendPerformance(int index, JSONObject p) {
        float[] routing = {p.optInt("input", -1), p.optInt("lowNote"), p.optInt("highNote", 127), p.optInt("octave"),
            p.optInt("polyphony", 64), p.optInt("outputStart"), p.optInt("outputCount", 2), p.optInt("mode")};
        int[] curve = intArray(p.optJSONArray("velocityCurve"), 0);
        int[] inputs = velocityInputs(p, "velocityInputs");
        // Engine contract: heights, limit, ceiling, point positions, Pedal Noise, Amp and Release Noise.
        boolean pedal = index < 6 && p.optBoolean("pedalNoise") && pedalNoiseAllowed.test(index);
        boolean release = index < 4 && p.optBoolean("releaseNoise") && releaseNoiseAllowed.test(index);
        float[] velocity = {curve[0], curve[1], curve[2], curve[3], curve[4], p.optInt("velocityIgnoreAbove", 127), p.optInt("velocityCeiling", 127),
            inputs[0], inputs[1], inputs[2], inputs[3], inputs[4], pedal ? 1 : 0,
            (float) Math.max(0, Math.min(72, Math.round(p.optDouble("pedalNoiseDb", PEDAL_NOISE_DEFAULT_DB)) + 60)),
            (float) ampDepth(p),
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, release ? 1 : 0,
            (float) Math.max(0, Math.min(72, Math.round(p.optDouble("releaseNoiseDb", PEDAL_NOISE_DEFAULT_DB)) + 60))};
        // Curva do amplificador (tela do No Sens): 5 alturas e 5 posições.
        int[] amp = p.has("ampCurve") ? intArray(p.optJSONArray("ampCurve"), 0) : VELOCITY_CURVES[1];
        int[] ampInputs = velocityInputs(p, "ampInputs");
        for (int i = 0; i < 5; i++) { velocity[15 + i] = Math.max(0, Math.min(127, amp[i])); velocity[20 + i] = ampInputs[i]; }
        if (!BronzeEngine.nativeConfigurePerformance(index, routing, velocity, p.optBoolean("sustain", true),
            p.optBoolean("modulation", true), ampDepth(p) == 0, p.optBoolean("dualMono"))) return false;
        // The organ's modulation is sent on its own; the synth routes the wheel itself.
        if (index == 6 || index == 7) return true;
        return sendModulation(index, p);
    }

    static boolean sendModulation(int index, JSONObject p) {
        return BronzeEngine.nativeConfigureModuleModulation(index, p.optInt("modulationMode"),
            (float) p.optDouble("modulationRate", 6.85), (float) p.optDouble("modulationIntensity", 1));
    }

    static boolean sendGlide(int index, JSONObject p, JSONObject envelope, double tempo) {
        if (index == 6 || index == 7) return true;
        return BronzeEngine.nativeConfigureGlide(index, p.optBoolean("portamento"), p.optBoolean("glideVelocityGate"),
            p.optBoolean("glideVelocityInverted"), p.optInt("glideVelocityThreshold", 64))
            && sendEnvelope(index, envelope, glideTime(p, tempo));
    }

    static int velocityMode(JSONObject value, String curveKey) {
        if (value.has("velocityMode")) return value.optInt("velocityMode", 4);
        int[] curve = intArray(value.optJSONArray(curveKey), 0);
        for (int i = 0; i < VELOCITY_CURVES.length; i++) if (java.util.Arrays.equals(curve, VELOCITY_CURVES[i])) return i;
        for (int point : curve) if (point != curve[0]) return 4;
        return 3;
    }

    // MARK: equalizer

    static boolean bandIsCut(JSONObject band) { int type = band.optInt("type"); return type == 0 || type == 4; }

    static double bandNormalized(JSONObject band, int parameter) {
        switch (parameter) {
            case 0: return Math.log(band.optDouble("frequency") / 20) / Math.log(1000);
            case 1: return (band.optDouble("gain") + 24) / 48;
            default: return Math.log(band.optDouble("quality") / 0.1) / Math.log(120);
        }
    }

    static void setBandNormalized(JSONObject band, int parameter, double value) throws JSONException {
        if (!Double.isFinite(value)) return;
        double n = clamp(value, 0, 1);
        switch (parameter) {
            case 0: band.put("frequency", clamp(20 * Math.pow(1000, n), 20, 20000)); break;
            case 1: band.put("gain", -24 + n * 48); break;
            default: band.put("quality", clamp(0.1 * Math.pow(120, n), 0.1, 12));
        }
    }

    static String bandText(JSONObject band, int parameter) {
        switch (parameter) {
            case 0: { double f = band.optDouble("frequency"); return f >= 1000 ? format("%.1f kHz", f / 1000) : format("%.0f Hz", f); }
            case 1: return format("%.1f dB", band.optDouble("gain"));
            default: return format("%.2f", band.optDouble("quality"));
        }
    }

    static String cutSlope(int stages) { return stages == 8 ? "Brickwall" : (stages * 12) + " dB/oct"; }

    /** Display response of one band in dB (BronzeEQBand.responseDb). */
    static double responseDb(JSONObject band, double frequency) {
        double sampleRate = 48000;
        int type = band.optInt("type");
        double quality = band.optDouble("quality", 0.7071), gain = band.optDouble("gain", 0);
        if (type == 0 || type == 4) {
            int stages = Math.min(8, Math.max(1, band.optInt("cutStages", 1)));
            double center = Math.min(sampleRate * 0.45, band.optDouble("frequency"));
            double x = Math.tan(Math.PI * frequency / sampleRate) / Math.tan(Math.PI * center / sampleRate);
            double ratio = type == 0 ? 1 / x : x;
            if (stages == 8 && ratio > 1) return -240;
            double base = stages == 8 ? 0 : -10 * Math.log10(1 + Math.pow(ratio, 4.0 * stages));
            double neutral = 1 / (2 * Math.cos(Math.PI / (4.0 * stages)));
            double q = Math.min(12, Math.max(0.1, neutral * quality / 0.7071));
            double real = 1 - x * x;
            return base + 20 * Math.log10(Math.hypot(real, x / neutral) / Math.hypot(real, x / q));
        }
        double w = 2 * Math.PI * frequency / sampleRate;
        double center = 2 * Math.PI * Math.min(sampleRate * 0.49, band.optDouble("frequency")) / sampleRate;
        double a = Math.pow(10, gain / 40), c = Math.cos(center), alpha = Math.sin(center) / (2 * quality);
        double b0 = 1 + alpha * a, b1 = -2 * c, b2 = 1 - alpha * a;
        double a0 = 1 + alpha / a, a1 = -2 * c, a2 = 1 - alpha / a;
        if (type == 1 || type == 3) {
            double slope = Math.min(1, Math.max(0.1, quality));
            double t = Math.sqrt(a) * Math.sin(center) * Math.sqrt((a + 1 / a) * (1 / slope - 1) + 2) / Math.max(1, quality);
            if (type == 1) {
                b0 = a * ((a + 1) - (a - 1) * c + t); b1 = 2 * a * ((a - 1) - (a + 1) * c); b2 = a * ((a + 1) - (a - 1) * c - t);
                a0 = (a + 1) + (a - 1) * c + t; a1 = -2 * ((a - 1) + (a + 1) * c); a2 = (a + 1) + (a - 1) * c - t;
            } else {
                b0 = a * ((a + 1) + (a - 1) * c + t); b1 = -2 * a * ((a - 1) + (a + 1) * c); b2 = a * ((a + 1) + (a - 1) * c - t);
                a0 = (a + 1) - (a - 1) * c + t; a1 = 2 * ((a - 1) - (a + 1) * c); a2 = (a + 1) - (a - 1) * c - t;
            }
        }
        double numerator = Math.hypot(b0 + b1 * Math.cos(w) + b2 * Math.cos(2 * w), -b1 * Math.sin(w) - b2 * Math.sin(2 * w));
        double denominator = Math.hypot(a0 + a1 * Math.cos(w) + a2 * Math.cos(2 * w), -a1 * Math.sin(w) - a2 * Math.sin(2 * w));
        return 20 * Math.log10(numerator / denominator);
    }

    // MARK: helpers

    static String milliseconds(double value) { return value >= 1000 ? format("%.1f s", value / 1000) : format("%.0f ms", value); }

    /** Swift's %g for the values a semitone control holds: no trailing zeros. */
    static String shortNumber(double value) {
        if (value == Math.rint(value)) return String.valueOf((long) value);
        String text = String.format(Locale.US, "%.4f", value).replaceAll("0+$", "");
        return text.endsWith(".") ? text.substring(0, text.length() - 1) : text;
    }

    static String format(String pattern, double value) { return String.format(Locale.US, pattern, value); }

    static double clamp(double value, double min, double max) { return Math.max(min, Math.min(max, value)); }

    static JSONObject copy(JSONObject value) {
        try { return new JSONObject(value.toString()); } catch (JSONException error) { throw new IllegalStateException(error); }
    }

    static JSONArray doubles(double... values) {
        JSONArray result = new JSONArray();
        for (double value : values) { try { result.put(value); } catch (JSONException ignored) { } }
        return result;
    }

    static JSONArray ints(int... values) {
        JSONArray result = new JSONArray();
        for (int value : values) result.put(value);
        return result;
    }

    static int[] intArray(JSONArray values, int fallback) {
        int[] result = {fallback, fallback, fallback, fallback, fallback};
        for (int i = 0; values != null && i < Math.min(5, values.length()); i++) result[i] = values.optInt(i, fallback);
        return result;
    }

    private static float[] floats(JSONArray values) {
        float[] result = new float[values == null ? 0 : values.length()];
        for (int i = 0; i < result.length; i++) result[i] = (float) values.optDouble(i);
        return result;
    }

    private static boolean in(JSONObject v, String key, double min, double max) throws JSONException {
        double value = v.getDouble(key);
        return Double.isFinite(value) && value >= min && value <= max;
    }

    private static boolean inInt(JSONObject v, String key, int min, int max) throws JSONException {
        int value = v.getInt(key);
        return value >= min && value <= max;
    }

    private static boolean all(JSONArray values, int count, double min, double max) throws JSONException {
        if (values.length() != count) return false;
        for (int i = 0; i < count; i++) {
            double value = values.getDouble(i);
            if (!Double.isFinite(value) || value < min || value > max) return false;
        }
        return true;
    }

    private static boolean allInts(JSONArray values, int count, int min, int max) throws JSONException {
        if (values.length() != count) return false;
        for (int i = 0; i < count; i++) {
            int value = values.getInt(i);
            if (value < min || value > max) return false;
        }
        return true;
    }
}
