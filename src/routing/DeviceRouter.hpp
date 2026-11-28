// DeviceRouter: "connect hardware strip/bus N to device X", without PipeWire types.
//
// CommandHandler talks to this interface, so the control protocol can be unit
// tested with a fake router; EngineRouting is the real PipeWire implementation.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace spudmix {

struct DeviceInfo {
    std::string name;         // stable PipeWire node.name, used for routing and profiles
    std::string description;  // what the user sees
};

struct DeviceLists {
    std::vector<DeviceInfo> inputs;   // microphones, line-ins, other apps' virtual sources
    std::vector<DeviceInfo> outputs;  // speakers, headsets, HDMI...
};

class DeviceRouter {
public:
    virtual ~DeviceRouter() = default;
    [[nodiscard]] virtual DeviceLists devices() const = 0;
    // device "" means "not connected".
    virtual void assignStrip(std::size_t strip, const std::string& device) = 0;
    virtual void assignBus(std::size_t bus, const std::string& device) = 0;
};

// Our own virtual devices start with this; they must never be picked as a
// hardware device, or SpudMix would feed its own output back into itself.
inline constexpr const char* kOwnNodePrefix = "spudmix_";

}  // namespace spudmix
