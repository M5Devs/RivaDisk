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
set(CMAKE_AUTOMOC ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets)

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
    core/FileNode.cpp
    core/Formatting.cpp
    core/Paths.cpp)

target_include_directories(rivadisk_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(rivadisk_core PUBLIC cxx_std_20)

file(TO_CMAKE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/rules" RIVADISK_RULES_DIR_PATH)
target_compile_definitions(rivadisk_core PUBLIC
    RIVADISK_RULES_DIR="${RIVADISK_RULES_DIR_PATH}"
    RIVADISK_VERSION="${PROJECT_VERSION}")

rivadisk_set_warnings(rivadisk_core)

# ---------------------------------------------------------------------------
# platform/ — exactly one backend is compiled, selected at configure time.
# ---------------------------------------------------------------------------
if(WIN32)
    set(RIVADISK_PLATFORM_NAME "windows")
    set(RIVADISK_PLATFORM_SOURCES
        platform/windows/WindowsSystemUtils.cpp
        platform/windows/WindowsDiskScanner.cpp
        platform/windows/WindowsCleanupEngine.cpp
        platform/windows/WindowsDuplicateFinder.cpp
        platform/windows/WindowsPlatformFactory.cpp)
elseif(UNIX)
    set(RIVADISK_PLATFORM_NAME "unix")
    set(RIVADISK_PLATFORM_SOURCES
        platform/unix/UnixSystemUtils.cpp
        platform/unix/UnixDiskScanner.cpp
        platform/unix/UnixCleanupEngine.cpp
        platform/unix/UnixDuplicateFinder.cpp
        platform/unix/UnixPlatformFactory.cpp)
else()
    message(FATAL_ERROR
        "RivaDisk requires a supported platform backend: WIN32 (NTFS/MFT) or UNIX (POSIX syscalls).")
endif()

message(STATUS "RivaDisk platform backend: ${RIVADISK_PLATFORM_NAME}")

add_library(rivadisk_platform STATIC ${RIVADISK_PLATFORM_SOURCES})
target_link_libraries(rivadisk_platform PUBLIC rivadisk_core)
rivadisk_set_warnings(rivadisk_platform)

if(WIN32)
    target_link_libraries(rivadisk_platform PUBLIC advapi32)
endif()

# ---------------------------------------------------------------------------
# ui/ — Qt6 Widgets shell. Sees interfaces only, never a platform header.
# ---------------------------------------------------------------------------
add_library(rivadisk_ui STATIC
    ui/Theme.cpp
    ui/Sidebar.cpp
    ui/PlaceholderPage.cpp
    ui/TreemapView.cpp
    ui/AnalysisPage.cpp
    ui/AboutPage.cpp
    ui/MainWindow.cpp)

target_link_libraries(rivadisk_ui PUBLIC
    rivadisk_platform
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets)
rivadisk_set_warnings(rivadisk_ui)

qt_add_executable(rivadisk WIN32 MACOSX_BUNDLE ui/main.cpp)
target_link_libraries(rivadisk PRIVATE rivadisk_ui)
rivadisk_set_warnings(rivadisk)

if(APPLE)
    set_target_properties(rivadisk PROPERTIES MACOSX_BUNDLE_BUNDLE_NAME "RivaDisk")
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
include(CTest)
if(BUILD_TESTING)
    add_executable(rivadisk_core_tests tests/core_file_node_test.cpp)
    target_link_libraries(rivadisk_core_tests PRIVATE rivadisk_core)
    rivadisk_set_warnings(rivadisk_core_tests)
    add_test(NAME core_file_node COMMAND rivadisk_core_tests)

    add_executable(rivadisk_platform_tests tests/platform_integration_test.cpp)
    target_link_libraries(rivadisk_platform_tests PRIVATE rivadisk_platform)
    rivadisk_set_warnings(rivadisk_platform_tests)
    add_test(NAME platform_backend COMMAND rivadisk_platform_tests)

    add_test(NAME ui_smoke COMMAND rivadisk --smoke-test)
    set_tests_properties(ui_smoke PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# ---------------------------------------------------------------------------
# Install
# ---------------------------------------------------------------------------
include(GNUInstallDirs)
install(TARGETS rivadisk
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    BUNDLE DESTINATION .)
install(DIRECTORY rules/ DESTINATION ${CMAKE_INSTALL_DATADIR}/rivadisk/rules)
install(FILES LICENSE README.md ARCHITECTURE.md DESTINATION ${CMAKE_INSTALL_DOCDIR})
