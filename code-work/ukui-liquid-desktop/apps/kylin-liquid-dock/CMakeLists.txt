cmake_minimum_required(VERSION 3.16)
project(KylinLiquidDock LANGUAGES CXX)
set(CMAKE_AUTOMOC ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(CTest)
set(KYLIN_LIQUID_DOCK_QT_SDK_ROOT
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../ukui-fences-source-20260508_211431/ukui-fences-v0.4.0/.local-deps"
    CACHE PATH "Qt5 SDK root used when system development files are unavailable")
find_package(Qt5 QUIET COMPONENTS Core Gui Widgets DBus)
if(NOT Qt5_FOUND)
    list(PREPEND CMAKE_PREFIX_PATH
        "${KYLIN_LIQUID_DOCK_QT_SDK_ROOT}/root/usr/lib/${CMAKE_LIBRARY_ARCHITECTURE}/cmake")
    find_package(Qt5 REQUIRED COMPONENTS Core Gui Widgets DBus)
endif()
find_path(UKUI_LIQUID_GL_INCLUDE_DIR GL/gl.h HINTS "${KYLIN_LIQUID_DOCK_QT_SDK_ROOT}/root/usr/include")
add_subdirectory(../../shared/liquid-glass liquid-glass)
find_path(X11_INCLUDE_DIR X11/Xlib.h HINTS "${KYLIN_LIQUID_DOCK_QT_SDK_ROOT}/root/usr/include" REQUIRED)
find_path(XCB_INCLUDE_DIR xcb/xcb.h HINTS "${KYLIN_LIQUID_DOCK_QT_SDK_ROOT}/root/usr/include" ${UKUI_LIQUID_GL_INCLUDE_DIR} REQUIRED)
find_library(X11_LIBRARY NAMES X11 libX11.so.6 REQUIRED)
find_library(XCB_LIBRARY NAMES xcb libxcb.so.1 REQUIRED)
qt5_add_resources(QILIN_SPRITES ../ukui-panel-liquid/art/start-qilin/sprites.qrc)

set(DOCK_SOURCES
    src/main.cpp
    src/DockWindow.cpp
    src/DockFaces.cpp
    src/PanelStrutManager.cpp
    src/EwmhWindowTracker.cpp
    src/TrayHostService.cpp
    src/PopupBridge.cpp
    ../../shared/desktop-launch/DesktopLaunchCompat.cpp
    ../ukui-panel-liquid/src/WallpaperBackdrop.cpp
    ../ukui-panel-liquid/src/StartQilin.cpp
    ../ukui-panel-liquid/src/StartQilinScenes.cpp
    ../ukui-panel-liquid/src/StationMetrics.cpp
    ${QILIN_SPRITES}
)

add_executable(kylin-liquid-dock ${DOCK_SOURCES})
target_include_directories(kylin-liquid-dock PRIVATE
    src
    ../../shared/crash-guard
    ../../shared/liquid-glass/src
    ../../shared/desktop-launch
    ../ukui-panel-liquid/src
    ${X11_INCLUDE_DIR}
    ${XCB_INCLUDE_DIR}
)
target_link_options(kylin-liquid-dock PRIVATE -rdynamic)
target_link_libraries(kylin-liquid-dock PRIVATE
    ukui-liquid-optics
    Qt5::Widgets
    Qt5::DBus
    ${X11_LIBRARY}
    ${XCB_LIBRARY}
)
install(TARGETS kylin-liquid-dock RUNTIME DESTINATION bin)

add_executable(liquid-dock-strut-test tests/strut_manager_test.cpp)
target_include_directories(liquid-dock-strut-test PRIVATE src)
add_test(NAME liquid-dock-strut COMMAND liquid-dock-strut-test)

add_executable(liquid-dock-ewmh-test tests/ewmh_tracker_test.cpp)
target_include_directories(liquid-dock-ewmh-test PRIVATE src)
target_link_libraries(liquid-dock-ewmh-test PRIVATE Qt5::Core)
add_test(NAME liquid-dock-ewmh COMMAND liquid-dock-ewmh-test)
set_tests_properties(liquid-dock-ewmh PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(liquid-dock-policy-test tests/policy_test.cpp)
target_include_directories(liquid-dock-policy-test PRIVATE src)
target_link_libraries(liquid-dock-policy-test PRIVATE Qt5::Core Qt5::Gui Qt5::Widgets Qt5::DBus)
add_test(NAME liquid-dock-policy COMMAND liquid-dock-policy-test)
set_tests_properties(liquid-dock-policy PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
