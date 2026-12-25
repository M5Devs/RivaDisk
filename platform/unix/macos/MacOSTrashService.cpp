// RivaDisk - GPLv3 - see LICENSE

#include "platform/unix/macos/MacOSTrashService.hpp"

#include <cstdlib>
#include <system_error>

#include "core/CleanupSafety.hpp"

namespace rivadisk::macos {

MacOSTrashService::MacOSTrashService(std::filesystem::path trashRoot)
    : m_trashRoot(std::move(trashRoot)) {
    if (m_trashRoot.empty()) {
        const char* home = std::getenv("HOME");
        if (home != nullptr && *home != '\0') {
            m_trashRoot = std::filesystem::path(home) / ".Trash";
        }
    }
}

bool MacOSTrashService::isAvailable() const noexcept {
    return !m_trashRoot.empty();
}

std::filesystem::path MacOSTrashService::uniqueName(const std::string& base) const {
    const std::string stem = base.empty() ? "item" : base;
    for (int index = 0; index < 10000; ++index) {
        const std::string candidate = index == 0 ? stem : stem + "." + std::to_string(index);
        std::error_code error;
        if (!std::filesystem::exists(m_trashRoot / candidate, error)) {
            return candidate;
        }
    }
    return stem + ".9999";
}

bool MacOSTrashService::moveToTrash(const std::filesystem::path& path, std::string* error) {
    if (!isAvailable()) {
        if (error != nullptr) *error = "no macOS user Trash directory is available";
        return false;
    }
    if (path.empty() || cleanup::isProtectedPath(path) || cleanup::isSymlinkOrUnknown(path)) {
        if (error != nullptr) *error = "refused protected or symlinked trash source";
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(m_trashRoot, ec);
    if (ec) {
        if (error != nullptr) *error = ec.message();
        return false;
    }
    const std::filesystem::path destination =
        m_trashRoot / uniqueName(path.filename().string());
    std::filesystem::rename(path, destination, ec);
    if (!ec) {
        return true;
    }
    // External volumes are on a different device. Copy and only then remove
    // the source; symlinks are recreated rather than followed.
    ec.clear();
    std::filesystem::copy(path, destination,
                          std::filesystem::copy_options::recursive |
                              std::filesystem::copy_options::copy_symlinks,
                          ec);
    if (ec) {
        std::filesystem::remove_all(destination, ec);
        if (error != nullptr) *error = "cannot move item into Trash: " + ec.message();
        return false;
    }
    std::error_code removeError;
    std::filesystem::remove_all(path, removeError);
    if (removeError) {
        std::filesystem::remove_all(destination, ec);
        if (error != nullptr) *error = "cannot remove source after copy: " + removeError.message();
        return false;
    }
    return true;
}

}  // namespace rivadisk::macos
