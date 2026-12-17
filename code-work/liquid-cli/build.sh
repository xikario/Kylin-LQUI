#!/usr/bin/env bash
set -euo pipefail
task_root="$(cd "$(dirname "$0")" && pwd)"
desktop_root="${LIQUID_DESKTOP_ROOT:-$task_root/../ukui-liquid-desktop}"
cmake_args=(-S "$task_root" -B "$task_root/build" -DCMAKE_BUILD_TYPE=Release -DLIQUID_DESKTOP_ROOT="$desktop_root")
if [ -f "$desktop_root/apps/ukui-fences/build/CMakeCache.txt" ]; then
  qt_dir="$(sed -n 's/^Qt5_DIR:PATH=//p' "$desktop_root/apps/ukui-fences/build/CMakeCache.txt")"
  if [ -n "$qt_dir" ]; then cmake_args+=(-DQt5_DIR="$qt_dir"); fi
  gl_include="$(sed -n 's/^UKUI_FENCES_GL_INCLUDE_DIR:PATH=//p' "$desktop_root/apps/ukui-fences/build/CMakeCache.txt")"
  if [ -n "$gl_include" ]; then cmake_args+=(-DUKUI_LIQUID_GL_INCLUDE_DIR="$gl_include"); fi
fi
cmake "${cmake_args[@]}"
cmake --build "$task_root/build" -j2
