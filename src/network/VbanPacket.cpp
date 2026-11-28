#include "network/VbanPacket.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace spudmix::vban {

namespace {
void writeHeader(std::vector<std::uint8_t>& out, std::uint8_t sr, std::uint8_t nbs, std::uint8_t nbc,
                 std::uint8_t bit, const std::string& stream, std::uint32_t frame) {
    out.assign(kHeaderSize, 0);
    std::memcpy(out.data(), "VBAN", 4);
    out[4] = sr;
    out[5] = nbs;
    out[6] = nbc;
    out[7] = bit;
    std::memcpy(out.data() + 8, stream.data(), std::min<std::size_t>(stream.size(), 16));
    for (int i = 0; i < 4; ++i) out[24 + i] = static_cast<std::uint8_t>(frame >> (8 * i));
}

bool headerOk(const std::uint8_t* d, std::size_t size) {
    return d != nullptr && size >= kHeaderSize && size <= kMaxPacket && std::memcmp(d, "VBAN", 4) == 0;
}

std::string streamOf(const std::uint8_t* d) {
    std::size_t len = 0;
    while (len < 16 && d[8 + len] != 0) ++len;
    return std::string(reinterpret_cast<const char*>(d + 8), len);
}

std::uint32_t frameOf(const std::uint8_t* d) {
    return static_cast<std::uint32_t>(d[24]) | static_cast<std::uint32_t>(d[25]) << 8 |
           static_cast<std::uint32_t>(d[26]) << 16 | static_cast<std::uint32_t>(d[27]) << 24;
}
}  // namespace

bool validStreamName(const std::string& name) {
    return !name.empty() && name.size() <= 16 &&
           std::all_of(name.begin(), name.end(), [](char c) { return c >= 0x20 && c < 0x7F; });
}

std::optional<std::uint8_t> rateIndex(std::uint32_t hz) {
    for (std::size_t i = 0; i < kRates.size(); ++i) if (kRates[i] == hz) return static_cast<std::uint8_t>(i);
    return std::nullopt;
}

std::vector<std::uint8_t> encodeAudio(const std::string& stream, std::uint32_t rate, std::uint32_t frame,
                                      const float* stereo, std::size_t frames) {
    frames = std::min(frames, kMaxSamples);
    std::vector<std::uint8_t> out;
    writeHeader(out, rateIndex(rate).value_or(3), static_cast<std::uint8_t>(frames - 1), 1,
                static_cast<std::uint8_t>(DataType::Int16), stream, frame);
    out.resize(kHeaderSize + frames * 2 * 2);
    for (std::size_t i = 0; i < frames * 2; ++i) {
        const float v = std::clamp(stereo[i], -1.0F, 1.0F);
        const auto s = static_cast<std::int16_t>(std::lrintf(v * 32767.0F));
        out[kHeaderSize + i * 2] = static_cast<std::uint8_t>(s & 0xFF);
        out[kHeaderSize + i * 2 + 1] = static_cast<std::uint8_t>((s >> 8) & 0xFF);
    }
    return out;
}

std::vector<std::uint8_t> encodeText(const std::string& stream, std::uint32_t frame, const std::string& text) {
    std::vector<std::uint8_t> out;
    // TEXT: bps index 0x12 (256 kbps, informational), channel ident 0, UTF-8 (0x10).
    writeHeader(out, kProtoText | 0x12, 0, 0, 0x10, stream, frame);
    const std::size_t n = std::min(text.size(), kMaxData);
    out.insert(out.end(), text.begin(), text.begin() + static_cast<std::ptrdiff_t>(n));
    return out;
}

std::optional<std::uint8_t> protocolOf(const std::uint8_t* d, std::size_t size) {
    if (!headerOk(d, size)) return std::nullopt;
    return static_cast<std::uint8_t>(d[4] & kProtoMask);
}

std::optional<AudioPacket> decodeAudio(const std::uint8_t* d, std::size_t size) {
    if (!headerOk(d, size) || (d[4] & kProtoMask) != kProtoAudio) return std::nullopt;
    const std::uint8_t srIndex = d[4] & 0x1F;
    if (srIndex >= kRates.size()) return std::nullopt;
    if ((d[7] & 0xF8) != 0) return std::nullopt;  // reserved bit set or a codec we do not support
    const auto type = static_cast<DataType>(d[7] & 0x07);
    std::size_t bytes = 0;
    switch (type) {
        case DataType::Int16: bytes = 2; break;
        case DataType::Int24: bytes = 3; break;
        case DataType::Int32: bytes = 4; break;
        case DataType::Float32: bytes = 4; break;
        default: return std::nullopt;
    }
    AudioPacket p;
    p.samples = static_cast<std::size_t>(d[5]) + 1;
    p.channels = static_cast<std::size_t>(d[6]) + 1;
    if (size - kHeaderSize != p.samples * p.channels * bytes) return std::nullopt;  // exact size or reject
    p.rate = kRates[srIndex];
    p.stream = streamOf(d);
    p.frame = frameOf(d);
    p.stereo.resize(p.samples * 2);
    const std::uint8_t* body = d + kHeaderSize;
    const auto sample = [&](std::size_t idx) -> float {
        const std::uint8_t* s = body + idx * bytes;
        switch (type) {
            case DataType::Int16:
                return static_cast<float>(static_cast<std::int16_t>(s[0] | s[1] << 8)) / 32768.0F;
            case DataType::Int24: {
                std::int32_t v = s[0] | s[1] << 8 | s[2] << 16;
                if ((v & 0x800000) != 0) v -= 0x1000000;
                return static_cast<float>(v) / 8388608.0F;
            }
            case DataType::Int32: {
                const std::int32_t v = static_cast<std::int32_t>(
                    static_cast<std::uint32_t>(s[0]) | static_cast<std::uint32_t>(s[1]) << 8 |
                    static_cast<std::uint32_t>(s[2]) << 16 | static_cast<std::uint32_t>(s[3]) << 24);
                return static_cast<float>(v) / 2147483648.0F;
            }
            default: {
                float f = 0.0F;
                std::memcpy(&f, s, 4);  // little-endian host (x86/ARM Linux)
                return std::isfinite(f) ? std::clamp(f, -4.0F, 4.0F) : 0.0F;
            }
        }
    };
    for (std::size_t i = 0; i < p.samples; ++i) {
        const float l = sample(i * p.channels);
        const float r = p.channels > 1 ? sample(i * p.channels + 1) : l;
        p.stereo[i * 2] = l;
        p.stereo[i * 2 + 1] = r;
    }
    return p;
}

std::optional<TextPacket> decodeText(const std::uint8_t* d, std::size_t size) {
    if (!headerOk(d, size) || (d[4] & kProtoMask) != kProtoText) return std::nullopt;
    const std::uint8_t format = d[7] & 0xF0;
    if (format != 0x00 && format != 0x10) return std::nullopt;  // ASCII or UTF-8 only
    TextPacket t;
    t.stream = streamOf(d);
    t.text.assign(reinterpret_cast<const char*>(d + kHeaderSize), size - kHeaderSize);
    const auto nul = t.text.find('\0');
    if (nul != std::string::npos) t.text.resize(nul);
    return t;
}

}  // namespace spudmix::vban
