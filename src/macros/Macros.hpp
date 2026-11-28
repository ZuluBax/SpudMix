// Macros: VoiceMeeter-style macro buttons, run inside the engine.
//
// A macro has a label, a mode and one or two scripts (see api/Script.hpp):
//   push:   "on" runs when pressed, "off" (optional) runs when released
//   toggle: each press flips it; "on" runs when it turns on, "off" when it turns off
// Saved in ~/.config/spudmix/macros.json. Also used by MIDI and hotkeys.
#pragma once

#include "api/CommandHandler.hpp"
#include "api/Script.hpp"
#include "configuration/SettingsStore.hpp"

#include <string>
#include <vector>

namespace spudmix {

struct Macro {
    std::string id;
    std::string label;
    bool toggle = false;
    std::string on;
    std::string off;
    bool active = false;  // toggle state (not saved: macros start "off")
};

class MacroManager final : public CommandExtension {
public:
    static constexpr std::size_t kMaxMacros = 80;  // same as VoiceMeeter's MacroButtons
    static constexpr std::size_t kMaxLabel = 64;
    static constexpr std::size_t kMaxScript = 4096;

    MacroManager(ScriptRunner& script, const SettingsStore& store);

    std::optional<CommandResult> handle(const std::string& cmd, const nlohmann::json& request) override;
    // pressed: true on press, false on release (only matters for push macros).
    ScriptResult trigger(const std::string& id, bool pressed);
    [[nodiscard]] nlohmann::json listJson() const;

private:
    CommandResult save(const nlohmann::json& request);
    void persist() const;
    Macro* find(const std::string& id);

    ScriptRunner& script_;
    const SettingsStore& store_;
    std::vector<Macro> macros_;
    unsigned nextId_ = 1;
};

}  // namespace spudmix
