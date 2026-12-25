// RivaDisk - GPLv3 - see LICENSE

#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "core/Types.hpp"

namespace rivadisk {

enum class StartupKind : std::uint8_t {
    XdgAutostart,
    SystemdUser,
    RegistryRun,
    StartupFolder,
    LaunchAgent,
};

enum class StartupScope : std::uint8_t {
    User,
    System,
};

struct StartupEntry {
    std::string id;
    std::string name;
    std::string command;
    StartupKind kind = StartupKind::XdgAutostart;
    StartupScope scope = StartupScope::User;
    std::filesystem::path sourcePath;
    bool enabled = true;
    bool canToggle = false;
    std::string description;
};

struct StartupListResult {
    bool ok = false;
    ScanError error;
    std::vector<StartupEntry> entries;
    std::vector<std::string> problems;
};

struct StartupActionResult {
    bool ok = false;
    ScanError error;
};

}  // namespace rivadisk
