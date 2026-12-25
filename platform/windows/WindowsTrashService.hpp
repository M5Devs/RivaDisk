// RivaDisk - GPLv3 - see LICENSE
// Win32 Recycle Bin integration (SHFileOperationW, Windows 7+).

#pragma once

#include <filesystem>
#include <string>

#include "core/ITrashService.hpp"

namespace rivadisk::windows {

class WindowsTrashService final : public ITrashService {
public:
    [[nodiscard]] bool isAvailable() const noexcept override;
    bool moveToTrash(const std::filesystem::path& path, std::string* error = nullptr) override;
};

}  // namespace rivadisk::windows
