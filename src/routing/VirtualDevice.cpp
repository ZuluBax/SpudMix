#include "routing/VirtualDevice.hpp"

#include <stdexcept>

namespace spudmix {

VirtualDevice::VirtualDevice(pw_core* core, VirtualKind kind, std::string nodeName,
                             std::string description)
    : kind_(kind), nodeName_(std::move(nodeName)) {
    pw_properties* props = pw_properties_new(
        PW_KEY_FACTORY_NAME, "support.null-audio-sink",
        PW_KEY_NODE_NAME, nodeName_.c_str(),
        PW_KEY_NODE_DESCRIPTION, description.c_str(),
        PW_KEY_MEDIA_CLASS, kind == VirtualKind::Input ? "Audio/Sink" : "Audio/Source/Virtual",
        "audio.position", "[ FL FR ]",
        PW_KEY_NODE_VIRTUAL, "true",
        // Low priority so WirePlumber never picks a SpudMix device as the
        // desktop default by itself (that would silently reroute the user's audio).
        PW_KEY_PRIORITY_SESSION, "100",
        PW_KEY_PRIORITY_DRIVER, "100",
        PW_KEY_OBJECT_LINGER, "false",
        nullptr);
    if (props == nullptr) throw std::runtime_error("out of memory creating virtual device");

    proxy_ = static_cast<pw_proxy*>(pw_core_create_object(
        core, "adapter", PW_TYPE_INTERFACE_Node, PW_VERSION_NODE, &props->dict, 0));
    pw_properties_free(props);
    if (proxy_ == nullptr) throw std::runtime_error("could not create virtual device " + nodeName_);
}

VirtualDevice::~VirtualDevice() {
    if (proxy_ != nullptr) pw_proxy_destroy(proxy_);
}

}  // namespace spudmix
