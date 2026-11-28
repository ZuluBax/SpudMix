#include "api/CommandHandler.hpp"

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

bool requireBool(const json& value, const char* key) {
    if (!value.is_boolean()) throw std::invalid_argument(std::string(key) + " must be true or false");
    return value.get<bool>();
}

json error(const json& request, const std::string& message) {
    json reply = {{"ok", false}, {"error", message}};
    if (request.is_object() && request.contains("id")) reply["id"] = request["id"];
    return reply;
}
}  // namespace

CommandHandler::CommandHandler(MixerCore& mixer, std::vector<std::string> stripNames,
                               std::vector<std::string> busNames)
    : mixer_(mixer), strips_(std::move(stripNames)), buses_(std::move(busNames)) {
    if (strips_.size() != mixer.stripCount() || buses_.size() != mixer.busCount()) {
        throw std::invalid_argument("CommandHandler: names do not match mixer size");
    }
}

std::size_t CommandHandler::resolve(const json& ref, const std::vector<std::string>& names,
                                    const char* what) const {
    if (ref.is_string()) {
        const auto name = ref.get<std::string>();
        for (std::size_t i = 0; i < names.size(); ++i) {
            if (names[i] == name) return i;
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
        for (std::size_t b = 0; b < buses_.size(); ++b) routes[buses_[b]] = mixer_.route(s, b);
        strips.push_back({{"name", strips_[s]},
                          {"gain_db", round1(mixer_.stripGainDb(s))},
                          {"mute", mixer_.stripMuted(s)},
                          {"solo", mixer_.stripSolo(s)},
                          {"routes", routes}});
    }
    json buses = json::array();
    for (std::size_t b = 0; b < buses_.size(); ++b) {
        buses.push_back({{"name", buses_[b]},
                         {"gain_db", round1(mixer_.busGainDb(b))},
                         {"mute", mixer_.busMuted(b)}});
    }
    return {{"strips", strips}, {"buses", buses}};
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
    if (request.contains("routes")) {
        const json& r = request["routes"];
        if (!r.is_object()) throw std::invalid_argument("routes must be an object like {\"A1\": true}");
        for (const auto& [bus, on] : r.items()) {
            routes.emplace_back(resolve(json(bus), buses_, "bus"), requireBool(on, "route"));
        }
    }
    if (!gain && !mute && !solo && routes.empty()) throw std::invalid_argument("nothing to change");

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
    if (request.contains("gain_db")) gain = requireGain(request["gain_db"]);
    if (request.contains("mute")) mute = requireBool(request["mute"], "mute");
    if (!gain && !mute) throw std::invalid_argument("nothing to change");
    if (gain) mixer_.setBusGainDb(b, *gain);
    if (mute) mixer_.setBusMute(b, *mute);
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
        } else if (cmd == "subscribe") {
            const bool on = !request.contains("meters") || requireBool(request["meters"], "meters");
            result.reply = {{"ok", true}};
            result.subscribeMeters = on;
        } else {
            return {error(request, "unknown cmd \"" + cmd + "\""), false, std::nullopt};
        }
        if (request.contains("id")) result.reply["id"] = request["id"];
        return result;
    } catch (const std::exception& e) {  // validation errors only; never crashes the engine
        return {error(request, e.what()), false, std::nullopt};
    }
}

}  // namespace spudmix
