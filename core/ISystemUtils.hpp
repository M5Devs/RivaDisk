// RivaDisk - GPLv3 - see LICENSE
// Host inspection that every feature needs: volumes, home/temp locations,
// privilege level, template expansion for cleanup rules and capability flags.

#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "core/SystemTypes.hpp"

namespace rivadisk {

class ISystemUtils {
public:
    virtual ~ISystemUtils() = default;

    [[nodiscard]] virtual std::string_view backendName() const noexcept = 0;

    [[nodiscard]] virtual SystemCapabilities capabilities() const = 0;
    [[nodiscard]] virtual std::vector<VolumeInfo> volumes() const = 0;

    [[nodiscard]] virtual std::filesystem::path homeDirectory() const = 0;
    [[nodiscard]] virtual std::filesystem::path tempDirectory() const = 0;

    [[nodiscard]] virtual bool isElevated() const noexcept = 0;

    /// Reveals `target` in the platform file manager. Files are selected in
    /// their parent folder; directories are opened directly. Returns false when
    /// no handler could be started (headless/Android without an intent bridge).
    [[nodiscard]] virtual bool openInFileManager(const std::filesystem::path& target) const = 0;

    /// Expands a rule root template such as "${home}/.cache" or
    /// "${local_app_data}\\Temp". Unknown variables yield an empty path so the
    /// caller can report the rule as unavailable instead of guessing.
    [[nodiscard]] virtual std::filesystem::path resolvePathTemplate(std::string_view tmpl) const = 0;
};

}  // namespace rivadisk
