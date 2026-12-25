// RivaDisk - GPLv3 - see LICENSE
// macOS user trash: moves items into ~/.Trash. Compiled only on APPLE.

#pragma once

#include <filesystem>
#include <string>

#include "core/ITrashService.hpp"

namespace rivadisk::macos {

class MacOSTrashService final : public ITrashService {
public:
    explicit MacOSTrashService(std::filesystem::path trashRoot = {});

    [[nodiscard]] bool isAvailable() const noexcept override;
    [[nodiscard]] std::filesystem::path location() const override { return m_trashRoot; }
    bool moveToTrash(const std::filesystem::path& path, std::string* error = nullptr) override;

private:
    [[nodiscard]] std::filesystem::path uniqueName(const std::string& base) const;

    std::filesystem::path m_trashRoot;
};

}  // namespace rivadisk::macos
