#include "configuration/Profiles.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <stdexcept>

namespace spudmix {

using nlohmann::json;
namespace fs = std::filesystem;

ProfileManager::ProfileManager(CommandHandler& handler, const SettingsStore& store) : handler_(handler), store_(store) {}

std::string ProfileManager::slug(const std::string& name) {
    if (name.empty() || name.size() > kMaxName) throw std::invalid_argument("profile name must be 1-40 characters");
    std::string s;
    for (unsigned char c : name) {
        if (std::isalnum(c) != 0) s += static_cast<char>(std::tolower(c));
        else if ((c == ' ' || c == '-' || c == '_') && !s.empty() && s.back() != '-') s += '-';
    }
    while (!s.empty() && s.back() == '-') s.pop_back();
    if (s.empty()) throw std::invalid_argument("profile name needs at least one letter or number");
    return "profile-" + s;
}

json ProfileManager::capture() const {
    const json state = handler_.state();
    json strips = json::array();
    for (const json& s : state["strips"]) {
        json entry = {{"name", s["name"]}, {"gain_db", s["gain_db"]}, {"mute", s["mute"]}, {"solo", s["solo"]},
                      {"routes", s["routes"]}, {"eq", s["eq"]}, {"fx", s["fx"]}, {"limiter", s["limiter"]},
                      {"label", s["label"]}, {"hidden", s["hidden"]}};
        // Advanced settings: custom ones are saved, the rest as null ("automatic"),
        // so loading a profile also undoes custom settings it did not have.
        json adv = json::object();
        for (const auto& [effect, params] : s["fx_params"].items()) {
            const bool isCustom = std::find(s["fx_custom"].begin(), s["fx_custom"].end(), effect) != s["fx_custom"].end();
            adv[effect] = isCustom ? params : json(nullptr);
        }
        entry["fx_adv"] = adv;
        if (s["kind"] == "hardware") entry["device"] = s["device"];
        strips.push_back(entry);
    }
    json buses = json::array();
    for (const json& b : state["buses"]) {
        json entry = {{"name", b["name"]}, {"gain_db", b["gain_db"]}, {"mute", b["mute"]}, {"eq", b["eq"]},
                      {"limiter", b["limiter"]}, {"limiter_ceiling", b["limiter_ceiling"]},
                      {"label", b["label"]}, {"hidden", b["hidden"]}};
        if (b["kind"] == "hardware") entry["device"] = b["device"];
        buses.push_back(entry);
    }
    return {{"version", 1}, {"strips", strips}, {"buses", buses}};
}

std::vector<std::string> ProfileManager::apply(const json& profile) {
    std::vector<std::string> problems;
    if (!profile.is_object()) return {"profile is not a JSON object"};
    const json state = handler_.state();
    const bool denoiseOk = state["capabilities"]["denoise"].get<bool>();

    const auto indexOf = [](const json& list, const json& name) -> int {
        for (std::size_t i = 0; i < list.size(); ++i) if (list[i]["name"] == name) return static_cast<int>(i);
        return -1;
    };
    const auto run = [&](const json& req, const std::string& what) {
        const json reply = handler_.handle(req.dump()).reply;
        if (!reply.value("ok", false)) problems.push_back(what + ": " + reply.value("error", std::string("failed")));
    };

    for (const std::string kind : {"strips", "buses"}) {
        const bool isStrip = kind == "strips";
        const json list = profile.value(kind, json::array());
        if (!list.is_array()) { problems.push_back(kind + " is not a list"); continue; }
        for (const json& entry : list) {
            if (!entry.is_object() || !entry.contains("name")) { problems.push_back("entry without a name"); continue; }
            const int idx = indexOf(state[kind], entry["name"]);
            if (idx < 0) { problems.push_back("unknown " + std::string(isStrip ? "strip " : "bus ") + entry["name"].dump()); continue; }
            json req = {{"cmd", isStrip ? "set_strip" : "set_bus"}, {isStrip ? "strip" : "bus", entry["name"]}};
            for (const char* key : {"gain_db", "mute", "solo", "routes", "eq", "fx", "fx_adv", "limiter", "limiter_ceiling",
                                    "label", "hidden"}) {
                if (entry.contains(key)) req[key] = entry[key];
            }
            if (req.contains("fx") && req["fx"].is_object() && !denoiseOk) req["fx"].erase("denoise");
            if (req.size() > 2) run(req, entry["name"].get<std::string>());
            // Devices use the trusted path: a saved device may be unplugged right now
            // and will be connected automatically when it appears.
            if (entry.contains("device") && entry["device"].is_string()) {
                try {
                    if (isStrip) handler_.assignStripDevice(static_cast<std::size_t>(idx), entry["device"]);
                    else handler_.assignBusDevice(static_cast<std::size_t>(idx), entry["device"]);
                } catch (const std::exception& e) {
                    problems.push_back(entry["name"].get<std::string>() + " device: " + e.what());
                }
            }
        }
    }
    return problems;
}

void ProfileManager::restoreSession() {
    const json session = store_.load("session", json());
    if (session.is_null()) {
        lastSaved_ = capture();
        return;
    }
    for (const std::string& p : apply(session)) std::fprintf(stderr, "spudmix: session restore: %s\n", p.c_str());
    lastSaved_ = capture();
}

void ProfileManager::saveSessionIfChanged() {
    const json now = capture();
    if (now == lastSaved_) return;
    try {
        store_.save("session", now);
        lastSaved_ = now;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "spudmix: could not save session: %s\n", e.what());
    }
}

json ProfileManager::listJson() const {
    json list = json::array();
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(store_.directory(), ec)) {
        const std::string file = entry.path().filename().string();
        if (file.rfind("profile-", 0) != 0 || entry.path().extension() != ".json") continue;
        const json p = store_.load(entry.path().stem().string(), json());
        list.push_back(p.value("display_name", entry.path().stem().string().substr(8)));
    }
    std::sort(list.begin(), list.end());
    return list;
}

std::optional<CommandResult> ProfileManager::handle(const std::string& cmd, const json& request) {
    if (cmd == "list_profiles") return CommandResult{{{"ok", true}, {"profiles", listJson()}}, false, std::nullopt, std::nullopt};
    if (cmd != "save_profile" && cmd != "load_profile" && cmd != "delete_profile") return std::nullopt;
    if (!request.contains("name") || !request["name"].is_string()) throw std::invalid_argument("missing \"name\"");
    const std::string name = request["name"];
    const std::string file = slug(name);

    if (cmd == "save_profile") {
        if (listJson().size() >= kMaxProfiles && store_.load(file, json()).is_null()) throw std::invalid_argument("at most 50 profiles");
        json p = capture();
        p["display_name"] = name;
        store_.save(file, p);
        json ev = {{"event", "profiles"}, {"profiles", listJson()}};
        return CommandResult{{{"ok", true}}, false, std::nullopt, ev};
    }
    if (cmd == "load_profile") {
        const json p = store_.load(file, json());
        if (p.is_null()) throw std::invalid_argument("no profile called \"" + name + "\"");
        const auto problems = apply(p);
        json reply = {{"ok", true}};
        if (!problems.empty()) reply["warnings"] = problems;
        return CommandResult{reply, true, std::nullopt, std::nullopt};
    }
    std::error_code ec;
    if (!fs::remove(store_.directory() + "/" + file + ".json", ec) || ec) throw std::invalid_argument("no profile called \"" + name + "\"");
    return CommandResult{{{"ok", true}}, false, std::nullopt, json{{"event", "profiles"}, {"profiles", listJson()}}};
}

}  // namespace spudmix
