// RivaDisk - GPLv3 - see LICENSE
// Linux/Android cleanup facade. Rule parsing, matching and safety live in
// rivadisk_core; this class supplies the POSIX host and FreeDesktop trash.

#pragma once

#include <memory>
#include <string_view>
#include <vector>

#include "core/CleanupEngine.hpp"
#include "core/ICleanupEngine.hpp"
#include "platform/unix/linux/LinuxSystemUtils.hpp"
#include "platform/unix/linux/LinuxTrashService.hpp"

namespace rivadisk::linux {

class LinuxCleanupEngine final : public ICleanupEngine {
public:
    LinuxCleanupEngine();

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
    std::unique_ptr<LinuxSystemUtils> m_systemUtils;
    std::unique_ptr<LinuxTrashService> m_trash;
    std::unique_ptr<CleanupEngine> m_engine;
};

}  // namespace rivadisk::linux
