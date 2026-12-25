// RivaDisk - GPLv3 - see LICENSE
// Installed-application inventory and app leftover candidates.

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "core/Types.hpp"

namespace rivadisk {

enum class AppSource : std::uint8_t {
    Desktop,
    Flatpak,
    Snap,
    Package,
    AppImage,
    MacBundle,
    Registry,
    Other,
};

struct InstalledApp {
    std::string id;
    std::string name;
    std::string version;
    std::string publisher;
    std::string description;
    std::filesystem::path execPath;
    std::filesystem::path iconPath;
    AppSource source = AppSource::Desktop;
};

enum class AppLeftoverKind : std::uint8_t {
    Cache,
    Config,
    Data,
    State,
    FlatpakData,
    SnapData,
};

struct AppLeftover {
    std::string appId;
    std::string appName;
    AppLeftoverKind kind = AppLeftoverKind::Cache;
    std::filesystem::path path;
    ByteCount bytes = 0;
    std::uint64_t fileCount = 0;
    bool selected = false;
    bool requiresAppClose = false;
};

struct AppInventoryResult {
    bool ok = false;
    ScanError error;
    std::vector<InstalledApp> apps;
    std::vector<std::string> problems;
};

struct AppLeftoverScanResult {
    bool ok = false;
    bool cancelled = false;
    ScanError error;
    std::vector<AppLeftover> leftovers;
    ByteCount totalBytes = 0;
    std::uint64_t totalFiles = 0;
    std::vector<std::string> problems;
};

}  // namespace rivadisk
