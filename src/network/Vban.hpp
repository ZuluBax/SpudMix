// VbanManager: VBAN network audio in/out and VBAN-TEXT remote commands.
//
// Threads:
//  - PipeWire RT thread: copies bus audio into per-stream rings (captureBuses)
//    and mixes received audio into strips (mixIntoStrips). Lock-free only.
//  - Main loop (non-RT): receives UDP packets, validates them, fills rings,
//    runs VBAN-TEXT commands. Handles get_vban / set_vban.
//  - Sender thread: turns ring contents into 256-sample packets and sends them.
//
// Everything is OFF by default. VBAN has no encryption or passwords, so it is
// meant for trusted home/studio networks; text commands additionally require
// an allowed sender IP.
#pragma once

#include "api/CommandHandler.hpp"
#include "api/Script.hpp"
#include "audio/AudioTap.hpp"
#include "configuration/SettingsStore.hpp"
#include "network/SpscRing.hpp"

#include <pipewire/pipewire.h>

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace spudmix {

class VbanManager final : public CommandExtension, public AudioTap {
public:
    static constexpr std::size_t kMaxStreams = 8;  // VoiceMeeter Potato: 8 in, 8 out

    VbanManager(pw_loop* loop, ScriptRunner& script, const SettingsStore& store,
                std::vector<std::string> stripNames, std::vector<std::string> busNames);
    ~VbanManager() override;
    VbanManager(const VbanManager&) = delete;
    VbanManager& operator=(const VbanManager&) = delete;

    void setOnStateChanged(std::function<void()> fn) { onStateChanged_ = std::move(fn); }

    // CommandExtension
    std::optional<CommandResult> handle(const std::string& cmd, const nlohmann::json& request) override;

    // AudioTap (RT thread)
    void setSampleRate(std::uint32_t rate) noexcept override { rate_.store(rate, std::memory_order_relaxed); }
    [[nodiscard]] bool stripHasInput(std::size_t strip) const noexcept override;
    void mixIntoStrip(std::size_t strip, float* l, float* r, std::uint32_t n) noexcept override;
    void captureBuses(float* const* outputs, std::size_t buses, std::uint32_t n) noexcept override;

private:
    struct OutSlot {
        std::atomic<bool> active{false};
        std::atomic<std::size_t> bus{0};
        std::atomic<std::uint32_t> generation{0};
        std::atomic<std::uint64_t> packets{0}, errors{0};
        SpscRing ring{1 << 15};
        // Sender-thread data (guarded by mutex_):
        std::string stream;
        std::array<std::uint8_t, 16> addr{};  // sockaddr_in bytes
        std::uint32_t frame = 0;
        std::uint32_t seenGeneration = 0;
    };
    struct InSlot {
        std::atomic<bool> active{false};
        std::atomic<std::size_t> strip{0};
        std::atomic<std::uint32_t> generation{0};
        std::atomic<std::uint64_t> packets{0}, underruns{0}, rejected{0};
        SpscRing ring{1 << 15};
        std::string stream;      // main-loop only
        std::uint32_t fromIp = 0;  // network byte order; 0 = any
        // RT-only:
        std::uint32_t seenGeneration = 0;
        bool primed = false;
    };

    nlohmann::json defaults() const;
    nlohmann::json statusJson() const;
    void validate(const nlohmann::json& cfg) const;  // throws std::invalid_argument
    void apply(const nlohmann::json& cfg);
    void openReceiveSocket(std::uint16_t port);
    void closeReceiveSocket();
    static void onReadable(void* data, int fd, std::uint32_t mask);
    void receive();
    void senderLoop();

    pw_loop* loop_;
    ScriptRunner& script_;
    const SettingsStore& store_;
    std::vector<std::string> strips_;
    std::vector<std::string> buses_;
    std::function<void()> onStateChanged_;
    nlohmann::json config_;

    std::array<std::unique_ptr<OutSlot>, kMaxStreams> out_;
    std::array<std::unique_ptr<InSlot>, kMaxStreams> in_;
    std::atomic<std::uint32_t> rate_{48000};
    std::array<float, 2 * 8192> rtScratch_{};  // RT only: interleave / de-interleave

    int recvFd_ = -1;
    std::uint16_t recvPort_ = 0;
    spa_source* recvSource_ = nullptr;
    bool textEnabled_ = false;
    std::string textStream_;
    std::uint32_t textFrom_ = 0;
    std::uint64_t textCommands_ = 0, textRejected_ = 0;

    int sendFd_ = -1;
    std::mutex mutex_;
    std::atomic<bool> running_{true};
    std::thread sender_;
};

}  // namespace spudmix
