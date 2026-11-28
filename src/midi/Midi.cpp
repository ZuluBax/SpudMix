#include "midi/Midi.hpp"

#include <alsa/asoundlib.h>
#include <poll.h>

#include <cstdio>
#include <stdexcept>

namespace spudmix {

using nlohmann::json;

namespace {
json eventJson(const MidiEvent& e) {
    const char* type = e.type == MidiEvent::Type::ControlChange ? "cc" : e.type == MidiEvent::Type::NoteOn ? "note_on" : "note_off";
    return {{"type", type}, {"channel", e.channel + 1}, {"number", e.number}, {"value", e.value}};
}
}  // namespace

MidiManager::MidiManager(pw_loop* loop, ScriptRunner& script, MacroManager& macros, const SettingsStore& store)
    : loop_(loop), script_(script), macros_(macros), store_(store) {
    const json saved = store_.load("midi", json::array());
    if (saved.is_array()) {
        for (const json& m : saved) {
            if (!m.is_object() || mappings_.size() >= kMaxMappings) continue;
            MidiMapping map;
            map.id = m.value("id", "");
            map.isNote = m.value("type", "cc") == "note";
            map.channel = m.value("channel", 1) - 1;
            map.number = m.value("number", 0);
            map.script = m.value("script", "");
            map.macro = m.value("macro", "");
            if (map.id.empty() || map.channel < 0 || map.channel > 15 || map.number < 0 || map.number > 127) continue;
            mappings_.push_back(map);
            if (map.id.rfind("k", 0) == 0) nextId_ = std::max(nextId_, static_cast<unsigned>(std::strtoul(map.id.c_str() + 1, nullptr, 10)) + 1);
        }
    }
    if (loop_ != nullptr) {
        try {
            openSequencer();
        } catch (const std::exception& e) {
            std::fprintf(stderr, "spudmix: MIDI disabled: %s\n", e.what());
        }
    }
}

MidiManager::~MidiManager() {
    for (spa_source* s : sources_) pw_loop_destroy_source(loop_, s);
    if (seq_ != nullptr) snd_seq_close(seq_);
}

void MidiManager::openSequencer() {
    if (snd_seq_open(&seq_, "default", SND_SEQ_OPEN_INPUT, SND_SEQ_NONBLOCK) < 0) {
        seq_ = nullptr;
        throw std::runtime_error("cannot open the ALSA sequencer");
    }
    snd_seq_set_client_name(seq_, "SpudMix");
    myPort_ = snd_seq_create_simple_port(seq_, "SpudMix MIDI In",
                                         SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE,
                                         SND_SEQ_PORT_TYPE_MIDI_GENERIC | SND_SEQ_PORT_TYPE_APPLICATION);
    // Hear about devices plugged in later (System:Announce).
    snd_seq_connect_from(seq_, myPort_, SND_SEQ_CLIENT_SYSTEM, SND_SEQ_PORT_SYSTEM_ANNOUNCE);
    connectHardwarePorts();

    const int n = snd_seq_poll_descriptors_count(seq_, POLLIN);
    std::vector<pollfd> fds(static_cast<std::size_t>(n));
    snd_seq_poll_descriptors(seq_, fds.data(), static_cast<unsigned>(n), POLLIN);
    for (const pollfd& p : fds) {
        sources_.push_back(pw_loop_add_io(loop_, p.fd, SPA_IO_IN, false, &MidiManager::onReadable, this));
    }
}

void MidiManager::connectPort(int client, int port) {
    if (client == snd_seq_client_id(seq_) || client == SND_SEQ_CLIENT_SYSTEM) return;
    snd_seq_port_info_t* info = nullptr;
    snd_seq_port_info_alloca(&info);
    if (snd_seq_get_any_port_info(seq_, client, port, info) < 0) return;
    const unsigned caps = snd_seq_port_info_get_capability(info);
    const unsigned type = snd_seq_port_info_get_type(info);
    const bool readable = (caps & SND_SEQ_PORT_CAP_READ) != 0 && (caps & SND_SEQ_PORT_CAP_SUBS_READ) != 0;
    // Hardware controllers; software sources can be connected manually (e.g. with aconnect).
    if (readable && (type & SND_SEQ_PORT_TYPE_HARDWARE) != 0) snd_seq_connect_from(seq_, myPort_, client, port);
}

void MidiManager::connectHardwarePorts() {
    snd_seq_client_info_t* cinfo = nullptr;
    snd_seq_port_info_t* pinfo = nullptr;
    snd_seq_client_info_alloca(&cinfo);
    snd_seq_port_info_alloca(&pinfo);
    snd_seq_client_info_set_client(cinfo, -1);
    while (snd_seq_query_next_client(seq_, cinfo) >= 0) {
        const int client = snd_seq_client_info_get_client(cinfo);
        snd_seq_port_info_set_client(pinfo, client);
        snd_seq_port_info_set_port(pinfo, -1);
        while (snd_seq_query_next_port(seq_, pinfo) >= 0) connectPort(client, snd_seq_port_info_get_port(pinfo));
    }
}

void MidiManager::onReadable(void* data, int /*fd*/, std::uint32_t /*mask*/) {
    static_cast<MidiManager*>(data)->readEvents();
}

void MidiManager::readEvents() {
    snd_seq_event_t* ev = nullptr;
    for (int budget = 0; budget < 512 && snd_seq_event_input(seq_, &ev) >= 0 && ev != nullptr; ++budget) {
        MidiEvent e;
        switch (ev->type) {
            case SND_SEQ_EVENT_CONTROLLER:
                e = {MidiEvent::Type::ControlChange, ev->data.control.channel,
                     static_cast<int>(ev->data.control.param), ev->data.control.value};
                break;
            case SND_SEQ_EVENT_NOTEON:
                e = {ev->data.note.velocity > 0 ? MidiEvent::Type::NoteOn : MidiEvent::Type::NoteOff,
                     ev->data.note.channel, ev->data.note.note, ev->data.note.velocity};
                break;
            case SND_SEQ_EVENT_NOTEOFF:
                e = {MidiEvent::Type::NoteOff, ev->data.note.channel, ev->data.note.note, 0};
                break;
            case SND_SEQ_EVENT_PORT_START:
                connectPort(ev->data.addr.client, ev->data.addr.port);
                continue;
            default:
                continue;
        }
        if (e.channel < 0 || e.channel > 15 || e.number < 0 || e.number > 127) continue;
        e.value = std::clamp(e.value, 0, 127);
        dispatch(e);
    }
}

void MidiManager::dispatch(const MidiEvent& e) {
    last_ = e;
    const bool isNote = e.type != MidiEvent::Type::ControlChange;

    if (learning_ && (e.type != MidiEvent::Type::NoteOff)) {
        MidiMapping m = *learning_;
        learning_.reset();
        m.isNote = isNote;
        m.channel = e.channel;
        m.number = e.number;
        std::erase_if(mappings_, [&](const MidiMapping& x) { return x.isNote == m.isNote && x.channel == m.channel && x.number == m.number; });
        m.id = "k" + std::to_string(nextId_++);
        mappings_.push_back(m);
        persist();
        if (broadcast_) broadcast_({{"event", "midi"}, {"mappings", mappingsJson()}, {"learned", m.id}});
        return;  // the learning movement itself does not trigger the action
    }

    bool changed = false;
    for (const MidiMapping& m : mappings_) {
        if (m.isNote != isNote || m.channel != e.channel || m.number != e.number) continue;
        const bool pressed = e.type == MidiEvent::Type::NoteOn;
        ScriptResult r;
        if (!m.macro.empty()) {
            r = macros_.trigger(m.macro, isNote ? pressed : e.value >= 64);
            if (broadcast_) broadcast_({{"event", "macros"}, {"macros", macros_.listJson()}});
        } else if (!isNote) {
            r = script_.run(m.script, static_cast<float>(e.value) / 127.0F);
        } else if (pressed || m.script.find("@midi") != std::string::npos) {
            r = script_.run(m.script, static_cast<float>(e.value) / 127.0F);
        }
        changed = changed || r.stateChanged;
    }
    if (changed && onStateChanged_) onStateChanged_();
}

json MidiManager::mappingsJson() const {
    json list = json::array();
    for (const MidiMapping& m : mappings_) {
        json j = {{"id", m.id}, {"type", m.isNote ? "note" : "cc"}, {"channel", m.channel + 1}, {"number", m.number}};
        if (!m.macro.empty()) j["macro"] = m.macro; else j["script"] = m.script;
        list.push_back(j);
    }
    return list;
}

void MidiManager::persist() const { store_.save("midi", mappingsJson()); }

std::optional<CommandResult> MidiManager::handle(const std::string& cmd, const json& request) {
    if (cmd == "get_midi") {
        json reply = {{"ok", true}, {"connected", connected()}, {"mappings", mappingsJson()},
                      {"learning", learning_.has_value()}};
        if (last_) reply["last"] = eventJson(*last_);
        return CommandResult{reply, false, std::nullopt, std::nullopt};
    }
    if (cmd == "midi_learn") {
        MidiMapping target;
        if (request.contains("macro") && request["macro"].is_string()) {
            target.macro = request["macro"];
            if (target.macro.empty() || target.macro.size() > 32) throw std::invalid_argument("bad macro id");
        } else if (request.contains("script") && request["script"].is_string()) {
            target.script = request["script"];
            if (target.script.empty() || target.script.size() > 4096) throw std::invalid_argument("script is empty or too long");
            const auto errors = script_.validate(target.script);
            if (!errors.empty()) throw std::invalid_argument("script error: " + errors.front());
        } else {
            throw std::invalid_argument("give \"script\" or \"macro\"");
        }
        if (mappings_.size() >= kMaxMappings) throw std::invalid_argument("too many MIDI mappings");
        learning_ = target;
        return CommandResult{{{"ok", true}, {"learning", true}}, false, std::nullopt, std::nullopt};
    }
    if (cmd == "midi_learn_cancel") {
        learning_.reset();
        return CommandResult{{{"ok", true}}, false, std::nullopt, std::nullopt};
    }
    if (cmd == "delete_midi_mapping") {
        if (!request.contains("id") || !request["id"].is_string()) throw std::invalid_argument("missing \"id\"");
        const auto before = mappings_.size();
        std::erase_if(mappings_, [&](const MidiMapping& m) { return m.id == request["id"].get<std::string>(); });
        if (mappings_.size() == before) throw std::invalid_argument("unknown mapping");
        persist();
        return CommandResult{{{"ok", true}}, false, std::nullopt, json{{"event", "midi"}, {"mappings", mappingsJson()}}};
    }
    return std::nullopt;
}

}  // namespace spudmix
