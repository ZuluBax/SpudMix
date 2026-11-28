#include "audio/MixerCore.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>

namespace spudmix {

float dbToLinear(float db) noexcept {
    if (!std::isfinite(db) || db <= kMinDb) {
        return 0.0F;
    }
    return std::pow(10.0F, db / 20.0F);
}

float linearToDb(float linear) noexcept {
    if (!(linear > 0.0F)) {  // also catches NaN
        return kMinDb;
    }
    return std::max(kMinDb, 20.0F * std::log10(linear));
}

MixerCore::MixerCore(std::size_t strips, std::size_t buses) : strips_(strips), buses_(buses) {
    if (strips == 0 || strips > kMaxStrips || buses == 0 || buses > kMaxBuses) {
        throw std::invalid_argument("MixerCore: strip/bus count out of range");
    }
}

void MixerCore::checkStrip(std::size_t strip) const {
    if (strip >= strips_) throw std::out_of_range("strip index " + std::to_string(strip));
}
void MixerCore::checkBus(std::size_t bus) const {
    if (bus >= buses_) throw std::out_of_range("bus index " + std::to_string(bus));
}

// Gains above +12 dB are clamped: louder than that is almost always a mistake
// and risks hearing damage or speaker damage.
static float clampGainDb(float db) { return std::min(db, 12.0F); }

void MixerCore::setStripGainDb(std::size_t strip, float db) {
    checkStrip(strip);
    strip_[strip].gain.store(dbToLinear(clampGainDb(db)), std::memory_order_relaxed);
}
void MixerCore::setStripMute(std::size_t strip, bool muted) {
    checkStrip(strip);
    strip_[strip].muted.store(muted, std::memory_order_relaxed);
}
void MixerCore::setRoute(std::size_t strip, std::size_t bus, bool enabled) {
    checkStrip(strip);
    checkBus(bus);
    const std::uint32_t bit = 1U << bus;
    if (enabled) {
        strip_[strip].routes.fetch_or(bit, std::memory_order_relaxed);
    } else {
        strip_[strip].routes.fetch_and(~bit, std::memory_order_relaxed);
    }
}
bool MixerCore::route(std::size_t strip, std::size_t bus) const {
    checkStrip(strip);
    checkBus(bus);
    return (strip_[strip].routes.load(std::memory_order_relaxed) & (1U << bus)) != 0;
}
void MixerCore::setBusGainDb(std::size_t bus, float db) {
    checkBus(bus);
    bus_[bus].gain.store(dbToLinear(clampGainDb(db)), std::memory_order_relaxed);
}
void MixerCore::setBusMute(std::size_t bus, bool muted) {
    checkBus(bus);
    bus_[bus].muted.store(muted, std::memory_order_relaxed);
}
void MixerCore::setStripSolo(std::size_t strip, bool soloed) {
    checkStrip(strip);
    strip_[strip].solo.store(soloed, std::memory_order_relaxed);
}

float MixerCore::stripGainDb(std::size_t strip) const {
    checkStrip(strip);
    return linearToDb(strip_[strip].gain.load(std::memory_order_relaxed));
}
bool MixerCore::stripMuted(std::size_t strip) const {
    checkStrip(strip);
    return strip_[strip].muted.load(std::memory_order_relaxed);
}
bool MixerCore::stripSolo(std::size_t strip) const {
    checkStrip(strip);
    return strip_[strip].solo.load(std::memory_order_relaxed);
}
float MixerCore::busGainDb(std::size_t bus) const {
    checkBus(bus);
    return linearToDb(bus_[bus].gain.load(std::memory_order_relaxed));
}
bool MixerCore::busMuted(std::size_t bus) const {
    checkBus(bus);
    return bus_[bus].muted.load(std::memory_order_relaxed);
}

float MixerCore::takeStripPeak(std::size_t strip, std::size_t channel) {
    checkStrip(strip);
    return strip_[strip].peak.at(channel).exchange(0.0F, std::memory_order_relaxed);
}
float MixerCore::takeBusPeak(std::size_t bus, std::size_t channel) {
    checkBus(bus);
    return bus_[bus].peak.at(channel).exchange(0.0F, std::memory_order_relaxed);
}

namespace {
// Meters are best-effort: if the reader resets a peak between our load and
// store, one stale value may survive for one read. That is harmless for a meter
// and avoids a compare-and-swap loop in the RT thread.
void raisePeak(std::atomic<float>& slot, float value) noexcept {
    if (value > slot.load(std::memory_order_relaxed)) {
        slot.store(value, std::memory_order_relaxed);
    }
}
}  // namespace

void MixerCore::process(const float* const* inputs, float* const* outputs,
                        std::uint32_t frames) noexcept {
    if (frames == 0) return;
    const float invFrames = 1.0F / static_cast<float>(frames);

    for (std::size_t o = 0; o < buses_ * kChannels; ++o) {
        if (outputs[o] != nullptr) std::memset(outputs[o], 0, frames * sizeof(float));
    }

    bool anySolo = false;
    for (std::size_t s = 0; s < strips_; ++s) {
        anySolo = anySolo || strip_[s].solo.load(std::memory_order_relaxed);
    }

    // Strips: apply the fader (ramped across the block so gain changes and
    // mutes never click) and add the result into every routed bus.
    for (std::size_t s = 0; s < strips_; ++s) {
        Strip& st = strip_[s];
        const bool silenced = st.muted.load(std::memory_order_relaxed) ||
                              (anySolo && !st.solo.load(std::memory_order_relaxed));
        const float target = silenced ? 0.0F : st.gain.load(std::memory_order_relaxed);
        const float start = st.current;
        const float step = (target - start) * invFrames;
        st.current = target;
        const std::uint32_t routes = st.routes.load(std::memory_order_relaxed);

        for (std::size_t ch = 0; ch < kChannels; ++ch) {
            const float* in = inputs[s * kChannels + ch];
            if (in == nullptr || (start == 0.0F && target == 0.0F)) continue;

            float peak = 0.0F;
            for (std::uint32_t i = 0; i < frames; ++i) {
                peak = std::max(peak, std::fabs(in[i] * (start + step * static_cast<float>(i + 1))));
            }
            raisePeak(st.peak[ch], peak);

            for (std::size_t b = 0; b < buses_; ++b) {
                float* out = outputs[b * kChannels + ch];
                if ((routes & (1U << b)) == 0 || out == nullptr) continue;
                for (std::uint32_t i = 0; i < frames; ++i) {
                    out[i] += in[i] * (start + step * static_cast<float>(i + 1));
                }
            }
        }
    }

    // Buses: apply the bus fader/mute and measure the final output level.
    for (std::size_t b = 0; b < buses_; ++b) {
        Bus& bus = bus_[b];
        const float target = bus.muted.load(std::memory_order_relaxed)
                                 ? 0.0F
                                 : bus.gain.load(std::memory_order_relaxed);
        const float start = bus.current;
        const float step = (target - start) * invFrames;
        bus.current = target;

        for (std::size_t ch = 0; ch < kChannels; ++ch) {
            float* out = outputs[b * kChannels + ch];
            if (out == nullptr) continue;
            float peak = 0.0F;
            for (std::uint32_t i = 0; i < frames; ++i) {
                out[i] *= start + step * static_cast<float>(i + 1);
                peak = std::max(peak, std::fabs(out[i]));
            }
            raisePeak(bus.peak[ch], peak);
        }
    }
}

}  // namespace spudmix
