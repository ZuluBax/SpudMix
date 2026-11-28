// Effect chains for input strips and output buses.
//
// Settings are atomics written by the control thread; the RT thread reads them
// at the start of each block and only re-designs filters when a value changed.
// The knob scale (0..10) mirrors VoiceMeeter so it feels familiar.
//
// Strip chain: denoiser -> gate -> 3-band EQ -> compressor -> delay -> reverb
// Bus chain:   3-band EQ -> (bus fader, in MixerCore) -> limiter
#pragma once

#include "effects/Denoiser.hpp"
#include "effects/Dsp.hpp"

#include <array>
#include <atomic>
#include <cstdint>

namespace spudmix {

inline constexpr float kEqMinDb = -12.0F;
inline constexpr float kEqMaxDb = 12.0F;
inline constexpr float kKnobMax = 10.0F;
inline constexpr float kLimiterCeilingDb = -1.0F;

struct EqSettings {
    std::atomic<float> low{0.0F}, mid{0.0F}, high{0.0F};  // dB
};

class StripFx {
public:
    StripFx();

    EqSettings eq;
    std::atomic<float> denoise{0.0F}, gate{0.0F}, comp{0.0F}, delay{0.0F}, reverb{0.0F};  // 0..10

    [[nodiscard]] static bool denoiseAvailable();
    // True if any effect is switched on (otherwise the strip skips all FX work).
    [[nodiscard]] bool active() const;
    void process(float* l, float* r, std::uint32_t n, float sampleRate);  // RT

private:
    struct Snapshot {
        float low = 0, mid = 0, high = 0, gate = 0, comp = 0, delay = 0, reverb = 0, rate = 0;
        bool operator==(const Snapshot&) const = default;
    };
    void reconfigure(const Snapshot& s);

    Snapshot applied_{};
    std::array<std::array<dsp::Biquad, 3>, 2> eqFilters_{};
    dsp::Denoiser denoiseL_, denoiseR_;
    dsp::Gate gateFx_;
    dsp::Compressor compFx_;
    dsp::Delay delayFx_;
    dsp::Reverb reverbFx_;
};

class BusFx {
public:
    EqSettings eq;
    std::atomic<bool> limiter{true};  // on by default: protects ears and speakers

    [[nodiscard]] bool eqActive() const;
    void processEq(float* l, float* r, std::uint32_t n, float sampleRate);       // RT
    void processLimiter(float* l, float* r, std::uint32_t n, float sampleRate);  // RT

private:
    std::array<float, 4> applied_{-1, -1, -1, -1};  // low, mid, high, rate
    std::array<std::array<dsp::Biquad, 3>, 2> eqFilters_{};
    dsp::Limiter limiterFx_;
    float limiterRate_ = 0.0F;
};

// Shared EQ design, so strip and bus EQ sound the same.
void designEq(std::array<std::array<dsp::Biquad, 3>, 2>& filters, float low, float mid, float high,
              float sampleRate);

}  // namespace spudmix
