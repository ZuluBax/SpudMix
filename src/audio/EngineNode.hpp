// EngineNode: the single PipeWire node that does all of SpudMix's mixing.
//
// Why one node with many ports, rather than many small nodes?
// Everything is mixed in one callback, in one PipeWire cycle, so every bus is
// sample-aligned and adds no extra latency. That is how VoiceMeeter behaves too.
//
// Port naming: "<strip>_in_FL"/"_FR" for each strip, "<bus>_out_FL"/"_FR" per bus.
#pragma once

#include "audio/AudioTap.hpp"
#include "audio/MixerCore.hpp"

#include <pipewire/filter.h>
#include <pipewire/pipewire.h>

#include <array>
#include <string>
#include <vector>

namespace spudmix {

class EngineNode {
public:
    static constexpr const char* kNodeName = "spudmix_engine";

    EngineNode(pw_core* core, MixerCore& mixer, const std::vector<std::string>& stripNames,
               const std::vector<std::string>& busNames);
    ~EngineNode();
    EngineNode(const EngineNode&) = delete;
    EngineNode& operator=(const EngineNode&) = delete;

    [[nodiscard]] bool streaming() const { return state_ == PW_FILTER_STATE_STREAMING; }
    [[nodiscard]] const std::string& lastError() const { return error_; }
    // Set before audio starts flowing (or while it is safe); read by the RT thread.
    void setTap(AudioTap* tap) { tap_.store(tap); }
    // Last seen graph clock (0 until audio has run). For the status bar.
    [[nodiscard]] std::uint32_t sampleRate() const { return rate_.load(std::memory_order_relaxed); }
    [[nodiscard]] std::uint32_t quantum() const { return quantum_.load(std::memory_order_relaxed); }

private:
    static const pw_filter_events kEvents;
    static void onProcess(void* data, spa_io_position* position);
    static void onStateChanged(void* data, pw_filter_state oldState, pw_filter_state state,
                               const char* error);

    MixerCore& mixer_;
    pw_filter* filter_ = nullptr;
    spa_hook listener_{};
    pw_filter_state state_ = PW_FILTER_STATE_UNCONNECTED;
    std::string error_;

    // Port handles plus pointer arrays, allocated up front so that the RT
    // callback never allocates.
    std::vector<void*> inPorts_;
    std::vector<void*> outPorts_;
    std::array<const float*, kMaxStrips * kChannels> inBuf_{};
    std::array<float*, kMaxBuses * kChannels> outBuf_{};
    // Used when a bus port has no buffer (nothing attached), so the bus is
    // still mixed and its meter still works. Sized for PipeWire's largest quantum.
    static constexpr std::uint32_t kScratchFrames = 8192;
    std::vector<std::vector<float>> scratch_;
    std::vector<std::vector<float>> inScratch_;  // writable copies of strip inputs (for taps)
    std::atomic<AudioTap*> tap_{nullptr};
    std::atomic<std::uint32_t> rate_{0}, quantum_{0};
};

}  // namespace spudmix
