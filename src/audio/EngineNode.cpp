#include "audio/EngineNode.hpp"

#include <cstdio>
#include <cstring>
#include <stdexcept>

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

namespace spudmix {

const pw_filter_events EngineNode::kEvents = {
    .version = PW_VERSION_FILTER_EVENTS,
    .destroy = nullptr,
    .state_changed = &EngineNode::onStateChanged,
    .io_changed = nullptr,
    .param_changed = nullptr,
    .add_buffer = nullptr,
    .remove_buffer = nullptr,
    .process = &EngineNode::onProcess,
    .drained = nullptr,
    .command = nullptr,
};

namespace {
void* addPort(pw_filter* filter, pw_direction direction, const std::string& name,
              const char* channel) {
    pw_properties* props = pw_properties_new(PW_KEY_FORMAT_DSP, "32 bit float mono audio",
                                             PW_KEY_PORT_NAME, name.c_str(),
                                             PW_KEY_AUDIO_CHANNEL, channel, nullptr);
    // port_data_size must be non-zero: the returned pointer is our port handle.
    void* port = pw_filter_add_port(filter, direction, PW_FILTER_PORT_FLAG_MAP_BUFFERS,
                                    sizeof(int), props, nullptr, 0);
    if (port == nullptr) throw std::runtime_error("could not add engine port " + name);
    return port;
}
}  // namespace

EngineNode::EngineNode(pw_core* core, MixerCore& mixer, const std::vector<std::string>& stripNames,
                       const std::vector<std::string>& busNames)
    : mixer_(mixer) {
    if (stripNames.size() != mixer.stripCount() || busNames.size() != mixer.busCount()) {
        throw std::invalid_argument("EngineNode: names do not match mixer size");
    }

    filter_ = pw_filter_new(core, "SpudMix Engine",
                            pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio",
                                              PW_KEY_MEDIA_CATEGORY, "Filter",
                                              PW_KEY_MEDIA_ROLE, "DSP",
                                              PW_KEY_NODE_NAME, kNodeName,
                                              PW_KEY_NODE_DESCRIPTION, "SpudMix Engine",
                                              // Keep mixing even if nothing is linked yet,
                                              // so meters and buses never stall.
                                              PW_KEY_NODE_ALWAYS_PROCESS, "true",
                                              nullptr));
    if (filter_ == nullptr) throw std::runtime_error("could not create SpudMix engine filter");
    pw_filter_add_listener(filter_, &listener_, &kEvents, this);

    for (const std::string& strip : stripNames) {
        inPorts_.push_back(addPort(filter_, PW_DIRECTION_INPUT, strip + "_in_FL", "FL"));
        inPorts_.push_back(addPort(filter_, PW_DIRECTION_INPUT, strip + "_in_FR", "FR"));
    }
    for (const std::string& bus : busNames) {
        outPorts_.push_back(addPort(filter_, PW_DIRECTION_OUTPUT, bus + "_out_FL", "FL"));
        outPorts_.push_back(addPort(filter_, PW_DIRECTION_OUTPUT, bus + "_out_FR", "FR"));
    }

    scratch_.assign(outPorts_.size(), std::vector<float>(kScratchFrames, 0.0F));
    inScratch_.assign(inPorts_.size(), std::vector<float>(kScratchFrames, 0.0F));

    if (pw_filter_connect(filter_, PW_FILTER_FLAG_RT_PROCESS, nullptr, 0) < 0) {
        pw_filter_destroy(filter_);
        filter_ = nullptr;
        throw std::runtime_error("could not connect SpudMix engine filter");
    }
}

EngineNode::~EngineNode() {
    if (filter_ != nullptr) {
        spa_hook_remove(&listener_);
        pw_filter_destroy(filter_);
    }
}

// Runs on PipeWire's real-time thread. Only RT-safe calls allowed here.
void EngineNode::onProcess(void* data, spa_io_position* position) {
    auto* self = static_cast<EngineNode*>(data);
    const auto frames = static_cast<std::uint32_t>(position->clock.duration);
    // clock.rate is a fraction 1/denom, so denom is the sample rate (e.g. 48000).
    const float rate = position->clock.rate.denom > 0 ? static_cast<float>(position->clock.rate.denom) : 48000.0F;
    self->rate_.store(static_cast<std::uint32_t>(rate), std::memory_order_relaxed);
    self->quantum_.store(frames, std::memory_order_relaxed);
#if defined(__SSE__)
    // Tiny "denormal" numbers in reverb/filter tails can be 100x slower to
    // compute and cause dropouts. Flush them to zero on this RT thread.
    _mm_setcsr(_mm_getcsr() | 0x8040);  // FTZ | DAZ
#endif

    for (std::size_t i = 0; i < self->inPorts_.size(); ++i) {
        self->inBuf_[i] = static_cast<const float*>(pw_filter_get_dsp_buffer(self->inPorts_[i], frames));
    }
    for (std::size_t i = 0; i < self->outPorts_.size(); ++i) {
        auto* buf = static_cast<float*>(pw_filter_get_dsp_buffer(self->outPorts_[i], frames));
        if (buf == nullptr && frames <= kScratchFrames) buf = self->scratch_[i].data();
        self->outBuf_[i] = buf;
    }
    AudioTap* tap = self->tap_.load(std::memory_order_acquire);
    if (tap != nullptr && frames <= kScratchFrames) {
        tap->setSampleRate(static_cast<std::uint32_t>(rate));
        for (std::size_t s = 0; s < self->inPorts_.size() / kChannels; ++s) {
            if (!tap->stripHasInput(s)) continue;
            float* l = self->inScratch_[s * 2].data();
            float* r = self->inScratch_[s * 2 + 1].data();
            for (std::size_t ch = 0; ch < kChannels; ++ch) {
                const float* src = self->inBuf_[s * 2 + ch];
                float* dst = ch == 0 ? l : r;
                if (src != nullptr) std::memcpy(dst, src, frames * sizeof(float));
                else std::memset(dst, 0, frames * sizeof(float));
            }
            tap->mixIntoStrip(s, l, r, frames);
            self->inBuf_[s * 2] = l;
            self->inBuf_[s * 2 + 1] = r;
        }
    }
    self->mixer_.process(self->inBuf_.data(), self->outBuf_.data(), frames, rate);
    if (tap != nullptr && frames <= kScratchFrames) {
        tap->captureBuses(self->outBuf_.data(), self->outPorts_.size() / kChannels, frames);
    }
}

void EngineNode::onStateChanged(void* data, pw_filter_state /*oldState*/, pw_filter_state state,
                                const char* error) {
    auto* self = static_cast<EngineNode*>(data);
    self->state_ = state;
    if (state == PW_FILTER_STATE_ERROR) {
        self->error_ = error != nullptr ? error : "unknown error";
        std::fprintf(stderr, "spudmix: engine error: %s\n", self->error_.c_str());
    }
}

}  // namespace spudmix
