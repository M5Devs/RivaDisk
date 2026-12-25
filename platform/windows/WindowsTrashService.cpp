// RivaDisk - GPLv3 - see LICENSE

#include "platform/windows/WindowsTrashService.hpp"

#include <windows.h>
#include <shellapi.h>

#include <string>
#include <vector>

#include "core/CleanupSafety.hpp"

namespace rivadisk::windows {

bool WindowsTrashService::isAvailable() const noexcept {
    return true;
}

bool WindowsTrashService::moveToTrash(const std::filesystem::path& path, std::string* error) {
    if (path.empty() || cleanup::isProtectedPath(path) || cleanup::isSymlinkOrUnknown(path)) {
        if (error != nullptr) *error = "refused protected or reparse-point trash source";
        return false;
    }
    std::wstring from = path.wstring();
    from.push_back(L'\0');
    from.push_back(L'\0');

    SHFILEOPSTRUCTW operation{};
    operation.wFunc = FO_DELETE;
    operation.pFrom = from.c_str();
    operation.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT |
                       FOF_NOCONFIRMMKDIR;
    const int result = ::SHFileOperationW(&operation);
    if (result == 0 && !operation.fAnyOperationsAborted) {
        return true;
    }
    if (error != nullptr) {
        *error = "SHFileOperationW failed with code " + std::to_string(result);
    }
    return false;
}

}  // namespace rivadisk::windows
