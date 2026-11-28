// Unit tests for MixerCore and LinkManager::pairPorts.
// Deliberately framework-free (plain CTest executable) to avoid adding a
// dependency at Stage 1. Each CHECK prints the failing line and keeps going.
#include "audio/MixerCore.hpp"
#include "routing/LinkManager.hpp"

#include <cmath>
#include <cstdio>
#include <stdexcept>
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

bool near(float a, float b, float tol = 1e-5F) { return std::fabs(a - b) <= tol; }

using spudmix::kChannels;
using spudmix::MixerCore;

// Holds buffers for a mixer of the given size and runs one block.
struct Rig {
    static constexpr std::uint32_t kFrames = 64;
    std::vector<std::vector<float>> in, out;
    std::vector<const float*> inPtr;
    std::vector<float*> outPtr;

    Rig(std::size_t strips, std::size_t buses)
        : in(strips * kChannels, std::vector<float>(kFrames, 0.0F)),
          out(buses * kChannels, std::vector<float>(kFrames, 99.0F)) {  // 99 = "garbage" to prove clearing
        for (auto& v : in) inPtr.push_back(v.data());
        for (auto& v : out) outPtr.push_back(v.data());
    }
    void fill(std::size_t strip, float value) {
        for (std::size_t ch = 0; ch < kChannels; ++ch) {
            for (auto& s : in[strip * kChannels + ch]) s = value;
        }
    }
    void run(MixerCore& m) { m.process(inPtr.data(), outPtr.data(), kFrames); }
    float last(std::size_t bus, std::size_t ch = 0) const { return out[bus * kChannels + ch].back(); }
};

void testDbConversion() {
    CHECK(near(spudmix::dbToLinear(0.0F), 1.0F));
    CHECK(near(spudmix::dbToLinear(-6.0F), 0.501187F));
    CHECK(spudmix::dbToLinear(-96.0F) == 0.0F);
    CHECK(spudmix::dbToLinear(-INFINITY) == 0.0F);
    CHECK(spudmix::dbToLinear(NAN) == 0.0F);
    CHECK(spudmix::linearToDb(0.0F) == spudmix::kMinDb);
    CHECK(near(spudmix::linearToDb(1.0F), 0.0F));
    CHECK(near(spudmix::linearToDb(0.5F), -6.0206F, 1e-3F));
}

void testConstructorValidation() {
    bool threw = false;
    try { MixerCore m(0, 2); } catch (const std::invalid_argument&) { threw = true; }
    CHECK(threw);
    threw = false;
    try { MixerCore m(2, spudmix::kMaxBuses + 1); } catch (const std::invalid_argument&) { threw = true; }
    CHECK(threw);
    MixerCore m(2, 2);
    threw = false;
    try { m.setRoute(2, 0, true); } catch (const std::out_of_range&) { threw = true; }
    CHECK(threw);
}

void testUnroutedIsSilentAndOutputsCleared() {
    MixerCore m(1, 2);
    Rig r(1, 2);
    r.fill(0, 0.5F);
    r.run(m);
    CHECK(r.last(0) == 0.0F);  // not routed: silent, and old garbage (99) cleared
    CHECK(r.last(1) == 0.0F);
}

void testRoutingIsIndependentPerBus() {
    MixerCore m(1, 2);
    m.setRoute(0, 1, true);
    CHECK(m.route(0, 1));
    CHECK(!m.route(0, 0));
    Rig r(1, 2);
    r.fill(0, 0.5F);
    r.run(m);
    CHECK(r.last(0) == 0.0F);
    CHECK(near(r.last(1, 0), 0.5F));
    CHECK(near(r.last(1, 1), 0.5F));
    m.setRoute(0, 1, false);
    r.run(m);
    CHECK(r.last(1) == 0.0F);
}

void testStripsSumIntoBus() {
    MixerCore m(2, 1);
    m.setRoute(0, 0, true);
    m.setRoute(1, 0, true);
    Rig r(2, 1);
    r.fill(0, 0.25F);
    r.fill(1, 0.5F);
    r.run(m);
    CHECK(near(r.last(0), 0.75F));
}

void testGainRampsWithoutJump() {
    MixerCore m(1, 1);
    m.setRoute(0, 0, true);
    m.busFx(0).limiter = false;  // this test uses a full-scale signal; we test the ramp, not the limiter
    Rig r(1, 1);
    r.fill(0, 1.0F);
    r.run(m);  // settle at unity
    m.setStripGainDb(0, -6.0F);
    r.run(m);
    const auto& o = r.out[0];
    // Must move smoothly from ~1.0 to 0.501 within the block, never jump.
    CHECK(o.front() < 1.0F && o.front() > 0.98F);
    CHECK(near(o.back(), 0.501187F, 1e-4F));
    for (std::size_t i = 1; i < o.size(); ++i) CHECK(o[i] <= o[i - 1] + 1e-7F);
    r.run(m);
    CHECK(near(r.out[0].front(), 0.501187F, 1e-4F));  // steady state next block
}

void testMuteStripAndBus() {
    MixerCore m(1, 1);
    m.setRoute(0, 0, true);
    Rig r(1, 1);
    r.fill(0, 1.0F);
    m.setStripMute(0, true);
    r.run(m);
    CHECK(r.last(0) == 0.0F);  // ramped to exactly zero by block end
    r.run(m);
    CHECK(r.out[0].front() == 0.0F);
    m.setStripMute(0, false);
    m.setBusMute(0, true);
    r.run(m);
    r.run(m);
    CHECK(r.out[0].front() == 0.0F);
}

void testLimiterOnByDefaultCapsTheMix() {
    MixerCore m(2, 1);
    m.setRoute(0, 0, true);
    m.setRoute(1, 0, true);
    CHECK(m.busFx(0).limiter.load());
    Rig r(2, 1);
    r.fill(0, 0.8F);
    r.fill(1, 0.8F);  // 1.6 summed: would clip badly
    r.run(m);
    r.run(m);
    const float ceiling = spudmix::dbToLinear(spudmix::kLimiterCeilingDb);
    for (float v : r.out[0]) CHECK(v <= ceiling + 1e-6F);
    CHECK(r.last(0) > ceiling * 0.99F);
}

void testStripEffectsChangeTheSound() {
    MixerCore m(1, 1);
    m.setRoute(0, 0, true);
    m.stripFx(0).eq.mid = -12.0F;  // EQ is pre-fader and must affect the bus
    Rig r(1, 1);
    float peak = 0.0F;
    std::size_t t = 0;
    for (int block = 0; block < 400; ++block) {  // let the filter settle
        // Continuous tone across blocks (a repeated buffer would not be a pure tone).
        for (std::size_t i = 0; i < Rig::kFrames; ++i, ++t) {
            const float v = 0.25F * std::sin(2.0F * 3.14159265F * 1200.0F * static_cast<float>(t) / 48000.0F);
            r.in[0][i] = v;
            r.in[1][i] = v;
        }
        r.run(m);
        if (block > 300) for (float v : r.out[0]) peak = std::max(peak, std::fabs(v));
    }
    CHECK(peak < 0.25F * 0.35F);  // about -12 dB at the mid frequency
}

void testSoloSilencesOtherStrips() {
    MixerCore m(2, 1);
    m.setRoute(0, 0, true);
    m.setRoute(1, 0, true);
    Rig r(2, 1);
    r.fill(0, 0.25F);
    r.fill(1, 0.5F);
    m.setStripSolo(1, true);
    r.run(m);
    r.run(m);
    CHECK(near(r.last(0), 0.5F));  // only strip 1 is heard
    CHECK(m.stripSolo(1) && !m.stripSolo(0));
    m.setStripSolo(0, true);  // two soloed strips: both heard
    r.run(m);
    r.run(m);
    CHECK(near(r.last(0), 0.75F));
    m.setStripSolo(0, false);
    m.setStripSolo(1, false);  // solo off: everything back
    r.run(m);
    r.run(m);
    CHECK(near(r.last(0), 0.75F));
}

void testGettersReflectSetters() {
    MixerCore m(2, 2);
    m.setStripGainDb(1, -6.0F);
    m.setBusGainDb(0, 3.0F);
    m.setStripMute(0, true);
    m.setBusMute(1, true);
    CHECK(near(m.stripGainDb(1), -6.0F, 1e-3F));
    CHECK(near(m.stripGainDb(0), 0.0F, 1e-3F));
    CHECK(near(m.busGainDb(0), 3.0F, 1e-3F));
    CHECK(m.stripMuted(0) && !m.stripMuted(1));
    CHECK(m.busMuted(1) && !m.busMuted(0));
    m.setStripGainDb(0, -200.0F);
    CHECK(m.stripGainDb(0) == spudmix::kMinDb);
}

void testGainClampedAt12dB() {
    MixerCore m(1, 1);
    m.setRoute(0, 0, true);
    m.setStripGainDb(0, 40.0F);
    Rig r(1, 1);
    r.fill(0, 0.1F);
    r.run(m);
    r.run(m);
    CHECK(near(r.last(0), 0.1F * spudmix::dbToLinear(12.0F), 1e-4F));
}

void testNullBuffersAreSafe() {
    MixerCore m(1, 1);
    m.setRoute(0, 0, true);
    Rig r(1, 1);
    r.inPtr[0] = nullptr;  // left channel unconnected
    r.fill(0, 0.5F);
    r.outPtr[1] = nullptr;  // right output unconnected
    r.run(m);
    CHECK(r.last(0, 0) == 0.0F);
}

void testMetersReportAndReset() {
    MixerCore m(1, 1);
    m.setRoute(0, 0, true);
    Rig r(1, 1);
    r.in[0][10] = -0.8F;  // a negative peak must still be measured
    r.run(m);
    CHECK(near(m.takeStripPeak(0, 0), 0.8F));
    CHECK(m.takeStripPeak(0, 0) == 0.0F);  // reset after read
    CHECK(near(m.takeBusPeak(0, 0), 0.8F));
    CHECK(m.takeStripPeak(0, 1) == 0.0F);
}

spudmix::PortInfo port(std::uint32_t id, const char* ch, std::uint32_t index) {
    spudmix::PortInfo p;
    p.id = id;
    p.channel = ch;
    p.index = index;
    return p;
}

void testPairPorts() {
    using spudmix::LinkManager;
    // Stereo to stereo, even if listed in a different order: match by channel.
    auto pairs = LinkManager::pairPorts({port(1, "FR", 1), port(2, "FL", 0)},
                                        {port(10, "FL", 0), port(11, "FR", 1)});
    CHECK(pairs.size() == 2);
    CHECK(pairs[0].first.id == 2 && pairs[0].second.id == 10);
    CHECK(pairs[1].first.id == 1 && pairs[1].second.id == 11);
    // Mono mic feeds both channels.
    pairs = LinkManager::pairPorts({port(3, "MONO", 0)}, {port(10, "FL", 0), port(11, "FR", 1)});
    CHECK(pairs.size() == 2 && pairs[0].first.id == 3 && pairs[1].first.id == 3);
    // Pro-audio AUX ports: positional.
    pairs = LinkManager::pairPorts({port(4, "FL", 0), port(5, "FR", 1)},
                                   {port(20, "AUX0", 0), port(21, "AUX1", 1), port(22, "AUX2", 2)});
    CHECK(pairs.size() == 2);
    CHECK(pairs[0].first.id == 4 && pairs[0].second.id == 20);
    CHECK(pairs[1].first.id == 5 && pairs[1].second.id == 21);
    // Missing side: nothing.
    CHECK(LinkManager::pairPorts({}, {port(10, "FL", 0)}).empty());
    // Regression: ports are announced one at a time. With only FL known so far,
    // FR must NOT be fed from FL; it must wait for the real FR port.
    pairs = LinkManager::pairPorts({port(2, "FL", 0)}, {port(10, "FL", 0), port(11, "FR", 1)});
    CHECK(pairs.size() == 1);
    CHECK(pairs.size() == 1 && pairs[0].first.id == 2 && pairs[0].second.id == 10);
    // A device with a single unnamed port is genuinely mono: feed both channels.
    pairs = LinkManager::pairPorts({port(6, "", 0)}, {port(10, "FL", 0), port(11, "FR", 1)});
    CHECK(pairs.size() == 2 && pairs[0].first.id == 6 && pairs[1].first.id == 6);
}
}  // namespace

int main() {
    testDbConversion();
    testConstructorValidation();
    testUnroutedIsSilentAndOutputsCleared();
    testRoutingIsIndependentPerBus();
    testStripsSumIntoBus();
    testGainRampsWithoutJump();
    testMuteStripAndBus();
    testLimiterOnByDefaultCapsTheMix();
    testStripEffectsChangeTheSound();
    testSoloSilencesOtherStrips();
    testGettersReflectSetters();
    testGainClampedAt12dB();
    testNullBuffersAreSafe();
    testMetersReportAndReset();
    testPairPorts();
    if (failures == 0) std::puts("All SpudMix unit tests passed.");
    return failures == 0 ? 0 : 1;
}
