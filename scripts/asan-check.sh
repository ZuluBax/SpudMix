#!/usr/bin/env bash
# Build with AddressSanitizer + UBSan and run all tests (unit + end-to-end).
# Catches memory bugs (use-after-free, overflows, leaks) that normal tests miss.
set -euo pipefail
SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
A="$HOME/.cache/spudmix-asan"
distrobox enter spudmix-dev -- bash -c "
  set -e
  export ASAN_OPTIONS=detect_leaks=1 LSAN_OPTIONS=suppressions='$SRC/tests/asan/lsan.supp'
  cmake -S '$SRC' -B '$A' -G Ninja -DCMAKE_BUILD_TYPE=Debug -Wno-dev \
    -DCMAKE_CXX_FLAGS='-fsanitize=address,undefined -fno-omit-frame-pointer' >/dev/null
  cmake --build '$A'
  ctest --test-dir '$A' --output-on-failure
  python3 -I '$SRC/tests/integration/control_test.py' '$A/spudmix-engine'
  python3 -I '$SRC/tests/integration/routing_test.py' '$A/spudmix-engine'
  python3 -I '$SRC/tests/integration/effects_test.py' '$A/spudmix-engine'
  python3 -I '$SRC/tests/integration/stage5_test.py' '$A/spudmix-engine'
  python3 -I '$SRC/tests/integration/app_placement_test.py' '$A/app_placement_probe'
  # service_test.sh is not run here: systemd-run starts the unit on the HOST,
  # which has no ASan runtime. Run it with the normal build instead.
  '$SRC/tests/integration/passthrough_test.sh' '$A/spudmix-engine'
"
echo "ASan/UBSan check passed."
