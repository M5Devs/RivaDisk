cmake_minimum_required(VERSION 3.21)

project(RivaDisk
    VERSION 0.1.0
    DESCRIPTION "Disk analyzer and deep cleaner"
    LANGUAGES C CXX)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
option(RIVADISK_BUILD_WIN32 "Build the native Win32 frontend without Qt" OFF)
if(NOT RIVADISK_BUILD_WIN32)
    set(CMAKE_AUTOMOC ON)
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

include(GNUInstallDirs)

if(RIVADISK_BUILD_WIN32 AND NOT WIN32)
    message(FATAL_ERROR "RIVADISK_BUILD_WIN32 requires a Windows target/toolchain.")
endif()
if(NOT RIVADISK_BUILD_WIN32)
    find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets Concurrent Network)
endif()

function(rivadisk_set_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
    endif()
endfunction()

# ---------------------------------------------------------------------------
# core/ — OS-agnostic contracts and value types. No Qt, no OS headers.
# ---------------------------------------------------------------------------
add_library(rivadisk_core STATIC
    core/CleanupEngine.cpp
    core/CleanupSafety.cpp
    core/DuplicateFinder.cpp
    core/FileNode.cpp
    core/FileCategories.cpp
    core/Formatting.cpp
    core/HistoryLog.cpp
    core/LargeFiles.cpp
    core/Paths.cpp
    core/PrivacyCleaner.cpp
    core/ProjectArtifactScanner.cpp
    core/RuleEvaluator.cpp
    core/RuleLoader.cpp
    core/ScanExport.cpp
    core/SunburstLayout.cpp
    core/TreemapLayout.cpp)

target_include_directories(rivadisk_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
target_compile_features(rivadisk_core PUBLIC cxx_std_20)

file(TO_CMAKE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/rules" RIVADISK_RULES_DIR_PATH)
target_compile_definitions(rivadisk_core PUBLIC
    RIVADISK_RULES_DIR="${RIVADISK_RULES_DIR_PATH}"
    RIVADISK_INSTALL_RULES_DIR="${CMAKE_INSTALL_FULL_DATADIR}/rivadisk/rules"
    RIVADISK_VERSION="${PROJECT_VERSION}")

rivadisk_set_warnings(rivadisk_core)

# ---------------------------------------------------------------------------
# platform/ — exactly one backend is compiled, selected at configure time.
# ---------------------------------------------------------------------------
if(WIN32)
    set(RIVADISK_PLATFORM_NAME "windows")
    set(RIVADISK_PLATFORM_DIR "${CMAKE_CURRENT_SOURCE_DIR}/platform/windows")
elseif(APPLE)
    set(RIVADISK_PLATFORM_NAME "macos")
    set(RIVADISK_PLATFORM_DIR "${CMAKE_CURRENT_SOURCE_DIR}/platform/unix/macos")
elseif(UNIX)
    if(ANDROID)
        set(RIVADISK_PLATFORM_NAME "linux (Android)")
    else()
        set(RIVADISK_PLATFORM_NAME "linux")
    endif()
    set(RIVADISK_PLATFORM_DIR "${CMAKE_CURRENT_SOURCE_DIR}/platform/unix/linux")
else()
    message(FATAL_ERROR
        "RivaDisk requires a supported platform backend: WIN32, APPLE, or Linux/Android (UNIX).")
endif()

file(GLOB RIVADISK_PLATFORM_SOURCES CONFIGURE_DEPENDS "${RIVADISK_PLATFORM_DIR}/*.cpp")

message(STATUS "RivaDisk platform backend: ${RIVADISK_PLATFORM_NAME}")
message(STATUS "RivaDisk platform sources: ${RIVADISK_PLATFORM_DIR}")

add_library(rivadisk_platform STATIC ${RIVADISK_PLATFORM_SOURCES})
target_link_libraries(rivadisk_platform PUBLIC rivadisk_core)
rivadisk_set_warnings(rivadisk_platform)

if(UNIX)
    # 32-bit targets (Android 4.4, i686) must see 64-bit off_t/inode fields.
    target_compile_definitions(rivadisk_platform PRIVATE
        _FILE_OFFSET_BITS=64
        _LARGEFILE_SOURCE)
endif()

if(WIN32)
    target_compile_definitions(rivadisk_core PUBLIC
        _WIN32_WINNT=0x0601
        UNICODE
        _UNICODE)
    target_compile_definitions(rivadisk_platform PUBLIC
        _WIN32_WINNT=0x0601
        UNICODE
        _UNICODE)
    target_link_libraries(rivadisk_platform PUBLIC
        advapi32
        shell32
        ole32
        shlwapi
        comctl32
        user32
        gdi32)
endif()

# ---------------------------------------------------------------------------
# win32/ — pure Win32 frontend (no Qt). It sees core/platform interfaces only.
# ---------------------------------------------------------------------------
if(RIVADISK_BUILD_WIN32)
    add_executable(rivadisk-win32 WIN32
        win32/main.cpp
        win32/Win32App.cpp
        win32/Win32Treemap.cpp
        win32/rivadisk.rc)
    target_link_libraries(rivadisk-win32 PRIVATE
        rivadisk_core
        rivadisk_platform
        user32
        gdi32
        comctl32
        shell32
        ole32
        shlwapi
        advapi32)
    target_compile_definitions(rivadisk-win32 PRIVATE
        _WIN32_WINNT=0x0601
        UNICODE
        _UNICODE)
    rivadisk_set_warnings(rivadisk-win32)
    if(MINGW)
        target_link_options(rivadisk-win32 PRIVATE -static)
    endif()
    set_target_properties(rivadisk-win32 PROPERTIES OUTPUT_NAME "rivadisk-win32")
endif()

# ---------------------------------------------------------------------------
# ui/ — Qt6 Widgets shell. Sees interfaces only, never a platform header.
# ---------------------------------------------------------------------------
if(NOT RIVADISK_BUILD_WIN32)
add_library(rivadisk_ui STATIC
    ui/Theme.cpp
    ui/Sidebar.cpp
    ui/PlaceholderPage.cpp
    ui/TreemapView.cpp
    ui/SunburstView.cpp
    ui/CleanupPage.cpp
    ui/DuplicatesPage.cpp
    ui/LargeFilesPage.cpp
    ui/AnalysisPage.cpp
    ui/AiExplainDialog.cpp
    ui/AiExplainer.cpp
    ui/AboutPage.cpp
    ui/HistoryPage.cpp
    ui/MaintenancePage.cpp
    ui/MainWindow.cpp
    ui/PrivacyPage.cpp
    ui/StartupPage.cpp
    ui/UninstallerPage.cpp
    ui/ScanStore.hpp)

target_link_libraries(rivadisk_ui PUBLIC
    rivadisk_platform
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Concurrent
    Qt6::Network)
rivadisk_set_warnings(rivadisk_ui)

qt_add_executable(rivadisk WIN32 MACOSX_BUNDLE ui/main.cpp)
target_link_libraries(rivadisk PRIVATE rivadisk_ui)
rivadisk_set_warnings(rivadisk)

if(APPLE)
    set_target_properties(rivadisk PROPERTIES MACOSX_BUNDLE_BUNDLE_NAME "RivaDisk")
endif()
endif()  # NOT RIVADISK_BUILD_WIN32

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
include(CTest)
if(BUILD_TESTING)
    add_executable(rivadisk_core_tests tests/core_file_node_test.cpp)
    target_link_libraries(rivadisk_core_tests PRIVATE rivadisk_core)
    rivadisk_set_warnings(rivadisk_core_tests)
    add_test(NAME core_file_node COMMAND rivadisk_core_tests)

    add_executable(rivadisk_large_files_tests tests/large_files_test.cpp)
    target_link_libraries(rivadisk_large_files_tests PRIVATE rivadisk_core)
    rivadisk_set_warnings(rivadisk_large_files_tests)
    add_test(NAME large_files COMMAND rivadisk_large_files_tests)

    add_executable(rivadisk_treemap_layout_tests tests/treemap_layout_test.cpp)
    target_link_libraries(rivadisk_treemap_layout_tests PRIVATE rivadisk_core)
    rivadisk_set_warnings(rivadisk_treemap_layout_tests)
    add_test(NAME treemap_layout COMMAND rivadisk_treemap_layout_tests)

    add_executable(rivadisk_sunburst_layout_tests tests/sunburst_layout_test.cpp)
    target_link_libraries(rivadisk_sunburst_layout_tests PRIVATE rivadisk_core)
    rivadisk_set_warnings(rivadisk_sunburst_layout_tests)
    add_test(NAME sunburst_layout COMMAND rivadisk_sunburst_layout_tests)

    add_executable(rivadisk_scan_export_tests tests/scan_export_test.cpp)
    target_link_libraries(rivadisk_scan_export_tests PRIVATE rivadisk_core)
    rivadisk_set_warnings(rivadisk_scan_export_tests)
    add_test(NAME scan_export COMMAND rivadisk_scan_export_tests)

    add_executable(rivadisk_history_log_tests tests/history_log_test.cpp)
    target_link_libraries(rivadisk_history_log_tests PRIVATE rivadisk_core)
    rivadisk_set_warnings(rivadisk_history_log_tests)
    add_test(NAME history_log COMMAND rivadisk_history_log_tests)

    if(NOT RIVADISK_BUILD_WIN32)
        add_executable(rivadisk_ai_explainer_tests tests/ai_explainer_test.cpp)
        target_link_libraries(rivadisk_ai_explainer_tests PRIVATE rivadisk_ui)
        rivadisk_set_warnings(rivadisk_ai_explainer_tests)
        add_test(NAME ai_explainer COMMAND rivadisk_ai_explainer_tests)
        set_tests_properties(ai_explainer PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()

    add_executable(rivadisk_duplicate_finder_tests tests/duplicate_finder_test.cpp)
    target_link_libraries(rivadisk_duplicate_finder_tests PRIVATE rivadisk_core)
    rivadisk_set_warnings(rivadisk_duplicate_finder_tests)
    add_test(NAME duplicate_finder COMMAND rivadisk_duplicate_finder_tests)

    add_executable(rivadisk_project_artifact_tests tests/project_artifact_test.cpp)
    target_link_libraries(rivadisk_project_artifact_tests PRIVATE rivadisk_core)
    rivadisk_set_warnings(rivadisk_project_artifact_tests)
    add_test(NAME project_artifact COMMAND rivadisk_project_artifact_tests)

    add_executable(rivadisk_cleanup_rules_tests tests/cleanup_rules_test.cpp)
    target_link_libraries(rivadisk_cleanup_rules_tests PRIVATE rivadisk_core)
    rivadisk_set_warnings(rivadisk_cleanup_rules_tests)
    add_test(NAME cleanup_rules COMMAND rivadisk_cleanup_rules_tests)

    add_executable(rivadisk_cleanup_engine_tests tests/cleanup_engine_test.cpp)
    target_link_libraries(rivadisk_cleanup_engine_tests PRIVATE rivadisk_core)
    rivadisk_set_warnings(rivadisk_cleanup_engine_tests)
    add_test(NAME cleanup_engine COMMAND rivadisk_cleanup_engine_tests)

    if(UNIX AND NOT APPLE AND NOT ANDROID)
        add_executable(rivadisk_linux_services_tests tests/linux_services_test.cpp)
        target_link_libraries(rivadisk_linux_services_tests PRIVATE rivadisk_platform)
        rivadisk_set_warnings(rivadisk_linux_services_tests)
        add_test(NAME linux_services COMMAND rivadisk_linux_services_tests)

        add_executable(rivadisk_privacy_cleaner_tests tests/privacy_cleaner_test.cpp)
        target_link_libraries(rivadisk_privacy_cleaner_tests PRIVATE rivadisk_platform)
        rivadisk_set_warnings(rivadisk_privacy_cleaner_tests)
        add_test(NAME privacy_cleaner COMMAND rivadisk_privacy_cleaner_tests)
    endif()

    add_executable(rivadisk_platform_tests tests/platform_integration_test.cpp)
    target_link_libraries(rivadisk_platform_tests PRIVATE rivadisk_platform)
    rivadisk_set_warnings(rivadisk_platform_tests)
    add_test(NAME platform_backend COMMAND rivadisk_platform_tests)

    if(NOT RIVADISK_BUILD_WIN32)
    add_test(NAME ui_smoke COMMAND rivadisk --smoke-test)
    set_tests_properties(ui_smoke PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(rivadisk_ui_treemap_tests tests/ui_treemap_test.cpp)
    target_link_libraries(rivadisk_ui_treemap_tests PRIVATE rivadisk_ui)
    rivadisk_set_warnings(rivadisk_ui_treemap_tests)
    add_test(NAME ui_treemap COMMAND rivadisk_ui_treemap_tests)
    set_tests_properties(ui_treemap PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(rivadisk_ui_sunburst_tests tests/ui_sunburst_test.cpp)
    target_link_libraries(rivadisk_ui_sunburst_tests PRIVATE rivadisk_ui)
    rivadisk_set_warnings(rivadisk_ui_sunburst_tests)
    add_test(NAME ui_sunburst COMMAND rivadisk_ui_sunburst_tests)
    set_tests_properties(ui_sunburst PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(rivadisk_ui_cleanup_tests tests/ui_cleanup_test.cpp)
    target_link_libraries(rivadisk_ui_cleanup_tests PRIVATE rivadisk_ui)
    rivadisk_set_warnings(rivadisk_ui_cleanup_tests)
    add_test(NAME ui_cleanup COMMAND rivadisk_ui_cleanup_tests)
    set_tests_properties(ui_cleanup PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(rivadisk_ui_scan_tests tests/ui_scan_test.cpp)
    target_link_libraries(rivadisk_ui_scan_tests PRIVATE rivadisk_ui)
    rivadisk_set_warnings(rivadisk_ui_scan_tests)
    add_test(NAME ui_scan COMMAND rivadisk_ui_scan_tests)
    set_tests_properties(ui_scan PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()  # NOT RIVADISK_BUILD_WIN32

    if(UNIX AND NOT APPLE AND NOT ANDROID)
        add_executable(rivadisk_linux_scanner_tests tests/linux_scanner_test.cpp)
        target_link_libraries(rivadisk_linux_scanner_tests PRIVATE rivadisk_platform)
        rivadisk_set_warnings(rivadisk_linux_scanner_tests)
        add_test(NAME linux_scanner COMMAND rivadisk_linux_scanner_tests)

        add_executable(rivadisk_linux_trash_tests tests/linux_trash_test.cpp)
        target_link_libraries(rivadisk_linux_trash_tests PRIVATE rivadisk_platform)
        rivadisk_set_warnings(rivadisk_linux_trash_tests)
        add_test(NAME linux_trash COMMAND rivadisk_linux_trash_tests)
    endif()
endif()

# ---------------------------------------------------------------------------
# Developer tools
# ---------------------------------------------------------------------------
add_executable(rivadisk_scan_bench tools/scan_bench.cpp)
target_link_libraries(rivadisk_scan_bench PRIVATE rivadisk_platform)
rivadisk_set_warnings(rivadisk_scan_bench)

# ---------------------------------------------------------------------------
# Install and packaging
# ---------------------------------------------------------------------------
if(RIVADISK_BUILD_WIN32)
    install(TARGETS rivadisk-win32
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
else()
    install(TARGETS rivadisk
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        BUNDLE DESTINATION .
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
endif()
install(DIRECTORY rules/ DESTINATION ${CMAKE_INSTALL_DATADIR}/rivadisk/rules)
install(FILES LICENSE README.md ARCHITECTURE.md
    DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/doc/rivadisk)
install(FILES LICENSE
    DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/rivadisk)

set(CPACK_PACKAGE_NAME "RivaDisk")
set(CPACK_PACKAGE_VENDOR "RivaDisk Project")
set(CPACK_PACKAGE_CONTACT "RivaDisk contributors")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
if(RIVADISK_BUILD_WIN32)
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Native Win32 disk analyzer and deep cleaner")
    set(CPACK_PACKAGE_EXECUTABLES "rivadisk-win32;RivaDisk")
else()
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Native Qt6 disk analyzer and deep cleaner")
    set(CPACK_PACKAGE_EXECUTABLES "rivadisk;RivaDisk")
endif()
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/M5Devs/RivaDisk")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "RivaDisk")
if(WIN32)
    set(CPACK_GENERATOR "ZIP;NSIS")
elseif(APPLE)
    set(CPACK_GENERATOR "DragNDrop;TGZ")
else()
    set(CPACK_GENERATOR "TGZ;DEB")
endif()
include(CPack)
