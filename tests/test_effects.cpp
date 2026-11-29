// Unit tests for SpudMix's DSP effects, using known test signals.
#include "effects/ChannelFx.hpp"
#include "effects/Dsp.hpp"

#include <cmath>
#include <cstdio>
#include <vector>

namespace {
int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                 \
        }                                                               \
    } while (0)

using namespace spudmix;
using namespace spudmix::dsp;
constexpr float kRate = 48000.0F;

std::vector<float> sine(float freq, float amp, std::size_t n) {
    std::vector<float> v(n);
    for (std::size_t i = 0; i < n; ++i) v[i] = amp * std::sin(2.0F * kPi * freq * static_cast<float>(i) / kRate);
    return v;
}

// Peak of the last `tail` samples (after filters/envelopes settle).
float tailPeak(const std::vector<float>& v, std::size_t tail) {
    float p = 0;
    for (std::size_t i = v.size() - tail; i < v.size(); ++i) p = std::max(p, std::fabs(v[i]));
    return p;
}

bool nearDb(float measured, float expectedDb, float tolDb) {
    return std::fabs(gainToDb(measured) - expectedDb) <= tolDb;
}

float eqGainAt(float freq, float low, float mid, float high) {
    std::array<std::array<Biquad, 3>, 2> f{};
    designEq(f, low, mid, high, kRate);
    auto x = sine(freq, 0.25F, 48000);
    for (auto& s : x) for (auto& b : f[0]) s = b.tick(s);
    return tailPeak(x, 4800) / 0.25F;
}

void testEq() {
    CHECK(nearDb(eqGainAt(1200, 0, 6, 0), 6.0F, 0.3F));    // mid boost hits its centre
    CHECK(nearDb(eqGainAt(100, 0, 6, 0), 0.0F, 0.5F));     // ...and leaves bass alone
    CHECK(nearDb(eqGainAt(30, 9, 0, 0), 9.0F, 0.5F));      // low shelf
    CHECK(nearDb(eqGainAt(5000, 9, 0, 0), 0.0F, 0.3F));
    CHECK(nearDb(eqGainAt(16000, 0, 0, -12), -12.0F, 0.6F));  // high shelf cut
    CHECK(nearDb(eqGainAt(200, 0, 0, -12), 0.0F, 0.3F));
    CHECK(nearDb(eqGainAt(1000, 0, 0, 0), 0.0F, 0.01F));   // flat = transparent
}

void testGate() {
    Gate g;
    g.configure(-40.0F, kRate);
    auto quiet = sine(440, 0.001F, 48000);  // -60 dBFS: below threshold
    auto quietR = quiet;
    g.process(quiet.data(), quietR.data(), 48000);
    CHECK(tailPeak(quiet, 4800) < 0.001F * 0.01F);  // closed: at least 40 dB down
    auto loud = sine(440, 0.1F, 48000);      // -20 dBFS: above threshold
    auto loudR = loud;
    g.process(loud.data(), loudR.data(), 48000);
    CHECK(nearDb(tailPeak(loud, 4800), -20.0F, 0.2F));  // open: untouched
}

void testCompressor() {
    Compressor c;
    c.configure(-20.0F, 4.0F, 5.0F, 120.0F, 0.0F, kRate);
    auto x = sine(1000, 0.5F, 96000);  // -6 dBFS, 14 dB over threshold
    auto r = x;
    c.process(x.data(), r.data(), 96000);
    // 14 dB over at 4:1 -> 3.5 dB over -> about -16.5 dBFS (peak detector ripple ~1 dB)
    CHECK(nearDb(tailPeak(x, 4800), -16.5F, 1.2F));
    Compressor below;
    below.configure(-20.0F, 4.0F, 5.0F, 120.0F, 0.0F, kRate);
    auto q = sine(1000, 0.05F, 48000);  // -26 dBFS: under threshold, untouched
    auto qr = q;
    below.process(q.data(), qr.data(), 48000);
    CHECK(nearDb(tailPeak(q, 4800), -26.0F, 0.1F));
}

void testLimiterNeverExceedsCeiling() {
    Limiter lim;
    lim.configure(-1.0F, kRate);
    auto x = sine(100, 2.0F, 48000);  // +6 dBFS: far too loud
    auto r = x;
    lim.process(x.data(), r.data(), 48000);
    const float ceiling = dbToGain(-1.0F);
    float maxAll = 0;
    for (float s : x) maxAll = std::max(maxAll, std::fabs(s));
    CHECK(maxAll <= ceiling + 1e-6F);      // every single sample, including the first
    CHECK(maxAll > ceiling * 0.95F);       // and it is not just muting
    Limiter quietLim;
    quietLim.configure(-1.0F, kRate);
    auto q = sine(100, 0.25F, 4800);
    auto qr = q;
    const auto original = q;
    quietLim.process(q.data(), qr.data(), 4800);
    CHECK(q == original);                  // quiet audio passes bit-exact
}

void testDelayEcho() {
    Delay d;
    d.configure(100.0F, 0.0F, kRate);  // 100 ms = 4800 samples, single echo
    std::vector<float> l(9600, 0.0F), r(9600, 0.0F);
    l[0] = 1.0F;
    d.process(l.data(), r.data(), 9600, 0.5F);
    CHECK(l[0] == 1.0F);
    CHECK(std::fabs(l[4800] - 0.5F) < 1e-6F);  // echo exactly 100 ms later at the wet level
    CHECK(std::fabs(l[4799]) < 1e-6F && std::fabs(l[4801]) < 1e-6F);
}

void testReverbTail() {
    Reverb rv;
    rv.configure(kRate);
    std::vector<float> l(48000, 0.0F), r(48000, 0.0F);
    l[0] = r[0] = 1.0F;
    rv.process(l.data(), r.data(), 48000, 0.5F);
    float tail = 0;
    for (std::size_t i = 4800; i < 9600; ++i) tail += l[i] * l[i];  // 100-200 ms later
    CHECK(tail > 1e-4F);  // there IS a tail
    float late = 0;
    for (std::size_t i = 43200; i < 48000; ++i) late = std::max(late, std::fabs(l[i]));
    CHECK(late < 0.05F);  // and it decays
    bool finite = true;
    for (float s : l) finite = finite && std::isfinite(s);
    CHECK(finite);
}

void testStripFxInactiveIsBypass() {
    StripFx fx;
    CHECK(!fx.active());
    fx.setKnob(StripEffect::Comp, 5.0F);
    CHECK(fx.active());
    fx.setKnob(StripEffect::Comp, 0.0F);
    fx.eq.high = -3.0F;
    CHECK(fx.active());
}

void testStripChainCompressesLoudSignal() {
    StripFx fx;
    fx.setKnob(StripEffect::Comp, 10.0F);  // threshold -30 dB, 6:1, makeup ~12.5 dB
    auto l = sine(1000, 0.5F, 96000);
    auto r = l;
    fx.process(l.data(), r.data(), 96000, kRate);
    const float out = gainToDb(tailPeak(l, 4800));
    // -6 dBFS in: 24 dB over -> 4 dB over -> -26 dB, + 12.5 dB makeup = about -13.5 dBFS
    CHECK(std::fabs(out - -13.5F) < 1.5F);
}

void testDenoiserReportsAvailability() {
    // Must not crash either way; when available, silence stays silence.
    Denoiser d;
    std::vector<float> x(4800, 0.0F);
    d.process(x.data(), 4800, 1.0F);
    float p = 0;
    for (float s : x) p = std::max(p, std::fabs(s));
    CHECK(p < 1e-6F);
    std::printf("RNNoise denoiser available: %s\n", d.available() ? "yes" : "no");
}

// Steady-state gain of a stereo processor at one frequency (dB).
template <typename F>
float gainAtDb(float freq, F&& process, float amp = 0.25F) {
    auto l = sine(freq, amp, 96000);
    auto r = l;
    process(l.data(), r.data(), 96000);
    return gainToDb(tailPeak(l, 9600) / amp);
}

void testLowCut() {
    const auto lc = [](float freq) {
        return gainAtDb(freq, [](float* l, float* r, std::uint32_t n) {
            LowCut f;
            f.configure(100.0F, kRate);
            f.process(l, r, n);
        });
    };
    CHECK(lc(30.0F) < -40.0F);             // rumble 1.7 octaves below: 24 dB/octave -> about -42 dB
    CHECK(std::fabs(lc(100.0F) + 3.0F) < 0.3F);  // Butterworth: exactly -3 dB at the corner
    CHECK(std::fabs(lc(1000.0F)) < 0.1F);  // voice untouched
    CHECK(std::fabs(lc(300.0F)) < 0.2F);   // flat pass band, no bump
}

void testDeEsserLeavesNormalVoiceExactly() {
    DeEsser d;
    d.configure(6000.0F, -20.0F, kRate);
    auto l = sine(500.0F, 0.5F, 48000);  // loud low voice, but no sibilance
    auto r = l;
    const auto original = l;
    d.process(l.data(), r.data(), 48000);
    float maxDiff = 0;
    for (std::size_t i = 0; i < l.size(); ++i) maxDiff = std::max(maxDiff, std::fabs(l[i] - original[i]));
    CHECK(maxDiff == 0.0F);  // below threshold the samples are not touched at all
}

void testDeEsserCutsSibilanceOnly() {
    // "Voice" at 500 Hz plus a loud "sss" at 8 kHz.
    DeEsser d;
    d.configure(6000.0F, -30.0F, kRate);
    auto voice = sine(500.0F, 0.3F, 96000);
    auto ess = sine(8000.0F, 0.3F, 96000);
    std::vector<float> l(96000), r(96000);
    for (std::size_t i = 0; i < l.size(); ++i) l[i] = r[i] = voice[i] + ess[i];
    d.process(l.data(), r.data(), 96000);
    // Measure each part with a quick single-bin DFT over the last 0.1 s.
    const auto level = [&](float freq) {
        double re = 0, im = 0;
        for (std::size_t i = 86400; i < 96000; ++i) {
            const double ph = 2.0 * 3.14159265358979 * freq * static_cast<double>(i) / kRate;
            re += l[i] * std::cos(ph);
            im += l[i] * std::sin(ph);
        }
        return gainToDb(static_cast<float>(2.0 * std::sqrt(re * re + im * im) / 9600.0) / 0.3F);
    };
    CHECK(level(8000.0F) < -6.0F);           // sibilance clearly reduced
    CHECK(std::fabs(level(500.0F)) < 0.5F);  // voice kept
}

void testStripLimiterNeverExceedsCeiling() {
    StripFx fx;
    fx.setKnob(StripEffect::Limiter, 1.0F);
    fx.setParam(FxParam::LimiterCeiling, -6.0F);
    fx.setKnob(StripEffect::Reverb, 10.0F);  // reverb before it adds level; limiter is last
    auto l = sine(200.0F, 1.5F, 48000);
    auto r = l;
    fx.process(l.data(), r.data(), 48000, kRate);
    float peak = 0;
    for (std::size_t i = 0; i < l.size(); ++i) peak = std::max({peak, std::fabs(l[i]), std::fabs(r[i])});
    CHECK(peak <= dbToGain(-6.0F) + 1e-6F);
    CHECK(peak > dbToGain(-6.0F) * 0.95F);
}

void testAutoAndCustomSettings() {
    StripFx fx;
    fx.setKnob(StripEffect::Comp, 10.0F);
    CHECK(fx.param(FxParam::CompThreshold) == -30.0F && fx.param(FxParam::CompRatio) == 6.0F);
    CHECK(!fx.custom(StripEffect::Comp));
    fx.setParam(FxParam::CompRatio, 2.0F);  // advanced change -> custom
    CHECK(fx.custom(StripEffect::Comp) && fx.param(FxParam::CompRatio) == 2.0F);
    CHECK(fx.param(FxParam::CompThreshold) == -30.0F);  // the other settings stay as they were
    fx.setKnob(StripEffect::Comp, 4.0F);    // moving the knob -> back to automatic
    CHECK(!fx.custom(StripEffect::Comp) && fx.param(FxParam::CompThreshold) == -12.0F);
    // Delay/reverb: the knob is only the mix, so custom character is kept.
    fx.setParam(FxParam::DelayTime, 120.0F);
    fx.setKnob(StripEffect::Delay, 7.0F);
    CHECK(fx.custom(StripEffect::Delay) && fx.param(FxParam::DelayTime) == 120.0F);
    fx.clearCustom(StripEffect::Delay);
    CHECK(!fx.custom(StripEffect::Delay) && fx.param(FxParam::DelayTime) == 300.0F);
}

void testCustomSettingsChangeTheSound() {
    // Same knob, custom ratio: the custom 20:1 must squash harder than auto 1.5:1.
    const auto out = [](bool custom) {
        StripFx fx;
        fx.setKnob(StripEffect::Comp, 1.0F);  // auto: -3 dB threshold, 1.5:1
        if (custom) {
            fx.setParam(FxParam::CompThreshold, -20.0F);
            fx.setParam(FxParam::CompRatio, 20.0F);
            fx.setParam(FxParam::CompMakeup, 0.0F);
        }
        auto l = sine(1000.0F, 0.5F, 96000);
        auto r = l;
        fx.process(l.data(), r.data(), 96000, kRate);
        return gainToDb(tailPeak(l, 4800));
    };
    CHECK(out(true) < -18.0F);  // -6 dBFS in, 14 dB over at 20:1 -> about -19 dBFS
    CHECK(out(false) > -6.0F);  // auto knob 1 barely compresses (and adds makeup)
}

void testLowCutOnStripIsOffByDefault() {
    StripFx fx;
    CHECK(!fx.active());
    fx.setKnob(StripEffect::LowCut, 5.0F);  // 130 Hz
    CHECK(fx.active() && fx.param(FxParam::LowCutFreq) == 130.0F);
    auto l = sine(40.0F, 0.25F, 96000);
    auto r = l;
    fx.process(l.data(), r.data(), 96000, kRate);
    CHECK(gainToDb(tailPeak(l, 9600) / 0.25F) < -35.0F);
}

float busEqGainDb(BusFx& fx, float freq) {
    return gainAtDb(freq, [&fx](float* l, float* r, std::uint32_t n) { fx.processEq(l, r, n, kRate); });
}

void testBusSixBandEq() {
    BusFx fx;
    CHECK(!fx.eqActive());  // flat by default
    fx.eq[3].gain = 6.0F;   // band 4: peak at 1.2 kHz
    CHECK(fx.eqActive());
    CHECK(std::fabs(busEqGainDb(fx, 1200.0F) - 6.0F) < 0.3F);
    BusFx fx2;
    fx2.eq[1].freq = 300.0F;  // band 2 moved to 300 Hz, -9 dB, narrow
    fx2.eq[1].gain = -9.0F;
    fx2.eq[1].q = 4.0F;
    CHECK(std::fabs(busEqGainDb(fx2, 300.0F) + 9.0F) < 0.3F);
    CHECK(std::fabs(busEqGainDb(fx2, 1000.0F)) < 0.5F);  // narrow: leaves 1 kHz alone
    BusFx fx3;
    fx3.eq[5].type = static_cast<int>(EqBandType::HighCut);  // band 6 as a high cut at 8 kHz
    CHECK(fx3.eqActive());  // cut filters are active even at 0 dB gain
    CHECK(busEqGainDb(fx3, 16000.0F) < -10.0F);
    CHECK(std::fabs(busEqGainDb(fx3, 1000.0F)) < 0.1F);
    BusFx fx4;
    fx4.eq[0].gain = 6.0F;  // band 1: low shelf at 80 Hz
    CHECK(std::fabs(busEqGainDb(fx4, 25.0F) - 6.0F) < 0.6F);
    CHECK(std::fabs(busEqGainDb(fx4, 2000.0F)) < 0.2F);
}

void testBusMaxLevelProtectsEars() {
    BusFx fx;
    CHECK(fx.limiter.load() && fx.limiterCeiling.load() == -1.0F);  // safe defaults
    fx.limiterCeiling = -12.0F;
    auto l = sine(1000.0F, 1.0F, 48000);  // 0 dBFS: a "sudden loud noise" 12 dB over the cap
    auto r = l;
    fx.processLimiter(l.data(), r.data(), 48000, kRate);
    float peak = 0;
    for (std::size_t i = 0; i < l.size(); ++i) peak = std::max({peak, std::fabs(l[i]), std::fabs(r[i])});
    CHECK(peak <= dbToGain(-12.0F) + 1e-6F);  // every sample, including the very first
    CHECK(peak > dbToGain(-12.0F) * 0.95F);
    // Lowering it while sound plays takes effect at once.
    fx.limiterCeiling = -20.0F;
    auto l2 = sine(1000.0F, 1.0F, 4800);
    auto r2 = l2;
    fx.processLimiter(l2.data(), r2.data(), 4800, kRate);
    float peak2 = 0;
    for (float s : l2) peak2 = std::max(peak2, std::fabs(s));
    CHECK(peak2 <= dbToGain(-20.0F) + 1e-6F);
    // Quiet sound under the cap is untouched.
    BusFx quiet;
    quiet.limiterCeiling = -12.0F;
    auto q = sine(1000.0F, 0.1F, 4800);  // -20 dBFS
    auto qr = q;
    const auto original = q;
    quiet.processLimiter(q.data(), qr.data(), 4800, kRate);
    CHECK(q == original);
}
}  // namespace

int main() {
    testEq();
    testGate();
    testCompressor();
    testLimiterNeverExceedsCeiling();
    testDelayEcho();
    testReverbTail();
    testStripFxInactiveIsBypass();
    testStripChainCompressesLoudSignal();
    testDenoiserReportsAvailability();
    testLowCut();
    testDeEsserLeavesNormalVoiceExactly();
    testDeEsserCutsSibilanceOnly();
    testStripLimiterNeverExceedsCeiling();
    testAutoAndCustomSettings();
    testCustomSettingsChangeTheSound();
    testLowCutOnStripIsOffByDefault();
    testBusMaxLevelProtectsEars();
    testBusSixBandEq();
    if (failures == 0) std::puts("All effects tests passed.");
    return failures == 0 ? 0 : 1;
}
