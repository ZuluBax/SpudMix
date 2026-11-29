// Effect chains for input strips and output buses.
//
// Threads: the control thread (commands) writes settings into atomics; the RT
// thread reads them at the start of each block and only re-designs filters
// when a value changed. All knob -> setting mapping happens on the control
// thread, so the RT thread only ever sees finished settings.
//
// Each strip effect has a simple 0..10 knob (0 = off), like VoiceMeeter, plus
// "advanced" settings (threshold, frequency...). By default the advanced
// settings follow the knob ("auto"). Changing one makes the effect "custom".
// For knob-mapped effects (low cut, gate, comp, de-esser), moving the knob
// again returns to auto. For delay and reverb the knob is only the mix level,
// so their custom character (time, room size) is kept.
//
// Strip chain: low cut -> denoiser -> gate -> 3-band EQ -> compressor ->
//              de-esser -> delay -> reverb -> limiter (last, so nothing after
//              it can push the level over its ceiling)
// Bus chain:   6-band EQ -> (bus fader, in MixerCore) -> limiter
#pragma once

#include "effects/Denoiser.hpp"
#include "effects/Dsp.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <optional>
#include <string_view>

namespace spudmix {

inline constexpr float kEqMinDb = -12.0F;
inline constexpr float kEqMaxDb = 12.0F;
inline constexpr float kKnobMax = 10.0F;
inline constexpr float kLimiterCeilingDb = -1.0F;
// Output (bus) limiter "max level" range: low enough to protect ears from
// sudden loud sounds, and never above 0 dBFS.
inline constexpr float kBusCeilingMinDb = -30.0F;
inline constexpr float kBusCeilingMaxDb = 0.0F;

struct EqSettings {
    std::atomic<float> low{0.0F}, mid{0.0F}, high{0.0F};  // dB
};

// ---- Strip effects -------------------------------------------------------

// Effects with a 0..10 knob, in chain order where it matters.
enum class StripEffect : std::size_t { LowCut, Denoise, Gate, Comp, DeEss, Delay, Reverb, Limiter, Count };
inline constexpr std::size_t kStripEffectCount = static_cast<std::size_t>(StripEffect::Count);
// Protocol names; "limiter" is an on/off switch, not a knob.
inline constexpr std::array<std::string_view, kStripEffectCount> kStripEffectNames{
    "lowcut", "denoise", "gate", "comp", "deess", "delay", "reverb", "limiter"};

// Advanced settings, all in one table so the protocol, profiles and GUI share it.
enum class FxParam : std::size_t {
    LowCutFreq,
    GateThreshold, GateRelease,
    CompThreshold, CompRatio, CompAttack, CompRelease, CompMakeup,
    DeEssFreq, DeEssThreshold,
    DelayTime, DelayFeedback,
    ReverbSize, ReverbDamping,
    LimiterCeiling,
    Count
};
inline constexpr std::size_t kFxParamCount = static_cast<std::size_t>(FxParam::Count);

struct FxParamSpec {
    StripEffect effect;
    std::string_view key;   // protocol name inside the effect, e.g. "threshold"
    std::string_view label; // shown in the GUI
    std::string_view unit;  // "dB", "Hz", "ms", "%", ":1"
    float min, max;
};
inline constexpr std::array<FxParamSpec, kFxParamCount> kFxParamSpecs{{
    {StripEffect::LowCut, "freq", "Cut below", "Hz", 20.0F, 400.0F},
    {StripEffect::Gate, "threshold", "Opens above", "dB", -90.0F, 0.0F},
    {StripEffect::Gate, "release", "Close time", "ms", 10.0F, 1000.0F},
    {StripEffect::Comp, "threshold", "Threshold", "dB", -60.0F, 0.0F},
    {StripEffect::Comp, "ratio", "Ratio", ":1", 1.0F, 20.0F},
    {StripEffect::Comp, "attack", "Attack", "ms", 0.1F, 200.0F},
    {StripEffect::Comp, "release", "Release", "ms", 10.0F, 2000.0F},
    {StripEffect::Comp, "makeup", "Makeup gain", "dB", 0.0F, 24.0F},
    {StripEffect::DeEss, "freq", "Above", "Hz", 2000.0F, 12000.0F},
    {StripEffect::DeEss, "threshold", "Threshold", "dB", -60.0F, 0.0F},
    {StripEffect::Delay, "time", "Echo time", "ms", 20.0F, 500.0F},
    {StripEffect::Delay, "feedback", "Repeats", "%", 0.0F, 90.0F},
    {StripEffect::Reverb, "size", "Room size", "%", 0.0F, 100.0F},
    {StripEffect::Reverb, "damping", "Damping", "%", 0.0F, 100.0F},
    {StripEffect::Limiter, "ceiling", "Ceiling", "dB", -20.0F, 0.0F},
}};

std::optional<StripEffect> stripEffectByName(std::string_view name);
std::optional<FxParam> fxParamByName(StripEffect effect, std::string_view key);
// True if moving the knob returns this effect to automatic settings.
bool knobResetsCustom(StripEffect effect);

class StripFx {
public:
    StripFx();

    EqSettings eq;

    // ---- control thread ----
    // Knob 0..10 (0 = off); the limiter uses 0 = off, 1 = on. Off by default.
    void setKnob(StripEffect effect, float value);
    [[nodiscard]] float knob(StripEffect effect) const;
    // Changes one advanced setting; the effect becomes custom.
    void setParam(FxParam param, float value);
    // Back to the settings that follow the knob.
    void clearCustom(StripEffect effect);
    [[nodiscard]] bool custom(StripEffect effect) const;
    [[nodiscard]] float param(FxParam p) const;

    [[nodiscard]] static bool denoiseAvailable();
    // True if any effect is switched on (otherwise the strip skips all FX work).
    [[nodiscard]] bool active() const;
    void process(float* l, float* r, std::uint32_t n, float sampleRate);  // RT

private:
    void applyAuto(StripEffect effect);
    // Everything the RT thread needs, compared each block to spot changes.
    struct Snapshot {
        std::array<float, kFxParamCount> params{};
        float low = 0, mid = 0, high = 0, rate = 0;
        bool operator==(const Snapshot&) const = default;
    };
    void reconfigure(const Snapshot& s);

    std::array<std::atomic<float>, kStripEffectCount> knobs_{};
    std::array<std::atomic<float>, kFxParamCount> params_{};
    std::array<std::atomic<bool>, kStripEffectCount> custom_{};

    Snapshot applied_{};
    bool configured_ = false;
    std::array<bool, kStripEffectCount> wasOn_{};
    std::array<std::array<dsp::Biquad, 3>, 2> eqFilters_{};
    dsp::LowCut lowCutFx_;
    dsp::Denoiser denoiseL_, denoiseR_;
    dsp::Gate gateFx_;
    dsp::Compressor compFx_;
    dsp::DeEsser deEssFx_;
    dsp::Delay delayFx_;
    dsp::Reverb reverbFx_;
    dsp::Limiter limiterFx_;
};

// ---- Bus effects ---------------------------------------------------------

// One band of the 6-band bus EQ (VoiceMeeter Potato style).
enum class EqBandType : int { Peak, LowShelf, HighShelf, LowCut, HighCut, Count };
inline constexpr std::array<std::string_view, static_cast<std::size_t>(EqBandType::Count)> kEqBandTypeNames{
    "peak", "low_shelf", "high_shelf", "low_cut", "high_cut"};
std::optional<EqBandType> eqBandTypeByName(std::string_view name);

inline constexpr std::size_t kBusEqBands = 6;
inline constexpr float kEqMinHz = 20.0F, kEqMaxHz = 20000.0F;
inline constexpr float kEqMinQ = 0.3F, kEqMaxQ = 10.0F;

struct EqBandDefaults { EqBandType type; float freq, q; };
inline constexpr std::array<EqBandDefaults, kBusEqBands> kBusEqDefaults{{
    {EqBandType::LowShelf, 80.0F, 0.707F},
    {EqBandType::Peak, 200.0F, 1.0F},
    {EqBandType::Peak, 500.0F, 1.0F},
    {EqBandType::Peak, 1200.0F, 1.0F},
    {EqBandType::Peak, 3000.0F, 1.0F},
    {EqBandType::HighShelf, 8000.0F, 0.707F},
}};

struct EqBand {
    std::atomic<int> type{0};
    std::atomic<float> freq{1000.0F}, gain{0.0F}, q{1.0F};
    // Cut filters always do something; boost/cut bands only when gain != 0.
    [[nodiscard]] bool active() const;
};

class BusFx {
public:
    BusFx();

    std::array<EqBand, kBusEqBands> eq;
    std::atomic<bool> limiter{true};  // on by default: protects ears and speakers
    std::atomic<float> limiterCeiling{kLimiterCeilingDb};  // dB; nothing gets louder than this

    [[nodiscard]] bool eqActive() const;
    void processEq(float* l, float* r, std::uint32_t n, float sampleRate);       // RT
    void processLimiter(float* l, float* r, std::uint32_t n, float sampleRate);  // RT

private:
    std::array<float, kBusEqBands * 4 + 1> applied_{};  // type, freq, gain, q per band + rate
    std::array<std::array<dsp::Biquad, kBusEqBands>, 2> eqFilters_{};
    std::array<bool, kBusEqBands> bandOn_{};
    dsp::Limiter limiterFx_;
    float limiterRate_ = 0.0F;
    float limiterAppliedCeiling_ = 1.0F;  // impossible value: configure on first use
};

// Shared 3-band EQ design for the strips.
void designEq(std::array<std::array<dsp::Biquad, 3>, 2>& filters, float low, float mid, float high,
              float sampleRate);

}  // namespace spudmix
