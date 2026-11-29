// Runs AppPlacement for a few seconds with a test device prefix, for the live
// test tests/integration/app_placement_test.py. Prints how many targets it
// rewrote. Usage: app_placement_probe <prefix> <seconds>
#include "routing/AppPlacement.hpp"

#include <pipewire/pipewire.h>

#include <cstdio>
#include <cstdlib>
#include <string>

int main(int argc, char* argv[]) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: %s <prefix> <seconds>\n", argv[0]);
        return 2;
    }
    pw_init(&argc, &argv);
    pw_main_loop* loop = pw_main_loop_new(nullptr);
    pw_context* context = pw_context_new(pw_main_loop_get_loop(loop), nullptr, 0);
    pw_core* core = pw_context_connect(context, nullptr, 0);
    if (core == nullptr) {
        std::fprintf(stderr, "cannot connect to PipeWire\n");
        return 1;
    }
    unsigned rewrites = 0;
    {
        spudmix::AppPlacement placement(core, argv[1]);
        spa_source* timer = pw_loop_add_timer(pw_main_loop_get_loop(loop),
                                              [](void* d, std::uint64_t) { pw_main_loop_quit(static_cast<pw_main_loop*>(d)); }, loop);
        timespec t{std::atoi(argv[2]), 0};
        pw_loop_update_timer(pw_main_loop_get_loop(loop), timer, &t, nullptr, false);
        std::printf("ready\n");
        std::fflush(stdout);
        pw_main_loop_run(loop);
        rewrites = placement.rewrites();
    }
    std::printf("rewrites=%u\n", rewrites);
    pw_core_disconnect(core);
    pw_context_destroy(context);
    pw_main_loop_destroy(loop);
    pw_deinit();
    return 0;
}
