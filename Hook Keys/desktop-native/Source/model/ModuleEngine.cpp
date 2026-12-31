#include "model/ModuleEngine.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace bk::moduleEngine {

namespace {

const std::vector<int> kGrid{0, 32, 64, 96, 127};

bool present(const juce::var& object, const char* key) {
  const auto value = object.getProperty(key, juce::var());
  return !(value.isVoid() || value.isUndefined());
}

double number(const juce::var& object, const char* key, double fallback) {
  const auto value = object.getProperty(key, juce::var());
  if (value.isVoid() || value.isUndefined()) return fallback;
  const double result = static_cast<double>(value);
  return std::isfinite(result) ? result : fallback;
}

int integer(const juce::var& object, const char* key, int fallback) {
  return static_cast<int>(std::lround(number(object, key, fallback)));
}

bool flag(const juce::var& object, const char* key, bool fallback) {
  const auto value = object.getProperty(key, juce::var());
  return value.isVoid() || value.isUndefined() ? fallback : static_cast<bool>(value);
}

std::vector<double> numbers(const juce::var& object, const char* key) {
  std::vector<double> out;
  const auto value = object.getProperty(key, juce::var());
  if (auto* items = value.getArray())
    for (const auto& item : *items) out.push_back(static_cast<double>(item));
  return out;
}

std::vector<int> integers(const juce::var& object, const char* key, const std::vector<int>& fallback) {
  const auto value = object.getProperty(key, juce::var());
  auto* items = value.getArray();
  if (items == nullptr) return fallback;
  std::vector<int> out;
  for (const auto& item : *items) out.push_back(static_cast<int>(std::lround(static_cast<double>(item))));
  return out;
}

std::uint8_t byte(int value) { return static_cast<std::uint8_t>(std::clamp(value, 0, 127)); }

int fixedOf(const juce::var& object, const char* fixedKey, const std::vector<int>& curve) {
  const int fallback = curve.empty() ? 100 : *std::max_element(curve.begin(), curve.end());
  return std::clamp(integer(object, fixedKey, fallback), 0, 127);
}

const double kPulseMultipliers[] = {1.0, 0.5, 0.25, 0.125, 2.0 / 3, 1.0 / 3, 1.0 / 6, 1.0 / 12};
const double kDelayMultipliers[] = {4.0, 2, 1, 0.5, 0.25, 0.75, 1.0 / 3};

double pulseMultiplier(int division) { return kPulseMultipliers[std::clamp(division, 0, 7)]; }

}  // namespace

double glideTime(const juce::var& p, double bpm) {
  if (!flag(p, "glideSync", false)) return number(p, "glideMs", 0);
  const double tempo = std::round(std::clamp(std::isfinite(bpm) ? bpm : 120.0, 60.0, 600.0));
  return std::round(60000.0 / tempo);
}

bool sendPerformance(Runtime& runtime, int index, const juce::var& p, const ModuleContext& context) {
  const int lowNote = integer(p, "lowNote", 0), highNote = integer(p, "highNote", 127);
  const int outputStart = integer(p, "outputStart", 0), outputCount = integer(p, "outputCount", 2);
  const int ceiling = integer(p, "velocityCeiling", 127);
  // Os limites que o HookKeysNativeEngine.mm confere antes de mandar ao motor.
  if (lowNote > highNote || ceiling == 0 || outputStart + outputCount > 32) return false;
  hook_keys::ModuleConfig config;
  const int input = integer(p, "input", -1);
  config.midiInputSlot = input < 0 ? hook_keys::kAllMidiInputs : static_cast<std::uint8_t>(std::clamp(input, 0, 2));
  config.lowNote = byte(lowNote);
  config.highNote = byte(highNote);
  config.octaveShift = static_cast<std::int8_t>(std::clamp(integer(p, "octave", 0), -3, 3));
  config.polyphony = static_cast<std::uint16_t>(std::clamp(integer(p, "polyphony", 128), 1, 256));
  config.outputChannelStart = static_cast<std::uint8_t>(std::clamp(outputStart, 0, 31));
  config.outputChannelCount = static_cast<std::uint8_t>(std::clamp(outputCount, 1, 2));
  const int mode = integer(p, "mode", 0);
  config.mono = mode > 0;
  config.legato = mode == 2;
  config.sustainInputEnabled = flag(p, "sustain", true);
  config.modulationInputEnabled = flag(p, "modulation", true);
  // velocityDepth: noSensDepth ?? (noSens ? 0 : 50).
  const int depth = present(p, "noSensDepth") ? integer(p, "noSensDepth", 50) : (flag(p, "noSens", false) ? 0 : 50);
  config.noVelocitySensitivity = depth == 0;
  config.velocityAmpDepth = static_cast<float>(std::clamp(depth, 0, 100)) / 100.0f;
  config.outputDualMono = flag(p, "dualMono", false);

  // engineVelocityCurve / engineVelocityInputs.
  const int velocityMode = integer(p, "velocityMode", -1);
  auto curve = integers(p, "velocityCurve", kGrid);
  std::vector<int> inputs = integers(p, "velocityInputs", kGrid);
  if (velocityMode == 5) {
    curve.assign(context.globalCurve.begin(), context.globalCurve.end());
    inputs.assign(context.globalInputs.begin(), context.globalInputs.end());
  } else if (velocityMode == 3) {
    curve.assign(5, fixedOf(p, "velocityFixedValue", curve));
    inputs = kGrid;
  }
  for (std::size_t i = 0; i < 5; ++i) {
    config.velocityCurve[i] = byte(i < curve.size() ? curve[i] : kGrid[i]);
    config.velocityCurveInputs[i] = byte(i < inputs.size() ? inputs[i] : kGrid[i]);
  }
  const int ignoreAbove = std::clamp(integer(p, "velocityIgnoreAbove", 127), 0, 127);
  config.velocityIgnoreAbove = byte(ignoreAbove);
  config.velocityCeiling = byte(ceiling);
  config.velocityIgnoreBelow = byte(std::min(ignoreAbove, std::max(0, integer(p, "velocityIgnoreBelow", 0))));

  // engineAmpCurve.
  const int ampMode = integer(p, "ampMode", -1);
  auto ampCurve = integers(p, "ampCurve", kGrid);
  auto ampInputs = integers(p, "ampInputs", kGrid);
  if (ampMode == 3) {
    ampCurve.assign(5, fixedOf(p, "ampFixedValue", ampCurve));
    ampInputs = kGrid;
  }
  for (std::size_t i = 0; i < 5; ++i) {
    config.ampVelocityCurve[i] = byte(i < ampCurve.size() ? ampCurve[i] : kGrid[i]);
    config.ampVelocityInputs[i] = byte(i < ampInputs.size() ? ampInputs[i] : kGrid[i]);
  }

  // O volume vai como dB inteiro (+60 no ABI do Mac, até +12 dB).
  auto noiseDb = [&](const char* key, double fallback) {
    return static_cast<float>(std::min(12L, std::lround(number(p, key, fallback))));
  };
  config.pedalNoise = context.pedalNoise && flag(p, "pedalNoise", true);
  config.pedalNoiseDb = noiseDb("pedalNoiseDb", -26);
  config.releaseNoise = context.releaseNoise && flag(p, "releaseNoise", true);
  config.releaseNoiseDb = noiseDb("releaseNoiseDb", -33);
  config.felt = context.felt && flag(p, "felt", true);
  config.feltDb = noiseDb("feltDb", -14);
  // Só o módulo Organ usa o modo 1; todos os timbres usam o modo 2.
  config.sameKeyMode = index == 6 ? 1 : 2;
  config.rePedaling = flag(p, "rePedaling", false);
  config.pitchBendInputEnabled = flag(p, "pitchBend", true);
  const auto slot = static_cast<std::size_t>(index);
  if (!runtime.setModulePerformance(slot, config)) return false;
  if (!runtime.setModulePitch(slot, static_cast<float>(std::round(number(p, "tuning", 0))), integer(p, "transpose", 0),
                              static_cast<float>(number(p, "lowCutHz", 20)))) return false;
  if (index == 6 || index == 7) return true;
  return runtime.setModuleModulationMode(slot, static_cast<std::uint8_t>(std::clamp(integer(p, "modulationMode", 1), 0, 4)),
                                         static_cast<float>(number(p, "modulationRate", 6.85)),
                                         static_cast<float>(number(p, "modulationIntensity", 1.0)));
}

bool sendEnvelope(Runtime& runtime, int index, const juce::var& e, const juce::var& p, const ModuleContext& context) {
  return runtime.setModuleEnvelope(static_cast<std::size_t>(index), static_cast<float>(number(e, "attackMs", 0)),
                                   static_cast<float>(number(e, "holdMs", 15000)), static_cast<float>(number(e, "decayMs", 25000)),
                                   static_cast<float>(number(e, "releaseMs", 300)), static_cast<float>(glideTime(p, context.tempo)),
                                   static_cast<float>(number(e, "sustainDb", 0)));
}

bool sendGlide(Runtime& runtime, int index, const juce::var& p, const juce::var& envelope, const ModuleContext& context) {
  if (index == 6 || index == 7) return true;
  hook_keys::GlideBehavior behavior;
  behavior.portamento = flag(p, "portamento", false);
  behavior.velocityGateEnabled = flag(p, "glideVelocityGate", false);
  behavior.velocityGateInverted = flag(p, "glideVelocityInverted", false);
  behavior.velocityThreshold = byte(integer(p, "glideVelocityThreshold", 64));
  if (!runtime.setGlideBehavior(static_cast<std::size_t>(index), behavior)) return false;
  return sendEnvelope(runtime, index, envelope, p, context);
}

bool sendTone(Runtime& runtime, int index, const juce::var& tone) {
  // BronzeTone(): Cutoff, Gain, Attack, Decay, Sustain, Release, Depth.
  std::vector<double> values = numbers(tone, "values");
  const std::vector<double> initial{20000, 0, 5, 200, 1, 200, 4};
  if (values.size() != 7) values = initial;
  for (auto& value : values) if (!std::isfinite(value)) return false;
  // Bronze B3 sem o Gain interno: vai sempre 0 dB.
  if (index == 6) values[1] = 0;
  const int type = integer(tone, "type", 0);
  if (type < 0 || type > 3) return false;
  const bool envelopeEnabled = flag(tone, "envelopeEnabled", false);
  const bool hasVelocityFlag = present(tone, "velocityEnabled");
  const bool velocityEnabled = flag(tone, "velocityEnabled", false);
  const bool enabled = index != 6 && (flag(tone, "enabled", false) || values[0] < 20000 || envelopeEnabled || (hasVelocityFlag && velocityEnabled));
  // engineVelocity.
  auto velocity = integers(tone, "velocity", {127, 127, 127, 127, 127});
  if (velocity.size() != 5) velocity.assign(5, 127);
  if (hasVelocityFlag) {
    if (!velocityEnabled) velocity.assign(5, 127);
    else {
      const double top = values[0], floor = std::min(top, number(tone, "velocityCutoffHz", 100));
      const double span = std::log(top / 20);
      for (auto& point : velocity) {
        if (!(span > 0)) { point = 127; continue; }
        const double frequency = floor * std::pow(top / floor, point / 127.0);
        point = std::clamp(static_cast<int>(std::lround(127 * std::log(frequency / 20) / span)), 0, 127);
      }
    }
  }
  const auto inputs = integers(tone, "velocityInputs", kGrid);
  hook_keys::CutoffConfig filter;
  filter.enabled = enabled;
  filter.type = static_cast<hook_keys::FilterKind>(type);
  filter.frequencyHz = static_cast<float>(values[0]);
  for (std::size_t i = 0; i < 5; ++i) {
    filter.velocityCurve[i] = byte(velocity[i]);
    filter.velocityInputs[i] = byte(i < inputs.size() ? inputs[i] : kGrid[i]);
  }
  filter.envelope = {envelopeEnabled, static_cast<float>(values[2]), static_cast<float>(values[3]),
                     static_cast<float>(values[4]), static_cast<float>(values[5]), static_cast<float>(values[6])};
  const auto slot = static_cast<std::size_t>(index);
  return runtime.setModuleTone(slot, filter, static_cast<float>(values[1])) && runtime.setModuleGainLimiter(slot, index != 6);
}

bool sendEqualizer(Runtime& runtime, int index, const juce::var& eq) {
  hook_keys::EqConfig config;  // as cinco faixas de fábrica do BronzeEqualizer()
  config.enabled = flag(eq, "enabled", false);
  const auto bands = eq.getProperty("bands", juce::var());
  if (auto* items = bands.getArray()) {
    if (items->size() != 5) return false;
    for (int i = 0; i < 5; ++i) {
      const auto& band = items->getReference(i);
      const int type = integer(band, "type", 2), stages = integer(band, "cutStages", 1);
      if (type < 0 || type > 4 || stages < 1 || stages > 8) return false;
      config.bands[static_cast<std::size_t>(i)] = {true, static_cast<hook_keys::EqBandType>(type),
                                                   static_cast<float>(number(band, "frequency", 1000)),
                                                   static_cast<float>(number(band, "gain", 0)),
                                                   static_cast<float>(number(band, "quality", 0.7071)),
                                                   static_cast<std::uint8_t>(stages)};
    }
  }
  return runtime.setModuleEqualizer(static_cast<std::size_t>(index), config);
}

bool sendReverb(Runtime& runtime, int index, const juce::var& reverb) {
  const int impulse = integer(reverb, "impulse", 0);
  if (impulse < 0 || impulse >= hook_keys::ReverbConfig::kImpulseCount) return false;
  // Sessões de antes do Shimmer têm 4 posições: a quinta nasce com Mix 0,5 e Decay 1.
  auto mixes = numbers(reverb, "mixes"), decays = numbers(reverb, "decays");
  if (mixes.size() == 4) mixes.push_back(0.5);
  if (decays.size() == 4) decays.push_back(1.0);
  const double mix = static_cast<std::size_t>(impulse) < mixes.size() ? mixes[static_cast<std::size_t>(impulse)] : 0.2;
  const double decay = static_cast<std::size_t>(impulse) < decays.size() ? decays[static_cast<std::size_t>(impulse)] : 1.0;
  return runtime.setModuleReverb(static_cast<std::size_t>(index), flag(reverb, "enabled", false), static_cast<std::uint8_t>(impulse),
                                 static_cast<float>(mix), static_cast<float>(decay),
                                 static_cast<float>(std::max(20.0, number(reverb, "lowCutHz", 20))),
                                 static_cast<float>(std::max(0.0, number(reverb, "modulation", 0))));
}

bool sendDelay(Runtime& runtime, int index, const juce::var& delay) {
  hook_keys::DelayConfig config;
  config.enabled = flag(delay, "enabled", false);
  config.sync = flag(delay, "sync", false);
  config.delayMs = static_cast<float>(number(delay, "milliseconds", 500));
  config.beatMultiplier = static_cast<float>(kDelayMultipliers[std::clamp(integer(delay, "division", 2), 0, 6)]);
  config.feedback = static_cast<float>(number(delay, "feedback", 0.35));
  config.mix = static_cast<float>(number(delay, "mix", 0.25));
  return runtime.setModuleDelay(static_cast<std::size_t>(index), config);
}

bool sendSoundEffects(Runtime& runtime, int index, const juce::var& effects) {
  // BronzeProcessor(kind): os valores iniciais de cada efeito quando a sessão não tem ele.
  auto processor = [&](const char* key, std::vector<double> initial, bool& enabled, bool* vinyl) {
    const auto value = effects.getProperty(key, juce::var());
    enabled = flag(value, "enabled", false);
    if (vinyl != nullptr) *vinyl = flag(value, "vinylEnabled", true);
    auto values = numbers(value, "values");
    return values.size() == initial.size() ? values : initial;
  };
  bool compressorOn = false, chorusOn = false, vibesOn = false, vinyl = true, wahOn = false, phaserOn = false, ampOn = false;
  const auto c = processor("compressor", {-18, 4, 10, 160, 0, 1}, compressorOn, nullptr);
  const auto ch = processor("chorus", {0.6, 0.5, 0.35}, chorusOn, nullptr);
  const auto v = processor("vibes", {1, 0.25, -24}, vibesOn, &vinyl);
  const auto w = processor("wah", {1.5, 0.7, 0.6, 0, 1}, wahOn, nullptr);
  const auto ph = processor("phaser", {0.4, 0.7, 0.5, 0.5}, phaserOn, nullptr);
  const auto a = processor("amp", {0.35, 0.5, 0, 1}, ampOn, nullptr);
  auto f = [](double value) { return static_cast<float>(value); };
  const auto slot = static_cast<std::size_t>(index);
  return runtime.setModuleSoundEffects(slot, {compressorOn, f(c[0]), f(c[1]), f(c[2]), f(c[3]), f(c[4]), f(c[5])},
                                       {chorusOn, f(ch[0]), f(ch[1]), f(ch[2])},
                                       {vibesOn, f(v[0]), f(v[1]), vinyl, f(v[2])}) &&
         runtime.setModuleStompEffects(slot, {wahOn, f(w[0]), f(w[1]), f(w[2]), f(w[3]), f(w[4])},
                                       {phaserOn, f(ph[0]), f(ph[1]), f(ph[2]), f(ph[3])},
                                       {ampOn, f(a[0]), f(a[1]), f(a[2]), f(a[3])});
}

bool sendPulse(Runtime& runtime, int index, const juce::var& pulse, const ModuleContext& context) {
  hook_keys::ModuleEffectsConfig::TranceGateConfig config;
  const bool sync = flag(pulse, "sync", true);
  config.enabled = flag(pulse, "enabled", false);
  config.steps = static_cast<std::uint16_t>(std::clamp(integer(pulse, "steps", 65535), 0, 65535));
  config.length = static_cast<std::uint8_t>(std::clamp(integer(pulse, "length", 16), 1, 16));
  config.beatMultiplier = static_cast<float>(sync ? pulseMultiplier(integer(pulse, "division", 2))
                                                  : number(pulse, "rateMs", 125) * context.tempo / 60000);
  config.measureBeats = static_cast<float>(sync ? context.numerator * 4.0 / context.denominator : 0);
  config.gate = static_cast<float>(number(pulse, "gate", 0.5));
  config.depth = static_cast<float>(number(pulse, "depth", 1));
  config.attackMs = static_cast<float>(number(pulse, "attack", 3));
  config.releaseMs = static_cast<float>(number(pulse, "release", 3));
  config.swing = static_cast<float>(number(pulse, "swing", 0));
  return runtime.setTranceGate(static_cast<std::size_t>(index), config);
}

bool sendArpeggiator(Runtime& runtime, int index, const juce::var& arp, const ModuleContext& context) {
  const int mode = integer(arp, "mode", 0), octaves = integer(arp, "octaves", 1);
  if (mode < 0 || mode > 4 || octaves < 1 || octaves > 4) return false;
  const bool sync = flag(arp, "sync", true), enabled = flag(arp, "enabled", false);
  const double measure = context.numerator * 4.0 / context.denominator;
  hook_keys::NativeArpeggiatorConfig config;
  config.enabled = enabled;
  config.mode = static_cast<std::uint8_t>(mode);
  config.octaves = static_cast<std::uint8_t>(octaves);
  config.beatMultiplier = static_cast<float>(sync ? pulseMultiplier(integer(arp, "division", 2))
                                                  : number(arp, "rateMs", 125) * context.tempo / 60000);
  config.measureBeats = static_cast<float>(sync ? measure : 0);
  config.gate = static_cast<float>(number(arp, "gate", 0.72));
  config.swing = static_cast<float>(number(arp, "swing", 0));
  config.autoFaderEnabled = enabled && flag(arp, "autoFaderEnabled", false);
  config.autoFaderBeats = static_cast<float>(measure * (flag(arp, "autoFaderHalf", false) ? 0.5 : 1));
  config.autoFaderDepthDb = static_cast<float>(number(arp, "autoFaderDepthDb", 5));
  return runtime.setNativeArpeggiator(static_cast<std::size_t>(index), config);
}

bool sendSynth(Runtime& runtime, const juce::var& synth) {
  hook_keys::CatSynthSettings config;  // sem "synth" na sessão: o patch de fábrica do motor
  const auto patch = numbers(synth, "catPatch");
  if (patch.size() == config.patch.size()) {
    for (std::size_t i = 0; i < patch.size(); ++i) config.patch[i] = static_cast<float>(patch[i]);
    config.holdMs = static_cast<float>(number(synth, "holdMs", 0));
  } else if (present(synth, "holdMs")) {
    config.holdMs = static_cast<float>(number(synth, "holdMs", config.holdMs));
  }
  // engineOptions: osciladores desligados (bits 0-2) e Glide Auto (8).
  unsigned options = flag(synth, "glideAuto", false) ? 8u : 0u;
  const auto off = synth.getProperty("oscillatorsOff", juce::var());
  if (auto* items = off.getArray())
    for (int i = 0; i < 3 && i < items->size(); ++i)
      if (static_cast<bool>(items->getReference(i))) options |= 1u << i;
  config.options = options & 15u;
  return runtime.setSynthConfig(config);
}

bool sendModule(Runtime& runtime, int index, const juce::var& module, const ModuleContext& context) {
  const auto performance = module.getProperty("performance", juce::var());
  const auto envelope = module.getProperty("envelope", juce::var());
  bool ok = sendPerformance(runtime, index, performance, context);
  ok = sendGlide(runtime, index, performance, envelope, context) && ok;
  ok = sendTone(runtime, index, module.getProperty("tone", juce::var())) && ok;
  const double fader = number(module, "fader", 1.0);
  ok = runtime.setModuleGainDb(static_cast<std::size_t>(index), static_cast<float>(fader <= 0 ? -90 : 36 * std::min(1.0, fader) - 36)) && ok;
  ok = sendEqualizer(runtime, index, module.getProperty("equalizer", juce::var())) && ok;
  ok = sendReverb(runtime, index, module.getProperty("reverb", juce::var())) && ok;
  ok = sendDelay(runtime, index, module.getProperty("delay", juce::var())) && ok;
  ok = sendSoundEffects(runtime, index, module.getProperty("soundEffects", juce::var())) && ok;
  ok = sendPulse(runtime, index, module.getProperty("pulse", juce::var()), context) && ok;
  ok = sendArpeggiator(runtime, index, module.getProperty("arpeggiator", juce::var()), context) && ok;
  if (index != 6) ok = sendEnvelope(runtime, index, envelope, performance, context) && ok;
  return ok;
}

}  // namespace bk::moduleEngine
