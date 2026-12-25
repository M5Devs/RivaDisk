// RivaDisk - GPLv3 - see LICENSE
// FreeDesktop.org Trash implementation for Linux and compatible desktops.

#pragma once

#include <filesystem>
#include <string>

#include "core/ITrashService.hpp"

namespace rivadisk::linux {

class LinuxTrashService final : public ITrashService {
public:
    /// `trashRoot` is normally the platform Trash directory. Tests pass a
    /// temporary directory; an empty value uses $XDG_DATA_HOME/Trash or
    /// $HOME/.local/share/Trash.
    explicit LinuxTrashService(std::filesystem::path trashRoot = {});

    [[nodiscard]] bool isAvailable() const noexcept override;
    [[nodiscard]] std::filesystem::path location() const override { return m_trashRoot; }
    bool moveToTrash(const std::filesystem::path& path, std::string* error = nullptr) override;

    [[nodiscard]] const std::filesystem::path& trashRoot() const noexcept { return m_trashRoot; }

private:
    [[nodiscard]] bool ensureLayout(std::string* error);
    [[nodiscard]] std::filesystem::path uniqueTrashName(const std::string& base) const;

    std::filesystem::path m_trashRoot;
    bool m_explicitRoot = false;
};

}  // namespace rivadisk::linux
