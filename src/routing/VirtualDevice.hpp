// VirtualDevice: a software audio device that other apps can see and pick,
// like VoiceMeeter's "VAIO" virtual cables.
//
// Uses PipeWire's built-in "null-audio-sink" node. Two kinds:
//  - VirtualInput  (Audio/Sink): apps play INTO it (e.g. "send Spotify to SpudMix V1").
//    SpudMix reads its monitor ports.
//  - VirtualOutput (Audio/Source/Virtual): SpudMix writes a bus INTO it and apps
//    record FROM it (e.g. Discord uses "SpudMix B1" as its microphone).
//
// The device is owned by our PipeWire connection (object.linger=false), so if
// SpudMix exits or crashes, PipeWire removes it automatically: no orphaned devices.
#pragma once

#include <pipewire/pipewire.h>

#include <string>

namespace spudmix {

enum class VirtualKind { Input, Output };

class VirtualDevice {
public:
    VirtualDevice(pw_core* core, VirtualKind kind, std::string nodeName, std::string description);
    ~VirtualDevice();
    VirtualDevice(const VirtualDevice&) = delete;
    VirtualDevice& operator=(const VirtualDevice&) = delete;

    [[nodiscard]] const std::string& nodeName() const { return nodeName_; }
    [[nodiscard]] VirtualKind kind() const { return kind_; }

private:
    VirtualKind kind_;
    std::string nodeName_;
    pw_proxy* proxy_ = nullptr;
};

}  // namespace spudmix
