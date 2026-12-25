// RivaDisk - GPLv3 - see LICENSE
// POSIX host inspection. Volume enumeration uses /proc/self/mounts + statvfs;
// the native scanner will use getdents64/statx (Linux) or FTS (BSD/macOS).

#pragma once

#include <string_view>

#include "core/ISystemUtils.hpp"

namespace rivadisk::unix {

class UnixSystemUtils final : public ISystemUtils {
public:
    [[nodiscard]] std::string_view backendName() const noexcept override;

    [[nodiscard]] SystemCapabilities capabilities() const override;
    [[nodiscard]] std::vector<VolumeInfo> volumes() const override;

    [[nodiscard]] std::filesystem::path homeDirectory() const override;
    [[nodiscard]] std::filesystem::path tempDirectory() const override;

    [[nodiscard]] bool isElevated() const noexcept override;

    [[nodiscard]] std::filesystem::path resolvePathTemplate(std::string_view tmpl) const override;
};

}  // namespace rivadisk::unix
