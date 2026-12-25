// RivaDisk - GPLv3 - see LICENSE
// Milestone 1 skeleton. M3 adds registry-aware rule roots, restore-point
// friendly deletion and an elevated helper for SYSTEM-owned locations.

#pragma once

#include <atomic>
#include <string_view>
#include <vector>

#include "core/ICleanupEngine.hpp"

namespace rivadisk::windows {

class WindowsCleanupEngine final : public ICleanupEngine {
public:
    [[nodiscard]] std::string_view backendName() const noexcept override;

    [[nodiscard]] std::vector<CleanupRule> loadRules() const override;
    CleanupScanResult scan(const std::vector<CleanupRule>& rules,
                           const ProgressCallback& progress = {}) override;
    CleanupOutcome execute(const CleanupRequest& request,
                           const ProgressCallback& progress = {}) override;

    void requestCancel() override;

private:
    std::atomic_bool m_cancelled{false};
};

}  // namespace rivadisk::windows
