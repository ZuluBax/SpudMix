// AudioTap: lets features outside the mixer (VBAN network audio, and later a
// recorder) add audio to strips and read bus audio, from the RT thread.
// All methods are called on PipeWire's real-time thread and must be RT-safe.
#pragma once

#include <cstddef>
#include <cstdint>

namespace spudmix {

class AudioTap {
public:
    virtual ~AudioTap() = default;
    virtual void setSampleRate(std::uint32_t rate) noexcept = 0;
    [[nodiscard]] virtual bool stripHasInput(std::size_t strip) const noexcept = 0;
    // Adds this tap's audio for `strip` into l/r (which already hold the device input).
    virtual void mixIntoStrip(std::size_t strip, float* l, float* r, std::uint32_t n) noexcept = 0;
    // outputs: buses*2 pointers (L, R per bus) after mixing; entries may be null.
    virtual void captureBuses(float* const* outputs, std::size_t buses, std::uint32_t n) noexcept = 0;
};

}  // namespace spudmix
