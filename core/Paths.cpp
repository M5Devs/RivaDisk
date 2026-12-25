// RivaDisk - GPLv3 - see LICENSE

#include "core/Paths.hpp"

#include <cstdlib>

#ifndef RIVADISK_RULES_DIR
#define RIVADISK_RULES_DIR "rules"
#endif

#ifndef RIVADISK_INSTALL_RULES_DIR
#define RIVADISK_INSTALL_RULES_DIR ""
#endif

namespace rivadisk {
namespace {

std::filesystem::path envPath(const char* name) {
    if (const char* value = std::getenv(name); value != nullptr && *value != '\0') {
        return std::filesystem::path(value);
    }
    return {};
}

}  // namespace

std::filesystem::path rulesDirectory() {
    // Packaged builds set RIVADISK_RULES_DIR; source runs use the path baked in
    // at configure time.
    const auto overridePath = envPath("RIVADISK_RULES_DIR");
    if (!overridePath.empty()) {
        return overridePath;
    }
    const std::filesystem::path sourcePath(RIVADISK_RULES_DIR);
    std::error_code error;
    if (std::filesystem::is_directory(sourcePath, error)) {
        return sourcePath;
    }
    const std::filesystem::path installPath(RIVADISK_INSTALL_RULES_DIR);
    if (!installPath.empty() && std::filesystem::is_directory(installPath, error)) {
        return installPath;
    }
    return sourcePath;
}

std::filesystem::path applicationDataDirectory() {
    const auto xdg = envPath("XDG_DATA_HOME");
    if (!xdg.empty()) {
        return xdg / "rivadisk";
    }
    const auto appData = envPath("APPDATA");
    if (!appData.empty()) {
        return appData / "RivaDisk";
    }
    const auto home = envPath("HOME");
    if (!home.empty()) {
        return home / ".local" / "share" / "rivadisk";
    }
    return std::filesystem::temp_directory_path() / "rivadisk";
}

}  // namespace rivadisk
