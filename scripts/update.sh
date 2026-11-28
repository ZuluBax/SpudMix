#!/usr/bin/env bash
# Update SpudMix from GitHub: pull, build, test, install, restart the engine.
# Stops at the first problem, so a broken update never replaces a working install.
set -euo pipefail
SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$SRC"
if [[ -n "$(git status --porcelain)" ]]; then
  echo "You have local changes; commit or stash them first." >&2
  exit 1
fi
git pull --ff-only
./scripts/build.sh          # includes the unit tests
./scripts/install.sh
