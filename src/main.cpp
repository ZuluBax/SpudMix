// spudmix-engine: the SpudMix audio engine (runs headless; the GUI and scripts
// control it through the local control socket, see docs/CONTROL_PROTOCOL.md).
//
// Layout (VoiceMeeter Potato style):
//   inputs:  H1..H5 hardware (pick a mic/line-in each), V1..V3 virtual ("SpudMix V1..V3")
//   buses:   A1..A5 hardware (pick speakers/headset each), B1..B3 virtual ("SpudMix B1..B3")
// Every input can be routed to any combination of buses.
//
// Run `spudmix-engine --help` for usage.
#include "api/CommandHandler.hpp"
#include "api/ControlServer.hpp"
#include "api/RemoteApi.hpp"
#include "api/Script.hpp"
#include "configuration/Profiles.hpp"
#include "configuration/SettingsStore.hpp"
#include "macros/Macros.hpp"
#include "midi/Midi.hpp"
#include "network/Vban.hpp"
#include "audio/EngineNode.hpp"
#include "audio/MixerCore.hpp"
#include "devices/GraphRegistry.hpp"
#include "routing/AppPlacement.hpp"
#include "routing/EngineRouting.hpp"
#include "routing/LinkManager.hpp"
#include "routing/VirtualDevice.hpp"

#include <pipewire/pipewire.h>
#include <spa/utils/result.h>

#include <sys/resource.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <exception>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace spudmix;

// VoiceMeeter Potato layout: 5 hardware + 3 virtual inputs, 5 hardware + 3 virtual buses.
constexpr int kHardwareStrips = 5;
constexpr int kVirtualStrips = 3;
constexpr int kHardwareBuses = 5;
constexpr int kVirtualBuses = 3;
constexpr int kDeviceCheckTicks = 15;  // re-check the device list twice a second
constexpr int kSessionSaveTicks = 60;  // auto-save the mixer setup every 2 s if it changed
constexpr int kTicksPerSecond = 30;  // meter rate for the GUI
constexpr int kConsoleEveryTicks = 8;

struct Options {
    bool list = false;
    bool quiet = false;
    bool service = false;  // started by our systemd unit (which restarts us)
    std::string hwIn;
    std::string a1;
    int seconds = 0;  // 0 = run until Ctrl+C
};

void printUsage() {
    std::puts(
        "Usage: spudmix-engine [options]\n"
        "  --list            List audio devices (node names) and exit\n"
        "  --hw-in NODE      Hardware input for strip H1 (routed to B1)\n"
        "  --a1 NODE         Hardware output device for bus A1\n"
        "  --seconds N       Stop after N seconds (default: run until Ctrl+C)\n"
        "  --quiet           Do not print level meters\n"
        "  --version         Show the version\n"
        "  --service         Started by the SpudMix systemd unit (enables restart_engine)\n"
        "  --help            Show this help\n"
        "\n"
        "Creates virtual inputs \"SpudMix V1..V3\" (play app audio into them) and\n"
        "virtual outputs \"SpudMix B1..B3\" (record from them, e.g. as a Discord mic).\n"
        "Pick devices for H1..H5 and A1..A5 in the SpudMix window.\n"
        "Use node names from --list, e.g. alsa_output.usb-....analog-stereo");
}

std::optional<Options> parseArgs(int argc, char** argv) {
    Options opt;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : nullptr; };
        if (arg == "--list") {
            opt.list = true;
        } else if (arg == "--quiet") {
            opt.quiet = true;
        } else if (arg == "--service") {
            opt.service = true;
        } else if (arg == "--hw-in" || arg == "--a1" || arg == "--seconds") {
            const char* value = next();
            if (value == nullptr || *value == '\0') {
                std::fprintf(stderr, "spudmix: %s needs a value\n", arg.c_str());
                return std::nullopt;
            }
            if (arg == "--hw-in") opt.hwIn = value;
            if (arg == "--a1") opt.a1 = value;
            if (arg == "--seconds") {
                char* end = nullptr;
                const long n = std::strtol(value, &end, 10);
                if (end == nullptr || *end != '\0' || n < 1 || n > 86400) {
                    std::fprintf(stderr, "spudmix: --seconds must be 1..86400\n");
                    return std::nullopt;
                }
                opt.seconds = static_cast<int>(n);
            }
        } else if (arg == "--version") {
            std::printf("spudmix-engine %s\n", SPUDMIX_VERSION);
            std::exit(0);
        } else if (arg == "--help" || arg == "-h") {
            printUsage();
            std::exit(0);
        } else {
            std::fprintf(stderr, "spudmix: unknown option %s (try --help)\n", arg.c_str());
            return std::nullopt;
        }
    }
    return opt;
}

// Owns the PipeWire connection. Destruction order matters: everything that
// uses the core must be destroyed before the core is disconnected.
struct App {
    Options opt;
    pw_main_loop* loop = nullptr;
    pw_context* context = nullptr;
    pw_core* core = nullptr;
    spa_hook coreListener{};
    int syncSeq = -1;
    bool fatal = false;
    int elapsedTicks = 0;

    std::unique_ptr<MixerCore> mixer;
    std::unique_ptr<GraphRegistry> graph;
    std::unique_ptr<AppPlacement> placement;
    std::vector<std::unique_ptr<VirtualDevice>> virtualDevices;
    std::unique_ptr<EngineRouting> routing;
    nlohmann::json lastDevices;
    std::unique_ptr<EngineNode> engine;
    std::unique_ptr<LinkManager> links;
    std::unique_ptr<CommandHandler> commands;
    std::unique_ptr<ControlServer> control;
    std::unique_ptr<SettingsStore> store;
    std::unique_ptr<ScriptRunner> script;
    std::unique_ptr<MacroManager> macros;
    std::unique_ptr<VbanManager> vban;
    std::unique_ptr<MidiManager> midi;
    std::unique_ptr<RemoteApi> remote;
    std::unique_ptr<ProfileManager> profiles;
    std::unique_ptr<CommandExtension> engineCommands;
    bool restartRequested = false;
    std::vector<std::string> stripNames;
    std::vector<std::string> busNames;
    std::vector<float> consoleStripDb;  // loudest level since the last console line
    std::vector<float> consoleBusDb;

    ~App() {
        if (profiles) profiles->saveSessionIfChanged();  // keep the latest setup
        profiles.reset();
        remote.reset();  // network clients first
        control.reset();
        if (engine) engine->setTap(nullptr);
        engine.reset();  // stops the RT thread before VBAN's rings go away
        midi.reset();
        vban.reset();
        macros.reset();
        script.reset();
        links.reset();
        engine.reset();
        routing.reset();
        virtualDevices.clear();
        placement.reset();  // holds PipeWire proxies: before the core disconnects
        graph.reset();
        if (core != nullptr) {
            spa_hook_remove(&coreListener);
            pw_core_disconnect(core);
        }
        if (context != nullptr) pw_context_destroy(context);
        if (loop != nullptr) pw_main_loop_destroy(loop);
    }
};

// Engine-level commands: version/info and "restart the audio engine".
// A restart works by exiting cleanly; systemd (Restart=always) starts us again.
class EngineCommands final : public CommandExtension {
public:
    explicit EngineCommands(App& app) : app_(app) {}
    std::optional<CommandResult> handle(const std::string& cmd, const nlohmann::json& /*request*/) override {
        // An explicit flag from our unit file. (INVOCATION_ID is not reliable: any program
        // started from a terminal inside a systemd-managed session inherits it.)
        const bool service = app_.opt.service;
        if (cmd == "engine_info") {
            nlohmann::json reply = {{"ok", true}, {"version", SPUDMIX_VERSION}, {"service", service},
                          {"config_dir", app_.store->directory()}};
            reply["audio"] = audioStatus();
            return CommandResult{reply, false, std::nullopt, std::nullopt};
        }
        if (cmd != "restart_engine") return std::nullopt;
        if (!service) {
            throw std::invalid_argument("SpudMix is not running as a service, so it cannot restart itself "
                                        "(install it with scripts/install.sh, or restart it by hand)");
        }
        app_.restartRequested = true;
        // Quit shortly after replying, so the reply reaches the caller first.
        spa_source* t = pw_loop_add_timer(pw_main_loop_get_loop(app_.loop),
                                          [](void* d, std::uint64_t) { pw_main_loop_quit(static_cast<App*>(d)->loop); }, &app_);
        timespec soon{0, 200'000'000};
        pw_loop_update_timer(pw_main_loop_get_loop(app_.loop), t, &soon, nullptr, false);
        return CommandResult{{{"ok", true}, {"restarting", true}}, false, std::nullopt, std::nullopt};
    }

private:
    // Sample rate, buffer delay and the engine's CPU use since the last call
    // (percent of one core), for the GUI's status bar.
    nlohmann::json audioStatus() {
        const std::uint32_t rate = app_.engine ? app_.engine->sampleRate() : 0;
        const std::uint32_t quantum = app_.engine ? app_.engine->quantum() : 0;
        rusage ru{};
        getrusage(RUSAGE_SELF, &ru);
        const double cpuSec = static_cast<double>(ru.ru_utime.tv_sec + ru.ru_stime.tv_sec) +
                              static_cast<double>(ru.ru_utime.tv_usec + ru.ru_stime.tv_usec) / 1e6;
        timespec now{};
        clock_gettime(CLOCK_MONOTONIC, &now);
        const double wall = static_cast<double>(now.tv_sec) + static_cast<double>(now.tv_nsec) / 1e9;
        double cpu = 0.0;
        if (lastWall_ > 0.0 && wall - lastWall_ > 0.2) cpu = 100.0 * (cpuSec - lastCpu_) / (wall - lastWall_);
        else cpu = lastPercent_;
        if (wall - lastWall_ > 0.2) { lastCpu_ = cpuSec; lastWall_ = wall; lastPercent_ = cpu; }
        nlohmann::json out = {{"rate", rate}, {"quantum", quantum}, {"cpu_percent", std::round(cpu * 10.0) / 10.0}};
        out["latency_ms"] = rate > 0 ? std::round(1000.0 * quantum / rate * 10.0) / 10.0 : 0.0;
        return out;
    }

    App& app_;
    double lastCpu_ = 0.0, lastWall_ = 0.0, lastPercent_ = 0.0;
};

void onCoreDone(void* data, std::uint32_t id, int seq) {
    auto* app = static_cast<App*>(data);
    if (id == PW_ID_CORE && seq == app->syncSeq && app->opt.list) pw_main_loop_quit(app->loop);
}

void onCoreError(void* data, std::uint32_t id, int /*seq*/, int res, const char* message) {
    auto* app = static_cast<App*>(data);
    std::fprintf(stderr, "spudmix: PipeWire error (object %u): %s: %s\n", id, spa_strerror(res),
                 message != nullptr ? message : "");
    if (id == PW_ID_CORE && res == -EPIPE) {  // lost the connection to the PipeWire server
        app->fatal = true;
        pw_main_loop_quit(app->loop);
    }
}

const pw_core_events kCoreEvents = [] {
    pw_core_events events{};
    events.version = PW_VERSION_CORE_EVENTS;
    events.done = &onCoreDone;
    events.error = &onCoreError;
    return events;
}();

void onSignal(void* data, int /*signal*/) { pw_main_loop_quit(static_cast<App*>(data)->loop); }

std::string formatDb(float db) {
    if (db <= kMinDb) return "  -inf";
    char buf[16];
    std::snprintf(buf, sizeof buf, "%6.1f", static_cast<double>(db));
    return buf;
}

float loudest(const nlohmann::json& pair) {
    return std::max(pair[0].get<float>(), pair[1].get<float>());
}

// 30 times a second: send meters to GUI clients, print the console meter line
// now and then, and enforce --seconds.
void onTimer(void* data, std::uint64_t /*expirations*/) {
    auto* app = static_cast<App*>(data);
    ++app->elapsedTicks;
    if (app->elapsedTicks == kTicksPerSecond) {  // registry complete by now: warn about typos
        for (const std::string* name : {&app->opt.hwIn, &app->opt.a1}) {
            if (!name->empty() && !app->graph->findNodeByName(*name)) {
                std::fprintf(stderr,
                             "\nspudmix: device \"%s\" not found (yet). It will be connected if it "
                             "appears. Check the name with --list.\n",
                             name->c_str());
            }
        }
    }

    if (app->elapsedTicks % kSessionSaveTicks == 0 && app->profiles) app->profiles->saveSessionIfChanged();

    // Tell GUIs when devices are plugged in or removed.
    if (app->elapsedTicks % kDeviceCheckTicks == 0) {
        nlohmann::json devices = app->commands->devicesJson();
        if (devices != app->lastDevices) {
            app->lastDevices = devices;
            app->control->broadcast({{"event", "devices"}, {"devices", std::move(devices)}});
        }
    }

    // The only reader of the mixer's peak meters; everyone else gets this snapshot.
    const nlohmann::json meters = app->commands->takeMeters();
    app->control->sendMeters(meters);
    if (ControlServer* remote = app->remote ? app->remote->server() : nullptr) remote->sendMeters(meters);
    for (std::size_t s = 0; s < app->consoleStripDb.size(); ++s) {
        app->consoleStripDb[s] = std::max(app->consoleStripDb[s], loudest(meters["strips"][s]));
    }
    for (std::size_t b = 0; b < app->consoleBusDb.size(); ++b) {
        app->consoleBusDb[b] = std::max(app->consoleBusDb[b], loudest(meters["buses"][b]));
    }

    if (app->elapsedTicks % kConsoleEveryTicks == 0) {
        if (!app->opt.quiet) {
            std::string line = app->engine->streaming() ? "[running] " : "[waiting] ";
            for (std::size_t s = 0; s < app->stripNames.size(); ++s) {
                line += app->stripNames[s] + formatDb(app->consoleStripDb[s]) + "  ";
            }
            line += "|  ";
            for (std::size_t b = 0; b < app->busNames.size(); ++b) {
                line += app->busNames[b] + formatDb(app->consoleBusDb[b]) + "  ";
            }
            line += "dB  links:" + std::to_string(app->links->ownedLinkCount()) +
                    "  gui:" + std::to_string(app->control->clientCount());
            if (isatty(STDOUT_FILENO) != 0) {
                std::printf("\r%s   ", line.c_str());
            } else if (app->elapsedTicks % (kConsoleEveryTicks * 4) == 0) {
                std::printf("%s\n", line.c_str());
            }
            std::fflush(stdout);
        }
        std::fill(app->consoleStripDb.begin(), app->consoleStripDb.end(), kMinDb);
        std::fill(app->consoleBusDb.begin(), app->consoleBusDb.end(), kMinDb);
    }
    if (app->opt.seconds > 0 && app->elapsedTicks >= app->opt.seconds * kTicksPerSecond) {
        pw_main_loop_quit(app->loop);
    }
}

void printDevices(const GraphRegistry& graph) {
    std::puts("Audio devices (use the node name with --hw-in / --a1):\n");
    for (const char* cls : {"Audio/Source", "Audio/Sink"}) {
        std::printf("%s:\n", std::strcmp(cls, "Audio/Source") == 0 ? "INPUTS (sources)" : "OUTPUTS (sinks)");
        for (const auto& [id, node] : graph.nodes()) {
            if (node.mediaClass == cls) {
                std::printf("  %-4u %-40s %s\n", id, node.description.c_str(), node.name.c_str());
            }
        }
        std::puts("");
    }
}

int run(App& app) {
    app.loop = pw_main_loop_new(nullptr);
    if (app.loop == nullptr) throw std::runtime_error("could not create main loop");
    pw_loop* loop = pw_main_loop_get_loop(app.loop);
    // Must come BEFORE pw_context_new: that starts PipeWire's data (audio)
    // thread, which only blocks these signals if they are already registered.
    // Otherwise SIGTERM/SIGINT kill the process without cleanup.
    pw_loop_add_signal(loop, SIGINT, &onSignal, &app);
    pw_loop_add_signal(loop, SIGTERM, &onSignal, &app);
    app.context = pw_context_new(loop, nullptr, 0);
    if (app.context == nullptr) throw std::runtime_error("could not create PipeWire context");
    app.core = pw_context_connect(app.context, nullptr, 0);
    if (app.core == nullptr) {
        throw std::runtime_error("could not connect to PipeWire (is it running for this user?)");
    }
    pw_core_add_listener(app.core, &app.coreListener, &kCoreEvents, &app);

    app.graph = std::make_unique<GraphRegistry>(app.core);
    // Keep apps on the strip the user chose, across engine restarts.
    app.placement = std::make_unique<AppPlacement>(app.core, "spudmix_");

    if (app.opt.list) {
        app.syncSeq = pw_core_sync(app.core, PW_ID_CORE, 0);  // "done" fires once the registry is complete
        pw_main_loop_run(app.loop);
        printDevices(*app.graph);
        return 0;
    }

    std::vector<Channel> strips;
    std::vector<Channel> buses;
    for (int i = 1; i <= kHardwareStrips; ++i) strips.push_back({"H" + std::to_string(i), ChannelKind::Hardware, ""});
    for (int i = 1; i <= kVirtualStrips; ++i) {
        strips.push_back({"V" + std::to_string(i), ChannelKind::Virtual, "spudmix_v" + std::to_string(i)});
    }
    for (int i = 1; i <= kHardwareBuses; ++i) buses.push_back({"A" + std::to_string(i), ChannelKind::Hardware, ""});
    for (int i = 1; i <= kVirtualBuses; ++i) {
        buses.push_back({"B" + std::to_string(i), ChannelKind::Virtual, "spudmix_b" + std::to_string(i)});
    }
    for (const Channel& c : strips) app.stripNames.push_back(c.name);
    for (const Channel& c : buses) app.busNames.push_back(c.name);

    app.mixer = std::make_unique<MixerCore>(strips.size(), buses.size());
    const std::size_t busA1 = 0;
    const std::size_t busB1 = kHardwareBuses;
    // Defaults: microphones go to the virtual mic B1 (never to speakers, to avoid
    // feedback); virtual inputs go to A1 so you hear them; V1 also feeds B1.
    for (int h = 0; h < kHardwareStrips; ++h) app.mixer->setRoute(h, busB1, true);
    for (int v = 0; v < kVirtualStrips; ++v) app.mixer->setRoute(kHardwareStrips + v, busA1, true);
    app.mixer->setRoute(kHardwareStrips, busB1, true);

    app.consoleStripDb.assign(app.stripNames.size(), kMinDb);
    app.consoleBusDb.assign(app.busNames.size(), kMinDb);

    // Control socket first: it is also the single-instance lock, so a second
    // engine stops here before creating duplicate virtual devices.
    app.commands = std::make_unique<CommandHandler>(*app.mixer, strips, buses);
    app.control = std::make_unique<ControlServer>(loop, *app.commands, ControlServer::defaultSocketPath());

    for (const Channel& c : strips) {
        if (c.kind == ChannelKind::Virtual) {
            app.virtualDevices.push_back(std::make_unique<VirtualDevice>(
                app.core, VirtualKind::Input, c.device, "SpudMix " + c.name));
        }
    }
    for (const Channel& c : buses) {
        if (c.kind == ChannelKind::Virtual) {
            app.virtualDevices.push_back(std::make_unique<VirtualDevice>(
                app.core, VirtualKind::Output, c.device, "SpudMix " + c.name));
        }
    }
    app.engine = std::make_unique<EngineNode>(app.core, *app.mixer, app.stripNames, app.busNames);

    app.links = std::make_unique<LinkManager>(app.core, *app.graph);
    // Virtual channels are wired once and never change.
    for (const Channel& c : strips) {
        if (c.kind == ChannelKind::Virtual) {
            app.links->set("virtual:" + c.name, {{c.device, "monitor_"}, {EngineNode::kNodeName, c.name + "_in_"}});
        }
    }
    for (const Channel& c : buses) {
        if (c.kind == ChannelKind::Virtual) {
            app.links->set("virtual:" + c.name, {{EngineNode::kNodeName, c.name + "_out_"}, {c.device, ""}});
        }
    }
    app.routing = std::make_unique<EngineRouting>(*app.links, *app.graph, EngineNode::kNodeName,
                                                  app.stripNames, app.busNames);
    app.commands->setRouter(app.routing.get());
    app.graph->setOnChange([&app] { app.links->reconcile(); });

    // Stage 5 features. Each adds its own commands to the control protocol.
    app.store = std::make_unique<SettingsStore>(SettingsStore::defaultDirectory());
    app.script = std::make_unique<ScriptRunner>(*app.commands);
    app.macros = std::make_unique<MacroManager>(*app.script, *app.store);
    app.commands->addExtension(app.macros.get());
    app.vban = std::make_unique<VbanManager>(loop, *app.script, *app.store, app.stripNames, app.busNames);
    app.vban->setOnStateChanged([&app] { app.control->broadcastState(); });
    app.commands->addExtension(app.vban.get());
    app.engine->setTap(app.vban.get());
    app.midi = std::make_unique<MidiManager>(loop, *app.script, *app.macros, *app.store);
    app.midi->setOnStateChanged([&app] { app.control->broadcastState(); });
    app.midi->setBroadcast([&app](const nlohmann::json& e) { app.control->broadcast(e); });
    app.commands->addExtension(app.midi.get());
    app.remote = std::make_unique<RemoteApi>(loop, *app.commands, *app.control, *app.store);
    app.commands->addExtension(app.remote.get());

    // Stage 6: restore the last setup, then apply any command-line overrides.
    app.profiles = std::make_unique<ProfileManager>(*app.commands, *app.store);
    app.commands->addExtension(app.profiles.get());
    app.engineCommands = std::make_unique<EngineCommands>(app);
    app.commands->addExtension(app.engineCommands.get());
    app.profiles->restoreSession();
    if (!app.opt.hwIn.empty()) app.commands->assignStripDevice(0, app.opt.hwIn);
    if (!app.opt.a1.empty()) app.commands->assignBusDevice(busA1, app.opt.a1);

    spa_source* timer = pw_loop_add_timer(loop, &onTimer, &app);
    timespec interval{0, 1'000'000'000 / kTicksPerSecond};
    pw_loop_update_timer(loop, timer, &interval, &interval, false);

    std::printf("SpudMix engine running: inputs H1-H5, V1-V3; buses A1-A5, B1-B3.%s\n"
                "Control socket: %s\n",
                app.opt.seconds > 0 ? "" : " Ctrl+C to stop.", app.control->path().c_str());
    pw_main_loop_run(app.loop);
    std::puts("\nSpudMix engine stopped; virtual devices removed.");
    return app.fatal ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    const auto opt = parseArgs(argc, argv);
    if (!opt) return 2;

    pw_init(&argc, &argv);
    int code = 1;
    try {
        App app;
        app.opt = *opt;
        code = run(app);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "spudmix: %s\n", e.what());
    }
    pw_deinit();
    return code;
}
