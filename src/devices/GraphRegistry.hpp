// GraphRegistry: a live, read-only picture of the PipeWire graph
// (nodes = devices/apps, ports = their channels, links = wires between ports).
//
// PipeWire tells every client about every object through the "registry".
// We keep a copy so the routing code can find ports by device name, and so it
// can notice when a device disappears or comes back (the basis of device recovery).
// All methods run on the PipeWire main-loop thread only.
#pragma once

#include <pipewire/pipewire.h>

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace spudmix {

struct NodeInfo {
    std::uint32_t id = 0;
    std::string name;         // node.name: stable machine name, used for routing
    std::string description;  // node.description: human-friendly name
    std::string mediaClass;   // e.g. "Audio/Sink", "Audio/Source"
};

struct PortInfo {
    std::uint32_t id = 0;
    std::uint32_t nodeId = 0;
    bool isOutput = false;
    bool isMonitor = false;
    std::uint32_t index = 0;  // port.id: order of the port within its node
    std::string name;         // e.g. "playback_FL", "capture_FR", "monitor_FL"
    std::string channel;      // e.g. "FL", "FR", "MONO", "AUX0" (may be empty)
};

struct LinkInfo {
    std::uint32_t id = 0;
    std::uint32_t outputPort = 0;
    std::uint32_t inputPort = 0;
};

class GraphRegistry {
public:
    explicit GraphRegistry(pw_core* core);
    ~GraphRegistry();
    GraphRegistry(const GraphRegistry&) = delete;
    GraphRegistry& operator=(const GraphRegistry&) = delete;

    // Called after any node/port/link is added or removed.
    void setOnChange(std::function<void()> callback) { onChange_ = std::move(callback); }

    [[nodiscard]] const std::map<std::uint32_t, NodeInfo>& nodes() const { return nodes_; }
    [[nodiscard]] std::optional<NodeInfo> findNodeByName(const std::string& name) const;
    // Ports of a node in one direction, sorted by their index within the node.
    [[nodiscard]] std::vector<PortInfo> portsOf(std::uint32_t nodeId, bool output) const;
    [[nodiscard]] bool hasPort(std::uint32_t portId) const { return ports_.count(portId) != 0; }
    [[nodiscard]] bool linkExists(std::uint32_t outputPort, std::uint32_t inputPort) const;

private:
    static const pw_registry_events kEvents;
    static void onGlobal(void* data, std::uint32_t id, std::uint32_t permissions,
                         const char* type, std::uint32_t version, const spa_dict* props);
    static void onGlobalRemove(void* data, std::uint32_t id);
    void notify() const;

    pw_registry* registry_ = nullptr;
    spa_hook listener_{};
    std::map<std::uint32_t, NodeInfo> nodes_;
    std::map<std::uint32_t, PortInfo> ports_;
    std::map<std::uint32_t, LinkInfo> links_;
    std::function<void()> onChange_;
};

}  // namespace spudmix
