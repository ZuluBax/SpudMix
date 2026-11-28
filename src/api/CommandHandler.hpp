// CommandHandler: turns control-protocol JSON into mixer changes.
//
// Deliberately knows nothing about sockets, so it is unit-testable and can be
// reused unchanged by the GUI socket, MIDI, macro buttons and the remote API.
// Protocol reference: docs/CONTROL_PROTOCOL.md
#pragma once

#include "audio/MixerCore.hpp"

#include <nlohmann/json.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace spudmix {

inline constexpr float kFaderMinDb = -60.0F;  // VoiceMeeter fader range
inline constexpr float kFaderMaxDb = 12.0F;

struct CommandResult {
    nlohmann::json reply;                  // always sent back to the caller
    bool stateChanged = false;             // broadcast new state to every client
    std::optional<bool> subscribeMeters;   // caller asked to (un)subscribe
};

class CommandHandler {
public:
    CommandHandler(MixerCore& mixer, std::vector<std::string> stripNames,
                   std::vector<std::string> busNames);

    [[nodiscard]] CommandResult handle(std::string_view line);
    [[nodiscard]] nlohmann::json state() const;
    // Peak levels in dB since the last call; resets the mixer's peak meters.
    [[nodiscard]] nlohmann::json takeMeters();

private:
    CommandResult setStrip(const nlohmann::json& request);
    CommandResult setBus(const nlohmann::json& request);
    // Accepts a name ("V1") or a 0-based index. Throws std::invalid_argument.
    std::size_t resolve(const nlohmann::json& ref, const std::vector<std::string>& names,
                        const char* what) const;

    MixerCore& mixer_;
    std::vector<std::string> strips_;
    std::vector<std::string> buses_;
};

}  // namespace spudmix
