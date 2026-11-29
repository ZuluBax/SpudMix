// Unit tests for the SpudMix script language (macros, MIDI, VBAN-TEXT).
#include "api/Script.hpp"

#include <cmath>
#include <cstdio>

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

struct Fixture {
    MixerCore mixer{2, 2};
    CommandHandler handler{mixer,
                           {{"H1", ChannelKind::Hardware, ""}, {"V1", ChannelKind::Virtual, "spudmix_v1"}},
                           {{"A1", ChannelKind::Hardware, ""}, {"B1", ChannelKind::Virtual, "spudmix_b1"}}};
    ScriptRunner script{handler};
};

bool near(float a, float b) { return std::fabs(a - b) < 0.05F; }

void testBasicStatements() {
    Fixture f;
    auto r = f.script.run("Strip[0].Gain = -6; strip[V1].mute = 1\nBus[A1].Gain=3");
    CHECK(r.ok && r.errors.empty() && r.stateChanged);
    CHECK(near(f.mixer.stripGainDb(0), -6.0F));
    CHECK(f.mixer.stripMuted(1));
    CHECK(near(f.mixer.busGainDb(0), 3.0F));
    CHECK(f.script.run("Strip(H1).B1 = 1").ok);  // round brackets work too
    CHECK(f.mixer.route(0, 1));
    CHECK(f.script.run("Strip[H1].EQ.Low = 4; Strip[H1].Comp = 5; Bus[B1].Limiter = 0").ok);
    CHECK(f.mixer.stripFx(0).eq.low == 4.0F && f.mixer.stripFx(0).knob(StripEffect::Comp) == 5.0F);
    CHECK(!f.mixer.busFx(1).limiter.load());
}

void testToggleAndRelative() {
    Fixture f;
    CHECK(f.script.run("Strip[H1].Mute = toggle").ok);
    CHECK(f.mixer.stripMuted(0));
    CHECK(f.script.run("Strip[H1].Mute = toggle").ok);
    CHECK(!f.mixer.stripMuted(0));
    CHECK(f.script.run("Strip[H1].Gain += 3; Strip[H1].Gain += 3").ok);
    CHECK(near(f.mixer.stripGainDb(0), 6.0F));
    CHECK(f.script.run("Strip[H1].Gain += 20").ok);  // relative stops at +12, does not fail
    CHECK(near(f.mixer.stripGainDb(0), 12.0F));
    CHECK(f.script.run("Strip[H1].Gain -= 100").ok);
    CHECK(near(f.mixer.stripGainDb(0), -60.0F));
}

void testMidiValue() {
    Fixture f;
    CHECK(f.script.run("Strip[H1].Gain = @midi", 1.0F).ok);
    CHECK(near(f.mixer.stripGainDb(0), 12.0F));
    CHECK(f.script.run("Strip[H1].Gain = @midi", 0.0F).ok);
    CHECK(near(f.mixer.stripGainDb(0), -60.0F));
    CHECK(f.script.run("Strip[H1].Comp = @midi", 0.5F).ok);
    CHECK(near(f.mixer.stripFx(0).knob(StripEffect::Comp), 5.0F));
    CHECK(f.script.run("Strip[H1].Mute = @midi", 0.9F).ok && f.mixer.stripMuted(0));
    CHECK(!f.script.run("Strip[H1].Gain = @midi").ok);  // no MIDI value given
}

void testErrorsAreReportedAndOthersStillRun() {
    Fixture f;
    auto r = f.script.run("Strip[9].Gain = 1; Strip[H1].Mute = 1; Bogus[0].X = 1; Strip[H1].Gain = 99; Strip[H1].Mute = toggle2");
    CHECK(!r.ok);
    CHECK(r.errors.size() == 4);
    CHECK(f.mixer.stripMuted(0));  // the valid statement still ran
    CHECK(!f.script.run("Strip[H1].Gain").ok);           // missing =
    CHECK(!f.script.run("Strip[H1].Wobble = 1").ok);      // unknown property
    CHECK(!f.script.run("Strip[H1].Gain = toggle").ok);   // toggle on a number
    CHECK(!f.script.run("Strip[H1].Mute += 1").ok);       // += on on/off
    CHECK(!f.script.run("Bus[A1].Solo = 1").ok);          // buses have no solo
    CHECK(!f.script.run("Strip[H1].EQ.Bass = 1").ok);     // unknown EQ band
    CHECK(!f.script.run("Bus[A1].Comp = 1").ok);          // buses have no compressor knob
    CHECK(f.script.run("").ok && f.script.run(" ; ;\n").ok);  // empty is fine
}

void testNewFiltersAndBusEqBands() {
    Fixture f;
    CHECK(f.script.run("Strip[H1].LowCut = 4; Strip[H1].DeEss = 6; Strip[H1].Limiter = 1").ok);
    CHECK(f.mixer.stripFx(0).knob(StripEffect::LowCut) == 4.0F && f.mixer.stripFx(0).knob(StripEffect::DeEss) == 6.0F);
    CHECK(f.mixer.stripFx(0).knob(StripEffect::Limiter) == 1.0F);
    CHECK(f.script.run("Strip[H1].Limiter = toggle").ok && f.mixer.stripFx(0).knob(StripEffect::Limiter) == 0.0F);
    CHECK(f.script.run("Strip[H1].LowCut = @midi", 1.0F).ok && f.mixer.stripFx(0).knob(StripEffect::LowCut) == 10.0F);
    CHECK(f.script.run("Bus[A1].EQ.2 = 5; Bus[A1].EQ.2 += 2").ok);
    CHECK(f.mixer.busFx(0).eq[1].gain == 7.0F);
    CHECK(f.script.run("Bus[A1].EQ.Low = -4; Bus[A1].EQ.High = 3").ok);  // old names -> bands 1 and 6
    CHECK(f.mixer.busFx(0).eq[0].gain == -4.0F && f.mixer.busFx(0).eq[5].gain == 3.0F);
    CHECK(f.script.run("Bus[A1].EQ.6 = @midi", 0.0F).ok && f.mixer.busFx(0).eq[5].gain == -12.0F);
    CHECK(!f.script.run("Bus[A1].EQ.7 = 1").ok);
    CHECK(!f.script.run("Bus[A1].EQ.Bass = 1").ok);
    CHECK(f.script.run("Strip[H1].EQ.Mid = 2").ok && f.mixer.stripFx(0).eq.mid == 2.0F);  // strips keep 3 bands
    CHECK(!f.script.run("Strip[H1].EQ.3 = 1").ok);
}

void testValidateMakesNoChanges() {
    Fixture f;
    CHECK(f.script.validate("Strip[H1].Mute = 1; Strip[H1].Gain = @midi").empty());
    CHECK(!f.mixer.stripMuted(0));
    CHECK(f.script.validate("Strip[H1].Nope = 1").size() == 1);
}
}  // namespace

int main() {
    testBasicStatements();
    testToggleAndRelative();
    testMidiValue();
    testErrorsAreReportedAndOthersStillRun();
    testNewFiltersAndBusEqBands();
    testValidateMakesNoChanges();
    if (failures == 0) std::puts("All script tests passed.");
    return failures == 0 ? 0 : 1;
}
