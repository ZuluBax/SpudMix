#!/usr/bin/env bash
# Runs the QML (window) tests: the real QML files plus fake engine objects,
# driven with simulated mouse input, without a screen.
#   tests/qml/run.sh [qmltestrunner]
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
RUNNER="${1:-qmltestrunner}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
MOD="$WORK/SpudMix"
mkdir -p "$MOD"
cp "$HERE/../../src/gui/qml/"*.qml "$HERE/mocks/"*.qml "$MOD/"
{
  echo "module SpudMix"
  for f in "$MOD"/*.qml; do
    n="$(basename "$f" .qml)"
    case "$n" in Theme|EngineClient|Hotkeys|Autostart) echo "singleton $n 1.0 $n.qml" ;; *) echo "$n 1.0 $n.qml" ;; esac
  done
} > "$MOD/qmldir"
QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-offscreen}" "$RUNNER" -import "$WORK" -input "$HERE/tst_mixer_window.qml"
