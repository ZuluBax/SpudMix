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
    fx.comp = 5.0F;
    CHECK(fx.active());
    fx.comp = 0.0F;
    fx.eq.high = -3.0F;
    CHECK(fx.active());
}

void testStripChainCompressesLoudSignal() {
    StripFx fx;
    fx.comp = 10.0F;  // threshold -30 dB, 6:1, makeup ~12.5 dB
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
    if (failures == 0) std::puts("All effects tests passed.");
    return failures == 0 ? 0 : 1;
}
