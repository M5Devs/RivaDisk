cmake_minimum_required(VERSION 3.22.1)

project(rivadisk_jni LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

get_filename_component(RIVADISK_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../../.." ABSOLUTE)

# Only the Qt-free pieces the Android bridge actually needs. The same core and
# Linux scanner are used by desktop and Win32; do not duplicate them in Java.
# Excluded desktop services (TOML rules, JSONL history, export) use std::fstream, whose libc++
# implementation is unavailable on 32-bit KitKat when _FILE_OFFSET_BITS=64 asks
# for API 24+ fseeko. They are not rewritten in Java/Kotlin; they are simply not
# linked into this bridge yet.
set(RIVADISK_CORE_SOURCES
    "${RIVADISK_ROOT}/core/FileCategories.cpp"
    "${RIVADISK_ROOT}/core/FileNode.cpp"
    "${RIVADISK_ROOT}/core/Formatting.cpp"
    "${RIVADISK_ROOT}/core/LargeFiles.cpp"
    "${RIVADISK_ROOT}/core/TreemapLayout.cpp"
    "${RIVADISK_ROOT}/core/DuplicateFinder.cpp")

add_library(rivadisk_core STATIC ${RIVADISK_CORE_SOURCES})
target_include_directories(rivadisk_core PUBLIC
    "${RIVADISK_ROOT}"
    "${RIVADISK_ROOT}/third_party")
target_compile_features(rivadisk_core PUBLIC cxx_std_20)

set(RIVADISK_CORE_DEFINITIONS
    _FILE_OFFSET_BITS=64
    _LARGEFILE_SOURCE
    RIVADISK_RULES_DIR="${RIVADISK_ROOT}/rules"
    RIVADISK_VERSION="0.1.0")
target_compile_definitions(rivadisk_core PUBLIC ${RIVADISK_CORE_DEFINITIONS})

set(RIVADISK_PLATFORM_SOURCES
    "${RIVADISK_ROOT}/platform/unix/linux/LinuxDiskScanner.cpp"
    "${RIVADISK_ROOT}/platform/unix/linux/LinuxSystemUtils.cpp"
    "${RIVADISK_ROOT}/platform/unix/linux/LinuxDuplicateFinder.cpp")

add_library(rivadisk_platform STATIC ${RIVADISK_PLATFORM_SOURCES})
target_include_directories(rivadisk_platform PUBLIC "${RIVADISK_ROOT}")
target_link_libraries(rivadisk_platform PUBLIC rivadisk_core)
target_compile_definitions(rivadisk_platform PRIVATE
    _FILE_OFFSET_BITS=64
    _LARGEFILE_SOURCE)

add_library(rivadisk_jni SHARED rivadisk_jni.cpp)
target_compile_options(rivadisk_jni PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
target_link_libraries(rivadisk_jni
    PRIVATE
    rivadisk_core
    rivadisk_platform
    log
    android)
