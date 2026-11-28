#include "routing/LinkManager.hpp"

#include <algorithm>
#include <cstdio>
#include <string>

namespace spudmix {

LinkManager::LinkManager(pw_core* core, const GraphRegistry& graph) : core_(core), graph_(graph) {}

LinkManager::~LinkManager() {
    for (auto& [ports, owned] : owned_) pw_proxy_destroy(owned.proxy);
}

void LinkManager::set(const std::string& key, StereoLink link) {
    dropOwned(key);  // the old target's wires must go, even if the new one is absent
    wanted_[key] = std::move(link);
    reconcile();
}

void LinkManager::remove(const std::string& key) {
    dropOwned(key);
    wanted_.erase(key);
}

// Destroying our proxy destroys the link in PipeWire, because we created it
// with object.linger=false (verified by the device-switch integration test).
void LinkManager::dropOwned(const std::string& key) {
    for (auto it = owned_.begin(); it != owned_.end();) {
        if (it->second.key == key) {
            pw_proxy_destroy(it->second.proxy);
            it = owned_.erase(it);
        } else {
            ++it;
        }
    }
}

std::size_t LinkManager::ownedLinkCount(const std::string& key) const {
    std::size_t n = 0;
    for (const auto& [ports, owned] : owned_) n += owned.key == key ? 1 : 0;
    return n;
}

std::vector<PortInfo> LinkManager::resolve(const Endpoint& endpoint, bool output) const {
    const auto node = graph_.findNodeByName(endpoint.nodeName);
    if (!node) return {};
    std::vector<PortInfo> ports;
    for (const PortInfo& port : graph_.portsOf(node->id, output)) {
        if (port.name.rfind(endpoint.portPrefix, 0) == 0) ports.push_back(port);
    }
    return ports;
}

std::vector<std::pair<PortInfo, PortInfo>> LinkManager::pairPorts(const std::vector<PortInfo>& src,
                                                                  const std::vector<PortInfo>& dst) {
    std::vector<std::pair<PortInfo, PortInfo>> pairs;
    if (src.empty() || dst.empty()) return pairs;

    const auto byChannel = [](const std::vector<PortInfo>& ports, const char* ch) -> const PortInfo* {
        for (const PortInfo& p : ports) {
            if (p.channel == ch) return &p;
        }
        return nullptr;
    };

    // If the source names its channels FL/FR we only ever match by name.
    // Ports are announced one at a time, so a missing FR usually means "not
    // announced yet": wait for it rather than wiring FL into the right channel.
    const bool srcIsStereoNamed =
        byChannel(src, "FL") != nullptr || byChannel(src, "FR") != nullptr;

    const std::size_t dstCount = std::min<std::size_t>(dst.size(), 2);
    for (std::size_t i = 0; i < dstCount; ++i) {
        const PortInfo& d = dst[i];
        const PortInfo* s = nullptr;
        if (d.channel == "FL" || d.channel == "FR") s = byChannel(src, d.channel.c_str());
        if (s == nullptr && !srcIsStereoNamed) {
            s = byChannel(src, "MONO");
            if (s == nullptr && i < src.size()) s = &src[i];         // AUX0/AUX1...: by position
            if (s == nullptr && src.size() == 1) s = &src.front();  // single unnamed port = mono
        }
        if (s == nullptr && srcIsStereoNamed && d.channel != "FL" && d.channel != "FR" &&
            i < src.size()) {
            s = &src[i];  // stereo source into an AUX-only destination: by position
        }
        if (s != nullptr) pairs.emplace_back(*s, d);
    }
    return pairs;
}

void LinkManager::reconcile() {
    // Forget links whose ports have gone (device unplugged). PipeWire has
    // already destroyed the link itself; we only drop our handle.
    for (auto it = owned_.begin(); it != owned_.end();) {
        if (!graph_.hasPort(it->first.first) || !graph_.hasPort(it->first.second)) {
            pw_proxy_destroy(it->second.proxy);
            it = owned_.erase(it);
        } else {
            ++it;
        }
    }

    for (const auto& [name, link] : wanted_) {
        for (const auto& [src, dst] : pairPorts(resolve(link.from, true), resolve(link.to, false))) {
            const auto key = std::make_pair(src.id, dst.id);
            if (owned_.count(key) != 0 || graph_.linkExists(src.id, dst.id)) continue;

            const std::string out = std::to_string(src.id);
            const std::string in = std::to_string(dst.id);
            pw_properties* props = pw_properties_new(PW_KEY_LINK_OUTPUT_PORT, out.c_str(),
                                                     PW_KEY_LINK_INPUT_PORT, in.c_str(),
                                                     PW_KEY_OBJECT_LINGER, "false", nullptr);
            auto* proxy = static_cast<pw_proxy*>(pw_core_create_object(
                core_, "link-factory", PW_TYPE_INTERFACE_Link, PW_VERSION_LINK, &props->dict, 0));
            pw_properties_free(props);
            if (proxy == nullptr) {
                std::fprintf(stderr, "spudmix: failed to link %s:%s -> %s:%s\n",
                             link.from.nodeName.c_str(), src.name.c_str(),
                             link.to.nodeName.c_str(), dst.name.c_str());
                continue;
            }
            owned_[key] = Owned{proxy, name};
        }
    }
}

}  // namespace spudmix
