// RivaDisk - GPLv3 - see LICENSE
// macOS cleanup facade. Compiled only on APPLE; uses ~/.Trash and Darwin
// template variables from MacOSSystemUtils.

#pragma once

#include <memory>
#include <string_view>
#include <vector>

#include "core/CleanupEngine.hpp"
#include "core/ICleanupEngine.hpp"
#include "platform/unix/macos/MacOSSystemUtils.hpp"
#include "platform/unix/macos/MacOSTrashService.hpp"

namespace rivadisk::macos {

class MacOSCleanupEngine final : public ICleanupEngine {
public:
    MacOSCleanupEngine();

    [[nodiscard]] std::string_view backendName() const noexcept override;
    [[nodiscard]] std::vector<CleanupRule> loadRules() const override;
    [[nodiscard]] std::vector<ProjectArtifactRule> loadProjectArtifactRules() const override;

    [[nodiscard]] CleanupScanResult scanRules(
        const std::vector<CleanupRule>& rules,
        const ProgressCallback& progress = {}) override;
    [[nodiscard]] CleanupOutcome executeCleanup(
        const CleanupRequest& request,
        const ProgressCallback& progress = {}) override;

    void requestCancel() override;

private:
    std::unique_ptr<MacOSSystemUtils> m_systemUtils;
    std::unique_ptr<MacOSTrashService> m_trash;
    std::unique_ptr<CleanupEngine> m_engine;
};

}  // namespace rivadisk::macos
