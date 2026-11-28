// EngineRouting: the PipeWire implementation of DeviceRouter.
// Wires the engine's strip/bus ports to the chosen devices via LinkManager.
#pragma once

#include "devices/GraphRegistry.hpp"
#include "routing/DeviceRouter.hpp"
#include "routing/LinkManager.hpp"

#include <string>
#include <vector>

namespace spudmix {

class EngineRouting final : public DeviceRouter {
public:
    EngineRouting(LinkManager& links, const GraphRegistry& graph, std::string engineNode,
                  std::vector<std::string> stripNames, std::vector<std::string> busNames);

    [[nodiscard]] DeviceLists devices() const override;
    void assignStrip(std::size_t strip, const std::string& device) override;
    void assignBus(std::size_t bus, const std::string& device) override;

private:
    LinkManager& links_;
    const GraphRegistry& graph_;
    std::string engineNode_;
    std::vector<std::string> strips_;
    std::vector<std::string> buses_;
};

}  // namespace spudmix
