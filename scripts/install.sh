#!/usr/bin/env bash
# Install SpudMix for the current user only (no root; fine on Bazzite / immutable systems).
#
#   scripts/install.sh               install / update the files
#   scripts/install.sh --autostart   ...and start the engine now and at every login
#
# Installs: ~/.local/bin/{spudmix-engine,spudmix}, a systemd user service,
# a menu entry and an icon. Settings stay in ~/.config/spudmix/.
set -euo pipefail

SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="${SPUDMIX_BUILD_DIR:-$HOME/.cache/spudmix-build}"
BIN="$HOME/.local/bin"
UNIT_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user"
APPS="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
ICONS="${XDG_DATA_HOME:-$HOME/.local/share}/icons/hicolor/scalable/apps"
AUTOSTART=0
[[ "${1:-}" == "--autostart" ]] && AUTOSTART=1

for f in spudmix-engine spudmix; do
  [[ -x "$BUILD/$f" ]] || { echo "Missing $BUILD/$f. Run scripts/build.sh first." >&2; exit 1; }
done

mkdir -p "$BIN" "$UNIT_DIR" "$APPS" "$ICONS"
# Only restart a running engine if the engine itself changed: a restart briefly
# cuts all sound that goes through SpudMix (often the whole PC's sound).
ENGINE_CHANGED=1
cmp -s "$BUILD/spudmix-engine" "$BIN/spudmix-engine" 2>/dev/null && ENGINE_CHANGED=0
# install -m: atomic-ish replace, so a running engine keeps its old binary until restart.
install -m 0755 "$BUILD/spudmix-engine" "$BIN/spudmix-engine"
install -m 0755 "$BUILD/spudmix" "$BIN/spudmix"
install -m 0644 "$SRC/packaging/spudmix-engine.service" "$UNIT_DIR/spudmix-engine.service"
sed "s|@BINDIR@|$BIN|g" "$SRC/packaging/spudmix.desktop" > "$APPS/spudmix.desktop"
chmod 0644 "$APPS/spudmix.desktop"
install -m 0644 "$SRC/resources/spudmix.svg" "$ICONS/spudmix.svg"
# Let KDE pick up the menu entry and icon straight away (harmless elsewhere).
command -v kbuildsycoca6 >/dev/null 2>&1 && kbuildsycoca6 >/dev/null 2>&1 || true
# Running KDE programs (taskbar, window manager) keep icons in memory; this
# standard signal makes them reload, so a new logo shows without logging out.
command -v dbus-send >/dev/null 2>&1 && \
  dbus-send --session --type=signal /KIconLoader org.kde.KIconLoader.iconChanged int32:0 2>/dev/null || true

if [[ -z "${SPUDMIX_NO_SYSTEMD:-}" ]]; then
  systemctl --user daemon-reload
  if (( AUTOSTART )); then
    systemctl --user enable --now spudmix-engine.service
    echo "Engine enabled: it runs now and at every login."
  elif systemctl --user is-active --quiet spudmix-engine.service; then
    if (( ENGINE_CHANGED )); then
      systemctl --user restart spudmix-engine.service
      echo "Engine restarted with the new version."
    else
      echo "Engine unchanged: left running (no sound interruption)."
    fi
  fi
fi
echo "SpudMix $("$BIN/spudmix-engine" --version | cut -d' ' -f2) installed to $BIN."
echo "Open it from your app menu (SpudMix), or run: spudmix"
(( AUTOSTART )) || systemctl --user is-enabled --quiet spudmix-engine.service 2>/dev/null || echo "Start the engine with: systemctl --user start spudmix-engine   (add --autostart to install.sh to start at login)"
