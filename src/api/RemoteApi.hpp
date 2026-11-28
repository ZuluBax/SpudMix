// RemoteApi: optional network access to the control protocol (phones, stream
// decks, home automation, other PCs). OFF by default.
//
// Safety: a random 128-bit token is required; it is stored in remote.json
// (mode 0600) and is only readable through the local socket, never remotely.
// By default it listens on 127.0.0.1 (this PC only); choose 0.0.0.0 to allow
// your home network. Traffic is not encrypted: use it on trusted networks only.
#pragma once

#include "api/CommandHandler.hpp"
#include "api/ControlServer.hpp"
#include "configuration/SettingsStore.hpp"

#include <memory>

namespace spudmix {

class RemoteApi final : public CommandExtension {
public:
    static constexpr std::uint16_t kDefaultPort = 7980;

    RemoteApi(pw_loop* loop, CommandHandler& handler, ControlServer& local, const SettingsStore& store);
    ~RemoteApi() override;
    std::optional<CommandResult> handle(const std::string& cmd, const nlohmann::json& request) override;
    [[nodiscard]] ControlServer* server() { return server_.get(); }

private:
    void apply(const nlohmann::json& cfg);  // throws on bind failure
    static std::string newToken();

    pw_loop* loop_;
    CommandHandler& handler_;
    ControlServer& local_;
    const SettingsStore& store_;
    nlohmann::json config_;
    std::unique_ptr<ControlServer> server_;
};

}  // namespace spudmix
