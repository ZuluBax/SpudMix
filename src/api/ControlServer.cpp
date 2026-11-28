#include "api/ControlServer.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

namespace spudmix {

namespace {
sockaddr_un makeAddress(const std::string& path) {
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (path.size() >= sizeof addr.sun_path) throw std::runtime_error("control socket path too long");
    std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);
    return addr;
}

// True if another process is accepting connections on this path.
bool someoneListening(const sockaddr_un& addr) {
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    const bool alive = connect(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof addr) == 0;
    close(fd);
    return alive;
}
}  // namespace

std::string ControlServer::defaultSocketPath() {
    const char* runtime = std::getenv("XDG_RUNTIME_DIR");
    if (runtime == nullptr || *runtime == '\0') throw std::runtime_error("XDG_RUNTIME_DIR is not set");
    return std::string(runtime) + "/spudmix/control.sock";
}

ControlServer::ControlServer(pw_loop* loop, CommandHandler& handler, std::string socketPath)
    : loop_(loop), handler_(handler), path_(std::move(socketPath)) {
    const auto slash = path_.rfind('/');
    if (slash != std::string::npos && slash > 0) {
        const std::string dir = path_.substr(0, slash);
        if (mkdir(dir.c_str(), 0700) != 0 && errno != EEXIST) {
            throw std::runtime_error("cannot create " + dir + ": " + std::strerror(errno));
        }
        chmod(dir.c_str(), 0700);
    }

    const sockaddr_un addr = makeAddress(path_);
    if (someoneListening(addr)) throw std::runtime_error("SpudMix engine is already running");
    unlink(path_.c_str());  // stale socket left by a crash

    listenFd_ = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (listenFd_ < 0) throw std::runtime_error(std::string("socket: ") + std::strerror(errno));
    // umask makes the socket 0600 from the moment it exists (no chmod race).
    const mode_t old = umask(0177);
    const int bound = bind(listenFd_, reinterpret_cast<const sockaddr*>(&addr), sizeof addr);
    umask(old);
    if (bound != 0 || listen(listenFd_, 8) != 0) {
        const std::string why = std::strerror(errno);
        close(listenFd_);
        throw std::runtime_error("cannot listen on " + path_ + ": " + why);
    }
    listenSource_ = pw_loop_add_io(loop_, listenFd_, SPA_IO_IN, false, &ControlServer::onAccept, this);
}

ControlServer::ControlServer(pw_loop* loop, CommandHandler& handler, const TcpOptions& tcp)
    : loop_(loop), handler_(handler), tcp_(true), token_(tcp.token), blocked_(tcp.blocked), maxClients_(4) {
    if (token_.size() < 16) throw std::runtime_error("remote API token too short");
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(tcp.port);
    if (inet_pton(AF_INET, tcp.bindAddress.c_str(), &addr.sin_addr) != 1) {
        throw std::runtime_error("bad bind address " + tcp.bindAddress);
    }
    listenFd_ = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (listenFd_ < 0) throw std::runtime_error(std::string("socket: ") + std::strerror(errno));
    const int one = 1;
    setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (bind(listenFd_, reinterpret_cast<const sockaddr*>(&addr), sizeof addr) != 0 || listen(listenFd_, 4) != 0) {
        const std::string why = std::strerror(errno);
        close(listenFd_);
        listenFd_ = -1;
        throw std::runtime_error("cannot listen on " + tcp.bindAddress + ":" + std::to_string(tcp.port) + ": " + why);
    }
    socklen_t len = sizeof addr;
    getsockname(listenFd_, reinterpret_cast<sockaddr*>(&addr), &len);
    boundPort_ = ntohs(addr.sin_port);
    listenSource_ = pw_loop_add_io(loop_, listenFd_, SPA_IO_IN, false, &ControlServer::onAccept, this);
}

// Constant-time comparison, so response timing does not leak the token.
static bool tokenEquals(const std::string& a, const std::string& b) {
    unsigned diff = static_cast<unsigned>(a.size() ^ b.size());
    for (std::size_t i = 0; i < a.size(); ++i) diff |= static_cast<unsigned char>(a[i]) ^ static_cast<unsigned char>(b[i % (b.empty() ? 1 : b.size())]);
    return diff == 0 && !b.empty();
}

bool ControlServer::authorise(int fd, Client& client, const std::string& line) {
    const nlohmann::json req = nlohmann::json::parse(line, nullptr, false);
    const bool isAuth = req.is_object() && req.value("cmd", "") == "auth";
    if (isAuth && req.contains("token") && req["token"].is_string() && tokenEquals(req["token"].get<std::string>(), token_)) {
        client.authed = true;
        queue(fd, client, R"({"ok":true,"authenticated":true})");
        return false;
    }
    ++client.authFailures;
    queue(fd, client, isAuth ? R"({"ok":false,"error":"wrong token"})"
                             : R"({"ok":false,"error":"authenticate first: {\"cmd\":\"auth\",\"token\":\"...\"}"})");
    if (clients_.count(fd) != 0 && client.authFailures >= 3) drop(fd);  // stop guessing
    return false;
}

ControlServer::~ControlServer() {
    while (!clients_.empty()) drop(clients_.begin()->first);
    if (listenSource_ != nullptr) pw_loop_destroy_source(loop_, listenSource_);
    if (listenFd_ >= 0) {
        close(listenFd_);
        if (!tcp_) unlink(path_.c_str());
    }
}

void ControlServer::onAccept(void* data, int fd, std::uint32_t /*mask*/) {
    auto* self = static_cast<ControlServer*>(data);
    const int client = accept4(fd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (client < 0) return;
    if (self->clients_.size() >= self->maxClients_) {
        static const char kBusy[] = "{\"ok\":false,\"error\":\"too many clients\"}\n";
        (void)send(client, kBusy, sizeof kBusy - 1, MSG_NOSIGNAL);
        close(client);
        return;
    }
    Client& c = self->clients_[client];
    c.authed = !self->tcp_;  // the local socket is already private to this user
    c.source = pw_loop_add_io(self->loop_, client, SPA_IO_IN | SPA_IO_HUP | SPA_IO_ERR, false,
                              &ControlServer::onClient, self);
}

void ControlServer::onClient(void* data, int fd, std::uint32_t mask) {
    auto* self = static_cast<ControlServer*>(data);
    auto it = self->clients_.find(fd);
    if (it == self->clients_.end()) return;
    if ((mask & (SPA_IO_HUP | SPA_IO_ERR)) != 0 && (mask & SPA_IO_IN) == 0) {
        self->drop(fd);
        return;
    }
    if ((mask & SPA_IO_OUT) != 0) self->flush(fd, it->second);
    if ((mask & SPA_IO_IN) != 0 && self->clients_.count(fd) != 0) self->readFrom(fd, it->second);
}

void ControlServer::readFrom(int fd, Client& client) {
    char buf[4096];
    for (;;) {
        const ssize_t n = recv(fd, buf, sizeof buf, 0);
        if (n == 0) { drop(fd); return; }  // client closed
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            if (errno == EINTR) continue;
            drop(fd);
            return;
        }
        client.in.append(buf, static_cast<std::size_t>(n));
        if (client.in.size() > kMaxLineBytes && client.in.find('\n') == std::string::npos) {
            queue(fd, client, R"({"ok":false,"error":"line too long"})");
            drop(fd);  // protects the engine from a misbehaving client
            return;
        }
    }

    std::size_t newline;
    while ((newline = client.in.find('\n')) != std::string::npos) {
        std::string line = client.in.substr(0, newline);
        client.in.erase(0, newline + 1);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;

        if (!client.authed) {
            authorise(fd, client, line);
            if (clients_.count(fd) == 0) return;
            continue;
        }
        if (tcp_ && !blocked_.empty()) {
            const nlohmann::json req = nlohmann::json::parse(line, nullptr, false);
            if (req.is_object() && req.contains("cmd") && req["cmd"].is_string() &&
                blocked_.count(req["cmd"].get<std::string>()) != 0) {
                queue(fd, client, R"({"ok":false,"error":"not allowed over the remote API"})");
                if (clients_.count(fd) == 0) return;
                continue;
            }
        }
        CommandResult result = handler_.handle(line);
        if (result.subscribeMeters) client.meters = *result.subscribeMeters;
        queue(fd, client, result.reply.dump());
        if (clients_.count(fd) == 0) return;  // dropped while queueing
        if (result.stateChanged) broadcastState();
        if (clients_.count(fd) == 0) return;
        if (result.event) broadcast(*result.event);
        if (clients_.count(fd) == 0) return;
    }
}

void ControlServer::queue(int fd, Client& client, const std::string& line) {
    if (client.out.size() + line.size() > kMaxQueuedBytes) {
        std::fprintf(stderr, "spudmix: control client not reading; disconnecting\n");
        drop(fd);
        return;
    }
    client.out += line;
    client.out += '\n';
    flush(fd, client);
}

void ControlServer::flush(int fd, Client& client) {
    while (!client.out.empty()) {
        const ssize_t n = send(fd, client.out.data(), client.out.size(), MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            drop(fd);
            return;
        }
        client.out.erase(0, static_cast<std::size_t>(n));
    }
    // Only ask to be woken for "writable" while there is something left to send.
    std::uint32_t mask = SPA_IO_IN | SPA_IO_HUP | SPA_IO_ERR;
    if (!client.out.empty()) mask |= SPA_IO_OUT;
    pw_loop_update_io(loop_, client.source, mask);
}

void ControlServer::drop(int fd) {
    auto it = clients_.find(fd);
    if (it == clients_.end()) return;
    pw_loop_destroy_source(loop_, it->second.source);
    close(fd);
    clients_.erase(it);
}

void ControlServer::broadcastState() { broadcast({{"event", "state"}, {"state", handler_.state()}}); }

void ControlServer::broadcast(const nlohmann::json& event) {
    const std::string line = event.dump();
    broadcastLocal(line);
    for (ControlServer* peer : peers_) peer->broadcastLocal(line);
}

void ControlServer::broadcastLocal(const std::string& line) {
    for (auto it = clients_.begin(); it != clients_.end();) {
        const int fd = it->first;
        ++it;  // queue() may drop this client
        if (clients_.at(fd).authed) queue(fd, clients_.at(fd), line);
    }
}

void ControlServer::sendMeters(const nlohmann::json& meters) {
    const std::string line = meters.dump();
    for (auto it = clients_.begin(); it != clients_.end();) {
        const int fd = it->first;
        Client& c = it->second;
        ++it;
        // Meters are disposable: skip a frame for a client that is behind
        // rather than letting its queue grow.
        if (c.authed && c.meters && c.out.empty()) queue(fd, c, line);
    }
}

}  // namespace spudmix
