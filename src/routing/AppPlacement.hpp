// AppPlacement: keeps apps on the SpudMix strip the user put them on, even
// when the engine restarts.
//
// When you move an app to "SpudMix V3" (KDE volume applet, pavucontrol,
// pactl move-sink-input), PipeWire stores the choice in the "default"
// metadata as  target.object = <serial number of the V3 device>.  A restart
// re-creates V3 with a NEW serial, so the stored number points nowhere and
// the app falls back to the default output (found 2026-11-29).
//
// Pointing at the device by NAME survives restarts: WirePlumber moves the app
// back as soon as a device with that name appears again (verified with a
// throwaway sink). So whenever a stream's target is one of our devices by
// number, we rewrite it to the device's name and drop the old numeric
// target.node (ids are reused, so a stale one could pick a random device).
//
// Runs on the PipeWire main loop. Only touches targets that point at our own
// devices (node names starting with the prefix); everything else is left alone.
#pragma once

#include <pipewire/extensions/metadata.h>
#include <pipewire/pipewire.h>

#include <cstdint>
#include <map>
#include <optional>
#include <string>

namespace spudmix {

// The decision, kept separate so it can be unit-tested without PipeWire.
// Returns the device name to store instead, or nothing if the entry should
// be left alone (not a target key, already a name, or not one of ours).
struct OwnDevices {
    std::map<std::uint32_t, std::string> byId;      // global id -> node name
    std::map<std::uint64_t, std::string> bySerial;  // object.serial -> node name
};
std::optional<std::string> retargetByName(const char* key, const char* value, const OwnDevices& own);

class AppPlacement {
public:
    // prefix: which devices are ours, e.g. "spudmix_v" (tests use their own).
    AppPlacement(pw_core* core, std::string prefix);
    ~AppPlacement();
    AppPlacement(const AppPlacement&) = delete;
    AppPlacement& operator=(const AppPlacement&) = delete;

    // How many targets were rewritten so far (for tests and the log).
    [[nodiscard]] unsigned rewrites() const { return rewrites_; }

private:
    static void onGlobal(void* data, std::uint32_t id, std::uint32_t permissions, const char* type,
                         std::uint32_t version, const spa_dict* props);
    static void onGlobalRemove(void* data, std::uint32_t id);
    static int onProperty(void* data, std::uint32_t subject, const char* key, const char* type, const char* value);
    void consider(std::uint32_t subject, const std::string& key, const std::string& value);
    void recheckAll();

    pw_core* core_;
    std::string prefix_;
    pw_registry* registry_ = nullptr;
    spa_hook registryListener_{};
    pw_metadata* metadata_ = nullptr;
    std::uint32_t metadataId_ = 0;
    spa_hook metadataListener_{};
    OwnDevices own_;
    // Numeric targets we could not resolve yet (the device may appear later).
    std::map<std::pair<std::uint32_t, std::string>, std::string> pending_;
    unsigned rewrites_ = 0;
};

}  // namespace spudmix
