// MixerCore: the real-time mixing maths, with no PipeWire dependency.
//
// Kept free of PipeWire so it can be unit-tested on its own and reused by any
// audio backend. The control thread writes parameters through atomics; the
// real-time (RT) thread reads them in process(). process() never allocates,
// locks or makes system calls, because any of those can cause an audio dropout.
#pragma once

#include "effects/ChannelFx.hpp"

#include <array>
#include <atomic>
#include <memory>
#include <vector>
#include <cstddef>
#include <cstdint>

namespace spudmix {

inline constexpr std::size_t kChannels = 2;    // every strip and bus is stereo
inline constexpr std::size_t kMaxStrips = 16;  // VoiceMeeter Potato uses 8
inline constexpr std::size_t kMaxBuses = 16;   // routes are stored as a bitmask
inline constexpr float kMinDb = -96.0F;        // at or below this counts as silence

static_assert(std::atomic<float>::is_always_lock_free, "RT code needs lock-free float atomics");

float dbToLinear(float db) noexcept;
float linearToDb(float linear) noexcept;  // returns kMinDb for silence

class MixerCore {
public:
    MixerCore(std::size_t strips, std::size_t buses);  // throws std::invalid_argument

    [[nodiscard]] std::size_t stripCount() const noexcept { return strips_; }
    [[nodiscard]] std::size_t busCount() const noexcept { return buses_; }

    // ---- Control thread (any non-RT thread) ----
    void setStripGainDb(std::size_t strip, float db);
    void setStripMute(std::size_t strip, bool muted);
    void setRoute(std::size_t strip, std::size_t bus, bool enabled);
    [[nodiscard]] bool route(std::size_t strip, std::size_t bus) const;
    // Solo: while any strip is soloed, only soloed strips are heard.
    void setStripSolo(std::size_t strip, bool soloed);
    void setBusGainDb(std::size_t bus, float db);
    void setBusMute(std::size_t bus, bool muted);

    [[nodiscard]] float stripGainDb(std::size_t strip) const;
    [[nodiscard]] bool stripMuted(std::size_t strip) const;
    [[nodiscard]] bool stripSolo(std::size_t strip) const;
    [[nodiscard]] float busGainDb(std::size_t bus) const;
    [[nodiscard]] bool busMuted(std::size_t bus) const;

    // Peak level (linear, post-fader) since the previous call, then resets it.
    float takeStripPeak(std::size_t strip, std::size_t channel);
    float takeBusPeak(std::size_t bus, std::size_t channel);

    // ---- RT thread ----
    // inputs:  stripCount()*kChannels pointers, ordered strip0 L, strip0 R, strip1 L...
    //          A null pointer means "nothing connected" and is treated as silence.
    // outputs: busCount()*kChannels pointers in the same order. Null outputs are skipped.
    // sampleRate drives the effects (filters, time constants).
    void process(const float* const* inputs, float* const* outputs, std::uint32_t frames,
                 float sampleRate = 48000.0F) noexcept;

    // Effect settings (atomics: safe to change from the control thread).
    StripFx& stripFx(std::size_t strip);
    BusFx& busFx(std::size_t bus);

private:
    struct Strip {
        std::atomic<float> gain{1.0F};
        std::atomic<bool> muted{false};
        std::atomic<bool> solo{false};
        std::atomic<std::uint32_t> routes{0};
        std::array<std::atomic<float>, kChannels> peak{};
        float current = 1.0F;  // RT-only: gain actually applied at the end of the last block
    };
    struct Bus {
        std::atomic<float> gain{1.0F};
        std::atomic<bool> muted{false};
        std::array<std::atomic<float>, kChannels> peak{};
        float current = 1.0F;
    };

    void checkStrip(std::size_t strip) const;
    void checkBus(std::size_t bus) const;

    std::size_t strips_;
    std::size_t buses_;
    std::array<Strip, kMaxStrips> strip_{};
    std::array<Bus, kMaxBuses> bus_{};
    // Effects hold large delay/reverb buffers, so they live on the heap and
    // are created once, in the constructor (never in the RT thread).
    std::vector<std::unique_ptr<StripFx>> stripFx_;
    std::vector<std::unique_ptr<BusFx>> busFx_;
    // Effects process in place, so each strip's audio is copied here first
    // (PipeWire's input buffers are read-only). Long blocks are split.
    static constexpr std::uint32_t kChunk = 1024;
    std::array<std::array<float, kChunk>, kChannels> scratch_{};
};

}  // namespace spudmix
