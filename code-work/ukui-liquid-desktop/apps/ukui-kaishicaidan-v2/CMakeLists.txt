cmake_minimum_required(VERSION 3.16)
project(ukui-kaishicaidan-v2 VERSION 0.2.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CTest)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_SKIP_BUILD_RPATH ON)

set(KAISHICAIDAN_QT_SDK_ROOT
    "${CMAKE_SOURCE_DIR}/.local-deps"
    CACHE PATH "Qt5 SDK root used when system development files are unavailable")

find_package(Qt5 QUIET COMPONENTS Core Gui Widgets DBus)
if(NOT Qt5_FOUND)
    list(PREPEND CMAKE_PREFIX_PATH
        "${KAISHICAIDAN_QT_SDK_ROOT}/root/usr/lib/${CMAKE_LIBRARY_ARCHITECTURE}/cmake")
    find_package(Qt5 REQUIRED COMPONENTS Core Gui Widgets DBus)
endif()

find_path(X11_INCLUDE_DIR X11/Xlib.h
    HINTS "${KAISHICAIDAN_QT_SDK_ROOT}/root/usr/include")
find_library(X11_LIBRARY
    NAMES X11 libX11.so.6
    HINTS
        "/lib/${CMAKE_LIBRARY_ARCHITECTURE}"
        "/usr/lib/${CMAKE_LIBRARY_ARCHITECTURE}")
if(NOT X11_INCLUDE_DIR OR NOT X11_LIBRARY)
    message(FATAL_ERROR "X11 development headers or runtime library were not found")
endif()

find_library(XTST_LIBRARY
    NAMES Xtst libXtst.so.6
    HINTS
        "/lib/${CMAKE_LIBRARY_ARCHITECTURE}"
        "/usr/lib/${CMAKE_LIBRARY_ARCHITECTURE}")
if(NOT XTST_LIBRARY)
    message(FATAL_ERROR "libXtst (X Record extension) was not found")
endif()

# Qt5's QOpenGLWidget headers include GL/gl.h. Some minimal Kylin SDKs ship
# the runtime libGL but omit the development header from the default include
# path, so allow an SDK-local header directory as a build-time hint.
find_path(KAISHICAIDAN_GL_INCLUDE_DIR GL/gl.h
    HINTS
        "${KAISHICAIDAN_GL_INCLUDE_DIR}"
        "/usr/include"
        "/usr/include/${CMAKE_LIBRARY_ARCHITECTURE}"
        "${KAISHICAIDAN_QT_SDK_ROOT}/root/usr/include")
if(NOT KAISHICAIDAN_GL_INCLUDE_DIR)
    message(FATAL_ERROR "GL/gl.h was not found; install OpenGL development headers or set KAISHICAIDAN_GL_INCLUDE_DIR")
endif()

set(LAUNCHER_SOURCES
    src/ClipboardHistory.cpp
    src/clipboard.qrc
    src/DesktopAppLaunch.cpp
    src/StartMenu.cpp
    src/StartButton.cpp
    src/KeyInterceptor.cpp
    src/TaskbarDetector.cpp
    src/AppRegistry.cpp
    src/RecentFiles.cpp
    src/SettingsDialog.cpp
    # Reuse Fences' cached icon/plate renderer, without a second implementation.
    ../../shared/icon-style/LiquidIconRenderer.cpp
    src/glass.qrc
    ../../shared/desktop-launch/DesktopLaunchCompat.cpp
    ../../shared/desktop-launch/TaskbarShortcut.cpp
)
add_executable(ukui-kaishicaidan-v2 src/main.cpp src/UkuiMenuCompat.h ${LAUNCHER_SOURCES})

target_compile_definitions(ukui-kaishicaidan-v2 PRIVATE
    UKUI_KAISHICAIDAN_V2=1
)

target_include_directories(ukui-kaishicaidan-v2 PRIVATE
    src/
    ${X11_INCLUDE_DIR}
    ${KAISHICAIDAN_GL_INCLUDE_DIR}
)

target_link_libraries(ukui-kaishicaidan-v2 PRIVATE
    Qt5::Core
    Qt5::Gui
    Qt5::Widgets
    Qt5::DBus
    ${X11_LIBRARY}
    ${XTST_LIBRARY}
)

# Build-only by default; installation is an explicit separate step.
option(BUILD_GLASS_TESTS "Build isolated glass rendering regression checks" OFF)
if(BUILD_GLASS_TESTS)
    add_executable(glass-render-test tests/glass-render-test.cpp
        src/glass.qrc)
    target_include_directories(glass-render-test PRIVATE src ${KAISHICAIDAN_GL_INCLUDE_DIR})
    target_link_libraries(glass-render-test PRIVATE Qt5::Core Qt5::Gui Qt5::Widgets)
endif()

# One shared implementation for launcher, fences, Smart Space and monitor.
set(UKUI_LIQUID_POPUP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/liquid-popup" CACHE PATH "Shared liquid popup source")
add_subdirectory("${UKUI_LIQUID_POPUP_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/liquid-popup")
target_link_libraries(ukui-kaishicaidan-v2 PRIVATE ukui-liquid-popup)
set(UKUI_LIQUID_GL_INCLUDE_DIR "${KAISHICAIDAN_GL_INCLUDE_DIR}")
add_subdirectory(../../shared/liquid-glass liquid-glass)
target_link_libraries(ukui-kaishicaidan-v2 PRIVATE ukui-liquid-optics)
if(TARGET glass-render-test)
    target_link_libraries(glass-render-test PRIVATE ukui-liquid-optics)
endif()


install(TARGETS ukui-kaishicaidan-v2 RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(PROGRAMS packaging/ukui-kaishicaidan-launcher DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES packaging/ukui-kaishicaidan.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES vendor/nextkde-glass/LICENSE vendor/nextkde-glass/README.md
    DESTINATION ${CMAKE_INSTALL_DOCDIR}/nextkde-glass)

if(BUILD_TESTING)
    find_package(Qt5 REQUIRED COMPONENTS Test)
    add_executable(launcher-start-button-context-test tests/start_button_context_test.cpp ${LAUNCHER_SOURCES})
    target_compile_definitions(launcher-start-button-context-test PRIVATE UKUI_KAISHICAIDAN_V2=1)
    target_include_directories(launcher-start-button-context-test PRIVATE src ${X11_INCLUDE_DIR} ${KAISHICAIDAN_GL_INCLUDE_DIR})
    target_link_libraries(launcher-start-button-context-test PRIVATE Qt5::Test Qt5::Widgets Qt5::DBus ${X11_LIBRARY} ${XTST_LIBRARY} ukui-liquid-popup ukui-liquid-optics lqui-settings-bridge)
    add_test(NAME launcher-start-button-context COMMAND launcher-start-button-context-test)
    set_tests_properties(launcher-start-button-context PROPERTIES TIMEOUT 20
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;UKUI_LIQUID_GLASS_NO_GL=1;DBUS_SESSION_BUS_ADDRESS=disabled:")
    find_program(XVFB_RUN_EXECUTABLE xvfb-run)
    find_program(DBUS_RUN_SESSION_EXECUTABLE dbus-run-session)
    if(XVFB_RUN_EXECUTABLE AND DBUS_RUN_SESSION_EXECUTABLE)
        add_test(NAME launcher-start-button-context-x11 COMMAND ${XVFB_RUN_EXECUTABLE} -a -s "-screen 0 1280x720x24"
            ${DBUS_RUN_SESSION_EXECUTABLE} -- $<TARGET_FILE:launcher-start-button-context-test> waitsForReleaseAndPollsOutsideClick)
        set_tests_properties(launcher-start-button-context-x11 PROPERTIES TIMEOUT 20 ENVIRONMENT "QT_QPA_PLATFORM=xcb;UKUI_LIQUID_GLASS_NO_GL=1")
    endif()
    add_executable(launcher-metadata-test tests/metadata_test.cpp src/RecentFiles.cpp)
    target_include_directories(launcher-metadata-test PRIVATE src ${X11_INCLUDE_DIR} ${KAISHICAIDAN_GL_INCLUDE_DIR})
    target_link_libraries(launcher-metadata-test PRIVATE Qt5::Core Qt5::Gui ${X11_LIBRARY})
    add_test(NAME launcher-metadata COMMAND launcher-metadata-test)
endif()

if(BUILD_TESTING)
    add_executable(launcher-removal-query-test tests/removal_query_test.cpp ${LAUNCHER_SOURCES})
    target_compile_definitions(launcher-removal-query-test PRIVATE UKUI_KAISHICAIDAN_V2=1)
    target_include_directories(launcher-removal-query-test PRIVATE src ${X11_INCLUDE_DIR} ${KAISHICAIDAN_GL_INCLUDE_DIR} ../../shared/async-work)
    target_link_libraries(launcher-removal-query-test PRIVATE Qt5::Core Qt5::Gui Qt5::Widgets Qt5::DBus ${X11_LIBRARY} ${XTST_LIBRARY} ukui-liquid-popup ukui-liquid-optics lqui-settings-bridge)
    if(XVFB_RUN_EXECUTABLE AND DBUS_RUN_SESSION_EXECUTABLE)
        foreach(SCALE 1 1.5 2)
            add_test(NAME launcher-removal-query-${SCALE}
                COMMAND ${XVFB_RUN_EXECUTABLE} -a -s "-screen 0 2880x1800x24"
                    ${DBUS_RUN_SESSION_EXECUTABLE} -- $<TARGET_FILE:launcher-removal-query-test>)
            set_tests_properties(launcher-removal-query-${SCALE} PROPERTIES TIMEOUT 30
                ENVIRONMENT "QT_SCALE_FACTOR=${SCALE};QT_SCREEN_SCALE_FACTORS=1;UKUI_LIQUID_GLASS_NO_GL=1")
        endforeach()
    endif()
endif()

if(BUILD_TESTING AND XVFB_RUN_EXECUTABLE AND DBUS_RUN_SESSION_EXECUTABLE)
    add_executable(launcher-pointer-test tests/pointer_repaint_test.cpp ${LAUNCHER_SOURCES})
    target_compile_definitions(launcher-pointer-test PRIVATE UKUI_KAISHICAIDAN_V2=1)
    target_include_directories(launcher-pointer-test PRIVATE src ${X11_INCLUDE_DIR} ${KAISHICAIDAN_GL_INCLUDE_DIR} ../../shared/async-work)
    target_link_libraries(launcher-pointer-test PRIVATE Qt5::Core Qt5::Gui Qt5::Widgets Qt5::DBus ${X11_LIBRARY} ${XTST_LIBRARY} ukui-liquid-popup ukui-liquid-optics lqui-settings-bridge)
    add_test(NAME launcher-ipc-responsive COMMAND dbus-run-session -- /usr/bin/python3
        ${CMAKE_CURRENT_SOURCE_DIR}/../../shared/async-work/tests/delayed_services.py $<TARGET_FILE:launcher-pointer-test> --ipc-stall)
    set_tests_properties(launcher-ipc-responsive PROPERTIES TIMEOUT 12
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;UKUI_LIQUID_GLASS_NO_GL=1")
    add_test(NAME launcher-clipboard-history
        COMMAND ${XVFB_RUN_EXECUTABLE} -a ${DBUS_RUN_SESSION_EXECUTABLE} -- $<TARGET_FILE:launcher-pointer-test> --clipboard-history)
    set_tests_properties(launcher-clipboard-history PROPERTIES TIMEOUT 15
        ENVIRONMENT "UKUI_LIQUID_GLASS_NO_GL=1")
    find_program(GNOME_KEYRING_DAEMON gnome-keyring-daemon)
    if(GNOME_KEYRING_DAEMON)
        add_test(NAME launcher-clipboard-persistence
            COMMAND ${XVFB_RUN_EXECUTABLE} -a /usr/bin/python3
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/clipboard_archive_test.py $<TARGET_FILE:launcher-pointer-test>)
        set_tests_properties(launcher-clipboard-persistence PROPERTIES TIMEOUT 75
            ENVIRONMENT "UKUI_LIQUID_GLASS_NO_GL=1")
    endif()
    foreach(SCALE 1 1.5 2)
        add_test(NAME launcher-pointer-${SCALE}
            COMMAND ${XVFB_RUN_EXECUTABLE} -a -s "-screen 0 2880x1800x24"
                ${DBUS_RUN_SESSION_EXECUTABLE} -- $<TARGET_FILE:launcher-pointer-test>)
        set_tests_properties(launcher-pointer-${SCALE} PROPERTIES TIMEOUT 30
            ENVIRONMENT "QT_SCALE_FACTOR=${SCALE};QT_SCREEN_SCALE_FACTORS=1;UKUI_LIQUID_GLASS_NO_GL=1;KAISHICAIDAN_GLASS_FAST=1")
    endforeach()
endif()

if(BUILD_TESTING AND XVFB_RUN_EXECUTABLE AND DBUS_RUN_SESSION_EXECUTABLE)
    find_package(Python3 QUIET COMPONENTS Interpreter)
    find_program(XDOTOOL_EXECUTABLE xdotool)
    find_program(XWININFO_EXECUTABLE xwininfo)
    find_program(GDBUS_EXECUTABLE gdbus)
    if(Python3_FOUND AND XDOTOOL_EXECUTABLE AND XWININFO_EXECUTABLE AND GDBUS_EXECUTABLE)
        add_test(NAME launcher-native-menu-routing
            COMMAND ${XVFB_RUN_EXECUTABLE} -a -s "-screen 0 2880x1800x24"
                ${DBUS_RUN_SESSION_EXECUTABLE} -- ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/button-follow-test.py)
        set_tests_properties(launcher-native-menu-routing PROPERTIES TIMEOUT 45
            ENVIRONMENT "UKUI_KAISHICAIDAN_V2_BIN=$<TARGET_FILE:ukui-kaishicaidan-v2>;QT_SCALE_FACTOR=1.5;QT_SCREEN_SCALE_FACTORS=1;UKUI_LIQUID_GLASS_NO_GL=1")
        foreach(RECORD_MODE enabled disabled)
            set(RECORD_ARGS)
            if(RECORD_MODE STREQUAL "disabled")
                set(RECORD_ARGS "-extension RECORD")
            endif()
            add_test(NAME launcher-native-cold-${RECORD_MODE}
                COMMAND ${XVFB_RUN_EXECUTABLE} -a -s "-screen 0 2880x1800x24 ${RECORD_ARGS}"
                    ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/native_cold_activation_test.py)
            set_tests_properties(launcher-native-cold-${RECORD_MODE} PROPERTIES TIMEOUT 40
                ENVIRONMENT "UKUI_KAISHICAIDAN_V2_BIN=$<TARGET_FILE:ukui-kaishicaidan-v2>;QT_SCALE_FACTOR=1;QT_SCREEN_SCALE_FACTORS=1;UKUI_LIQUID_GLASS_NO_GL=1")
        endforeach()
    endif()
    if(Python3_FOUND)
        add_test(NAME launcher-desktop-launch
            COMMAND ${DBUS_RUN_SESSION_EXECUTABLE} -- ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/tests/desktop_launch_test.py)
        set_tests_properties(launcher-desktop-launch PROPERTIES TIMEOUT 20
            ENVIRONMENT "UKUI_KAISHICAIDAN_V2_BIN=$<TARGET_FILE:ukui-kaishicaidan-v2>")
        add_test(NAME launcher-menu-routing-install
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/menu_routing_install_test.py)
    endif()
endif()

if(NOT TARGET lqui-settings-bridge)
  add_subdirectory(../../shared/settings lqui-settings)
endif()
target_link_libraries(ukui-kaishicaidan-v2 PRIVATE lqui-settings-bridge)

# Legacy UI fixtures must never launch the installed central application.
get_property(LQUI_EXISTING_TESTS DIRECTORY PROPERTY TESTS)
foreach(LQUI_TEST IN LISTS LQUI_EXISTING_TESTS)
  set_property(TEST ${LQUI_TEST} APPEND PROPERTY ENVIRONMENT "LQUI_SETTINGS_LEGACY=1")
endforeach()
