cmake_minimum_required(VERSION 3.16)
project(AiSpace VERSION 0.1.1 LANGUAGES CXX)
include(GNUInstallDirs)
include(CTest)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(AI_SPACE_QT_SDK_ROOT "${CMAKE_SOURCE_DIR}/.local-deps" CACHE PATH "Optional Qt development SDK")
find_package(Qt5 5.12 QUIET COMPONENTS Core Gui Widgets DBus Network)
if(NOT Qt5_FOUND)
    list(PREPEND CMAKE_PREFIX_PATH "${AI_SPACE_QT_SDK_ROOT}/root/usr/lib/${CMAKE_LIBRARY_ARCHITECTURE}/cmake")
    find_package(Qt5 5.12 REQUIRED COMPONENTS Core Gui Widgets DBus Network)
endif()
option(AI_SPACE_SANITIZERS "Enable ASan and UBSan for a separate Debug build" OFF)
if(AI_SPACE_SANITIZERS)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()
find_package(ZLIB REQUIRED)
find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter)
find_package(Threads REQUIRED)
add_subdirectory(shared/async-work)
set(APP "${CMAKE_SOURCE_DIR}/apps/ai-space")
# Build-tree runs use a relative runtime snapshot, just like an installed prefix.
# No developer source-script fallback is compiled into the executable.
file(RELATIVE_PATH AI_SPACE_LIBEXEC_RELATIVE "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBEXECDIR}/ai-space")
file(RELATIVE_PATH AI_SPACE_SKILL_RELATIVE "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_DATADIR}/ai-space/skills/ai-space-index-query")
configure_file(${APP}/src/AppConfig.h.in ${CMAKE_BINARY_DIR}/generated/AppConfig.h @ONLY)
add_custom_target(ai-space-runtime ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${APP}/scripts ${CMAKE_BINARY_DIR}/libexec/ai-space
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${APP}/skills ${CMAKE_BINARY_DIR}/share/ai-space/skills
    COMMAND ${CMAKE_COMMAND} -E copy ${APP}/scripts/knowledge_library.py
        ${CMAKE_BINARY_DIR}/share/ai-space/skills/ai-space-index-query/scripts/knowledge_library.py)
option(AI_SPACE_RUST "Build the optional bounded native indexing worker" OFF)
if(AI_SPACE_RUST)
    find_program(AI_CARGO cargo REQUIRED)
    # Some UKUI images provide the SQLite runtime without an unversioned
    # linker name. Use the system library shared with Python's FTS5 backend.
    find_library(AI_SQLITE_LIBRARY NAMES sqlite3 libsqlite3.so.0 REQUIRED)
    set(AI_SQLITE_LINK_DIR "${CMAKE_BINARY_DIR}/rust/sqlite-link")
    file(MAKE_DIRECTORY "${AI_SQLITE_LINK_DIR}")
    file(CREATE_LINK "${AI_SQLITE_LIBRARY}" "${AI_SQLITE_LINK_DIR}/libsqlite3.so" SYMBOLIC)
    set(WORKER_BIN "${CMAKE_BINARY_DIR}/libexec/ai-space/ai-space-worker")
    add_custom_command(OUTPUT "${WORKER_BIN}"
        COMMAND ${CMAKE_COMMAND} -E env --unset=MAKEFLAGS --unset=MFLAGS "SQLITE3_LIB_DIR=${AI_SQLITE_LINK_DIR}" ${AI_CARGO} build --release --locked --manifest-path ${CMAKE_SOURCE_DIR}/native/Cargo.toml
                --target-dir ${CMAKE_BINARY_DIR}/rust
        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/libexec/ai-space
        COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_BINARY_DIR}/rust/release/ai-space-worker ${WORKER_BIN}
        DEPENDS native/Cargo.toml native/Cargo.lock native/src/main.rs native/src/office.rs
                native/src/legacy.rs native/src/cache.rs native/src/process.rs native/src/services.rs
                native/src/extract.rs native/src/scheduler.rs native/src/search.rs native/src/text.rs VERBATIM)
    # Compile separately. SQLite extensions use the host API table, whereas
    # the read-only worker links to the system library directly.
    set(WRITER_LIB "${CMAKE_BINARY_DIR}/libexec/ai-space/libai_space_writer.so")
    add_custom_command(OUTPUT "${WRITER_LIB}"
        COMMAND ${CMAKE_COMMAND} -E env --unset=MAKEFLAGS --unset=MFLAGS ${AI_CARGO} build --release --locked
                --manifest-path ${CMAKE_SOURCE_DIR}/native/writer/Cargo.toml --target-dir ${CMAKE_BINARY_DIR}/rust-writer
        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/libexec/ai-space
        COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_BINARY_DIR}/rust-writer/release/libai_space_writer.so ${WRITER_LIB}
        DEPENDS native/writer/Cargo.toml native/writer/Cargo.lock native/writer/src/lib.rs native/src/text.rs VERBATIM)
    add_custom_target(ai-space-native DEPENDS ${WORKER_BIN} ${WRITER_LIB})
    install(FILES ${WRITER_LIB} DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/ai-space)
    add_dependencies(ai-space-runtime ai-space-native)
    install(PROGRAMS ${WORKER_BIN} DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/ai-space)
    if(BUILD_TESTING)
        add_test(NAME ai-space-rust-parity COMMAND ${Python3_EXECUTABLE} ${APP}/tests/native_test.py ${CMAKE_BINARY_DIR}/libexec/ai-space)
        add_test(NAME ai-space-rust-search COMMAND ${Python3_EXECUTABLE} ${APP}/tests/native_search_test.py ${CMAKE_BINARY_DIR}/libexec/ai-space)
        add_test(NAME ai-space-rust-writer COMMAND ${Python3_EXECUTABLE} ${APP}/tests/native_writer_test.py ${CMAKE_BINARY_DIR}/libexec/ai-space)
        add_test(NAME ai-space-rust-scheduler COMMAND ${Python3_EXECUTABLE} ${APP}/tests/native_scheduler_test.py ${CMAKE_BINARY_DIR}/libexec/ai-space)
        add_test(NAME ai-space-rust-documents COMMAND ${Python3_EXECUTABLE} ${APP}/tests/native_documents_test.py ${CMAKE_BINARY_DIR}/libexec/ai-space)
        set_tests_properties(ai-space-rust-documents PROPERTIES TIMEOUT 120)
        set_tests_properties(ai-space-rust-writer ai-space-rust-scheduler PROPERTIES TIMEOUT 120)
    endif()
else()
    file(REMOVE "${CMAKE_BINARY_DIR}/libexec/ai-space/ai-space-worker"
                "${CMAKE_BINARY_DIR}/libexec/ai-space/libai_space_writer.so")
endif()
add_library(ai-space-core STATIC
    ${APP}/src/Migration.cpp ${APP}/src/SmartSpaceWidget.cpp
    ${APP}/src/IndexSnapshotLoader.cpp ${APP}/src/PreviewPane.cpp
    ${APP}/src/SettingsPage.cpp ${APP}/src/KnowledgeOperations.cpp
    ${APP}/src/KnowledgeStatusView.cpp ${APP}/src/KnowledgeStatusView.h
    ${APP}/src/UiMessages.cpp ${APP}/src/UiMessages.h
    ${APP}/src/SpaceFormats.cpp ${APP}/src/SpaceFormats.h
    ${APP}/src/SpacePresentation.cpp ${APP}/src/SpacePresentation.h
    ${APP}/src/WindowCornerFallback.cpp ${APP}/src/WindowCornerFallback.h
    ${APP}/src/KnowledgeManagerDialog.cpp ${APP}/src/KnowledgeManagerDialog.h
    ${APP}/src/KnowledgeFailuresDialog.cpp ${APP}/src/KnowledgeFailuresDialog.h
    ${APP}/src/KnowledgeJobController.cpp ${APP}/src/KnowledgeJobController.h
    ${APP}/src/JsonWorkerRequest.cpp ${APP}/src/JsonWorkerRequest.h
    ${APP}/src/WindowTitleBarWidget.cpp ${APP}/src/WindowTitleBarWidget.h
    shared/desktop-launch/DesktopLaunchCompat.cpp)
target_include_directories(ai-space-core PUBLIC ${APP}/src ${CMAKE_BINARY_DIR}/generated)
target_link_libraries(ai-space-core PUBLIC Qt5::Widgets Qt5::DBus Qt5::Network Threads::Threads ZLIB::ZLIB async-work)
add_executable(ai-space ${APP}/src/main.cpp ${APP}/src/AiSpaceController.cpp ${APP}/resources.qrc)
target_link_libraries(ai-space PRIVATE ai-space-core)
add_dependencies(ai-space ai-space-runtime)
install(TARGETS ai-space RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(PROGRAMS ${APP}/scripts/job_scheduler.py ${APP}/scripts/knowledge_writer.py ${APP}/scripts/native_worker.py ${APP}/scripts/smart_space_indexer.py ${APP}/scripts/smart_space_knowledge.py
    ${APP}/scripts/smart_space_extract.py ${APP}/scripts/legacy_ppt.py ${APP}/scripts/knowledge_library.py
    ${APP}/scripts/knowledge_jobs.py ${APP}/scripts/knowledge_maintenance.py ${APP}/scripts/job_recovery.py ${APP}/scripts/ocr_budget.py ${APP}/scripts/provider_policy.py ${APP}/scripts/text_safety.py ${APP}/scripts/xml_safety.py ${APP}/scripts/ocr_environment.py ${APP}/scripts/gvariant_json.py ${APP}/scripts/failure_store.py ${APP}/scripts/ocr_cache.py ${APP}/scripts/rtf_text.py ${APP}/scripts/snapshot_io.py ${APP}/scripts/local_path_policy.py ${APP}/scripts/cloud_ocr_alibaba.py DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/ai-space)
install(DIRECTORY ${APP}/scripts/_vendor/ DESTINATION ${CMAKE_INSTALL_LIBEXECDIR}/ai-space/_vendor
    PATTERN "__pycache__" EXCLUDE PATTERN "*.pyc" EXCLUDE)
install(FILES ${APP}/packaging/ai-space.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES ${APP}/assets/smart-space-icon.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/128x128/apps RENAME ai-space.png)
configure_file(${APP}/packaging/install_desktop.cmake.in ${CMAKE_BINARY_DIR}/install_desktop.cmake @ONLY)
install(SCRIPT ${CMAKE_BINARY_DIR}/install_desktop.cmake)
install(FILES LICENSE THIRD_PARTY_NOTICES.md README.md CHANGELOG.md DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/ai-space)
install(DIRECTORY docs/ DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/ai-space/docs FILES_MATCHING PATTERN "*.md")
install(DIRECTORY ${APP}/skills/ DESTINATION ${CMAKE_INSTALL_DATADIR}/ai-space/skills
    PATTERN "__pycache__" EXCLUDE)
install(PROGRAMS ${APP}/scripts/knowledge_library.py DESTINATION ${CMAKE_INSTALL_DATADIR}/ai-space/skills/ai-space-index-query/scripts)
if(BUILD_TESTING)
    add_executable(ai-space-worker-protocol-test ${APP}/tests/worker_protocol_test.cpp
        ${APP}/src/JsonWorkerRequest.cpp ${APP}/src/JsonWorkerRequest.h
        ${APP}/src/KnowledgeJobController.cpp ${APP}/src/KnowledgeJobController.h)
    target_include_directories(ai-space-worker-protocol-test PRIVATE ${APP}/src)
    target_link_libraries(ai-space-worker-protocol-test PRIVATE Qt5::Core)
    add_test(NAME ai-space-worker-protocol COMMAND ai-space-worker-protocol-test)
    set_tests_properties(ai-space-worker-protocol PROPERTIES TIMEOUT 30)
    # Extra automation controls exist only in this non-installed test executable.
    add_executable(ai-space-test-driver ${APP}/src/main.cpp ${APP}/src/AiSpaceController.cpp ${APP}/resources.qrc)
    target_compile_definitions(ai-space-test-driver PRIVATE AI_SPACE_TEST_CONTROL)
    target_link_libraries(ai-space-test-driver PRIVATE ai-space-core)
    add_dependencies(ai-space-test-driver ai-space-runtime)
    add_test(NAME ai-space-review-followup COMMAND ${Python3_EXECUTABLE} -m unittest discover -s ${APP}/tests -p test_followup_review.py)
    set_tests_properties(ai-space-review-followup PROPERTIES TIMEOUT 120)
    add_test(NAME ai-space-portable-skill COMMAND ${Python3_EXECUTABLE} ${APP}/tests/portable_skill_test.py ${CMAKE_BINARY_DIR}/share/ai-space/skills/ai-space-index-query)
    set_tests_properties(ai-space-portable-skill PROPERTIES TIMEOUT 25)
    add_test(NAME ai-space-review-regressions COMMAND ${Python3_EXECUTABLE} -m unittest discover -s ${APP}/tests -p test_review_regressions.py -v)
    set_tests_properties(ai-space-review-regressions PROPERTIES TIMEOUT 120)
    add_test(NAME ai-space-data-boundaries COMMAND ${Python3_EXECUTABLE} -m unittest discover -s ${APP}/tests -p test_data_boundaries.py -v)
    add_test(NAME ai-space-provider-policy COMMAND ${Python3_EXECUTABLE} -m unittest discover -s ${APP}/tests -p test_provider_policy.py -v)
    add_test(NAME ai-space-publication COMMAND ${Python3_EXECUTABLE} ${APP}/tests/publication_test.py ${CMAKE_SOURCE_DIR})
    add_test(NAME ai-space-knowledge-library COMMAND ${Python3_EXECUTABLE} -m unittest discover -s ${APP}/tests -p test_knowledge_library.py -v)
    set_tests_properties(ai-space-knowledge-library PROPERTIES TIMEOUT 90)
    add_test(NAME ai-space-index-maintenance COMMAND ${Python3_EXECUTABLE} -m unittest discover -s ${APP}/tests -p test_index_maintenance.py -v)
    set_tests_properties(ai-space-index-maintenance PROPERTIES TIMEOUT 90)
    add_test(NAME ai-space-stage-protocol COMMAND ${Python3_EXECUTABLE} -m unittest discover -s ${APP}/tests -p test_stage_protocol.py -v)
    set_tests_properties(ai-space-stage-protocol PROPERTIES TIMEOUT 30)
    add_test(NAME ai-space-legacy-ppt COMMAND ${Python3_EXECUTABLE} -m unittest discover -s ${APP}/tests -p test_legacy_ppt.py -v)
    set_tests_properties(ai-space-legacy-ppt PROPERTIES TIMEOUT 45)
    foreach(KIND indexer knowledge extract)
        add_test(NAME ai-space-${KIND} COMMAND ${Python3_EXECUTABLE} -m unittest -v tests/test_smart_space_${KIND}.py)
        set_tests_properties(ai-space-${KIND} PROPERTIES WORKING_DIRECTORY ${APP} TIMEOUT 180)
    endforeach()
    # Includes two real multi-page OCR passes, deliberately running at low
    # process priority. Keep UI suites out of their CPU budget on ARM machines.
    set_tests_properties(ai-space-indexer PROPERTIES TIMEOUT 420 RUN_SERIAL TRUE)
    find_program(XVFB_RUN xvfb-run)
    find_program(DBUS_RUN_SESSION dbus-run-session)
    find_program(XDOTOOL xdotool)
    if(XVFB_RUN AND DBUS_RUN_SESSION)
        add_executable(ai-space-knowledge-status-test ${APP}/tests/knowledge_status_view_test.cpp)
        target_link_libraries(ai-space-knowledge-status-test PRIVATE ai-space-core)
        add_executable(ai-space-folder-navigation-test ${APP}/tests/folder_navigation_test.cpp)
        target_link_libraries(ai-space-folder-navigation-test PRIVATE ai-space-core)
        add_executable(ai-space-message-theme-test ${APP}/tests/message_theme_test.cpp)
        target_link_libraries(ai-space-message-theme-test PRIVATE ai-space-core)
        add_executable(ai-space-knowledge-progress-test ${APP}/tests/knowledge_progress_test.cpp)
        target_link_libraries(ai-space-knowledge-progress-test PRIVATE ai-space-core)
        add_test(NAME ai-space-knowledge-progress COMMAND ${XVFB_RUN} -a -s "-screen 0 1920x1080x24"
            ${DBUS_RUN_SESSION} -- $<TARGET_FILE:ai-space-knowledge-progress-test>)
        set_tests_properties(ai-space-knowledge-progress PROPERTIES TIMEOUT 20)
        foreach(SCALE 1 1.5 2)
            add_test(NAME ai-space-message-theme-${SCALE} COMMAND ${XVFB_RUN} -a -s "-screen 0 2880x1800x24"
                $<TARGET_FILE:ai-space-message-theme-test>)
            set_tests_properties(ai-space-message-theme-${SCALE} PROPERTIES TIMEOUT 20
                ENVIRONMENT "QT_SCALE_FACTOR=${SCALE};QT_SCREEN_SCALE_FACTORS=1")
            add_test(NAME ai-space-folder-navigation-${SCALE} COMMAND ${XVFB_RUN} -a -s "-screen 0 2880x1800x24"
                ${DBUS_RUN_SESSION} -- $<TARGET_FILE:ai-space-folder-navigation-test>)
            set_tests_properties(ai-space-folder-navigation-${SCALE} PROPERTIES TIMEOUT 20
                ENVIRONMENT "QT_SCALE_FACTOR=${SCALE};QT_SCREEN_SCALE_FACTORS=1")
            add_test(NAME ai-space-knowledge-status-${SCALE} COMMAND ${XVFB_RUN} -a -s "-screen 0 2880x1800x24"
                $<TARGET_FILE:ai-space-knowledge-status-test>)
            set_tests_properties(ai-space-knowledge-status-${SCALE} PROPERTIES TIMEOUT 20
                ENVIRONMENT "QT_SCALE_FACTOR=${SCALE};QT_SCREEN_SCALE_FACTORS=1")
        endforeach()
        add_test(NAME ai-space-public-api COMMAND ${XVFB_RUN} -a -s "-screen 0 1920x1080x24"
            ${DBUS_RUN_SESSION} -- ${Python3_EXECUTABLE} ${APP}/tests/public_api_test.py $<TARGET_FILE:ai-space>)
        set_tests_properties(ai-space-public-api PROPERTIES TIMEOUT 45)
        foreach(SCALE 1 1.5 2)
            add_test(NAME ai-space-app-${SCALE} COMMAND ${XVFB_RUN} -a -s "-screen 0 2880x1800x24"
                ${DBUS_RUN_SESSION} -- ${Python3_EXECUTABLE} ${APP}/tests/app_integration_test.py $<TARGET_FILE:ai-space-test-driver>)
            set_tests_properties(ai-space-app-${SCALE} PROPERTIES TIMEOUT 65
                ENVIRONMENT "QT_SCALE_FACTOR=${SCALE};QT_SCREEN_SCALE_FACTORS=1")
        endforeach()
        if(XDOTOOL)
            add_test(NAME ai-space-failure-actions-ui COMMAND ${XVFB_RUN} -a -s "-screen 0 1920x1080x24" ${DBUS_RUN_SESSION} -- ${Python3_EXECUTABLE} ${APP}/tests/failure_actions_ui_test.py $<TARGET_FILE:ai-space-test-driver>)
            set_tests_properties(ai-space-failure-actions-ui PROPERTIES TIMEOUT 70 ENVIRONMENT "QT_SCALE_FACTOR=1;QT_SCREEN_SCALE_FACTORS=1")
            add_test(NAME ai-space-knowledge-ui COMMAND ${XVFB_RUN} -a -s "-screen 0 2880x1800x24" ${DBUS_RUN_SESSION} -- ${Python3_EXECUTABLE} ${APP}/tests/knowledge_ui_test.py $<TARGET_FILE:ai-space-test-driver>)
            set_tests_properties(ai-space-knowledge-ui PROPERTIES TIMEOUT 70 ENVIRONMENT "QT_SCALE_FACTOR=1.5;QT_SCREEN_SCALE_FACTORS=1")
            add_test(NAME ai-space-knowledge-concurrent-ui COMMAND ${XVFB_RUN} -a -s "-screen 0 2880x1800x24" ${DBUS_RUN_SESSION} -- ${Python3_EXECUTABLE} ${APP}/tests/knowledge_ui_test.py $<TARGET_FILE:ai-space-test-driver> --build-reader)
            set_tests_properties(ai-space-knowledge-concurrent-ui PROPERTIES TIMEOUT 70 ENVIRONMENT "QT_SCALE_FACTOR=1.5;QT_SCREEN_SCALE_FACTORS=1")
            foreach(SCALE 1 1.5 2)
                add_test(NAME ai-space-window-ui-${SCALE} COMMAND ${XVFB_RUN} -a -s "-screen 0 2880x1800x24"
                    ${DBUS_RUN_SESSION} -- ${Python3_EXECUTABLE} ${APP}/tests/app_integration_test.py
                    $<TARGET_FILE:ai-space-test-driver> --window-ui)
                set_tests_properties(ai-space-window-ui-${SCALE} PROPERTIES TIMEOUT 65
                    ENVIRONMENT "QT_SCALE_FACTOR=${SCALE};QT_SCREEN_SCALE_FACTORS=1")
            endforeach()
        endif()
        add_test(NAME ai-space-installed COMMAND ${XVFB_RUN} -a -s "-screen 0 2880x1800x24"
            ${DBUS_RUN_SESSION} -- ${Python3_EXECUTABLE} ${APP}/tests/installed_package_test.py ${CMAKE_BINARY_DIR})
        set_tests_properties(ai-space-installed PROPERTIES TIMEOUT 90
            ENVIRONMENT "QT_SCALE_FACTOR=1;QT_SCREEN_SCALE_FACTORS=1")
        foreach(MIGRATION_MODE locked cancel)
            add_test(NAME ai-space-migration-${MIGRATION_MODE} COMMAND ${XVFB_RUN} -a -s "-screen 0 2880x1800x24"
                ${DBUS_RUN_SESSION} -- ${Python3_EXECUTABLE} ${APP}/tests/app_integration_test.py
                $<TARGET_FILE:ai-space-test-driver> --${MIGRATION_MODE}-migration)
            set_tests_properties(ai-space-migration-${MIGRATION_MODE} PROPERTIES TIMEOUT 65
                ENVIRONMENT "QT_SCALE_FACTOR=1;QT_SCREEN_SCALE_FACTORS=1")
        endforeach()
    endif()
endif()

# Portable deb output; installation and package creation do not run the app.
set(CPACK_GENERATOR "DEB")
set(CPACK_PACKAGE_NAME "ai-space")
set(CPACK_PACKAGE_VENDOR "AI Space contributors")
set(CPACK_PACKAGE_CONTACT "AI Space contributors")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Local document and offline knowledge search")
set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "AI Space contributors")
set(CPACK_DEBIAN_PACKAGE_SECTION "utils")
set(CPACK_DEBIAN_PACKAGE_DEPENDS "libqt5core5a (>= 5.12), libqt5gui5 (>= 5.12), libqt5widgets5 (>= 5.12), libqt5dbus5 (>= 5.12), libqt5network5 (>= 5.12), libx11-6, zlib1g, python3 (>= 3.8), util-linux")
if(AI_SPACE_RUST)
    string(APPEND CPACK_DEBIAN_PACKAGE_DEPENDS ", libsqlite3-0")
endif()
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "poppler-utils, tesseract-ocr, tesseract-ocr-chi-sim")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
include(CPack)

# A standalone clone has no neighbouring desktop checkout. Keep explicit
# overrides strict: an invalid SDK path must not silently select another bridge.
set(_settings_default "${CMAKE_CURRENT_SOURCE_DIR}/../ukui-liquid-desktop/shared/settings")
if(NOT EXISTS "${_settings_default}/CMakeLists.txt")
    set(_settings_default "${CMAKE_CURRENT_SOURCE_DIR}/vendor/lqui-settings")
endif()
set(LQUI_SETTINGS_SOURCE "${_settings_default}" CACHE PATH "Settings bridge source")
add_subdirectory("${LQUI_SETTINGS_SOURCE}" lqui-settings)
target_link_libraries(ai-space-core PUBLIC lqui-settings-bridge)

# Legacy UI fixtures must never launch the installed central application.
get_property(LQUI_EXISTING_TESTS DIRECTORY PROPERTY TESTS)
foreach(LQUI_TEST IN LISTS LQUI_EXISTING_TESTS)
  set_property(TEST ${LQUI_TEST} APPEND PROPERTY ENVIRONMENT "LQUI_SETTINGS_LEGACY=1")
endforeach()

if(BUILD_TESTING)
    add_executable(ai-space-skill-export-test ${APP}/tests/skill_export_test.cpp)
    target_link_libraries(ai-space-skill-export-test PRIVATE ai-space-core)
    add_test(NAME ai-space-skill-export COMMAND ai-space-skill-export-test)
    add_executable(ai-space-path-boundary-test ${APP}/tests/path_boundary_test.cpp)
    target_link_libraries(ai-space-path-boundary-test PRIVATE ai-space-core)
    add_test(NAME ai-space-path-boundary COMMAND ai-space-path-boundary-test)
    add_test(NAME ai-space-rtf-text COMMAND ${Python3_EXECUTABLE} -m unittest discover -s ${APP}/tests -p test_rtf_text.py -v)
    add_test(NAME ai-space-cloud-ocr-alibaba COMMAND ${Python3_EXECUTABLE} -m unittest discover -s ${APP}/tests -p test_cloud_ocr_alibaba.py -v)
    add_test(NAME ai-space-review-20261101 COMMAND ${Python3_EXECUTABLE} ${APP}/tests/test_review_20261101.py)
endif()
