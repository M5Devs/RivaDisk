// RivaDisk - GPLv3 - see LICENSE
// Windows cleanup facade. Rules, matchers and safety are shared in core; this
// class supplies Win32 host paths and the Recycle Bin.

#pragma once

#include <memory>
#include <string_view>
#include <vector>

#include "core/CleanupEngine.hpp"
#include "core/ICleanupEngine.hpp"
#include "platform/windows/WindowsSystemUtils.hpp"
#include "platform/windows/WindowsTrashService.hpp"

namespace rivadisk::windows {

class WindowsCleanupEngine final : public ICleanupEngine {
public:
    WindowsCleanupEngine();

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
    std::unique_ptr<WindowsSystemUtils> m_systemUtils;
    std::unique_ptr<WindowsTrashService> m_trash;
    std::unique_ptr<CleanupEngine> m_engine;
};

}  // namespace rivadisk::windows
