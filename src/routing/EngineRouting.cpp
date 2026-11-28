#include "routing/EngineRouting.hpp"

#include <algorithm>
#include <stdexcept>

namespace spudmix {

EngineRouting::EngineRouting(LinkManager& links, const GraphRegistry& graph, std::string engineNode,
                             std::vector<std::string> stripNames, std::vector<std::string> busNames)
    : links_(links),
      graph_(graph),
      engineNode_(std::move(engineNode)),
      strips_(std::move(stripNames)),
      buses_(std::move(busNames)) {}

DeviceLists EngineRouting::devices() const {
    DeviceLists lists;
    for (const auto& [id, node] : graph_.nodes()) {
        if (node.name.empty() || node.name.rfind(kOwnNodePrefix, 0) == 0) continue;
        const DeviceInfo info{node.name, node.description.empty() ? node.name : node.description};
        if (node.mediaClass == "Audio/Source" || node.mediaClass == "Audio/Source/Virtual") {
            lists.inputs.push_back(info);
        } else if (node.mediaClass == "Audio/Sink") {
            lists.outputs.push_back(info);
        }
    }
    const auto byDescription = [](const DeviceInfo& a, const DeviceInfo& b) {
        return a.description != b.description ? a.description < b.description : a.name < b.name;
    };
    std::sort(lists.inputs.begin(), lists.inputs.end(), byDescription);
    std::sort(lists.outputs.begin(), lists.outputs.end(), byDescription);
    return lists;
}

void EngineRouting::assignStrip(std::size_t strip, const std::string& device) {
    const std::string& name = strips_.at(strip);
    const std::string key = "strip:" + name;
    if (device.empty()) {
        links_.remove(key);
    } else {
        links_.set(key, {{device, ""}, {engineNode_, name + "_in_"}});
    }
}

void EngineRouting::assignBus(std::size_t bus, const std::string& device) {
    const std::string& name = buses_.at(bus);
    const std::string key = "bus:" + name;
    if (device.empty()) {
        links_.remove(key);
    } else {
        links_.set(key, {{engineNode_, name + "_out_"}, {device, ""}});
    }
}

}  // namespace spudmix
