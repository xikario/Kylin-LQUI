#!/bin/sh
# One-click rollback from Fences systemd takeover to native Peony desktop.
set -eu

exec /usr/bin/python3 "$HOME/.local/libexec/ukui-liquid-desktop/session_bridge.py" --restore
