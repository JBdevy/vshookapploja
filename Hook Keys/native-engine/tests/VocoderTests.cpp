#include "hook_keys/NativeEngineRuntime.hpp"
#include "hook_keys/VoiceCaptureFeed.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace hook_keys;

namespace {
int failures = 0;
void expect(bool condition, const char* message) {
  if (!condition) { ++failures; std::printf("FAIL: %s\n", message); }
}
float dB(double value) { return float(20.0 * std::log10(std::max(value, 1e-9))); }

// Voz sintética: pulso glotal a 120 Hz por duas ressonâncias (vogal) ou só ruído agudo (S).
struct Speech {
  double rate, phase = 0;
  double y1[3]{}, y2[3]{};
  std::uint32_t seed = 1;
  explicit Speech(double r) : rate(r) {}
  float vowel(const double (&formants)[3]) {
    phase += 120.0 / rate;
    double x = 0;
    if (phase >= 1) { phase -= 1; x = 1; }
    double out = 0;
    for (int i = 0; i < 3; ++i) {
      const double radius = std::exp(-3.14159 * 90 / rate), w = 6.2831853 * formants[i] / rate;
      const double y = x + 2 * radius * std::cos(w) * y1[i] - radius * radius * y2[i];
      y2[i] = y1[i]; y1[i] = y;
      out += y * std::sin(w) / (i + 1);
    }
    return float(out * .16);
  }
  float hiss() {
    seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
    const float x = float(seed >> 8) / 8388608.f - 1.f;
    const float y = x - float(y1[0]); y1[0] = x;
    return y * .08f;
  }
};
double energyAt(const std::vector<float>& x, double low, double high, double rate) {
  double total = 0;
  for (double hz = low; hz <= high; hz += 2.5) {
    double re = 0, im = 0;
    const double w = 6.283185307 * hz / rate;
    for (std::size_t n = 0; n < x.size(); ++n) { re += x[n] * std::cos(w * n); im += x[n] * std::sin(w * n); }
    total += (re * re + im * im) / (double(x.size()) * x.size());
  }
  return std::sqrt(total);
}
double rms(const std::vector<float>& x) { double s = 0; for (float v : x) s += v * v; return std::sqrt(s / std::max<std::size_t>(1, x.size())); }

constexpr double kRate = 48000;
constexpr unsigned kBlock = 256;
template <class Voice>
std::vector<float> run(NativeEngineRuntime& runtime, double seconds, Voice&& voice) {
  std::vector<float> result, block(kBlock), stereo(kBlock * 2);
  auto input = runtime.voiceInput();
  for (unsigned n = 0; n < unsigned(seconds * kRate / kBlock); ++n) {
    for (auto& s : block) s = voice();
    input->push(block.data(), kBlock);
    runtime.renderInterleaved(stereo.data(), kBlock, 2);
    for (unsigned i = 0; i < kBlock; ++i) result.push_back(stereo[i * 2]);
  }
  return result;
}
std::vector<float> last(const std::vector<float>& x, double seconds) {
  const auto n = std::min(x.size(), std::size_t(seconds * kRate));
  return {x.end() - std::ptrdiff_t(n), x.end()};
}

void testVocoder() {
  NativeEngineRuntime runtime(kRate, 512);
  runtime.setMidiInputEnabled(true);
  ModuleConfig config;
  config.midiInputSlot = kAllMidiInputs;
  expect(runtime.setModuleConfig(0, config), "module config");
  VocoderSettings settings;
  expect(runtime.setVocoder(0, settings), "vocoder starts on a sample module");
  expect(!runtime.setVocoder(6, settings) && !runtime.setVocoder(7, settings), "Organ and Synth have no vocoder");
  expect(runtime.voiceInput()->open(kRate, kRate, kBlock, kBlock), "voice input opens");
  Speech speech(kRate);
  const double ah[3] = {730, 1090, 2440}, ee[3] = {270, 2290, 3010};
  const auto mute = run(runtime, .6, [&] { return speech.vowel(ah); });
  expect(rms(last(mute, .3)) < 1e-5, "voice alone is silent at 100% wet");
  float levels[32]{}, peak = 0; bool gate = false;
  expect(runtime.consumeVocoderLevels(0, levels, 32, peak, gate) == 32 && peak > .05f && gate, "voice meter and bands move without notes");

  for (std::uint8_t key : {48, 55, 60, 64}) expect(runtime.sendMidi(0, 0x90, key, 100), "note on");
  const auto open = last(run(runtime, .8, [&] { return speech.vowel(ah); }), .4);
  const auto closed = last(run(runtime, .8, [&] { return speech.vowel(ee); }), .4);
  Speech reference(kRate);
  std::vector<float> dry(std::size_t(kRate * .4)); for (auto& s : dry) s = reference.vowel(ah);
  std::printf("voz %.1f dB  aah %.1f dB  iih %.1f dB\n", dB(rms(dry)), dB(rms(open)), dB(rms(closed)));
  expect(rms(open) > .03 && rms(open) < .5, "a chord with voice has a usable level");
  const double openTilt = energyAt(open, 600, 1200, kRate) / energyAt(open, 1900, 2800, kRate);
  const double closedTilt = energyAt(closed, 600, 1200, kRate) / energyAt(closed, 1900, 2800, kRate);
  std::printf("grave/agudo: aah %.1f dB, iih %.1f dB\n", dB(openTilt), dB(closedTilt));
  std::vector<float> dryEe(dry.size()); { Speech other(kRate); for (auto& s : dryEe) s = other.vowel(ee); }
  std::printf("voz pura:    aah %.1f dB, iih %.1f dB\n", dB(energyAt(dry, 600, 1200, kRate) / energyAt(dry, 1900, 2800, kRate)),
              dB(energyAt(dryEe, 600, 1200, kRate) / energyAt(dryEe, 1900, 2800, kRate)));
  expect(openTilt > closedTilt * 4, "the vowel shapes the chord");

  settings.formant = 12;
  expect(runtime.setVocoder(0, settings), "formant");
  const auto shifted = last(run(runtime, .8, [&] { return speech.vowel(ah); }), .4);
  const double shiftedTilt = energyAt(shifted, 600, 1000, kRate) / energyAt(shifted, 1400, 2200, kRate);
  const double plainTilt = energyAt(open, 600, 1000, kRate) / energyAt(open, 1400, 2200, kRate);
  std::printf("formant +12: %.1f dB contra %.1f dB\n", dB(shiftedTilt), dB(plainTilt));
  expect(shiftedTilt < plainTilt * .5, "formant moves the vowel up");
  settings.formant = 0;

  settings.consonants = 0;
  (void)runtime.setVocoder(0, settings);
  const auto dullS = last(run(runtime, .6, [&] { return speech.hiss(); }), .3);
  settings.consonants = 1;
  (void)runtime.setVocoder(0, settings);
  const auto clearS = last(run(runtime, .6, [&] { return speech.hiss(); }), .3);
  std::printf("S: sem consoantes %.1f dB, com %.1f dB\n", dB(energyAt(dullS, 4000, 9000, kRate)), dB(energyAt(clearS, 4000, 9000, kRate)));
  expect(energyAt(clearS, 4000, 9000, kRate) > energyAt(dullS, 4000, 9000, kRate) * 1.4, "consonants add breath to S");

  settings.gateDb = -30;
  (void)runtime.setVocoder(0, settings);
  const auto gated = last(run(runtime, .8, [&] { return speech.hiss() * .03f; }), .3);
  expect(rms(gated) < 1e-4, "gate removes the microphone noise");
  settings.gateDb = -52;

  for (int carrier = 0; carrier < VocoderSettings::carrierCount; ++carrier) for (int bands : {16, 32}) {
    if (carrier == VocoderSettings::library) continue;
    settings.carrier = std::uint8_t(carrier); settings.bands = std::uint8_t(bands);
    settings.synthPatch.patch = CatSynth::factory(3);
    (void)runtime.setVocoder(0, settings);
    // Um timbre mono (Talk Box) solta as notas presas ao entrar e ao sair: toca de novo.
    (void)run(runtime, .05, [&] { return speech.vowel(ah); });
    for (std::uint8_t key : {48, 55, 60, 64}) { (void)runtime.sendMidi(0, 0x80, key, 0); (void)runtime.sendMidi(0, 0x90, key, 100); }
    const auto tone = last(run(runtime, .8, [&] { return speech.vowel(ah); }), .3);
    std::printf("onda %d, %d bandas: %.1f dB\n", carrier, bands, dB(rms(tone)));
    expect(rms(tone) > .015 && rms(tone) < .5, "every carrier and band count has a usable level");
  }
  settings = {};
  (void)runtime.setVocoder(0, settings);
  (void)run(runtime, .3, [&] { return speech.vowel(ah); });
  // OFF no módulo corta o som, com tecla presa e com a voz direta no Mix; ON traz de volta.
  for (const float mix : {1.0f, .3f}) {
    settings.mix = mix;
    (void)runtime.setVocoder(0, settings);
    (void)runtime.sendMidi(0, 0x90, 62, 100);
    expect(rms(last(run(runtime, .3, [&] { return speech.vowel(ah); }), .1)) > .01, "the vocoder sounds with the module on");
    config.enabled = false;
    expect(runtime.setModuleConfig(0, config), "module off");
    expect(rms(last(run(runtime, .3, [&] { return speech.vowel(ah); }), .1)) < 1e-6, "module off cuts the vocoder sound");
    (void)runtime.sendMidi(0, 0x80, 62, 0);
    config.enabled = true;
    expect(runtime.setModuleConfig(0, config), "module on");
    (void)runtime.sendMidi(0, 0x90, 62, 100);
    expect(rms(last(run(runtime, .3, [&] { return speech.vowel(ah); }), .1)) > .01, "module on brings the sound back");
    (void)runtime.sendMidi(0, 0x80, 62, 0);
  }
  settings.mix = 1;
  (void)runtime.setVocoder(0, settings);
  // Módulo desligado do Vocoder: desce sem estalo e para.
  runtime.removeVocoder(0);
  const auto removed = run(runtime, .2, [&] { return speech.vowel(ah); });
  expect(rms(last(removed, .1)) < 1e-6, "removing the vocoder silences the module");
  (void)runtime.setVocoder(0, settings);
  const auto back = run(runtime, .4, [&] { return speech.vowel(ah); });
  std::printf("de volta: inicio %.1f dB, fim %.1f dB\n", dB(rms({back.begin(), back.begin() + 4800})), dB(rms(last(back, .2))));
  expect(rms(last(back, .2)) < 1e-5, "no stuck note when it comes back");
  expect(runtime.sendMidi(0, 0x90, 60, 100), "note on");
  expect(rms(last(run(runtime, .4, [&] { return speech.vowel(ah); }), .2)) > .01, "plays again");
  expect(runtime.sendMidi(0, 0x80, 60, 0), "note off");
  expect(rms(last(run(runtime, 2, [&] { return speech.vowel(ah); }), .2)) < 1e-4, "note off releases the vocoder");

  // Custo de um bloco com acorde de 8 notas.
  for (std::uint8_t key = 48; key < 64; key += 2) (void)runtime.sendMidi(0, 0x90, key, 100);
  const auto started = std::chrono::steady_clock::now();
  (void)run(runtime, 4, [&] { return .1f; });
  const double spent = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
  std::printf("custo: %.2f%% de um nucleo\n", spent / 4 * 100);
}

// Timbre da biblioteca: o SF2 do módulo toca as notas e a voz molda o som dele.
void testLibraryTimbre() {
  NativeEngineRuntime runtime(kRate, 512);
  runtime.setMidiInputEnabled(true);
  ModuleConfig config;
  config.midiInputSlot = kAllMidiInputs;
  expect(runtime.setModuleConfig(0, config), "module config");
  expect(runtime.loadSoundFont(0, "third_party/TinySoundFont/examples/florestan-subset.sf2"), "load SF2");
  expect(runtime.voiceInput()->open(kRate, kRate, kBlock, kBlock), "voice input opens");
  Speech speech(kRate);
  const double ah[3] = {730, 1090, 2440};
  const auto voice = [&] { return speech.vowel(ah); };
  const auto silence = [] { return 0.0f; };
  VocoderSettings settings;
  settings.carrier = VocoderSettings::library;
  expect(runtime.setVocoder(0, settings), "vocoder over the library timbre");
  (void)run(runtime, .1, silence);
  expect(runtime.sendMidi(0, 0x90, 60, 100), "note on");
  expect(rms(last(run(runtime, .5, silence), .3)) < 1e-4, "the dry SF2 does not leak without voice");
  const auto spoken = last(run(runtime, .5, voice), .3);
  std::printf("timbre da biblioteca: %.1f dB\n", dB(rms(spoken)));
  expect(rms(spoken) > .015 && rms(spoken) < .5, "the voice shapes the SF2");
  // Troca para uma onda própria com a tecla presa: nada fica soando depois de soltar.
  settings.carrier = VocoderSettings::choir;
  (void)runtime.setVocoder(0, settings);
  (void)run(runtime, .1, voice);
  expect(runtime.sendMidi(0, 0x80, 60, 0), "note off");
  expect(rms(last(run(runtime, 1.5, voice), .2)) < 1e-4, "no stuck note between carriers");
  settings.carrier = VocoderSettings::library;
  (void)runtime.setVocoder(0, settings);
  expect(runtime.sendMidi(0, 0x90, 64, 100), "note on");
  expect(rms(last(run(runtime, .4, voice), .2)) > .01, "the SF2 plays again");
  config.enabled = false;
  expect(runtime.setModuleConfig(0, config), "module off");
  const auto off = run(runtime, .6, voice);
  std::printf("timbre com o modulo OFF: %.1f dB em 0,2 s, %.1f dB em 0,5 s\n",
              dB(rms({off.begin() + 8640, off.begin() + 9600})), dB(rms(last(off, .1))));
  expect(rms(last(off, .1)) < 1e-6, "module off also cuts a library timbre in the vocoder");
  config.enabled = true;
  expect(runtime.setModuleConfig(0, config), "module on");
  (void)run(runtime, .1, voice);
  // Sem o Vocoder, o SF2 volta puro.
  runtime.removeVocoder(0);
  expect(rms(last(run(runtime, .3, silence), .1)) > 1e-4, "the SF2 comes back without the vocoder");
  expect(runtime.sendMidi(0, 0x80, 64, 0), "note off");
  expect(rms(last(run(runtime, 4, silence), .2)) < 1e-4, "the SF2 releases its note");
}

void testClockDrift() {
  // Placa de entrada a 44,1 kHz e 300 ppm rápida contra saída de 48 kHz.
  for (const double capture : {44100.0, 48000.0, 16000.0}) {
    LiveVoiceInput input;
    expect(input.open(capture, 48000, 256, 128), "open");
    const double real = capture * 1.0003;
    double produced = 0, phase = 0;
    std::vector<float> in, out(128), tail;
    unsigned dropped = 0, blocks = unsigned(30 * 48000 / 128);
    for (unsigned n = 0; n < blocks; ++n) {
      produced += real * 128 / 48000;
      while (produced >= 256) {
        in.resize(256);
        for (auto& s : in) { s = float(.5 * std::sin(phase)); phase += 6.283185307 * 440 / capture; }
        input.push(in.data(), 256); produced -= 256;
      }
      if (!input.pull(out.data(), 128) && n > 100) ++dropped;
      if (n > blocks - 750) tail.insert(tail.end(), out.begin(), out.end());
    }
    double worst = 0;
    for (std::size_t n = 2; n < tail.size(); ++n) worst = std::max(worst, double(std::abs(tail[n] - 2 * tail[n - 1] + tail[n - 2])));
    std::printf("entrada %.0f: falhas %u, maior quebra %.5f\n", capture, dropped, worst);
    expect(dropped == 0, "clocks stay together");
    expect(worst < .0035, "no click between clocks");
  }
}
} // namespace

// Captura de Android/Windows: canal, taxa diferente de 48 kHz e isolador, com blocos quebrados.
void testCaptureFeed() {
  for (const double rate : {48000.0, 44100.0, 96000.0}) {
    const auto play = [&](int channel, bool isolate, bool noise) {
      auto input = std::make_shared<LiveVoiceInput>();
      VoiceCaptureFeed feed;
      expect(feed.open(input, rate, 192, 48000, 256), "feed opens");
      feed.setChannel(channel);
      feed.setIsolation(isolate);
      std::vector<float> stereo(2 * 512), block(256), result;
      std::uint32_t seed = 7;
      double phase = 0, captured = 0, rendered = 0;
      for (int turn = 0; turn < 900; ++turn) {
        const std::size_t frames = 100 + std::size_t(turn * 37 % 300);
        for (std::size_t n = 0; n < frames; ++n) {
          seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
          const float value = noise ? (float(seed >> 8) / 8388608.f - 1.f) * .1f : float(std::sin(phase) * .2);
          phase += 6.283185307 * 440 / rate;
          stereo[2 * n] = value;       // canal 1: sinal
          stereo[2 * n + 1] = 0.0f;    // canal 2: vazio
        }
        feed.deliver(stereo.data(), frames, 2);
        captured += double(frames) / rate;
        while (rendered + 256 / 48000.0 <= captured) {
          input->pull(block.data(), 256);
          result.insert(result.end(), block.begin(), block.end());
          rendered += 256 / 48000.0;
        }
      }
      result.erase(result.begin(), result.begin() + std::ptrdiff_t(result.size() / 2));
      return dB(rms(result));
    };
    const float tone = play(0, false, false), summed = play(-1, false, false), empty = play(1, false, false);
    const float raw = play(0, false, true), isolated = play(0, true, true);
    std::printf("captura %.0f Hz: canal 1 %.1f dB, soma %.1f, canal 2 %.1f; ruido %.1f -> isolado %.1f dB\n",
                rate, tone, summed, empty, raw, isolated);
    expect(std::abs(tone - dB(.2 / std::sqrt(2.0))) < .3f, "capture keeps the level");
    expect(std::abs(tone - summed) < .1f, "sum with an empty input keeps the level");
    expect(empty < -100, "the other input is not heard");
    expect(isolated < raw - 25, "isolator removes noise");
  }
}

int main() {
  testCaptureFeed();
  testVocoder();
  testLibraryTimbre();
  testClockDrift();
  if (failures == 0) std::printf("ok\n");
  return failures == 0 ? 0 : 1;
}
