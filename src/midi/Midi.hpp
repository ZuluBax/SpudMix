// MidiManager: control SpudMix from MIDI controllers (faders, knobs, pads).
//
// SpudMix appears as an ALSA sequencer client "SpudMix" (PipeWire bridges ALSA
// MIDI automatically). Hardware MIDI inputs are connected to it automatically,
// including ones plugged in later.
//
// A mapping links one control (channel + CC or note) to an action:
//   - a script, e.g. "Strip[H1].Gain = @midi" (knob position 0..127 -> fader range)
//     or "Strip[H1].Mute = toggle" (on a pad press)
//   - or a macro button id (note on = press, note off = release)
// "MIDI learn": choose the action, then move/press the control you want.
// Saved in ~/.config/spudmix/midi.json.
#pragma once

#include "api/CommandHandler.hpp"
#include "api/Script.hpp"
#include "configuration/SettingsStore.hpp"
#include "macros/Macros.hpp"

#include <pipewire/pipewire.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

struct _snd_seq;

namespace spudmix {

struct MidiEvent {
    enum class Type { ControlChange, NoteOn, NoteOff } type = Type::ControlChange;
    int channel = 0;  // 0..15
    int number = 0;   // CC number or note number, 0..127
    int value = 0;    // 0..127 (velocity for notes)
};

struct MidiMapping {
    std::string id;
    bool isNote = false;
    int channel = 0;
    int number = 0;
    std::string script;  // either script...
    std::string macro;   // ...or macro id
};

class MidiManager final : public CommandExtension {
public:
    static constexpr std::size_t kMaxMappings = 256;

    // loop == nullptr: no ALSA connection (used by unit tests).
    MidiManager(pw_loop* loop, ScriptRunner& script, MacroManager& macros, const SettingsStore& store);
    ~MidiManager() override;
    MidiManager(const MidiManager&) = delete;
    MidiManager& operator=(const MidiManager&) = delete;

    void setOnStateChanged(std::function<void()> fn) { onStateChanged_ = std::move(fn); }
    void setBroadcast(std::function<void(const nlohmann::json&)> fn) { broadcast_ = std::move(fn); }

    std::optional<CommandResult> handle(const std::string& cmd, const nlohmann::json& request) override;
    // Applies one incoming event (learn or mapped action). Public for tests.
    void dispatch(const MidiEvent& event);
    [[nodiscard]] bool connected() const { return seq_ != nullptr; }

private:
    [[nodiscard]] nlohmann::json mappingsJson() const;
    void persist() const;
    void openSequencer();
    void connectHardwarePorts();
    void connectPort(int client, int port);
    static void onReadable(void* data, int fd, std::uint32_t mask);
    void readEvents();

    pw_loop* loop_;
    ScriptRunner& script_;
    MacroManager& macros_;
    const SettingsStore& store_;
    std::vector<MidiMapping> mappings_;
    unsigned nextId_ = 1;
    std::optional<MidiMapping> learning_;  // target waiting for a control
    std::optional<MidiEvent> last_;
    std::function<void()> onStateChanged_;
    std::function<void(const nlohmann::json&)> broadcast_;

    _snd_seq* seq_ = nullptr;
    int myPort_ = -1;
    std::vector<spa_source*> sources_;
};

}  // namespace spudmix
