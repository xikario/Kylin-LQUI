#!/bin/bash
# Build from a clean export without invoking any installer or changing the session.
set -euo pipefail
code=$(cd -- "$(dirname -- "$0")/.." && pwd)
sdk=${LQUI_SDK_ROOT:-$(dirname "$code")/dependencies}
output=${1:?usage: build_core.sh NEW_BUILD_DIR [input|fences|panel|launcher|dock|ai-station|ai-space ...]}
shift
mkdir -p "$output"
output=$(realpath "$output")
if (( $# == 0 )); then set -- input fences panel launcher dock; fi
args=(-DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF)
cc_bin=${CC:-gcc}
if command -v "$cc_bin" >/dev/null 2>&1; then
    multiarch=$("$cc_bin" -dumpmachine)
else
    multiarch=$(uname -m)-linux-gnu
fi
qt="$sdk/x11-compat-sdk/usr/lib/$multiarch/cmake"
inc="$sdk/ukui-qt5-sdk/usr/include"
if [[ -f "$qt/Qt5/Qt5Config.cmake" && -d "$inc/GL" ]]; then
    args+=("-DCMAKE_PREFIX_PATH=$qt" "-DCMAKE_INCLUDE_PATH=$inc;$sdk/x11-compat-sdk/usr/include" "-DUKUI_LIQUID_GL_INCLUDE_DIR=$inc" "-DUKUI_FENCES_GL_INCLUDE_DIR=$inc" "-DKAISHICAIDAN_GL_INCLUDE_DIR=$inc")
fi
for name in "$@"; do
    case "$name" in
        input) project=fcitx-liquid-panel; targets=(fcitx-liquid-panel) ;;
        fences) project=ukui-liquid-desktop/apps/ukui-fences; targets=(ukui-fences liquid-popup-preview liquid-topbar) ;;
        panel) project=ukui-liquid-desktop/apps/ukui-panel-liquid; targets=(ukuiliquidpanel lqui-calendar-geometry-bridge lqui-panel-dbus-guard lqui-panel-material-worker ukui-liquid-effects-trial lqui-glass-bridge) ;;
        launcher) project=ukui-liquid-desktop/apps/ukui-kaishicaidan-v2; targets=(ukui-kaishicaidan-v2) ;;
        dock) project=ukui-liquid-desktop/apps/kylin-liquid-dock; targets=(kylin-liquid-dock) ;;
        ai-station) project=liquid-cli; targets=(liquid-cli liquid-cli-session) ;;
        ai-space) project=ai-space; targets=(ai-space) ;;
        *) echo "Unknown component: $name" >&2; exit 2 ;;
    esac
    cmake -S "$code/$project" -B "$output/$name" "${args[@]}"
    # The Fences install rules also ship the popup preview and resource bar.
    cmake --build "$output/$name" --target "${targets[@]}" --parallel "${JOBS:-4}"
done
