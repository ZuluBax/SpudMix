// ProfileManager: save and load complete mixer setups.
//
//  - The current setup is auto-saved as "session" (checked every 2 s, written
//    only when something changed, and again at shutdown) and restored at start.
//  - Named profiles ("Streaming", "Gaming"...) can be saved, loaded and deleted.
// A profile holds, per strip/bus: device, gain, mute, solo, routes, EQ, effects,
// limiter. Loading goes through the normal validated commands, so a profile
// edited by hand cannot put the mixer into an invalid state.
#pragma once

#include "api/CommandHandler.hpp"
#include "configuration/SettingsStore.hpp"

#include <string>
#include <vector>

namespace spudmix {

class ProfileManager final : public CommandExtension {
public:
    static constexpr std::size_t kMaxProfiles = 50;
    static constexpr std::size_t kMaxName = 40;

    ProfileManager(CommandHandler& handler, const SettingsStore& store);

    std::optional<CommandResult> handle(const std::string& cmd, const nlohmann::json& request) override;

    [[nodiscard]] nlohmann::json capture() const;
    // Returns a list of problems (empty = all applied). Never throws for bad content.
    std::vector<std::string> apply(const nlohmann::json& profile);

    void restoreSession();
    void saveSessionIfChanged();  // call periodically and at shutdown

private:
    static std::string slug(const std::string& name);  // throws on unusable names
    [[nodiscard]] nlohmann::json listJson() const;

    CommandHandler& handler_;
    const SettingsStore& store_;
    nlohmann::json lastSaved_;
};

}  // namespace spudmix
