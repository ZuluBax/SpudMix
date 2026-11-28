// VBAN packet encoding/decoding (VB-Audio Network protocol, base spec rev 13,
// which VB-Audio publishes as free to use). Written from the spec's field
// definitions: 28-byte header, little-endian, interleaved PCM samples.
//
// Decoding is strict: anything that does not match the spec exactly is rejected,
// because these packets come from the network and must be treated as untrusted.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace spudmix::vban {

inline constexpr std::size_t kHeaderSize = 28;
inline constexpr std::size_t kMaxData = 1436;
inline constexpr std::size_t kMaxPacket = kHeaderSize + kMaxData;
inline constexpr std::size_t kMaxSamples = 256;
inline constexpr std::uint16_t kDefaultPort = 6980;

inline constexpr std::uint8_t kProtoAudio = 0x00;
inline constexpr std::uint8_t kProtoText = 0x40;
inline constexpr std::uint8_t kProtoMask = 0xE0;

enum class DataType : std::uint8_t { Byte8 = 0, Int16 = 1, Int24 = 2, Int32 = 3, Float32 = 4, Float64 = 5 };

// Sample-rate index -> Hz (index 0..20).
inline constexpr std::array<std::uint32_t, 21> kRates{
    6000, 12000, 24000, 48000, 96000, 192000, 384000, 8000, 16000, 32000, 64000,
    128000, 256000, 512000, 11025, 22050, 44100, 88200, 176400, 352800, 705600};

std::optional<std::uint8_t> rateIndex(std::uint32_t hz);

struct AudioPacket {
    std::string stream;
    std::uint32_t rate = 0;
    std::uint32_t frame = 0;
    std::size_t channels = 0;
    std::size_t samples = 0;        // per channel
    std::vector<float> stereo;      // decoded, interleaved L R (mono is duplicated)
};

struct TextPacket {
    std::string stream;
    std::string text;
};

// Encodes `frames` interleaved stereo floats as 16-bit PCM. frames <= 256.
std::vector<std::uint8_t> encodeAudio(const std::string& stream, std::uint32_t rate, std::uint32_t frame,
                                      const float* stereo, std::size_t frames);
std::vector<std::uint8_t> encodeText(const std::string& stream, std::uint32_t frame, const std::string& text);

// Returns nullopt for anything malformed or unsupported.
std::optional<AudioPacket> decodeAudio(const std::uint8_t* data, std::size_t size);
std::optional<TextPacket> decodeText(const std::uint8_t* data, std::size_t size);
// Sub-protocol of a packet that at least starts with a valid VBAN header.
std::optional<std::uint8_t> protocolOf(const std::uint8_t* data, std::size_t size);

bool validStreamName(const std::string& name);  // 1..16 printable ASCII

}  // namespace spudmix::vban
