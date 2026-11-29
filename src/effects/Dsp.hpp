// Small real-time DSP building blocks used by SpudMix's effects.
//
// Everything here is RT-safe once constructed: no allocation, locks or I/O in
// process()/tick(). Buffers are sized in constructors for the highest sample
// rate we support (kMaxSampleRate).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace spudmix::dsp {

inline constexpr float kPi = 3.14159265358979F;
inline constexpr std::uint32_t kMaxSampleRate = 192000;

inline float dbToGain(float db) { return std::exp(db * 0.11512925F); }  // 10^(db/20)
inline float gainToDb(float g) { return g > 1e-9F ? 20.0F * std::log10(g) : -180.0F; }

// One-pole smoothing coefficient for a time constant in milliseconds.
inline float timeCoef(float ms, float sampleRate) {
    return ms <= 0.0F ? 0.0F : std::exp(-1.0F / (0.001F * ms * sampleRate));
}

// ---------------------------------------------------------------------------
// Biquad filter (RBJ "Audio EQ Cookbook" formulas), transposed direct form II.
class Biquad {
public:
    enum class Type { LowShelf, Peaking, HighShelf, HighPass, LowPass };

    void design(Type type, float freq, float gainDb, float q, float sampleRate) {
        const float a = std::pow(10.0F, gainDb / 40.0F);
        const float w0 = 2.0F * kPi * std::min(freq, 0.45F * sampleRate) / sampleRate;
        const float cw = std::cos(w0);
        const float sw = std::sin(w0);
        const float alpha = sw / (2.0F * q);
        float b0 = 1, b1 = 0, b2 = 0, a0 = 1, a1 = 0, a2 = 0;
        switch (type) {
            case Type::Peaking:
                b0 = 1 + alpha * a; b1 = -2 * cw; b2 = 1 - alpha * a;
                a0 = 1 + alpha / a; a1 = -2 * cw; a2 = 1 - alpha / a;
                break;
            case Type::LowShelf: {
                const float k = 2 * std::sqrt(a) * alpha;
                b0 = a * ((a + 1) - (a - 1) * cw + k); b1 = 2 * a * ((a - 1) - (a + 1) * cw);
                b2 = a * ((a + 1) - (a - 1) * cw - k); a0 = (a + 1) + (a - 1) * cw + k;
                a1 = -2 * ((a - 1) + (a + 1) * cw);    a2 = (a + 1) + (a - 1) * cw - k;
                break;
            }
            case Type::HighShelf: {
                const float k = 2 * std::sqrt(a) * alpha;
                b0 = a * ((a + 1) + (a - 1) * cw + k); b1 = -2 * a * ((a - 1) + (a + 1) * cw);
                b2 = a * ((a + 1) + (a - 1) * cw - k); a0 = (a + 1) - (a - 1) * cw + k;
                a1 = 2 * ((a - 1) - (a + 1) * cw);     a2 = (a + 1) - (a - 1) * cw - k;
                break;
            }
            case Type::HighPass:  // gainDb ignored
                b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = (1 + cw) / 2;
                a0 = 1 + alpha;    a1 = -2 * cw;   a2 = 1 - alpha;
                break;
            case Type::LowPass:   // gainDb ignored
                b0 = (1 - cw) / 2; b1 = 1 - cw;    b2 = (1 - cw) / 2;
                a0 = 1 + alpha;    a1 = -2 * cw;   a2 = 1 - alpha;
                break;
        }
        b0_ = b0 / a0; b1_ = b1 / a0; b2_ = b2 / a0; a1_ = a1 / a0; a2_ = a2 / a0;
    }

    float tick(float x) {
        const float y = b0_ * x + z1_;
        z1_ = b1_ * x - a1_ * y + z2_;
        z2_ = b2_ * x - a2_ * y;
        return y;
    }

    void reset() { z1_ = z2_ = 0.0F; }

private:
    float b0_ = 1, b1_ = 0, b2_ = 0, a1_ = 0, a2_ = 0;
    float z1_ = 0, z2_ = 0;
};

// ---------------------------------------------------------------------------
// Low cut (high-pass), 24 dB/octave: two cascaded biquads with the Q values of
// a 4th-order Butterworth, so the pass band stays flat (no bump at the corner).
// Removes rumble, desk bumps and hum below the corner frequency.
class LowCut {
public:
    void configure(float freq, float sampleRate) {
        for (auto& ch : stages_) {
            ch[0].design(Biquad::Type::HighPass, freq, 0.0F, 0.5411961F, sampleRate);
            ch[1].design(Biquad::Type::HighPass, freq, 0.0F, 1.3065630F, sampleRate);
        }
    }
    void process(float* l, float* r, std::uint32_t n) {
        for (std::uint32_t i = 0; i < n; ++i) {
            l[i] = stages_[0][1].tick(stages_[0][0].tick(l[i]));
            r[i] = stages_[1][1].tick(stages_[1][0].tick(r[i]));
        }
    }
    void reset() { for (auto& ch : stages_) for (auto& f : ch) f.reset(); }

private:
    std::array<std::array<Biquad, 2>, 2> stages_{};
};

// ---------------------------------------------------------------------------
// De-esser (dynamic treble cut). A high-pass copy of the signal is only used
// to DETECT sibilance ("sss", "sh"). While it is louder than the threshold, a
// high-shelf filter turns the treble down; otherwise the shelf sits at 0 dB,
// which passes the signal through exactly. (Subtracting a filtered copy does
// not work: the filter's phase shift lets most of the "sss" through.)
class DeEsser {
public:
    static constexpr float kRatio = 4.0F;
    static constexpr float kMaxReductionDb = 18.0F;
    static constexpr std::uint32_t kUpdateEvery = 16;  // samples between shelf updates

    void configure(float freq, float thresholdDb, float sampleRate) {
        for (auto& f : detect_) f.design(Biquad::Type::HighPass, freq, 0.0F, 0.7071068F, sampleRate);
        freq_ = freq;
        rate_ = sampleRate;
        thresholdDb_ = thresholdDb;
        attack_ = timeCoef(1.0F, sampleRate);
        release_ = timeCoef(60.0F, sampleRate);
        designShelf(appliedCut_);
    }
    void process(float* l, float* r, std::uint32_t n) {
        for (std::uint32_t i = 0; i < n; ++i) {
            const float level = std::max(std::fabs(detect_[0].tick(l[i])), std::fabs(detect_[1].tick(r[i])));
            const float c = level > env_ ? attack_ : release_;
            env_ = c * env_ + (1.0F - c) * level;
            if (++sinceUpdate_ >= kUpdateEvery) {
                sinceUpdate_ = 0;
                const float over = gainToDb(env_) - thresholdDb_;
                const float cut = over > 0.0F ? std::min(over * (1.0F - 1.0F / kRatio), kMaxReductionDb) : 0.0F;
                if (std::fabs(cut - appliedCut_) > 0.05F || (cut == 0.0F && appliedCut_ != 0.0F)) designShelf(cut);
            }
            l[i] = shelf_[0].tick(l[i]);
            r[i] = shelf_[1].tick(r[i]);
        }
    }
    [[nodiscard]] float reductionDb() const { return appliedCut_; }
    void reset() {
        env_ = 0.0F;
        sinceUpdate_ = 0;
        for (auto& f : detect_) f.reset();
        for (auto& f : shelf_) f.reset();
        designShelf(0.0F);
    }

private:
    void designShelf(float cutDb) {
        appliedCut_ = cutDb;
        // Shelf corner a little below the detector, so the whole "sss" band is covered.
        for (auto& f : shelf_) f.design(Biquad::Type::HighShelf, freq_ * 0.8F, -cutDb, 0.7071068F, rate_);
    }
    std::array<Biquad, 2> detect_{}, shelf_{};
    float freq_ = 6000.0F, rate_ = 48000.0F, thresholdDb_ = 0.0F, attack_ = 0.0F, release_ = 0.0F;
    float env_ = 0.0F, appliedCut_ = 0.0F;
    std::uint32_t sinceUpdate_ = 0;
};

// ---------------------------------------------------------------------------
// Stereo-linked noise gate: closes (silences) when the level stays below the
// threshold for longer than the hold time.
class Gate {
public:
    void configure(float thresholdDb, float sampleRate, float releaseMs = 100.0F) {
        open_ = dbToGain(thresholdDb);
        holdSamples_ = static_cast<std::uint32_t>(0.05F * sampleRate);  // 50 ms hold
        attack_ = timeCoef(1.0F, sampleRate);
        release_ = timeCoef(releaseMs, sampleRate);
    }
    void process(float* l, float* r, std::uint32_t n) {
        for (std::uint32_t i = 0; i < n; ++i) {
            const float level = std::max(std::fabs(l[i]), std::fabs(r[i]));
            if (level >= open_) holdLeft_ = holdSamples_;
            else if (holdLeft_ > 0) --holdLeft_;
            const float target = holdLeft_ > 0 ? 1.0F : 0.0F;
            const float c = target > gain_ ? attack_ : release_;
            gain_ = c * gain_ + (1.0F - c) * target;
            l[i] *= gain_;
            r[i] *= gain_;
        }
    }
    void reset() { gain_ = 0.0F; holdLeft_ = 0; }

private:
    float open_ = 0.0F, attack_ = 0.0F, release_ = 0.0F, gain_ = 0.0F;
    std::uint32_t holdSamples_ = 0, holdLeft_ = 0;
};

// ---------------------------------------------------------------------------
// Stereo-linked feed-forward compressor with peak detector and makeup gain.
class Compressor {
public:
    void configure(float thresholdDb, float ratio, float attackMs, float releaseMs, float makeupDb,
                   float sampleRate) {
        thresholdDb_ = thresholdDb;
        slope_ = 1.0F - 1.0F / std::max(ratio, 1.0F);
        attack_ = timeCoef(attackMs, sampleRate);
        release_ = timeCoef(releaseMs, sampleRate);
        makeupDb_ = makeupDb;
    }
    void process(float* l, float* r, std::uint32_t n) {
        for (std::uint32_t i = 0; i < n; ++i) {
            const float level = std::max(std::fabs(l[i]), std::fabs(r[i]));
            const float c = level > env_ ? attack_ : release_;
            env_ = c * env_ + (1.0F - c) * level;
            const float over = gainToDb(env_) - thresholdDb_;
            const float g = dbToGain((over > 0.0F ? -over * slope_ : 0.0F) + makeupDb_);
            l[i] *= g;
            r[i] *= g;
        }
    }
    void reset() { env_ = 0.0F; }

private:
    float thresholdDb_ = 0.0F, slope_ = 0.0F, attack_ = 0.0F, release_ = 0.0F, makeupDb_ = 0.0F;
    float env_ = 0.0F;
};

// ---------------------------------------------------------------------------
// Brick-wall peak limiter. The gain drops instantly to whatever keeps the
// sample under the ceiling, so the output can NEVER exceed it; it then
// recovers smoothly. Protects ears and speakers.
class Limiter {
public:
    void configure(float ceilingDb, float sampleRate) {
        ceiling_ = dbToGain(ceilingDb);
        release_ = timeCoef(80.0F, sampleRate);
    }
    void reset() { gain_ = 1.0F; }
    void process(float* l, float* r, std::uint32_t n) {
        for (std::uint32_t i = 0; i < n; ++i) {
            const float level = std::max(std::fabs(l[i]), std::fabs(r[i]));
            const float target = level > ceiling_ ? ceiling_ / level : 1.0F;
            gain_ = target < gain_ ? target : release_ * gain_ + (1.0F - release_) * target;
            gain_ = std::min(gain_, target);  // never above what this sample allows
            l[i] *= gain_;
            r[i] *= gain_;
        }
    }

private:
    float ceiling_ = 1.0F, release_ = 0.0F, gain_ = 1.0F;
};

// ---------------------------------------------------------------------------
// Stereo feedback delay ("echo"), fixed maximum length allocated up front.
class Delay {
public:
    static constexpr float kMaxSeconds = 0.5F;
    Delay() : bufL_(static_cast<std::size_t>(kMaxSeconds * kMaxSampleRate) + 1, 0.0F), bufR_(bufL_) {}

    void configure(float timeMs, float feedback, float sampleRate) {
        const auto want = static_cast<std::size_t>(timeMs * 0.001F * sampleRate);
        length_ = std::clamp<std::size_t>(want, 1, bufL_.size());
        feedback_ = std::clamp(feedback, 0.0F, 0.9F);
        if (pos_ >= length_) pos_ = 0;
    }
    // Adds the echo on top of the dry signal: out = in + wet * echo.
    void process(float* l, float* r, std::uint32_t n, float wet) {
        for (std::uint32_t i = 0; i < n; ++i) {
            const float dl = bufL_[pos_];
            const float dr = bufR_[pos_];
            bufL_[pos_] = l[i] + dl * feedback_;
            bufR_[pos_] = r[i] + dr * feedback_;
            if (++pos_ >= length_) pos_ = 0;
            l[i] += wet * dl;
            r[i] += wet * dr;
        }
    }
    void reset() {
        std::fill(bufL_.begin(), bufL_.end(), 0.0F);
        std::fill(bufR_.begin(), bufR_.end(), 0.0F);
    }

private:
    std::vector<float> bufL_, bufR_;
    std::size_t length_ = 1, pos_ = 0;
    float feedback_ = 0.0F;
};

// ---------------------------------------------------------------------------
// Reverb: the classic public-domain "Freeverb" design by Jezar at Dreampoint
// (8 parallel damped comb filters + 4 series all-pass filters per channel).
// Delay lengths are tuned for 44.1 kHz and scaled to the actual rate.
class Reverb {
public:
    Reverb() {
        const float maxScale = static_cast<float>(kMaxSampleRate) / 44100.0F;
        for (std::size_t c = 0; c < kCombs; ++c) {
            const auto len = static_cast<std::size_t>((kCombTuning[c] + kSpread) * maxScale) + 1;
            combL_[c].buf.assign(len, 0.0F);
            combR_[c].buf.assign(len, 0.0F);
        }
        for (std::size_t a = 0; a < kAllpasses; ++a) {
            const auto len = static_cast<std::size_t>((kAllpassTuning[a] + kSpread) * maxScale) + 1;
            apL_[a].buf.assign(len, 0.0F);
            apR_[a].buf.assign(len, 0.0F);
        }
        configure(48000.0F);
    }

    void configure(float sampleRate, float roomSize = 0.75F, float damping = 0.4F) {
        const float scale = sampleRate / 44100.0F;
        const float feedback = roomSize * 0.28F + 0.7F;
        const float damp = damping * 0.4F;
        for (std::size_t c = 0; c < kCombs; ++c) {
            combL_[c].set(static_cast<std::size_t>(kCombTuning[c] * scale), feedback, damp);
            combR_[c].set(static_cast<std::size_t>((kCombTuning[c] + kSpread) * scale), feedback, damp);
        }
        for (std::size_t a = 0; a < kAllpasses; ++a) {
            apL_[a].set(static_cast<std::size_t>(kAllpassTuning[a] * scale));
            apR_[a].set(static_cast<std::size_t>((kAllpassTuning[a] + kSpread) * scale));
        }
    }

    // Adds reverb on top of the dry signal: out = in + wet * reverb.
    void process(float* l, float* r, std::uint32_t n, float wet) {
        for (std::uint32_t i = 0; i < n; ++i) {
            const float input = (l[i] + r[i]) * 0.015F;
            float outL = 0.0F, outR = 0.0F;
            for (std::size_t c = 0; c < kCombs; ++c) {
                outL += combL_[c].tick(input);
                outR += combR_[c].tick(input);
            }
            for (std::size_t a = 0; a < kAllpasses; ++a) {
                outL = apL_[a].tick(outL);
                outR = apR_[a].tick(outR);
            }
            l[i] += wet * outL * 3.0F;
            r[i] += wet * outR * 3.0F;
        }
    }

    void reset() {
        for (auto* set : {&combL_, &combR_}) for (auto& c : *set) { std::fill(c.buf.begin(), c.buf.end(), 0.0F); c.store = 0; }
        for (auto* set : {&apL_, &apR_}) for (auto& a : *set) std::fill(a.buf.begin(), a.buf.end(), 0.0F);
    }

private:
    static constexpr std::size_t kCombs = 8;
    static constexpr std::size_t kAllpasses = 4;
    static constexpr float kSpread = 23.0F;
    static constexpr std::array<float, kCombs> kCombTuning{1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
    static constexpr std::array<float, kAllpasses> kAllpassTuning{556, 441, 341, 225};

    struct Comb {
        std::vector<float> buf;
        std::size_t len = 1, pos = 0;
        float feedback = 0, damp1 = 0, damp2 = 1, store = 0;
        void set(std::size_t l, float fb, float damp) {
            len = std::clamp<std::size_t>(l, 1, buf.size());
            if (pos >= len) pos = 0;
            feedback = fb; damp1 = damp; damp2 = 1.0F - damp;
        }
        float tick(float x) {
            const float y = buf[pos];
            store = y * damp2 + store * damp1;
            buf[pos] = x + store * feedback;
            if (++pos >= len) pos = 0;
            return y;
        }
    };
    struct Allpass {
        std::vector<float> buf;
        std::size_t len = 1, pos = 0;
        void set(std::size_t l) {
            len = std::clamp<std::size_t>(l, 1, buf.size());
            if (pos >= len) pos = 0;
        }
        float tick(float x) {
            const float b = buf[pos];
            buf[pos] = x + b * 0.5F;
            if (++pos >= len) pos = 0;
            return b - x;
        }
    };
    std::array<Comb, kCombs> combL_{}, combR_{};
    std::array<Allpass, kAllpasses> apL_{}, apR_{};
};

}  // namespace spudmix::dsp
