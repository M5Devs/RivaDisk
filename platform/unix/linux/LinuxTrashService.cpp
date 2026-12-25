// RivaDisk - GPLv3 - see LICENSE

#include "platform/unix/linux/LinuxTrashService.hpp"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <system_error>

#include "core/CleanupSafety.hpp"

namespace rivadisk::linux {
namespace {

std::string envOr(std::string_view name, std::string fallback) {
    const char* value = std::getenv(std::string(name).c_str());
    return value != nullptr && *value != '\0' ? std::string(value) : std::move(fallback);
}

std::string urlEncode(std::string_view value) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string encoded;
    encoded.reserve(value.size() * 3);
    for (unsigned char c : value) {
        if (std::isalnum(c) != 0 || c == '/' || c == '-' || c == '_' || c == '.' || c == '~') {
            encoded.push_back(static_cast<char>(c));
        } else {
            encoded.push_back('%');
            encoded.push_back(kHex[c >> 4]);
            encoded.push_back(kHex[c & 0x0F]);
        }
    }
    return encoded;
}

std::string deletionDate() {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    std::ostringstream text;
    text << std::put_time(&local, "%Y-%m-%dT%H:%M:%S");
    return text.str();
}

}  // namespace

LinuxTrashService::LinuxTrashService(std::filesystem::path trashRoot)
    : m_trashRoot(std::move(trashRoot)), m_explicitRoot(!m_trashRoot.empty()) {
    if (m_trashRoot.empty()) {
#ifdef __ANDROID__
        return;
#else
        const std::string dataHome = envOr("XDG_DATA_HOME", {});
        if (!dataHome.empty()) {
            m_trashRoot = std::filesystem::path(dataHome) / "Trash";
        } else {
            const std::string home = envOr("HOME", {});
            if (!home.empty()) {
                m_trashRoot = std::filesystem::path(home) / ".local" / "share" / "Trash";
            }
        }
#endif
    }
}

bool LinuxTrashService::isAvailable() const noexcept {
#ifdef __ANDROID__
    return m_explicitRoot;
#else
    return !m_trashRoot.empty();
#endif
}

bool LinuxTrashService::ensureLayout(std::string* error) {
    std::error_code ec;
    std::filesystem::create_directories(m_trashRoot / "files", ec);
    if (ec) {
        if (error != nullptr) *error = "cannot create trash files directory: " + ec.message();
        return false;
    }
    std::filesystem::create_directories(m_trashRoot / "info", ec);
    if (ec) {
        if (error != nullptr) *error = "cannot create trash info directory: " + ec.message();
        return false;
    }
    std::filesystem::permissions(m_trashRoot / "files",
                                 std::filesystem::perms::owner_all |
                                     std::filesystem::perms::group_read |
                                     std::filesystem::perms::group_exec,
                                 std::filesystem::perm_options::replace, ec);
    ec.clear();
    return true;
}

std::filesystem::path LinuxTrashService::uniqueTrashName(const std::string& base) const {
    const std::string stem = base.empty() ? "item" : base;
    for (int index = 0; index < 10000; ++index) {
        const std::string candidate = index == 0 ? stem : stem + "." + std::to_string(index);
        std::error_code ec;
        if (!std::filesystem::exists(m_trashRoot / "files" / candidate, ec) &&
            !std::filesystem::exists(m_trashRoot / "info" / (candidate + ".trashinfo"), ec)) {
            return candidate;
        }
    }
    return stem + ".9999";
}

bool LinuxTrashService::moveToTrash(const std::filesystem::path& path, std::string* error) {
    if (!isAvailable()) {
        if (error != nullptr) *error = "no FreeDesktop trash directory is available";
        return false;
    }
    if (path.empty() || cleanup::isProtectedPath(path) || cleanup::isSymlinkOrUnknown(path)) {
        if (error != nullptr) *error = "refused protected or symlinked trash source";
        return false;
    }
    if (!ensureLayout(error)) {
        return false;
    }
    std::error_code ec;
    const std::filesystem::path absolute = std::filesystem::absolute(path, ec);
    if (ec) {
        if (error != nullptr) *error = ec.message();
        return false;
    }
    const std::string name = uniqueTrashName(path.filename().string());
    const std::filesystem::path infoPath = m_trashRoot / "info" / (name + ".trashinfo");
    const std::filesystem::path destination = m_trashRoot / "files" / name;

    std::ofstream info(infoPath, std::ios::binary);
    if (!info) {
        if (error != nullptr) *error = "cannot write .trashinfo file";
        return false;
    }
    info << "[Trash Info]\n"
         << "Path=" << urlEncode(absolute.string()) << "\n"
         << "DeletionDate=" << deletionDate() << "\n";
    info.close();
    if (!info) {
        std::filesystem::remove(infoPath, ec);
        if (error != nullptr) *error = "cannot finish .trashinfo file";
        return false;
    }

    std::filesystem::rename(path, destination, ec);
    if (ec) {
        // Cross-device moves are common for removable volumes. Copy first and
        // only then remove the source; symlinks are recreated, never followed.
        ec.clear();
        std::filesystem::copy(path, destination,
                              std::filesystem::copy_options::recursive |
                                  std::filesystem::copy_options::copy_symlinks,
                              ec);
        if (ec) {
            std::filesystem::remove_all(destination, ec);
            std::filesystem::remove(infoPath, ec);
            if (error != nullptr) *error = "cannot move item into trash: " + ec.message();
            return false;
        }
        std::error_code removeError;
        std::filesystem::remove_all(path, removeError);
        if (removeError) {
            std::filesystem::remove_all(destination, ec);
            std::filesystem::remove(infoPath, ec);
            if (error != nullptr) *error = "cannot remove source after copy: " + removeError.message();
            return false;
        }
    }
    return true;
}

}  // namespace rivadisk::linux
