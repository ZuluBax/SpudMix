// SpscRing: a lock-free single-producer / single-consumer ring of floats.
//
// Used to move audio between PipeWire's real-time thread and SpudMix's network
// threads without locks (a lock in the RT thread can cause dropouts).
// Exactly one thread may write and exactly one thread may read.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <vector>

namespace spudmix {

class SpscRing {
public:
    explicit SpscRing(std::size_t capacityPow2) : buf_(capacityPow2), mask_(capacityPow2 - 1) {}

    [[nodiscard]] std::size_t capacity() const { return buf_.size(); }
    [[nodiscard]] std::size_t available() const {
        return write_.load(std::memory_order_acquire) - read_.load(std::memory_order_acquire);
    }

    // Writer: returns how many were written (drops the rest if full).
    std::size_t write(const float* data, std::size_t n) {
        const std::size_t w = write_.load(std::memory_order_relaxed);
        const std::size_t free = buf_.size() - (w - read_.load(std::memory_order_acquire));
        n = std::min(n, free);
        for (std::size_t i = 0; i < n; ++i) buf_[(w + i) & mask_] = data[i];
        write_.store(w + n, std::memory_order_release);
        return n;
    }

    // Reader: returns how many were read.
    std::size_t read(float* out, std::size_t n) {
        const std::size_t r = read_.load(std::memory_order_relaxed);
        n = std::min(n, write_.load(std::memory_order_acquire) - r);
        for (std::size_t i = 0; i < n; ++i) out[i] = buf_[(r + i) & mask_];
        read_.store(r + n, std::memory_order_release);
        return n;
    }

    // Reader: throw away n items (used to catch up when a sender runs fast).
    void skip(std::size_t n) {
        const std::size_t r = read_.load(std::memory_order_relaxed);
        n = std::min(n, write_.load(std::memory_order_acquire) - r);
        read_.store(r + n, std::memory_order_release);
    }

private:
    std::vector<float> buf_;
    std::size_t mask_;
    alignas(64) std::atomic<std::size_t> write_{0};
    alignas(64) std::atomic<std::size_t> read_{0};
};

}  // namespace spudmix
