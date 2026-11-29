#include "api/Script.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <stdexcept>

namespace spudmix {

using nlohmann::json;

namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string trim(const std::string& s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    const auto e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

struct Statement {
    bool isStrip = true;
    json target;            // index (number) or name (string)
    std::string property;   // lower-case: gain, mute, eq.low, a1, comp...
    std::string op;         // "=", "+=", "-="
    std::string value;      // raw text: number, "toggle", "@midi"
};

Statement parse(const std::string& text) {
    Statement st;
    const auto eqPos = text.find('=');
    if (eqPos == std::string::npos) throw std::invalid_argument("missing '='");
    std::string lhs = trim(text.substr(0, eqPos));
    st.value = lower(trim(text.substr(eqPos + 1)));
    st.op = "=";
    if (!lhs.empty() && (lhs.back() == '+' || lhs.back() == '-')) {
        st.op = std::string(1, lhs.back()) + "=";
        lhs = trim(lhs.substr(0, lhs.size() - 1));
    }
    if (st.value.empty()) throw std::invalid_argument("missing value");

    const auto open = lhs.find_first_of("[(");
    const auto close = lhs.find_first_of("])");
    if (open == std::string::npos || close == std::string::npos || close < open) {
        throw std::invalid_argument("expected Strip[...] or Bus[...]");
    }
    const std::string kind = lower(trim(lhs.substr(0, open)));
    if (kind == "strip") st.isStrip = true;
    else if (kind == "bus") st.isStrip = false;
    else throw std::invalid_argument("expected Strip[...] or Bus[...]");

    const std::string ref = trim(lhs.substr(open + 1, close - open - 1));
    if (ref.empty()) throw std::invalid_argument("empty index");
    if (std::all_of(ref.begin(), ref.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) {
        st.target = static_cast<std::size_t>(std::stoul(ref));
    } else {
        std::string up = ref;
        std::transform(up.begin(), up.end(), up.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        st.target = up;
    }
    const std::string rest = trim(lhs.substr(close + 1));
    if (rest.size() < 2 || rest[0] != '.') throw std::invalid_argument("expected .Property after the brackets");
    st.property = lower(trim(rest.substr(1)));
    return st;
}

bool isBoolProperty(const std::string& p, bool isStrip) {
    if (p == "mute") return true;
    if (isStrip) return p == "solo" || p == "limiter" || (p.size() == 2 && (p[0] == 'a' || p[0] == 'b') && std::isdigit(static_cast<unsigned char>(p[1])));
    return p == "limiter";
}

// Range used when a MIDI value (0..1) drives a numeric property.
std::pair<float, float> rangeOf(const std::string& p) {
    if (p == "gain") return {kFaderMinDb, kFaderMaxDb};
    if (p.rfind("eq.", 0) == 0) return {kEqMinDb, kEqMaxDb};
    return {0.0F, kKnobMax};
}

// Bus EQ band for "eq.<x>": 1..6, or the old 3-band names (low = 1, mid = 4, high = 6).
std::string busEqBand(const std::string& p) {
    const std::string b = p.substr(3);
    if (b == "low") return "1";
    if (b == "mid") return "4";
    if (b == "high") return "6";
    if (b.size() == 1 && b[0] >= '1' && b[0] <= '6') return b;
    throw std::invalid_argument("unknown property \"" + p + "\" (bus EQ bands are EQ.1 to EQ.6)");
}

float number(const std::string& v) {
    std::size_t used = 0;
    const float f = std::stof(v, &used);
    if (used != v.size() || !std::isfinite(f)) throw std::invalid_argument("not a number: " + v);
    return f;
}

// Reads the current value of a property from the engine state (for toggle and +=).
json current(const json& state, const Statement& st) {
    const json& list = state[st.isStrip ? "strips" : "buses"];
    const json* item = nullptr;
    if (st.target.is_number()) {
        const auto i = st.target.get<std::size_t>();
        if (i < list.size()) item = &list[i];
    } else {
        for (const json& x : list) if (x["name"] == st.target) item = &x;
    }
    if (item == nullptr) throw std::invalid_argument("unknown " + std::string(st.isStrip ? "strip" : "bus"));
    const std::string& p = st.property;
    // Every lookup checks the key exists first: reading a missing key from a
    // const json is undefined behaviour (caught by the debug/ASan build).
    const auto field = [&](const json& obj, const std::string& key) -> const json& {
        if (!obj.is_object() || !obj.contains(key)) throw std::invalid_argument("unknown property \"" + p + "\"");
        return obj[key];
    };
    if (p == "gain") return field(*item, "gain_db");
    if (p == "mute" || p == "solo" || p == "limiter") return field(*item, p);
    if (p.rfind("eq.", 0) == 0) {
        if (!st.isStrip) return field(field(field(*item, "eq"), busEqBand(p)), "gain");
        return field(field(*item, "eq"), p.substr(3));
    }
    if (st.isStrip && item->contains("fx") && (*item)["fx"].contains(p)) return (*item)["fx"][p];
    if (st.isStrip && item->contains("routes")) {
        std::string bus = p;
        std::transform(bus.begin(), bus.end(), bus.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        if ((*item)["routes"].contains(bus)) return (*item)["routes"][bus];
    }
    throw std::invalid_argument("unknown property \"" + p + "\"");
}

json buildRequest(const Statement& st, const json& state, std::optional<float> midi) {
    json req = {{"cmd", st.isStrip ? "set_strip" : "set_bus"}, {st.isStrip ? "strip" : "bus", st.target}};
    const json cur = current(state, st);  // also validates target + property
    const std::string& p = st.property;

    if (isBoolProperty(p, st.isStrip)) {
        if (st.op != "=") throw std::invalid_argument("+= and -= only work on numbers");
        bool v = false;
        if (st.value == "toggle") v = !cur.get<bool>();
        else if (st.value == "@midi") {
            if (!midi) throw std::invalid_argument("@midi only works in MIDI mappings");
            v = *midi >= 0.5F;
        } else v = number(st.value) != 0.0F;
        if (p == "mute" || p == "solo" || p == "limiter") req[p] = v;
        else {
            std::string bus = p;
            std::transform(bus.begin(), bus.end(), bus.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            req["routes"] = {{bus, v}};
        }
        return req;
    }

    float v = 0.0F;
    if (st.value == "@midi") {
        if (!midi) throw std::invalid_argument("@midi only works in MIDI mappings");
        const auto [lo, hi] = rangeOf(p);
        v = lo + std::clamp(*midi, 0.0F, 1.0F) * (hi - lo);
    } else if (st.value == "toggle") {
        throw std::invalid_argument("toggle only works on on/off properties");
    } else {
        v = number(st.value);
    }
    if (st.op == "+=") v = cur.get<float>() + v;
    if (st.op == "-=") v = cur.get<float>() - v;
    if (st.op != "=") {  // relative changes stop at the limits instead of failing
        const auto [lo, hi] = rangeOf(p);
        v = std::clamp(v, lo, hi);
    }
    v = std::round(v * 10.0F) / 10.0F;
    if (p == "gain") req["gain_db"] = v;
    else if (p.rfind("eq.", 0) == 0 && !st.isStrip) req["eq"] = {{busEqBand(p), {{"gain", v}}}};
    else if (p.rfind("eq.", 0) == 0) req["eq"] = {{p.substr(3), v}};
    else req["fx"] = {{p, v}};
    return req;
}

std::vector<std::string> split(const std::string& script) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : script) {
        if (c == ';' || c == '\n') {
            if (!trim(cur).empty()) out.push_back(trim(cur));
            cur.clear();
        } else {
            cur += c;
        }
    }
    if (!trim(cur).empty()) out.push_back(trim(cur));
    return out;
}

}  // namespace

ScriptResult ScriptRunner::run(const std::string& script, std::optional<float> midiValue) {
    ScriptResult result;
    for (const std::string& text : split(script)) {
        try {
            const json req = buildRequest(parse(text), handler_.state(), midiValue);
            CommandResult r = handler_.handle(req.dump());
            if (r.reply.value("ok", false)) {
                result.stateChanged = result.stateChanged || r.stateChanged;
            } else {
                result.ok = false;
                result.errors.push_back(text + ": " + r.reply.value("error", std::string("failed")));
            }
        } catch (const std::exception& e) {
            result.ok = false;
            result.errors.push_back(text + ": " + e.what());
        }
    }
    return result;
}

std::vector<std::string> ScriptRunner::validate(const std::string& script) const {
    std::vector<std::string> errors;
    const json state = handler_.state();
    for (const std::string& text : split(script)) {
        try {
            const Statement st = parse(text);
            // Validate with a neutral MIDI value so @midi statements are accepted here.
            (void)buildRequest(st, state, 0.5F);
        } catch (const std::exception& e) {
            errors.push_back(text + ": " + e.what());
        }
    }
    return errors;
}

}  // namespace spudmix
