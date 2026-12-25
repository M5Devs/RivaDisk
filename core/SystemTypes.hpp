// RivaDisk - GPLv3 - see LICENSE

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "core/Types.hpp"

namespace rivadisk {

struct VolumeInfo {
    std::string id;
    std::string label;
    std::filesystem::path mountPoint;
    std::string fileSystem;
    std::string device;
    ByteCount totalBytes = 0;
    ByteCount freeBytes = 0;
    ByteCount availableBytes = 0;
    bool removable = false;
    bool ready = true;
    bool isRootVolume = false;
};

/// What the running backend can actually do on this host. The UI uses it to
/// hide pages instead of offering features the platform cannot support
/// (MangoDisk hides Windows-only pages on Linux the same way).
struct SystemCapabilities {
    std::string osName;
    std::string osVersion;
    std::string architecture;
    bool mftScanning = false;
    bool posixSyscalls = false;
    bool privilegeElevation = false;
    bool startupManagement = false;
    bool applicationUninstall = false;
    bool privacyCleanup = false;
    bool packageInventory = false;
};

struct StartupEntry {
    std::string id;
    std::string name;
    std::string command;
    std::string location;
    std::string scope;
    bool enabled = true;
    bool requiresElevation = false;
};

}  // namespace rivadisk
