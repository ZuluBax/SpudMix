// Unit tests for SettingsStore (crash-safe JSON files) and macro buttons.
#include "configuration/SettingsStore.hpp"
#include "macros/Macros.hpp"

#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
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

using namespace spudmix;
using nlohmann::json;

std::string tempDir() {
    char tmpl[] = "/tmp/spudmix-test-XXXXXX";
    const char* d = mkdtemp(tmpl);
    return std::string(d != nullptr ? d : "/tmp") + "/nested/config";  // nested: save must create it
}

void testStoreRoundTripAndSafety() {
    SettingsStore store(tempDir());
    CHECK(store.load("macros", json::array()) == json::array());  // missing -> fallback
    store.save("macros", json{{"a", 1}});
    CHECK(store.load("macros", json()) == json({{"a", 1}}));
    struct stat st{};
    CHECK(stat((store.directory() + "/macros.json").c_str(), &st) == 0 && (st.st_mode & 0777) == 0600);
    CHECK(access((store.directory() + "/macros.json.tmp").c_str(), F_OK) != 0);  // no temp left
    // Corrupt file: defaults are used and the bad file is kept for inspection.
    std::ofstream(store.directory() + "/macros.json") << "{ not json";
    CHECK(store.load("macros", json::array()) == json::array());
    CHECK(access((store.directory() + "/macros.json.bad").c_str(), F_OK) == 0);
    bool threw = false;
    try { store.save("../evil", json()); } catch (const std::invalid_argument&) { threw = true; }
    CHECK(threw);  // names cannot escape the folder
}

struct Fixture {
    MixerCore mixer{2, 2};
    CommandHandler handler{mixer,
                           {{"H1", ChannelKind::Hardware, ""}, {"V1", ChannelKind::Virtual, "spudmix_v1"}},
                           {{"A1", ChannelKind::Hardware, ""}, {"B1", ChannelKind::Virtual, "spudmix_b1"}}};
    ScriptRunner script{handler};
    SettingsStore store{tempDir()};
    MacroManager macros{script, store};
    Fixture() { handler.addExtension(&macros); }
    json send(const json& j) { return handler.handle(j.dump()).reply; }
};

void testPushAndToggle() {
    Fixture f;
    json r = f.send({{"cmd", "save_macro"}, {"macro", {{"label", "Talk"}, {"mode", "push"},
                                                       {"on", "Strip[H1].Mute = 0"}, {"off", "Strip[H1].Mute = 1"}}}});
    CHECK(r["ok"] == true);
    const std::string talk = r["id"];
    f.mixer.setStripMute(0, true);
    CHECK(f.send({{"cmd", "trigger_macro"}, {"id", talk}, {"pressed", true}})["ok"] == true);
    CHECK(!f.mixer.stripMuted(0));  // push-to-talk: unmuted while held
    f.send({{"cmd", "trigger_macro"}, {"id", talk}, {"pressed", false}});
    CHECK(f.mixer.stripMuted(0));

    r = f.send({{"cmd", "save_macro"}, {"macro", {{"label", "Music off"}, {"mode", "toggle"},
                                                  {"on", "Strip[V1].Mute = 1"}, {"off", "Strip[V1].Mute = 0"}}}});
    const std::string music = r["id"];
    f.send({{"cmd", "trigger_macro"}, {"id", music}});
    CHECK(f.mixer.stripMuted(1));
    f.send({{"cmd", "trigger_macro"}, {"id", music}, {"pressed", false}});  // release: no effect for toggles
    CHECK(f.mixer.stripMuted(1));
    f.send({{"cmd", "trigger_macro"}, {"id", music}});
    CHECK(!f.mixer.stripMuted(1));
}

void testValidationAndPersistence() {
    Fixture f;
    CHECK(f.send({{"cmd", "save_macro"}, {"macro", {{"label", "Bad"}, {"on", "Strip[H1].Nope = 1"}}}})["ok"] == false);
    CHECK(f.send({{"cmd", "save_macro"}, {"macro", {{"label", ""}}}})["ok"] == false);
    CHECK(f.send({{"cmd", "save_macro"}, {"macro", {{"label", "X"}, {"mode", "sometimes"}}}})["ok"] == false);
    CHECK(f.send({{"cmd", "save_macro"}, {"macro", {{"label", std::string(65, 'x')}}}})["ok"] == false);
    CHECK(f.send({{"cmd", "save_macro"}, {"macro", {{"id", "m99"}, {"label", "X"}}}})["ok"] == false);
    CHECK(f.send({{"cmd", "trigger_macro"}, {"id", "nope"}})["ok"] == false);
    CHECK(f.send({{"cmd", "list_macros"}})["macros"].empty());

    const json r = f.send({{"cmd", "save_macro"}, {"macro", {{"label", "Loud"}, {"on", "Bus[A1].Gain += 3"}}}});
    CHECK(r["ok"] == true);
    // Edit in place keeps the id.
    CHECK(f.send({{"cmd", "save_macro"}, {"macro", {{"id", r["id"]}, {"label", "Louder"}, {"on", "Bus[A1].Gain += 6"}}}})["ok"] == true);
    // A fresh manager on the same folder sees the saved macro (survives restart).
    MacroManager reloaded(f.script, f.store);
    const json list = reloaded.listJson();
    CHECK(list.size() == 1 && list[0]["label"] == "Louder" && list[0]["id"] == r["id"]);
    CHECK(f.send({{"cmd", "delete_macro"}, {"id", r["id"]}})["ok"] == true);
    CHECK(MacroManager(f.script, f.store).listJson().empty());
}

void testMaxMacros() {
    Fixture f;
    for (int i = 0; i < 80; ++i) f.send({{"cmd", "save_macro"}, {"macro", {{"label", "M" + std::to_string(i)}}}});
    CHECK(f.send({{"cmd", "list_macros"}})["macros"].size() == 80);
    CHECK(f.send({{"cmd", "save_macro"}, {"macro", {{"label", "one too many"}}}})["ok"] == false);
}
}  // namespace

int main() {
    testStoreRoundTripAndSafety();
    testPushAndToggle();
    testValidationAndPersistence();
    testMaxMacros();
    if (failures == 0) std::puts("All settings and macro tests passed.");
    return failures == 0 ? 0 : 1;
}
