// spudmix-engine: Stage 1 prototype of the SpudMix audio engine (command line only).
//
// Builds this graph (H1 is optional, A1 is optional):
//
//   [hardware mic --hw-in] --> H1 strip --+--------------------> B1 bus --> "SpudMix B1" (virtual mic)
//   apps --> "SpudMix V1" --> V1 strip ---+--> A1 bus --> [speakers/headset --a1]
//                                         +--> B1 bus
//
// Run `spudmix-engine --help` for usage.
#include "api/CommandHandler.hpp"
#include "api/ControlServer.hpp"
#include "audio/EngineNode.hpp"
#include "audio/MixerCore.hpp"
#include "devices/GraphRegistry.hpp"
#include "routing/LinkManager.hpp"
#include "routing/VirtualDevice.hpp"

#include <pipewire/pipewire.h>
#include <spa/utils/result.h>

#include <unistd.h>

#include <algorithm>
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

constexpr const char* kVirtualInputName = "spudmix_v1";
constexpr const char* kVirtualOutputName = "spudmix_b1";
constexpr int kTicksPerSecond = 30;  // meter rate for the GUI
constexpr int kConsoleEveryTicks = 8;

struct Options {
    bool list = false;
    bool quiet = false;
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
        "  --help            Show this help\n"
        "\n"
        "Creates virtual devices \"SpudMix V1\" (play audio into it) and\n"
        "\"SpudMix B1\" (record from it, e.g. as a Discord microphone).\n"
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
    std::unique_ptr<VirtualDevice> virtualIn;
    std::unique_ptr<VirtualDevice> virtualOut;
    std::unique_ptr<EngineNode> engine;
    std::unique_ptr<LinkManager> links;
    std::unique_ptr<CommandHandler> commands;
    std::unique_ptr<ControlServer> control;
    std::vector<std::string> stripNames;
    std::vector<std::string> busNames;
    std::vector<float> consoleStripDb;  // loudest level since the last console line
    std::vector<float> consoleBusDb;

    ~App() {
        control.reset();
        links.reset();
        engine.reset();
        virtualOut.reset();
        virtualIn.reset();
        graph.reset();
        if (core != nullptr) {
            spa_hook_remove(&coreListener);
            pw_core_disconnect(core);
        }
        if (context != nullptr) pw_context_destroy(context);
        if (loop != nullptr) pw_main_loop_destroy(loop);
    }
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

    // The only reader of the mixer's peak meters; everyone else gets this snapshot.
    const nlohmann::json meters = app->commands->takeMeters();
    app->control->sendMeters(meters);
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

    if (app.opt.list) {
        app.syncSeq = pw_core_sync(app.core, PW_ID_CORE, 0);  // "done" fires once the registry is complete
        pw_main_loop_run(app.loop);
        printDevices(*app.graph);
        return 0;
    }

    // Stage 1 layout: two strips, two buses.
    app.stripNames = {"H1", "V1"};
    app.busNames = {"A1", "B1"};
    app.mixer = std::make_unique<MixerCore>(app.stripNames.size(), app.busNames.size());
    app.mixer->setRoute(0, 1, true);  // H1 -> B1 (mic to virtual mic; not to speakers, to avoid feedback)
    app.mixer->setRoute(1, 0, true);  // V1 -> A1
    app.mixer->setRoute(1, 1, true);  // V1 -> B1

    app.consoleStripDb.assign(app.stripNames.size(), kMinDb);
    app.consoleBusDb.assign(app.busNames.size(), kMinDb);

    // Control socket first: it is also the single-instance lock, so a second
    // engine stops here before creating duplicate virtual devices.
    app.commands = std::make_unique<CommandHandler>(*app.mixer, app.stripNames, app.busNames);
    app.control = std::make_unique<ControlServer>(loop, *app.commands, ControlServer::defaultSocketPath());

    app.virtualIn = std::make_unique<VirtualDevice>(app.core, VirtualKind::Input, kVirtualInputName, "SpudMix V1");
    app.virtualOut = std::make_unique<VirtualDevice>(app.core, VirtualKind::Output, kVirtualOutputName, "SpudMix B1");
    app.engine = std::make_unique<EngineNode>(app.core, *app.mixer, app.stripNames, app.busNames);

    app.links = std::make_unique<LinkManager>(app.core, *app.graph);
    app.links->want({{kVirtualInputName, "monitor_"}, {EngineNode::kNodeName, "V1_in_"}});
    app.links->want({{EngineNode::kNodeName, "B1_out_"}, {kVirtualOutputName, ""}});
    if (!app.opt.hwIn.empty()) app.links->want({{app.opt.hwIn, ""}, {EngineNode::kNodeName, "H1_in_"}});
    if (!app.opt.a1.empty()) app.links->want({{EngineNode::kNodeName, "A1_out_"}, {app.opt.a1, ""}});
    app.graph->setOnChange([&app] { app.links->reconcile(); });

    spa_source* timer = pw_loop_add_timer(loop, &onTimer, &app);
    timespec interval{0, 1'000'000'000 / kTicksPerSecond};
    pw_loop_update_timer(loop, timer, &interval, &interval, false);

    std::printf("SpudMix engine running. Play audio to \"SpudMix V1\"; record from \"SpudMix B1\".%s\n"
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
