// Script: a tiny VoiceMeeter-style command language shared by macro buttons,
// MIDI mappings, VBAN-TEXT and the remote API.
//
//   Strip[0].Gain = -6;         Strip[H1].Mute = toggle;   Strip[V1].B1 = 1
//   Bus[A1].Gain += 3;          Strip[H2].EQ.Low = 4;      Strip[H1].Comp = 5
//   Bus[B1].Limiter = 0;        Strip[H1].Gain = @midi     (@midi only in MIDI mappings)
//
// Statements are separated by ';' or new lines. Names are case-insensitive.
// Indexes start at 0 (like VoiceMeeter); names (H1, V1, A1, B1...) also work.
// Every statement becomes a normal control-protocol request, so the same
// validation applies; nothing here touches the mixer directly.
#pragma once

#include "api/CommandHandler.hpp"

#include <optional>
#include <string>
#include <vector>

namespace spudmix {

struct ScriptResult {
    bool ok = true;
    std::vector<std::string> errors;  // one per failed statement, with its text
    bool stateChanged = false;
};

class ScriptRunner {
public:
    explicit ScriptRunner(CommandHandler& handler) : handler_(handler) {}

    // midiValue (0..1) replaces "@midi"; a script using @midi without it is an error.
    ScriptResult run(const std::string& script, std::optional<float> midiValue = std::nullopt);

    // Parse only (no changes): used to validate macros before saving them.
    [[nodiscard]] std::vector<std::string> validate(const std::string& script) const;

private:
    CommandHandler& handler_;
};

}  // namespace spudmix
