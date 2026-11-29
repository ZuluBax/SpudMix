// Unit tests for the "keep apps on their strip" decision (no PipeWire needed).
#include "routing/AppPlacement.hpp"

#include <cstdio>

namespace {
int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                 \
        }                                                               \
    } while (0)

using spudmix::OwnDevices;
using spudmix::retargetByName;

void testRewritesOurDevicesByNumber() {
    OwnDevices own;
    own.byId[240] = "spudmix_v3";
    own.bySerial[16531] = "spudmix_v3";
    own.bySerial[16529] = "spudmix_v1";
    // pactl / KDE store the serial in target.object and the id in target.node.
    CHECK(retargetByName("target.object", "16531", own) == "spudmix_v3");
    CHECK(retargetByName("target.node", "240", own) == "spudmix_v3");
    CHECK(retargetByName("target.object", "240", own) == "spudmix_v3");  // older clients put the id there
    CHECK(retargetByName("target.object", "16529", own) == "spudmix_v1");
}

void testLeavesEverythingElseAlone() {
    OwnDevices own;
    own.byId[240] = "spudmix_v3";
    own.bySerial[16531] = "spudmix_v3";
    CHECK(!retargetByName("target.object", "spudmix_v3", own));  // already a name: no loop
    CHECK(!retargetByName("target.object", "999", own));         // someone else's device (speakers...)
    CHECK(!retargetByName("target.node", "16531", own));         // a serial is not an id
    CHECK(!retargetByName("default.audio.sink", "16531", own));  // other keys
    CHECK(!retargetByName("target.object", "", own));
    CHECK(!retargetByName("target.object", nullptr, own));       // deleted entry
    CHECK(!retargetByName(nullptr, "16531", own));
    CHECK(!retargetByName("target.object", "-1", own));
    CHECK(!retargetByName("target.object", "12a", own));
    CHECK(!retargetByName("target.object", "99999999999999999999999", own));  // overflow
}
}  // namespace

int main() {
    testRewritesOurDevicesByNumber();
    testLeavesEverythingElseAlone();
    if (failures == 0) std::puts("All app placement tests passed.");
    return failures == 0 ? 0 : 1;
}
