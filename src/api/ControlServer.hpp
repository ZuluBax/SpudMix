// ControlServer: the engine's local control socket (GUI, scripts, later MIDI/macros).
//
// - Unix socket at $XDG_RUNTIME_DIR/spudmix/control.sock; folder 0700, socket 0600,
//   so only the same user can control the mixer. Nothing is reachable from the network.
// - One JSON object per line in both directions (see docs/CONTROL_PROTOCOL.md).
// - Runs on the PipeWire main loop (never the RT thread), non-blocking throughout.
// - Also acts as a single-instance lock: a second engine refuses to start.
#pragma once

#include "api/CommandHandler.hpp"

#include <pipewire/pipewire.h>

#include <map>
#include <set>
#include <string>
#include <vector>

namespace spudmix {

class ControlServer {
public:
    static constexpr std::size_t kMaxClients = 8;
    static constexpr std::size_t kMaxLineBytes = 64 * 1024;
    static constexpr std::size_t kMaxQueuedBytes = 1024 * 1024;

    // Local Unix socket. Throws std::runtime_error (e.g. "SpudMix engine is already running").
    ControlServer(pw_loop* loop, CommandHandler& handler, std::string socketPath);

    // Network (TCP) server for the remote API. Every client must first send
    // {"cmd":"auth","token":"..."}; `blocked` commands are refused (e.g. the
    // ones that would reveal or change the token).
    struct TcpOptions {
        std::string bindAddress;  // IPv4, e.g. "127.0.0.1" or "0.0.0.0"
        std::uint16_t port = 0;
        std::string token;
        std::set<std::string> blocked;
    };
    ControlServer(pw_loop* loop, CommandHandler& handler, const TcpOptions& tcp);
    ~ControlServer();
    ControlServer(const ControlServer&) = delete;
    ControlServer& operator=(const ControlServer&) = delete;

    static std::string defaultSocketPath();  // throws if XDG_RUNTIME_DIR is unset
    [[nodiscard]] const std::string& path() const { return path_; }
    [[nodiscard]] std::size_t clientCount() const { return clients_.size(); }

    void broadcastState();
    void broadcast(const nlohmann::json& event);  // to every client, here and on peers
    // Peers receive this server's broadcasts (so the GUI sees remote changes).
    void addPeer(ControlServer* peer) { peers_.push_back(peer); }
    void removePeer(ControlServer* peer) { std::erase(peers_, peer); }
    [[nodiscard]] std::uint16_t boundPort() const { return boundPort_; }
    void sendMeters(const nlohmann::json& meters);  // to subscribed clients only

private:
    struct Client {
        spa_source* source = nullptr;
        std::string in;
        std::string out;
        bool meters = false;
        bool authed = false;
        int authFailures = 0;
    };
    void broadcastLocal(const std::string& line);
    bool authorise(int fd, Client& client, const std::string& line);  // false = line consumed

    static void onAccept(void* data, int fd, std::uint32_t mask);
    static void onClient(void* data, int fd, std::uint32_t mask);
    void readFrom(int fd, Client& client);
    void queue(int fd, Client& client, const std::string& line);
    void flush(int fd, Client& client);
    void drop(int fd);

    pw_loop* loop_;
    CommandHandler& handler_;
    std::string path_;
    int listenFd_ = -1;
    spa_source* listenSource_ = nullptr;
    std::map<int, Client> clients_;
    bool tcp_ = false;
    std::string token_;
    std::set<std::string> blocked_;
    std::size_t maxClients_ = kMaxClients;
    std::uint16_t boundPort_ = 0;
    std::vector<ControlServer*> peers_;
};

}  // namespace spudmix
