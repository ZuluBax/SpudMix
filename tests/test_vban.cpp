// Unit tests for the SPSC ring and the VBAN packet codec.
#include "network/SpscRing.hpp"
#include "network/VbanPacket.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {
int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                 \
        }                                                               \
    } while (0)

using namespace spudmix;

void testRing() {
    SpscRing ring(8);
    const float in[10] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
    CHECK(ring.write(in, 10) == 8);  // full: extra dropped
    float out[8] = {};
    CHECK(ring.read(out, 3) == 3 && out[0] == 1 && out[2] == 3);
    CHECK(ring.write(in, 3) == 3);    // wraps around
    CHECK(ring.available() == 8);
    ring.skip(2);
    CHECK(ring.read(out, 8) == 6 && out[0] == 6 && out[3] == 1 && out[5] == 3);
    CHECK(ring.read(out, 1) == 0);
}

void testAudioRoundTrip() {
    std::vector<float> stereo(512);
    for (std::size_t i = 0; i < 256; ++i) {
        stereo[i * 2] = 0.5F * std::sin(static_cast<float>(i) * 0.1F);
        stereo[i * 2 + 1] = -0.25F;
    }
    const auto pkt = vban::encodeAudio("Stream1", 48000, 42, stereo.data(), 256);
    CHECK(pkt.size() == 28 + 256 * 2 * 2);
    CHECK(std::memcmp(pkt.data(), "VBAN", 4) == 0 && pkt[4] == 3 && pkt[5] == 255 && pkt[6] == 1 && pkt[7] == 1);
    const auto p = vban::decodeAudio(pkt.data(), pkt.size());
    CHECK(p.has_value());
    if (p) {
        CHECK(p->stream == "Stream1" && p->rate == 48000 && p->frame == 42 && p->samples == 256 && p->channels == 2);
        float maxErr = 0;
        for (std::size_t i = 0; i < 512; ++i) maxErr = std::max(maxErr, std::fabs(p->stereo[i] - stereo[i]));
        CHECK(maxErr < 1.0F / 16000.0F);  // 16-bit precision
    }
    CHECK(vban::encodeAudio("x", 48000, 0, std::vector<float>(1024, 2.0F).data(), 400).size() == 28 + 256 * 4);  // capped + clipped
}

std::vector<std::uint8_t> header(std::uint8_t sr, std::uint8_t nbs, std::uint8_t nbc, std::uint8_t bit) {
    std::vector<std::uint8_t> h(28, 0);
    std::memcpy(h.data(), "VBAN", 4);
    h[4] = sr; h[5] = nbs; h[6] = nbc; h[7] = bit;
    std::memcpy(h.data() + 8, "Mic", 3);
    return h;
}

void testOtherFormatsAndMono() {
    auto h = header(3, 1, 0, 2);  // 2 samples, mono, INT24
    const std::uint8_t body[] = {0x00, 0x00, 0x40, 0x00, 0x00, 0xC0};  // +0.5, -0.5
    h.insert(h.end(), body, body + 6);
    auto p = vban::decodeAudio(h.data(), h.size());
    CHECK(p && p->samples == 2 && std::fabs(p->stereo[0] - 0.5F) < 1e-6F && p->stereo[1] == p->stereo[0] &&
          std::fabs(p->stereo[2] + 0.5F) < 1e-6F);
    auto f = header(16, 0, 1, 4);  // 44.1 kHz, 1 sample, stereo, FLOAT32
    const float v[2] = {0.25F, NAN};
    const auto* b = reinterpret_cast<const std::uint8_t*>(v);
    f.insert(f.end(), b, b + 8);
    p = vban::decodeAudio(f.data(), f.size());
    CHECK(p && p->rate == 44100 && p->stereo[0] == 0.25F && p->stereo[1] == 0.0F);  // NaN neutralised
}

void testRejectsMalformed() {
    auto good = vban::encodeAudio("S", 48000, 0, std::vector<float>(4, 0.1F).data(), 2);
    CHECK(vban::decodeAudio(good.data(), good.size()).has_value());
    auto shortPkt = good; shortPkt.pop_back();
    CHECK(!vban::decodeAudio(shortPkt.data(), shortPkt.size()));        // size mismatch
    auto magic = good; magic[0] = 'X';
    CHECK(!vban::decodeAudio(magic.data(), magic.size()));              // not VBAN
    auto codec = good; codec[7] |= 0x10;
    CHECK(!vban::decodeAudio(codec.data(), codec.size()));              // compressed codec
    auto rate = good; rate[4] = 25;
    CHECK(!vban::decodeAudio(rate.data(), rate.size()));                // undefined sample rate
    auto byte8 = good; byte8[7] = 0;
    CHECK(!vban::decodeAudio(byte8.data(), byte8.size()));              // unsupported data type
    CHECK(!vban::decodeAudio(good.data(), 10));                         // truncated header
    CHECK(!vban::decodeAudio(nullptr, 0));
    std::vector<std::uint8_t> huge(2000, 0);
    std::memcpy(huge.data(), "VBAN", 4);
    CHECK(!vban::decodeAudio(huge.data(), huge.size()));                // over the 1464-byte maximum
    auto text = vban::encodeText("Command1", 7, "Strip[0].Mute = 1;");
    CHECK(!vban::decodeAudio(text.data(), text.size()));                // text is not audio
}

void testText() {
    const auto pkt = vban::encodeText("Command1", 7, "Strip[0].Mute = 1;");
    CHECK(pkt[4] == 0x52 && pkt[7] == 0x10);  // the header VoiceMeeter uses for commands
    const auto t = vban::decodeText(pkt.data(), pkt.size());
    CHECK(t && t->stream == "Command1" && t->text == "Strip[0].Mute = 1;");
    CHECK(vban::validStreamName("Stream1") && !vban::validStreamName("") &&
          !vban::validStreamName("seventeen-chars!!") && !vban::validStreamName("bad\nname"));
}
}  // namespace

int main() {
    testRing();
    testAudioRoundTrip();
    testOtherFormatsAndMono();
    testRejectsMalformed();
    testText();
    if (failures == 0) std::puts("All VBAN tests passed.");
    return failures == 0 ? 0 : 1;
}
