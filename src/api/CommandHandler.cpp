#include "api/CommandHandler.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace spudmix {

using nlohmann::json;

namespace {
float round1(float v) { return std::round(v * 10.0F) / 10.0F; }

float requireGain(const json& value) {
    if (!value.is_number()) throw std::invalid_argument("gain_db must be a number");
    const double db = value.get<double>();
    if (!std::isfinite(db) || db < kFaderMinDb || db > kFaderMaxDb) {
        throw std::invalid_argument("gain_db must be between -60 and 12");
    }
    return static_cast<float>(db);
}

float requireRange(const json& value, const std::string& key, float lo, float hi) {
    if (!value.is_number()) throw std::invalid_argument(key + " must be a number");
    const double v = value.get<double>();
    if (!std::isfinite(v) || v < lo || v > hi) {
        throw std::invalid_argument(key + " must be between " + std::to_string(static_cast<int>(lo)) +
                                    " and " + std::to_string(static_cast<int>(hi)));
    }
    return static_cast<float>(v);
}

// Two decimals in replies, so 0.3 is not sent as 0.30000001192092896.
double round2(float v) { return std::round(static_cast<double>(v) * 100.0) / 100.0; }

// Strip EQ: {"low":dB,"mid":dB,"high":dB}, any subset. Returns (field index, value) pairs.
std::vector<std::pair<int, float>> parseEq(const json& eq) {
    if (!eq.is_object()) throw std::invalid_argument("eq must be an object like {\"low\": 3}");
    std::vector<std::pair<int, float>> out;
    for (const auto& [key, value] : eq.items()) {
        const int idx = key == "low" ? 0 : key == "mid" ? 1 : key == "high" ? 2 : -1;
        if (idx < 0) throw std::invalid_argument("eq bands are low, mid and high");
        out.emplace_back(idx, requireRange(value, "eq." + key, kEqMinDb, kEqMaxDb));
    }
    return out;
}

void applyEq(EqSettings& eq, const std::vector<std::pair<int, float>>& bands) {
    for (const auto& [idx, v] : bands) (idx == 0 ? eq.low : idx == 1 ? eq.mid : eq.high).store(v);
}

json eqJson(const EqSettings& eq) {
    return {{"low", eq.low.load()}, {"mid", eq.mid.load()}, {"high", eq.high.load()}};
}

// Bus 6-band EQ: {"1": {"type":"peak","freq":200,"gain":3,"q":1}, ...}, any subset of
// bands and fields. The old 3-band names still work: low -> band 1, mid -> 4, high -> 6.
struct BandChange {
    std::size_t band;
    std::optional<EqBandType> type;
    std::optional<float> freq, gain, q;
};

std::vector<BandChange> parseBusEq(const json& eq) {
    if (!eq.is_object()) throw std::invalid_argument("eq must be an object like {\"1\": {\"gain\": 3}}");
    std::vector<BandChange> out;
    for (const auto& [key, value] : eq.items()) {
        if (key == "low" || key == "mid" || key == "high") {
            const std::size_t band = key == "low" ? 0 : key == "mid" ? 3 : 5;
            out.push_back({band, std::nullopt, std::nullopt, requireRange(value, "eq." + key, kEqMinDb, kEqMaxDb),
                           std::nullopt});
            continue;
        }
        if (key.size() != 1 || key[0] < '1' || key[0] > '6') {
            throw std::invalid_argument("eq bands are \"1\" to \"6\"");
        }
        if (!value.is_object()) throw std::invalid_argument("eq." + key + " must be an object like {\"gain\": 3}");
        BandChange c{static_cast<std::size_t>(key[0] - '1'), {}, {}, {}, {}};
        for (const auto& [field, v] : value.items()) {
            const std::string name = "eq." + key + "." + field;
            if (field == "type") {
                if (!v.is_string() || !eqBandTypeByName(v.get<std::string>())) {
                    throw std::invalid_argument(name + " must be peak, low_shelf, high_shelf, low_cut or high_cut");
                }
                c.type = eqBandTypeByName(v.get<std::string>());
            } else if (field == "freq") {
                c.freq = requireRange(v, name, kEqMinHz, kEqMaxHz);
            } else if (field == "gain") {
                c.gain = requireRange(v, name, kEqMinDb, kEqMaxDb);
            } else if (field == "q") {
                c.q = requireRange(v, name, kEqMinQ, kEqMaxQ);
            } else {
                throw std::invalid_argument("unknown setting \"" + name + "\" (type, freq, gain, q)");
            }
        }
        out.push_back(c);
    }
    return out;
}

void applyBusEq(BusFx& fx, const std::vector<BandChange>& changes) {
    for (const BandChange& c : changes) {
        EqBand& band = fx.eq[c.band];
        if (c.type) band.type.store(static_cast<int>(*c.type));
        if (c.freq) band.freq.store(*c.freq);
        if (c.gain) band.gain.store(*c.gain);
        if (c.q) band.q.store(*c.q);
    }
}

json busEqJson(const BusFx& fx) {
    json out = json::object();
    for (std::size_t b = 0; b < kBusEqBands; ++b) {
        const EqBand& band = fx.eq[b];
        out[std::to_string(b + 1)] = {{"type", kEqBandTypeNames[static_cast<std::size_t>(band.type.load())]},
                                      {"freq", round2(band.freq.load())},
                                      {"gain", round2(band.gain.load())},
                                      {"q", round2(band.q.load())}};
    }
    return out;
}

// Knob effects in the "fx" object (the limiter is a separate on/off field).
bool isKnobEffect(StripEffect e) { return e != StripEffect::Limiter; }

// Advanced settings: {"comp": {"threshold": -20}, "gate": null}. null = back to automatic.
struct AdvChange {
    StripEffect effect;
    bool clear = false;
    std::vector<std::pair<FxParam, float>> params;
};

std::vector<AdvChange> parseFxAdv(const json& adv) {
    if (!adv.is_object()) throw std::invalid_argument("fx_adv must be an object like {\"comp\": {\"ratio\": 4}}");
    std::vector<AdvChange> out;
    for (const auto& [name, value] : adv.items()) {
        const auto effect = stripEffectByName(name);
        if (!effect) throw std::invalid_argument("unknown effect \"" + name + "\"");
        if (*effect == StripEffect::Denoise) throw std::invalid_argument("denoise has no advanced settings");
        AdvChange c{*effect, value.is_null(), {}};
        if (!c.clear) {
            if (!value.is_object() || value.empty()) {
                throw std::invalid_argument("fx_adv." + name + " must be null or an object of settings");
            }
            for (const auto& [key, v] : value.items()) {
                const auto p = fxParamByName(*effect, key);
                if (!p) throw std::invalid_argument("unknown setting \"fx_adv." + name + "." + key + "\"");
                const FxParamSpec& spec = kFxParamSpecs[static_cast<std::size_t>(*p)];
                c.params.emplace_back(*p, requireRange(v, "fx_adv." + name + "." + key, spec.min, spec.max));
            }
        }
        out.push_back(std::move(c));
    }
    return out;
}

// A strip/bus name the user typed: trimmed, at most 32 bytes, no control characters.
std::string requireLabel(const json& value) {
    if (!value.is_string()) throw std::invalid_argument("label must be text");
    std::string s = value.get<std::string>();
    const auto b = s.find_first_not_of(' ');
    const auto e = s.find_last_not_of(' ');
    s = b == std::string::npos ? "" : s.substr(b, e - b + 1);
    if (s.size() > 32) throw std::invalid_argument("label is too long (32 characters at most)");
    for (unsigned char c : s) {
        if (c < 0x20 || c == 0x7f) throw std::invalid_argument("label cannot contain control characters");
    }
    return s;
}

bool requireBool(const json& value, const char* key) {
    if (!value.is_boolean()) throw std::invalid_argument(std::string(key) + " must be true or false");
    return value.get<bool>();
}

const char* kindName(ChannelKind kind) { return kind == ChannelKind::Hardware ? "hardware" : "virtual"; }

bool isOwnNode(const std::string& device) { return device.rfind(kOwnNodePrefix, 0) == 0; }

json deviceArray(const std::vector<DeviceInfo>& devices) {
    json out = json::array();
    for (const DeviceInfo& d : devices) out.push_back({{"name", d.name}, {"description", d.description}});
    return out;
}

json error(const json& request, const std::string& message) {
    json reply = {{"ok", false}, {"error", message}};
    if (request.is_object() && request.contains("id")) reply["id"] = request["id"];
    return reply;
}
}  // namespace

CommandHandler::CommandHandler(MixerCore& mixer, std::vector<Channel> strips,
                               std::vector<Channel> buses, DeviceRouter* router)
    : mixer_(mixer), strips_(std::move(strips)), buses_(std::move(buses)), router_(router) {
    if (strips_.size() != mixer.stripCount() || buses_.size() != mixer.busCount()) {
        throw std::invalid_argument("CommandHandler: names do not match mixer size");
    }
}

std::size_t CommandHandler::resolve(const json& ref, const std::vector<Channel>& names,
                                    const char* what) const {
    if (ref.is_string()) {
        const auto name = ref.get<std::string>();
        for (std::size_t i = 0; i < names.size(); ++i) {
            if (names[i].name == name) return i;
        }
        throw std::invalid_argument(std::string("unknown ") + what + " \"" + name + "\"");
    }
    if (ref.is_number_unsigned() && ref.get<std::size_t>() < names.size()) return ref.get<std::size_t>();
    throw std::invalid_argument(std::string(what) + " must be a name or index 0.." +
                                std::to_string(names.size() - 1));
}

// What the effects can do, so the GUI builds its controls from the engine's own limits.
json CommandHandler::capabilities() {
    static const json caps = [] {
        json params = json::object();
        for (std::size_t i = 0; i < kFxParamSpecs.size(); ++i) {
            const FxParamSpec& spec = kFxParamSpecs[i];
            // "order": JSON objects come out alphabetically, so the GUI sorts by this.
            params[std::string(kStripEffectNames[static_cast<std::size_t>(spec.effect)])][std::string(spec.key)] = {
                {"label", spec.label}, {"unit", spec.unit}, {"min", round2(spec.min)}, {"max", round2(spec.max)},
                {"order", i}};
        }
        json types = json::array();
        for (auto t : kEqBandTypeNames) types.push_back(t);
        return json{{"fx_params", params},
                    {"eq_types", types},
                    {"eq_freq", {round2(kEqMinHz), round2(kEqMaxHz)}},
                    {"eq_q", {round2(kEqMinQ), round2(kEqMaxQ)}},
                    {"eq_gain", {round2(kEqMinDb), round2(kEqMaxDb)}},
                    {"bus_ceiling", {round2(kBusCeilingMinDb), round2(kBusCeilingMaxDb)}}};
    }();
    json out = caps;
    out["denoise"] = StripFx::denoiseAvailable();
    return out;
}

json CommandHandler::state() const {
    json strips = json::array();
    for (std::size_t s = 0; s < strips_.size(); ++s) {
        json routes = json::object();
        for (std::size_t b = 0; b < buses_.size(); ++b) routes[buses_[b].name] = mixer_.route(s, b);
        const StripFx& sfx = mixer_.stripFx(s);
        json fx = json::object();
        json params = json::object();
        json custom = json::array();
        for (std::size_t e = 0; e < kStripEffectCount; ++e) {
            const auto effect = static_cast<StripEffect>(e);
            const std::string name(kStripEffectNames[e]);
            if (isKnobEffect(effect)) fx[name] = round2(sfx.knob(effect));
            if (sfx.custom(effect)) custom.push_back(name);
        }
        for (std::size_t p = 0; p < kFxParamCount; ++p) {
            const FxParamSpec& spec = kFxParamSpecs[p];
            params[std::string(kStripEffectNames[static_cast<std::size_t>(spec.effect)])][std::string(spec.key)] =
                round2(sfx.param(static_cast<FxParam>(p)));
        }
        strips.push_back({{"name", strips_[s].name},
                          {"label", strips_[s].label},
                          {"hidden", strips_[s].hidden},
                          {"eq", eqJson(sfx.eq)},
                          {"fx", fx},
                          {"fx_params", params},
                          {"fx_custom", custom},
                          {"limiter", sfx.knob(StripEffect::Limiter) > 0.0F},
                          {"kind", kindName(strips_[s].kind)},
                          {"device", strips_[s].device},
                          {"gain_db", round1(mixer_.stripGainDb(s))},
                          {"mute", mixer_.stripMuted(s)},
                          {"solo", mixer_.stripSolo(s)},
                          {"routes", routes}});
    }
    json buses = json::array();
    for (std::size_t b = 0; b < buses_.size(); ++b) {
        buses.push_back({{"name", buses_[b].name},
                         {"label", buses_[b].label},
                         {"hidden", buses_[b].hidden},
                         {"eq", busEqJson(mixer_.busFx(b))},
                         {"limiter", mixer_.busFx(b).limiter.load()},
                         {"limiter_ceiling", round2(mixer_.busFx(b).limiterCeiling.load())},
                         {"kind", kindName(buses_[b].kind)},
                         {"device", buses_[b].device},
                         {"gain_db", round1(mixer_.busGainDb(b))},
                         {"mute", mixer_.busMuted(b)}});
    }
    return {{"strips", strips}, {"buses", buses}, {"capabilities", capabilities()}};
}

json CommandHandler::takeMeters() {
    const auto pair = [](float l, float r) { return json::array({round1(linearToDb(l)), round1(linearToDb(r))}); };
    json strips = json::array();
    for (std::size_t s = 0; s < strips_.size(); ++s) {
        strips.push_back(pair(mixer_.takeStripPeak(s, 0), mixer_.takeStripPeak(s, 1)));
    }
    json buses = json::array();
    for (std::size_t b = 0; b < buses_.size(); ++b) {
        buses.push_back(pair(mixer_.takeBusPeak(b, 0), mixer_.takeBusPeak(b, 1)));
    }
    return {{"event", "meters"}, {"strips", strips}, {"buses", buses}};
}

// All fields are validated BEFORE anything is applied, so a bad request
// never leaves the mixer half-changed.
CommandResult CommandHandler::setStrip(const json& request) {
    if (!request.contains("strip")) throw std::invalid_argument("missing \"strip\"");
    const std::size_t s = resolve(request["strip"], strips_, "strip");

    std::optional<float> gain;
    std::optional<bool> mute;
    std::optional<bool> solo;
    std::vector<std::pair<std::size_t, bool>> routes;
    if (request.contains("gain_db")) gain = requireGain(request["gain_db"]);
    if (request.contains("mute")) mute = requireBool(request["mute"], "mute");
    if (request.contains("solo")) solo = requireBool(request["solo"], "solo");
    std::optional<bool> limiter;
    std::optional<std::string> label;
    std::optional<bool> hidden;
    if (request.contains("label")) label = requireLabel(request["label"]);
    if (request.contains("hidden")) hidden = requireBool(request["hidden"], "hidden");
    std::vector<std::pair<int, float>> eqBands;
    std::vector<std::pair<StripEffect, float>> fxValues;
    std::vector<AdvChange> advanced;
    if (request.contains("limiter")) limiter = requireBool(request["limiter"], "limiter");
    if (request.contains("eq")) eqBands = parseEq(request["eq"]);
    if (request.contains("fx")) {
        const json& fx = request["fx"];
        if (!fx.is_object()) throw std::invalid_argument("fx must be an object like {\"comp\": 5}");
        for (const auto& [key, value] : fx.items()) {
            const auto effect = stripEffectByName(key);
            if (!effect || !isKnobEffect(*effect)) throw std::invalid_argument("unknown effect \"" + key + "\"");
            const float v = requireRange(value, "fx." + key, 0.0F, kKnobMax);
            if (*effect == StripEffect::Denoise && v > 0.0F && !StripFx::denoiseAvailable()) {
                throw std::invalid_argument("denoiser not available (RNNoise library not installed)");
            }
            fxValues.emplace_back(*effect, v);
        }
    }
    if (request.contains("fx_adv")) advanced = parseFxAdv(request["fx_adv"]);
    if (request.contains("routes")) {
        const json& r = request["routes"];
        if (!r.is_object()) throw std::invalid_argument("routes must be an object like {\"A1\": true}");
        for (const auto& [bus, on] : r.items()) {
            routes.emplace_back(resolve(json(bus), buses_, "bus"), requireBool(on, "route"));
        }
    }
    if (!gain && !mute && !solo && !limiter && !label && !hidden && routes.empty() && eqBands.empty() &&
        fxValues.empty() && advanced.empty()) {
        throw std::invalid_argument("nothing to change");
    }
    if (label) strips_[s].label = *label;
    if (hidden) strips_[s].hidden = *hidden;

    StripFx& sfx = mixer_.stripFx(s);
    applyEq(sfx.eq, eqBands);
    // Knobs first, then advanced settings, so one request can set both (profiles do).
    for (const auto& [effect, v] : fxValues) sfx.setKnob(effect, v);
    if (limiter) sfx.setKnob(StripEffect::Limiter, *limiter ? 1.0F : 0.0F);
    for (const AdvChange& c : advanced) {
        if (c.clear) sfx.clearCustom(c.effect);
        for (const auto& [p, v] : c.params) sfx.setParam(p, v);
    }
    if (gain) mixer_.setStripGainDb(s, *gain);
    if (mute) mixer_.setStripMute(s, *mute);
    if (solo) mixer_.setStripSolo(s, *solo);
    for (const auto& [b, on] : routes) mixer_.setRoute(s, b, on);
    return {{{"ok", true}}, true, std::nullopt};
}

CommandResult CommandHandler::setBus(const json& request) {
    if (!request.contains("bus")) throw std::invalid_argument("missing \"bus\"");
    const std::size_t b = resolve(request["bus"], buses_, "bus");
    std::optional<float> gain;
    std::optional<bool> mute;
    std::optional<bool> limiter;
    std::vector<BandChange> eqBands;
    if (request.contains("gain_db")) gain = requireGain(request["gain_db"]);
    if (request.contains("mute")) mute = requireBool(request["mute"], "mute");
    if (request.contains("limiter")) limiter = requireBool(request["limiter"], "limiter");
    std::optional<float> ceiling;
    if (request.contains("limiter_ceiling")) {
        ceiling = requireRange(request["limiter_ceiling"], "limiter_ceiling", kBusCeilingMinDb, kBusCeilingMaxDb);
    }
    if (request.contains("eq")) eqBands = parseBusEq(request["eq"]);
    std::optional<std::string> label;
    std::optional<bool> hidden;
    if (request.contains("label")) label = requireLabel(request["label"]);
    if (request.contains("hidden")) hidden = requireBool(request["hidden"], "hidden");
    if (!gain && !mute && !limiter && !ceiling && !label && !hidden && eqBands.empty()) {
        throw std::invalid_argument("nothing to change");
    }
    if (label) buses_[b].label = *label;
    if (hidden) buses_[b].hidden = *hidden;
    applyBusEq(mixer_.busFx(b), eqBands);
    if (limiter) mixer_.busFx(b).limiter.store(*limiter);
    if (ceiling) mixer_.busFx(b).limiterCeiling.store(*ceiling);
    if (gain) mixer_.setBusGainDb(b, *gain);
    if (mute) mixer_.setBusMute(b, *mute);
    return {{{"ok", true}}, true, std::nullopt};
}

json CommandHandler::devicesJson() const {
    if (router_ == nullptr) return {{"inputs", json::array()}, {"outputs", json::array()}};
    const DeviceLists lists = router_->devices();
    return {{"inputs", deviceArray(lists.inputs)}, {"outputs", deviceArray(lists.outputs)}};
}

void CommandHandler::assignStripDevice(std::size_t strip, const std::string& device) {
    Channel& ch = strips_.at(strip);
    if (ch.kind != ChannelKind::Hardware || isOwnNode(device)) {
        throw std::invalid_argument("cannot assign " + device + " to " + ch.name);
    }
    if (router_ != nullptr) router_->assignStrip(strip, device);
    ch.device = device;
}

void CommandHandler::assignBusDevice(std::size_t bus, const std::string& device) {
    Channel& ch = buses_.at(bus);
    if (ch.kind != ChannelKind::Hardware || isOwnNode(device)) {
        throw std::invalid_argument("cannot assign " + device + " to " + ch.name);
    }
    if (router_ != nullptr) router_->assignBus(bus, device);
    ch.device = device;
}

CommandResult CommandHandler::setDevice(const json& request) {
    if (router_ == nullptr) throw std::invalid_argument("device routing is not available");
    const bool isStrip = request.contains("strip");
    if (isStrip == request.contains("bus")) throw std::invalid_argument("give exactly one of \"strip\" or \"bus\"");
    if (!request.contains("device") || !request["device"].is_string()) {
        throw std::invalid_argument("device must be a device name (or \"\" to disconnect)");
    }
    const auto device = request["device"].get<std::string>();
    const std::size_t index = isStrip ? resolve(request["strip"], strips_, "strip")
                                      : resolve(request["bus"], buses_, "bus");
    const Channel& ch = isStrip ? strips_[index] : buses_[index];
    if (ch.kind != ChannelKind::Hardware) {
        throw std::invalid_argument(ch.name + " is virtual; its device is fixed");
    }
    if (isOwnNode(device)) {
        throw std::invalid_argument("cannot use a SpudMix device here (it would create a feedback loop)");
    }
    if (!device.empty()) {
        const DeviceLists lists = router_->devices();
        const auto& allowed = isStrip ? lists.inputs : lists.outputs;
        const bool found = std::any_of(allowed.begin(), allowed.end(),
                                       [&](const DeviceInfo& d) { return d.name == device; });
        if (!found) {
            throw std::invalid_argument(std::string("unknown ") + (isStrip ? "input" : "output") +
                                        " device \"" + device + "\"");
        }
    }
    if (isStrip) {
        assignStripDevice(index, device);
    } else {
        assignBusDevice(index, device);
    }
    return {{{"ok", true}}, true, std::nullopt};
}

CommandResult CommandHandler::handle(std::string_view line) {
    json request = json::parse(line.begin(), line.end(), nullptr, /*allow_exceptions=*/false);
    if (request.is_discarded() || !request.is_object()) {
        return {error(json(), "request must be a JSON object"), false, std::nullopt};
    }
    if (!request.contains("cmd") || !request["cmd"].is_string()) {
        return {error(request, "missing \"cmd\""), false, std::nullopt};
    }
    const auto cmd = request["cmd"].get<std::string>();
    try {
        CommandResult result;
        if (cmd == "get_state") {
            result.reply = {{"ok", true}, {"state", state()}};
        } else if (cmd == "set_strip") {
            result = setStrip(request);
        } else if (cmd == "set_bus") {
            result = setBus(request);
        } else if (cmd == "set_device") {
            result = setDevice(request);
        } else if (cmd == "list_devices") {
            result.reply = {{"ok", true}, {"devices", devicesJson()}};
        } else if (cmd == "subscribe") {
            const bool on = !request.contains("meters") || requireBool(request["meters"], "meters");
            result.reply = {{"ok", true}};
            result.subscribeMeters = on;
        } else {
            std::optional<CommandResult> extra;
            for (CommandExtension* ext : extensions_) {
                extra = ext->handle(cmd, request);
                if (extra) break;
            }
            if (!extra) return {error(request, "unknown cmd \"" + cmd + "\""), false, std::nullopt};
            result = std::move(*extra);
        }
        if (request.contains("id")) result.reply["id"] = request["id"];
        return result;
    } catch (const std::exception& e) {  // validation errors only; never crashes the engine
        return {error(request, e.what()), false, std::nullopt};
    }
}

}  // namespace spudmix
