#include "effects/ChannelFx.hpp"

#include <algorithm>

namespace spudmix {

namespace {
constexpr auto relaxed = std::memory_order_relaxed;
constexpr float kLowShelfHz = 120.0F;
constexpr float kMidHz = 1200.0F;
constexpr float kHighShelfHz = 6000.0F;

constexpr std::size_t idx(StripEffect e) { return static_cast<std::size_t>(e); }
constexpr std::size_t idx(FxParam p) { return static_cast<std::size_t>(p); }
}  // namespace

std::optional<StripEffect> stripEffectByName(std::string_view name) {
    for (std::size_t i = 0; i < kStripEffectCount; ++i) {
        if (kStripEffectNames[i] == name) return static_cast<StripEffect>(i);
    }
    return std::nullopt;
}

std::optional<FxParam> fxParamByName(StripEffect effect, std::string_view key) {
    for (std::size_t i = 0; i < kFxParamCount; ++i) {
        if (kFxParamSpecs[i].effect == effect && kFxParamSpecs[i].key == key) return static_cast<FxParam>(i);
    }
    return std::nullopt;
}

bool knobResetsCustom(StripEffect effect) {
    return effect == StripEffect::LowCut || effect == StripEffect::Gate || effect == StripEffect::Comp ||
           effect == StripEffect::DeEss;
}

std::optional<EqBandType> eqBandTypeByName(std::string_view name) {
    for (std::size_t i = 0; i < kEqBandTypeNames.size(); ++i) {
        if (kEqBandTypeNames[i] == name) return static_cast<EqBandType>(i);
    }
    return std::nullopt;
}

void designEq(std::array<std::array<dsp::Biquad, 3>, 2>& filters, float low, float mid, float high,
              float sampleRate) {
    for (auto& ch : filters) {
        ch[0].design(dsp::Biquad::Type::LowShelf, kLowShelfHz, low, 0.707F, sampleRate);
        ch[1].design(dsp::Biquad::Type::Peaking, kMidHz, mid, 0.8F, sampleRate);
        ch[2].design(dsp::Biquad::Type::HighShelf, kHighShelfHz, high, 0.707F, sampleRate);
    }
}

// ---- StripFx ---------------------------------------------------------------

StripFx::StripFx() {
    for (std::size_t e = 0; e < kStripEffectCount; ++e) applyAuto(static_cast<StripEffect>(e));
}

bool StripFx::denoiseAvailable() { return dsp::RnnoiseLibrary::instance().available(); }

float StripFx::knob(StripEffect effect) const { return knobs_[idx(effect)].load(relaxed); }

void StripFx::setKnob(StripEffect effect, float value) {
    knobs_[idx(effect)].store(value, relaxed);
    if (knobResetsCustom(effect)) custom_[idx(effect)].store(false, relaxed);
    if (!custom(effect)) applyAuto(effect);
}

void StripFx::setParam(FxParam p, float value) {
    custom_[idx(kFxParamSpecs[idx(p)].effect)].store(true, relaxed);
    params_[idx(p)].store(value, relaxed);
}

void StripFx::clearCustom(StripEffect effect) {
    custom_[idx(effect)].store(false, relaxed);
    applyAuto(effect);
}

bool StripFx::custom(StripEffect effect) const { return custom_[idx(effect)].load(relaxed); }
float StripFx::param(FxParam p) const { return params_[idx(p)].load(relaxed); }

// The knob (0..10) -> real settings mapping, in one place so it is easy to tune.
// A knob at 0 (off) shows the settings it would have at 1.
void StripFx::applyAuto(StripEffect effect) {
    const float k = std::max(knob(effect), 1.0F);
    const auto set = [this](FxParam p, float v) { params_[idx(p)].store(v, relaxed); };
    switch (effect) {
        case StripEffect::LowCut:
            set(FxParam::LowCutFreq, 30.0F + 20.0F * k);  // 1 = 50 Hz ... 10 = 230 Hz
            break;
        case StripEffect::Gate:
            set(FxParam::GateThreshold, -80.0F + 5.0F * k);  // 1 = -75 dB ... 10 = -30 dB
            set(FxParam::GateRelease, 100.0F);
            break;
        case StripEffect::Comp: {
            const float threshold = -3.0F * k;  // 10 = -30 dB
            const float ratio = 1.0F + 0.5F * k;  // 10 = 6:1
            set(FxParam::CompThreshold, threshold);
            set(FxParam::CompRatio, ratio);
            set(FxParam::CompAttack, 5.0F);
            set(FxParam::CompRelease, 120.0F);
            set(FxParam::CompMakeup, -threshold * (1.0F - 1.0F / ratio) * 0.5F);
            break;
        }
        case StripEffect::DeEss:
            set(FxParam::DeEssFreq, 6000.0F);
            set(FxParam::DeEssThreshold, -5.0F - 3.5F * k);  // 1 = -8.5 dB ... 10 = -40 dB
            break;
        case StripEffect::Delay:  // knob = mix level only
            set(FxParam::DelayTime, 300.0F);
            set(FxParam::DelayFeedback, 35.0F);
            break;
        case StripEffect::Reverb:  // knob = mix level only
            set(FxParam::ReverbSize, 75.0F);
            set(FxParam::ReverbDamping, 40.0F);
            break;
        case StripEffect::Limiter:
            set(FxParam::LimiterCeiling, kLimiterCeilingDb);
            break;
        default:
            break;
    }
}

bool StripFx::active() const {
    return eq.low.load(relaxed) != 0.0F || eq.mid.load(relaxed) != 0.0F || eq.high.load(relaxed) != 0.0F ||
           std::any_of(knobs_.begin(), knobs_.end(), [](const std::atomic<float>& k) { return k.load(relaxed) > 0.0F; });
}

void StripFx::reconfigure(const Snapshot& s) {
    const auto p = [&s](FxParam x) { return s.params[idx(x)]; };
    designEq(eqFilters_, s.low, s.mid, s.high, s.rate);
    lowCutFx_.configure(p(FxParam::LowCutFreq), s.rate);
    gateFx_.configure(p(FxParam::GateThreshold), s.rate, p(FxParam::GateRelease));
    compFx_.configure(p(FxParam::CompThreshold), p(FxParam::CompRatio), p(FxParam::CompAttack),
                      p(FxParam::CompRelease), p(FxParam::CompMakeup), s.rate);
    deEssFx_.configure(p(FxParam::DeEssFreq), p(FxParam::DeEssThreshold), s.rate);
    delayFx_.configure(p(FxParam::DelayTime), p(FxParam::DelayFeedback) / 100.0F, s.rate);
    reverbFx_.configure(s.rate, p(FxParam::ReverbSize) / 100.0F, p(FxParam::ReverbDamping) / 100.0F);
    limiterFx_.configure(p(FxParam::LimiterCeiling), s.rate);
    if (s.rate != applied_.rate) {
        for (auto& ch : eqFilters_) for (auto& f : ch) f.reset();
        lowCutFx_.reset();
        deEssFx_.reset();
    }
    applied_ = s;
    configured_ = true;
}

void StripFx::process(float* l, float* r, std::uint32_t n, float sampleRate) {
    Snapshot s;
    for (std::size_t i = 0; i < kFxParamCount; ++i) s.params[i] = params_[i].load(relaxed);
    s.low = eq.low.load(relaxed);
    s.mid = eq.mid.load(relaxed);
    s.high = eq.high.load(relaxed);
    s.rate = sampleRate;
    if (!configured_ || !(s == applied_)) reconfigure(s);

    // Knobs; an effect switched on starts from silence, not from stale state.
    std::array<float, kStripEffectCount> k{};
    for (std::size_t e = 0; e < kStripEffectCount; ++e) {
        k[e] = knob(static_cast<StripEffect>(e));
        const bool on = k[e] > 0.0F;
        if (on && !wasOn_[e]) {
            switch (static_cast<StripEffect>(e)) {
                case StripEffect::LowCut: lowCutFx_.reset(); break;
                case StripEffect::Gate: gateFx_.reset(); break;
                case StripEffect::Comp: compFx_.reset(); break;
                case StripEffect::DeEss: deEssFx_.reset(); break;
                case StripEffect::Delay: delayFx_.reset(); break;
                case StripEffect::Reverb: reverbFx_.reset(); break;
                case StripEffect::Limiter: limiterFx_.reset(); break;
                default: break;
            }
        }
        wasOn_[e] = on;
    }
    const auto on = [&k](StripEffect e) { return k[idx(e)] > 0.0F; };

    if (on(StripEffect::LowCut)) lowCutFx_.process(l, r, n);
    const float dn = k[idx(StripEffect::Denoise)];
    if (dn > 0.0F && sampleRate == dsp::Denoiser::kRequiredRate) {
        denoiseL_.process(l, n, dn / kKnobMax);
        denoiseR_.process(r, n, dn / kKnobMax);
    }
    if (on(StripEffect::Gate)) gateFx_.process(l, r, n);
    if (s.low != 0.0F || s.mid != 0.0F || s.high != 0.0F) {
        for (std::uint32_t i = 0; i < n; ++i) {
            for (auto& f : eqFilters_[0]) l[i] = f.tick(l[i]);
            for (auto& f : eqFilters_[1]) r[i] = f.tick(r[i]);
        }
    }
    if (on(StripEffect::Comp)) compFx_.process(l, r, n);
    if (on(StripEffect::DeEss)) deEssFx_.process(l, r, n);
    if (on(StripEffect::Delay)) delayFx_.process(l, r, n, 0.6F * k[idx(StripEffect::Delay)] / kKnobMax);
    if (on(StripEffect::Reverb)) reverbFx_.process(l, r, n, 0.6F * k[idx(StripEffect::Reverb)] / kKnobMax);
    if (on(StripEffect::Limiter)) limiterFx_.process(l, r, n);
}

// ---- BusFx -----------------------------------------------------------------

bool EqBand::active() const {
    const auto t = static_cast<EqBandType>(type.load(relaxed));
    return t == EqBandType::LowCut || t == EqBandType::HighCut || gain.load(relaxed) != 0.0F;
}

BusFx::BusFx() {
    for (std::size_t b = 0; b < kBusEqBands; ++b) {
        eq[b].type.store(static_cast<int>(kBusEqDefaults[b].type), relaxed);
        eq[b].freq.store(kBusEqDefaults[b].freq, relaxed);
        eq[b].q.store(kBusEqDefaults[b].q, relaxed);
    }
    applied_.fill(-1.0F);
}

bool BusFx::eqActive() const {
    return std::any_of(eq.begin(), eq.end(), [](const EqBand& b) { return b.active(); });
}

void BusFx::processEq(float* l, float* r, std::uint32_t n, float sampleRate) {
    std::array<float, kBusEqBands * 4 + 1> want{};
    for (std::size_t b = 0; b < kBusEqBands; ++b) {
        want[b * 4] = static_cast<float>(eq[b].type.load(relaxed));
        want[b * 4 + 1] = eq[b].freq.load(relaxed);
        want[b * 4 + 2] = eq[b].gain.load(relaxed);
        want[b * 4 + 3] = eq[b].q.load(relaxed);
    }
    want.back() = sampleRate;
    if (want != applied_) {
        for (std::size_t b = 0; b < kBusEqBands; ++b) {
            const auto t = static_cast<EqBandType>(static_cast<int>(want[b * 4]));
            dsp::Biquad::Type type = dsp::Biquad::Type::Peaking;
            switch (t) {
                case EqBandType::LowShelf: type = dsp::Biquad::Type::LowShelf; break;
                case EqBandType::HighShelf: type = dsp::Biquad::Type::HighShelf; break;
                case EqBandType::LowCut: type = dsp::Biquad::Type::HighPass; break;
                case EqBandType::HighCut: type = dsp::Biquad::Type::LowPass; break;
                default: break;
            }
            const bool on = eq[b].active();
            for (auto& ch : eqFilters_) {
                ch[b].design(type, want[b * 4 + 1], want[b * 4 + 2], want[b * 4 + 3], sampleRate);
                if (on && !bandOn_[b]) ch[b].reset();  // a band switched on starts clean
            }
            bandOn_[b] = on;
        }
        applied_ = want;
    }
    for (std::size_t b = 0; b < kBusEqBands; ++b) {
        if (!bandOn_[b]) continue;
        auto& fl = eqFilters_[0][b];
        auto& fr = eqFilters_[1][b];
        for (std::uint32_t i = 0; i < n; ++i) {
            l[i] = fl.tick(l[i]);
            r[i] = fr.tick(r[i]);
        }
    }
}

void BusFx::processLimiter(float* l, float* r, std::uint32_t n, float sampleRate) {
    const float ceiling = limiterCeiling.load(relaxed);
    if (sampleRate != limiterRate_ || ceiling != limiterAppliedCeiling_) {
        limiterFx_.configure(ceiling, sampleRate);
        limiterRate_ = sampleRate;
        limiterAppliedCeiling_ = ceiling;
    }
    limiterFx_.process(l, r, n);
}

}  // namespace spudmix
