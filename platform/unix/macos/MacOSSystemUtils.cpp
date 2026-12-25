// RivaDisk - GPLv3 - see LICENSE

#include "platform/unix/macos/MacOSSystemUtils.hpp"

#include <pwd.h>
#include <sys/mount.h>
#include <sys/param.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace rivadisk::macos {
namespace {

std::optional<std::string> envValue(const char* name) {
    if (const char* value = std::getenv(name); value != nullptr && *value != '\0') {
        return std::string(value);
    }
    return std::nullopt;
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

bool isVirtualFileSystem(const char* type) {
    if (type == nullptr) {
        return true;
    }
    const std::string name(type);
    return name == "devfs" || name == "autofs" || name == "map" || name == "nullfs";
}

}  // namespace

std::string_view MacOSSystemUtils::backendName() const noexcept {
    return "macos/getfsstat+getattrlistbulk";
}

SystemCapabilities MacOSSystemUtils::capabilities() const {
    SystemCapabilities caps;
    caps.osName = "macOS";
    caps.osVersion = unameField(1);
    caps.architecture = unameField(2);
    caps.posixSyscalls = true;
    caps.privilegeElevation = true;
    caps.startupManagement = true;
    caps.privacyCleanup = true;
    caps.packageInventory = true;
    return caps;
}

std::vector<VolumeInfo> MacOSSystemUtils::volumes() const {
    std::vector<VolumeInfo> result;

    int count = ::getfsstat(nullptr, 0, MNT_NOWAIT);
    if (count <= 0) {
        return result;
    }
    std::vector<struct statfs> mounts(static_cast<std::size_t>(count));
    count = ::getfsstat(mounts.data(), static_cast<int>(mounts.size() * sizeof(struct statfs)),
                        MNT_NOWAIT);
    if (count <= 0) {
        return result;
    }

    for (int i = 0; i < count; ++i) {
        const struct statfs& stats = mounts[static_cast<std::size_t>(i)];
        if (isVirtualFileSystem(stats.f_fstypename)) {
            continue;
        }
        const std::uint64_t blockSize = stats.f_bsize > 0 ? stats.f_bsize : 1;
        VolumeInfo volume;
        volume.device = stats.f_mntfromname;
        volume.mountPoint = std::filesystem::path(stats.f_mntonname);
        volume.fileSystem = stats.f_fstypename;
        volume.label = volume.mountPoint.filename().string();
        if (volume.label.empty()) {
            volume.label = "/";
        }
        volume.id = volume.device + ":" + volume.mountPoint.string();
        volume.removable = volume.mountPoint.string().rfind("/Volumes/", 0) == 0;
        volume.totalBytes = static_cast<ByteCount>(stats.f_blocks) * blockSize;
        volume.freeBytes = static_cast<ByteCount>(stats.f_bfree) * blockSize;
        volume.availableBytes = static_cast<ByteCount>(stats.f_bavail) * blockSize;
        volume.ready = volume.totalBytes > 0;
        volume.isRootVolume = volume.mountPoint == std::filesystem::path("/");
        if (volume.ready) {
            result.push_back(std::move(volume));
        }
    }
    return result;
}

std::filesystem::path MacOSSystemUtils::homeDirectory() const {
    if (const auto home = envValue("HOME")) {
        return std::filesystem::path(*home);
    }
    if (const struct passwd* entry = ::getpwuid(::getuid()); entry != nullptr &&
                                                        entry->pw_dir != nullptr) {
        return std::filesystem::path(entry->pw_dir);
    }
    return {};
}

std::filesystem::path MacOSSystemUtils::tempDirectory() const {
    char buffer[MAXPATHLEN] = {};
    const std::size_t length = ::confstr(_CS_DARWIN_USER_TEMP_DIR, buffer, sizeof(buffer));
    if (length > 0 && length <= sizeof(buffer)) {
        return std::filesystem::path(buffer);
    }
    if (const auto tmp = envValue("TMPDIR")) {
        return std::filesystem::path(*tmp);
    }
    return std::filesystem::path("/tmp");
}

bool MacOSSystemUtils::isElevated() const noexcept {
    return ::geteuid() == 0;
}

bool MacOSSystemUtils::openInFileManager(const std::filesystem::path& target) const {
    if (target.empty()) {
        return false;
    }
    std::error_code error;
    const bool directory = std::filesystem::is_directory(target, error);
    const std::string path = target.string();
    const pid_t pid = ::fork();
    if (pid < 0) {
        return false;
    }
    if (pid == 0) {
        const pid_t grandchild = ::fork();
        if (grandchild == 0) {
            if (directory) {
                ::execl("/usr/bin/open", "open", path.c_str(), static_cast<char*>(nullptr));
            } else {
                ::execl("/usr/bin/open", "open", "-R", path.c_str(),
                        static_cast<char*>(nullptr));
            }
            ::_exit(127);
        }
        ::_exit(0);
    }
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

std::filesystem::path MacOSSystemUtils::resolvePathTemplate(std::string_view tmpl) const {
    const std::filesystem::path home = homeDirectory();

    std::unordered_map<std::string, std::filesystem::path> variables;
    variables.emplace("home", home);
    variables.emplace("temp", tempDirectory());
    variables.emplace("user_cache", home / "Library" / "Caches");
    variables.emplace("user_config", home / "Library" / "Application Support");
    variables.emplace("user_data", home / "Library" / "Application Support");
    variables.emplace("user_state", home / "Library" / "Saved Application State");
    variables.emplace("user_library", home / "Library");
    variables.emplace("application_support", home / "Library" / "Application Support");
    variables.emplace("darwin_user_cache", tempDirectory().parent_path() / "C");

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

}  // namespace rivadisk::macos
