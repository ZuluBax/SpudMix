#include "macros/Macros.hpp"

#include <cstdio>
#include <stdexcept>

namespace spudmix {

using nlohmann::json;

namespace {
std::string requireString(const json& obj, const char* key, std::size_t maxLen, bool required) {
    if (!obj.contains(key)) {
        if (required) throw std::invalid_argument(std::string("missing \"") + key + "\"");
        return "";
    }
    if (!obj[key].is_string()) throw std::invalid_argument(std::string(key) + " must be text");
    auto s = obj[key].get<std::string>();
    if (s.size() > maxLen) throw std::invalid_argument(std::string(key) + " is too long");
    return s;
}

}  // namespace

MacroManager::MacroManager(ScriptRunner& script, const SettingsStore& store) : script_(script), store_(store) {
    const json saved = store_.load("macros", json::array());
    if (!saved.is_array()) return;
    for (const json& m : saved) {
        try {
            Macro macro;
            macro.id = requireString(m, "id", 32, true);
            macro.label = requireString(m, "label", kMaxLabel, true);
            macro.toggle = m.value("mode", std::string("push")) == "toggle";
            macro.on = requireString(m, "on", kMaxScript, false);
            macro.off = requireString(m, "off", kMaxScript, false);
            macros_.push_back(macro);
            if (macro.id.rfind("m", 0) == 0) {
                nextId_ = std::max(nextId_, static_cast<unsigned>(std::strtoul(macro.id.c_str() + 1, nullptr, 10)) + 1);
            }
        } catch (const std::exception& e) {
            std::fprintf(stderr, "spudmix: skipping a saved macro: %s\n", e.what());
        }
        if (macros_.size() >= kMaxMacros) break;
    }
}

json MacroManager::listJson() const {
    json list = json::array();
    for (const Macro& m : macros_) {
        list.push_back({{"id", m.id}, {"label", m.label}, {"mode", m.toggle ? "toggle" : "push"},
                        {"on", m.on}, {"off", m.off}, {"active", m.active}});
    }
    return list;
}

void MacroManager::persist() const {
    json list = listJson();
    for (json& m : list) m.erase("active");
    store_.save("macros", list);
}

Macro* MacroManager::find(const std::string& id) {
    for (Macro& m : macros_) if (m.id == id) return &m;
    return nullptr;
}

ScriptResult MacroManager::trigger(const std::string& id, bool pressed) {
    Macro* m = find(id);
    if (m == nullptr) return {false, {"unknown macro \"" + id + "\""}, false};
    if (m->toggle) {
        if (!pressed) return {};  // toggles act on press only
        m->active = !m->active;
        return script_.run(m->active ? m->on : m->off);
    }
    m->active = pressed;
    return script_.run(pressed ? m->on : m->off);
}

CommandResult MacroManager::save(const json& request) {
    if (!request.contains("macro") || !request["macro"].is_object()) throw std::invalid_argument("missing \"macro\"");
    const json& in = request["macro"];
    Macro m;
    m.id = requireString(in, "id", 32, false);
    m.label = requireString(in, "label", kMaxLabel, true);
    if (m.label.empty()) throw std::invalid_argument("label must not be empty");
    const std::string mode = requireString(in, "mode", 16, false);
    if (!mode.empty() && mode != "push" && mode != "toggle") throw std::invalid_argument("mode must be push or toggle");
    m.toggle = mode == "toggle";
    m.on = requireString(in, "on", kMaxScript, false);
    m.off = requireString(in, "off", kMaxScript, false);
    for (const std::string* text : {&m.on, &m.off}) {
        const auto errors = script_.validate(*text);
        if (!errors.empty()) throw std::invalid_argument("script error: " + errors.front());
    }

    if (Macro* existing = m.id.empty() ? nullptr : find(m.id)) {
        m.active = existing->active && m.toggle;
        *existing = m;
    } else {
        if (!m.id.empty()) throw std::invalid_argument("unknown macro id (leave it out to create a new one)");
        if (macros_.size() >= kMaxMacros) throw std::invalid_argument("at most 80 macros");
        m.id = "m" + std::to_string(nextId_++);
        macros_.push_back(m);
    }
    persist();
    return {{{"ok", true}, {"id", m.id}}, false, std::nullopt, json{{"event", "macros"}, {"macros", listJson()}}};
}

std::optional<CommandResult> MacroManager::handle(const std::string& cmd, const json& request) {
    if (cmd == "list_macros") return CommandResult{{{"ok", true}, {"macros", listJson()}}, false, std::nullopt, std::nullopt};
    if (cmd == "save_macro") return save(request);
    if (cmd == "delete_macro") {
        const std::string id = requireString(request, "id", 32, true);
        const auto before = macros_.size();
        std::erase_if(macros_, [&](const Macro& m) { return m.id == id; });
        if (macros_.size() == before) throw std::invalid_argument("unknown macro \"" + id + "\"");
        persist();
        return CommandResult{{{"ok", true}}, false, std::nullopt, json{{"event", "macros"}, {"macros", listJson()}}};
    }
    if (cmd == "trigger_macro") {
        const std::string id = requireString(request, "id", 32, true);
        const bool pressed = !request.contains("pressed") || (request["pressed"].is_boolean() && request["pressed"].get<bool>());
        const ScriptResult r = trigger(id, pressed);
        json reply = {{"ok", r.ok}};
        if (!r.ok) reply["error"] = r.errors.empty() ? "failed" : r.errors.front();
        if (!r.errors.empty()) reply["errors"] = r.errors;
        return CommandResult{reply, r.stateChanged, std::nullopt, json{{"event", "macros"}, {"macros", listJson()}}};
    }
    return std::nullopt;
}

}  // namespace spudmix
