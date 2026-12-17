#!/bin/sh
# Install kylin-liquid-dock into the user prefix. Never touches /usr/bin/ukui-panel.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
BIN="$HOME/.local/bin"
build="$ROOT/build"
if [ ! -x "$build/kylin-liquid-dock" ]; then
    echo "missing $build/kylin-liquid-dock; configure and build first" >&2
    exit 1
fi
install -d "$BIN"
install -m 0755 "$build/kylin-liquid-dock" "$BIN/kylin-liquid-dock"
echo "Installed $BIN/kylin-liquid-dock"
