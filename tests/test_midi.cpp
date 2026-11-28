// Unit tests for MIDI mapping and learn (no ALSA needed: events are injected).
#include "midi/Midi.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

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
    char tmpl[] = "/tmp/spudmix-midi-XXXXXX";
    const char* d = mkdtemp(tmpl);
    return d != nullptr ? d : "/tmp";
}

struct Fixture {
    MixerCore mixer{2, 2};
    CommandHandler handler{mixer,
                           {{"H1", ChannelKind::Hardware, ""}, {"V1", ChannelKind::Virtual, "spudmix_v1"}},
                           {{"A1", ChannelKind::Hardware, ""}, {"B1", ChannelKind::Virtual, "spudmix_b1"}}};
    ScriptRunner script{handler};
    SettingsStore store{tempDir()};
    MacroManager macros{script, store};
    MidiManager midi{nullptr, script, macros, store};
    Fixture() { handler.addExtension(&macros); handler.addExtension(&midi); }
    json send(const json& j) { return handler.handle(j.dump()).reply; }
};

MidiEvent cc(int ch, int num, int val) { return {MidiEvent::Type::ControlChange, ch, num, val}; }
MidiEvent noteOn(int ch, int num) { return {MidiEvent::Type::NoteOn, ch, num, 100}; }
MidiEvent noteOff(int ch, int num) { return {MidiEvent::Type::NoteOff, ch, num, 0}; }

void testLearnFaderAndUse() {
    Fixture f;
    CHECK(f.send({{"cmd", "midi_learn"}, {"script", "Strip[H1].Gain = @midi"}})["ok"] == true);
    f.midi.dispatch(cc(0, 7, 64));                      // the learning move: creates the mapping only
    CHECK(std::fabs(f.mixer.stripGainDb(0)) < 0.05F);   // unchanged
    f.midi.dispatch(cc(0, 7, 127));
    CHECK(std::fabs(f.mixer.stripGainDb(0) - 12.0F) < 0.05F);
    f.midi.dispatch(cc(0, 7, 0));
    CHECK(std::fabs(f.mixer.stripGainDb(0) + 60.0F) < 0.05F);
    f.midi.dispatch(cc(1, 7, 127));                     // other channel: not mapped
    CHECK(std::fabs(f.mixer.stripGainDb(0) + 60.0F) < 0.05F);
    const json st = f.send({{"cmd", "get_midi"}});
    CHECK(st["mappings"].size() == 1 && st["mappings"][0]["type"] == "cc" && st["mappings"][0]["number"] == 7 &&
          st["mappings"][0]["channel"] == 1 && st["last"]["value"] == 127);
}

void testPadToggleAndMacro() {
    Fixture f;
    f.send({{"cmd", "midi_learn"}, {"script", "Strip[V1].Mute = toggle"}});
    f.midi.dispatch(noteOn(9, 36));
    f.midi.dispatch(noteOff(9, 36));
    f.midi.dispatch(noteOn(9, 36));
    CHECK(f.mixer.stripMuted(1));
    f.midi.dispatch(noteOff(9, 36));                    // release does not toggle back
    CHECK(f.mixer.stripMuted(1));

    const json m = f.send({{"cmd", "save_macro"}, {"macro", {{"label", "PTT"}, {"on", "Strip[H1].Mute = 0"}, {"off", "Strip[H1].Mute = 1"}}}});
    f.send({{"cmd", "midi_learn"}, {"macro", m["id"]}});
    f.midi.dispatch(noteOn(0, 40));                     // learn
    f.mixer.setStripMute(0, true);
    f.midi.dispatch(noteOn(0, 40));
    CHECK(!f.mixer.stripMuted(0));                      // held = talk
    f.midi.dispatch(noteOff(0, 40));
    CHECK(f.mixer.stripMuted(0));
}

void testRelearnReplacesAndDelete() {
    Fixture f;
    f.send({{"cmd", "midi_learn"}, {"script", "Strip[H1].Gain = @midi"}});
    f.midi.dispatch(cc(0, 1, 10));
    f.send({{"cmd", "midi_learn"}, {"script", "Strip[V1].Gain = @midi"}});
    f.midi.dispatch(cc(0, 1, 10));                      // same knob: replaces the old mapping
    json st = f.send({{"cmd", "get_midi"}});
    CHECK(st["mappings"].size() == 1 && st["mappings"][0]["script"] == "Strip[V1].Gain = @midi");
    // Survives restart.
    MidiManager again(nullptr, f.script, f.macros, f.store);
    CHECK(f.send({{"cmd", "delete_midi_mapping"}, {"id", st["mappings"][0]["id"]}})["ok"] == true);
    CHECK(f.send({{"cmd", "get_midi"}})["mappings"].empty());
    CHECK(f.send({{"cmd", "midi_learn"}, {"script", "Strip[H1].Bogus = 1"}})["ok"] == false);
    CHECK(f.send({{"cmd", "midi_learn"}})["ok"] == false);
    CHECK(f.send({{"cmd", "delete_midi_mapping"}, {"id", "nope"}})["ok"] == false);
}
}  // namespace

int main() {
    testLearnFaderAndUse();
    testPadToggleAndMacro();
    testRelearnReplacesAndDelete();
    if (failures == 0) std::puts("All MIDI tests passed.");
    return failures == 0 ? 0 : 1;
}
