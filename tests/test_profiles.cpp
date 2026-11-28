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
           r.mixer.stripFx(0).eq.low == 3.0F && r.mixer.stripFx(0).comp == 4.0F &&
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
}  // namespace

int main() {
    testSessionSurvivesRestart();
    testNamedProfiles();
    testBadProfileContentIsSafe();
    if (failures == 0) std::puts("All profile tests passed.");
    return failures == 0 ? 0 : 1;
}
