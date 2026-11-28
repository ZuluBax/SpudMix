#!/usr/bin/env bash
# Remove SpudMix for the current user. Settings in ~/.config/spudmix are kept
# unless you add --purge.
set -euo pipefail
UNIT_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user"
DATA="${XDG_DATA_HOME:-$HOME/.local/share}"
if [[ -z "${SPUDMIX_NO_SYSTEMD:-}" ]]; then
  systemctl --user disable --now spudmix-engine.service 2>/dev/null || true
fi
rm -f "$HOME/.local/bin/spudmix-engine" "$HOME/.local/bin/spudmix" "$UNIT_DIR/spudmix-engine.service" \
      "$DATA/applications/spudmix.desktop" "$DATA/icons/hicolor/scalable/apps/spudmix.svg"
[[ -z "${SPUDMIX_NO_SYSTEMD:-}" ]] && systemctl --user daemon-reload
if [[ "${1:-}" == "--purge" ]]; then
  rm -rf "${XDG_CONFIG_HOME:-$HOME/.config}/spudmix"
  echo "SpudMix and its settings removed."
else
  echo "SpudMix removed. Your settings are still in ${XDG_CONFIG_HOME:-$HOME/.config}/spudmix (use --purge to delete them)."
fi
