// RivaDisk - GPLv3 - see LICENSE

#include "platform/unix/UnixSystemUtils.hpp"

#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <unistd.h>

#include <cstdlib>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace rivadisk::unix {
namespace {

std::optional<std::string> envValue(const char* name) {
    if (const char* value = std::getenv(name); value != nullptr && *value != '\0') {
        return std::string(value);
    }
    return std::nullopt;
}

/// /proc/self/mounts escapes spaces and tabs as octal sequences.
std::string decodeMountField(const std::string& field) {
    std::string out;
    out.reserve(field.size());
    for (std::size_t i = 0; i < field.size(); ++i) {
        if (field[i] == '\\' && i + 3 < field.size()) {
            const std::string octal = field.substr(i + 1, 3);
            out.push_back(static_cast<char>(std::strtol(octal.c_str(), nullptr, 8)));
            i += 3;
        } else {
            out.push_back(field[i]);
        }
    }
    return out;
}

bool isPseudoFileSystem(const std::string& type) {
    static const std::vector<std::string> kDenied{
        "proc",   "sysfs",    "devtmpfs", "devpts", "securityfs", "debugfs",
        "tracefs", "pstore",  "bpf",      "autofs", "mqueue",     "hugetlbfs",
        "configfs", "fusectl", "ramfs",   "binfmt_misc", "rpc_pipefs",
    };
    for (const std::string& denied : kDenied) {
        if (type == denied) {
            return true;
        }
    }
    return false;
}

std::string unameField(int field) {
    struct utsname info {};
    if (::uname(&info) != 0) {
        return {};
    }
    switch (field) {
        case 0:
            return info.sysname;
        case 1:
            return info.release;
        default:
            return info.machine;
    }
}

}  // namespace

std::string_view UnixSystemUtils::backendName() const noexcept {
    return "unix/posix";
}

SystemCapabilities UnixSystemUtils::capabilities() const {
    SystemCapabilities caps;
    caps.osName = unameField(0);
    caps.osVersion = unameField(1);
    caps.architecture = unameField(2);
    caps.posixSyscalls = true;
    caps.privilegeElevation = true;
    // Everything else needs its own milestone: M2 scanning, M3 cleanup,
    // M4 duplicates, M5 uninstaller/startup/privacy.
    return caps;
}

std::vector<VolumeInfo> UnixSystemUtils::volumes() const {
    std::vector<VolumeInfo> result;

    std::ifstream mounts("/proc/self/mounts");
    if (!mounts) {
        return result;
    }

    std::string line;
    while (std::getline(mounts, line)) {
        std::istringstream fields(line);
        std::string device;
        std::string mountPoint;
        std::string type;
        std::string options;
        if (!(fields >> device >> mountPoint >> type >> options)) {
            continue;
        }
        if (isPseudoFileSystem(type)) {
            continue;
        }

        VolumeInfo volume;
        volume.device = decodeMountField(device);
        volume.mountPoint = decodeMountField(mountPoint);
        volume.fileSystem = type;
        volume.label = volume.mountPoint.filename().string();
        if (volume.label.empty()) {
            volume.label = "/";
        }
        volume.id = volume.device + ":" + volume.mountPoint.string();
        volume.removable = volume.mountPoint.string().rfind("/media/", 0) == 0 ||
                           volume.mountPoint.string().rfind("/run/media/", 0) == 0;

        struct statvfs stats {};
        if (::statvfs(volume.mountPoint.c_str(), &stats) != 0) {
            continue;
        }
        const std::uint64_t fragment = stats.f_frsize != 0 ? stats.f_frsize : stats.f_bsize;
        volume.totalBytes = static_cast<ByteCount>(stats.f_blocks) * fragment;
        volume.freeBytes = static_cast<ByteCount>(stats.f_bfree) * fragment;
        volume.availableBytes = static_cast<ByteCount>(stats.f_bavail) * fragment;
        volume.ready = volume.totalBytes > 0;
        volume.isRootVolume = volume.mountPoint == "/";

        if (volume.ready) {
            result.push_back(std::move(volume));
        }
    }

    return result;
}

std::filesystem::path UnixSystemUtils::homeDirectory() const {
    if (const auto home = envValue("HOME")) {
        return std::filesystem::path(*home);
    }
    return {};
}

std::filesystem::path UnixSystemUtils::tempDirectory() const {
    if (const auto tmp = envValue("TMPDIR")) {
        return std::filesystem::path(*tmp);
    }
    return std::filesystem::path("/tmp");
}

bool UnixSystemUtils::isElevated() const noexcept {
    return ::geteuid() == 0;
}

std::filesystem::path UnixSystemUtils::resolvePathTemplate(std::string_view tmpl) const {
    const std::filesystem::path home = homeDirectory();

    std::unordered_map<std::string, std::filesystem::path> variables;
    variables.emplace("home", home);
    variables.emplace("temp", tempDirectory());
    const auto cacheHome = envValue("XDG_CACHE_HOME");
    const auto configHome = envValue("XDG_CONFIG_HOME");
    const auto dataHome = envValue("XDG_DATA_HOME");
    const auto stateHome = envValue("XDG_STATE_HOME");
    variables.emplace("user_cache", cacheHome ? std::filesystem::path(*cacheHome) : home / ".cache");
    variables.emplace("user_config",
                      configHome ? std::filesystem::path(*configHome) : home / ".config");
    variables.emplace("user_data",
                      dataHome ? std::filesystem::path(*dataHome) : home / ".local" / "share");
    variables.emplace("user_state",
                      stateHome ? std::filesystem::path(*stateHome) : home / ".local" / "state");

    std::string expanded;
    expanded.reserve(tmpl.size() + 16);
    for (std::size_t i = 0; i < tmpl.size();) {
        if (tmpl.compare(i, 2, "${") == 0) {
            const std::size_t close = tmpl.find('}', i + 2);
            if (close == std::string_view::npos) {
                return {};
            }
            const std::string name(tmpl.substr(i + 2, close - i - 2));
            const auto it = variables.find(name);
            if (it == variables.end() || it->second.empty()) {
                return {};
            }
            expanded += it->second.string();
            i = close + 1;
            continue;
        }
        expanded.push_back(tmpl[i]);
        ++i;
    }
    return std::filesystem::path(expanded);
}

}  // namespace rivadisk::unix
