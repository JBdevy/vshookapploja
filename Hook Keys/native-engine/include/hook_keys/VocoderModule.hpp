#pragma once

#include "CatSynthModule.hpp"
#include "EngineTypes.hpp"

#include <vector>

namespace hook_keys {

struct VocoderSettings final {
  // `library`: o timbre SF2 do módulo é a onda (ele recebe as notas; o Vocoder só o molda).
  // De `classic` em diante são os timbres prontos do Vocoder. A ordem vai salva nos presets.
  enum Carrier : std::uint8_t { saw, pulse, synth, library, classic, choir, strings, electro,
                                talkBox, robot, deep, crystal, whisper, vintage, carrierCount };
  std::uint8_t bands = 32;      // 16 ou 32
  std::uint8_t carrier = classic;
  CatSynthSettings synthPatch{}; // só no carrier `synth`
  float voiceGainDb = 0.0f;     // -24..+24
  float formant = 0.0f;         // -12..+12 semitons
  float attackMs = 4.0f;        // 1..100
  float releaseMs = 28.0f;      // 5..1000
  float consonants = 0.5f;      // 0..1
  float mix = 1.0f;             // 0 = só a voz, 1 = só o Vocoder
  float ensemble = 0.6f;        // 0..1, coro estéreo na onda
  float gateDb = -52.0f;        // -80 = desligado
  void normalize() noexcept {
    const auto keep = [](float value, float low, float high, float fallback) {
      return std::isfinite(value) ? std::clamp(value, low, high) : fallback;
    };
    bands = bands <= 16 ? 16 : 32;
    if (carrier >= carrierCount) carrier = classic;
    voiceGainDb = keep(voiceGainDb, -24, 24, 0);
    formant = keep(formant, -12, 12, 0);
    attackMs = keep(attackMs, 1, 100, 4);
    releaseMs = keep(releaseMs, 5, 1000, 28);
    consonants = keep(consonants, 0, 1, .5f);
    mix = keep(mix, 0, 1, 1);
    ensemble = keep(ensemble, 0, 1, .6f);
    gateDb = keep(gateDb, -80, 0, -52);
  }
};

// Vocoder de canais: a voz é dividida em bandas, o volume de cada banda abre a mesma
// banda do sintetizador tocado no teclado. Entra no lugar do SF2 do módulo, antes dos
// efeitos e do fader dele, e recebe as notas, o pedal e as rodas do módulo. Com a onda
// `library` o SF2 continua tocando as notas e o som dele é que é moldado pela voz.
class VocoderModule final : public ModuleSynth {
public:
  static constexpr unsigned kMaximumBands = 32;

  VocoderModule(double rate, std::size_t maximumFrames)
      : rate_(float(std::clamp(rate, 8000.0, 384000.0))), carrier_(rate),
        left_(std::max<std::size_t>(maximumFrames, 16)), right_(left_.size()),
        chorus_(std::size_t(rate_ * .04f) + 4) {
    settings_.normalize();
    updateBands();
    updateTimes();
  }

  // Controle.
  void configure(VocoderSettings settings) noexcept { settings.normalize(); changes_.publish(settings); }
  void setEnvelope(float attackMs, float holdMs, float decayMs, float releaseMs, float sustainDb) noexcept {
    envelopeChanges_.publish({attackMs, holdMs, decayMs, releaseMs, sustainDb});
  }
  void activate() noexcept { silence_.store(true); retired_.store(false); }
  void retire() noexcept { retired_.store(true); }
  // Volume atual das bandas (0..1, já com o Formant) e pico da voz, para a tela.
  unsigned consumeLevels(float* bands, unsigned count, float& voicePeak, bool& gateOpen) noexcept {
    const unsigned used = publishedBands_.load(std::memory_order_relaxed);
    for (unsigned b = 0; b < count; ++b)
      bands[b] = b < used ? bandPeaks_[b].exchange(0.0f, std::memory_order_relaxed) : 0.0f;
    voicePeak = voicePeak_.exchange(0.0f, std::memory_order_relaxed);
    gateOpen = gateOpen_.load(std::memory_order_relaxed);
    return used;
  }

  // Áudio.
  // A voz do bloco inteiro do motor: as fatias do renderAdd andam por ela.
  void setVoice(const float* voice, std::size_t frames) noexcept { voice_ = voice; voiceFrames_ = frames; voiceIndex_ = 0; }
  [[nodiscard]] bool silentAfterRetire() const noexcept { return retired_.load() && output_ <= 0.0f; }
  bool receivesNotes() const noexcept override {
    return !retired_.load(std::memory_order_relaxed) && settings_.carrier != VocoderSettings::library;
  }
  bool replacesSound() const noexcept override { return output_ > 0.0f; }
  void followModuleConfig(const ModuleConfig& config) noexcept override {
    // ON/OFF do módulo: nos outros sons ele só fecha as notas; aqui corta também o áudio,
    // porque a voz continua entrando com uma nota presa ou com o Mix abaixo de 100%.
    moduleOn_ = config.enabled;
    const float cutoff = config.effects.cutoff.enabled ? config.effects.cutoff.frequencyHz : 20000.0f;
    if (config.mono != mono_ || cutoff != cutoffHz_ || config.tuningSemitones != tuning_) {
      mono_ = config.mono; cutoffHz_ = cutoff; tuning_ = config.tuningSemitones;
      patchDirty_ = true;
    }
    velocityDepth_ = config.noVelocitySensitivity ? 0.0f : config.velocityAmpDepth;
    velocityCurve_ = config.ampVelocityCurve;
    velocityInputs_ = config.ampVelocityInputs;
  }
  void beginBlock() noexcept override {
    VocoderSettings next;
    if (changes_.consume(next)) {
      const bool bandsChanged = next.bands != settings_.bands;
      if (next.carrier != settings_.carrier) {
        // Troca de onda: as notas da onda anterior não ficam presas e a nova entra em 20 ms.
        if (next.carrier == VocoderSettings::library || settings_.carrier == VocoderSettings::library) carrier_.allNotesOff();
        entrance_ = 0.0f;
      }
      settings_ = next;
      if (bandsChanged) updateBands();
      updateTimes();
      patchDirty_ = true;
    }
    if (envelopeChanges_.consume(envelope_)) { envelopeSet_ = true; patchDirty_ = true; }
    if (patchDirty_) { patchDirty_ = false; updatePatch(); }
    if (silence_.exchange(false)) { carrier_.allNotesOff(); clearState(); }
    carrier_.beginBlock();
  }
  void noteOn(std::uint8_t key, std::uint8_t velocity) noexcept override {
    const float mapped = mapVelocityCurve(float(velocity), velocityCurve_, velocityInputs_) / 127.0f;
    const float amp = std::pow(std::max(.0001f, mapped), 2.0f * std::clamp(velocityDepth_, 0.0f, 1.0f));
    carrier_.noteOn(key, std::uint8_t(std::clamp(std::lround(amp * 127.0f), 1l, 127l)));
  }
  void noteOff(std::uint8_t key) noexcept override { carrier_.noteOff(key); }
  void stealNote(std::uint8_t key) noexcept override { carrier_.stealNote(key); }
  void controlChange(std::uint8_t cc, std::uint8_t value) noexcept override { carrier_.controlChange(cc, value); }
  void pitchBend(std::uint16_t value) noexcept override { carrier_.pitchBend(value); }
  void allNotesOff() noexcept override { carrier_.allNotesOff(); }
  // Ligado, escuta sempre: as barras da tela mexem com a voz mesmo sem nota tocada.
  bool hasActiveVoices() const noexcept override { return true; }

  void renderAdd(float* left, float* right, std::size_t frames, float gain) noexcept override {
    if (frames > left_.size()) return;
    // A onda: o som do SF2 que já está no módulo, ou o sintetizador próprio.
    if (settings_.carrier == VocoderSettings::library) {
      std::copy_n(left, frames, left_.data());
      std::copy_n(right != nullptr ? right : left, frames, right_.data());
    } else {
      std::fill_n(left_.data(), frames, 0.0f);
      std::fill_n(right_.data(), frames, 0.0f);
      if (carrier_.hasActiveVoices()) carrier_.renderAdd(left_.data(), right_.data(), frames, 1.0f);
    }
    renderEnsemble(frames);
    const unsigned bands = settings_.bands;
    const float voiceGain = std::pow(10.0f, settings_.voiceGainDb / 20.0f);
    const bool gateOff = settings_.gateDb <= -80.0f;
    const float gateOpenAt = std::pow(10.0f, settings_.gateDb / 20.0f), gateCloseAt = gateOpenAt * .6f;
    const float outputTarget = retired_.load(std::memory_order_relaxed) ? 0.0f : 1.0f;
    const float dryTarget = 1.0f - settings_.mix;
    // Formant: cada banda do synth lê o volume de uma banda deslocada da voz.
    std::array<unsigned, kMaximumBands> lower{};
    std::array<float, kMaximumBands> blend{}, inside{};
    const float shift = settings_.formant * bandsPerSemitone_;
    for (unsigned b = 0; b < bands; ++b) {
      const float source = float(b) - shift;
      const float clamped = std::clamp(source, 0.0f, float(bands - 1));
      lower[b] = std::min(unsigned(clamped), bands - 2);
      blend[b] = clamped - float(lower[b]);
      inside[b] = std::clamp(1.0f - std::abs(source - clamped), 0.0f, 1.0f) * bandGain_[b];
    }
    float peak = 0.0f;
    std::array<float, kMaximumBands> peaks{};
    for (std::size_t n = 0; n < frames; ++n) {
      float voice = voice_ != nullptr && voiceIndex_ < voiceFrames_ ? voice_[voiceIndex_++] : 0.0f;
      if (!std::isfinite(voice)) voice = 0.0f;
      peak = std::max(peak, std::abs(voice) * voiceGain);
      // Tira o ronco abaixo de 80 Hz antes do Gate e das bandas.
      const float high = voice - lowState_;
      lowState_ += high * lowCoefficient_;
      voice = high;
      const float magnitude = std::abs(voice) * voiceGain;
      gateLevel_ += (magnitude - gateLevel_) * (magnitude > gateLevel_ ? gateAttack_ : gateRelease_);
      if (gateOff || gateLevel_ >= gateOpenAt) gate_ = true;
      else if (gateLevel_ < gateCloseAt) gate_ = false;
      gateGain_ += ((gate_ ? 1.0f : 0.0f) - gateGain_) * (gate_ ? gateOpenStep_ : gateCloseStep_);
      // Nivelador: cantar baixo ou longe do microfone abre as bandas quase igual a cantar forte.
      // Com o Gate fechado ele fica parado, para o ruído da sala não subir.
      const float square = voice * voice;
      if (gate_) voicePower_ += (square - voicePower_) * (square > voicePower_ ? levelAttack_ : levelRelease_);
      if (controlCountdown_ == 0) { controlCountdown_ = kControlInterval; updateGains(bands); }
      --controlCountdown_;
      levelGain_ += (levelTarget_ - levelGain_) * levelStep_;
      const float dry = voice * gateGain_ * voiceGain;
      voice = dry * levelGain_;
      dryGain_ += (dryTarget - dryGain_) * smoothing_;
      output_ = outputTarget > 0.0f ? std::min(1.0f, output_ + outputStep_) : std::max(0.0f, output_ - outputStep_);
      entrance_ = std::min(1.0f, entrance_ + outputStep_);
      power_ = moduleOn_ ? std::min(1.0f, power_ + outputStep_) : std::max(0.0f, power_ - outputStep_);

      // Voz: duas passa-bandas por banda, retificador e seguidor de volume. O segundo
      // seguidor tira a ondulação do tom da voz, que deixava o som áspero.
      float low = 1.0e-9f, top = 0.0f;
      std::array<float, kMaximumBands> envelope;
      for (unsigned b = 0; b < bands; ++b) {
        const float y = band(voiceA_, b, voice);
        const float z = std::abs(band(voiceB_, b, y));
        followers_[b] += (z - followers_[b]) * (z > followers_[b] ? attack_[b] : release_);
        smoothed_[b] += (followers_[b] - smoothed_[b]) * ripple_[b];
        envelope[b] = smoothed_[b];
      }
      for (unsigned b = 0; b < firstSibilant_; ++b) low += envelope[b];
      for (unsigned b = firstSibilant_; b < bands; ++b) top += envelope[b];

      // Consoantes: S, T, CH não têm nota. Quando a voz é quase só agudo, o agudo da
      // própria voz passa por cima e um ruído entra junto da onda, no volume dela.
      const float hiss = std::clamp((top / (low + top) - .35f) * 2.6f, 0.0f, 1.0f);
      sibilance_ += (hiss - sibilance_) * (hiss > sibilance_ ? sibilanceAttack_ : sibilanceRelease_);
      noiseSeed_ ^= noiseSeed_ << 13; noiseSeed_ ^= noiseSeed_ >> 17; noiseSeed_ ^= noiseSeed_ << 5;
      const float noise = float(noiseSeed_ >> 8) / 8388608.0f - 1.0f;
      const float loud = std::max(std::abs(left_[n]), std::abs(right_[n]));
      carrierLevel_ += (loud - carrierLevel_) * (loud > carrierLevel_ ? .02f : carrierRelease_);
      const float breath = noise * carrierLevel_ * settings_.consonants * (.05f + .8f * sibilance_);
      const float carrierLeft = left_[n] + breath, carrierRight = right_[n] + breath;
      const float airA = voice - airLow_;
      airLow_ += airA * airCoefficient_;
      const float airB = airA - airLow2_;
      airLow2_ += airB * airCoefficient_;
      const float air = airB * sibilance_ * settings_.consonants * std::min(1.0f, carrierLevel_ * 12.0f) * .9f;

      float wetLeft = 0.0f, wetRight = 0.0f;
      std::array<float, kMaximumBands> outLeft, outRight;
      for (unsigned b = 0; b < bands; ++b) {
        const float level = (envelope[lower[b]] + (envelope[lower[b] + 1] - envelope[lower[b]]) * blend[b]) * inside[b];
        peaks[b] = std::max(peaks[b], level);
        const float l = band(leftB_, b, band(leftA_, b, carrierLeft)), r = band(rightB_, b, band(rightA_, b, carrierRight));
        const float power = l * l + r * r;
        carrierPower_[b] += (power - carrierPower_[b]) * carrierSpeed_;
        whitening_[b] += (whiteningTarget_[b] - whitening_[b]) * whiteningStep_;
        outLeft[b] = l * level * whitening_[b];
        outRight[b] = r * level * whitening_[b];
      }
      for (unsigned b = 0; b < bands; ++b) { wetLeft += outLeft[b]; wetRight += outRight[b]; }
      const float wet = makeup_ * (1.0f - dryGain_) * output_ * entrance_ * power_ * gain;
      const float clean = (dry * dryGain_ + air * (1.0f - dryGain_) * entrance_) * output_ * power_ * gain;
      // O Vocoder toma o lugar do som do módulo; ao sair, devolve em 20 ms.
      const float original = 1.0f - output_;
      left[n] = left[n] * original + bound(wetLeft * wet) + clean;
      if (right != nullptr) right[n] = right[n] * original + bound(wetRight * wet) + clean;
    }
    voicePeak_.store(std::max(voicePeak_.load(std::memory_order_relaxed), peak), std::memory_order_relaxed);
    gateOpen_.store(gate_, std::memory_order_relaxed);
    publishedBands_.store(bands, std::memory_order_relaxed);
    for (unsigned b = 0; b < bands; ++b)
      bandPeaks_[b].store(std::max(bandPeaks_[b].load(std::memory_order_relaxed), std::min(1.0f, peaks[b] * 2.0f)), std::memory_order_relaxed);
  }

private:
  struct Envelope { float attackMs, holdMs, decayMs, releaseMs, sustainDb; };
  using Row = std::array<float, kMaximumBands>;
  struct Filter { Row s1{}, s2{}; };

  // Passa-banda de ganho 1 no centro (RBJ), forma direta transposta.
  float band(Filter& f, unsigned b, float x) noexcept {
    const float y = b0_[b] * x + f.s1[b];
    f.s1[b] = f.s2[b] - a1_[b] * y;
    f.s2[b] = -b0_[b] * x - a2_[b] * y;
    return y;
  }
  static float bound(float x) noexcept {
    const float magnitude = std::abs(x);
    if (magnitude <= .7f) return x;
    const float over = (magnitude - .7f) / .3f, y = .7f + .3f * over / (1.0f + over);
    return x < 0 ? -y : y;
  }
  // Coro estéreo (string ensemble): três leituras do mesmo atraso, cada uma com duas ondas
  // lentas. Uma onda fina vira um naipe, e o som abre nos dois lados.
  void renderEnsemble(std::size_t frames) noexcept {
    const float target = settings_.ensemble;
    if (target <= 0.0f && ensemble_ < .0001f) { ensemble_ = 0.0f; return; }
    const std::size_t size = chorus_.size();
    const float slow = .55f / rate_, fast = 5.6f / rate_;
    for (std::size_t n = 0; n < frames; ++n) {
      ensemble_ += (target - ensemble_) * smoothing_;
      const float input = (left_[n] + right_[n]) * .5f;
      chorus_[chorusWrite_] = input;
      slowPhase_ += slow; if (slowPhase_ >= 1.0f) slowPhase_ -= 1.0f;
      fastPhase_ += fast; if (fastPhase_ >= 1.0f) fastPhase_ -= 1.0f;
      std::array<float, 3> tap;
      for (unsigned t = 0; t < 3; ++t) {
        const float milliseconds = 11.0f + 3.0f * float(t) + 3.4f * cycle(slowPhase_ + float(t) / 3.0f) + .28f * cycle(fastPhase_ + float(t) / 3.0f);
        float position = float(chorusWrite_) - milliseconds * .001f * rate_;
        if (position < 0.0f) position += float(size);
        const auto first = std::min(std::size_t(position), size - 1);
        const float fraction = position - float(first), next = chorus_[first + 1 < size ? first + 1 : 0];
        tap[t] = chorus_[first] + (next - chorus_[first]) * fraction;
      }
      chorusWrite_ = chorusWrite_ + 1 < size ? chorusWrite_ + 1 : 0;
      const float direct = 1.0f - .45f * ensemble_, wet = .8f * ensemble_;
      left_[n] = left_[n] * direct + (tap[0] + tap[1] * .5f) * wet;
      right_[n] = right_[n] * direct + (tap[2] + tap[1] * .5f) * wet;
    }
  }
  // Seno aproximado (parábola), 0..1 = uma volta.
  static float cycle(float phase) noexcept {
    phase -= std::floor(phase);
    const float x = phase * 2.0f - 1.0f;
    return -4.0f * x * (1.0f - std::abs(x));
  }
  // A cada 16 amostras: quanto subir a voz e quanto igualar cada banda da onda.
  void updateGains(unsigned bands) noexcept {
    levelTarget_ = std::clamp(std::pow(kVoiceTarget / std::sqrt(voicePower_ + 1.0e-7f), .85f), .2f, 10.0f);
    float total = 0.0f;
    for (unsigned b = 0; b < bands; ++b) total += carrierPower_[b];
    if (total < 1.0e-9f) return;
    // Um timbre escuro quase não tem agudo para a voz desenhar: as bandas fracas sobem até
    // perto da média das outras, sem mexer no volume geral da nota.
    const float average = total / float(bands);
    // Timbres e gravações têm volumes muito diferentes: aproxima todos do mesmo ponto. A
    // descida é lenta, para o piano continuar caindo e o toque forte continuar mais forte.
    carrierLong_ += (total - carrierLong_) * (total > carrierLong_ ? longAttack_ : longRelease_);
    const float loudness = std::clamp(std::pow(kCarrierTarget / std::max(carrierLong_, 1.0e-9f), .36f), .2f, 9.0f);
    float weighted = 0.0f;
    for (unsigned b = 0; b < bands; ++b) {
      whiteningTarget_[b] = std::clamp(std::pow(average / (carrierPower_[b] + average * 1.0e-4f), .42f), .2f, 22.0f);
      weighted += carrierPower_[b] * whiteningTarget_[b] * whiteningTarget_[b];
    }
    const float keep = std::sqrt(total / std::max(weighted, 1.0e-12f));
    for (unsigned b = 0; b < bands; ++b) whiteningTarget_[b] *= keep * loudness;
  }
  float coefficient(float milliseconds) const noexcept { return 1.0f - std::exp(-1.0f / (rate_ * milliseconds * .001f)); }

  void updateBands() noexcept {
    const unsigned bands = settings_.bands;
    const float lowest = 110.0f, highest = std::min(9000.0f, rate_ * .4f);
    const float step = std::log2(highest / lowest) / float(bands - 1);
    bandsPerSemitone_ = 1.0f / (12.0f * step);
    // Duas passagens estreitam a banda: o Q de cada uma compensa, e as vizinhas se
    // cruzam a -3 dB.
    const float q = .644f / (std::exp2(step * .5f) - std::exp2(-step * .5f));
    firstSibilant_ = bands;
    for (unsigned b = 0; b < bands; ++b) {
      const float hz = lowest * std::exp2(step * float(b));
      const float w = 6.28318531f * hz / rate_, alpha = std::sin(w) / (2.0f * q), scale = 1.0f / (1.0f + alpha);
      b0_[b] = alpha * scale;
      a1_[b] = -2.0f * std::cos(w) * scale;
      a2_[b] = (1.0f - alpha) * scale;
      // A voz e a onda do synth perdem força no agudo: a banda devolve um pouco.
      bandGain_[b] = std::clamp(std::pow(hz / 500.0f, .4f), .6f, 3.5f);
      centers_[b] = hz;
      if (firstSibilant_ == bands && hz >= 3400.0f) firstSibilant_ = b;
    }
    makeup_ = bands == 16 ? 36.0f : 52.0f;
    clearState();
  }
  void clearState() noexcept {
    for (auto* filter : {&voiceA_, &voiceB_, &leftA_, &leftB_, &rightA_, &rightB_}) *filter = {};
    followers_.fill(0.0f); smoothed_.fill(0.0f); carrierPower_.fill(0.0f);
    whitening_.fill(1.0f); whiteningTarget_.fill(1.0f);
    std::fill(chorus_.begin(), chorus_.end(), 0.0f);
    voicePower_ = kVoiceTarget * kVoiceTarget; levelGain_ = levelTarget_ = 1.0f;
    airLow_ = airLow2_ = 0.0f; controlCountdown_ = 0; carrierLong_ = kCarrierTarget;
    carrierLevel_ = sibilance_ = gateLevel_ = gateGain_ = 0.0f;
    gate_ = false;
  }
  void updateTimes() noexcept {
    // A banda grave precisa de pelo menos um ciclo para não ondular.
    for (unsigned b = 0; b < settings_.bands; ++b) {
      attack_[b] = coefficient(std::max(settings_.attackMs, 500.0f / centers_[b]));
      ripple_[b] = coefficient(std::clamp(1200.0f / centers_[b], 1.5f, 6.0f));
    }
    levelAttack_ = coefficient(12.0f); levelRelease_ = coefficient(350.0f); levelStep_ = coefficient(20.0f);
    longAttack_ = coefficient(60.0f / kControlInterval); longRelease_ = coefficient(2500.0f / kControlInterval);
    carrierSpeed_ = coefficient(60.0f); whiteningStep_ = coefficient(8.0f);
    airCoefficient_ = 1.0f - std::exp(-6.28318531f * std::min(5200.0f, rate_ * .3f) / rate_);
    release_ = coefficient(std::max(settings_.releaseMs, 5.0f));
    lowCoefficient_ = 1.0f - std::exp(-6.28318531f * 80.0f / rate_);
    gateAttack_ = coefficient(1.0f); gateRelease_ = coefficient(60.0f);
    gateOpenStep_ = coefficient(2.0f); gateCloseStep_ = coefficient(40.0f);
    sibilanceAttack_ = coefficient(3.0f); sibilanceRelease_ = coefficient(25.0f);
    carrierRelease_ = coefficient(80.0f);
    smoothing_ = coefficient(10.0f);
    outputStep_ = 1.0f / (rate_ * .02f);
  }
  // Os timbres prontos: três ondas (0 seno, 1 triângulo, 2 serra, 3 quadrada, 4 pulso), volume,
  // semitons e cents de cada uma; depois ruído, filtro, Amp, LFO, glide, abertura e mono.
  static CatSynth::Patch carrierPatch(std::uint8_t carrier) noexcept {
    struct Tone { float w1, l1, t1, f1, w2, l2, t2, f2, w3, l3, t3, f3, noise, drive, attack, release, vibrato, glide, mono; };
    constexpr std::array<Tone, VocoderSettings::carrierCount> tones{{
      {2,.7f,0,-5, 2,.7f,0,6, 2,.35f,-12,0, 0,0, .005f,.12f, 0,0,0},      // Saw
      {4,.7f,0,-5, 4,.7f,0,6, 3,.35f,-12,0, 0,0, .005f,.12f, 0,0,0},      // Pulse
      {}, {},                                                              // Synth, timbre da biblioteca
      {2,.8f,0,-6, 2,.8f,0,7, 2,.45f,12,3, .015f,0, .008f,.18f, 0,0,0},   // Clássico
      {2,.8f,0,-9, 2,.8f,0,8, 2,.55f,0,1, .05f,0, .06f,.35f, .06f,0,0},   // Coral
      {2,.8f,0,-7, 2,.6f,12,6, 2,.5f,-12,2, .02f,0, .04f,.45f, .04f,0,0}, // Cordas
      {2,.9f,0,-4, 3,.6f,-12,0, 2,.6f,0,10, 0,.18f, .002f,.08f, 0,0,0},   // Eletro
      {2,1,0,0, 4,.5f,0,4, 3,.35f,-12,0, 0,.3f, .003f,.06f, .03f,.05f,1}, // Talk Box
      {4,1,0,0, 4,.35f,12,0, 3,.3f,-12,0, 0,0, .002f,.04f, 0,0,0},        // Robô
      {2,.7f,-12,-5, 2,.7f,-12,6, 2,.5f,0,0, .02f,.08f, .006f,.2f, 0,0,0}, // Grave
      {4,.7f,12,-4, 2,.7f,0,5, 2,.4f,24,0, .02f,0, .01f,.5f, .03f,0,0},   // Cristal
      {2,.12f,0,-5, 2,.12f,0,6, 2,0,0,0, .9f,0, .01f,.25f, 0,0,0},        // Sussurro
      {4,.8f,0,-8, 3,.7f,0,5, 2,.4f,-12,0, .03f,.05f, .01f,.2f, .05f,0,0}, // Vintage
    }};
    const auto& t = tones[std::min<std::size_t>(carrier, tones.size() - 1)];
    return {t.w1, t.l1, t.t1, t.f1, t.w2, t.l2, t.t2, t.f2, t.w3, t.l3, t.t3, t.f3,
        t.noise, 18000, 0, 0, t.drive, 0,
        t.attack, .2f, 1, t.release, .001f, .005f, 1, .006f,
        0, 5.2f, t.vibrato, 0, t.glide, .5f, 1, t.mono};
  }
  void updatePatch() noexcept {
    if (settings_.carrier == VocoderSettings::library) return;
    CatSynthSettings next = settings_.synthPatch;
    auto& p = next.patch;
    if (settings_.carrier != VocoderSettings::synth) {
      p = carrierPatch(settings_.carrier);
      next.holdMs = 0;
      next.options = 0;
    }
    if (envelopeSet_ && settings_.carrier != VocoderSettings::synth) {
      p[CatSynth::attack] = envelope_.attackMs * .001f;
      next.holdMs = envelope_.holdMs;
      p[CatSynth::decay] = envelope_.decayMs * .001f;
      p[CatSynth::sustain] = envelope_.sustainDb <= -60.0f ? 0.0f : std::pow(10.0f, envelope_.sustainDb / 20.0f);
      p[CatSynth::release] = envelope_.releaseMs * .001f;
    }
    if (mono_) p[CatSynth::mono] = 1.0f;
    p[CatSynth::cutoff] = std::min(p[CatSynth::cutoff], cutoffHz_);
    for (const auto fine : {CatSynth::fine1, CatSynth::fine2, CatSynth::fine3}) {
      // Tuner: os semitons inteiros vão no Tune, o resto no Fine.
      const float cents = p[fine] + tuning_ * 100.0f, whole = std::trunc(cents / 100.0f);
      p[fine - 1] = p[fine - 1] + whole;
      p[fine] = cents - whole * 100.0f;
    }
    (void)carrier_.setConfig(next);
  }

  float rate_;
  CatSynthModule carrier_;
  std::vector<float> left_, right_, chorus_;
  static constexpr unsigned kControlInterval = 16;
  static constexpr float kVoiceTarget = .1f; // -20 dBFS (RMS)
  static constexpr float kCarrierTarget = .02f;
  const float* voice_ = nullptr;
  std::size_t voiceFrames_ = 0, voiceIndex_ = 0;
  VocoderSettings settings_{};
  Envelope envelope_{};
  bool envelopeSet_ = false, patchDirty_ = true, mono_ = false, gate_ = false;
  float cutoffHz_ = 20000.0f, tuning_ = 0.0f, velocityDepth_ = .5f;
  std::array<std::uint8_t, 5> velocityCurve_{0, 32, 64, 96, 127}, velocityInputs_{0, 32, 64, 96, 127};
  Row b0_{}, a1_{}, a2_{}, attack_{}, bandGain_{}, centers_{}, followers_{}, smoothed_{}, ripple_{};
  Row carrierPower_{}, whitening_{}, whiteningTarget_{};
  Filter voiceA_, voiceB_, leftA_, leftB_, rightA_, rightB_;
  unsigned firstSibilant_ = kMaximumBands;
  float bandsPerSemitone_ = 0, makeup_ = 1, release_ = 0, lowCoefficient_ = 0, lowState_ = 0;
  float gateLevel_ = 0, gateGain_ = 0, gateAttack_ = 0, gateRelease_ = 0, gateOpenStep_ = 0, gateCloseStep_ = 0;
  float sibilance_ = 0, sibilanceAttack_ = 0, sibilanceRelease_ = 0, carrierLevel_ = 0, carrierRelease_ = 0;
  float smoothing_ = 0, dryGain_ = 0, output_ = 0, outputStep_ = 0;
  bool moduleOn_ = true;
  float power_ = 1, entrance_ = 1, voicePower_ = 0, levelGain_ = 1, levelTarget_ = 1, levelAttack_ = 0, levelRelease_ = 0, levelStep_ = 0;
  float carrierLong_ = 0, longAttack_ = 0, longRelease_ = 0, carrierSpeed_ = 0, whiteningStep_ = 0, airLow_ = 0, airLow2_ = 0, airCoefficient_ = 0;
  float ensemble_ = 0, slowPhase_ = 0, fastPhase_ = 0;
  std::size_t chorusWrite_ = 0;
  unsigned controlCountdown_ = 0;
  std::uint32_t noiseSeed_ = 90187;
  catlive::audio::RealtimeLatestValue<VocoderSettings> changes_;
  catlive::audio::RealtimeLatestValue<Envelope> envelopeChanges_;
  std::atomic<bool> silence_{false}, retired_{false}, gateOpen_{false};
  std::array<std::atomic<float>, kMaximumBands> bandPeaks_{};
  std::atomic<float> voicePeak_{0.0f};
  std::atomic<unsigned> publishedBands_{32};
};

} // namespace hook_keys
