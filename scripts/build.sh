#!/usr/bin/env bash
# Configure, build and unit-test SpudMix inside the spudmix-dev distrobox.
# Build output goes to ~/.cache/spudmix-build, NOT the Google Drive-synced source folder.
set -euo pipefail

SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="${SPUDMIX_BUILD_DIR:-$HOME/.cache/spudmix-build}"

run() {
  if [[ -f /run/.containerenv ]]; then
    bash -c "$1"                                  # already inside the container
  else
    distrobox enter spudmix-dev -- bash -c "$1"   # from the Bazzite host
  fi
}

run "cmake -S '$SRC' -B '$BUILD' -G Ninja && cmake --build '$BUILD' && ctest --test-dir '$BUILD' --output-on-failure"
echo "Built: $BUILD/spudmix-engine"
