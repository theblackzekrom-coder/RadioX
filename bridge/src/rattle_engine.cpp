#include "rattle_engine.h"

#include <algorithm>
#include <cmath>

namespace bridge::rattle {

const std::array<EmitterSpec, kEmitterCount> kEmitters = {{
    // id             name              position  input           panL   panR   Hz    Q    thr    decay  colour       outside
    {"trunk",         "Trunk lid",      "rear",  Channel::Mono,  0.80f, 0.80f, 38.f, 4.f, 0.16f, 260.f,  380.f, 1.2f, 1.25f},
    {"plate",         "License plate",  "rear",  Channel::Mono,  0.75f, 0.75f, 62.f, 8.f, 0.12f, 150.f, 2800.f, 3.0f, 1.35f},
    {"rear_glass",    "Rear glass",     "rear",  Channel::Mono,  0.70f, 0.70f, 48.f, 5.f, 0.18f, 320.f, 1400.f, 4.0f, 1.20f},
    {"door_left",     "Left door",      "side",  Channel::Left,  1.00f, 0.15f, 72.f, 4.f, 0.15f, 180.f,  650.f, 1.5f, 0.00f},
    {"door_right",    "Right door",     "side",  Channel::Right, 0.15f, 1.00f, 76.f, 4.f, 0.15f, 180.f,  690.f, 1.5f, 0.00f},
    {"dash",          "Dashboard",      "front", Channel::Mono,  0.70f, 0.70f, 55.f, 6.f, 0.20f, 120.f, 1700.f, 2.5f, 0.00f},
    {"mirror_left",   "Left mirror",    "side",  Channel::Left,  0.90f, 0.10f, 84.f, 7.f, 0.14f, 100.f, 2300.f, 5.0f, 0.35f},
    {"mirror_right",  "Right mirror",   "side",  Channel::Right, 0.10f, 0.90f, 88.f, 7.f, 0.14f, 100.f, 2450.f, 5.0f, 0.35f},
}};

namespace {
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kVoiceGain = 0.30f;
constexpr float kSweepStartHz = 28.0f;
constexpr float kSweepEndHz = 100.0f;
constexpr float kSweepAmplitude = 0.45f;
constexpr float kExteriorLowpassHz = 1800.0f;
// Music reaches the radio at very different volumes. The detectors hear the bass
// raised towards this peak, by at most kMaxBoost; below kBassGate it is left
// alone, so near-silence never rattles.
constexpr float kBassTarget = 0.50f;
constexpr float kMaxBoost = 8.0f;
constexpr float kBassGate = 0.015f;

float soft_limit(float x) {
    constexpr float knee = 0.98f, range = 0.0195f;
    const float a = std::fabs(x);
    if (a <= knee) return x;
    return std::copysign(knee + range * (1.0f - std::exp(-(a - knee) / range)), x);
}
}  // namespace

void Engine::Biquad::bandpass(float hz, float q) {
    // RBJ band-pass with 0 dB gain at the centre frequency.
    const float w = kTwoPi * hz / kSampleRate;
    const float alpha = std::sin(w) / (2.0f * q);
    const float a0 = 1.0f + alpha;
    b0 = alpha / a0;
    b2 = -alpha / a0;
    a1 = -2.0f * std::cos(w) / a0;
    a2 = (1.0f - alpha) / a0;
}

Engine::Engine() {
    bass_.bandpass(60.0f, 0.6f);
    bass_steeper_.bandpass(60.0f, 0.6f);
    for (int i = 0; i < kEmitterCount; ++i) {
        const auto& spec = kEmitters[i];
        params_[i].freq_hz = spec.freq_hz;
        params_[i].q = spec.q;
        params_[i].threshold = spec.threshold;
        params_[i].decay_ms = spec.decay_ms;
        voices_[i].color.bandpass(spec.color_hz, spec.color_q);
        voices_[i].bass_hz = spec.freq_hz;
    }
}

float Engine::random01() {
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return static_cast<float>(rng_ >> 8) * (1.0f / 16777216.0f);
}

void Engine::reset_voices() {
    for (int i = 0; i < kEmitterCount; ++i) {
        Voice& v = voices_[i];
        v.detect.reset();
        v.color.reset();
        v.envelope = v.previous = v.intensity = v.gain = v.phase = 0;
        v.since_crossing = 0;
        v.sounding = false;
        activity_[i].store(0.0f, std::memory_order_relaxed);
    }
    lowpass_[0] = lowpass_[1] = 0;
    bass_.reset();
    bass_steeper_.reset();
    bass_peak_ = full_peak_ = 0;
    tail_frames_ = 0;
    quiet_ = true;
}

void Engine::idle() {
    if (!quiet_) reset_voices();
}

void Engine::process(float* buffer, size_t frames, int channels) {
    if (!buffer || channels < 1) return;

    const uint32_t requested = test_requests_.load(std::memory_order_acquire);
    if (requested != test_handled_.load(std::memory_order_relaxed)) {
        sweep_active_.store(true, std::memory_order_release);
        test_handled_.store(requested, std::memory_order_release);
        sweep_pos_ = 0;
        sweep_phase_ = 0;
    }
    bool sweeping = sweep_active_.load(std::memory_order_relaxed);
    const bool enabled = enabled_.load(std::memory_order_relaxed);
    if (!enabled && !sweeping && !tail_frames_) {
        idle();
        return;
    }
    quiet_ = false;

    const float deadening = std::clamp(deadening_.load(std::memory_order_relaxed), 0.0f, 1.0f);
    const float looseness = std::clamp(looseness_.load(std::memory_order_relaxed), 0.1f, 2.0f);
    const bool exterior = exterior_.load(std::memory_order_relaxed);

    struct Block {
        float threshold, target_gain, peak;
        const Sample* sample;
    } block[kEmitterCount];

    for (int i = 0; i < kEmitterCount; ++i) {
        EmitterParams& p = params_[i];
        Voice& v = voices_[i];
        const float freq = std::clamp(p.freq_hz.load(std::memory_order_relaxed), 25.0f, 120.0f);
        const float q = std::clamp(p.q.load(std::memory_order_relaxed), 0.7f, 20.0f);
        if (freq != v.freq || q != v.q) {
            v.freq = freq;
            v.q = q;
            v.detect.bandpass(freq, q);
        }
        const float decay = std::clamp(p.decay_ms.load(std::memory_order_relaxed), 20.0f, 2000.0f);
        if (decay != v.decay) {
            v.decay = decay;
            v.release = std::exp(-1.0f / (decay * 0.001f * kSampleRate));
        }
        // A loose car starts rattling earlier and louder; deadening does the
        // opposite on both counts.
        block[i].threshold =
            std::clamp(p.threshold.load(std::memory_order_relaxed), 0.01f, 1.0f) *
            (1.0f + 2.0f * deadening) / std::sqrt(looseness);
        const float camera = exterior ? kEmitters[i].exterior_gain : 1.0f;
        const float level = p.muted.load(std::memory_order_relaxed)
            ? 0.0f : std::clamp(p.level.load(std::memory_order_relaxed), 0.0f, 2.0f);
        block[i].target_gain = level * camera * looseness * (1.0f - 0.8f * deadening);
        block[i].peak = 0;
        block[i].sample = p.sample.load(std::memory_order_acquire);
    }

    const float lowpass_a = 1.0f - std::exp(-kTwoPi * kExteriorLowpassHz / kSampleRate);
    const float intensity_a = 1.0f - std::exp(-1.0f / (0.003f * kSampleRate));
    const float gain_a = 1.0f - std::exp(-1.0f / (0.010f * kSampleRate));
    const size_t sweep_frames = static_cast<size_t>(kSweepSeconds * kSampleRate);
    // The loudness memory fades over about four seconds.
    const float forget = std::exp(-1.0f / (4.0f * kSampleRate));

    for (size_t n = 0; n < frames; ++n) {
        float* frame = buffer + n * static_cast<size_t>(channels);
        float left = frame[0];
        float right = channels > 1 ? frame[1] : frame[0];
        float tone = 0.0f;

        if (sweeping) {
            const float t = static_cast<float>(sweep_pos_) / static_cast<float>(sweep_frames);
            const float hz = kSweepStartHz * std::pow(kSweepEndHz / kSweepStartHz, t);
            sweep_phase_ += hz / kSampleRate;
            if (sweep_phase_ >= 1.0f) sweep_phase_ -= 1.0f;
            const float fade = std::min({1.0f, t * 20.0f, (1.0f - t) * 20.0f});
            tone = kSweepAmplitude * fade * std::sin(kTwoPi * sweep_phase_);
            // The test drives the detectors on its own, whatever is playing.
            left = right = tone;
            if (++sweep_pos_ >= sweep_frames) {
                sweeping = false;
                sweep_active_.store(false, std::memory_order_release);
                tail_frames_ = static_cast<size_t>(kSampleRate);
            }
        } else {
            if (tail_frames_) --tail_frames_;
            if (!enabled) left = right = 0.0f;
        }
        const float mono = 0.5f * (left + right);
        const float loudest = std::max(std::fabs(left), std::fabs(right));
        const float bass = std::fabs(
            bass_steeper_.run(bass_.run(std::isfinite(loudest) ? mono : 0.0f)));
        // One-sided bass is measured by its own level, not the halved mix.
        const float side = std::fabs(left - right) > std::fabs(mono) ? 2.0f : 1.0f;
        bass_peak_ = std::max(std::min(bass * side, 1.0f), bass_peak_ * forget);
        if (bass_peak_ < 1.0e-8f) bass_peak_ = 0.0f;
        full_peak_ = std::max(std::isfinite(loudest) ? std::min(loudest, 1.0f) : 0.0f,
                              full_peak_ * forget);
        if (full_peak_ < 1.0e-8f) full_peak_ = 0.0f;
        // A source with next to no bass (speech, a high tone) is left alone.
        const float boost = sweeping || bass_peak_ < kBassGate || bass_peak_ < 0.1f * full_peak_
            ? 1.0f : std::clamp(kBassTarget / bass_peak_, 1.0f, kMaxBoost);

        float bus_left = 0.0f, bus_right = 0.0f;
        for (int i = 0; i < kEmitterCount; ++i) {
            const EmitterSpec& spec = kEmitters[i];
            Voice& v = voices_[i];
            const float input = spec.input == Channel::Left ? left
                : spec.input == Channel::Right ? right : mono;
            const float band =
                v.detect.run(std::isfinite(input) ? input * boost : 0.0f);

            v.envelope = std::max(std::fabs(band), v.envelope * v.release);
            if (v.envelope < 1.0e-8f) v.envelope = 0.0f;
            const float overshoot = std::clamp(
                (v.envelope / block[i].threshold - 1.0f) * 0.5f, 0.0f, 1.0f);
            v.intensity += (overshoot - v.intensity) * intensity_a;
            v.gain += (block[i].target_gain - v.gain) * gain_a;

            // Follow the pitch of the bass note: rising zero crossings
            // resynchronise the modulation, and it runs on freely in between.
            bool new_cycle = false;
            ++v.since_crossing;
            if (v.previous <= 0.0f && band > 0.0f &&
                v.envelope > 0.5f * block[i].threshold) {
                const float hz = kSampleRate / static_cast<float>(v.since_crossing);
                if (hz >= 20.0f && hz <= 140.0f) {
                    v.bass_hz += (hz - v.bass_hz) * 0.5f;
                    new_cycle = v.phase > 0.5f;
                    v.phase = 0.0f;
                }
                v.since_crossing = 0;
            }
            v.previous = band;
            v.phase += v.bass_hz / kSampleRate;
            if (v.phase >= 1.0f) {
                v.phase -= 1.0f;
                new_cycle = true;
            }
            if (new_cycle) {
                v.jitter = random01() * 0.08f;
                v.burst = 0.65f + 0.7f * random01();
            }

            if (v.intensity < 0.001f) {
                v.sounding = false;
                continue;
            }
            if (!v.sounding) {
                v.sounding = true;
                v.sample_pos = 0;
            }
            block[i].peak = std::max(block[i].peak,
                                     v.intensity * std::min(1.0f, v.gain));

            // One contact burst per bass cycle over a faint continuous buzz.
            float cycle = v.phase - v.jitter;
            if (cycle < 0.0f) cycle += 1.0f;
            const float width = 0.15f + 0.30f * v.intensity;
            float hit = cycle < width ? 1.0f - cycle / width : 0.0f;
            hit = hit * hit * v.burst + 0.06f;
            const float noise = v.color.run(random01() * 2.0f - 1.0f) * 2.5f;
            float voice = noise * hit;
            if (const Sample* s = block[i].sample; s && s->data && s->frames) {
                if (v.sample_pos >= s->frames) v.sample_pos = 0;
                voice += s->data[v.sample_pos++] * (0.4f + 0.6f * hit);
            }
            voice *= v.intensity * v.gain * kVoiceGain;
            bus_left += voice * spec.pan_left;
            bus_right += voice * spec.pan_right;
        }

        if (exterior) {
            lowpass_[0] += (bus_left - lowpass_[0]) * lowpass_a;
            lowpass_[1] += (bus_right - lowpass_[1]) * lowpass_a;
            bus_left = lowpass_[0];
            bus_right = lowpass_[1];
        }

        if (channels == 1) {
            frame[0] = soft_limit(frame[0] + tone + 0.5f * (bus_left + bus_right));
        } else {
            frame[0] = soft_limit(frame[0] + tone + bus_left);
            frame[1] = soft_limit(frame[1] + tone + bus_right);
            for (int ch = 2; ch < channels; ++ch) {
                frame[ch] = soft_limit(frame[ch] + tone + 0.5f * (bus_left + bus_right));
            }
        }
    }

    for (int i = 0; i < kEmitterCount; ++i) {
        activity_[i].store(block[i].peak, std::memory_order_relaxed);
        frequency_[i].store(voices_[i].bass_hz, std::memory_order_relaxed);
    }
}

}  // namespace bridge::rattle
