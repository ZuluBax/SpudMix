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
    CHECK(fx.comp == 4.0F && fx.gate == 2.5F && fx.reverb == 10.0F && fx.delay == 0.0F);
    const json st = f.send(R"({"cmd":"get_state"})")["state"];
    CHECK(st["strips"][0]["eq"]["high"] == -6.0);
    CHECK(st["strips"][0]["fx"]["comp"] == 4.0);
    CHECK(st["capabilities"]["denoise"].is_boolean());

    CHECK(f.send(R"({"cmd":"set_bus","bus":"A1","eq":{"mid":-3},"limiter":false})")["ok"] == true);
    CHECK(f.mixer.busFx(0).eq.mid == -3.0F);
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
    CHECK(fx.comp == 4.0F && fx.eq.low == 3.0F);  // unchanged by the rejected requests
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
