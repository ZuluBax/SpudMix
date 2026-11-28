#include "effects/ChannelFx.hpp"

namespace spudmix {

namespace {
constexpr auto relaxed = std::memory_order_relaxed;
constexpr float kLowShelfHz = 120.0F;
constexpr float kMidHz = 1200.0F;
constexpr float kHighShelfHz = 6000.0F;
}  // namespace

void designEq(std::array<std::array<dsp::Biquad, 3>, 2>& filters, float low, float mid, float high,
              float sampleRate) {
    for (auto& ch : filters) {
        ch[0].design(dsp::Biquad::Type::LowShelf, kLowShelfHz, low, 0.707F, sampleRate);
        ch[1].design(dsp::Biquad::Type::Peaking, kMidHz, mid, 0.8F, sampleRate);
        ch[2].design(dsp::Biquad::Type::HighShelf, kHighShelfHz, high, 0.707F, sampleRate);
    }
}

StripFx::StripFx() = default;

bool StripFx::denoiseAvailable() { return dsp::RnnoiseLibrary::instance().available(); }

bool StripFx::active() const {
    return eq.low.load(relaxed) != 0.0F || eq.mid.load(relaxed) != 0.0F || eq.high.load(relaxed) != 0.0F ||
           denoise.load(relaxed) > 0.0F || gate.load(relaxed) > 0.0F || comp.load(relaxed) > 0.0F ||
           delay.load(relaxed) > 0.0F || reverb.load(relaxed) > 0.0F;
}

// Knob (0..10) to real settings. Kept in one place so the behaviour is easy to tune.
void StripFx::reconfigure(const Snapshot& s) {
    designEq(eqFilters_, s.low, s.mid, s.high, s.rate);
    gateFx_.configure(-80.0F + 5.0F * s.gate, s.rate);  // knob 1 = -75 dB ... 10 = -30 dB
    const float threshold = -3.0F * s.comp;              // knob 10 = -30 dB
    const float ratio = 1.0F + 0.5F * s.comp;            // knob 10 = 6:1
    const float makeup = -threshold * (1.0F - 1.0F / ratio) * 0.5F;
    compFx_.configure(threshold, ratio, 5.0F, 120.0F, makeup, s.rate);
    delayFx_.configure(300.0F, 0.35F, s.rate);
    reverbFx_.configure(s.rate);
    // Switching an effect on starts it from silence, not from stale state.
    if (s.gate > 0 && applied_.gate == 0) gateFx_.reset();
    if (s.comp > 0 && applied_.comp == 0) compFx_.reset();
    if (s.delay > 0 && applied_.delay == 0) delayFx_.reset();
    if (s.reverb > 0 && applied_.reverb == 0) reverbFx_.reset();
    if (s.rate != applied_.rate) {
        for (auto& ch : eqFilters_) for (auto& f : ch) f.reset();
    }
    applied_ = s;
}

void StripFx::process(float* l, float* r, std::uint32_t n, float sampleRate) {
    const Snapshot s{eq.low.load(relaxed), eq.mid.load(relaxed), eq.high.load(relaxed), gate.load(relaxed),
                     comp.load(relaxed),   delay.load(relaxed),  reverb.load(relaxed),  sampleRate};
    if (!(s == applied_)) reconfigure(s);

    const float dn = denoise.load(relaxed);
    if (dn > 0.0F && sampleRate == dsp::Denoiser::kRequiredRate) {
        denoiseL_.process(l, n, dn / kKnobMax);
        denoiseR_.process(r, n, dn / kKnobMax);
    }
    if (s.gate > 0.0F) gateFx_.process(l, r, n);
    if (s.low != 0.0F || s.mid != 0.0F || s.high != 0.0F) {
        for (std::uint32_t i = 0; i < n; ++i) {
            for (auto& f : eqFilters_[0]) l[i] = f.tick(l[i]);
            for (auto& f : eqFilters_[1]) r[i] = f.tick(r[i]);
        }
    }
    if (s.comp > 0.0F) compFx_.process(l, r, n);
    if (s.delay > 0.0F) delayFx_.process(l, r, n, 0.6F * s.delay / kKnobMax);
    if (s.reverb > 0.0F) reverbFx_.process(l, r, n, 0.6F * s.reverb / kKnobMax);
}

bool BusFx::eqActive() const {
    return eq.low.load(relaxed) != 0.0F || eq.mid.load(relaxed) != 0.0F || eq.high.load(relaxed) != 0.0F;
}

void BusFx::processEq(float* l, float* r, std::uint32_t n, float sampleRate) {
    const std::array<float, 4> want{eq.low.load(relaxed), eq.mid.load(relaxed), eq.high.load(relaxed), sampleRate};
    if (want != applied_) {
        designEq(eqFilters_, want[0], want[1], want[2], sampleRate);
        applied_ = want;
    }
    for (std::uint32_t i = 0; i < n; ++i) {
        for (auto& f : eqFilters_[0]) l[i] = f.tick(l[i]);
        for (auto& f : eqFilters_[1]) r[i] = f.tick(r[i]);
    }
}

void BusFx::processLimiter(float* l, float* r, std::uint32_t n, float sampleRate) {
    if (sampleRate != limiterRate_) {
        limiterFx_.configure(kLimiterCeilingDb, sampleRate);
        limiterRate_ = sampleRate;
    }
    limiterFx_.process(l, r, n);
}

}  // namespace spudmix
