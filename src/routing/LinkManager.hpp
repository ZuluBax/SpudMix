// LinkManager: keeps the wires (PipeWire links) that SpudMix wants in place.
//
// You describe the wanted connections once ("stereo from node X to node Y").
// Whenever the graph changes, reconcile() creates any wire that is missing.
// So if a USB headset is unplugged and plugged back in, its links come back on
// their own; that is the core of device recovery.
//
// Channel matching, in order of preference:
//   1. by channel name (FL->FL, FR->FR)
//   2. a mono source (MONO) feeds both FL and FR
//   3. by position (1st port -> 1st port), for devices exposing AUX0, AUX1...
#pragma once

#include "devices/GraphRegistry.hpp"

#include <pipewire/pipewire.h>

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace spudmix {

struct Endpoint {
    std::string nodeName;
    std::string portPrefix;  // only ports whose name starts with this (empty = all)
};

struct StereoLink {
    Endpoint from;  // its output ports are used
    Endpoint to;    // its input ports are used
};

class LinkManager {
public:
    LinkManager(pw_core* core, const GraphRegistry& graph);
    ~LinkManager();
    LinkManager(const LinkManager&) = delete;
    LinkManager& operator=(const LinkManager&) = delete;

    void want(StereoLink link) { wanted_.push_back(std::move(link)); }
    void reconcile();
    [[nodiscard]] std::size_t ownedLinkCount() const { return owned_.size(); }

    // Pure helper, exposed for unit tests: picks which source port feeds each
    // of the (up to 2) destination ports. Returns (sourcePort, destPort) pairs.
    static std::vector<std::pair<PortInfo, PortInfo>> pairPorts(const std::vector<PortInfo>& src,
                                                                const std::vector<PortInfo>& dst);

private:
    [[nodiscard]] std::vector<PortInfo> resolve(const Endpoint& endpoint, bool output) const;

    pw_core* core_;
    const GraphRegistry& graph_;
    std::vector<StereoLink> wanted_;
    // Links we created, keyed by (output port id, input port id).
    std::map<std::pair<std::uint32_t, std::uint32_t>, pw_proxy*> owned_;
};

}  // namespace spudmix
