// RivaDisk - GPLv3 - see LICENSE
// Win32 host inspection. Volume enumeration uses GetLogicalDriveStringsW +
// GetDiskFreeSpaceExW; privileged cleanup still goes through a separate
// elevated helper process, never an in-process token elevation.

#pragma once

#include <string_view>

#include "core/ISystemUtils.hpp"

namespace rivadisk::windows {

class WindowsSystemUtils final : public ISystemUtils {
public:
    [[nodiscard]] std::string_view backendName() const noexcept override;

    [[nodiscard]] SystemCapabilities capabilities() const override;
    [[nodiscard]] std::vector<VolumeInfo> volumes() const override;

    [[nodiscard]] std::filesystem::path homeDirectory() const override;
    [[nodiscard]] std::filesystem::path tempDirectory() const override;

    [[nodiscard]] bool isElevated() const noexcept override;
    [[nodiscard]] bool openInFileManager(const std::filesystem::path& target) const override;

    [[nodiscard]] std::filesystem::path resolvePathTemplate(std::string_view tmpl) const override;
};

}  // namespace rivadisk::windows
