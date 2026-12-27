#!/bin/bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd "${ROOT_DIR}/../.." && pwd)"
BUILD_DIR="${ROOT_DIR}/build"
QMAKE_BIN="$(command -v qmake || command -v qmake-qt5 || true)"
VENDOR_QT="${PROJECT_DIR}/vendor/extract/qt"
VENDOR_PEONY="${PROJECT_DIR}/vendor/extract/libpeony-dev"
VENDOR_MOC="${VENDOR_QT}/usr/lib/qt5/bin/moc"

mkdir -p "$BUILD_DIR"

if [ -n "$QMAKE_BIN" ]; then
    cd "$BUILD_DIR"
    "$QMAKE_BIN" ../peony-copy-path.pro
    make -j"$(nproc)"
elif [ -x "$VENDOR_MOC" ] && [ -d "${VENDOR_QT}/usr/include/aarch64-linux-gnu/qt5" ]; then
    QT_INC="${VENDOR_QT}/usr/include/aarch64-linux-gnu/qt5"
    PEONY_INC="${VENDOR_PEONY}/usr/include/peony-qt"
    MOC_CPP="${BUILD_DIR}/moc_copy-path-plugin.cpp"

    "$VENDOR_MOC" \
        -I"${QT_INC}" \
        -I"${QT_INC}/QtCore" \
        -I"${QT_INC}/QtGui" \
        -I"${QT_INC}/QtWidgets" \
        -I"${PEONY_INC}" \
        "${ROOT_DIR}/src/copy-path-plugin.h" \
        -o "$MOC_CPP"

    g++ -std=c++11 -fPIC -shared \
        -DQT_NO_DEBUG -DQT_PLUGIN -DQT_WIDGETS_LIB -DQT_GUI_LIB -DQT_CORE_LIB \
        -I"${ROOT_DIR}/src" \
        -I"${PEONY_INC}" \
        -I"${QT_INC}" \
        -I"${QT_INC}/QtCore" \
        -I"${QT_INC}/QtGui" \
        -I"${QT_INC}/QtWidgets" \
        "${ROOT_DIR}/src/copy-path-plugin.cpp" \
        "$MOC_CPP" \
        -o "${BUILD_DIR}/libpeony-copy-path.so" \
        /usr/lib/aarch64-linux-gnu/libpeony.so.3 \
        /usr/lib/aarch64-linux-gnu/libQt5Widgets.so.5 \
        /usr/lib/aarch64-linux-gnu/libQt5Gui.so.5 \
        /usr/lib/aarch64-linux-gnu/libQt5Core.so.5
else
    cat >&2 <<'EOF'
缺少 Qt/Peony 构建工具，当前系统还不能编译 Peony Qt 插件。

请先安装构建依赖：
  sudo apt install libpeony-dev qtbase5-dev qtbase5-dev-tools qt5-qmake g++

或者先运行 Peony Manager 项目内的依赖准备流程，确保 vendor/extract/qt 中存在 moc 和 Qt 头文件。
EOF
    exit 2
fi

if [ -f "${BUILD_DIR}/libpeony-copy-path.so" ]; then
    echo "${BUILD_DIR}/libpeony-copy-path.so"
else
    echo "构建结束，但没有找到 libpeony-copy-path.so" >&2
    exit 1
fi
