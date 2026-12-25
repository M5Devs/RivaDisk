// RivaDisk - GPLv3 - see LICENSE
// Platform trash abstraction. Cleanup defaults to moving data here; permanent
// deletion is only reached when the caller explicitly asks for it.

#pragma once

#include <filesystem>
#include <string>

namespace rivadisk {

class ITrashService {
public:
    virtual ~ITrashService() = default;

    [[nodiscard]] virtual bool isAvailable() const noexcept = 0;

    /// User-visible Trash root, when the backend has one. Windows uses the
    /// shell Recycle Bin and may return an empty path.
    [[nodiscard]] virtual std::filesystem::path location() const { return {}; }

    /// Moves one file, symlink-free directory or regular file to the platform
    /// trash. Returns false and fills `error` when the item was not moved.
    virtual bool moveToTrash(const std::filesystem::path& path, std::string* error = nullptr) = 0;
};

}  // namespace rivadisk
