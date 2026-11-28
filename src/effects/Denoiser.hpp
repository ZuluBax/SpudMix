// Denoiser: voice noise suppression using RNNoise (Xiph, BSD-3-Clause).
//
// RNNoise is loaded at runtime with dlopen() instead of being linked, because
// it is not part of every system image (for example the Bazzite host). If the
// library is missing, available() is false and the denoiser is simply offered
// as "not available"; the rest of SpudMix works normally.
//
// RNNoise works on 480-sample frames at 48 kHz, so an active denoiser delays
// that channel by 10 ms. Dry and wet are mixed from the same delayed frame.
#pragma once

#include <array>
#include <cstdint>

namespace spudmix::dsp {

class RnnoiseLibrary {
public:
    static const RnnoiseLibrary& instance();  // loads once, on first use (non-RT)
    [[nodiscard]] bool available() const { return create_ != nullptr; }

    using CreateFn = void* (*)(void*);
    using DestroyFn = void (*)(void*);
    using ProcessFn = float (*)(void*, float*, const float*);
    CreateFn create_ = nullptr;
    DestroyFn destroy_ = nullptr;
    ProcessFn process_ = nullptr;

private:
    RnnoiseLibrary();
};

// One channel of denoising.
class Denoiser {
public:
    static constexpr std::uint32_t kFrame = 480;
    static constexpr float kRequiredRate = 48000.0F;

    Denoiser();  // non-RT: allocates the RNNoise state if the library exists
    ~Denoiser();
    Denoiser(const Denoiser&) = delete;
    Denoiser& operator=(const Denoiser&) = delete;

    [[nodiscard]] bool available() const { return state_ != nullptr; }
    // mix: 0 = dry (but still 10 ms delayed), 1 = fully denoised. RT-safe.
    void process(float* samples, std::uint32_t n, float mix);

private:
    void* state_ = nullptr;
    std::array<float, kFrame> in_{};
    std::array<float, kFrame> wet_{};
    std::array<float, kFrame> dry_{};
    std::array<float, kFrame> scaled_{};
    std::uint32_t pos_ = 0;
};

}  // namespace spudmix::dsp
