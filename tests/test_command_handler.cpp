// Unit tests for the control protocol (CommandHandler).
#include "api/CommandHandler.hpp"

#include <cmath>
#include <cstdio>
#include <string>

namespace {
int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                 \
        }                                                               \
    } while (0)

using nlohmann::json;
using spudmix::Channel;
using spudmix::ChannelKind;
using spudmix::CommandHandler;
using spudmix::MixerCore;
using spudmix::StripEffect;

// Records what the handler asked the routing layer to do.
struct FakeRouter : spudmix::DeviceRouter {
    std::vector<std::string> calls;
    spudmix::DeviceLists devices() const override {
        return {{{"mic_a", "Mic A"}, {"mic_b", "Mic B"}}, {{"spk_a", "Speakers A"}}};
    }
    void assignStrip(std::size_t strip, const std::string& device) override {
        calls.push_back("strip" + std::to_string(strip) + "=" + device);
    }
    void assignBus(std::size_t bus, const std::string& device) override {
        calls.push_back("bus" + std::to_string(bus) + "=" + device);
    }
};

struct Fixture {
    MixerCore mixer{2, 2};
    FakeRouter router;
    CommandHandler handler{mixer,
                           {{"H1", ChannelKind::Hardware, ""}, {"V1", ChannelKind::Virtual, "spudmix_v1"}},
                           {{"A1", ChannelKind::Hardware, ""}, {"B1", ChannelKind::Virtual, "spudmix_b1"}},
                           &router};
    json send(const std::string& line) { return handler.handle(line).reply; }
};

std::string errorOf(const json& reply) { return reply.value("error", std::string()); }

void testGetState() {
    Fixture f;
    f.mixer.setRoute(1, 0, true);
    const json r = f.send(R"({"cmd":"get_state","id":7})");
    CHECK(r["ok"] == true);
    CHECK(r["id"] == 7);
    CHECK(r["state"]["strips"].size() == 2);
    CHECK(r["state"]["strips"][1]["name"] == "V1");
    CHECK(r["state"]["strips"][1]["routes"]["A1"] == true);
    CHECK(r["state"]["strips"][1]["routes"]["B1"] == false);
    CHECK(r["state"]["buses"][1]["name"] == "B1");
    CHECK(r["state"]["buses"][0]["gain_db"] == 0.0);
}

void testSetStripAppliesEverything() {
    Fixture f;
    const auto result = f.handler.handle(
        R"({"cmd":"set_strip","strip":"V1","gain_db":-6,"mute":true,"solo":true,"routes":{"B1":true}})");
    CHECK(result.reply["ok"] == true);
    CHECK(result.stateChanged);
    CHECK(std::fabs(f.mixer.stripGainDb(1) + 6.0F) < 1e-3F);
    CHECK(f.mixer.stripMuted(1));
    CHECK(f.mixer.stripSolo(1));
    CHECK(f.mixer.route(1, 1));
    CHECK(!f.mixer.stripMuted(0));  // other strip untouched
    // By index as well as by name.
    CHECK(f.send(R"({"cmd":"set_strip","strip":0,"mute":true})")["ok"] == true);
    CHECK(f.mixer.stripMuted(0));
}

void testSetBus() {
    Fixture f;
    CHECK(f.send(R"({"cmd":"set_bus","bus":"A1","gain_db":-10.5,"mute":true})")["ok"] == true);
    CHECK(std::fabs(f.mixer.busGainDb(0) + 10.5F) < 1e-3F);
    CHECK(f.mixer.busMuted(0));
    CHECK(!f.mixer.busMuted(1));
}

void testRejectsBadInputWithoutPartialChanges() {
    Fixture f;
    // Valid mute but invalid gain: NOTHING may be applied.
    json r = f.send(R"({"cmd":"set_strip","strip":"V1","mute":true,"gain_db":50})");
    CHECK(r["ok"] == false);
    CHECK(errorOf(r).find("between -60 and 12") != std::string::npos);
    CHECK(!f.mixer.stripMuted(1));
    // Unknown bus in routes, after a valid one: nothing applied.
    r = f.send(R"({"cmd":"set_strip","strip":"V1","routes":{"A1":true,"Z9":true}})");
    CHECK(r["ok"] == false);
    CHECK(!f.mixer.route(1, 0));

    CHECK(f.send("not json")["ok"] == false);
    CHECK(f.send("[1,2]")["ok"] == false);
    CHECK(f.send(R"({"nocmd":1})")["ok"] == false);
    CHECK(errorOf(f.send(R"({"cmd":"explode"})")).find("unknown cmd") != std::string::npos);
    CHECK(f.send(R"({"cmd":"set_strip","strip":"X9","mute":true})")["ok"] == false);
    CHECK(f.send(R"({"cmd":"set_strip","strip":2,"mute":true})")["ok"] == false);
    CHECK(f.send(R"({"cmd":"set_strip","strip":-1,"mute":true})")["ok"] == false);
    CHECK(f.send(R"({"cmd":"set_strip","strip":"V1","mute":"yes"})")["ok"] == false);
    CHECK(f.send(R"({"cmd":"set_strip","strip":"V1","gain_db":"loud"})")["ok"] == false);
    CHECK(f.send(R"({"cmd":"set_strip","strip":"V1"})")["ok"] == false);  // nothing to change
    CHECK(f.send(R"({"cmd":"set_bus","bus":"B1","gain_db":-61})")["ok"] == false);
    CHECK(f.send(R"({"cmd":"set_strip","strip":"V1","gain_db":-6,"id":"abc"})")["id"] == "abc");
    // Error replies must not claim a state change.
    CHECK(!f.handler.handle(R"({"cmd":"set_bus","bus":"Q"})").stateChanged);
}

void testStateShowsKindAndDevice() {
    Fixture f;
    const json st = f.send(R"({"cmd":"get_state"})")["state"];
    CHECK(st["strips"][0]["kind"] == "hardware");
    CHECK(st["strips"][0]["device"] == "");
    CHECK(st["strips"][1]["kind"] == "virtual");
    CHECK(st["strips"][1]["device"] == "spudmix_v1");
    CHECK(st["buses"][1]["kind"] == "virtual");
}

void testListDevices() {
    Fixture f;
    const json r = f.send(R"({"cmd":"list_devices"})");
    CHECK(r["ok"] == true);
    CHECK(r["devices"]["inputs"].size() == 2);
    CHECK(r["devices"]["inputs"][1]["name"] == "mic_b");
    CHECK(r["devices"]["outputs"][0]["description"] == "Speakers A");
}

void testSetDevice() {
    Fixture f;
    auto result = f.handler.handle(R"({"cmd":"set_device","strip":"H1","device":"mic_b"})");
    CHECK(result.reply["ok"] == true);
    CHECK(result.stateChanged);
    CHECK(f.router.calls.size() == 1 && f.router.calls[0] == "strip0=mic_b");
    CHECK(f.send(R"({"cmd":"get_state"})")["state"]["strips"][0]["device"] == "mic_b");

    CHECK(f.send(R"({"cmd":"set_device","bus":"A1","device":"spk_a"})")["ok"] == true);
    CHECK(f.router.calls.back() == "bus0=spk_a");
    // Disconnect.
    CHECK(f.send(R"({"cmd":"set_device","strip":0,"device":""})")["ok"] == true);
    CHECK(f.router.calls.back() == "strip0=");
    CHECK(f.send(R"({"cmd":"get_state"})")["state"]["strips"][0]["device"] == "");
}

void testSetDeviceRejections() {
    Fixture f;
    // Our own devices would create a feedback loop.
    json r = f.send(R"({"cmd":"set_device","bus":"A1","device":"spudmix_v1"})");
    CHECK(r["ok"] == false && errorOf(r).find("feedback") != std::string::npos);
    // Virtual channels have a fixed device.
    r = f.send(R"({"cmd":"set_device","strip":"V1","device":"mic_a"})");
    CHECK(r["ok"] == false && errorOf(r).find("virtual") != std::string::npos);
    // Wrong kind of device: an output on an input strip, and vice versa.
    CHECK(f.send(R"({"cmd":"set_device","strip":"H1","device":"spk_a"})")["ok"] == false);
    CHECK(f.send(R"({"cmd":"set_device","bus":"A1","device":"mic_a"})")["ok"] == false);
    CHECK(f.send(R"({"cmd":"set_device","strip":"H1","device":"nope"})")["ok"] == false);
    CHECK(f.send(R"({"cmd":"set_device","strip":"H1","device":42})")["ok"] == false);
    CHECK(f.send(R"({"cmd":"set_device","strip":"H1"})")["ok"] == false);
    CHECK(f.send(R"({"cmd":"set_device","strip":"H1","bus":"A1","device":"mic_a"})")["ok"] == false);
    CHECK(f.send(R"({"cmd":"set_device","device":"mic_a"})")["ok"] == false);
    CHECK(f.router.calls.empty());  // nothing reached the routing layer
}

void testEffectsSettings() {
    Fixture f;
    json r = f.send(R"({"cmd":"set_strip","strip":"H1","eq":{"low":3,"high":-6},"fx":{"comp":4,"gate":2.5,"reverb":10}})");
    CHECK(r["ok"] == true);
    auto& fx = f.mixer.stripFx(0);
    CHECK(fx.eq.low == 3.0F && fx.eq.mid == 0.0F && fx.eq.high == -6.0F);
    CHECK(fx.knob(StripEffect::Comp) == 4.0F && fx.knob(StripEffect::Gate) == 2.5F &&
          fx.knob(StripEffect::Reverb) == 10.0F && fx.knob(StripEffect::Delay) == 0.0F);
    const json st = f.send(R"({"cmd":"get_state"})")["state"];
    CHECK(st["strips"][0]["eq"]["high"] == -6.0);
    CHECK(st["strips"][0]["fx"]["comp"] == 4.0);
    CHECK(st["capabilities"]["denoise"].is_boolean());

    CHECK(f.send(R"({"cmd":"set_bus","bus":"A1","eq":{"mid":-3},"limiter":false})")["ok"] == true);
    CHECK(f.mixer.busFx(0).eq[3].gain == -3.0F);  // old "mid" name -> band 4
    CHECK(!f.mixer.busFx(0).limiter.load());
    CHECK(f.send(R"({"cmd":"get_state"})")["state"]["buses"][0]["limiter"] == false);

    // Validation: nothing applied on any error.
    CHECK(f.send(R"({"cmd":"set_strip","strip":"H1","eq":{"low":13}})")["ok"] == false);
    CHECK(f.send(R"({"cmd":"set_strip","strip":"H1","eq":{"bass":3}})")["ok"] == false);
    CHECK(f.send(R"({"cmd":"set_strip","strip":"H1","fx":{"comp":11}})")["ok"] == false);
    CHECK(f.send(R"({"cmd":"set_strip","strip":"H1","fx":{"comp":-1}})")["ok"] == false);
    CHECK(f.send(R"({"cmd":"set_strip","strip":"H1","fx":{"flanger":1}})")["ok"] == false);
    CHECK(f.send(R"({"cmd":"set_strip","strip":"H1","fx":"loud"})")["ok"] == false);
    CHECK(f.send(R"({"cmd":"set_strip","strip":"H1","mute":true,"fx":{"gate":99}})")["ok"] == false);
    CHECK(!f.mixer.stripMuted(0));
    CHECK(f.send(R"({"cmd":"set_bus","bus":"A1","limiter":"yes"})")["ok"] == false);
    CHECK(fx.knob(StripEffect::Comp) == 4.0F && fx.eq.low == 3.0F);  // unchanged by the rejected requests
}

void testNewFiltersAndAdvancedSettings() {
    Fixture f;
    // New knobs and the strip limiter.
    CHECK(f.send(R"({"cmd":"set_strip","strip":"H1","fx":{"lowcut":5,"deess":3},"limiter":true})")["ok"] == true);
    auto& fx = f.mixer.stripFx(0);
    CHECK(fx.knob(StripEffect::LowCut) == 5.0F && fx.knob(StripEffect::DeEss) == 3.0F);
    CHECK(fx.knob(StripEffect::Limiter) == 1.0F);
    json st = f.send(R"({"cmd":"get_state"})")["state"];
    CHECK(st["strips"][0]["limiter"] == true && st["strips"][1]["limiter"] == false);
    CHECK(st["strips"][0]["fx"]["lowcut"] == 5.0 && !st["strips"][0]["fx"].contains("limiter"));
    CHECK(st["strips"][0]["fx_params"]["lowcut"]["freq"] == 130.0);  // auto from the knob
    CHECK(st["strips"][0]["fx_custom"].empty());
    CHECK(st["capabilities"]["fx_params"]["comp"]["ratio"]["max"] == 20.0);
    CHECK(st["capabilities"]["eq_types"].size() == 5);

    // Advanced settings make an effect custom, and only change what was given.
    CHECK(f.send(R"({"cmd":"set_strip","strip":"H1","fx_adv":{"comp":{"ratio":8,"attack":0.5}}})")["ok"] == true);
    st = f.send(R"({"cmd":"get_state"})")["state"];
    CHECK(st["strips"][0]["fx_custom"] == json::array({"comp"}));
    CHECK(st["strips"][0]["fx_params"]["comp"]["ratio"] == 8.0 && st["strips"][0]["fx_params"]["comp"]["attack"] == 0.5);
    CHECK(st["strips"][0]["fx_params"]["comp"]["release"] == 120.0);
    // null = back to automatic.
    CHECK(f.send(R"({"cmd":"set_strip","strip":"H1","fx_adv":{"comp":null}})")["ok"] == true);
    CHECK(!fx.custom(StripEffect::Comp) && fx.param(spudmix::FxParam::CompRatio) == 1.5F);  // knob off: shows knob-1 settings
    // Knobs + advanced in one request (as profiles do): advanced wins.
    CHECK(f.send(R"({"cmd":"set_strip","strip":"H1","fx":{"gate":4},"fx_adv":{"gate":{"threshold":-50}}})")["ok"] == true);
    CHECK(fx.custom(StripEffect::Gate) && fx.param(spudmix::FxParam::GateThreshold) == -50.0F);

    // Validation, nothing applied on any error.
    const char* bad[] = {
        R"({"cmd":"set_strip","strip":"H1","fx_adv":{"comp":{"ratio":30}}})",
        R"({"cmd":"set_strip","strip":"H1","fx_adv":{"comp":{"wobble":1}}})",
        R"({"cmd":"set_strip","strip":"H1","fx_adv":{"flanger":{"x":1}}})",
        R"({"cmd":"set_strip","strip":"H1","fx_adv":{"denoise":{"x":1}}})",
        R"({"cmd":"set_strip","strip":"H1","fx_adv":{"comp":{}}})",
        R"({"cmd":"set_strip","strip":"H1","fx_adv":{"comp":"loud"}})",
        R"({"cmd":"set_strip","strip":"H1","fx_adv":[1]})",
        R"({"cmd":"set_strip","strip":"H1","fx":{"limiter":1}})",
        R"({"cmd":"set_strip","strip":"H1","limiter":1})",
        R"({"cmd":"set_strip","strip":"H1","mute":true,"fx_adv":{"lowcut":{"freq":5}}})",
        R"({"cmd":"set_strip","strip":"H1","fx_adv":{"limiter":{"ceiling":0.5}}})",
    };
    for (const char* b : bad) CHECK(f.send(b)["ok"] == false);
    CHECK(!f.mixer.stripMuted(0) && fx.param(spudmix::FxParam::LowCutFreq) == 130.0F);
}

void testBusSixBandEqProtocol() {
    Fixture f;
    CHECK(f.send(R"({"cmd":"set_bus","bus":"A1","eq":{"2":{"gain":4,"freq":250,"q":2},"6":{"type":"high_cut"}}})")["ok"] == true);
    const auto& eq = f.mixer.busFx(0).eq;
    CHECK(eq[1].gain == 4.0F && eq[1].freq == 250.0F && eq[1].q == 2.0F);
    CHECK(eq[5].type == static_cast<int>(spudmix::EqBandType::HighCut));
    const json st = f.send(R"({"cmd":"get_state"})")["state"];
    CHECK(st["buses"][0]["eq"]["2"]["gain"] == 4.0 && st["buses"][0]["eq"]["6"]["type"] == "high_cut");
    CHECK(st["buses"][0]["eq"]["1"]["type"] == "low_shelf" && st["buses"][0]["eq"]["1"]["freq"] == 80.0);
    CHECK(st["buses"][1]["eq"]["4"]["gain"] == 0.0);
    // Old 3-band names still work.
    CHECK(f.send(R"({"cmd":"set_bus","bus":"A1","eq":{"low":2,"high":-3}})")["ok"] == true);
    CHECK(eq[0].gain == 2.0F && eq[5].gain == -3.0F);
    const char* bad[] = {
        R"({"cmd":"set_bus","bus":"A1","eq":{"7":{"gain":1}}})",
        R"({"cmd":"set_bus","bus":"A1","eq":{"0":{"gain":1}}})",
        R"({"cmd":"set_bus","bus":"A1","eq":{"1":{"gain":13}}})",
        R"({"cmd":"set_bus","bus":"A1","eq":{"1":{"freq":10}}})",
        R"({"cmd":"set_bus","bus":"A1","eq":{"1":{"q":0.1}}})",
        R"({"cmd":"set_bus","bus":"A1","eq":{"1":{"type":"notch"}}})",
        R"({"cmd":"set_bus","bus":"A1","eq":{"1":{"slope":1}}})",
        R"({"cmd":"set_bus","bus":"A1","eq":{"1":3}})",
        R"({"cmd":"set_bus","bus":"A1","gain_db":-5,"eq":{"3":{"gain":"x"}}})",
    };
    for (const char* b : bad) CHECK(f.send(b)["ok"] == false);
    CHECK(eq[2].gain == 0.0F && std::fabs(f.mixer.busGainDb(0)) < 0.05F);  // nothing half-applied
}

void testLabelsAndHiding() {
    Fixture f;
    json st = f.send(R"({"cmd":"get_state"})")["state"];
    CHECK(st["strips"][0]["label"] == "" && st["strips"][0]["hidden"] == false);
    CHECK(f.send(R"({"cmd":"set_strip","strip":"H1","label":"  Mic  "})")["ok"] == true);
    CHECK(f.send(R"({"cmd":"set_bus","bus":"B1","label":"Stream","hidden":true})")["ok"] == true);
    st = f.send(R"({"cmd":"get_state"})")["state"];
    CHECK(st["strips"][0]["label"] == "Mic");  // trimmed
    CHECK(st["buses"][1]["label"] == "Stream" && st["buses"][1]["hidden"] == true);
    CHECK(st["strips"][0]["name"] == "H1");    // the code never changes
    CHECK(f.send(R"({"cmd":"set_strip","strip":"H1","label":""})")["ok"] == true);  // back to no name
    CHECK(f.send(R"({"cmd":"get_state"})")["state"]["strips"][0]["label"] == "");
    CHECK(f.send(R"({"cmd":"set_strip","strip":"H1","label":"Mic é"})")["ok"] == true);  // UTF-8 is fine
    const char* bad[] = {
        R"({"cmd":"set_strip","strip":"H1","label":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"})",
        R"({"cmd":"set_strip","strip":"H1","label":"bad\nname"})",
        R"({"cmd":"set_strip","strip":"H1","label":5})",
        R"({"cmd":"set_strip","strip":"H1","hidden":"yes"})",
        R"({"cmd":"set_strip","strip":"H1","mute":true,"label":"ok","hidden":1})",
    };
    for (const char* b : bad) CHECK(f.send(b)["ok"] == false);
    CHECK(!f.mixer.stripMuted(0));
    CHECK(f.send(R"({"cmd":"get_state"})")["state"]["strips"][0]["label"] == "Mic é");  // unchanged
}

void testBusMaxLevel() {
    Fixture f;
    CHECK(f.send(R"({"cmd":"get_state"})")["state"]["buses"][0]["limiter_ceiling"] == -1.0);
    CHECK(f.send(R"({"cmd":"set_bus","bus":"A1","limiter_ceiling":-12})")["ok"] == true);
    CHECK(f.mixer.busFx(0).limiterCeiling.load() == -12.0F);
    CHECK(f.send(R"({"cmd":"get_state"})")["state"]["buses"][0]["limiter_ceiling"] == -12.0);
    CHECK(f.send(R"({"cmd":"get_state"})")["state"]["capabilities"]["bus_ceiling"] == json::array({-30.0, 0.0}));
    CHECK(f.send(R"({"cmd":"set_bus","bus":"A1","limiter_ceiling":3})")["ok"] == false);    // above 0 dBFS
    CHECK(f.send(R"({"cmd":"set_bus","bus":"A1","limiter_ceiling":-31})")["ok"] == false);
    CHECK(f.send(R"({"cmd":"set_bus","bus":"A1","limiter_ceiling":"low"})")["ok"] == false);
    CHECK(f.send(R"({"cmd":"set_bus","bus":"A1","gain_db":-5,"limiter_ceiling":99})")["ok"] == false);
    CHECK(f.mixer.busFx(0).limiterCeiling.load() == -12.0F && std::fabs(f.mixer.busGainDb(0)) < 0.05F);
}

void testSubscribe() {
    Fixture f;
    auto r = f.handler.handle(R"({"cmd":"subscribe"})");
    CHECK(r.subscribeMeters.has_value() && *r.subscribeMeters);
    r = f.handler.handle(R"({"cmd":"subscribe","meters":false})");
    CHECK(r.subscribeMeters.has_value() && !*r.subscribeMeters);
    CHECK(!f.handler.handle(R"({"cmd":"get_state"})").subscribeMeters.has_value());
}

void testMetersInDb() {
    Fixture f;
    f.mixer.setRoute(1, 1, true);
    float left[4] = {0.5F, 0.5F, 0.5F, 0.5F};
    const float* in[4] = {nullptr, nullptr, left, nullptr};
    float o[4][4] = {};
    float* out[4] = {o[0], o[1], o[2], o[3]};
    f.mixer.process(in, out, 4);
    const json m = f.handler.takeMeters();
    CHECK(m["event"] == "meters");
    CHECK(std::fabs(m["strips"][1][0].get<double>() + 6.0) < 0.1);  // 0.5 = -6 dB
    CHECK(m["strips"][1][1] == -96.0);                              // silent channel
    CHECK(std::fabs(m["buses"][1][0].get<double>() + 6.0) < 0.1);
    CHECK(f.handler.takeMeters()["strips"][1][0] == -96.0);         // reset after read
}
}  // namespace

int main() {
    testGetState();
    testSetStripAppliesEverything();
    testSetBus();
    testRejectsBadInputWithoutPartialChanges();
    testNewFiltersAndAdvancedSettings();
    testBusSixBandEqProtocol();
    testLabelsAndHiding();
    testBusMaxLevel();
    testSubscribe();
    testMetersInDb();
    testStateShowsKindAndDevice();
    testListDevices();
    testSetDevice();
    testSetDeviceRejections();
    testEffectsSettings();
    if (failures == 0) std::puts("All CommandHandler tests passed.");
    return failures == 0 ? 0 : 1;
}
