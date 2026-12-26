// RivaDisk - GPLv3 - see LICENSE

#include "platform/unix/linux/LinuxSystemUtils.hpp"

#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace rivadisk::linux {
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

/// Appends a volume once, skipping duplicates and unreadable mounts.
void appendVolume(std::vector<VolumeInfo>& volumes, const std::string& device,
                  const std::string& mountPoint, const std::string& type, bool removable) {
    for (const VolumeInfo& existing : volumes) {
        if (existing.mountPoint == std::filesystem::path(mountPoint)) {
            return;
        }
    }
    struct statvfs stats {};
    if (::statvfs(mountPoint.c_str(), &stats) != 0) {
        return;
    }
    const std::uint64_t fragment = stats.f_frsize != 0 ? stats.f_frsize : stats.f_bsize;

    VolumeInfo volume;
    volume.device = device;
    volume.mountPoint = std::filesystem::path(mountPoint);
    volume.fileSystem = type;
    volume.label = volume.mountPoint.filename().string();
    if (volume.label.empty()) {
        volume.label = "/";
    }
    volume.id = device + ":" + mountPoint;
    volume.removable = removable;
    volume.totalBytes = static_cast<ByteCount>(stats.f_blocks) * fragment;
    volume.freeBytes = static_cast<ByteCount>(stats.f_bfree) * fragment;
    volume.availableBytes = static_cast<ByteCount>(stats.f_bavail) * fragment;
    volume.ready = volume.totalBytes > 0;
    volume.isRootVolume = mountPoint == "/";
    if (volume.ready) {
        volumes.push_back(std::move(volume));
    }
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

std::string_view LinuxSystemUtils::backendName() const noexcept {
#ifdef __ANDROID__
    return "android/openat+getdents64+statx(fstatat-fallback)";
#else
    return "linux/openat+getdents64+statx(fstatat-fallback)";
#endif
}

SystemCapabilities LinuxSystemUtils::capabilities() const {
    SystemCapabilities caps;
#ifdef __ANDROID__
    caps.osName = "Android";
#else
    caps.osName = unameField(0);
#endif
    caps.osVersion = unameField(1);
    caps.architecture = unameField(2);
    caps.posixSyscalls = true;
    caps.privilegeElevation = true;
    caps.startupManagement = true;
    caps.privacyCleanup = true;
    caps.packageInventory = true;
    // Application inventory and leftover scanning are available; delegated
    // package-manager removal is a later milestone.
    return caps;
}

std::vector<VolumeInfo> LinuxSystemUtils::volumes() const {
    std::vector<VolumeInfo> result;

    // std::ifstream cannot be used for this on 32-bit Android with
    // _FILE_OFFSET_BITS=64 (fseeko is hidden before API 24), and the mount table
    // is a plain line stream anyway.
    std::FILE* mounts = std::fopen("/proc/self/mounts", "r");
    if (mounts == nullptr) {
        mounts = std::fopen("/proc/mounts", "r");
    }
    if (mounts == nullptr) {
        return result;
    }
    char lineBuffer[4096];
    while (std::fgets(lineBuffer, sizeof(lineBuffer), mounts) != nullptr) {
        std::string line(lineBuffer);
        if (!line.empty() && line.back() == '\n') line.pop_back();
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
        const std::string decodedMount = decodeMountField(mountPoint);
        const bool removable = decodedMount.rfind("/media/", 0) == 0 ||
                               decodedMount.rfind("/run/media/", 0) == 0 ||
                               decodedMount.rfind("/storage/", 0) == 0;
        appendVolume(result, decodeMountField(device), decodedMount, type, removable);
    }
    std::fclose(mounts);

#ifdef __ANDROID__
    // Scoped storage presents shared storage through a FUSE mount that is not
    // always listed in /proc/self/mounts; probe the stable aliases directly.
    std::error_code error;
    if (std::filesystem::is_directory("/storage/emulated/0", error)) {
        appendVolume(result, "/storage/emulated/0", "/storage/emulated/0", "fuse", true);
    } else if (std::filesystem::is_directory("/sdcard", error)) {
        appendVolume(result, "/sdcard", "/sdcard", "fuse", true);
    }
#endif

    if (result.empty()) {
        // Containers/hardened Android may hide the mount table entirely.
        appendVolume(result, "/dev/root", "/", "unknown", false);
    }
    return result;
}

std::filesystem::path LinuxSystemUtils::homeDirectory() const {
#ifdef __ANDROID__
    // Shared storage is the useful analysis scope on Android; the app's private
    // HOME is usually /data/user/0/<package>, which is not user-visible.
    std::error_code error;
    const std::filesystem::path storage("/storage/emulated/0");
    if (std::filesystem::is_directory(storage, error)) {
        return storage;
    }
#endif
    if (const auto home = envValue("HOME")) {
        return std::filesystem::path(*home);
    }
    return {};
}

std::filesystem::path LinuxSystemUtils::tempDirectory() const {
    if (const auto tmp = envValue("TMPDIR")) {
        return std::filesystem::path(*tmp);
    }
#ifdef __ANDROID__
    std::error_code error;
    if (std::filesystem::is_directory("/data/local/tmp", error)) {
        return std::filesystem::path("/data/local/tmp");
    }
#endif
    return std::filesystem::path("/tmp");
}

bool LinuxSystemUtils::isElevated() const noexcept {
    return ::geteuid() == 0;
}

bool LinuxSystemUtils::openInFileManager(const std::filesystem::path& target) const {
#if defined(__ANDROID__)
    // Android needs an Intent/JNI bridge owned by the Qt activity; the plain
    // POSIX backend cannot start one.
    (void)target;
    return false;
#else
    if (target.empty()) {
        return false;
    }
    std::error_code error;
    std::filesystem::path directory = target;
    if (!std::filesystem::is_directory(target, error)) {
        directory = target.parent_path();
    }
    if (directory.empty()) {
        directory = "/";
    }
    const std::string path = directory.string();
    const pid_t pid = ::fork();
    if (pid < 0) {
        return false;
    }
    if (pid == 0) {
        const pid_t grandchild = ::fork();
        if (grandchild == 0) {
            ::execlp("xdg-open", "xdg-open", path.c_str(), static_cast<char*>(nullptr));
            ::_exit(127);
        }
        ::_exit(0);
    }
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
#endif
}

std::filesystem::path LinuxSystemUtils::resolvePathTemplate(std::string_view tmpl) const {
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
#ifdef __ANDROID__
    variables.emplace("android_storage", home);
    variables.emplace("sdcard", home);
#endif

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

}  // namespace rivadisk::linux
