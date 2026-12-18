#pragma once

#include "BronzeSynthBank.hpp"
#include "RealtimeLatestValue.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace jaras::audio {

class CatSynth {
public:
    enum Parameter : unsigned {
        wave1, level1, tune1, fine1, wave2, level2, tune2, fine2, wave3, level3, tune3, fine3,
        noise, cutoff, resonance, filterMode, drive, envelopeAmount,
        attack, decay, sustain, release, filterAttack, filterDecay, filterSustain, filterRelease,
        lfoWave, lfoRate, lfoPitch, lfoFilter, glide, spread, volume, mono, parameterCount
    };
    using Patch = std::array<float, parameterCount>;
    inline static constexpr auto& names = factory_bank::names;
    static constexpr unsigned presetCount = names.size();

    static constexpr Patch factory(unsigned index) noexcept {
        return factory_bank::patches[index < presetCount ? index : 0];
    }
    static constexpr float factoryHoldMilliseconds(unsigned index) noexcept {
        return factory_bank::holdMilliseconds[index < presetCount ? index : 0];
    }

    explicit CatSynth(double rate) : rate_(std::clamp(rate, 8000., 192000.)),
        transitionFrames_(static_cast<unsigned>(std::ceil(rate_ * .003))),
        transitionStep_(1.f / static_cast<float>(transitionFrames_)) {
        updateRatios();
    }
    // Opções fora do patch de 34 valores (presets e backups continuam iguais):
    // bits 0..2 desligam o OSC 1..3 sem mexer no Level; Auto faz cada nota
    // nascer 2 semitons abaixo, segurar ali e subir até ela como a roda de
    // pitch do tecladista: ~55% parado, depois uma subida em S (smoothstep).
    static constexpr unsigned oscillatorOff = 1u, glideAuto = 8u;
    static constexpr float autoGlideSemitones = 2.f;
    static constexpr float autoGlideDefault = 0.15f;   // s no total, com o knob do Glide em 0
    static constexpr float autoGlideHoldShare = 0.55f;
    void configure(Patch patch, float holdSeconds = 0.f, unsigned options = 0) noexcept {
        constexpr Patch minimum{0,0,-24,-100, 0,0,-24,-100, 0,0,-24,-100, 0,20,0,0,0,-1,
            0,0,0,0, .001f,.005f,0,.006f, 0,.05f,0,0,0,0,0,0};
        constexpr Patch maximum{4,1,24,100, 4,1,24,100, 4,1,24,100, 1,18000,.98f,2,1,1,
            15,25,1,25, 4,4,1,8, 2,16,2,1,.8f,1,1,1};
        constexpr auto fallback = factory(0);
        for (unsigned i = 0; i < patch.size(); ++i)
            patch[i] = std::clamp(std::isfinite(patch[i]) ? patch[i] : fallback[i], minimum[i], maximum[i]);
        changes_.publish({patch, std::clamp(holdSeconds, 0.f, 15.f), options & 15u});
    }
    void setEnabled(bool enabled) noexcept {
        if (enabled_.exchange(enabled, std::memory_order_relaxed) != enabled) reset_.store(true);
    }
    bool enabled() const noexcept { return enabled_.load(std::memory_order_relaxed); }
    void send(unsigned status, unsigned key, unsigned value) noexcept {
        if (!enabled()) return;
        const auto end = written_.load(std::memory_order_relaxed);
        if (end - read_.load(std::memory_order_acquire) >= messages_.size()) { reset_.store(true); return; }
        messages_[end % messages_.size()] = {std::uint8_t(status),std::uint8_t(key),std::uint8_t(value)};
        written_.store(end + 1, std::memory_order_release);
    }
    void screenKey(unsigned key, unsigned velocity) noexcept {
        if (key >= screen_.size()) return;
        auto& keyState = screen_[key];
        const auto previous = keyState.load(std::memory_order_relaxed);
        if (velocity) {
            keyState.store(((previous & ~0xffu) + 0x100u) | 0x80u | std::min(127u, velocity), std::memory_order_relaxed);
        } else {
            keyState.store(previous & ~0x80u, std::memory_order_relaxed);
        }
    }
    bool keyIsActive(unsigned key) const noexcept {
        return key < held_.size() && held_[key].load(std::memory_order_relaxed) != 0;
    }
    bool screenVoiceIsActive() const noexcept { return screenVoiceActive_.load(std::memory_order_relaxed); }
    void publishScreenVoiceActivity() noexcept {
        screenVoiceActive_.store(enabled() && std::any_of(voices_.begin(), voices_.end(),
            [](const auto& voice) { return voice.active && voice.channel == screenChannel; }),
            std::memory_order_relaxed);
    }
    bool hasActiveVoices() const noexcept {
        return std::any_of(voices_.begin(), voices_.end(), [](const auto& v) { return v.active; });
    }
    void stealKey(unsigned key) noexcept {
        for (auto& mk : monoKeys_) if (mk.key == key) mk = {};
        for (auto& v : voices_) if (v.active && v.key == key) {
            if (v.keyDown) decrement(key);
            // Mono: a voz só solta; a nota que vem a passa para a cauda de 10 ms.
            if (patch_[mono] >= .5f) { v.keyDown = false; releaseVoice(v); continue; }
            // Poly: a voz roubada desce em 10 ms (zerar na hora cortava a nota e estalava).
            v.keyDown = false;
            if (!v.tailRemaining) v.tailRemaining = tailFrames_;
        }
    }
    void silence() noexcept { reset_.store(true, std::memory_order_release); }

    // The automation and event paths have a bounded lock-free handoff. Only
    // this audio thread owns voice phases, envelopes and filter history.
    void beginBlock() noexcept {
        Settings update;
        if (changes_.consume(update)) {
            const bool wasMono = patch_[mono] >= .5f;
            patch_ = update.patch;
            holdSeconds_ = update.holdSeconds;
            options_ = update.options;
            if (wasMono != (patch_[mono] >= .5f)) reset_.store(true);
            updateRatios();
        }
        const auto shouldReset = reset_.exchange(false);
        if (shouldReset) {
            for (auto& voice : voices_) voice = {};
            for (auto& key : held_) key.store(0, std::memory_order_relaxed);
            monoKeys_.fill({});
            pedals_.fill(false);
            for (auto& key : screenKeys_) {
                key.sounding = false;
                key.minimumUntil = 0;
            }
            lastNoteHz_ = 0; pitchBend_ = 0; modWheel_ = 0;
        }
        auto cursor = read_.load(std::memory_order_relaxed);
        const auto end = written_.load(std::memory_order_acquire);
        for (; cursor != end; ++cursor) {
            const auto event = messages_[cursor % messages_.size()];
            midi(event.status,event.key,event.value);
        }
        read_.store(cursor, std::memory_order_release);
        if (!enabled()) return;
        for (unsigned i = 0; i < 128; ++i) {
            const auto value = screen_[i].load(std::memory_order_relaxed);
            auto& key = screenKeys_[i];
            const bool pressed = (value & 0x80u) != 0;
            const auto press = value >> 8;
            // A short mouse click can arrive entirely between two render
            // callbacks. Preserve the attack and give it time to sound.
            if (press != key.press || (pressed && !key.sounding)) {
                if (key.sounding) noteOff(screenChannel, i);
                key = {press, renderedFrames_ + std::uint64_t(rate_ * .012), true};
                noteOn(screenChannel, i, value & 0x7fu);
            } else if (key.sounding && !pressed && renderedFrames_ >= key.minimumUntil) {
                noteOff(screenChannel, i);
                key.sounding = false;
            }
        }
    }

    void midi(unsigned status, unsigned key, unsigned value, bool sequenced = false) noexcept {
        if (!enabled() || key > 127 || value > 127) return;
        const auto channel = (status & 15) + (sequenced ? 16u : 0u);
        const auto type = status & 0xf0;
        if (type == 0x90 && value) noteOn(channel, key, value);
        else if (type == 0x80 || type == 0x90) noteOff(channel, key);
        else if (type == 0xe0) pitchBend_ = (int(key | (value << 7)) - 8192) / 4096.f;
        else if (type == 0xb0) {
            if (key == 1) modWheel_ = float(value) / 127.f;
            else if (key == 64) setPedal(channel, value >= 64);
            else if (key == 120 || key == 123) clearChannel(channel, key == 120);
        }
    }

    void render(float* left, float* right, unsigned frames, float moduleGain = 1.f) noexcept {
        if (!enabled() || !left) return;
        renderedFrames_ += frames;
        const float rate = float(rate_);
        // No Auto o knob do Glide dá a duração da curva; o deslize normal fica desligado.
        const float glideAmount = patch_[glide] > .001f && !(options_ & glideAuto) ? 1.f / (1.f + patch_[glide] * rate * .25f) : 1.f;
        const float lfoStep = patch_[lfoRate] / rate;
        const float basePitch = std::exp2(pitchBend_ / 12.f);
        const float damping = 2.f - 1.88f * patch_[resonance];
        // Drive 0 leaves the oscillators clean: each wave keeps its own harmonics.
        const float driveAmount = 8.f * patch_[drive], output = patch_[volume] * .32f;
        const float levelSum = std::max(1.f, patch_[level1] + patch_[level2] + patch_[level3] + patch_[noise]);
        const float mode = patch_[filterMode];
        // The Cutoff knob glides to its new value (6 ms, in octaves) instead of
        // jumping, so turning it while notes sound does not click.
        const float cutoffTarget = std::log2(std::max(20.f, patch_[cutoff]));
        if (!(cutoffLog2_ > 0.f)) cutoffLog2_ = cutoffTarget;
        const float cutoffGlide = 1.f - std::exp(-1.f / (rate * .006f));
        std::array<bool, 3> audible{};
        std::array<unsigned, 3> shapes{};
        for (unsigned i = 0; i < 3; ++i) {
            audible[i] = !(options_ & (oscillatorOff << i)) && patch_[i * 4 + 1] > 0.f;
            shapes[i] = unsigned(patch_[i * 4]);
        }
        std::array<Voice*, voiceCapacity> sounding;
        unsigned count = 0;
        for (auto& voice : voices_) if (voice.active) sounding[count++] = &voice;
        for (unsigned n = 0; n < frames; ++n) {
            float mixedL = 0, mixedR = 0;
            const float lfo = wave(lfoPhase_, lfoStep, unsigned(patch_[lfoWave] == 2 ? 3 : patch_[lfoWave]));
            lfoPhase_ = advance(lfoPhase_, lfoStep);
            const float vibrato = basePitch * std::exp2(lfo * (patch_[lfoPitch] + modWheel_ * .7f) / 12.f);
            cutoffLog2_ += (cutoffTarget - cutoffLog2_) * cutoffGlide;
            for (unsigned i = 0; i < count; ++i) {
                auto& voice = *sounding[i];
                if (!voice.active) continue;
                const float gain = voice.amp.next(patch_[attack], patch_[decay], patch_[sustain], patch_[release], rate, holdSeconds_);
                const float env = voice.filter.next(patch_[filterAttack],patch_[filterDecay],patch_[filterSustain],patch_[filterRelease],rate);
                if (voice.amp.stage == Envelope::done) { voice.active = false; continue; }
                float tail = 1.f;
                if (voice.tailRemaining) {
                    tail = float(voice.tailRemaining) / float(tailFrames_);
                    if (--voice.tailRemaining == 0) voice.active = false;
                }
                voice.hz += (voice.target - voice.hz) * glideAmount;
                float scoop = 1.f;
                if (voice.scoopAge < voice.scoopHold + voice.scoopRise) {
                    float x = voice.scoopAge < voice.scoopHold ? 0.f : float(voice.scoopAge - voice.scoopHold) / float(voice.scoopRise);
                    x = x * x * (3.f - 2.f * x);
                    scoop = std::exp2(-autoGlideSemitones * (1.f - x) / 12.f);
                    ++voice.scoopAge;
                }
                float raw = 0;
                const float pitch = voice.hz * scoop * vibrato / rate;
                for (unsigned i = 0; i < 3; ++i) {
                    const auto step = std::min(.49f, pitch * ratios_[i]);
                    // A silent oscillator only keeps its phase moving (no click when it returns).
                    if (audible[i]) raw += patch_[i * 4 + 1] * wave(voice.phase[i], step, shapes[i]);
                    voice.phase[i] = advance(voice.phase[i], step);
                }
                if (patch_[noise] > 0.f) {
                    noiseSeed_ ^= noiseSeed_ << 13; noiseSeed_ ^= noiseSeed_ >> 17; noiseSeed_ ^= noiseSeed_ << 5;
                    raw += (float(noiseSeed_ >> 8) / 8388608.f - 1.f) * patch_[noise];
                }
                raw = oscillatorGain * shape(raw / levelSum, driveAmount);
                // The cutoff moves smoothly (envelope, LFO, knob glide): its coefficients are
                // refreshed every 4 samples (0.08 ms) instead of every sample. exp2 and tan
                // were the most expensive part of each voice.
                if (voice.coefficientCountdown == 0) {
                    const float hz = std::clamp(std::exp2(cutoffLog2_ + 4.f * env * patch_[envelopeAmount] + 2.f * lfo * patch_[lfoFilter]), 20.f, rate * .41f);
                    const float g = std::tan(3.14159265f * hz / rate);
                    voice.filterG = g;
                    voice.filterH = 1.f / (1.f + g * (g + damping));
                    voice.coefficientCountdown = coefficientInterval;
                }
                --voice.coefficientCountdown;
                const float g = voice.filterG, h = voice.filterH;
                const float band = h * (voice.integrator1 + g * (raw - voice.integrator2));
                const float low = voice.integrator2 + g * band;
                voice.integrator1 = 2 * band - voice.integrator1;
                voice.integrator2 = 2 * low - voice.integrator2;
                const float filtered = mode >= 1.5f ? raw - damping * band - low : mode >= .5f ? band : low;
                if (voice.velocityRemaining) {
                    voice.velocity += voice.velocityStep;
                    if (!--voice.velocityRemaining) voice.velocity = voice.targetVelocity;
                }
                const float signal = filtered * gain * tail * voice.velocity;
                const float pan = voice.pan * patch_[spread];
                mixedL += signal * (1.f - std::max(0.f, pan));
                mixedR += signal * (1.f + std::min(0.f, pan));
            }
            if (patch_[mono] >= .5f) mixedR = mixedL;
            left[n] += moduleGain * limit(mixedL * output);
            if (right) right[n] += moduleGain * limit(mixedR * output);
        }
    }

private:
    struct Event { std::uint8_t status, key, value; };
    struct Envelope {
        unsigned heldFrames = 0;
        enum Stage { rising, holding, falling, held, releasing, done } stage = rising;
        float level = 0, releaseStart = 0;
        void end() noexcept { if (stage < releasing) { releaseStart = level; stage = releasing; } }
        float next(float attack, float decay, float sustain, float release, float rate, float hold = 0.f) noexcept {
            switch (stage) {
            case rising: level += 1.f / std::max(1.f, attack * rate);
                if (level >= 1.f) { level = 1.f; heldFrames = unsigned(hold * rate); stage = heldFrames ? holding : falling; } break;
            case holding: if (--heldFrames == 0) stage = falling; break;
            case falling: level -= (1.f - sustain) / std::max(1.f, decay * rate);
                if (level <= sustain) { level = sustain; stage = held; } break;
            case held: level = sustain; break;
            // Release em 0 ms: 5 ms no mínimo, em linha reta. Zerar numa amostra estalava.
            case releasing: level -= releaseStart / std::max(rate * .005f, release * rate);
                if (level <= .00001f) { level = 0; stage = done; } break;
            case done: break;
            }
            return level;
        }
    };
    struct Voice {
        bool active = false, keyDown = false;
        unsigned key = 0, channel = 0;
        std::uint64_t order = 0;
        float hz = 0, target = 0, velocity = 0, pan = 0, integrator1 = 0, integrator2 = 0;
        float targetVelocity = 0, velocityStep = 0;
        unsigned velocityRemaining = 0;
        unsigned tailRemaining = 0; // > 0: cauda do Mono saindo
        unsigned scoopAge = 0, scoopHold = 0, scoopRise = 0; // curva do Glide Auto, em frames
        std::array<float,3> phase{};
        Envelope amp, filter;
        float filterG = 0, filterH = 0;
        unsigned coefficientCountdown = 0; // 0: compute before the next sample
    };
    static constexpr unsigned coefficientInterval = 4;
    static constexpr unsigned screenChannel = 32;
    struct MonoKey { unsigned channel = 0, key = 0, velocity = 0; std::uint64_t order = 0; };
    double rate_;
    const unsigned transitionFrames_;
    const float transitionStep_;
    // Mono: a nota que sai ainda no release vira uma cauda de 10 ms nas vozes 1..4.
    static constexpr unsigned monoTailSlots = 4;
    const unsigned tailFrames_ = static_cast<unsigned>(std::ceil(rate_ * .01));
    Patch patch_ = factory(0);
    std::array<float,3> ratios_{};
    static constexpr unsigned voiceCapacity = 128;
    std::array<Voice, voiceCapacity> voices_{};
    std::array<MonoKey, 128> monoKeys_{};
    std::array<bool, screenChannel + 1> pedals_{};
    // The editor is the sole writer. Pack the press serial, down flag and
    // velocity into one atomic so the render thread observes a coherent event.
    std::array<std::atomic<std::uint32_t>,128> screen_{};
    struct ScreenKey { std::uint32_t press = 0; std::uint64_t minimumUntil = 0; bool sounding = false; };
    std::array<ScreenKey,128> screenKeys_{};
    std::array<std::atomic<std::uint8_t>,128> held_{};
    std::uint64_t renderedFrames_ = 0;
    std::atomic<bool> enabled_{true}, reset_{false};
    std::atomic<bool> screenVoiceActive_{false};
    struct Settings { Patch patch; float holdSeconds; unsigned options; };
    unsigned options_ = 0;
    float holdSeconds_ = factoryHoldMilliseconds(0) * .001f;
    catlive::audio::RealtimeLatestValue<Settings> changes_;
    std::array<Event, 256> messages_{};
    std::atomic<std::uint32_t> read_{0}, written_{0};
    std::uint64_t order_ = 0;
    std::uint32_t noiseSeed_ = 44579;
    float cutoffLog2_ = 0.f; // 0: not started yet, take the knob's value at once
    float lastNoteHz_ = 0, lfoPhase_ = 0, modWheel_ = 0, pitchBend_ = 0;

    void updateRatios() noexcept {
        for (unsigned i = 0; i < ratios_.size(); ++i)
            ratios_[i] = std::exp2((patch_[i*4+2] + patch_[i*4+3] / 100.f) / 12.f);
    }
    void fadeOutTail(const Voice& voice) noexcept {
        auto* slot = &voices_[1];
        for (unsigned i = 1; i <= monoTailSlots; ++i) {
            auto& entry = voices_[i];
            if (!entry.active) { slot = &entry; break; }
            if (entry.tailRemaining < slot->tailRemaining) slot = &entry;
        }
        *slot = voice;
        slot->keyDown = false;
        slot->tailRemaining = tailFrames_;
    }

    void noteOn(unsigned channel, unsigned key, unsigned value) noexcept {
        if (patch_[mono] >= .5f) {
            auto* slot = &monoKeys_.front();
            for (auto& entry : monoKeys_) {
                if (entry.velocity && entry.channel == channel && entry.key == key) { slot = &entry; break; }
                if (!entry.velocity || (slot->velocity && entry.order < slot->order)) slot = &entry;
            }
            *slot = {channel, key, value, ++order_};
            startVoice(voices_.front(), channel, key, value, true);
            return;
        }
        auto* voice = &voices_.front();
        for (auto& entry : voices_) {
            if (!entry.active) { voice = &entry; break; }
            if (entry.keyDown != voice->keyDown ? !entry.keyDown : entry.order < voice->order) voice = &entry;
        }
        startVoice(*voice, channel, key, value, false);
    }
    void startVoice(Voice& voice, unsigned channel, unsigned key, unsigned value, bool monophonic) noexcept {
        const bool legato = monophonic && voice.active && voice.amp.stage < Envelope::releasing;
        if (voice.keyDown) decrement(voice.key);
        const auto frequency = 440.f * std::exp2((int(key) - 69) / 12.f);
        const float velocity = float(value) / 127.f;
        if (!legato) {
            // Mono: a nota anterior, ainda no release, sai em 10 ms numa voz à parte e
            // esta começa do zero como uma nota nova. Cortar a onda no meio estalava
            // conforme o ponto em que ela estava.
            if (monophonic && voice.active) fadeOutTail(voice);
            voice = {};
            voice.hz = lastNoteHz_ > 0 && monophonic ? lastNoteHz_ : frequency;
            voice.velocity = velocity;
        } else {
            voice.targetVelocity = velocity;
            voice.velocityStep = (velocity - voice.velocity) * transitionStep_;
            voice.velocityRemaining = velocity != voice.velocity ? transitionFrames_ : 0;
        }
        voice.active = true; voice.keyDown = true;
        voice.channel = channel; voice.key = key; voice.order = ++order_;
        voice.target = frequency;
        // Auto: toda nota nasce 2 semitons abaixo e sobe até a nota tocada.
        if (options_ & glideAuto) {
            const float seconds = patch_[glide] > .001f ? patch_[glide] : autoGlideDefault;
            voice.hz = frequency;
            voice.scoopAge = 0;
            voice.scoopHold = unsigned(seconds * autoGlideHoldShare * float(rate_));
            voice.scoopRise = std::max(1u, unsigned(seconds * (1.f - autoGlideHoldShare) * float(rate_)));
        } else voice.scoopHold = voice.scoopRise = voice.scoopAge = 0;
        voice.pan = monophonic ? 0 : (float((key * 17) % 19) / 9.f - 1.f) * .87f;
        lastNoteHz_ = frequency;
        held_[key].fetch_add(1, std::memory_order_relaxed);
    }
    void noteOff(unsigned channel, unsigned key) noexcept {
        if (patch_[mono] >= .5f) {
            for (auto& entry : monoKeys_)
                if (entry.channel == channel && entry.key == key) entry = {};
            auto& voice = voices_.front();
            if (voice.keyDown && voice.channel == channel && voice.key == key) resumeMono(voice);
            return;
        }
        Voice* first = nullptr;
        for (auto& voice : voices_)
            if (voice.keyDown && voice.channel == channel && voice.key == key &&
                (!first || voice.order < first->order)) first = &voice;
        if (first) liftKey(*first);
    }
    void resumeMono(Voice& voice) noexcept {
        const auto last = std::max_element(monoKeys_.begin(), monoKeys_.end(),
            [](const MonoKey& a, const MonoKey& b) { return a.order < b.order; });
        if (last->velocity) startVoice(voice, last->channel, last->key, last->velocity, true);
        else if (voice.keyDown) liftKey(voice);
    }
    void liftKey(Voice& voice) noexcept {
        decrement(voice.key);
        voice.keyDown = false;
        if (!pedals_[voice.channel]) releaseVoice(voice);
    }
    void releaseVoice(Voice& voice) noexcept {
        voice.amp.end();
        voice.filter.end();
    }
    void setPedal(unsigned channel, bool down) noexcept {
        pedals_[channel] = down;
        if (!down)
            for (auto& voice : voices_)
                if (voice.active && voice.channel == channel && !voice.keyDown) releaseVoice(voice);
    }
    void clearChannel(unsigned channel, bool immediately) noexcept {
        if (immediately) setPedal(channel, false);
        if (patch_[mono] >= .5f) {
            for (auto& entry : monoKeys_) if (entry.channel == channel) entry = {};
            auto& voice = voices_.front();
            if (voice.active && voice.channel == channel) {
                if (immediately && voice.keyDown) { decrement(voice.key); voice.keyDown = false; }
                if (immediately) voice.active = false;
                resumeMono(voice);
            }
            if (immediately)
                for (unsigned i = 1; i <= monoTailSlots; ++i)
                    if (voices_[i].channel == channel) voices_[i] = {};
            return;
        }
        for (auto& voice : voices_) {
            if (voice.channel != channel || !voice.active) continue;
            if (voice.keyDown) liftKey(voice);
            if (immediately) voice = {};
        }
    }
    void decrement(unsigned key) noexcept {
        if (held_[key].load(std::memory_order_relaxed)) held_[key].fetch_sub(1, std::memory_order_relaxed);
    }
    static float advance(float phase, float step) noexcept {
        phase += step;
        return phase >= 1.f ? phase - 1.f : phase;
    }
    static float blep(float phase, float step) noexcept {
        if (phase < step) { const auto x = phase / step; return 2*x - x*x - 1; }
        if (phase > 1.f-step) { const auto x = (phase - 1.f) / step; return x*x + 2*x + 1; }
        return 0;
    }
    static float wave(float phase, float step, unsigned shape) noexcept {
        if (shape == 0) return std::sin(phase * 6.2831853f);
        if (shape == 1) return 1.f - 4.f * std::abs(phase - .5f);
        if (shape == 2) return 2.f*phase - 1.f - blep(phase,step);
        const float pulse = shape == 3 ? .5f : .25f;
        const float shifted = phase < pulse ? phase + 1.f - pulse : phase - pulse;
        return (phase < pulse ? 1.f : -1.f) + blep(phase,step) - blep(shifted,step);
    }
    // The clean stage sits where the old saturated one did in loudness (sine RMS .39 → .71 · .55).
    static constexpr float oscillatorGain = .55f;
    /** Drive: linear at 0, a growing odd-harmonic curve above it; ±1 stays ±1. */
    static float shape(float x, float amount) noexcept {
        if (amount <= 0.f) return x;
        return (1.f + amount) * x / (1.f + amount * std::abs(x));
    }
    /** Output: untouched below the knee, a smooth bound above it, so chords do not intermodulate. */
    static float limit(float x) noexcept {
        constexpr float knee = .7f, room = 1.f - knee;
        const float magnitude = std::abs(x);
        if (magnitude <= knee) return x;
        const float over = (magnitude - knee) / room;
        const float bounded = knee + room * over / (1.f + over);
        return x < 0.f ? -bounded : bounded;
    }
};

} // namespace jaras::audio
