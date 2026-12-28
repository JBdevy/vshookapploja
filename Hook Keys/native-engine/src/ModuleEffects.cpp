#include "hook_keys/ModuleEffects.hpp"
#include "hook_keys/EqSpectrum.hpp"
#include "hook_keys/ConvolutionIrData.hpp"
#include "hook_keys/VinylNoiseData.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace hook_keys {

namespace {
constexpr double kPi = 3.14159265358979323846;
// Teto do Limiter/Clipper do Gain: -0.1 dBFS.
constexpr float kGainLimiterCeiling = 0.98855309465f;
constexpr float kGainLimiterReleaseSeconds = 0.05f;

struct StereoImpulse final {
  std::vector<float> left;
  std::vector<float> right;
};

// Ambientes do Reverb e, no fim, os dois gabinetes do Rotary.
constexpr std::size_t kReverbImpulses = ReverbConfig::kImpulseCount;
// Mod do Shimmer: até 3 ms para cada lado do centro, em duas ondas lentas que
// não se repetem juntas. No máximo dá uns 20 cents de ondulação.
constexpr double kShimmerModSeconds = 0.003;
constexpr double kShimmerModSlowHz = 0.53;
constexpr double kShimmerModFastHz = 1.27;
using ImpulseBank = std::array<StereoImpulse, kReverbImpulses + 2>;
static_assert(embedded_ir::kImpulses.size() == std::tuple_size_v<ImpulseBank>);

std::uint16_t readU16(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
  return static_cast<std::uint16_t>(bytes[offset]) |
      (static_cast<std::uint16_t>(bytes[offset + 1]) << 8u);
}

std::uint32_t readU32(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
  return static_cast<std::uint32_t>(bytes[offset]) |
      (static_cast<std::uint32_t>(bytes[offset + 1]) << 8u) |
      (static_cast<std::uint32_t>(bytes[offset + 2]) << 16u) |
      (static_cast<std::uint32_t>(bytes[offset + 3]) << 24u);
}

std::vector<std::uint8_t> decodeBase64(const char* encoded) {
  static constexpr char alphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::array<std::int16_t, 256> lookup{};
  lookup.fill(-1);
  for (std::int16_t index = 0; index < 64; ++index) {
    lookup[static_cast<std::uint8_t>(alphabet[index])] = index;
  }
  std::vector<std::uint8_t> result;
  std::uint32_t value = 0;
  int bits = -8;
  for (const auto* cursor = encoded; *cursor != '\0'; ++cursor) {
    const auto byte = static_cast<std::uint8_t>(*cursor);
    if (*cursor == '=') break;
    const auto decoded = lookup[byte];
    if (decoded < 0) continue;
    value = (value << 6u) | static_cast<std::uint32_t>(decoded);
    bits += 6;
    if (bits >= 0) {
      result.push_back(static_cast<std::uint8_t>((value >> bits) & 0xffu));
      bits -= 8;
    }
  }
  return result;
}

float pcmSample(const std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint16_t bits) {
  if (bits == 16) {
    const auto raw = static_cast<std::int16_t>(readU16(bytes, offset));
    return static_cast<float>(raw) / 32768.0f;
  }
  if (bits == 24) {
    auto raw = static_cast<std::int32_t>(bytes[offset]) |
        (static_cast<std::int32_t>(bytes[offset + 1]) << 8) |
        (static_cast<std::int32_t>(bytes[offset + 2]) << 16);
    if ((raw & 0x00800000) != 0) raw |= static_cast<std::int32_t>(0xff000000);
    return static_cast<float>(raw) / 8388608.0f;
  }
  if (bits == 32) {
    return static_cast<float>(static_cast<std::int32_t>(readU32(bytes, offset))) / 2147483648.0f;
  }
  return 0.0f;
}

double peakFrequencyGain(const std::vector<float>& impulse) {
  if (impulse.empty()) return 0.0;
  // O pico de uma amostra do IR nao limita o ganho da convolucao: varias
  // amostras podem se somar na mesma frequencia. Medimos a resposta inteira
  // com resolucao dobrada para nao deixar uma ressonancia entre bins escapar.
  std::size_t size = 1;
  while (size < impulse.size() * 2) size <<= 1;
  std::vector<std::complex<double>> spectrum(size);
  for (std::size_t index = 0; index < impulse.size(); ++index) spectrum[index] = impulse[index];
  for (std::size_t index = 1, reversed = 0; index < size; ++index) {
    auto bit = size >> 1;
    while (reversed & bit) { reversed ^= bit; bit >>= 1; }
    reversed ^= bit;
    if (index < reversed) std::swap(spectrum[index], spectrum[reversed]);
  }
  for (std::size_t length = 2; length <= size; length <<= 1) {
    const auto angle = -2.0 * kPi / static_cast<double>(length);
    const std::complex<double> step(std::cos(angle), std::sin(angle));
    for (std::size_t base = 0; base < size; base += length) {
      std::complex<double> rotation(1.0, 0.0);
      for (std::size_t index = 0; index < length / 2; ++index) {
        const auto even = spectrum[base + index];
        const auto odd = spectrum[base + index + length / 2] * rotation;
        spectrum[base + index] = even + odd;
        spectrum[base + index + length / 2] = even - odd;
        rotation *= step;
      }
    }
  }
  double peak = 0.0;
  for (std::size_t index = 0; index <= size / 2; ++index) {
    peak = std::max(peak, std::abs(spectrum[index]));
  }
  return peak;
}

StereoImpulse decodeWav(const char* encoded, double targetSampleRate, bool reverb) {
  const auto bytes = decodeBase64(encoded);
  if (bytes.size() < 44 || readU32(bytes, 0) != 0x46464952u || readU32(bytes, 8) != 0x45564157u) return {};

  std::uint16_t format = 0;
  std::uint16_t channels = 0;
  std::uint16_t bits = 0;
  std::uint32_t sampleRate = 0;
  std::size_t dataOffset = 0;
  std::size_t dataSize = 0;
  for (std::size_t offset = 12; offset + 8 <= bytes.size();) {
    const auto id = readU32(bytes, offset);
    const auto size = static_cast<std::size_t>(readU32(bytes, offset + 4));
    const auto payload = offset + 8;
    if (payload + size > bytes.size()) break;
    if (id == 0x20746d66u && size >= 16) {
      format = readU16(bytes, payload);
      channels = readU16(bytes, payload + 2);
      sampleRate = readU32(bytes, payload + 4);
      bits = readU16(bytes, payload + 14);
    } else if (id == 0x61746164u) {
      dataOffset = payload;
      dataSize = size;
    }
    offset = payload + size + (size & 1u);
  }
  if (format != 1 || channels < 1 || channels > 2 || sampleRate == 0 ||
      (bits != 16 && bits != 24 && bits != 32) || dataSize == 0) return {};

  const auto bytesPerSample = static_cast<std::size_t>(bits / 8);
  const auto sourceFrames = dataSize / (bytesPerSample * channels);
  StereoImpulse source;
  source.left.resize(sourceFrames);
  source.right.resize(sourceFrames);
  for (std::size_t frame = 0; frame < sourceFrames; ++frame) {
    const auto offset = dataOffset + frame * bytesPerSample * channels;
    source.left[frame] = pcmSample(bytes, offset, bits);
    source.right[frame] = channels == 2 ? pcmSample(bytes, offset + bytesPerSample, bits) : source.left[frame];
  }

  StereoImpulse output;
  if (std::abs(targetSampleRate - static_cast<double>(sampleRate)) < 0.5) {
    output = std::move(source);
  } else {
    const auto outputFrames = static_cast<std::size_t>(std::ceil(
        static_cast<double>(sourceFrames) * targetSampleRate / static_cast<double>(sampleRate)));
    output.left.resize(outputFrames);
    output.right.resize(outputFrames);
    const auto step = static_cast<double>(sampleRate) / targetSampleRate;
    for (std::size_t frame = 0; frame < outputFrames; ++frame) {
      const auto position = std::min(static_cast<double>(sourceFrames - 1), frame * step);
      const auto first = static_cast<std::size_t>(position);
      const auto second = std::min(first + 1, sourceFrames - 1);
      const auto fraction = static_cast<float>(position - static_cast<double>(first));
      output.left[frame] = source.left[first] + (source.left[second] - source.left[first]) * fraction;
      output.right[frame] = source.right[first] + (source.right[second] - source.right[first]) * fraction;
    }
  }

  // Os IRs de fontes diferentes vieram com niveis muito distintos. No
  // gabinete, normalizar pelo pico da amostra causava ate +20 dB de ganho
  // numa faixa do Organ, antes do fader. O ganho maximo da resposta em
  // frequencia e o limite correto para a convolucao do Rotary.
  double leftEnergy = 0.0;
  double rightEnergy = 0.0;
  for (std::size_t frame = 0; frame < output.left.size(); ++frame) {
    leftEnergy += static_cast<double>(output.left[frame]) * output.left[frame];
    rightEnergy += static_cast<double>(output.right[frame]) * output.right[frame];
  }
  const auto denominator = reverb
      ? static_cast<float>(std::sqrt(std::max(leftEnergy, rightEnergy)))
      : static_cast<float>(std::max(peakFrequencyGain(output.left), peakFrequencyGain(output.right)));
  const auto target = reverb ? 0.70f : 0.85f;
  const auto gain = denominator > 0.000001f ? target / denominator : 1.0f;
  for (auto& sample : output.left) sample *= gain;
  for (auto& sample : output.right) sample *= gain;
  return output;
}

// O som da caixa de madeira, que os IRs gravados não têm (99% da energia deles acaba em 5 ms): um
// corpo grave perto de 130 Hz e reflexões curtas e densas, diferentes em cada lado. Pedido do
// usuário: "mais som do gabinete".
constexpr double kCabinetBodyHz = 130.0;
constexpr double kCabinetBodyDb = 3.0;
struct CabinetBox final { double lowHz, highHz, decaySeconds, levelDb; };
constexpr std::array<CabinetBox, 2> kCabinetBox{{
    {90.0, 350.0, 0.022, -8.0},   // tampos e fundo: ressoam mais tempo
    {350.0, 1800.0, 0.010, -6.5}, // paredes e venezianas
}};

// Passa-baixa ou passa-alta de 2ª ordem (Q 0,707), só para moldar o IR na preparação.
void filterImpulse(std::vector<float>& samples, double hz, bool highPass, double sampleRate) {
  const auto omega = 2.0 * kPi * std::min(hz, sampleRate * 0.45) / sampleRate;
  const auto cosine = std::cos(omega), alpha = std::sin(omega) * 0.70710678, a0 = 1.0 + alpha;
  const auto side = (highPass ? 1.0 + cosine : 1.0 - cosine) * 0.5 / a0;
  const auto middle = highPass ? -2.0 * side : 2.0 * side;
  const auto a1 = -2.0 * cosine / a0, a2 = (1.0 - alpha) / a0;
  double s1 = 0.0, s2 = 0.0;
  for (auto& sample : samples) {
    const auto input = static_cast<double>(sample), output = side * input + s1;
    s1 = middle * input - a1 * output + s2;
    s2 = side * input - a2 * output;
    sample = static_cast<float>(output);
  }
}

// Sorteios escolhidos entre 21 mil: os que menos desigualam as notas e
// não tiram volume das agudas.
constexpr std::array<std::uint32_t, 2> kCabinetSeeds{0x2CCA1791u, 0x80085AF8u};

void addCabinetBox(std::vector<float>& impulse, double sampleRate, std::uint32_t seed) {
  for (const auto& box : kCabinetBox) {
    std::vector<float> tail(impulse.size(), 0.0f);
    // Sorteio numa grade fixa de 16 kHz: a caixa é a mesma em qualquer taxa de áudio.
    constexpr double gridHz = 16000.0;
    for (std::size_t step = 0;; ++step) {
      const auto seconds = static_cast<double>(step) / gridHz;
      const auto position = seconds * sampleRate;
      const auto index = static_cast<std::size_t>(position);
      if (index + 1 >= tail.size()) break;
      seed ^= seed << 13;
      seed ^= seed >> 17;
      seed ^= seed << 5;
      // A primeira parede fica a uns 25 cm: nada chega antes de 1,5 ms.
      const auto rise = std::clamp((seconds - 0.0015) / 0.002, 0.0, 1.0);
      const auto value = (static_cast<double>(seed) / 2147483648.0 - 1.0) * rise * std::exp(-seconds / box.decaySeconds);
      const auto fraction = position - static_cast<double>(index);
      tail[index] += static_cast<float>(value * (1.0 - fraction));
      tail[index + 1] += static_cast<float>(value * fraction);
    }
    filterImpulse(tail, box.lowHz, true, sampleRate);
    filterImpulse(tail, box.highHz, false, sampleRate);
    // Volume medido dentro da faixa, em relação ao som direto (0 dB).
    constexpr int points = 48;
    double power = 0.0;
    for (int point = 0; point < points; ++point) {
      const auto hz = box.lowHz * std::pow(box.highHz / box.lowHz, (point + 0.5) / points);
      const auto step = 2.0 * kPi * hz / sampleRate;
      double real = 0.0, imaginary = 0.0;
      for (std::size_t index = 0; index < tail.size(); ++index) {
        real += tail[index] * std::cos(step * static_cast<double>(index));
        imaginary += tail[index] * std::sin(step * static_cast<double>(index));
      }
      power += (real * real + imaginary * imaginary) / points;
    }
    if (power <= 1.0e-20) continue;
    const auto gain = static_cast<float>(std::pow(10.0, box.levelDb / 20.0) / std::sqrt(power));
    for (std::size_t index = 0; index < impulse.size(); ++index) impulse[index] += tail[index] * gain;
  }
}

// Os IRs da Leslie gravada têm ressonâncias estreitas (+12 dB perto de
// 1 kHz no "Rotary On") e graves até -10 dB: soavam anasalados, como um efeito
// a mais por cima do órgão. Aqui a curva é suavizada em 1/3 de oitava, picos e
// vales abaixo de 4 kHz ficam com 35% (em dB) e acima disso só o abafamento
// natural continua, sem reforço. O IR volta em fase mínima, e a caixa entra por cima (addCabinetBox).
std::vector<float> smoothCabinetImpulse(const std::vector<float>& impulse, double sampleRate, std::uint32_t seed) {
  if (impulse.size() < 64) return impulse;
  std::size_t size = 1;
  while (size < impulse.size() * 2) size <<= 1;
  audiofft::AudioFFT fft;
  fft.init(size);
  const auto bins = audiofft::AudioFFT::ComplexSize(size);
  std::vector<float> buffer(size, 0.0f), re(bins), im(bins);
  std::copy(impulse.begin(), impulse.end(), buffer.begin());
  fft.fft(buffer.data(), re.data(), im.data());
  std::vector<double> prefix(bins + 1, 0.0);
  for (std::size_t bin = 0; bin < bins; ++bin) {
    prefix[bin + 1] = prefix[bin] + static_cast<double>(re[bin]) * re[bin] + static_cast<double>(im[bin]) * im[bin];
  }
  const auto binHz = sampleRate / static_cast<double>(size);
  const auto sixthOctave = std::pow(2.0, 1.0 / 6.0);
  std::vector<double> levelDb(bins);
  for (std::size_t bin = 0; bin < bins; ++bin) {
    const auto center = static_cast<double>(std::max<std::size_t>(bin, 1));
    const auto low = std::max<std::size_t>(1, static_cast<std::size_t>(std::floor(center / sixthOctave)));
    const auto high = std::min(bins - 1, std::max(low, static_cast<std::size_t>(std::ceil(center * sixthOctave))));
    const auto power = (prefix[high + 1] - prefix[low]) / static_cast<double>(high - low + 1);
    levelDb[bin] = 10.0 * std::log10(power + 1.0e-20);
  }
  double reference = 0.0;
  std::size_t counted = 0;
  for (std::size_t bin = 0; bin < bins; ++bin) {
    const auto hz = static_cast<double>(bin) * binHz;
    if (hz < 150.0 || hz > 3000.0) continue;
    reference += levelDb[bin];
    ++counted;
  }
  if (counted == 0) return impulse;
  reference /= static_cast<double>(counted);
  const auto kneeBin = std::min(bins - 1, static_cast<std::size_t>(std::lround(4000.0 / binHz)));
  constexpr double keep = 0.35;
  const auto kneeDeviation = keep * (levelDb[kneeBin] - reference);
  for (std::size_t bin = 0; bin < bins; ++bin) {
    auto deviation = bin <= kneeBin ? keep * (levelDb[bin] - reference)
                                    : kneeDeviation + std::min(0.0, levelDb[bin] - levelDb[kneeBin]);
    deviation = std::clamp(deviation, -60.0, 4.0);
    const auto octaves = std::log2(std::max(1.0, static_cast<double>(bin) * binHz) / kCabinetBodyHz);
    deviation += kCabinetBodyDb * std::exp(-octaves * octaves / 0.72);
    re[bin] = static_cast<float>(deviation * std::log(10.0) / 20.0);
    im[bin] = 0.0f;
  }
  // Fase mínima pelo cepstro real.
  fft.ifft(buffer.data(), re.data(), im.data());
  for (std::size_t index = 1; index < size / 2; ++index) buffer[index] *= 2.0f;
  std::fill(buffer.begin() + static_cast<std::ptrdiff_t>(size / 2 + 1), buffer.end(), 0.0f);
  fft.fft(buffer.data(), re.data(), im.data());
  for (std::size_t bin = 0; bin < bins; ++bin) {
    const auto magnitude = std::exp(re[bin]);
    const auto phase = im[bin];
    re[bin] = magnitude * std::cos(phase);
    im[bin] = magnitude * std::sin(phase);
  }
  fft.ifft(buffer.data(), re.data(), im.data());
  const auto length = std::min<std::size_t>(impulse.size(), 8192);
  std::vector<float> result(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(length));
  addCabinetBox(result, sampleRate, seed);
  const auto fade = length / 8;
  for (std::size_t index = 0; index < fade; ++index) {
    result[length - 1 - index] *= static_cast<float>(index) / static_cast<float>(fade);
  }
  return result;
}

std::shared_ptr<const ImpulseBank> impulseBank(double sampleRate) {
  static std::mutex mutex;
  static std::unordered_map<int, std::shared_ptr<const ImpulseBank>> cache;
  const auto key = static_cast<int>(std::lround(sampleRate));
  std::lock_guard<std::mutex> lock(mutex);
  const auto existing = cache.find(key);
  if (existing != cache.end()) return existing->second;
  auto bank = std::make_shared<ImpulseBank>();
  for (std::size_t index = 0; index < bank->size(); ++index) {
    (*bank)[index] = decodeWav(embedded_ir::kImpulses[index].base64Wav, sampleRate, index < kReverbImpulses);
    if (index >= kReverbImpulses) {
      auto& cabinet = (*bank)[index];
      cabinet.left = smoothCabinetImpulse(cabinet.left, sampleRate, kCabinetSeeds[0]);
      cabinet.right = smoothCabinetImpulse(cabinet.right, sampleRate, kCabinetSeeds[1]);
    }
  }
  cache.emplace(key, bank);
  return bank;
}

float decibelsToLinear(float decibels) noexcept {
  return std::pow(10.0f, decibels / 20.0f);
}

bool sameBand(const EqBandConfig& left, const EqBandConfig& right) noexcept {
  return left.enabled == right.enabled && left.type == right.type && left.frequencyHz == right.frequencyHz &&
         left.gainDb == right.gainDb && left.quality == right.quality && left.cutStages == right.cutStages;
}

bool sameEq(const EqConfig& left, const EqConfig& right) noexcept {
  if (left.enabled != right.enabled) return false;
  for (std::size_t index = 0; index < left.bands.size(); ++index) {
    if (!sameBand(left.bands[index], right.bands[index])) return false;
  }
  return true;
}

bool sameCutoff(const CutoffConfig& left, const CutoffConfig& right) noexcept {
  return left == right;
}

bool sameCompressor(const CompressorConfig& left, const CompressorConfig& right) noexcept {
  return left.enabled == right.enabled && left.thresholdDb == right.thresholdDb && left.ratio == right.ratio &&
         left.attackMs == right.attackMs && left.releaseMs == right.releaseMs &&
         left.outputGainDb == right.outputGainDb && left.mix == right.mix;
}

bool sameDelay(const DelayConfig& left, const DelayConfig& right) noexcept {
  return left.enabled == right.enabled && left.sync == right.sync && left.delayMs == right.delayMs &&
         left.beatMultiplier == right.beatMultiplier && left.feedback == right.feedback && left.mix == right.mix;
}

bool sameReverb(const ReverbConfig& left, const ReverbConfig& right) noexcept {
  return left.enabled == right.enabled && left.impulse == right.impulse &&
         left.mix == right.mix && left.tail == right.tail && left.lowCutHz == right.lowCutHz &&
         left.mod == right.mod;
}

bool sameRotary(const RotaryConfig& left, const RotaryConfig& right) noexcept {
  return left.enabled == right.enabled && left.speed == right.speed && left.slowHz == right.slowHz &&
         left.fastHz == right.fastHz && left.rampSeconds == right.rampSeconds &&
         left.depth == right.depth && left.mix == right.mix &&
         left.modulationEnabled == right.modulationEnabled && left.cabinetEnabled == right.cabinetEnabled &&
         left.organRotor == right.organRotor;
}
} // namespace

void ModuleEffects::prepare(double sampleRate, bool organModule) {
  sampleRate_ = std::clamp(sampleRate, 8000.0, 384000.0);
  currentInputGain_ = decibelsToLinear(config_.inputGainDb);
  delay_.prepare(sampleRate_);
  reverb_.prepare(sampleRate_);
  if (organModule) cabinet_.prepare(sampleRate_);
  rotary_.prepare(sampleRate_);
  chorus_.prepare(sampleRate_);
  wah_.prepare(sampleRate_);
  phaser_.prepare(sampleRate_);
  amp_.prepare(sampleRate_);
  loFi_.prepare(sampleRate_);
  configureCutoff();
  equalizer_.configure(config_.equalizer, sampleRate_);
  compressor_.configure(config_.compressor, sampleRate_);
  delay_.configure(config_.delay, tempoBpm_);
  reverb_.configure(config_.reverb);
  rotary_.configure(config_.rotary);
}

void ModuleEffects::prepareFor(const ModuleEffectsConfig& config) noexcept {
  if (config.delay.enabled) (void)delay_.prepareLines();
  if (config.reverb.enabled) (void)reverb_.prepareImpulse(config.reverb.impulse, config.reverb.tail);
}

double ModuleEffects::reverbImpulseSeconds(std::uint8_t impulse) noexcept {
  constexpr double rate = 48000.0;
  try {
    impulse = std::min<std::uint8_t>(impulse, ReverbConfig::kImpulseCount - 1);
    const auto bank = impulseBank(rate);
    return static_cast<double>((*bank)[impulse].left.size()) / rate;
  } catch (...) {
    return 0.0;
  }
}

bool ModuleEffects::prepareReverbImpulse(std::uint8_t impulse, float tail) noexcept {
  return impulse < kReverbImpulses && reverb_.prepareImpulse(impulse, tail);
}

bool ModuleEffects::prepareDelayLines() noexcept {
  return delay_.prepareLines();
}

// Panic: tudo aqui é limitado. Delay, Vibes e Reverb marcam o que é antigo
// em vez de zerar megabytes de linha e de espectros dentro do callback.
void ModuleEffects::reset() noexcept {
  cutoff_.reset();
  equalizer_.reset();
  compressor_.reset();
  delay_.reset();
  reverb_.reset();
  cabinet_.reset();
  rotary_.reset();
  chorus_.reset();
  wah_.reset();
  phaser_.reset();
  amp_.reset();
  loFi_.reset();
  configureCutoff();
  gatePhaseSamples_ = 0.0;
  gateMeasurePhaseSamples_ = 0.0;
  gateStep_ = 0;
  gateGain_ = 1.0f;
  currentInputGain_ = decibelsToLinear(config_.inputGainDb);
  gainLimiterGain_ = 1.0f;
  currentLowCutHz_ = config_.lowCutHz;
  lowCutState_ = {};
  lastOutputLeft_ = lastOutputRight_ = 0.0f;
  previousOutputLeft_ = previousOutputRight_ = 0.0f;
  recentStepLeft_ = recentStepRight_ = 0.0f;
  transitionOffsetLeft_ = transitionOffsetRight_ = 0.0f;
  hasProcessedOutput_ = false;
  effectTransitionPending_ = false;
  effectTailActive_ = false;
  effectTailSilentFrames_ = 0;
}

void ModuleEffects::setConfig(ModuleEffectsConfig config, float tempoBpm) noexcept {
  config.normalize();
  tempoBpm_ = std::clamp(tempoBpm, 60.0f, 300.0f);

  const bool cutoffChanged = !sameCutoff(config_.cutoff, config.cutoff);
  const bool cutoffBypassChanged =
      (config_.cutoff.enabled && config_.cutoff.frequencyHz < 19999.0f) !=
      (config.cutoff.enabled && config.cutoff.frequencyHz < 19999.0f);
  const bool equalizerChanged = !sameEq(config_.equalizer, config.equalizer);
  const bool equalizerBypassChanged = config_.equalizer.enabled != config.equalizer.enabled;
  const bool reverbTopologyChanged = config_.reverb.enabled != config.reverb.enabled ||
      (config.reverb.enabled &&
       (config_.reverb.impulse != config.reverb.impulse || config_.reverb.tail != config.reverb.tail));
  const bool rotaryChanged = !sameRotary(config_.rotary, config.rotary);
  // Qualquer troca de parâmetros pode criar uma descontinuidade na saída:
  // compressor, tamanho do reverb e estados ON/OFF inclusive. Cutoff e bandas
  // do EQ já interpolam seus próprios coeficientes amostra a amostra; aplicar
  // também este offset global em cada passo do arrasto produzia ruído.
  // O Gain de entrada tem rampa própria de 30 ms: não precisa do de-click.
  const bool soundChanged = cutoffBypassChanged || equalizerBypassChanged ||
      config_.gainLimiterEnabled != config.gainLimiterEnabled ||
      config_.compressor.enabled != config.compressor.enabled ||
      config_.delay.enabled != config.delay.enabled || reverbTopologyChanged ||
      (rotaryChanged && (config_.rotary.enabled || config.rotary.enabled)) ||
      config_.chorus.enabled != config.chorus.enabled ||
      config_.wah.enabled != config.wah.enabled ||
      config_.phaser.enabled != config.phaser.enabled ||
      config_.amp.enabled != config.amp.enabled ||
      // Rate e Amount do Vibes têm suavização própria durante o arrasto.
      config_.loFi.enabled != config.loFi.enabled ||
      (config.loFi.enabled && config_.loFi.vinylEnabled != config.loFi.vinylEnabled) ||
      config_.autoFader.enabled != config.autoFader.enabled ||
      (config.autoFader.enabled && (config_.autoFader.depthDb != config.autoFader.depthDb ||
                                    config_.autoFader.beats != config.autoFader.beats)) ||
      config_.tranceGate.enabled != config.tranceGate.enabled ||
      (config.tranceGate.enabled &&
       (config_.tranceGate.steps != config.tranceGate.steps ||
        config_.tranceGate.length != config.tranceGate.length ||
        config_.tranceGate.beatMultiplier != config.tranceGate.beatMultiplier ||
        config_.tranceGate.measureBeats != config.tranceGate.measureBeats ||
        config_.tranceGate.gate != config.tranceGate.gate ||
        config_.tranceGate.depth != config.tranceGate.depth ||
        config_.tranceGate.attackMs != config.tranceGate.attackMs ||
        config_.tranceGate.releaseMs != config.tranceGate.releaseMs ||
        config_.tranceGate.swing != config.tranceGate.swing));
  if (soundChanged && hasProcessedOutput_) effectTransitionPending_ = true;

  if (cutoffChanged) {
    config_.cutoff = config.cutoff;
    configureCutoff();
  }
  if (equalizerChanged) equalizer_.configure(config.equalizer, sampleRate_);
  if (!sameCompressor(config_.compressor, config.compressor)) {
    compressor_.configure(config.compressor, sampleRate_);
  }
  if (!sameDelay(config_.delay, config.delay)) delay_.configure(config.delay, tempoBpm_);
  if (!sameReverb(config_.reverb, config.reverb)) reverb_.configure(config.reverb);
  if (rotaryChanged) rotary_.configure(config.rotary);
  if (!config_.tranceGate.enabled && config.tranceGate.enabled) triggerTranceGate();
  gateStep_ %= config.tranceGate.length;
  gateAttackCoefficient_ = static_cast<float>(1.0 - std::exp(-1.0 / (config.tranceGate.attackMs * 0.001 * sampleRate_)));
  gateReleaseCoefficient_ = static_cast<float>(1.0 - std::exp(-1.0 / (config.tranceGate.releaseMs * 0.001 * sampleRate_)));
  config_ = config;
  if ((!config_.delay.enabled || config_.delay.mix <= 0.00001f) &&
      (!config_.reverb.enabled || config_.reverb.mix <= 0.00001f) &&
      !config_.rotary.enabled && !config_.rotary.cabinetEnabled) {
    effectTailActive_ = false;
    effectTailSilentFrames_ = 0;
  }
}

void ModuleEffects::configureCutoff() noexcept {
  const auto& cutoff = config_.cutoff;
  const float frequency = std::clamp(cutoff.frequencyHz, 20.0f, 20000.0f);
  cutoff_.configure(
      {cutoff.enabled && frequency < 19999.0f, EqBandType::highCut,
       frequency, 0.0f, 0.7071f, 1}, sampleRate_);
}

void ModuleEffects::setTempo(float tempoBpm) noexcept {
  tempoBpm_ = std::clamp(tempoBpm, 60.0f, 300.0f);
  delay_.setTempo(tempoBpm_);
}

ModuleProcessorLevels ModuleEffects::process(
    float* left, float* right, std::size_t frames,
    bool captureCompressorLevels, EqSpectrum* spectrum) noexcept {
  ModuleProcessorLevels levels{};
  if (left == nullptr || right == nullptr || frames == 0) return levels;
  bool hasTailInput = false;
  for (std::size_t frame = 0; frame < frames; ++frame) {
    if (std::max(std::abs(left[frame]), std::abs(right[frame])) > 0.0000001f) {
      hasTailInput = true;
      break;
    }
  }
  const bool hasTailEffect =
      (config_.delay.enabled && config_.delay.mix > 0.00001f) ||
      (config_.reverb.enabled && config_.reverb.mix > 0.00001f) ||
      // A caixa e os rotores ainda soam uns milissegundos depois da nota: parar
      // junto com a voz cortava esse resto e estalava ao soltar a tecla.
      config_.rotary.enabled || config_.rotary.cabinetEnabled;
  if (hasTailInput && hasTailEffect) {
    effectTailActive_ = true;
    effectTailSilentFrames_ = 0;
  }
  captureCompressorLevels = captureCompressorLevels && config_.compressor.enabled;
  // Gain de entrada: entra antes de tudo, para o EQ e o compressor receberem
  // o sinal já empurrado.
  {
    const auto targetGain = decibelsToLinear(config_.inputGainDb);
    const auto smoothing = 1.0f - std::exp(-1.0f / (0.030f * static_cast<float>(sampleRate_)));
    for (std::size_t frame = 0; frame < frames; ++frame) {
      currentInputGain_ += (targetGain - currentInputGain_) * smoothing;
      left[frame] *= currentInputGain_;
      right[frame] *= currentInputGain_;
    }
  }
  // Limiter/Clipper do Gain: ataque instantâneo segura o pico em -0.1 dBFS
  // e solta em 50 ms; o clip final garante que nada passe do teto.
  if (config_.gainLimiterEnabled) {
    const auto release = 1.0f - std::exp(-1.0f / (kGainLimiterReleaseSeconds * static_cast<float>(sampleRate_)));
    for (std::size_t frame = 0; frame < frames; ++frame) {
      const auto peak = std::max(std::abs(left[frame]), std::abs(right[frame]));
      const auto required = peak > kGainLimiterCeiling ? kGainLimiterCeiling / peak : 1.0f;
      if (required < gainLimiterGain_) gainLimiterGain_ = required;
      else gainLimiterGain_ = std::min(required, gainLimiterGain_ + (1.0f - gainLimiterGain_) * release);
      left[frame] = std::clamp(left[frame] * gainLimiterGain_, -kGainLimiterCeiling, kGainLimiterCeiling);
      right[frame] = std::clamp(right[frame] * gainLimiterGain_, -kGainLimiterCeiling, kGainLimiterCeiling);
    }
  } else {
    gainLimiterGain_ = 1.0f;
  }
  if (config_.cutoff.enabled && config_.cutoff.frequencyHz < 19999.0f) {
    for (std::size_t frame = 0; frame < frames; ++frame) cutoff_.process(left[frame], right[frame]);
  }
  processLowCut(left, right, frames);
  if (spectrum) spectrum->captureInput(left, right, frames);
  if (config_.equalizer.enabled) equalizer_.process(left, right, frames);
  if (spectrum) spectrum->append(left, right, frames);
  if (captureCompressorLevels) {
    for (std::size_t frame = 0; frame < frames; ++frame) {
      levels.compressorInput = std::max(
          levels.compressorInput, std::max(std::abs(left[frame]), std::abs(right[frame])));
    }
  }
  if (config_.compressor.enabled) compressor_.process(left, right, frames);
  if (captureCompressorLevels) {
    for (std::size_t frame = 0; frame < frames; ++frame) {
      levels.compressorOutput = std::max(
          levels.compressorOutput, std::max(std::abs(left[frame]), std::abs(right[frame])));
    }
  }
  // Em bypass esta chamada retorna antes da convolução. Com o Gabinet ligado,
  // somente o IR selecionado é processado; executar os dois IRs estéreo em
  // todo bloco roubava tempo do callback e podia interromper o Rotary.
  // O IR "Rotary On" só entra com os rotores girando; no Off (freio) volta ao
  // IR do gabinete parado junto com o fade da rotação.
  // Pedais na ordem de guitarra: Wah, Amp e Phaser antes do gabinete/Rotary.
  if (config_.wah.enabled) wah_.process(config_.wah, left, right, frames);
  if (config_.amp.enabled) amp_.process(config_.amp, left, right, frames);
  if (config_.phaser.enabled) phaser_.process(config_.phaser, left, right, frames);
  cabinet_.process(left, right, frames, config_.rotary.cabinetEnabled,
      config_.rotary.enabled && rotary_.presence > 0.5f);
  if (config_.rotary.enabled) rotary_.process(left, right, frames);
  if (config_.chorus.enabled) chorus_.process(config_.chorus, left, right, frames);
  // O Vibes mantém a linha de atraso alimentada mesmo em bypass. Assim ele
  // entra sem silêncio nem estouro ao ser ligado durante uma nota sustentada.
  loFi_.process(config_.loFi, left, right, frames);
  processTranceGate(left, right, frames);
  if (config_.delay.enabled) delay_.process(left, right, frames);
  if (config_.reverb.enabled) reverb_.process(left, right, frames);
  // O Auto Fader é volume: vem por último, depois de tudo que soa.
  if (config_.autoFader.enabled) processAutoFader(left, right, frames);
  else autoFaderPhase_ = 0.0;
  // De-click na saída de todos os processadores. Corrige apenas o salto na
  // fronteira da alteração, sem atrasar continuamente o áudio ou o controle.
  const auto release = std::exp(-1.0f / (0.015f * static_cast<float>(sampleRate_)));
  const auto stepDecay = std::exp(-1.0f / (0.010f * static_cast<float>(sampleRate_)));
  // Só corrige um salto anômalo: maior que os passos que o próprio sinal deu
  // nos últimos 10 ms. Num agudo a diferença entre amostras vizinhas é grande
  // sem haver salto, e tratá-la como salto fazia cada passo de knob estalar.
  const auto jumpOffset = [](float current, float last, float previous, float recentStep) {
    if (std::abs(current - last) <= 1.5f * recentStep + 0.0001f) return 0.0f;
    return 2.0f * last - previous - current;
  };
  for (std::size_t frame = 0; frame < frames; ++frame) {
    if (effectTransitionPending_) {
      // Não amortece o ataque de uma nota nova depois de silêncio.
      if (std::max(std::abs(lastOutputLeft_), std::abs(lastOutputRight_)) > 0.0001f) {
        transitionOffsetLeft_ = jumpOffset(left[frame], lastOutputLeft_, previousOutputLeft_, recentStepLeft_);
        transitionOffsetRight_ = jumpOffset(right[frame], lastOutputRight_, previousOutputRight_, recentStepRight_);
      }
      effectTransitionPending_ = false;
    }
    left[frame] += transitionOffsetLeft_;
    right[frame] += transitionOffsetRight_;
    transitionOffsetLeft_ *= release;
    transitionOffsetRight_ *= release;
    recentStepLeft_ = std::max(std::abs(left[frame] - lastOutputLeft_), recentStepLeft_ * stepDecay);
    recentStepRight_ = std::max(std::abs(right[frame] - lastOutputRight_), recentStepRight_ * stepDecay);
    previousOutputLeft_ = lastOutputLeft_;
    previousOutputRight_ = lastOutputRight_;
    lastOutputLeft_ = left[frame];
    lastOutputRight_ = right[frame];
  }
  hasProcessedOutput_ = true;
  if (effectTailActive_) {
    float outputPeak = 0.0f;
    for (std::size_t frame = 0; frame < frames; ++frame) {
      outputPeak = std::max(outputPeak, std::max(std::abs(left[frame]), std::abs(right[frame])));
    }
    if (hasTailInput || outputPeak > 0.000001f) {
      effectTailSilentFrames_ = 0;
    } else {
      effectTailSilentFrames_ += frames;
      const auto delaySeconds = config_.delay.sync
          ? 60.0 / static_cast<double>(std::max(1.0f, tempoBpm_)) * config_.delay.beatMultiplier
          : static_cast<double>(config_.delay.delayMs) / 1000.0;
      const auto silentLimitSeconds = config_.delay.enabled
          ? std::max(0.25, delaySeconds + 0.10) : 0.25;
      if (effectTailSilentFrames_ >= static_cast<std::size_t>(sampleRate_ * silentLimitSeconds)) {
        effectTailActive_ = false;
        effectTailSilentFrames_ = 0;
      }
    }
  }
  return levels;
}

// Auto Fader: o volume desce até -depthDb e volta. `beats` representa a volta
// inteira; cada trajeto entre os extremos dura metade desse ciclo.
void ModuleEffects::processLowCut(float* left, float* right, std::size_t frames) noexcept {
  constexpr auto off = ModuleEffectsConfig::kLowCutOffHz + 0.5f;
  const auto target = config_.lowCutHz;
  if (target <= off && currentLowCutHz_ <= off) {
    currentLowCutHz_ = target;
    if (lowCutState_[0][2] != 0.0f || lowCutState_[1][2] != 0.0f) lowCutState_ = {};
    return;
  }
  // Rampa de ~30 ms em escala logarítmica, uma vez por bloco.
  const auto smoothing = 1.0f - std::exp(-static_cast<float>(frames) / (0.030f * static_cast<float>(sampleRate_)));
  currentLowCutHz_ = std::exp(std::log(currentLowCutHz_) + (std::log(target) - std::log(currentLowCutHz_)) * smoothing);
  if (std::abs(currentLowCutHz_ - target) < 0.01f) currentLowCutHz_ = target;
  const auto hz = std::clamp(currentLowCutHz_, ModuleEffectsConfig::kLowCutOffHz, static_cast<float>(sampleRate_) * 0.45f);
  const auto omega = 2.0f * static_cast<float>(kPi) * hz / static_cast<float>(sampleRate_);
  const auto cosine = std::cos(omega), alpha = std::sin(omega) / (2.0f * 0.70710678f);
  const auto a0 = 1.0f + alpha;
  lowCutCoefficients_ = {{(1.0f + cosine) * 0.5f / a0, -(1.0f + cosine) / a0, (1.0f + cosine) * 0.5f / a0,
                          -2.0f * cosine / a0, (1.0f - alpha) / a0}};
  const auto& c = lowCutCoefficients_;
  for (std::size_t channel = 0; channel < 2; ++channel) {
    auto* data = channel == 0 ? left : right;
    auto& s = lowCutState_[channel]; // x1, x2, y1, y2
    for (std::size_t frame = 0; frame < frames; ++frame) {
      const auto x = data[frame];
      auto y = c[0] * x + c[1] * s[0] + c[2] * s[1] - c[3] * s[2] - c[4] * s[3];
      if (!std::isfinite(y) || std::abs(y) < 1.0e-20f) y = 0.0f;
      s[1] = s[0]; s[0] = x; s[3] = s[2]; s[2] = y;
      data[frame] = y;
    }
  }
}

void ModuleEffects::processAutoFader(float* left, float* right, std::size_t frames) noexcept {
  const auto& fader = config_.autoFader;
  if (!fader.enabled) {
    autoFaderPhase_ = 0.0;
    return;
  }
  const auto cycleSeconds = 60.0 / std::max(1.0f, tempoBpm_) * static_cast<double>(fader.beats);
  const auto step = 1.0 / (cycleSeconds * sampleRate_);
  const auto floorGain = std::pow(10.0f, -fader.depthDb / 20.0f);
  for (std::size_t frame = 0; frame < frames; ++frame) {
    const auto shape = 0.5 - 0.5 * std::cos(2.0 * kPi * autoFaderPhase_);
    const auto gain = 1.0f + (floorGain - 1.0f) * static_cast<float>(shape);
    left[frame] *= gain;
    right[frame] *= gain;
    autoFaderPhase_ += step;
    if (autoFaderPhase_ >= 1.0) autoFaderPhase_ -= 1.0;
  }
}

void ModuleEffects::Chorus::prepare(double nextSampleRate) {
  sampleRate = nextSampleRate;
  controlSmoothing = 1.0f - std::exp(-1.0f / (0.020f * static_cast<float>(sampleRate)));
  // Base de 12 ms mais 8 ms de excursão: a faixa clássica de chorus.
  const auto capacity = static_cast<std::size_t>(std::ceil(sampleRate * 0.026)) + 4;
  for (auto& buffer : buffers) buffer.assign(capacity, 0.0f);
  reset();
}

void ModuleEffects::Chorus::reset() noexcept {
  initialized = false;
  for (auto& buffer : buffers) std::fill(buffer.begin(), buffer.end(), 0.0f);
  writeIndex = 0;
  phase = 0.0;
}

void ModuleEffects::Chorus::process(
    const ChorusConfig& config, float* left, float* right, std::size_t frames) noexcept {
  if (!config.enabled || buffers[0].empty()) return;
  const auto capacity = buffers[0].size();
  const auto baseSamples = static_cast<float>(sampleRate * 0.012);
  if (!initialized) {
    currentDepth = config.depth;
    currentMix = config.mix;
    initialized = true;
  }
  const auto step = static_cast<double>(config.rateHz) / sampleRate;
  float* const channels[2] = {left, right};
  for (std::size_t frame = 0; frame < frames; ++frame) {
    currentDepth += (config.depth - currentDepth) * controlSmoothing;
    currentMix += (config.mix - currentMix) * controlSmoothing;
    const auto sweepSamples = static_cast<float>(sampleRate * 0.008) * currentDepth;
    buffers[0][writeIndex] = left[frame];
    buffers[1][writeIndex] = right[frame];
    for (std::size_t channel = 0; channel < 2; ++channel) {
      // Os dois lados andam em quadratura: um sobe enquanto o outro desce.
      const auto lfo = std::sin(2.0 * kPi * (phase + (channel == 0 ? 0.0 : 0.25)));
      const auto delaySamples = baseSamples + sweepSamples * static_cast<float>(0.5 + 0.5 * lfo);
      auto position = static_cast<float>(writeIndex) - delaySamples;
      if (position < 0.0f) position += static_cast<float>(capacity);
      const auto first = static_cast<std::size_t>(position) % capacity;
      const auto second = (first + 1) % capacity;
      const auto fraction = position - std::floor(position);
      const auto voice = buffers[channel][first]
          + (buffers[channel][second] - buffers[channel][first]) * fraction;
      channels[channel][frame] += (voice - channels[channel][frame]) * currentMix;
    }
    writeIndex = (writeIndex + 1) % capacity;
    phase += step;
    if (phase >= 1.0) phase -= 1.0;
  }
}

void ModuleEffects::Wah::prepare(double nextSampleRate) {
  sampleRate = std::clamp(nextSampleRate, 8000.0, 384000.0);
  const auto rate = static_cast<float>(sampleRate);
  controlSmoothing = 1.0f - std::exp(-1.0f / (0.020f * rate));
  envelopeAttack = 1.0f - std::exp(-1.0f / (0.004f * rate));
  envelopeRelease = 1.0f - std::exp(-1.0f / (0.150f * rate));
  reset();
}

void ModuleEffects::Wah::reset() noexcept {
  initialized = false;
  follower = 0.0f;
  position = 0.5f;
  coefficientCountdown = 0;
  phase = 0.0;
  ic1.fill(0.0f);
  ic2.fill(0.0f);
}

void ModuleEffects::Wah::process(
    const WahConfig& config, float* left, float* right, std::size_t frames) noexcept {
  if (!config.enabled) return;
  constexpr float minimumHz = 350.0f;
  constexpr float maximumHz = 2400.0f;
  if (!initialized) {
    currentDepth = config.depth;
    currentResonance = config.resonance;
    currentEnvelope = config.envelope;
    currentMix = config.mix;
    initialized = true;
  }
  const auto step = static_cast<double>(config.rateHz) / sampleRate;
  const auto nyquistGuard = static_cast<float>(sampleRate) * 0.45f;
  float* const channels[2] = {left, right};
  for (std::size_t frame = 0; frame < frames; ++frame) {
    currentDepth += (config.depth - currentDepth) * controlSmoothing;
    currentResonance += (config.resonance - currentResonance) * controlSmoothing;
    currentEnvelope += (config.envelope - currentEnvelope) * controlSmoothing;
    currentMix += (config.mix - currentMix) * controlSmoothing;
    const auto level = std::max(std::abs(left[frame]), std::abs(right[frame]));
    follower += (level - follower) * (level > follower ? envelopeAttack : envelopeRelease);
    if (coefficientCountdown == 0) {
      // Env crossfades the LFO sweep into the auto-wah driven by the note.
      const auto lfo = static_cast<float>(0.5 + 0.5 * std::sin(2.0 * kPi * phase));
      const auto lfoPosition = 0.5f * (1.0f - currentDepth) + currentDepth * lfo;
      const auto envelopePosition = std::min(1.0f, follower * 4.0f);
      const auto target = std::clamp(
          (1.0f - currentEnvelope) * lfoPosition + currentEnvelope * envelopePosition, 0.0f, 1.0f);
      position += (target - position) * 0.35f;
      const auto hz = std::min(nyquistGuard, minimumHz * std::pow(maximumHz / minimumHz, position));
      g = static_cast<float>(std::tan(kPi * hz / sampleRate));
      k = 1.0f / (0.7f + 9.3f * currentResonance);
      coefficientCountdown = 8;
    }
    --coefficientCountdown;
    const auto a1 = 1.0f / (1.0f + g * (g + k));
    const auto a2 = g * a1;
    const auto a3 = g * a2;
    const auto peak = 1.0f + 1.5f * currentResonance;
    for (std::size_t channel = 0; channel < 2; ++channel) {
      const auto input = channels[channel][frame];
      const auto v3 = input - ic2[channel];
      const auto v1 = a1 * ic1[channel] + a2 * v3;
      const auto v2 = ic2[channel] + a2 * ic1[channel] + a3 * v3;
      ic1[channel] = 2.0f * v1 - ic1[channel];
      ic2[channel] = 2.0f * v2 - ic2[channel];
      if (!std::isfinite(ic1[channel]) || !std::isfinite(ic2[channel])) ic1[channel] = ic2[channel] = 0.0f;
      const auto wet = k * v1 * peak;
      channels[channel][frame] = input + (wet - input) * currentMix;
    }
    phase += step;
    if (phase >= 1.0) phase -= 1.0;
  }
}

void ModuleEffects::Phaser::prepare(double nextSampleRate) {
  sampleRate = std::clamp(nextSampleRate, 8000.0, 384000.0);
  controlSmoothing = 1.0f - std::exp(-1.0f / (0.020f * static_cast<float>(sampleRate)));
  reset();
}

void ModuleEffects::Phaser::reset() noexcept {
  initialized = false;
  coefficient.fill(0.0f);
  feedbackSample.fill(0.0f);
  for (auto& stages : state) stages.fill(0.0f);
  coefficientCountdown = 0;
  phase = 0.0;
}

void ModuleEffects::Phaser::process(
    const PhaserConfig& config, float* left, float* right, std::size_t frames) noexcept {
  if (!config.enabled) return;
  constexpr float minimumHz = 200.0f;
  if (!initialized) {
    currentDepth = config.depth;
    currentFeedback = config.feedback;
    currentMix = config.mix;
    initialized = true;
  }
  const auto step = static_cast<double>(config.rateHz) / sampleRate;
  const auto nyquistGuard = static_cast<float>(sampleRate) * 0.45f;
  float* const channels[2] = {left, right};
  for (std::size_t frame = 0; frame < frames; ++frame) {
    currentDepth += (config.depth - currentDepth) * controlSmoothing;
    currentFeedback += (config.feedback - currentFeedback) * controlSmoothing;
    currentMix += (config.mix - currentMix) * controlSmoothing;
    if (coefficientCountdown == 0) {
      for (std::size_t channel = 0; channel < 2; ++channel) {
        const auto lfo = static_cast<float>(
            0.5 + 0.5 * std::sin(2.0 * kPi * (phase + (channel == 0 ? 0.0 : 0.25))));
        // Depth abre a varredura de 200 Hz até 4 oitavas acima.
        const auto hz = std::min(nyquistGuard, minimumHz * std::exp2(4.0f * currentDepth * lfo));
        const auto t = static_cast<float>(std::tan(kPi * hz / sampleRate));
        coefficient[channel] = (t - 1.0f) / (t + 1.0f);
      }
      coefficientCountdown = 8;
    }
    --coefficientCountdown;
    for (std::size_t channel = 0; channel < 2; ++channel) {
      const auto input = channels[channel][frame];
      auto sample = input + currentFeedback * feedbackSample[channel];
      const auto a = coefficient[channel];
      for (auto& z : state[channel]) {
        const auto output = a * sample + z;
        z = sample - a * output;
        sample = output;
      }
      if (!std::isfinite(sample)) {
        sample = 0.0f;
        state[channel].fill(0.0f);
      }
      feedbackSample[channel] = std::clamp(sample, -4.0f, 4.0f);
      channels[channel][frame] = input * (1.0f - currentMix) + sample * currentMix;
    }
    phase += step;
    if (phase >= 1.0) phase -= 1.0;
  }
}

void ModuleEffects::Amp::prepare(double nextSampleRate) {
  sampleRate = std::clamp(nextSampleRate, 8000.0, 384000.0);
  controlSmoothing = 1.0f - std::exp(-1.0f / (0.020f * static_cast<float>(sampleRate)));
  reset();
}

void ModuleEffects::Amp::reset() noexcept {
  initialized = false;
  inputHighPass.fill(0.0f);
  inputPrevious.fill(0.0f);
  toneLowPass.fill(0.0f);
  dcInput.fill(0.0f);
  dcOutput.fill(0.0f);
}

void ModuleEffects::Amp::process(
    const AmpConfig& config, float* left, float* right, std::size_t frames) noexcept {
  if (!config.enabled) return;
  constexpr float bias = 0.18f;
  const auto biasOffset = std::tanh(bias);
  const auto targetLevel = decibelsToLinear(config.levelDb);
  if (!initialized) {
    currentDrive = config.drive;
    currentTone = config.tone;
    currentLevel = targetLevel;
    currentMix = config.mix;
    initialized = true;
    coefficientCountdown = 0;
  }
  const auto rate = static_cast<float>(sampleRate);
  const auto highPass = std::exp(-2.0f * static_cast<float>(kPi) * 70.0f / rate);
  float* const channels[2] = {left, right};
  for (std::size_t frame = 0; frame < frames; ++frame) {
    currentDrive += (config.drive - currentDrive) * controlSmoothing;
    currentTone += (config.tone - currentTone) * controlSmoothing;
    currentLevel += (targetLevel - currentLevel) * controlSmoothing;
    currentMix += (config.mix - currentMix) * controlSmoothing;
    if (coefficientCountdown == 0) {
      gain = std::pow(10.0f, currentDrive * 36.0f / 20.0f);
      // Sinais baixos ficam perto do volume original em qualquer Drive.
      makeup = 1.0f / std::sqrt(gain);
      const auto toneHz = std::min(rate * 0.45f, 800.0f * std::pow(16.0f, currentTone));
      toneCoefficient = 1.0f - std::exp(-2.0f * static_cast<float>(kPi) * toneHz / rate);
      coefficientCountdown = 16;
    }
    --coefficientCountdown;
    for (std::size_t channel = 0; channel < 2; ++channel) {
      const auto input = channels[channel][frame];
      inputHighPass[channel] = highPass * (inputHighPass[channel] + input - inputPrevious[channel]);
      inputPrevious[channel] = input;
      auto shaped = std::tanh(gain * inputHighPass[channel] + bias) - biasOffset;
      const auto dc = shaped - dcInput[channel] + 0.995f * dcOutput[channel];
      dcInput[channel] = shaped;
      dcOutput[channel] = dc;
      toneLowPass[channel] += (dc - toneLowPass[channel]) * toneCoefficient;
      if (!std::isfinite(toneLowPass[channel])) {
        reset();
        return;
      }
      shaped = toneLowPass[channel] * makeup * currentLevel;
      channels[channel][frame] = input + (shaped - input) * currentMix;
    }
  }
}

void ModuleEffects::LoFi::prepare(double nextSampleRate) {
  sampleRate = std::clamp(nextSampleRate, 8000.0, 384000.0);
  // Em 0,05 Hz e 1 semitom o raio do sweep chega a cerca de 190 ms, portanto
  // a excursão completa do atraso ocupa perto de 380 ms. A reserva de 500 ms
  // cobre toda a faixa sem alocar na thread de áudio.
  const auto capacity = static_cast<std::size_t>(std::ceil(sampleRate * 0.5)) + 8;
  for (auto& buffer : buffers) buffer.assign(capacity, 0.0f);
  reset();
}

void ModuleEffects::LoFi::reset() noexcept {
  // A linha não é zerada: o que for mais antigo que freshSamples vale silêncio.
  writeIndex = 0;
  freshSamples = 0;
  phase = 0.0;
  currentRateHz = 1.0f;
  currentAmountSemitones = 0.0f;
  currentVinylGain = 0.0f;
  currentNoiseGain = 0.0f;
  noisePosition = 0.0;
  toneLowPass.fill(0.0f);
  toneHighPassInput.fill(0.0f);
  toneHighPassOutput.fill(0.0f);
}

float ModuleEffects::LoFi::read(
    const std::vector<float>& buffer, float delaySamples) const noexcept {
  if (buffer.empty()) return 0.0f;
  auto position = static_cast<float>(writeIndex) - delaySamples;
  const auto capacity = static_cast<float>(buffer.size());
  while (position < 0.0f) position += capacity;
  while (position >= capacity) position -= capacity;
  const auto first = static_cast<std::size_t>(position) % buffer.size();
  const auto second = (first + 1) % buffer.size();
  const auto fraction = position - std::floor(position);
  auto older = buffer[first];
  auto newer = buffer[second];
  if (freshSamples < buffer.size()) {
    // Escrito antes do último reset vale silêncio, como se a linha tivesse
    // sido zerada. A amostra atual já está em writeIndex (idade 0).
    if ((writeIndex + buffer.size() - first) % buffer.size() >= freshSamples) older = 0.0f;
    if ((writeIndex + buffer.size() - second) % buffer.size() >= freshSamples) newer = 0.0f;
  }
  return older + (newer - older) * fraction;
}

float ModuleEffects::LoFi::readNoise(std::size_t channel) const noexcept {
  using namespace embedded_vinyl_noise;
  const auto first = static_cast<std::size_t>(noisePosition) % kFrames;
  const auto second = (first + 1) % kFrames;
  const auto fraction = static_cast<float>(noisePosition - std::floor(noisePosition));
  const auto a = static_cast<float>(kStereo[first * 2 + channel]) / 32768.0f;
  const auto b = static_cast<float>(kStereo[second * 2 + channel]) / 32768.0f;
  return a + (b - a) * fraction;
}

void ModuleEffects::LoFi::process(
    const LoFiConfig& config, float* left, float* right, std::size_t frames) noexcept {
  if (buffers[0].empty() || buffers[1].empty()) return;
  const auto capacity = buffers[0].size();
  const auto targetAmount = config.enabled ? config.amountSemitones : 0.0f;
  const auto targetVinylGain = config.enabled && config.vinylEnabled ? 1.0f : 0.0f;
  if (targetAmount <= 0.0f && targetVinylGain <= 0.0f && currentAmountSemitones <= 0.0001f &&
      currentVinylGain <= 0.000001f && currentNoiseGain <= 0.000001f) {
    // Vibes em bypass e rampas no fim: a saída já é o próprio sinal. Só a
    // linha continua alimentada para religar sem buraco, sem tanh, filtros e
    // ruído por amostra em todo módulo que toca.
    currentAmountSemitones = currentVinylGain = currentNoiseGain = 0.0f;
    currentRateHz = config.rateHz;
    toneLowPass.fill(0.0f);
    toneHighPassInput.fill(0.0f);
    toneHighPassOutput.fill(0.0f);
    for (std::size_t frame = 0; frame < frames; ++frame) {
      buffers[0][writeIndex] = left[frame];
      buffers[1][writeIndex] = right[frame];
      writeIndex = (writeIndex + 1) % capacity;
    }
    freshSamples = std::min(capacity, freshSamples + frames);
    return;
  }
  const auto targetNoiseGain = targetVinylGain * std::pow(10.0f, config.noiseGainDb / 20.0f);
  const auto smoothing = 1.0f - std::exp(-1.0f / (0.030f * static_cast<float>(sampleRate)));
  const auto toneLowPassCoefficient = 1.0f - std::exp(
      -2.0f * static_cast<float>(kPi) * 6000.0f / static_cast<float>(sampleRate));
  const auto toneHighPassCoefficient = std::exp(
      -2.0f * static_cast<float>(kPi) * 100.0f / static_cast<float>(sampleRate));
  for (std::size_t frame = 0; frame < frames; ++frame) {
    const std::array<float, 2> dry{{left[frame], right[frame]}};
    buffers[0][writeIndex] = dry[0];
    buffers[1][writeIndex] = dry[1];
    if (freshSamples < capacity) ++freshSamples;
    currentRateHz += (config.rateHz - currentRateHz) * smoothing;
    currentAmountSemitones += (targetAmount - currentAmountSemitones) * smoothing;
    currentVinylGain += (targetVinylGain - currentVinylGain) * smoothing;
    currentNoiseGain += (targetNoiseGain - currentNoiseGain) * smoothing;
    std::array<float, 2> vinyl = dry;
    if (currentAmountSemitones > 0.0001f) {
      // A derivada do atraso determina a variação de pitch. Esta amplitude
      // produz exatamente o desvio configurado no pico da senoide.
      const auto pitchRatio = std::pow(2.0f, currentAmountSemitones / 12.0f) - 1.0f;
      const auto sweepSamples = pitchRatio * static_cast<float>(sampleRate)
          / (2.0f * static_cast<float>(kPi) * currentRateHz);
      const auto delaySamples = 2.0f + sweepSamples
          * (1.0f + static_cast<float>(std::sin(2.0 * kPi * phase)));
      vinyl[0] = read(buffers[0], delaySamples);
      vinyl[1] = read(buffers[1], delaySamples);
      phase += currentRateHz / sampleRate;
      if (phase >= 1.0) phase -= 1.0;
    }

    for (std::size_t channel = 0; channel < 2; ++channel) {
      // Saturação suave e faixa física do disco: 100 Hz a 6 kHz.
      const auto saturated = std::tanh(vinyl[channel] * 1.25f) / 1.25f;
      toneLowPass[channel] += (saturated - toneLowPass[channel]) * toneLowPassCoefficient;
      const auto highPassed = toneHighPassCoefficient *
          (toneHighPassOutput[channel] + toneLowPass[channel] - toneHighPassInput[channel]);
      toneHighPassInput[channel] = toneLowPass[channel];
      toneHighPassOutput[channel] = highPassed;

      const auto colored = vinyl[channel] + (highPassed - vinyl[channel]) * currentVinylGain;
      const auto output = colored + readNoise(channel) * currentNoiseGain;
      if (channel == 0) left[frame] = output;
      else right[frame] = output;
    }
    if (currentNoiseGain > 0.000001f) {
      noisePosition += static_cast<double>(embedded_vinyl_noise::kSampleRate) / sampleRate;
      while (noisePosition >= embedded_vinyl_noise::kFrames) noisePosition -= embedded_vinyl_noise::kFrames;
    }
    writeIndex = (writeIndex + 1) % buffers[0].size();
  }
}

void ModuleEffects::triggerTranceGate() noexcept {
  gatePhaseSamples_ = 0.0;
  gateMeasurePhaseSamples_ = 0.0;
  gateStep_ = 0;
}

void ModuleEffects::processTranceGate(float* left, float* right, std::size_t frames) noexcept {
  const auto& gate = config_.tranceGate;
  if (!gate.enabled && gateGain_ >= 0.99999f) { gateGain_ = 1.0f; return; }
  const double baseDuration = sampleRate_ * 60.0 / tempoBpm_ * gate.beatMultiplier;
  const double measureDuration = gate.measureBeats > 0.0f
      ? sampleRate_ * 60.0 / tempoBpm_ * gate.measureBeats
      : 0.0;
  for (std::size_t frame = 0; frame < frames; ++frame) {
    if (measureDuration > 0.0 && gateMeasurePhaseSamples_ >= measureDuration) {
      gateMeasurePhaseSamples_ = std::fmod(gateMeasurePhaseSamples_, measureDuration);
      gatePhaseSamples_ = 0.0;
      gateStep_ = 0;
    }
    double duration = baseDuration * (gateStep_ % 2 == 0 ? 1.0 + gate.swing : 1.0 - gate.swing);
    while (gatePhaseSamples_ >= duration) {
      gatePhaseSamples_ -= duration;
      gateStep_ = (gateStep_ + 1) % gate.length;
      duration = baseDuration * (gateStep_ % 2 == 0 ? 1.0 + gate.swing : 1.0 - gate.swing);
    }
    const bool open = (gate.steps & (1u << gateStep_)) != 0 && gatePhaseSamples_ < duration * gate.gate;
    const float target = !gate.enabled || open ? 1.0f : 1.0f - gate.depth;
    gateGain_ += (target - gateGain_) * (target > gateGain_ ? gateAttackCoefficient_ : gateReleaseCoefficient_);
    left[frame] *= gateGain_;
    right[frame] *= gateGain_;
    gatePhaseSamples_ += 1.0;
    if (measureDuration > 0.0) gateMeasurePhaseSamples_ += 1.0;
  }
}

namespace {

// Um caminho do som: distância extra, ângulo (em voltas) e volume conforme o giro:
// level + cosine*cos(a) + sine*sin(a) + second*cos(2a). toneHz 0 = sem abafamento.
struct RotorPath final {
  float distanceCm, turns, level, cosine, sine, second, toneHz;
};
template <std::size_t N> struct RotorModel final {
  float micCm, radiusCm, micTurns, leak, trim;
  std::array<RotorPath, N> paths;
};

// Medido nas notas do timbre Fast Rotary (20 s por nota, estéreo): a corneta tem duas bocas
// opostas a 17,6 cm do eixo, os microfones ficam a 125° um do outro e os reflexos da caixa
// chegam ~45 cm depois. O tambor balança menos e quase não muda o timbre.
constexpr RotorModel<5> kOrganHorn{28.56f, 17.565f, 0.34805f, 0.0f, 1.18f, {{
    {4.05f, 0.0054f, 0.4101f, 0.1848f, 0.0291f, 0.1490f, 0.0f},
    {3.48f, 0.5028f, 0.6161f, 0.4607f, -0.0448f, 0.0992f, 1126.0f},
    {46.22f, 0.1264f, 0.2712f, 0.2475f, -0.0822f, -0.1055f, 0.0f},
    {58.18f, 0.7327f, 0.0751f, 0.3122f, 0.8021f, 0.0574f, 331.0f},
    {-8.20f, 0.5019f, 0.2218f, 0.0358f, -0.0152f, 0.0233f, 0.0f}}}};
constexpr RotorModel<3> kOrganDrum{31.50f, 13.372f, -0.24917f, -0.0761f, 1.22f, {{
    {-5.24f, 0.9610f, 1.0542f, -0.2765f, 0.3622f, -0.0826f, 581.0f},
    {11.46f, 0.5284f, 0.0650f, -0.1711f, -0.1300f, 0.1081f, 0.0f},
    {11.93f, 0.1792f, -0.1810f, -0.3527f, -0.3522f, -0.0204f, 1018.0f}}}};
constexpr float kOrganCrossoverHz = 610.0f;
// A corneta abafa o agudo. Afinado de ouvido com o usuário: sem corte ficou agudo demais, com 2,3 kHz
// perdeu brilho demais; este fica no meio.
constexpr float kOrganHornMouthHz = 4200.0f;
// Os caminhos do tambor se cancelam em parte de 300 a 600 Hz, onde fica a base das notas altas:
// sem este reforço elas soavam magras.
constexpr float kOrganDrumBodyHz = 470.0f;
constexpr float kOrganDrumBodyDb = 8.0f;
// Folga para o caminho mais curto não pedir um som que ainda não chegou (0,8 ms).
constexpr float kOrganBaseCm = 28.0f;

} // namespace

void ModuleEffects::RotarySpeaker::prepare(double nextSampleRate) {
  sampleRate = nextSampleRate;
  // Tabelas de distância baseadas no computeOffsets() do OpenB3/Beatrix.
  const auto samplesPerCm = static_cast<float>(sampleRate) / (kAirSpeedMetersPerSecond * 100.0f);
  micDistanceSamples = kMicDistanceCm * samplesPerCm;
  organSamplesPerCm = samplesPerCm;
  // Butterworth de 3ª ordem (1ª + 2ª com Q 1): parados, grave e agudo somam plano; girando em
  // velocidades diferentes, a potência também soma plana e o cruzamento não afunda.
  const auto crossover = static_cast<float>(std::tan(kPi * kOrganCrossoverHz / sampleRate));
  organCrossoverCoefficient = crossover / (1.0f + crossover);
  organGlide = static_cast<float>(-std::expm1(-static_cast<double>(kOrganControlFrames) / (0.08 * sampleRate)));
  organCrossover[0].configure({true, EqBandType::highCut, kOrganCrossoverHz, 0.0f, 1.0f, 1}, sampleRate);
  organCrossover[1].configure({true, EqBandType::lowCut, kOrganCrossoverHz, 0.0f, 1.0f, 1}, sampleRate);
  organHornMouth.configure({true, EqBandType::highCut, kOrganHornMouthHz, 0.0f, 0.6f, 1}, sampleRate);
  organDrumBody.configure({true, EqBandType::bell, kOrganDrumBodyHz, kOrganDrumBodyDb, 0.9f, 1}, sampleRate);
  const auto toneCoefficient = [this](float hz) {
    return hz <= 0.0f ? 1.0f : static_cast<float>(-std::expm1(-2.0 * kPi * hz / sampleRate));
  };
  for (std::size_t path = 0; path < kOrganHornPaths; ++path) organHornTone[path] = toneCoefficient(kOrganHorn.paths[path].toneHz);
  for (std::size_t path = 0; path < kOrganDrumPaths; ++path) organDrumTone[path] = toneCoefficient(kOrganDrum.paths[path].toneHz);
  hornReflectionSamples = kHornReflectionCm * samplesPerCm;
  drumReflectionSamples = kDrumReflectionCm * samplesPerCm;
  const auto hornRadius = kHornRadiusCm * samplesPerCm;
  const auto drumRadius = kDrumRadiusCm * samplesPerCm;
  for (std::size_t index = 0; index < kDisplacementSize; ++index) {
    const auto angle = 2.0 * kPi * static_cast<double>(index) / static_cast<double>(kDisplacementSize);
    const auto hornA = micDistanceSamples - hornRadius * static_cast<float>(std::cos(angle));
    const auto hornB = hornRadius * static_cast<float>(std::sin(angle));
    hornDisplacement[index] = std::sqrt(hornA * hornA + hornB * hornB);
    const auto drumA = micDistanceSamples - drumRadius * static_cast<float>(std::cos(angle));
    const auto drumB = drumRadius * static_cast<float>(std::sin(angle));
    drumDisplacement[index] = std::sqrt(drumA * drumA + drumB * drumB);
  }
  // Distância + reflexão do gabinete chegam a ~7 ms de atraso.
  const auto capacity = static_cast<std::size_t>(std::ceil(sampleRate * 0.012)) + 4;
  for (auto& buffer : hornBuffers) buffer.assign(capacity, 0.0f);
  for (auto& buffer : drumBuffers) buffer.assign(capacity, 0.0f);
  // Divisão de bandas da própria caixa, com os filtros do setBfree: o tambor
  // perde 39 dB acima de 812 Hz e a corneta perde 30 dB abaixo de 300 Hz, com
  // a boca dela fechando em 4,5 kHz. Cortes fundos assim evitam que as duas
  // metades, que agora têm atrasos bem diferentes, se cancelem no cruzamento.
  drumLowPass[0].configure({true, EqBandType::highShelf, 811.9695f, -38.9291f, 1.6016f, 1}, sampleRate);
  drumLowPass[1].configure({false, EqBandType::highShelf, 811.9695f, 0.0f, 0.7071f, 1}, sampleRate);
  hornHighPass[0].configure({true, EqBandType::lowShelf, 300.0f, -30.0f, 1.0f, 1}, sampleRate);
  hornHighPass[1].configure({true, EqBandType::highCut, 4500.0f, 0.0f, 1.2f, 1}, sampleRate);
  reset();
  configure(config);
}

void ModuleEffects::RotarySpeaker::configure(RotaryConfig next) noexcept {
  next.normalize();
  if (next.speed != config.speed || next.modulationEnabled != config.modulationEnabled)
    effectiveSpeed = next.speed;
  // Clear old delay samples on bypass transitions; retain inertia for speed changes.
  if (config.enabled != next.enabled) reset();
  config = next;
  // OpenB3/Beatrix b_whirl: quatro constantes de tempo independentes.
  // O controle Ramp escala todas sem destruir a diferença entre os rotores;
  // no valor padrão de 1,2 s usamos os tempos originais do OpenB3.
  const auto constant = [this](float seconds) {
    return 1.0f - std::exp(-1.0f / (std::max(seconds, 0.001f) * static_cast<float>(sampleRate)));
  };
  const auto rampScale = config.rampSeconds / 1.2f;
  if (config.organRotor) {
    // At the factory Ramp setting, the organ reaches 95% of a speed change
    // in about 2.4 s at the horn and 6.5 s at the drum (Hammond 122 Gentle).
    // The smaller horn coasts longer when braking than when accelerating.
    hornAccSmoothing = constant(0.8f * rampScale);
    hornDecSmoothing = hornAccSmoothing;
    hornBrakeSmoothing = constant(1.33f * rampScale);
    drumAccSmoothing = drumDecSmoothing = constant(2.17f * rampScale);
    presenceRise = constant(0.08f);
    presenceFall = constant(0.9f * rampScale);
  } else {
    hornAccSmoothing = constant(0.161f * rampScale);
    hornDecSmoothing = hornBrakeSmoothing = constant(0.321f * rampScale);
    drumAccSmoothing = constant(4.127f * rampScale);
    drumDecSmoothing = constant(1.371f * rampScale);
  }
}

void ModuleEffects::setModulation(std::uint8_t value) noexcept {
  rotary_.setModulation(value);
}

void ModuleEffects::RotarySpeaker::setModulation(std::uint8_t value) noexcept {
  // Manual Brake/Slow/Fast remains available; a new CC 1 message takes over.
  if (config.modulationEnabled) effectiveSpeed = value >= 64 ? 2 : 1;
}

void ModuleEffects::RotarySpeaker::reset() noexcept {
  for (auto& buffer : hornBuffers) std::fill(buffer.begin(), buffer.end(), 0.0f);
  for (auto& buffer : drumBuffers) std::fill(buffer.begin(), buffer.end(), 0.0f);
  writeIndex = 0;
  hornPhase = 0.0;
  drumPhase = 0.25;
  hornHz = drumHz = 0.0f;
  presence = effectiveSpeed == 0 ? 0.0f : 1.0f;
  for (auto& stage : drumLowPass) stage.reset();
  for (auto& stage : hornHighPass) stage.reset();
  hornTone.fill(0.0f);
  for (auto& band : organCrossover) band.reset();
  organHornMouth.reset();
  organDrumBody.reset();
  organCrossoverState.fill(0.0f);
  for (auto& channel : organHorn) channel.fill({});
  for (auto& channel : organDrum) channel.fill({});
  organControlFrame = 0;
  organPathsReady = false;
}

float ModuleEffects::RotarySpeaker::displacementAt(
    const std::array<float, kDisplacementSize>& table, float turns, float depth) const noexcept {
  auto position = turns - std::floor(turns);
  const auto scaled = position * static_cast<float>(kDisplacementSize);
  const auto first = static_cast<std::size_t>(scaled) % kDisplacementSize;
  const auto second = (first + 1) % kDisplacementSize;
  const auto fraction = scaled - std::floor(scaled);
  const auto distance = table[first] + (table[second] - table[first]) * fraction;
  // Depth encolhe o raio do rotor sem mexer na distância do microfone.
  return micDistanceSamples + (distance - micDistanceSamples) * depth;
}

float ModuleEffects::RotarySpeaker::read(const std::vector<float>& buffer, float delaySamples) const noexcept {
  const auto capacity = buffer.size();
  auto position = static_cast<float>(writeIndex) - delaySamples;
  if (position < 0.0f) position += static_cast<float>(capacity);
  const auto first = static_cast<std::size_t>(position) % capacity;
  const auto second = (first + 1) % capacity;
  const auto fraction = position - std::floor(position);
  return buffer[first] + (buffer[second] - buffer[first]) * fraction;
}

void ModuleEffects::RotarySpeaker::process(float* left, float* right, std::size_t frames) noexcept {
  if (!config.enabled || hornBuffers[0].empty() || drumBuffers[0].empty()) return;
  if (config.organRotor) return processOrgan(left, right, frames);
  const auto targetHz = effectiveSpeed == 0 ? 0.0f : effectiveSpeed == 2 ? config.fastHz : config.slowHz;
  // OpenB3/Beatrix b_whirl: 36/40,32 RPM no Slow e 357,3/423,36 no Fast.
  const auto drumTargetHz = targetHz * (effectiveSpeed == 2 ? (357.3f / 423.36f) : (36.0f / 40.32f));
  const auto hornSlowing = effectiveSpeed == 0 ? hornBrakeSmoothing : hornDecSmoothing;
  const auto depth = config.depth;
  const auto motionDepth = depth;
  const auto toneScale = static_cast<float>(2.0 * kPi / sampleRate);
  // Microfones a +/-72 graus (0,2 de volta): cada lado ouve a corneta chegar e
  // ir embora em momentos diferentes; o giro aparece no estéreo e ainda soa
  // em mono.
  constexpr std::array<float, 2> micOffsetTurns{-0.2f, 0.2f};
  constexpr float crossfeed = 0.12f;
  constexpr float hornReflection = 0.2f;
  constexpr float drumReflection = 0.2f;
  constexpr float drive = 1.3f;
  constexpr float hornTremolo = 0.7f;
  constexpr float drumTremolo = 0.45f;
  // Vazamento seco do setBfree (leakLevel 0,15): parte do som escapa da caixa
  // sem passar pelo rotor. É ele que segura a afinação com o Doppler real.
  constexpr float leak = 0.15f;
  const bool dryOnly = config.mix <= 0.0f;
  for (std::size_t frame = 0; frame < frames; ++frame) {
    hornHz += (targetHz - hornHz) * (targetHz > hornHz ? hornAccSmoothing : hornSlowing);
    drumHz += (drumTargetHz - drumHz) * (drumTargetHz > drumHz ? drumAccSmoothing : drumDecSmoothing);
    hornPhase += hornHz / sampleRate;
    // A corneta e o tambor de uma Leslie real giram em sentidos opostos.
    drumPhase -= drumHz / sampleRate;
    if (hornPhase >= 1.0) hornPhase -= 1.0;
    if (drumPhase < 0.0) drumPhase += 1.0;

    const std::array<float, 2> dry{left[frame], right[frame]};
    auto drum = dry;
    auto horn = dry;
    for (auto& stage : drumLowPass) stage.process(drum[0], drum[1]);
    for (auto& stage : hornHighPass) stage.process(horn[0], horn[1]);
    for (std::size_t channel = 0; channel < 2; ++channel) {
      drumBuffers[channel][writeIndex] = drum[channel];
      hornBuffers[channel][writeIndex] = horn[channel];
    }
    const std::array<float, 2> reference{drum[0] + horn[0], drum[1] + horn[1]};

    std::array<float, 2> wet{};
    for (std::size_t channel = 0; channel < 2; ++channel) {
      const auto other = 1 - channel;
      const auto hornTurns = static_cast<float>(hornPhase) + micOffsetTurns[channel];
      const auto drumTurns = static_cast<float>(drumPhase) + micOffsetTurns[channel];
      // 1 = apontando para o microfone, -1 = de costas.
      const auto hornFacing = std::cos(static_cast<float>(2.0 * kPi) * hornTurns);
      const auto drumFacing = std::cos(static_cast<float>(2.0 * kPi) * drumTurns);

      // Doppler geométrico: o atraso é a distância real até o microfone.
      const auto hornDelay = displacementAt(hornDisplacement, hornTurns, motionDepth);
      const auto drumDelay = displacementAt(drumDisplacement, drumTurns, motionDepth);
      // Reflexão: o lobo de costas bate no gabinete e chega depois.
      const auto hornEchoDelay = displacementAt(hornDisplacement, hornTurns + 0.5f, motionDepth) + hornReflectionSamples;
      const auto drumEchoDelay = displacementAt(drumDisplacement, drumTurns + 0.5f, motionDepth) + drumReflectionSamples;

      const auto hornSource = read(hornBuffers[channel], hornDelay) + read(hornBuffers[other], hornDelay) * crossfeed;
      const auto hornEcho = read(hornBuffers[channel], hornEchoDelay) + read(hornBuffers[other], hornEchoDelay) * crossfeed;
      const auto drumSource = read(drumBuffers[channel], drumDelay) + read(drumBuffers[other], drumDelay) * crossfeed;
      const auto drumEcho = read(drumBuffers[channel], drumEchoDelay) + read(drumBuffers[other], drumEchoDelay) * crossfeed;

      // Volume pela direção: a corneta some bem mais de costas que o tambor.
      const auto hornGain = 1.0f - hornTremolo * depth * (0.5f - 0.5f * hornFacing);
      const auto hornEchoGain = hornReflection * (1.0f - hornTremolo * depth * (0.5f + 0.5f * hornFacing));
      const auto drumGain = 1.0f - drumTremolo * depth * (0.5f - 0.5f * drumFacing);
      const auto drumEchoGain = drumReflection * (1.0f - drumTremolo * depth * (0.5f + 0.5f * drumFacing));

      // Brilho pela direção: de frente passa até ~7,5 kHz, de costas fica abafada.
      const auto toneHz = 7500.0f - 5000.0f * depth * (0.5f - 0.5f * hornFacing);
      const auto omega = toneHz * toneScale;
      const auto toneCoefficient = omega / (1.0f + omega);
      const auto hornMixed = hornSource * hornGain + hornEcho * hornEchoGain;
      hornTone[channel] += toneCoefficient * (hornMixed - hornTone[channel]);

      const auto drumMixed = drumSource * drumGain + drumEcho * drumEchoGain;
      const auto combined = (hornTone[channel] / (1.0f + hornReflection)
          + drumMixed / (1.0f + drumReflection)) / (1.0f + crossfeed);
      // Drive leve de válvula, com ganho unitário em sinal baixo.
      const auto rotated = std::tanh(combined * drive) / drive;
      wet[channel] = rotated * (1.0f - leak) + reference[channel] * leak;
    }
    if (!dryOnly) {
      // O seco do Mix passa pelo mesmo crossover: Mix parcial não cancela
      // a região de 800 Hz.
      const float amount = config.mix;
      left[frame] = reference[0] + (wet[0] - reference[0]) * amount;
      right[frame] = reference[1] + (wet[1] - reference[1]) * amount;
    }
    writeIndex = (writeIndex + 1) % hornBuffers[0].size();
  }
}

// Alvo de cada caminho daqui a kOrganControlFrames; entre um alvo e outro a leitura anda em linha
// reta. Depth (e o freio) encolhem raio, reflexos e variação de volume juntos: em zero sobra só o
// som direto, parado e sem coloração.
void ModuleEffects::RotarySpeaker::updateOrganPaths() noexcept {
  const auto update = [this](const auto& model, auto& channels, double phase) {
    constexpr auto twoPi = static_cast<float>(2.0 * kPi);
    for (std::size_t channel = 0; channel < 2; ++channel) {
      const auto turns = static_cast<float>(phase) - (channel == 0 ? 0.0f : model.micTurns);
      for (std::size_t index = 0; index < model.paths.size(); ++index) {
        const auto& source = model.paths[index];
        const auto angle = twoPi * (turns - source.turns);
        const auto cosine = std::cos(angle);
        const auto sine = std::sin(angle);
        const auto near = model.micCm - model.radiusCm * cosine;
        const auto side = model.radiusCm * sine;
        const auto distance = source.distanceCm + std::sqrt(near * near + side * side) - model.micCm;
        const auto delay = (kOrganBaseCm + organAmount * distance) * organSamplesPerCm;
        const auto level = model.trim * source.level;
        const auto swing = model.trim * (source.cosine * cosine + source.sine * sine
            + source.second * (cosine * cosine - sine * sine));
        const auto still = index == 0 ? 1.0f : 0.0f;
        const auto gain = still + organAmount * (level + swing - still);
        auto& path = channels[channel][index];
        if (!organPathsReady) {
          path.delay = delay;
          path.gain = gain;
        }
        constexpr auto step = 1.0f / static_cast<float>(kOrganControlFrames);
        path.delayStep = (delay - path.delay) * step;
        path.gainStep = (gain - path.gain) * step;
      }
    }
  };
  update(kOrganHorn, organHorn, hornPhase);
  update(kOrganDrum, organDrum, drumPhase);
  organPathsReady = true;
}

void ModuleEffects::RotarySpeaker::processOrgan(float* left, float* right, std::size_t frames) noexcept {
  const auto targetHz = effectiveSpeed == 0 ? 0.0f : effectiveSpeed == 2 ? config.fastHz : config.slowHz;
  // Na gravação: 6,888 e 6,296 voltas/s no Fast; 0,786 e 0,711 no Slow.
  const auto drumTargetHz = targetHz * (effectiveSpeed == 2 ? 0.9141f : 0.9052f);
  const auto hornSlowing = effectiveSpeed == 0 ? hornBrakeSmoothing : hornDecSmoothing;
  const auto presenceTarget = effectiveSpeed == 0 ? 0.0f : 1.0f;
  const auto capacity = hornBuffers[0].size();
  // Leitura cúbica (Hermite): a linear roubaria agudo conforme a posição e somaria chiado ao giro.
  const auto readSmooth = [this, capacity](const std::vector<float>& buffer, float delay) {
    const auto whole = static_cast<std::size_t>(delay);
    const auto fraction = delay - static_cast<float>(whole);
    const auto at = [&](std::size_t back) {
      return buffer[writeIndex >= back ? writeIndex - back : writeIndex + capacity - back];
    };
    const auto y0 = at(whole - 1), y1 = at(whole), y2 = at(whole + 1), y3 = at(whole + 2);
    const auto c1 = 0.5f * (y2 - y0);
    const auto c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const auto c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * fraction + c2) * fraction + c1) * fraction + y1;
  };
  for (std::size_t frame = 0; frame < frames; ++frame) {
    presence += (presenceTarget - presence) * (presenceTarget > presence ? presenceRise : presenceFall);
    hornHz += (targetHz - hornHz) * (targetHz > hornHz ? hornAccSmoothing : hornSlowing);
    drumHz += (drumTargetHz - drumHz) * (drumTargetHz > drumHz ? drumAccSmoothing : drumDecSmoothing);
    hornPhase += hornHz / sampleRate;
    drumPhase += drumHz / sampleRate; // O sentido oposto do tambor está em micTurns.
    if (hornPhase >= 1.0) hornPhase -= 1.0;
    if (drumPhase >= 1.0) drumPhase -= 1.0;
    if (organControlFrame == 0) {
      // Depth muda a distância dos caminhos: em salto, cada passo do knob estalaria.
      const auto target = config.depth * presence;
      organAmount = organPathsReady ? organAmount + (target - organAmount) * organGlide : target;
      updateOrganPaths();
    }
    organControlFrame = (organControlFrame + 1) % kOrganControlFrames;

    const std::array<float, 2> dry{left[frame], right[frame]};
    std::array<float, 2> drum{};
    std::array<float, 2> horn{};
    for (std::size_t channel = 0; channel < 2; ++channel) {
      auto& state = organCrossoverState[channel];
      const auto step = organCrossoverCoefficient * (dry[channel] - state);
      drum[channel] = state + step;
      state = drum[channel] + step;
      horn[channel] = dry[channel] - drum[channel];
    }
    organCrossover[0].process(drum[0], drum[1]);
    organCrossover[1].process(horn[0], horn[1]);
    auto muffled = horn;
    organHornMouth.process(muffled[0], muffled[1]);
    auto fuller = drum;
    organDrumBody.process(fuller[0], fuller[1]);
    // Pela presença, não pelo Depth: baixar o Depth não pode clarear nem emagrecer o som.
    for (std::size_t channel = 0; channel < 2; ++channel) {
      horn[channel] += presence * (muffled[channel] - horn[channel]);
      drum[channel] += presence * (fuller[channel] - drum[channel]);
    }
    std::array<float, 2> wet{};
    for (std::size_t channel = 0; channel < 2; ++channel) {
      drumBuffers[channel][writeIndex] = drum[channel];
      hornBuffers[channel][writeIndex] = horn[channel];
      const auto mix = [&](const std::vector<float>& buffer, auto& paths, const auto& tones) {
        float sum = 0.0f;
        for (std::size_t index = 0; index < paths.size(); ++index) {
          auto& path = paths[index];
          const auto sample = readSmooth(buffer, path.delay);
          path.tone += tones[index] * (sample - path.tone);
          // Parado, o caminho não abafa nada.
          sum += (sample + organAmount * (path.tone - sample)) * path.gain;
          path.delay += path.delayStep;
          path.gain += path.gainStep;
        }
        return sum;
      };
      // Linear: o Organ chega aqui antes do fader e com picos acima de 1 (todos os drawbars).
      // Qualquer saturação neste ponto sujava o som mesmo com o volume baixo; o limitador do
      // módulo vem depois do fader.
      wet[channel] = mix(hornBuffers[channel], organHorn[channel], organHornTone)
          + mix(drumBuffers[channel], organDrum[channel], organDrumTone)
          + readSmooth(drumBuffers[channel], kOrganBaseCm * organSamplesPerCm) * (kOrganDrum.leak * kOrganDrum.trim * organAmount);
    }
    left[frame] = dry[0] + (wet[0] - dry[0]) * config.mix;
    right[frame] = dry[1] + (wet[1] - dry[1]) * config.mix;
    writeIndex = (writeIndex + 1) % capacity;
  }
}

void ModuleEffects::Biquad::configure(const EqBandConfig& config, double sampleRate) noexcept {
  const auto frequency = std::clamp<double>(config.frequencyHz, 10.0, sampleRate * 0.45);
  const auto omega = 2.0 * kPi * frequency / sampleRate;
  const auto sine = std::sin(omega);
  const auto cosine = std::cos(omega);
  const auto quality = std::clamp<double>(config.quality, 0.1, 12.0);
  const auto alpha = sine / (2.0 * quality);
  const auto amplitude = std::pow(10.0, static_cast<double>(config.gainDb) / 40.0);

  double nextB0 = 1.0;
  double nextB1 = 0.0;
  double nextB2 = 0.0;
  double nextA0 = 1.0;
  double nextA1 = 0.0;
  double nextA2 = 0.0;

  switch (config.type) {
    case EqBandType::lowCut:
      nextB0 = (1.0 + cosine) * 0.5;
      nextB1 = -(1.0 + cosine);
      nextB2 = nextB0;
      nextA0 = 1.0 + alpha;
      nextA1 = -2.0 * cosine;
      nextA2 = 1.0 - alpha;
      break;
    case EqBandType::highCut:
      nextB0 = (1.0 - cosine) * 0.5;
      nextB1 = 1.0 - cosine;
      nextB2 = nextB0;
      nextA0 = 1.0 + alpha;
      nextA1 = -2.0 * cosine;
      nextA2 = 1.0 - alpha;
      break;
    case EqBandType::bell:
      nextB0 = 1.0 + alpha * amplitude;
      nextB1 = -2.0 * cosine;
      nextB2 = 1.0 - alpha * amplitude;
      nextA0 = 1.0 + alpha / amplitude;
      nextA1 = -2.0 * cosine;
      nextA2 = 1.0 - alpha / amplitude;
      break;
    case EqBandType::lowShelf: {
      const auto slope = std::clamp(quality, 0.1, 1.0);
      const auto shelfAlpha = sine * 0.5 *
                              std::sqrt((amplitude + 1.0 / amplitude) * (1.0 / slope - 1.0) + 2.0) / std::max(1.0, quality);
      const auto term = 2.0 * std::sqrt(amplitude) * shelfAlpha;
      nextB0 = amplitude * ((amplitude + 1.0) - (amplitude - 1.0) * cosine + term);
      nextB1 = 2.0 * amplitude * ((amplitude - 1.0) - (amplitude + 1.0) * cosine);
      nextB2 = amplitude * ((amplitude + 1.0) - (amplitude - 1.0) * cosine - term);
      nextA0 = (amplitude + 1.0) + (amplitude - 1.0) * cosine + term;
      nextA1 = -2.0 * ((amplitude - 1.0) + (amplitude + 1.0) * cosine);
      nextA2 = (amplitude + 1.0) + (amplitude - 1.0) * cosine - term;
      break;
    }
    case EqBandType::highShelf: {
      const auto slope = std::clamp(quality, 0.1, 1.0);
      const auto shelfAlpha = sine * 0.5 *
                              std::sqrt((amplitude + 1.0 / amplitude) * (1.0 / slope - 1.0) + 2.0) / std::max(1.0, quality);
      const auto term = 2.0 * std::sqrt(amplitude) * shelfAlpha;
      nextB0 = amplitude * ((amplitude + 1.0) + (amplitude - 1.0) * cosine + term);
      nextB1 = -2.0 * amplitude * ((amplitude - 1.0) + (amplitude + 1.0) * cosine);
      nextB2 = amplitude * ((amplitude + 1.0) + (amplitude - 1.0) * cosine - term);
      nextA0 = (amplitude + 1.0) - (amplitude - 1.0) * cosine + term;
      nextA1 = 2.0 * ((amplitude - 1.0) - (amplitude + 1.0) * cosine);
      nextA2 = (amplitude + 1.0) - (amplitude - 1.0) * cosine - term;
      break;
    }
  }

  targetEnabled = config.enabled;
  targetB0 = targetEnabled ? static_cast<float>(nextB0 / nextA0) : 1.0f;
  targetB1 = targetEnabled ? static_cast<float>(nextB1 / nextA0) : 0.0f;
  targetB2 = targetEnabled ? static_cast<float>(nextB2 / nextA0) : 0.0f;
  targetA1 = targetEnabled ? static_cast<float>(nextA1 / nextA0) : 0.0f;
  targetA2 = targetEnabled ? static_cast<float>(nextA2 / nextA0) : 0.0f;

  if (!coefficientsInitialized) {
    b0 = targetB0;
    b1 = targetB1;
    b2 = targetB2;
    a1 = targetA1;
    a2 = targetA2;
    enabled = targetEnabled;
    coefficientsInitialized = true;
    smoothingSamplesRemaining = 0;
    return;
  }

  // Ao mover frequência, ganho ou Q, interpolar os coeficientes evita zipper
  // noise. Trinta milissegundos mantêm a resposta imediata, mas suavizam
  // também movimentos rápidos e sucessivos do ponto na tela.
  if (!enabled && targetEnabled) {
    enabled = true;
    b0 = 1.0f;
    b1 = b2 = a1 = a2 = 0.0f;
    reset();
  }
  if (!enabled && !targetEnabled) {
    b0 = targetB0;
    b1 = targetB1;
    b2 = targetB2;
    a1 = targetA1;
    a2 = targetA2;
    smoothingSamplesRemaining = 0;
    return;
  }
  smoothingSamplesRemaining = std::max<std::uint32_t>(
      1, static_cast<std::uint32_t>(sampleRate * 0.030));
  const auto divisor = static_cast<float>(smoothingSamplesRemaining);
  stepB0 = (targetB0 - b0) / divisor;
  stepB1 = (targetB1 - b1) / divisor;
  stepB2 = (targetB2 - b2) / divisor;
  stepA1 = (targetA1 - a1) / divisor;
  stepA2 = (targetA2 - a2) / divisor;
}

void ModuleEffects::Biquad::reset() noexcept {
  z1Left = z2Left = z1Right = z2Right = 0.0f;
}

void ModuleEffects::Biquad::process(float& left, float& right) noexcept {
  if (!enabled) return;
  advanceCoefficients();
  if (!enabled) return;
  const auto outputLeft = b0 * left + z1Left;
  z1Left = b1 * left - a1 * outputLeft + z2Left;
  z2Left = b2 * left - a2 * outputLeft;
  left = outputLeft;

  const auto outputRight = b0 * right + z1Right;
  z1Right = b1 * right - a1 * outputRight + z2Right;
  z2Right = b2 * right - a2 * outputRight;
  right = outputRight;
}

void ModuleEffects::Biquad::advanceCoefficients() noexcept {
  if (smoothingSamplesRemaining == 0) return;
  b0 += stepB0;
  b1 += stepB1;
  b2 += stepB2;
  a1 += stepA1;
  a2 += stepA2;
  if (--smoothingSamplesRemaining > 0) return;
  b0 = targetB0;
  b1 = targetB1;
  b2 = targetB2;
  a1 = targetA1;
  a2 = targetA2;
  if (!targetEnabled) {
    enabled = false;
    reset();
  }
}

void ModuleEffects::Equalizer::configure(const EqConfig& config, double sampleRate) noexcept {
  enabled = config.enabled;
  for (std::size_t bandIndex = 0; bandIndex < bands.size(); ++bandIndex) {
    const auto& bandConfig = config.bands[bandIndex];
    const auto cut = bandConfig.type == EqBandType::lowCut || bandConfig.type == EqBandType::highCut;
    const auto activeStages = cut
                                  ? std::clamp<std::size_t>(bandConfig.cutStages, 1, maximumCutStages)
                                  : std::size_t{1};
    const auto filterOrder = activeStages * 2;
    for (std::size_t stageIndex = 0; stageIndex < maximumCutStages; ++stageIndex) {
      auto stageConfig = bandConfig;
      stageConfig.enabled = bandConfig.enabled && stageIndex < activeStages;
      if (cut && stageConfig.enabled) {
        const auto poleAngle = kPi * static_cast<double>(2 * stageIndex + 1) /
                               static_cast<double>(filterOrder * 2);
        stageConfig.quality = static_cast<float>(1.0 / (2.0 * std::cos(poleAngle)));
        // Vary one pole pair so a resonant cut keeps its selected roll-off.
        if (stageIndex == 0) stageConfig.quality *= bandConfig.quality / 0.7071f;
      }
      bands[bandIndex][stageIndex].configure(stageConfig, sampleRate);
    }
  }
}

void ModuleEffects::Equalizer::reset() noexcept {
  for (auto& band : bands) {
    for (auto& stage : band) stage.reset();
  }
}

void ModuleEffects::Equalizer::process(float* left, float* right, std::size_t frames) noexcept {
  if (!enabled) return;
  for (std::size_t frame = 0; frame < frames; ++frame) {
    for (auto& band : bands) {
      for (auto& stage : band) stage.process(left[frame], right[frame]);
    }
  }
}

void ModuleEffects::Compressor::configure(CompressorConfig next, double nextSampleRate) noexcept {
  next.normalize();
  const bool starting = !config.enabled;
  config = next;
  sampleRate = nextSampleRate;
  attackCoefficient = std::exp(-1.0f / (0.001f * config.attackMs * static_cast<float>(sampleRate)));
  releaseCoefficient = std::exp(-1.0f / (0.001f * config.releaseMs * static_cast<float>(sampleRate)));
  outputGain = decibelsToLinear(config.outputGainDb);
  thresholdLinear = decibelsToLinear(config.thresholdDb);
  controlSmoothing = 1.0f - std::exp(-1.0f / (0.010f * static_cast<float>(sampleRate)));
  if (starting) {
    currentOutputGain = outputGain;
    currentMix = config.mix;
    currentThresholdDb = config.thresholdDb;
    currentSlope = 1.0f / config.ratio - 1.0f;
  }
}

void ModuleEffects::Compressor::reset() noexcept {
  envelope = 0.0f;
}

void ModuleEffects::Compressor::process(float* left, float* right, std::size_t frames) noexcept {
  if (!config.enabled) return;
  for (std::size_t frame = 0; frame < frames; ++frame) {
    const auto dryLeft = left[frame];
    const auto dryRight = right[frame];
    const auto detector = std::max(std::abs(dryLeft), std::abs(dryRight));
    const auto coefficient = detector > envelope ? attackCoefficient : releaseCoefficient;
    envelope = coefficient * envelope + (1.0f - coefficient) * detector;

    // Abaixo do threshold a redução é 0 dB: o ganho é só o de saída, sem
    // log10/pow por amostra durante a maior parte do tempo.
    currentOutputGain += (outputGain - currentOutputGain) * controlSmoothing;
    currentMix += (config.mix - currentMix) * controlSmoothing;
    currentThresholdDb += (config.thresholdDb - currentThresholdDb) * controlSmoothing;
    currentSlope += (1.0f / config.ratio - 1.0f - currentSlope) * controlSmoothing;
    auto compressedGain = currentOutputGain;
    if (envelope > thresholdLinear || std::abs(currentThresholdDb - config.thresholdDb) > 0.001f) {
      const auto levelDb = 20.0f * std::log10(std::max(envelope, 0.00000001f));
      const auto aboveThreshold = std::max(0.0f, levelDb - currentThresholdDb);
      const auto reductionDb = aboveThreshold * currentSlope;
      compressedGain = decibelsToLinear(reductionDb) * currentOutputGain;
    }
    const auto wetLeft = dryLeft * compressedGain;
    const auto wetRight = dryRight * compressedGain;
    left[frame] = dryLeft + (wetLeft - dryLeft) * currentMix;
    right[frame] = dryRight + (wetRight - dryRight) * currentMix;
  }
}

std::size_t ModuleEffects::StereoDelay::capacity() const noexcept {
  return static_cast<std::size_t>(std::ceil(sampleRate * 4.0)) + 2;
}

void ModuleEffects::StereoDelay::prepare(double nextSampleRate) {
  // Controle, antes do áudio: uma linha feita para outra taxa não serve mais.
  lines.store(nullptr, std::memory_order_release);
  ownedLines.reset();
  sampleRate = nextSampleRate;
  writeIndex = 0;
  freshSamples = 0;
  currentDelaySamples = targetDelaySamples();
  if (config.enabled) (void)prepareLines();
}

bool ModuleEffects::StereoDelay::prepareLines() noexcept {
  if (lines.load(std::memory_order_acquire) != nullptr) return true;
  try {
    std::scoped_lock lock(preparation);
    if (lines.load(std::memory_order_relaxed) != nullptr) return true;
    auto created = std::make_unique<Lines>();
    created->left.assign(capacity(), 0.0f);
    created->right.assign(capacity(), 0.0f);
    ownedLines = std::move(created);
    lines.store(ownedLines.get(), std::memory_order_release);
    return true;
  } catch (...) {
    // Sem memória o Delay fica seco; o resto do módulo continua tocando.
    return false;
  }
}

void ModuleEffects::StereoDelay::configure(DelayConfig next, float nextTempoBpm) noexcept {
  next.normalize();
  const auto wasEnabled = config.enabled;
  config = next;
  setTempo(nextTempoBpm);
  if (!wasEnabled && config.enabled) {
    currentMix = config.mix;
    currentFeedback = config.feedback;
    currentDelaySamples = targetDelaySamples();
    // O que ficou na linha é de quando o Delay estava ligado antes.
    freshSamples = 0;
  }
}

void ModuleEffects::StereoDelay::setTempo(float nextTempoBpm) noexcept {
  tempoBpm = std::clamp(nextTempoBpm, 60.0f, 300.0f);
}

void ModuleEffects::StereoDelay::reset() noexcept {
  writeIndex = 0;
  freshSamples = 0;
  currentDelaySamples = targetDelaySamples();
}

void ModuleEffects::StereoDelay::process(float* left, float* right, std::size_t frames) noexcept {
  auto* active = config.enabled ? lines.load(std::memory_order_acquire) : nullptr;
  if (active == nullptr || active->left.empty()) return;
  auto& leftBuffer = active->left;
  auto& rightBuffer = active->right;
  const auto target = targetDelaySamples();
  const auto smoothing = 1.0f - std::exp(-1.0f / (0.020f * static_cast<float>(sampleRate)));
  const auto capacity = leftBuffer.size();

  for (std::size_t frame = 0; frame < frames; ++frame) {
    currentDelaySamples += (target - currentDelaySamples) * smoothing;
    auto readPosition = static_cast<float>(writeIndex) - currentDelaySamples;
    while (readPosition < 0.0f) readPosition += static_cast<float>(capacity);
    const auto first = static_cast<std::size_t>(readPosition) % capacity;
    const auto second = (first + 1) % capacity;
    const auto fraction = readPosition - std::floor(readPosition);
    auto firstLeft = leftBuffer[first];
    auto firstRight = rightBuffer[first];
    auto secondLeft = leftBuffer[second];
    auto secondRight = rightBuffer[second];
    if (freshSamples < capacity) {
      // Escrito antes do (re)começo vale silêncio, exatamente como se a
      // linha tivesse sido zerada. writeIndex ainda guarda a amostra mais
      // velha (idade = capacidade): ela é sobrescrita logo abaixo.
      const auto age = [&](std::size_t index) {
        const auto value = (writeIndex + capacity - index) % capacity;
        return value == 0 ? capacity : value;
      };
      if (age(first) > freshSamples) firstLeft = firstRight = 0.0f;
      if (age(second) > freshSamples) secondLeft = secondRight = 0.0f;
    }
    const auto delayedLeft = firstLeft + (secondLeft - firstLeft) * fraction;
    const auto delayedRight = firstRight + (secondRight - firstRight) * fraction;
    const auto dryLeft = left[frame];
    const auto dryRight = right[frame];

    currentFeedback += (config.feedback - currentFeedback) * smoothing;
    currentMix += (config.mix - currentMix) * smoothing;
    leftBuffer[writeIndex] = dryLeft + delayedLeft * currentFeedback;
    rightBuffer[writeIndex] = dryRight + delayedRight * currentFeedback;
    left[frame] = dryLeft + (delayedLeft - dryLeft) * currentMix;
    right[frame] = dryRight + (delayedRight - dryRight) * currentMix;
    writeIndex = (writeIndex + 1) % capacity;
    if (freshSamples < capacity) ++freshSamples;
  }
}

float ModuleEffects::StereoDelay::targetDelaySamples() const noexcept {
  // The division always applies to one beat (1/4): the BPM beat with Sync, or
  // the knob milliseconds without it (500 ms at 1/8 = 250 ms).
  const auto beatMs = config.sync ? 60000.0f / tempoBpm : config.delayMs;
  const auto milliseconds = beatMs * config.beatMultiplier;
  const auto samples = milliseconds * 0.001f * static_cast<float>(sampleRate);
  const auto maximum = static_cast<float>(capacity() - 2);
  return std::clamp(samples, 1.0f, maximum);
}

void ModuleEffects::Reverb::prepare(double nextSampleRate) {
  // Controle, antes do áudio: perfis feitos para outra taxa não servem mais.
  activePair = nullptr;
  playing.store(nullptr);
  acquiring.store(nullptr);
  retiredConvolvers.clear();
  for (std::size_t impulse = 0; impulse < convolvers.size(); ++impulse) {
    convolvers[impulse].store(nullptr, std::memory_order_release);
    ownedConvolvers[impulse].reset();
  }
  sampleRate = nextSampleRate;
  currentMix = config.mix;
  currentLowCutHz = config.lowCutHz;
  lowCutState = {};
  updateLowCut(0);
  // Atraso máximo do Mod mais a folga da interpolação.
  for (auto& buffer : modBuffers) {
    buffer.assign(static_cast<std::size_t>(std::ceil(sampleRate * kShimmerModSeconds * 2.0)) + 4, 0.0f);
  }
  resetModulation();
  activeImpulse = kNoImpulse;
  // Decodifica os IRs embutidos (uma vez por processo e taxa) já aqui, fora do
  // caminho de ligar o Reverb durante a apresentação.
  (void)impulseBank(sampleRate);
  if (config.enabled) (void)prepareImpulse(config.impulse, config.tail);
}

bool ModuleEffects::Reverb::prepareImpulse(std::uint8_t impulse, float tail) noexcept {
  if (!std::isfinite(tail)) return false;
  tail = std::clamp(tail, 0.1f, 1.0f);
  impulse = std::min<std::uint8_t>(impulse, ReverbConfig::kImpulseCount - 1);
  try {
    std::scoped_lock lock(preparation);
    const auto collect = [&] {
      retiredConvolvers.erase(std::remove_if(retiredConvolvers.begin(), retiredConvolvers.end(),
          // Scan source before destination: audio promotes acquiring -> playing.
          [&](const auto& pair) { return pair.get() != acquiring.load() && pair.get() != playing.load(); }),
          retiredConvolvers.end());
    };
    collect();
    if (ownedConvolvers[impulse] && ownedConvolvers[impulse]->tail == tail) return true;
    const auto bank = impulseBank(sampleRate);
    const auto& source = (*bank)[impulse];
    if (source.left.empty() || source.right.empty()) return false;
    // Shorten the real IR, preserving its attack and stereo image. The whole
    // retained tail fades with a raised cosine (flat at the attack, zero at the
    // chosen Time), so the cauda já vem descendo e não some num fade rápido no
    // fim. No resampling, pitch change or output-only gate; 100% is the exact original IR.
    StereoImpulse shaped;
    const StereoImpulse* response = &source;
    if (tail < 1.0f) {
      const auto count = std::min(source.left.size(),
          std::max<std::size_t>(2, static_cast<std::size_t>(source.left.size() * tail)));
      shaped.left.assign(source.left.begin(), source.left.begin() + count);
      shaped.right.assign(source.right.begin(), source.right.begin() + count);
      // Só os primeiros ~5 ms (o ataque) ficam inteiros; dali até o Time é tudo descida.
      const auto fadeStart = std::min<std::size_t>(256, count / 4);
      for (std::size_t i = fadeStart; i < count; ++i) {
        const auto phase = static_cast<double>(i - fadeStart) / std::max<std::size_t>(1, count - 1 - fadeStart);
        const auto gain = static_cast<float>(0.5 + 0.5 * std::cos(kPi * phase));
        shaped.left[i] *= gain;
        shaped.right[i] *= gain;
      }
      response = &shaped;
    }
    auto pair = std::make_unique<ConvolutionPair>();
    pair->tail = tail;
    constexpr std::size_t headBlockSize = 128;
    constexpr std::size_t tailBlockSize = 4096;
    const auto leftReady = pair->left.init(
        headBlockSize, tailBlockSize, response->left.data(), response->left.size());
    const auto rightReady = pair->right.init(
        headBlockSize, tailBlockSize, response->right.data(), response->right.size());
    pair->ready = leftReady && rightReady;
    if (!pair->ready) return false;
    // Reserve before publication so allocation failure leaves the old IR intact.
    retiredConvolvers.reserve(retiredConvolvers.size() + 1);
    auto previous = std::move(ownedConvolvers[impulse]);
    ownedConvolvers[impulse] = std::move(pair);
    convolvers[impulse].store(ownedConvolvers[impulse].get());
    if (previous) retiredConvolvers.push_back(std::move(previous));
    collect();
    return true;
  } catch (...) {
    // Sem memória o Reverb fica seco; o resto do módulo continua tocando.
    return false;
  }
}

void ModuleEffects::Reverb::configure(ReverbConfig next) noexcept {
  next.normalize();
  if (!next.enabled) {
    activeImpulse = kNoImpulse;
    activePair = nullptr;
    playing.store(nullptr);
  }
  config = next;
}

void ModuleEffects::Reverb::reset() noexcept {
  // O próximo bloco limpa o perfil que for tocar; os outros são limpos quando
  // forem escolhidos de novo.
  activeImpulse = kNoImpulse;
  activePair = nullptr;
  playing.store(nullptr);
  currentMix = config.mix;
  currentLowCutHz = config.lowCutHz;
  lowCutState = {};
  updateLowCut(0);
  resetModulation();
}

void ModuleEffects::Reverb::resetModulation() noexcept {
  for (auto& buffer : modBuffers) std::fill(buffer.begin(), buffer.end(), 0.0f);
  modWriteIndex = 0;
  currentModDepth = config.mod;
}

void ModuleEffects::Reverb::modulate(std::size_t frames) noexcept {
  const auto capacity = modBuffers[0].size();
  if (capacity == 0) return;
  // Mexer no knob muda o atraso; a rampa lenta evita um salto de afinação.
  const auto smoothing = 1.0f - std::exp(-1.0f / (0.250f * static_cast<float>(sampleRate)));
  const auto sweep = static_cast<float>(sampleRate * kShimmerModSeconds);
  const auto slowStep = kShimmerModSlowHz / sampleRate, fastStep = kShimmerModFastHz / sampleRate;
  for (std::size_t frame = 0; frame < frames; ++frame) {
    currentModDepth += (config.mod - currentModDepth) * smoothing;
    if (std::abs(config.mod - currentModDepth) < 1.0e-5f) currentModDepth = config.mod;
    float* const wet[2] = {wetLeft.data() + frame, wetRight.data() + frame};
    for (std::size_t channel = 0; channel < 2; ++channel) {
      auto& line = modBuffers[channel];
      line[modWriteIndex] = *wet[channel];
      if (currentModDepth <= 0.0f) continue;
      const auto offset = channel == 0 ? 0.0 : 0.25;
      const auto lfo = static_cast<float>(0.7 * std::sin(2.0 * kPi * (modSlowPhase + offset)) +
          0.3 * std::sin(2.0 * kPi * (modFastPhase + offset)));
      const auto delay = sweep * currentModDepth * (1.0f + lfo);
      const auto whole = static_cast<std::size_t>(delay);
      const auto fraction = delay - static_cast<float>(whole);
      const auto at = [&](std::size_t age) { return line[(modWriteIndex + capacity - age) % capacity]; };
      const auto b = at(whole), c = at(whole + 1);
      if (whole == 0) {
        *wet[channel] = b + (c - b) * fraction;
        continue;
      }
      // Hermite de 4 pontos: a interpolação linear escureceria o brilho do
      // Shimmer conforme o atraso passa entre duas amostras.
      const auto a = at(whole - 1), d = at(whole + 2);
      const auto c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * d;
      const auto c3 = 0.5f * (d - a) + 1.5f * (b - c);
      *wet[channel] = ((c3 * fraction + c2) * fraction + c1) * fraction + b;
    }
    modWriteIndex = modWriteIndex + 1 == capacity ? 0 : modWriteIndex + 1;
    modSlowPhase += slowStep;
    if (modSlowPhase >= 1.0) modSlowPhase -= 1.0;
    modFastPhase += fastStep;
    if (modFastPhase >= 1.0) modFastPhase -= 1.0;
  }
}

void ModuleEffects::Reverb::updateLowCut(std::size_t frames) noexcept {
  const auto target = config.lowCutHz;
  if (frames == 0) currentLowCutHz = target;
  else {
    // Rampa de ~30 ms em escala logarítmica, aplicada a cada bloco.
    const auto smoothing = 1.0f - std::exp(-static_cast<float>(frames) / (0.030f * static_cast<float>(sampleRate)));
    currentLowCutHz = std::exp(std::log(currentLowCutHz) + (std::log(target) - std::log(currentLowCutHz)) * smoothing);
    if (std::abs(currentLowCutHz - target) < 0.01f) currentLowCutHz = target;
  }
  const auto nyquistSafe = static_cast<float>(sampleRate) * 0.45f;
  const auto hz = std::clamp(currentLowCutHz, ReverbConfig::kLowCutMinHz, nyquistSafe);
  const auto omega = 2.0f * static_cast<float>(kPi) * hz / static_cast<float>(sampleRate);
  const auto cosine = std::cos(omega), alpha = std::sin(omega) / (2.0f * 0.70710678f);
  const auto a0 = 1.0f + alpha;
  lowCutCoefficients = {{(1.0f + cosine) * 0.5f / a0, -(1.0f + cosine) / a0, (1.0f + cosine) * 0.5f / a0,
                         -2.0f * cosine / a0, (1.0f - alpha) / a0}};
}

void ModuleEffects::Reverb::process(float* left, float* right, std::size_t frames) noexcept {
  if (!config.enabled) return;
  const auto impulse = std::min<std::uint8_t>(config.impulse, ReverbConfig::kImpulseCount - 1);
  auto* candidate = convolvers[impulse].load();
  acquiring.store(candidate);
  // A single bounded acquisition attempt. If the worker publishes meanwhile,
  // keep rendering the pinned old IR; retry next callback, never spin or lock.
  if (candidate == convolvers[impulse].load() && candidate != nullptr &&
      candidate->ready && candidate->tail == config.tail && candidate != activePair) {
    activePair = candidate;
    playing.store(activePair);
    activePair->left.clearHistory();
    activePair->right.clearHistory();
    activeImpulse = impulse;
    resetModulation();
  }
  acquiring.store(nullptr);
  auto* pair = activePair;
  if (pair == nullptr) return;
  const bool lowCut = config.lowCutHz > ReverbConfig::kLowCutMinHz + 0.5f ||
      currentLowCutHz > ReverbConfig::kLowCutMinHz + 0.5f;
  // Mix como send: até 50% o som original fica inteiro e só entra reverb; de
  // 50% para cima o original é que vai embora, até sobrar só o processado.
  // A rampa é calculada por amostra: movimentos contínuos do knob não trocam
  // dry/wet em degraus no começo de cada callback.
  const auto mixSmoothing = 1.0f - std::exp(
      -1.0f / (0.030f * static_cast<float>(sampleRate)));
  for (std::size_t offset = 0; offset < frames;) {
    const auto count = std::min<std::size_t>(wetLeft.size(), frames - offset);
    pair->left.process(left + offset, wetLeft.data(), count);
    pair->right.process(right + offset, wetRight.data(), count);
    if (lowCut) {
      updateLowCut(count);
      const auto& c = lowCutCoefficients;
      for (std::size_t channel = 0; channel < 2; ++channel) {
        auto* wet = channel == 0 ? wetLeft.data() : wetRight.data();
        auto& s = lowCutState[channel]; // x1, x2, y1, y2
        for (std::size_t frame = 0; frame < count; ++frame) {
          const auto x = wet[frame];
          auto y = c[0] * x + c[1] * s[0] + c[2] * s[1] - c[3] * s[2] - c[4] * s[3];
          if (!std::isfinite(y) || std::abs(y) < 1.0e-20f) y = 0.0f;
          s[1] = s[0]; s[0] = x; s[3] = s[2]; s[2] = y;
          wet[frame] = y;
        }
      }
    } else if (lowCutState[0][2] != 0.0f || lowCutState[1][2] != 0.0f) {
      lowCutState = {};
    }
    if (activeImpulse == ReverbConfig::kShimmerImpulse) modulate(count);
    for (std::size_t frame = 0; frame < count; ++frame) {
      currentMix += (config.mix - currentMix) * mixSmoothing;
      const auto dryGain = currentMix <= 0.5f ? 1.0f : 1.0f - (currentMix - 0.5f) * 2.0f;
      const auto wetGain = currentMix <= 0.5f ? currentMix * 2.0f : 1.0f;
      left[offset + frame] = left[offset + frame] * dryGain + wetLeft[frame] * wetGain;
      right[offset + frame] = right[offset + frame] * dryGain + wetRight[frame] * wetGain;
    }
    offset += count;
  }
}

void ModuleEffects::Cabinet::prepare(double nextSampleRate) {
  sampleRate = nextSampleRate;
  const auto bank = impulseBank(sampleRate);
  for (std::size_t index = 0; index < convolvers.size(); ++index) {
    const auto& source = (*bank)[index + kReverbImpulses];
    if (source.left.empty() || source.right.empty()) continue;
    constexpr std::size_t headBlockSize = 64;
    constexpr std::size_t tailBlockSize = 2048;
    const auto leftReady = convolvers[index].left.init(
        headBlockSize, tailBlockSize, source.left.data(), source.left.size());
    const auto rightReady = convolvers[index].right.init(
        headBlockSize, tailBlockSize, source.right.data(), source.right.size());
    convolvers[index].ready = leftReady && rightReady;
    if (!convolvers[index].ready) continue;
    // Ganho fixo: iguala a energia de um acorde de órgão (Dó maior com
    // 16', 5 1/3', 8', 4', 2 2/3' e 2') antes e depois do IR.
    const auto length = source.left.size() + static_cast<std::size_t>(sampleRate * 0.5);
    const auto measureFrom = source.left.size();
    std::vector<float> input(length), output(length);
    constexpr std::array<int, 6> notes{48, 55, 60, 64, 67, 72};
    constexpr std::array<double, 6> footages{0.5, 1.5, 1.0, 2.0, 3.0, 4.0};
    constexpr std::array<double, 6> levels{1.0, 1.0, 1.0, 0.5, 0.5, 0.5};
    for (std::size_t frame = 0; frame < length; ++frame) {
      double value = 0.0;
      for (const auto note : notes) {
        const auto frequency = 440.0 * std::pow(2.0, (note - 69) / 12.0);
        for (std::size_t harmonic = 0; harmonic < footages.size(); ++harmonic) {
          const auto hz = frequency * footages[harmonic];
          if (hz >= sampleRate * 0.45) continue;
          value += 0.02 * levels[harmonic] *
              std::sin(2.0 * kPi * hz * static_cast<double>(frame) / sampleRate + harmonic + note);
        }
      }
      input[frame] = static_cast<float>(value);
    }
    double dryEnergy = 0.0, wetEnergy = 0.0;
    for (auto* convolver : {&convolvers[index].left, &convolvers[index].right}) {
      for (std::size_t offset = 0; offset < length; offset += 256) {
        const auto count = std::min<std::size_t>(256, length - offset);
        convolver->process(input.data() + offset, output.data() + offset, count);
      }
      for (std::size_t frame = measureFrom; frame < length; ++frame) {
        dryEnergy += static_cast<double>(input[frame]) * input[frame];
        wetEnergy += static_cast<double>(output[frame]) * output[frame];
      }
      convolver->clearHistory();
    }
    if (dryEnergy > 1.0e-12 && wetEnergy > 1.0e-12)
      loudnessGain[index] = std::clamp(static_cast<float>(std::sqrt(dryEnergy / wetEnergy)), 0.25f, 8.0f);
  }
  fadeFrames = std::max<std::size_t>(1, static_cast<std::size_t>(sampleRate * 0.3));
}

void ModuleEffects::Cabinet::reset() noexcept {
  for (auto& pair : convolvers) {
    if (!pair.ready) continue;
    pair.left.clearHistory();
    pair.right.clearHistory();
  }
  activeImpulse = 0;
  wasEnabled = false;
  fadeRemaining = 0;
}

void ModuleEffects::Cabinet::process(
    float* left, float* right, std::size_t frames, bool enabled, bool rotaryOn) noexcept {
  const auto selected = rotaryOn ? std::size_t{1} : std::size_t{0};
  if (!enabled) {
    wasEnabled = false;
    fadeRemaining = 0;
    return;
  }
  if (!convolvers[selected].ready) return;
  if (!wasEnabled) {
    convolvers[selected].left.clearHistory();
    convolvers[selected].right.clearHistory();
    activeImpulse = selected;
    wasEnabled = true;
    fadeRemaining = 0;
  } else if (selected != activeImpulse) {
    // O IR que entra começa do zero; o que sai continua soando e some em
    // crossfade, então a troca não estala nem corta a cauda.
    convolvers[selected].left.clearHistory();
    convolvers[selected].right.clearHistory();
    activeImpulse = selected;
    fadeRemaining = fadeFrames;
  }
  const auto active = activeImpulse;
  const auto previous = 1 - active;
  const auto activeGain = loudnessGain[active];
  const auto previousGain = loudnessGain[previous];
  for (std::size_t offset = 0; offset < frames;) {
    const auto count = std::min<std::size_t>(wetLeft[0].size(), frames - offset);
    const bool fading = fadeRemaining > 0 && convolvers[previous].ready;
    convolvers[active].left.process(left + offset, wetLeft[active].data(), count);
    convolvers[active].right.process(right + offset, wetRight[active].data(), count);
    if (fading) {
      convolvers[previous].left.process(left + offset, wetLeft[previous].data(), count);
      convolvers[previous].right.process(right + offset, wetRight[previous].data(), count);
    }
    for (std::size_t frame = 0; frame < count; ++frame) {
      auto outLeft = wetLeft[active][frame] * activeGain;
      auto outRight = wetRight[active][frame] * activeGain;
      if (fading) {
        const auto old = fadeRemaining > frame
            ? static_cast<float>(fadeRemaining - frame) / static_cast<float>(fadeFrames) : 0.0f;
        outLeft += (wetLeft[previous][frame] * previousGain - outLeft) * old;
        outRight += (wetRight[previous][frame] * previousGain - outRight) * old;
      }
      left[offset + frame] = outLeft;
      right[offset + frame] = outRight;
    }
    if (fading) fadeRemaining -= std::min(count, fadeRemaining);
    offset += count;
  }
}

} // namespace hook_keys
