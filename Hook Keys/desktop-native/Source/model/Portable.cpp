#include "model/Portable.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace bk::portable {

namespace {

juce::var copy(const juce::var& value) {
  if (!value.isObject() && !value.isArray()) return value;  // JSON::parse só lê objeto ou lista
  return juce::JSON::parse(juce::JSON::toString(value, true));
}

bool isNumber(const juce::var& value) { return !value.isBool() && (value.isInt() || value.isInt64() || value.isDouble()); }

/// number(dictionary, key, fallback, range) do Swift: só números (não Bool), presos na faixa.
double num(const juce::var& dictionary, const char* key, double fallback, double low, double high) {
  const auto value = dictionary.getProperty(key, juce::var());
  if (!isNumber(value)) return fallback;
  const double n = static_cast<double>(value);
  if (!std::isfinite(n)) return fallback;
  return std::min(high, std::max(low, n));
}

std::optional<bool> boolean(const juce::var& dictionary, const char* key) {
  const auto value = dictionary.getProperty(key, juce::var());
  if (!value.isBool()) return std::nullopt;
  return static_cast<bool>(value);
}

std::optional<juce::String> string(const juce::var& dictionary, const char* key) {
  const auto value = dictionary.getProperty(key, juce::var());
  if (!value.isString()) return std::nullopt;
  return value.toString();
}

/// ["a", "b"].firstIndex(of: value ?? fallback): -1 quando não acha.
int indexIn(const std::vector<const char*>& names, const juce::var& dictionary, const char* key, const char* fallback) {
  const auto value = string(dictionary, key).value_or(fallback);
  for (std::size_t i = 0; i < names.size(); ++i) if (value == names[i]) return static_cast<int>(i);
  return -1;
}

bool present(const juce::var& dictionary, const char* key) {
  const auto value = dictionary.getProperty(key, juce::var());
  return !(value.isVoid() || value.isUndefined());
}

juce::var dictionaryOf(const juce::var& dictionary, const char* key) {
  const auto value = dictionary.getProperty(key, juce::var());
  return value.isObject() && !value.isArray() ? value : juce::var();
}

/// points com 5 números finitos, arredondados e presos em 0...127.
std::optional<juce::var> points(const juce::var& dictionary, const char* key) {
  const auto value = dictionary.getProperty(key, juce::var());
  const auto* items = value.getArray();
  if (items == nullptr || items->size() != 5) return std::nullopt;
  juce::Array<juce::var> out;
  for (const auto& item : *items) {
    if (!isNumber(item) || !std::isfinite(static_cast<double>(item))) return std::nullopt;
    out.add(static_cast<int>(std::lround(std::clamp(static_cast<double>(item), 0.0, 127.0))));
  }
  return juce::var(out);
}

juce::DynamicObject& child(juce::DynamicObject& parent, const char* key, const std::function<juce::var()>& initial) {
  auto value = parent.getProperty(key);
  if (!value.isObject() || value.isArray()) {
    value = initial();
    parent.setProperty(key, value);
  }
  return *parent.getProperty(key).getDynamicObject();
}

juce::var gridArray() { return juce::var(juce::Array<juce::var>{0, 32, 64, 96, 127}); }

bool isGrid(const juce::var& value) {
  const auto* items = value.getArray();
  if (items == nullptr || items->size() != 5) return false;
  const int grid[] = {0, 32, 64, 96, 127};
  for (int i = 0; i < 5; ++i) if (static_cast<int>(items->getReference(i)) != grid[i]) return false;
  return true;
}

juce::var initialPerformance(int index) {
  auto* p = new juce::DynamicObject();
  p->setProperty("input", -1);
  p->setProperty("lowNote", 21);
  p->setProperty("highNote", 108);
  p->setProperty("octave", 0);
  p->setProperty("polyphony", index == 6 ? 256 : index == 7 ? 128 : 70);
  p->setProperty("outputStart", 0);
  p->setProperty("outputCount", 2);
  p->setProperty("mode", 0);
  p->setProperty("sustain", true);
  p->setProperty("modulation", true);
  p->setProperty("noSens", index == 6);
  p->setProperty("dualMono", false);
  p->setProperty("velocityCurve", gridArray());
  p->setProperty("velocityIgnoreAbove", 127);
  p->setProperty("velocityCeiling", 127);
  p->setProperty("modulationMode", index == 6 ? 4 : 1);
  p->setProperty("modulationRate", 6.85);
  p->setProperty("modulationIntensity", 1.0);
  p->setProperty("glideMs", 0.0);
  p->setProperty("glideSync", false);
  p->setProperty("portamento", false);
  p->setProperty("glideVelocityGate", false);
  p->setProperty("glideVelocityInverted", false);
  p->setProperty("glideVelocityThreshold", 64);
  return juce::var(p);
}

juce::var initialTone() {
  auto* t = new juce::DynamicObject();
  t->setProperty("enabled", false);
  t->setProperty("type", 0);
  t->setProperty("values", juce::var(juce::Array<juce::var>{20000.0, 0.0, 5.0, 200.0, 1.0, 200.0, 4.0}));
  t->setProperty("velocity", juce::var(juce::Array<juce::var>{127, 127, 127, 127, 127}));
  t->setProperty("envelopeEnabled", false);
  return juce::var(t);
}

juce::var initialArpeggiator() {
  auto* a = new juce::DynamicObject();
  a->setProperty("enabled", false);
  a->setProperty("sync", true);
  a->setProperty("mode", 0);
  a->setProperty("division", 2);
  a->setProperty("rateMs", 125.0);
  a->setProperty("octaves", 1);
  a->setProperty("gate", 0.72);
  a->setProperty("swing", 0.0);
  a->setProperty("autoFaderEnabled", false);
  a->setProperty("autoFaderHalf", false);
  a->setProperty("autoFaderDepthDb", 5.0);
  return juce::var(a);
}

juce::var initialPulse() {
  auto* p = new juce::DynamicObject();
  p->setProperty("enabled", false);
  p->setProperty("sync", true);
  p->setProperty("division", 2);
  p->setProperty("rateMs", 125.0);
  p->setProperty("steps", 65535);
  p->setProperty("length", 16);
  p->setProperty("gate", 0.5);
  p->setProperty("depth", 1.0);
  p->setProperty("attack", 3.0);
  p->setProperty("release", 3.0);
  p->setProperty("swing", 0.0);
  return juce::var(p);
}

struct Processor {
  const char* key;      // chave Codable do Swift
  const char* webKey;   // chave do catálogo
  std::vector<const char*> parameters;
  std::vector<double> minimum, maximum, initial;
  std::vector<bool> percent;
};

const std::vector<Processor>& processors() {
  static const std::vector<Processor> list{
      {"compressor", "compressor", {"thresholdDb", "ratio", "attackMs", "releaseMs", "gainDb", "mix"},
       {-60, 1, 1, 5, -24, 0}, {0, 20, 250, 3000, 24, 1}, {-18, 4, 10, 160, 0, 1}, {false, false, false, false, false, true}},
      {"chorus", "chorus", {"rateHz", "depth", "mix"}, {0.05, 0, 0}, {8, 1, 1}, {0.6, 0.5, 0.35}, {false, true, true}},
      {"vibes", "lofi", {"rateHz", "amountSemitones", "noiseDb"}, {0.05, 0, -36}, {8, 1, 0}, {1, 0.25, -24}, {false, false, false}},
      {"wah", "wah", {"rateHz", "depth", "resonance", "envelope", "mix"}, {0.05, 0, 0, 0, 0}, {8, 1, 1, 1, 1},
       {1.5, 0.7, 0.6, 0, 1}, {false, true, true, true, true}},
      {"phaser", "phaser", {"rateHz", "depth", "feedback", "mix"}, {0.05, 0, 0, 0}, {8, 1, 0.9, 1}, {0.4, 0.7, 0.5, 0.5},
       {false, true, true, true}},
      {"amp", "amp", {"drive", "tone", "levelDb", "mix"}, {0, 0, -24, 0}, {1, 1, 12, 1}, {0.35, 0.5, 0, 1}, {true, true, false, true}},
  };
  return list;
}

juce::var initialProcessor(const Processor& kind) {
  auto* p = new juce::DynamicObject();
  p->setProperty("enabled", false);
  juce::Array<juce::var> values;
  for (double value : kind.initial) values.add(value);
  p->setProperty("values", values);
  p->setProperty("vinylEnabled", true);
  return juce::var(p);
}

const char* kReverbKeys[] = {"room1", "room2", "hall1", "hall2", "shimmer"};

}  // namespace

juce::var settingsFromPortable(const juce::var& values, int moduleIndex, const juce::var& factorySettings) {
  juce::var settings = copy(factorySettings);
  if (!settings.isObject()) settings = juce::var(new juce::DynamicObject());
  auto& root = *settings.getDynamicObject();

  // Envelope.
  auto& envelope = child(root, "envelope", [] { return juce::var(new juce::DynamicObject()); });
  auto value = [](juce::DynamicObject& object, const char* key, double fallback) {
    const auto v = object.getProperty(key);
    return v.isVoid() ? fallback : static_cast<double>(v);
  };
  envelope.setProperty("attackMs", num(values, "attackMs", value(envelope, "attackMs", 0), 0, 15000));
  envelope.setProperty("holdMs", num(values, "holdMs", value(envelope, "holdMs", 15000), 0, 15000));
  envelope.setProperty("decayMs", num(values, "decayMs", value(envelope, "decayMs", 25000), 0, 25000));
  envelope.setProperty("releaseMs", num(values, "releaseMs", value(envelope, "releaseMs", 300), 0, 25000));
  if (present(values, "releaseBeforeDrumMs"))
    envelope.setProperty("releaseBeforeDrumMs", num(values, "releaseBeforeDrumMs", value(envelope, "releaseMs", 300), 0, 25000));
  envelope.setProperty("sustainDb", num(values, "sustainDb", value(envelope, "sustainDb", 0), -60, 0));

  auto& equalizer = child(root, "equalizer", [] { return juce::var(new juce::DynamicObject()); });
  if (auto enabled = boolean(values, "eqEnabled")) equalizer.setProperty("enabled", *enabled);

  // Performance (a polifonia padrão é a mesma em todos os timbres: o catálogo não a muda).
  auto& performance = child(root, "performance", [moduleIndex] { return initialPerformance(moduleIndex); });
  performance.setProperty("polyphony", moduleIndex == 6 ? 256 : moduleIndex == 7 ? 128 : 70);
  performance.setProperty("mode", string(values, "voiceMode").value_or("") == "mono" ? 1 : 0);
  performance.setProperty("glideMs", num(values, "glideMs", value(performance, "glideMs", 0), 0, 5000));
  if (auto sync = boolean(values, "glideSync")) performance.setProperty("glideSync", *sync);
  const bool portamento = string(values, "glideMode").value_or("") == "portamento";
  performance.setProperty("portamento", portamento);
  if (portamento) performance.setProperty("mode", 1);
  performance.setProperty("glideVelocityGate", boolean(values, "glideVelocityEnabled").value_or(false));
  performance.setProperty("glideVelocityInverted", boolean(values, "glideVelocityInverted").value_or(false));
  performance.setProperty("glideVelocityThreshold", static_cast<int>(num(values, "glideVelocityThreshold", 64, 0, 127)));
  if (auto noSens = boolean(values, "noVelocitySensitivity")) performance.setProperty("noSens", *noSens);
  if (present(values, "velocityAmpDepth")) {
    // setVelocityDepth: 0 = No Sens; 50 é o padrão e não fica salvo.
    const int depth = std::clamp(static_cast<int>(std::lround(num(values, "velocityAmpDepth", 50, 0, 100))), 0, 100);
    performance.setProperty("noSens", depth == 0);
    if (depth == 0 || depth == 50) performance.removeProperty("noSensDepth");
    else performance.setProperty("noSensDepth", depth);
  }
  const bool pan = string(values, "modulationMode").value_or("") == "pan";
  performance.setProperty("modulationIntensity", num(values, pan ? "panIntensity" : "tremoloIntensity", 100, 0, 100) / 100);
  performance.setProperty("velocityCeiling", static_cast<int>(num(values, "velocityCeiling", 127, 1, 127)));
  const int ignoreAbove = static_cast<int>(num(values, "velocityLimit", 127, 0, 127));
  const int floor = static_cast<int>(num(values, "velocityFloor", 0, 0, 127));
  performance.setProperty("velocityIgnoreAbove", ignoreAbove);
  const int bottom = std::min(ignoreAbove, std::max(0, floor));
  if (bottom == 0) performance.removeProperty("velocityIgnoreBelow");
  else performance.setProperty("velocityIgnoreBelow", bottom);
  const int modulationMode = indexIn({"user", "lfo", "tremolo", "pan", "rotary"}, values, "modulationMode", "user");
  performance.setProperty("modulationMode", std::max(0, modulationMode));
  performance.setProperty("modulationRate", num(values, "modulationRateHz", value(performance, "modulationRate", 6.85), 0.1, 20));
  const auto ampCurve = dictionaryOf(values, "ampVelocityCurve");
  if (ampCurve.isObject()) {
    if (auto curve = points(ampCurve, "points")) {
      if (isGrid(*curve)) performance.removeProperty("ampCurve");
      else performance.setProperty("ampCurve", *curve);
    }
    const int mode = indexIn({"soft", "middle", "hard", "fixed", "user"}, ampCurve, "mode", "");
    if (mode < 0) performance.removeProperty("ampMode"); else performance.setProperty("ampMode", mode);
    if (auto user = points(ampCurve, "userPoints")) performance.setProperty("ampUserCurve", *user);
    if (present(ampCurve, "fixedValue")) performance.setProperty("ampFixedValue", static_cast<int>(num(ampCurve, "fixedValue", 100, 0, 127)));
  }
  const auto velocityCurve = dictionaryOf(values, "velocityCurve");
  if (velocityCurve.isObject()) {
    if (auto curve = points(velocityCurve, "points")) performance.setProperty("velocityCurve", *curve);
    const int mode = indexIn({"soft", "middle", "hard", "fixed", "user", "global"}, velocityCurve, "mode", "");
    if (mode < 0) performance.removeProperty("velocityMode"); else performance.setProperty("velocityMode", mode);
    if (auto user = points(velocityCurve, "userPoints")) performance.setProperty("velocityUserCurve", *user);
    else if (mode == 4) performance.setProperty("velocityUserCurve", copy(performance.getProperty("velocityCurve")));
    performance.setProperty("velocityFixedValue", static_cast<int>(num(velocityCurve, "fixedValue", 100, 0, 127)));
  }

  // Tone (filtro e Gain).
  auto& tone = child(root, "tone", [] { return initialTone(); });
  auto toneValues = tone.getProperty("values");
  if (!toneValues.isArray() || toneValues.size() != 7) {
    toneValues = initialTone().getProperty("values", {});
    tone.setProperty("values", toneValues);
  }
  auto* toneArray = tone.getProperty("values").getArray();
  auto toneAt = [&](int index) { return static_cast<double>(toneArray->getReference(index)); };
  toneArray->set(1, num(values, "gainDb", toneAt(1), -36, 12));
  if (auto limiter = boolean(values, "gainLimiterEnabled")) tone.setProperty("gainLimiterEnabled", *limiter);
  toneArray->set(0, num(values, "cutoffHz", toneAt(0), 20, 20000));
  tone.setProperty("type", std::max(0, indexIn({"lowpass2", "lowpass4", "highpass2", "highpass4"}, values, "cutoffFilterType", "lowpass2")));
  tone.setProperty("velocityEnabled", boolean(values, "filterVelocityEnabled").value_or(false));
  tone.setProperty("velocityCutoffHz", num(values, "filterVelocityCutoffHz", 100, 20, 20000));
  const auto filterCurve = dictionaryOf(values, "filterVelocityCurve");
  if (filterCurve.isObject()) {
    const int mode = indexIn({"soft", "middle", "hard", "fixed", "user"}, filterCurve, "mode", "");
    if (mode < 0) tone.removeProperty("velocityMode"); else tone.setProperty("velocityMode", mode);
    if (auto curve = points(filterCurve, "points")) tone.setProperty("velocity", *curve);
    if (auto user = points(filterCurve, "userPoints")) tone.setProperty("velocityUserCurve", *user);
    tone.setProperty("velocityFixedValue", static_cast<int>(num(filterCurve, "fixedValue", 127, 0, 127)));
  }
  const auto cutoffEnvelope = dictionaryOf(values, "cutoffEnvelope");
  if (cutoffEnvelope.isObject()) {
    tone.setProperty("envelopeEnabled", boolean(cutoffEnvelope, "enabled").value_or(false));
    toneArray->set(2, num(cutoffEnvelope, "attackMs", 5, 0, 15000));
    toneArray->set(3, num(cutoffEnvelope, "decayMs", 200, 0, 25000));
    toneArray->set(4, num(cutoffEnvelope, "sustain", 100, 0, 100) / 100);
    toneArray->set(5, num(cutoffEnvelope, "releaseMs", 200, 0, 25000));
    toneArray->set(6, num(cutoffEnvelope, "depthOctaves", 4, 0, 8));
  }

  // Equalizador: as 5 faixas.
  const auto* bands = values.getProperty("eqBands", juce::var()).getArray();
  auto equalizerBands = equalizer.getProperty("bands");
  if (bands != nullptr && bands->size() == 5 && equalizerBands.isArray() && equalizerBands.size() == 5) {
    for (int i = 0; i < 5; ++i) {
      const auto& band = bands->getReference(i);
      if (!band.isObject()) continue;
      auto target = equalizerBands[i];
      auto* object = target.getDynamicObject();
      if (object == nullptr) continue;
      const int type = indexIn({"low-cut", "low-shelf", "band", "high-shelf", "high-cut"}, band, "type", "band");
      object->setProperty("type", type < 0 ? 2 : type);
      object->setProperty("frequency", num(band, "frequency", static_cast<double>(object->getProperty("frequency")), 20, 20000));
      object->setProperty("gain", num(band, "gain", 0, -24, 24));
      object->setProperty("quality", num(band, "q", 1, 0.1, 12));
      object->setProperty("cutStages", static_cast<int>(num(band, "cutStages", 1, 1, 8)));
    }
  }

  const auto delay = dictionaryOf(values, "delay");
  if (delay.isObject()) {
    auto& target = child(root, "delay", [] { return juce::var(new juce::DynamicObject()); });
    target.setProperty("enabled", boolean(delay, "enabled").value_or(false));
    target.setProperty("sync", boolean(delay, "sync").value_or(false));
    const int division = indexIn({"1/1", "1/2", "1/4", "1/8", "1/16", "1/8 D", "1/8 T"}, delay, "division", "1/4");
    target.setProperty("division", division < 0 ? 2 : division);
    target.setProperty("milliseconds", num(delay, "milliseconds", 500, 1, 2000));
    target.setProperty("feedback", num(delay, "feedback", 35, 0, 95) / 100);
    target.setProperty("mix", num(delay, "mix", 25, 0, 100) / 100);
  }

  const std::vector<const char*> pulseDivisions{"1/4", "1/8", "1/16", "1/32", "1/4 T", "1/8 T", "1/16 T", "1/32 T"};
  const auto arp = dictionaryOf(values, "arpeggiator");
  if (arp.isObject()) {
    auto& target = child(root, "arpeggiator", [] { return initialArpeggiator(); });
    target.setProperty("enabled", moduleIndex != 6 && boolean(arp, "enabled").value_or(false));
    target.setProperty("sync", boolean(arp, "sync").value_or(true));
    target.setProperty("mode", std::max(0, indexIn({"up", "down", "up-down", "played", "random"}, arp, "mode", "up")));
    const int division = indexIn(pulseDivisions, arp, "division", "1/16");
    target.setProperty("division", division < 0 ? 2 : division);
    target.setProperty("rateMs", num(arp, "rateMs", 125, 20, 2000));
    target.setProperty("octaves", static_cast<int>(num(arp, "octaves", 1, 1, 4)));
    target.setProperty("gate", num(arp, "gate", 72, 10, 100) / 100);
    target.setProperty("swing", num(arp, "swing", 0, 0, 75) / 100);
    target.setProperty("autoFaderEnabled", boolean(arp, "autoFaderEnabled").value_or(false));
    target.setProperty("autoFaderHalf", string(arp, "autoFaderDivision").value_or("") == "1/2");
    target.setProperty("autoFaderDepthDb", num(arp, "autoFaderDepthDb", 5, 0, 40));
  }

  const auto gate = dictionaryOf(values, "tranceGate");
  if (gate.isObject()) {
    auto& target = child(root, "pulse", [] { return initialPulse(); });
    target.setProperty("enabled", boolean(gate, "enabled").value_or(false));
    target.setProperty("sync", boolean(gate, "sync").value_or(true));
    const int division = indexIn(pulseDivisions, gate, "division", "1/16");
    target.setProperty("division", division < 0 ? 2 : division);
    target.setProperty("rateMs", num(gate, "rateMs", 125, 20, 2000));
    target.setProperty("length", static_cast<int>(num(gate, "length", 16, 1, 16)));
    target.setProperty("gate", num(gate, "gate", 50, 5, 100) / 100);
    target.setProperty("depth", num(gate, "depth", 100, 0, 100) / 100);
    target.setProperty("attack", num(gate, "attackMs", 3, 0.1, 100));
    target.setProperty("release", num(gate, "releaseMs", 3, 0.1, 100));
    target.setProperty("swing", num(gate, "swing", 0, 0, 75) / 100);
    const auto* steps = gate.getProperty("steps", juce::var()).getArray();
    if (steps != nullptr && steps->size() == 16) {
      bool allBool = true;
      int mask = 0;
      for (int i = 0; i < 16; ++i) {
        const auto& step = steps->getReference(i);
        if (!step.isBool()) { allBool = false; break; }
        if (static_cast<bool>(step)) mask |= 1 << i;
      }
      if (allBool) target.setProperty("steps", mask);
    }
  }

  // Reverb: o espaço escolhido e o Mix/Decay de cada um dos 5 espaços.
  const auto reverb = dictionaryOf(values, "reverb");
  auto& reverbTarget = child(root, "reverb", [] { return juce::var(new juce::DynamicObject()); });
  if (auto enabled = boolean(reverb, "enabled")) reverbTarget.setProperty("enabled", *enabled);
  const double lowCut = num(reverb, "lowCutHz", 20, 20, 1000);
  if (lowCut <= 20.5) reverbTarget.removeProperty("lowCutHz"); else reverbTarget.setProperty("lowCutHz", lowCut);
  const double mod = num(reverb, "mod", 0, 0, 100) / 100;
  if (mod <= 0) reverbTarget.removeProperty("modulation"); else reverbTarget.setProperty("modulation", std::min(1.0, mod));
  const int space = indexIn({"room1", "room2", "hall1", "hall2", "shimmer"}, values, "reverbSpace", "room1");
  reverbTarget.setProperty("impulse", std::max(0, space));
  const auto spaces = dictionaryOf(values, "reverbSpaces");
  juce::Array<juce::var> decays, mixes;
  for (const char* key : kReverbKeys) {
    const auto saved = spaces.isObject() ? dictionaryOf(spaces, key) : juce::var();
    decays.add(num(saved, "decay", 100, 10, 100) / 100);
    mixes.add(num(saved, "mix", num(reverb, "mix", 50, 0, 100), 0, 100) / 100);
  }
  reverbTarget.setProperty("decays", decays);
  reverbTarget.setProperty("mixes", mixes);

  // Efeitos (Compressor, Chorus, Vibes, Wah, Phaser e Amp): % no catálogo, 0...1 no app.
  auto& effects = child(root, "soundEffects", [] { return juce::var(new juce::DynamicObject()); });
  for (const auto& kind : processors()) {
    auto& processor = child(effects, kind.key, [&kind] { return initialProcessor(kind); });
    auto processorValues = processor.getProperty("values");
    if (!processorValues.isArray() || processorValues.size() != static_cast<int>(kind.initial.size())) {
      processor.setProperty("values", initialProcessor(kind).getProperty("values", {}));
    }
    if (!processor.hasProperty("vinylEnabled")) processor.setProperty("vinylEnabled", true);
    if (!processor.hasProperty("enabled")) processor.setProperty("enabled", false);
    const auto raw = dictionaryOf(values, kind.webKey);
    if (!raw.isObject()) continue;
    if (auto enabled = boolean(raw, "enabled")) processor.setProperty("enabled", *enabled);
    if (auto vinyl = boolean(raw, "vinylEnabled")) processor.setProperty("vinylEnabled", *vinyl);
    auto* items = processor.getProperty("values").getArray();
    for (std::size_t i = 0; i < kind.parameters.size(); ++i) {
      const double multiplier = kind.percent[i] ? 100.0 : 1.0;
      const double current = static_cast<double>(items->getReference(static_cast<int>(i)));
      items->set(static_cast<int>(i), num(raw, kind.parameters[i], current * multiplier, kind.minimum[i] * multiplier,
                                          kind.maximum[i] * multiplier) / multiplier);
    }
  }
  return settings;
}

juce::var applying(const juce::var& settings, const juce::var& module) {
  juce::var result = copy(module);
  if (!result.isObject()) result = juce::var(new juce::DynamicObject());
  auto& target = *result.getDynamicObject();
  for (const char* key : {"envelope", "equalizer", "reverb", "delay", "soundEffects", "pulse", "arpeggiator", "performance", "tone"}) {
    const auto value = settings.getProperty(key, juce::var());
    if (value.isVoid() || value.isUndefined()) target.removeProperty(key);
    else target.setProperty(key, copy(value));
  }
  // A rota e a extensão são da faixa do módulo; o volume dos ruídos também.
  const auto original = module.getProperty("performance", juce::var());
  auto performance = target.getProperty("performance");
  if (original.isObject() && performance.isObject()) {
    auto* p = performance.getDynamicObject();
    for (const char* key : {"input", "outputStart", "outputCount", "outputUsesDefault", "dualMono", "sustain", "modulation",
                            "lowNote", "highNote", "octave", "pedalNoiseDb", "releaseNoiseDb", "feltDb"}) {
      const auto value = original.getProperty(key, juce::var());
      if (value.isVoid() || value.isUndefined()) p->removeProperty(key);
      else p->setProperty(key, value);
    }
  }
  return result;
}

// MARK: exportação (BronzePortableBackup.portableModule)

namespace {

double dbl(const juce::var& object, const char* key, double fallback) {
  const auto value = object.getProperty(key, juce::var());
  return isNumber(value) ? static_cast<double>(value) : fallback;
}
int integer(const juce::var& object, const char* key, int fallback) {
  const auto value = object.getProperty(key, juce::var());
  return isNumber(value) ? static_cast<int>(value) : fallback;
}
bool flag(const juce::var& object, const char* key, bool fallback) {
  const auto value = object.getProperty(key, juce::var());
  return value.isBool() ? static_cast<bool>(value) : fallback;
}
bool has(const juce::var& object, const char* key) {
  const auto value = object.getProperty(key, juce::var());
  return !value.isVoid() && !value.isUndefined();
}
juce::var listOr(const juce::var& object, const char* key, const juce::var& fallback) {
  const auto value = object.getProperty(key, juce::var());
  return value.isArray() ? copy(value) : copy(fallback);
}
template <std::size_t N>
juce::String pick(const char* const (&names)[N], int index, int fallback = 0) {
  return names[(index >= 0 && index < static_cast<int>(N)) ? index : fallback];
}

}  // namespace

std::vector<ProcessorKeys> processorKeys() {
  std::vector<ProcessorKeys> list;
  for (const auto& kind : processors()) {
    ProcessorKeys item{kind.key, kind.webKey, {}};
    for (const char* parameter : kind.parameters) item.parameters.push_back(parameter);
    list.push_back(std::move(item));
  }
  return list;
}

double gainDecibels(double fader) { return fader <= 0 ? -90 : 36 * fader - 36; }
double faderFromDecibels(double decibels) { return std::clamp((decibels + 36) / 36, 0.0, 1.0); }

juce::var portableModule(const juce::var& module, int index, int synthBankRevision) {
  const auto p = module.getProperty("performance", juce::var()).isObject() ? module.getProperty("performance", juce::var()) : initialPerformance(index);
  const auto env = module.getProperty("envelope", juce::var());
  const auto reverb = module.getProperty("reverb", juce::var());
  const auto delay = module.getProperty("delay", juce::var());
  const auto eq = module.getProperty("equalizer", juce::var());
  static const char* const curves[] = {"soft", "middle", "hard", "fixed", "user", "global"};
  const int noSensDepth = has(p, "noSensDepth") ? integer(p, "noSensDepth", 50) : (flag(p, "noSens", false) ? 0 : 50);
  auto* settings = new juce::DynamicObject();
  settings->setProperty("attackMs", dbl(env, "attackMs", 0));
  settings->setProperty("holdMs", dbl(env, "holdMs", 15000));
  settings->setProperty("decayMs", dbl(env, "decayMs", 25000));
  settings->setProperty("sustainDb", dbl(env, "sustainDb", 0));
  settings->setProperty("releaseMs", dbl(env, "releaseMs", 300));
  settings->setProperty("eqEnabled", flag(eq, "enabled", false));
  juce::Array<juce::var> bands;
  if (auto* list = eq.getProperty("bands", juce::var()).getArray())
    for (const auto& band : *list) {
      static const char* const types[] = {"low-cut", "low-shelf", "band", "high-shelf", "high-cut"};
      auto* row = new juce::DynamicObject();
      row->setProperty("type", pick(types, integer(band, "type", 2), 2));
      row->setProperty("frequency", dbl(band, "frequency", 1000));
      row->setProperty("q", dbl(band, "quality", 1));
      row->setProperty("gain", dbl(band, "gain", 0));
      row->setProperty("cutStages", integer(band, "cutStages", 1));
      bands.add(juce::var(row));
    }
  settings->setProperty("eqBands", bands);
  const int impulse = std::clamp(integer(reverb, "impulse", 0), 0, 4);
  const auto mixes = reverb.getProperty("mixes", juce::var());
  const auto decays = reverb.getProperty("decays", juce::var());
  auto at = [](const juce::var& list, int i, double fallback) {
    return list.isArray() && i < list.size() ? static_cast<double>(list[i]) : fallback;
  };
  settings->setProperty("reverbSpace", juce::String(kReverbKeys[impulse]));
  auto* reverbRow = new juce::DynamicObject();
  reverbRow->setProperty("enabled", flag(reverb, "enabled", false));
  reverbRow->setProperty("mix", at(mixes, impulse, 0.5) * 100);
  reverbRow->setProperty("lowCutHz", dbl(reverb, "lowCutHz", 20));
  reverbRow->setProperty("mod", dbl(reverb, "modulation", 0) * 100);
  settings->setProperty("reverb", juce::var(reverbRow));
  auto* spaces = new juce::DynamicObject();
  for (int i = 0; i < 5; ++i) {
    auto* space = new juce::DynamicObject();
    space->setProperty("mix", at(mixes, i, 0.5) * 100);
    space->setProperty("decay", at(decays, i, 1) * 100);
    spaces->setProperty(kReverbKeys[i], juce::var(space));
  }
  settings->setProperty("reverbSpaces", juce::var(spaces));
  static const char* const delayDivisions[] = {"1/1", "1/2", "1/4", "1/8", "1/16", "1/8 D", "1/8 T"};
  auto* delayRow = new juce::DynamicObject();
  delayRow->setProperty("enabled", flag(delay, "enabled", false));
  delayRow->setProperty("sync", flag(delay, "sync", false));
  delayRow->setProperty("division", pick(delayDivisions, integer(delay, "division", 2), 2));
  delayRow->setProperty("milliseconds", dbl(delay, "milliseconds", 500));
  delayRow->setProperty("feedback", dbl(delay, "feedback", 0.35) * 100);
  delayRow->setProperty("mix", dbl(delay, "mix", 0.25) * 100);
  settings->setProperty("delay", juce::var(delayRow));
  settings->setProperty("polyphony", integer(p, "polyphony", 70));
  settings->setProperty("voiceMode", integer(p, "mode", 0) == 0 ? "poly" : "mono");
  settings->setProperty("glideMs", dbl(p, "glideMs", 0));
  settings->setProperty("glideSync", flag(p, "glideSync", false));
  settings->setProperty("glideMode", flag(p, "portamento", false) ? "portamento" : "auto");
  settings->setProperty("glideVelocityEnabled", flag(p, "glideVelocityGate", false));
  settings->setProperty("glideVelocityInverted", flag(p, "glideVelocityInverted", false));
  settings->setProperty("glideVelocityThreshold", integer(p, "glideVelocityThreshold", 64));
  settings->setProperty("noVelocitySensitivity", noSensDepth == 0);
  settings->setProperty("velocityAmpDepth", noSensDepth);
  const int ceiling = integer(p, "velocityIgnoreAbove", 127);
  settings->setProperty("velocityCeiling", integer(p, "velocityCeiling", 127));
  settings->setProperty("velocityLimit", ceiling);
  settings->setProperty("velocityFloor", std::clamp(integer(p, "velocityIgnoreBelow", 0), 0, ceiling));
  settings->setProperty("modulationRateHz", dbl(p, "modulationRate", 6.85));
  static const char* const modulationModes[] = {"user", "lfo", "tremolo", "pan", "rotary"};
  settings->setProperty("modulationMode", pick(modulationModes, integer(p, "modulationMode", 1), 1));
  settings->setProperty("panIntensity", dbl(p, "modulationIntensity", 1) * 100);
  settings->setProperty("tremoloIntensity", dbl(p, "modulationIntensity", 1) * 100);
  const auto velocityPoints = listOr(p, "velocityCurve", gridArray());
  auto* velocity = new juce::DynamicObject();
  velocity->setProperty("points", velocityPoints);
  velocity->setProperty("mode", pick(curves, integer(p, "velocityMode", 4), 4));
  velocity->setProperty("userPoints", listOr(p, "velocityUserCurve", velocityPoints));
  velocity->setProperty("fixedValue", integer(p, "velocityFixedValue", 100));
  settings->setProperty("velocityCurve", juce::var(velocity));
  const auto ampPoints = listOr(p, "ampCurve", gridArray());
  auto* amp = new juce::DynamicObject();
  amp->setProperty("points", ampPoints);
  amp->setProperty("mode", pick(curves, integer(p, "ampMode", 1), 1));
  amp->setProperty("userPoints", listOr(p, "ampUserCurve", ampPoints));
  amp->setProperty("fixedValue", integer(p, "ampFixedValue", 100));
  settings->setProperty("ampVelocityCurve", juce::var(amp));
  if (has(env, "releaseBeforeDrumMs")) settings->setProperty("releaseBeforeDrumMs", dbl(env, "releaseBeforeDrumMs", 300));
  const auto tone = module.getProperty("tone", juce::var());
  if (tone.isObject()) {
    const auto values = tone.getProperty("values", juce::var());
    // BronzeToneParameter: Cutoff, Gain, Attack, Decay, Sustain, Release, Depth.
    settings->setProperty("gainDb", at(values, 1, 0));
    settings->setProperty("cutoffHz", at(values, 0, 20000));
    settings->setProperty("gainLimiterEnabled", flag(tone, "gainLimiterEnabled", false));
    static const char* const filterTypes[] = {"lowpass2", "lowpass4", "highpass2", "highpass4"};
    settings->setProperty("cutoffFilterType", pick(filterTypes, integer(tone, "type", 0)));
    if (tone.getProperty("velocityEnabled", juce::var()).isBool()) settings->setProperty("filterVelocityEnabled", flag(tone, "velocityEnabled", true));
    if (has(tone, "velocityCutoffHz")) settings->setProperty("filterVelocityCutoffHz", dbl(tone, "velocityCutoffHz", 100));
    const auto points = listOr(tone, "velocity", juce::var(juce::Array<juce::var>{127, 127, 127, 127, 127}));
    auto* filterCurve = new juce::DynamicObject();
    filterCurve->setProperty("mode", pick(curves, integer(tone, "velocityMode", 4), 4));
    filterCurve->setProperty("points", points);
    filterCurve->setProperty("userPoints", listOr(tone, "velocityUserCurve", points));
    filterCurve->setProperty("fixedValue", integer(tone, "velocityFixedValue", 100));
    settings->setProperty("filterVelocityCurve", juce::var(filterCurve));
    auto* envelope = new juce::DynamicObject();
    envelope->setProperty("enabled", flag(tone, "envelopeEnabled", false));
    envelope->setProperty("attackMs", at(values, 2, 5));
    envelope->setProperty("decayMs", at(values, 3, 200));
    envelope->setProperty("releaseMs", at(values, 5, 200));
    envelope->setProperty("sustain", at(values, 4, 1) * 100);
    envelope->setProperty("depthOctaves", at(values, 6, 4));
    settings->setProperty("cutoffEnvelope", juce::var(envelope));
  }
  static const char* const pulseDivisions[] = {"1/4", "1/8", "1/16", "1/32", "1/4 T", "1/8 T", "1/16 T", "1/32 T"};
  const auto pulse = module.getProperty("pulse", juce::var());
  if (pulse.isObject()) {
    auto* gate = new juce::DynamicObject();
    gate->setProperty("enabled", flag(pulse, "enabled", false));
    gate->setProperty("sync", flag(pulse, "sync", true));
    gate->setProperty("division", pick(pulseDivisions, integer(pulse, "division", 2), 2));
    gate->setProperty("rateMs", dbl(pulse, "rateMs", 125));
    const int steps = integer(pulse, "steps", 65535);
    juce::Array<juce::var> stepList;
    for (int i = 0; i < 16; ++i) stepList.add((steps & (1 << i)) != 0);
    gate->setProperty("steps", stepList);
    gate->setProperty("length", integer(pulse, "length", 16));
    gate->setProperty("gate", dbl(pulse, "gate", 0.5) * 100);
    gate->setProperty("depth", dbl(pulse, "depth", 1) * 100);
    gate->setProperty("attackMs", dbl(pulse, "attack", 3));
    gate->setProperty("releaseMs", dbl(pulse, "release", 3));
    gate->setProperty("swing", dbl(pulse, "swing", 0) * 100);
    settings->setProperty("tranceGate", juce::var(gate));
  }
  const auto arp = module.getProperty("arpeggiator", juce::var());
  if (arp.isObject()) {
    static const char* const arpModes[] = {"up", "down", "up-down", "played", "random"};
    auto* row = new juce::DynamicObject();
    row->setProperty("enabled", flag(arp, "enabled", false));
    row->setProperty("sync", flag(arp, "sync", true));
    row->setProperty("division", pick(pulseDivisions, integer(arp, "division", 2), 2));
    row->setProperty("mode", pick(arpModes, integer(arp, "mode", 0)));
    row->setProperty("rateMs", dbl(arp, "rateMs", 125));
    row->setProperty("octaves", integer(arp, "octaves", 1));
    row->setProperty("gate", dbl(arp, "gate", 0.72) * 100);
    row->setProperty("swing", dbl(arp, "swing", 0) * 100);
    row->setProperty("autoFaderEnabled", flag(arp, "autoFaderEnabled", false));
    row->setProperty("autoFaderDivision", flag(arp, "autoFaderHalf", false) ? "1/2" : "1/4");
    row->setProperty("autoFaderDepthDb", dbl(arp, "autoFaderDepthDb", 5));
    settings->setProperty("arpeggiator", juce::var(row));
  }
  const auto effects = module.getProperty("soundEffects", juce::var());
  if (effects.isObject()) {
    for (const auto& kind : processors()) {
      const auto stored = effects.getProperty(kind.key, juce::var());
      const auto processor = stored.isObject() ? stored : initialProcessor(kind);
      const auto values = processor.getProperty("values", juce::var());
      auto* row = new juce::DynamicObject();
      row->setProperty("enabled", flag(processor, "enabled", false));
      row->setProperty("vinylEnabled", flag(processor, "vinylEnabled", true));
      for (std::size_t i = 0; i < kind.parameters.size(); ++i)
        row->setProperty(kind.parameters[i], at(values, static_cast<int>(i), kind.initial[i]) * (kind.percent[i] ? 100 : 1));
      settings->setProperty(kind.webKey, juce::var(row));
    }
  }
  if (module.getProperty("vocoder", juce::var()).isObject()) settings->setProperty("vocoder", copy(module.getProperty("vocoder", juce::var())));
  if (index == 7) {
    const auto synth = module.getProperty("synth", juce::var());
    settings->setProperty("synthBankRevision", synthBankRevision);
    auto* row = new juce::DynamicObject();
    row->setProperty("catPatch", listOr(synth, "catPatch", juce::var(juce::Array<juce::var>())));
    row->setProperty("holdMs", dbl(synth, "holdMs", 0));
    row->setProperty("noVelocitySensitivity", noSensDepth == 0);
    if (synth.getProperty("oscillatorsOff", juce::var()).isArray()) row->setProperty("oscillatorsOff", copy(synth.getProperty("oscillatorsOff", juce::var())));
    if (flag(synth, "glideAuto", false)) row->setProperty("glideAuto", true);
    settings->setProperty("synth", juce::var(row));
  }
  auto* result = new juce::DynamicObject();
  result->setProperty("enabled", flag(module, "enabled", false));
  result->setProperty("volumeDb", gainDecibels(dbl(module, "fader", 1)));
  result->setProperty("lowNote", integer(p, "lowNote", 0));
  result->setProperty("highNote", integer(p, "highNote", 127));
  result->setProperty("octaveShift", integer(p, "octave", 0));
  result->setProperty("modulationInputEnabled", flag(p, "modulation", true));
  result->setProperty("sustainInputEnabled", flag(p, "sustain", true));
  result->setProperty("settings", juce::var(settings));
  auto exact = copy(module);
  if (auto* object = exact.getDynamicObject()) object->removeProperty("soundFontKey");
  result->setProperty("appleModule", exact);
  return juce::var(result);
}

}  // namespace bk::portable
