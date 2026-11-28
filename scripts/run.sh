#!/usr/bin/env bash
# Start the SpudMix engine (in the background) and open the mixer window.
# Extra arguments go to the engine, e.g.:  scripts/run.sh --a1 <speaker-node> --hw-in <mic-node>
# Closing the window leaves the engine running; stop it with:  pkill -x spudmix-engine
set -euo pipefail
BUILD="${SPUDMIX_BUILD_DIR:-$HOME/.cache/spudmix-build}"
if ! pgrep -x spudmix-engine >/dev/null; then
  "$BUILD/spudmix-engine" --quiet "$@" &
  sleep 1
fi
# The GUI links against the container's Qt 6, so it runs inside spudmix-dev.
exec distrobox enter spudmix-dev -- "$BUILD/spudmix"
