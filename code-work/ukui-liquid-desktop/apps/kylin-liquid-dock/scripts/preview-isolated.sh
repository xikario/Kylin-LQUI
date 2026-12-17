#!/bin/bash
# No panel switch, real session bus, autostart files or user configuration.
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
out=$(realpath -m "${1:-$root/build/preview}")
mkdir -p "$out"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
export HOME=$tmp XDG_CONFIG_HOME=$tmp/config XDG_DATA_HOME=$tmp/data XDG_STATE_HOME=$tmp/state XDG_CACHE_HOME=$tmp/cache XDG_RUNTIME_DIR=$tmp
export GSETTINGS_BACKEND=memory QT_QPA_PLATFORM=xcb QT_QPA_PLATFORMTHEME= QT_SCALE_FACTOR=1 QT_AUTO_SCREEN_SCALE_FACTOR=0 QT_IM_MODULE=compose UKUI_LIQUID_GLASS_NO_GL=1
unset SESSION_MANAGER DBUS_SESSION_BUS_ADDRESS LD_PRELOAD QT_PLUGIN_PATH
xvfb-run -a -s '-screen 0 1920x1080x24' dbus-run-session -- /usr/bin/python3 -B "$root/tests/preview_isolated.py" "$root/build/kylin-liquid-dock" "$out"
