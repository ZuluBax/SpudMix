#include "devices/GraphRegistry.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

namespace spudmix {

namespace {
std::string lookup(const spa_dict* props, const char* key) {
    const char* value = props != nullptr ? spa_dict_lookup(props, key) : nullptr;
    return value != nullptr ? std::string(value) : std::string();
}

std::uint32_t lookupU32(const spa_dict* props, const char* key) {
    const std::string text = lookup(props, key);
    if (text.empty()) return 0;
    char* end = nullptr;
    const unsigned long value = std::strtoul(text.c_str(), &end, 10);
    return (end != nullptr && *end == '\0') ? static_cast<std::uint32_t>(value) : 0;
}
}  // namespace

const pw_registry_events GraphRegistry::kEvents = {
    .version = PW_VERSION_REGISTRY_EVENTS,
    .global = &GraphRegistry::onGlobal,
    .global_remove = &GraphRegistry::onGlobalRemove,
};

GraphRegistry::GraphRegistry(pw_core* core) {
    registry_ = pw_core_get_registry(core, PW_VERSION_REGISTRY, 0);
    if (registry_ == nullptr) throw std::runtime_error("could not get PipeWire registry");
    pw_registry_add_listener(registry_, &listener_, &kEvents, this);
}

GraphRegistry::~GraphRegistry() {
    spa_hook_remove(&listener_);
    pw_proxy_destroy(reinterpret_cast<pw_proxy*>(registry_));
}

void GraphRegistry::onGlobal(void* data, std::uint32_t id, std::uint32_t /*permissions*/,
                             const char* type, std::uint32_t /*version*/,
                             const spa_dict* props) {
    auto* self = static_cast<GraphRegistry*>(data);
    if (std::strcmp(type, PW_TYPE_INTERFACE_Node) == 0) {
        NodeInfo node;
        node.id = id;
        node.name = lookup(props, PW_KEY_NODE_NAME);
        node.description = lookup(props, PW_KEY_NODE_DESCRIPTION);
        node.mediaClass = lookup(props, PW_KEY_MEDIA_CLASS);
        self->nodes_[id] = std::move(node);
    } else if (std::strcmp(type, PW_TYPE_INTERFACE_Port) == 0) {
        PortInfo port;
        port.id = id;
        port.nodeId = lookupU32(props, PW_KEY_NODE_ID);
        port.isOutput = lookup(props, PW_KEY_PORT_DIRECTION) == "out";
        port.isMonitor = lookup(props, PW_KEY_PORT_MONITOR) == "true";
        port.index = lookupU32(props, PW_KEY_PORT_ID);
        port.name = lookup(props, PW_KEY_PORT_NAME);
        port.channel = lookup(props, PW_KEY_AUDIO_CHANNEL);
        self->ports_[id] = std::move(port);
    } else if (std::strcmp(type, PW_TYPE_INTERFACE_Link) == 0) {
        LinkInfo link;
        link.id = id;
        link.outputPort = lookupU32(props, PW_KEY_LINK_OUTPUT_PORT);
        link.inputPort = lookupU32(props, PW_KEY_LINK_INPUT_PORT);
        self->links_[id] = link;
    } else {
        return;
    }
    self->notify();
}

void GraphRegistry::onGlobalRemove(void* data, std::uint32_t id) {
    auto* self = static_cast<GraphRegistry*>(data);
    const bool removed = self->nodes_.erase(id) + self->ports_.erase(id) + self->links_.erase(id) > 0;
    if (removed) self->notify();
}

void GraphRegistry::notify() const {
    if (onChange_) onChange_();
}

std::optional<NodeInfo> GraphRegistry::findNodeByName(const std::string& name) const {
    for (const auto& [id, node] : nodes_) {
        if (node.name == name) return node;
    }
    return std::nullopt;
}

std::vector<PortInfo> GraphRegistry::portsOf(std::uint32_t nodeId, bool output) const {
    std::vector<PortInfo> result;
    for (const auto& [id, port] : ports_) {
        if (port.nodeId == nodeId && port.isOutput == output) result.push_back(port);
    }
    std::sort(result.begin(), result.end(),
              [](const PortInfo& a, const PortInfo& b) { return a.index < b.index; });
    return result;
}

bool GraphRegistry::linkExists(std::uint32_t outputPort, std::uint32_t inputPort) const {
    return std::any_of(links_.begin(), links_.end(), [&](const auto& entry) {
        return entry.second.outputPort == outputPort && entry.second.inputPort == inputPort;
    });
}

}  // namespace spudmix
