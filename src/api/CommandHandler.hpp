// CommandHandler: turns control-protocol JSON into mixer changes.
//
// Deliberately knows nothing about sockets, so it is unit-testable and can be
// reused unchanged by the GUI socket, MIDI, macro buttons and the remote API.
// Protocol reference: docs/CONTROL_PROTOCOL.md
#pragma once

#include "audio/MixerCore.hpp"
#include "routing/DeviceRouter.hpp"

#include <nlohmann/json.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace spudmix {

inline constexpr float kFaderMinDb = -60.0F;  // VoiceMeeter fader range
inline constexpr float kFaderMaxDb = 12.0F;

enum class ChannelKind { Hardware, Virtual };

struct Channel {
    std::string name;    // "H1", "V1", "A1", "B1"...
    ChannelKind kind;
    std::string device;  // hardware: chosen node name ("" = none); virtual: our own node
    std::string label;   // the user's name for it, e.g. "Mic" ("" = none, show the code)
    bool hidden = false; // the user hid it in the mixer window
};

struct CommandResult {
    nlohmann::json reply;                  // always sent back to the caller
    bool stateChanged = false;             // broadcast new state to every client
    std::optional<bool> subscribeMeters;   // caller asked to (un)subscribe
    std::optional<nlohmann::json> event;   // extra event to broadcast (e.g. "macros")
};

// Features such as macros, VBAN and MIDI add their own commands through this
// hook, so CommandHandler stays focused on the mixer itself.
class CommandExtension {
public:
    virtual ~CommandExtension() = default;
    // Return nullopt if `cmd` is not handled by this extension.
    virtual std::optional<CommandResult> handle(const std::string& cmd, const nlohmann::json& request) = 0;
};

class CommandHandler {
public:
    // router may be null (then set_device/list_devices report an error).
    CommandHandler(MixerCore& mixer, std::vector<Channel> strips, std::vector<Channel> buses,
                   DeviceRouter* router = nullptr);

    [[nodiscard]] CommandResult handle(std::string_view line);
    [[nodiscard]] nlohmann::json state() const;
    // Effect limits (ranges, units, EQ band types) for building controls.
    [[nodiscard]] static nlohmann::json capabilities();
    // Peak levels in dB since the last call; resets the mixer's peak meters.
    [[nodiscard]] nlohmann::json takeMeters();
    [[nodiscard]] nlohmann::json devicesJson() const;
    // Set after construction because routing needs PipeWire objects that are
    // created after the control socket (which doubles as the instance lock).
    void setRouter(DeviceRouter* router) { router_ = router; }
    void addExtension(CommandExtension* extension) { extensions_.push_back(extension); }

    // Trusted startup path (command line, profiles): no "device exists" check,
    // because the device may be plugged in later. Still refuses our own nodes.
    void assignStripDevice(std::size_t strip, const std::string& device);
    void assignBusDevice(std::size_t bus, const std::string& device);

private:
    CommandResult setStrip(const nlohmann::json& request);
    CommandResult setBus(const nlohmann::json& request);
    CommandResult setDevice(const nlohmann::json& request);
    // Accepts a name ("V1") or a 0-based index. Throws std::invalid_argument.
    std::size_t resolve(const nlohmann::json& ref, const std::vector<Channel>& channels,
                        const char* what) const;

    MixerCore& mixer_;
    std::vector<Channel> strips_;
    std::vector<Channel> buses_;
    DeviceRouter* router_;
    std::vector<CommandExtension*> extensions_;
};

}  // namespace spudmix
