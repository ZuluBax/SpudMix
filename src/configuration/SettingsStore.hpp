// SettingsStore: small JSON files in ~/.config/spudmix/ (macros.json, vban.json...).
//
// Saving is crash-safe: the new content goes to a temporary file, is flushed
// to disk, then atomically renamed over the old file. So a crash or power cut
// leaves either the old or the new file, never a half-written one.
// A file that exists but cannot be parsed is kept as <name>.json.bad and the
// defaults are used, so one bad edit never stops the engine from starting.
// Files are created with mode 0600 (they can hold a remote-control token).
#pragma once

#include <nlohmann/json.hpp>

#include <string>

namespace spudmix {

class SettingsStore {
public:
    explicit SettingsStore(std::string directory);
    static std::string defaultDirectory();  // $XDG_CONFIG_HOME/spudmix or ~/.config/spudmix

    // Returns `fallback` if the file is missing or unreadable.
    [[nodiscard]] nlohmann::json load(const std::string& name, const nlohmann::json& fallback) const;
    // Throws std::runtime_error with a readable message on failure.
    void save(const std::string& name, const nlohmann::json& value) const;

    [[nodiscard]] const std::string& directory() const { return dir_; }

private:
    [[nodiscard]] std::string pathOf(const std::string& name) const;
    std::string dir_;
};

}  // namespace spudmix
