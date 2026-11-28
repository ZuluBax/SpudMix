#include "network/Vban.hpp"

#include "network/VbanPacket.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <strings.h>

namespace spudmix {

using nlohmann::json;

namespace {
constexpr std::size_t kTargetFrames = 3 * vban::kMaxSamples;  // receive buffer target (spec: >= 3 x 256)
constexpr std::size_t kMaxExcessFrames = 2048;                // beyond target+this, skip ahead

std::uint32_t parseIp(const std::string& text) {  // network byte order, 0 if invalid/empty
    in_addr a{};
    return (!text.empty() && inet_pton(AF_INET, text.c_str(), &a) == 1) ? a.s_addr : 0;
}

std::size_t indexOf(const std::vector<std::string>& names, const json& v, const char* what) {
    if (!v.is_string()) throw std::invalid_argument(std::string(what) + " must be a name");
    for (std::size_t i = 0; i < names.size(); ++i) if (names[i] == v.get<std::string>()) return i;
    throw std::invalid_argument(std::string("unknown ") + what + " \"" + v.get<std::string>() + "\"");
}

bool sameName(const std::string& a, const std::string& b) {
    return a.size() == b.size() && strncasecmp(a.c_str(), b.c_str(), a.size()) == 0;
}
}  // namespace

VbanManager::VbanManager(pw_loop* loop, ScriptRunner& script, const SettingsStore& store,
                         std::vector<std::string> stripNames, std::vector<std::string> busNames)
    : loop_(loop), script_(script), store_(store), strips_(std::move(stripNames)), buses_(std::move(busNames)) {
    for (auto& s : out_) s = std::make_unique<OutSlot>();
    for (auto& s : in_) s = std::make_unique<InSlot>();
    sendFd_ = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    json cfg = store_.load("vban", defaults());
    try {
        validate(cfg);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "spudmix: ignoring saved VBAN settings (%s)\n", e.what());
        cfg = defaults();
    }
    apply(cfg);
    sender_ = std::thread([this] { senderLoop(); });
}

VbanManager::~VbanManager() {
    running_ = false;
    if (sender_.joinable()) sender_.join();
    closeReceiveSocket();
    if (sendFd_ >= 0) close(sendFd_);
}

json VbanManager::defaults() const {
    return {{"port", vban::kDefaultPort}, {"outputs", json::array()}, {"inputs", json::array()},
            {"text", {{"enabled", false}, {"stream", "Command1"}, {"from", ""}}}};
}

void VbanManager::validate(const json& cfg) const {
    if (!cfg.is_object()) throw std::invalid_argument("config must be an object");
    const json port = cfg.value("port", json(vban::kDefaultPort));
    if (!port.is_number_unsigned() || port.get<unsigned>() < 1024 || port.get<unsigned>() > 65535) {
        throw std::invalid_argument("port must be 1024..65535");
    }
    const auto checkList = [](const json& list, const char* what) {
        if (!list.is_array()) throw std::invalid_argument(std::string(what) + " must be a list");
        if (list.size() > kMaxStreams) throw std::invalid_argument(std::string("at most 8 ") + what);
    };
    const json outs = cfg.value("outputs", json::array());
    const json ins = cfg.value("inputs", json::array());
    checkList(outs, "outputs");
    checkList(ins, "inputs");
    for (const json& o : outs) {
        if (!o.is_object()) throw std::invalid_argument("each output must be an object");
        indexOf(buses_, o.value("bus", json()), "bus");
        if (parseIp(o.value("host", "")) == 0) throw std::invalid_argument("output host must be an IPv4 address like 192.168.1.20");
        const json p = o.value("port", json(vban::kDefaultPort));
        if (!p.is_number_unsigned() || p.get<unsigned>() < 1 || p.get<unsigned>() > 65535) throw std::invalid_argument("output port must be 1..65535");
        if (!vban::validStreamName(o.value("stream", ""))) throw std::invalid_argument("stream name must be 1-16 plain characters");
    }
    for (const json& i : ins) {
        if (!i.is_object()) throw std::invalid_argument("each input must be an object");
        indexOf(strips_, i.value("strip", json()), "strip");
        if (!vban::validStreamName(i.value("stream", ""))) throw std::invalid_argument("stream name must be 1-16 plain characters");
        const std::string from = i.value("from", "");
        if (!from.empty() && parseIp(from) == 0) throw std::invalid_argument("from must be an IPv4 address or empty");
    }
    const json text = cfg.value("text", json::object());
    if (!text.is_object()) throw std::invalid_argument("text must be an object");
    if (text.value("enabled", false)) {
        if (!vban::validStreamName(text.value("stream", ""))) throw std::invalid_argument("text stream name must be 1-16 plain characters");
        if (parseIp(text.value("from", "")) == 0) {
            throw std::invalid_argument("text commands need an allowed sender IP (VBAN has no password)");
        }
    }
}

void VbanManager::apply(const json& cfg) {
    config_ = cfg;
    const auto port = static_cast<std::uint16_t>(cfg.value("port", vban::kDefaultPort));
    const json outs = cfg.value("outputs", json::array());
    const json ins = cfg.value("inputs", json::array());
    {
        std::lock_guard lock(mutex_);
        for (std::size_t k = 0; k < kMaxStreams; ++k) {
            OutSlot& s = *out_[k];
            const bool on = k < outs.size() && outs[k].value("enabled", true);
            s.active = false;
            if (on) {
                const json& o = outs[k];
                sockaddr_in a{};
                a.sin_family = AF_INET;
                a.sin_port = htons(static_cast<std::uint16_t>(o.value("port", vban::kDefaultPort)));
                a.sin_addr.s_addr = parseIp(o["host"]);
                std::memcpy(s.addr.data(), &a, sizeof a);
                s.stream = o["stream"];
                s.bus = indexOf(buses_, o["bus"], "bus");
            }
            s.generation.fetch_add(1);
            s.active = on;
        }
    }
    bool needReceive = false;
    for (std::size_t k = 0; k < kMaxStreams; ++k) {
        InSlot& s = *in_[k];
        const bool on = k < ins.size() && ins[k].value("enabled", true);
        s.active = false;
        if (on) {
            s.stream = ins[k]["stream"];
            s.fromIp = parseIp(ins[k].value("from", ""));
            s.strip = indexOf(strips_, ins[k]["strip"], "strip");
            needReceive = true;
        }
        s.generation.fetch_add(1);
        s.active = on;
    }
    const json text = cfg.value("text", json::object());
    textEnabled_ = text.value("enabled", false);
    textStream_ = text.value("stream", "Command1");
    textFrom_ = parseIp(text.value("from", ""));
    needReceive = needReceive || textEnabled_;

    if (!needReceive) closeReceiveSocket();
    else if (recvFd_ < 0 || recvPort_ != port) openReceiveSocket(port);
}

void VbanManager::openReceiveSocket(std::uint16_t port) {
    closeReceiveSocket();
    const int fd = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) throw std::runtime_error("cannot create VBAN socket");
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) {
        const std::string why = std::strerror(errno);
        close(fd);
        throw std::runtime_error("cannot listen for VBAN on UDP port " + std::to_string(port) + ": " + why);
    }
    recvFd_ = fd;
    recvPort_ = port;
    recvSource_ = pw_loop_add_io(loop_, fd, SPA_IO_IN, false, &VbanManager::onReadable, this);
}

void VbanManager::closeReceiveSocket() {
    if (recvSource_ != nullptr) pw_loop_destroy_source(loop_, recvSource_);
    recvSource_ = nullptr;
    if (recvFd_ >= 0) close(recvFd_);
    recvFd_ = -1;
    recvPort_ = 0;
}

void VbanManager::onReadable(void* data, int /*fd*/, std::uint32_t /*mask*/) {
    static_cast<VbanManager*>(data)->receive();
}

void VbanManager::receive() {
    std::array<std::uint8_t, 2048> buf{};
    for (int budget = 0; budget < 256; ++budget) {  // bounded: never starve the main loop
        sockaddr_in from{};
        socklen_t len = sizeof from;
        const ssize_t n = recvfrom(recvFd_, buf.data(), buf.size(), 0, reinterpret_cast<sockaddr*>(&from), &len);
        if (n <= 0) return;
        const auto size = static_cast<std::size_t>(n);
        const auto proto = vban::protocolOf(buf.data(), size);
        if (!proto) continue;

        if (*proto == vban::kProtoText) {
            const auto t = vban::decodeText(buf.data(), size);
            if (!textEnabled_ || !t || !sameName(t->stream, textStream_) || from.sin_addr.s_addr != textFrom_) {
                ++textRejected_;
                continue;
            }
            ++textCommands_;
            const ScriptResult r = script_.run(t->text);
            if (r.stateChanged && onStateChanged_) onStateChanged_();
            continue;
        }
        if (*proto != vban::kProtoAudio) continue;
        const auto p = vban::decodeAudio(buf.data(), size);
        for (auto& slot : in_) {
            InSlot& s = *slot;
            if (!s.active || (s.fromIp != 0 && from.sin_addr.s_addr != s.fromIp)) continue;
            if (!p) { ++s.rejected; continue; }
            if (!sameName(p->stream, s.stream)) continue;
            if (p->rate != rate_.load(std::memory_order_relaxed)) { ++s.rejected; continue; }  // no resampling yet
            s.ring.write(p->stereo.data(), p->stereo.size());
            ++s.packets;
        }
    }
}

bool VbanManager::stripHasInput(std::size_t strip) const noexcept {
    for (const auto& s : in_) {
        if (s->active.load(std::memory_order_relaxed) && s->strip.load(std::memory_order_relaxed) == strip) return true;
    }
    return false;
}

void VbanManager::mixIntoStrip(std::size_t strip, float* l, float* r, std::uint32_t n) noexcept {
    float* tmp = rtScratch_.data();
    if (n > rtScratch_.size() / 2) return;
    for (auto& slot : in_) {
        InSlot& s = *slot;
        if (!s.active.load(std::memory_order_relaxed) || s.strip.load(std::memory_order_relaxed) != strip) continue;
        const std::uint32_t gen = s.generation.load(std::memory_order_acquire);
        if (gen != s.seenGeneration) {  // reconfigured: start clean
            s.seenGeneration = gen;
            s.ring.skip(s.ring.capacity());
            s.primed = false;
        }
        std::size_t frames = s.ring.available() / 2;
        if (!s.primed) {  // wait for a small cushion before playing, to ride out network jitter
            if (frames < kTargetFrames + n) continue;
            s.primed = true;
        }
        if (frames > kTargetFrames + n + kMaxExcessFrames) {  // sender runs fast: catch up
            s.ring.skip((frames - kTargetFrames - n) * 2);
            frames = kTargetFrames + n;
        }
        const std::size_t got = s.ring.read(tmp, std::min<std::size_t>(frames, n) * 2) / 2;
        for (std::size_t i = 0; i < got; ++i) {
            l[i] += tmp[i * 2];
            r[i] += tmp[i * 2 + 1];
        }
        if (got < n) {
            s.underruns.fetch_add(1, std::memory_order_relaxed);
            s.primed = false;  // re-buffer instead of crackling
        }
    }
}

void VbanManager::captureBuses(float* const* outputs, std::size_t buses, std::uint32_t n) noexcept {
    float* tmp = rtScratch_.data();
    if (n > rtScratch_.size() / 2) return;
    for (auto& slot : out_) {
        OutSlot& s = *slot;
        if (!s.active.load(std::memory_order_relaxed)) continue;
        const std::size_t b = s.bus.load(std::memory_order_relaxed);
        if (b >= buses) continue;
        const float* l = outputs[b * 2];
        const float* r = outputs[b * 2 + 1];
        for (std::uint32_t i = 0; i < n; ++i) {
            tmp[i * 2] = l != nullptr ? l[i] : 0.0F;
            tmp[i * 2 + 1] = r != nullptr ? r[i] : 0.0F;
        }
        s.ring.write(tmp, n * 2);  // if the sender is behind, newest audio is dropped
    }
}

void VbanManager::senderLoop() {
    std::array<float, vban::kMaxSamples * 2> frame{};
    while (running_.load()) {
        {
            std::lock_guard lock(mutex_);
            for (auto& slot : out_) {
                OutSlot& s = *slot;
                if (!s.active.load()) continue;
                const std::uint32_t gen = s.generation.load();
                if (gen != s.seenGeneration) {
                    s.seenGeneration = gen;
                    s.ring.skip(s.ring.capacity());
                }
                while (s.ring.available() >= frame.size()) {
                    s.ring.read(frame.data(), frame.size());
                    const auto pkt = vban::encodeAudio(s.stream, rate_.load(), s.frame++, frame.data(), vban::kMaxSamples);
                    const ssize_t sent = sendto(sendFd_, pkt.data(), pkt.size(), MSG_DONTWAIT,
                                                reinterpret_cast<const sockaddr*>(s.addr.data()), sizeof(sockaddr_in));
                    if (sent < 0) ++s.errors; else ++s.packets;
                }
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

json VbanManager::statusJson() const {
    json outs = json::array();
    json ins = json::array();
    const auto nOut = config_.value("outputs", json::array()).size();
    const auto nIn = config_.value("inputs", json::array()).size();
    for (std::size_t k = 0; k < nOut; ++k) outs.push_back({{"packets", out_[k]->packets.load()}, {"errors", out_[k]->errors.load()}});
    for (std::size_t k = 0; k < nIn; ++k) {
        ins.push_back({{"packets", in_[k]->packets.load()}, {"underruns", in_[k]->underruns.load()},
                       {"rejected", in_[k]->rejected.load()}});
    }
    return {{"outputs", outs}, {"inputs", ins}, {"listening", recvFd_ >= 0}, {"port", recvPort_},
            {"text", {{"commands", textCommands_}, {"rejected", textRejected_}}}};
}

std::optional<CommandResult> VbanManager::handle(const std::string& cmd, const json& request) {
    if (cmd == "get_vban") {
        return CommandResult{{{"ok", true}, {"config", config_}, {"status", statusJson()}}, false, std::nullopt, std::nullopt};
    }
    if (cmd != "set_vban") return std::nullopt;
    if (!request.contains("config")) throw std::invalid_argument("missing \"config\"");
    json cfg = defaults();
    cfg.update(request["config"]);
    validate(cfg);
    const json previous = config_;
    try {
        apply(cfg);
    } catch (const std::exception&) {
        apply(previous);  // e.g. port already in use: keep the old working setup
        throw;
    }
    store_.save("vban", cfg);
    return CommandResult{{{"ok", true}, {"config", config_}}, false, std::nullopt,
                         json{{"event", "vban"}, {"config", config_}}};
}

}  // namespace spudmix
