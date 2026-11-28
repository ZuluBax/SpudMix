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

// {"low":dB,"mid":dB,"high":dB}, any subset. Returns (field index, value) pairs.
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

constexpr std::array<const char*, 5> kFxNames{"denoise", "gate", "comp", "delay", "reverb"};

std::atomic<float>& fxField(StripFx& fx, std::size_t idx) {
    switch (idx) {
        case 0: return fx.denoise;
        case 1: return fx.gate;
        case 2: return fx.comp;
        case 3: return fx.delay;
        default: return fx.reverb;
    }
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

json CommandHandler::state() const {
    json strips = json::array();
    for (std::size_t s = 0; s < strips_.size(); ++s) {
        json routes = json::object();
        for (std::size_t b = 0; b < buses_.size(); ++b) routes[buses_[b].name] = mixer_.route(s, b);
        json fx = json::object();
        for (std::size_t i = 0; i < kFxNames.size(); ++i) fx[kFxNames[i]] = fxField(mixer_.stripFx(s), i).load();
        strips.push_back({{"name", strips_[s].name},
                          {"eq", eqJson(mixer_.stripFx(s).eq)},
                          {"fx", fx},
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
                         {"eq", eqJson(mixer_.busFx(b).eq)},
                         {"limiter", mixer_.busFx(b).limiter.load()},
                         {"kind", kindName(buses_[b].kind)},
                         {"device", buses_[b].device},
                         {"gain_db", round1(mixer_.busGainDb(b))},
                         {"mute", mixer_.busMuted(b)}});
    }
    return {{"strips", strips}, {"buses", buses}, {"capabilities", {{"denoise", StripFx::denoiseAvailable()}}}};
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
    std::vector<std::pair<int, float>> eqBands;
    std::vector<std::pair<std::size_t, float>> fxValues;
    if (request.contains("eq")) eqBands = parseEq(request["eq"]);
    if (request.contains("fx")) {
        const json& fx = request["fx"];
        if (!fx.is_object()) throw std::invalid_argument("fx must be an object like {\"comp\": 5}");
        for (const auto& [key, value] : fx.items()) {
            std::size_t idx = kFxNames.size();
            for (std::size_t i = 0; i < kFxNames.size(); ++i) if (key == kFxNames[i]) idx = i;
            if (idx == kFxNames.size()) throw std::invalid_argument("unknown effect \"" + key + "\"");
            const float v = requireRange(value, "fx." + key, 0.0F, kKnobMax);
            if (idx == 0 && v > 0.0F && !StripFx::denoiseAvailable()) {
                throw std::invalid_argument("denoiser not available (RNNoise library not installed)");
            }
            fxValues.emplace_back(idx, v);
        }
    }
    if (request.contains("routes")) {
        const json& r = request["routes"];
        if (!r.is_object()) throw std::invalid_argument("routes must be an object like {\"A1\": true}");
        for (const auto& [bus, on] : r.items()) {
            routes.emplace_back(resolve(json(bus), buses_, "bus"), requireBool(on, "route"));
        }
    }
    if (!gain && !mute && !solo && routes.empty() && eqBands.empty() && fxValues.empty()) {
        throw std::invalid_argument("nothing to change");
    }

    applyEq(mixer_.stripFx(s).eq, eqBands);
    for (const auto& [idx, v] : fxValues) fxField(mixer_.stripFx(s), idx).store(v);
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
    std::vector<std::pair<int, float>> eqBands;
    if (request.contains("gain_db")) gain = requireGain(request["gain_db"]);
    if (request.contains("mute")) mute = requireBool(request["mute"], "mute");
    if (request.contains("limiter")) limiter = requireBool(request["limiter"], "limiter");
    if (request.contains("eq")) eqBands = parseEq(request["eq"]);
    if (!gain && !mute && !limiter && eqBands.empty()) throw std::invalid_argument("nothing to change");
    applyEq(mixer_.busFx(b).eq, eqBands);
    if (limiter) mixer_.busFx(b).limiter.store(*limiter);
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
