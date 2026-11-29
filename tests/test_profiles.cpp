// Unit tests for profiles and session save/restore.
#include "configuration/Profiles.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>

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
using nlohmann::json;

std::string tempDir() {
    char tmpl[] = "/tmp/spudmix-prof-XXXXXX";
    const char* d = mkdtemp(tmpl);
    return d != nullptr ? d : "/tmp";
}

struct FakeRouter : DeviceRouter {
    std::vector<std::string> calls;
    DeviceLists devices() const override { return {{{"mic", "Mic"}}, {{"spk", "Speakers"}}}; }
    void assignStrip(std::size_t s, const std::string& d) override { calls.push_back("strip" + std::to_string(s) + "=" + d); }
    void assignBus(std::size_t b, const std::string& d) override { calls.push_back("bus" + std::to_string(b) + "=" + d); }
};

struct Rig {
    MixerCore mixer{2, 2};
    FakeRouter router;
    CommandHandler handler{mixer,
                           {{"H1", ChannelKind::Hardware, ""}, {"V1", ChannelKind::Virtual, "spudmix_v1"}},
                           {{"A1", ChannelKind::Hardware, ""}, {"B1", ChannelKind::Virtual, "spudmix_b1"}}, &router};
    SettingsStore store;
    ProfileManager profiles{handler, store};
    explicit Rig(const std::string& dir) : store(dir) { handler.addExtension(&profiles); }
    json send(const json& j) { return handler.handle(j.dump()).reply; }
};

void configure(Rig& r) {
    r.send({{"cmd", "set_strip"}, {"strip", "H1"}, {"gain_db", -7.5}, {"mute", true}, {"routes", {{"A1", true}}},
            {"eq", {{"low", 3}}}, {"fx", {{"comp", 4}}}});
    r.send({{"cmd", "set_bus"}, {"bus", "A1"}, {"gain_db", 2}, {"limiter", false}});
    r.send({{"cmd", "set_device"}, {"strip", "H1"}, {"device", "mic"}});
    r.send({{"cmd", "set_device"}, {"bus", "A1"}, {"device", "spk"}});
}

bool matchesConfigured(Rig& r) {
    return std::fabs(r.mixer.stripGainDb(0) + 7.5F) < 0.05F && r.mixer.stripMuted(0) && r.mixer.route(0, 0) &&
           r.mixer.stripFx(0).eq.low == 3.0F && r.mixer.stripFx(0).knob(StripEffect::Comp) == 4.0F &&
           std::fabs(r.mixer.busGainDb(0) - 2.0F) < 0.05F && !r.mixer.busFx(0).limiter.load() &&
           r.handler.state()["strips"][0]["device"] == "mic" && r.handler.state()["buses"][0]["device"] == "spk";
}

void testSessionSurvivesRestart() {
    const std::string dir = tempDir();
    {
        Rig a(dir);
        a.profiles.restoreSession();      // nothing saved yet: defaults
        configure(a);
        a.profiles.saveSessionIfChanged();
    }
    Rig b(dir);
    CHECK(!matchesConfigured(b));
    b.profiles.restoreSession();
    CHECK(matchesConfigured(b));
    CHECK(b.router.calls.size() == 2);    // devices re-assigned through the router
}

void testNamedProfiles() {
    Rig r(tempDir());
    configure(r);
    CHECK(r.send({{"cmd", "save_profile"}, {"name", "Streaming Night!"}})["ok"] == true);
    r.send({{"cmd", "set_strip"}, {"strip", "H1"}, {"gain_db", 0}, {"mute", false}});
    CHECK(!matchesConfigured(r));
    CHECK(r.send({{"cmd", "load_profile"}, {"name", "Streaming Night!"}})["ok"] == true);
    CHECK(matchesConfigured(r));
    const json list = r.send({{"cmd", "list_profiles"}})["profiles"];
    CHECK(list.size() == 1 && list[0] == "Streaming Night!");
    CHECK(r.send({{"cmd", "load_profile"}, {"name", "nope"}})["ok"] == false);
    CHECK(r.send({{"cmd", "save_profile"}, {"name", "!!!"}})["ok"] == false);
    CHECK(r.send({{"cmd", "save_profile"}, {"name", "../../etc"}})["ok"] == true);  // made safe, stays in folder
    CHECK(r.send({{"cmd", "delete_profile"}, {"name", "Streaming Night!"}})["ok"] == true);
    CHECK(r.send({{"cmd", "delete_profile"}, {"name", "Streaming Night!"}})["ok"] == false);
}

void testBadProfileContentIsSafe() {
    Rig r(tempDir());
    const auto problems = r.profiles.apply(json{{"strips", {{{"name", "H1"}, {"gain_db", 500}}, {{"name", "ZZ"}}, {{"nameless", 1}}}},
                                                {"buses", "oops"}});
    CHECK(problems.size() == 4);
    CHECK(std::fabs(r.mixer.stripGainDb(0)) < 0.05F);  // invalid gain was not applied
    CHECK(!r.profiles.apply(json("not an object")).empty());
}
void testAdvancedSettingsInProfiles() {
    Rig r(tempDir());
    r.send({{"cmd", "set_strip"}, {"strip", "H1"}, {"fx", {{"comp", 5}, {"lowcut", 3}}}, {"limiter", true},
            {"fx_adv", {{"comp", {{"ratio", 9}}}, {"limiter", {{"ceiling", -6}}}}}});
    r.send({{"cmd", "set_bus"}, {"bus", "A1"}, {"eq", {{"3", {{"gain", 5}, {"freq", 700}, {"type", "peak"}}}}}});
    CHECK(r.send({{"cmd", "save_profile"}, {"name", "adv"}})["ok"] == true);
    // Change everything, including making another effect custom.
    r.send({{"cmd", "set_strip"}, {"strip", "H1"}, {"fx", {{"comp", 1}}}, {"limiter", false},
            {"fx_adv", {{"gate", {{"threshold", -20}}}, {"limiter", nullptr}}}});
    r.send({{"cmd", "set_bus"}, {"bus", "A1"}, {"eq", {{"3", {{"gain", 0}, {"freq", 500}}}}}});
    CHECK(r.send({{"cmd", "load_profile"}, {"name", "adv"}})["ok"] == true);
    const auto& fx = r.mixer.stripFx(0);
    CHECK(fx.knob(StripEffect::Comp) == 5.0F && fx.knob(StripEffect::LowCut) == 3.0F && fx.knob(StripEffect::Limiter) == 1.0F);
    CHECK(fx.custom(StripEffect::Comp) && fx.param(FxParam::CompRatio) == 9.0F);
    CHECK(fx.custom(StripEffect::Limiter) && fx.param(FxParam::LimiterCeiling) == -6.0F);
    CHECK(!fx.custom(StripEffect::Gate));  // was not custom in the profile -> back to automatic
    CHECK(r.mixer.busFx(0).eq[2].gain == 5.0F && r.mixer.busFx(0).eq[2].freq == 700.0F);
}

void testLabelsSurviveRestart() {
    const std::string dir = tempDir();
    {
        Rig a(dir);
        a.send({{"cmd", "set_strip"}, {"strip", "H1"}, {"label", "Mic"}});
        a.send({{"cmd", "set_bus"}, {"bus", "B1"}, {"label", "Stream"}, {"hidden", true}});
        a.profiles.saveSessionIfChanged();
    }
    Rig b(dir);
    b.profiles.restoreSession();
    const json st = b.handler.state();
    CHECK(st["strips"][0]["label"] == "Mic" && st["buses"][1]["label"] == "Stream" && st["buses"][1]["hidden"] == true);
}

void testBusMaxLevelSaved() {
    const std::string dir = tempDir();
    {
        Rig a(dir);
        a.send({{"cmd", "set_bus"}, {"bus", "A1"}, {"limiter_ceiling", -15}});
        a.profiles.saveSessionIfChanged();
    }
    Rig b(dir);
    b.profiles.restoreSession();
    CHECK(b.mixer.busFx(0).limiterCeiling.load() == -15.0F);
}

void testOldProfileFormatStillLoads() {
    Rig r(tempDir());
    // A 0.6 profile: 3-band bus EQ, no fx_adv, no strip limiter.
    const auto problems = r.profiles.apply(json{
        {"strips", {{{"name", "H1"}, {"fx", {{"comp", 4}, {"gate", 0}, {"delay", 0}, {"reverb", 0}, {"denoise", 0}}}}}},
        {"buses", {{{"name", "A1"}, {"eq", {{"low", 3}, {"mid", -2}, {"high", 1}}}, {"limiter", true}}}}});
    CHECK(problems.empty());
    CHECK(r.mixer.stripFx(0).knob(StripEffect::Comp) == 4.0F);
    CHECK(r.mixer.busFx(0).eq[0].gain == 3.0F && r.mixer.busFx(0).eq[3].gain == -2.0F && r.mixer.busFx(0).eq[5].gain == 1.0F);
}
}  // namespace

int main() {
    testSessionSurvivesRestart();
    testNamedProfiles();
    testBadProfileContentIsSafe();
    testAdvancedSettingsInProfiles();
    testLabelsSurviveRestart();
    testBusMaxLevelSaved();
    testOldProfileFormatStillLoads();
    if (failures == 0) std::puts("All profile tests passed.");
    return failures == 0 ? 0 : 1;
}
