#include "api/RemoteApi.hpp"

#include <arpa/inet.h>
#include <sys/random.h>

#include <cstdio>
#include <stdexcept>

namespace spudmix {

using nlohmann::json;

std::string RemoteApi::newToken() {
    unsigned char bytes[16];
    if (getrandom(bytes, sizeof bytes, 0) != static_cast<ssize_t>(sizeof bytes)) {
        throw std::runtime_error("could not get random bytes for the token");
    }
    static const char* hex = "0123456789abcdef";
    std::string t;
    for (unsigned char b : bytes) { t += hex[b >> 4]; t += hex[b & 15]; }
    return t;
}

RemoteApi::RemoteApi(pw_loop* loop, CommandHandler& handler, ControlServer& local, const SettingsStore& store)
    : loop_(loop), handler_(handler), local_(local), store_(store) {
    json cfg = store_.load("remote", json::object());
    if (!cfg.is_object()) cfg = json::object();
    json full = {{"enabled", false}, {"bind", "127.0.0.1"}, {"port", kDefaultPort}, {"token", ""}};
    full.update(cfg);
    if (!full["token"].is_string() || full["token"].get<std::string>().size() < 32) {
        full["token"] = newToken();
        store_.save("remote", full);
    }
    try {
        apply(full);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "spudmix: remote API not started: %s\n", e.what());
        full["enabled"] = false;
        apply(full);
    }
}

RemoteApi::~RemoteApi() {
    if (server_) {
        local_.removePeer(server_.get());
        server_->removePeer(&local_);
    }
}

void RemoteApi::apply(const json& cfg) {
    if (server_) {
        local_.removePeer(server_.get());
        server_.reset();
    }
    config_ = cfg;
    if (!cfg.value("enabled", false)) return;
    ControlServer::TcpOptions opt;
    opt.bindAddress = cfg.value("bind", "127.0.0.1");
    opt.port = static_cast<std::uint16_t>(cfg.value("port", kDefaultPort));
    opt.token = cfg["token"];
    opt.blocked = {"get_remote", "set_remote"};  // the token can never be read or changed remotely
    server_ = std::make_unique<ControlServer>(loop_, handler_, opt);
    local_.addPeer(server_.get());
    server_->addPeer(&local_);
}

std::optional<CommandResult> RemoteApi::handle(const std::string& cmd, const json& request) {
    if (cmd == "get_remote") {
        json reply = {{"ok", true}, {"config", config_}, {"listening", server_ != nullptr}};
        if (server_) reply["port"] = server_->boundPort();
        return CommandResult{reply, false, std::nullopt, std::nullopt};
    }
    if (cmd != "set_remote") return std::nullopt;
    json next = config_;
    if (request.contains("enabled")) {
        if (!request["enabled"].is_boolean()) throw std::invalid_argument("enabled must be true or false");
        next["enabled"] = request["enabled"];
    }
    if (request.contains("bind")) {
        in_addr a{};
        if (!request["bind"].is_string() || inet_pton(AF_INET, request["bind"].get<std::string>().c_str(), &a) != 1) {
            throw std::invalid_argument("bind must be an IPv4 address: 127.0.0.1 (this PC) or 0.0.0.0 (home network)");
        }
        next["bind"] = request["bind"];
    }
    if (request.contains("port")) {
        if (!request["port"].is_number_unsigned() || request["port"].get<unsigned>() < 1024 || request["port"].get<unsigned>() > 65535) {
            throw std::invalid_argument("port must be 1024..65535");
        }
        next["port"] = request["port"];
    }
    if (request.value("new_token", false)) next["token"] = newToken();
    const json previous = config_;
    try {
        apply(next);
    } catch (const std::exception&) {
        apply(previous);  // e.g. port in use: keep what worked
        throw;
    }
    store_.save("remote", next);
    json reply = {{"ok", true}, {"config", config_}, {"listening", server_ != nullptr}};
    if (server_) reply["port"] = server_->boundPort();
    return CommandResult{reply, false, std::nullopt, std::nullopt};
}

}  // namespace spudmix
