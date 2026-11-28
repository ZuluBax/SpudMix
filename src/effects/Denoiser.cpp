#include "effects/Denoiser.hpp"

#include <dlfcn.h>

namespace spudmix::dsp {

RnnoiseLibrary::RnnoiseLibrary() {
    void* handle = dlopen("librnnoise.so.0", RTLD_NOW | RTLD_LOCAL);
    if (handle == nullptr) return;
    auto* create = reinterpret_cast<CreateFn>(dlsym(handle, "rnnoise_create"));
    auto* destroy = reinterpret_cast<DestroyFn>(dlsym(handle, "rnnoise_destroy"));
    auto* process = reinterpret_cast<ProcessFn>(dlsym(handle, "rnnoise_process_frame"));
    if (create == nullptr || destroy == nullptr || process == nullptr) {
        dlclose(handle);
        return;
    }
    // Kept loaded for the life of the process on purpose.
    create_ = create;
    destroy_ = destroy;
    process_ = process;
}

const RnnoiseLibrary& RnnoiseLibrary::instance() {
    static const RnnoiseLibrary library;
    return library;
}

Denoiser::Denoiser() {
    const auto& lib = RnnoiseLibrary::instance();
    if (lib.available()) state_ = lib.create_(nullptr);  // nullptr = built-in model
}

Denoiser::~Denoiser() {
    if (state_ != nullptr) RnnoiseLibrary::instance().destroy_(state_);
}

void Denoiser::process(float* samples, std::uint32_t n, float mix) {
    if (state_ == nullptr) return;
    const auto& lib = RnnoiseLibrary::instance();
    for (std::uint32_t i = 0; i < n; ++i) {
        in_[pos_] = samples[i];
        samples[i] = mix * wet_[pos_] + (1.0F - mix) * dry_[pos_];
        if (++pos_ == kFrame) {
            pos_ = 0;
            // RNNoise expects 16-bit-range samples.
            for (std::uint32_t k = 0; k < kFrame; ++k) scaled_[k] = in_[k] * 32768.0F;
            lib.process_(state_, wet_.data(), scaled_.data());
            for (std::uint32_t k = 0; k < kFrame; ++k) wet_[k] *= 1.0F / 32768.0F;
            dry_ = in_;
        }
    }
}

}  // namespace spudmix::dsp
