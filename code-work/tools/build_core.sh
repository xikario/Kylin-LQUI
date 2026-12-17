#!/bin/bash
# Build from a clean export without invoking any installer or changing the session.
set -euo pipefail
code=$(cd -- "$(dirname -- "$0")/.." && pwd)
sdk=${LQUI_SDK_ROOT:-$(dirname "$code")/dependencies}
output=${1:?usage: build_core.sh NEW_BUILD_DIR [input|fences|panel|launcher|dock ...]}
shift
mkdir -p "$output"
output=$(realpath "$output")
if (( $# == 0 )); then set -- input fences panel launcher dock; fi
args=(-DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF)
qt="$sdk/x11-compat-sdk/usr/lib/$(gcc -dumpmachine)/cmake"
inc="$sdk/ukui-qt5-sdk/usr/include"
if [[ -f "$qt/Qt5/Qt5Config.cmake" && -d "$inc/GL" ]]; then
    args+=("-DCMAKE_PREFIX_PATH=$qt" "-DCMAKE_INCLUDE_PATH=$inc;$sdk/x11-compat-sdk/usr/include" "-DUKUI_LIQUID_GL_INCLUDE_DIR=$inc")
fi
for name in "$@"; do
    case "$name" in
        input) project=fcitx-liquid-panel; target=fcitx-liquid-panel ;;
        fences) project=ukui-liquid-desktop/apps/ukui-fences; target=ukui-fences ;;
        panel) project=ukui-liquid-desktop/apps/ukui-panel-liquid; target=ukuiliquidpanel ;;
        launcher) project=ukui-liquid-desktop/apps/ukui-kaishicaidan-v2; target=ukui-kaishicaidan-v2 ;;
        dock) project=ukui-liquid-desktop/apps/kylin-liquid-dock; target=kylin-liquid-dock ;;
        *) echo "Unknown component: $name" >&2; exit 2 ;;
    esac
    cmake -S "$code/$project" -B "$output/$name" "${args[@]}"
    cmake --build "$output/$name" --target "$target" --parallel "${JOBS:-4}"
done
