// RivaDisk - GPLv3 - see LICENSE

#pragma once

#include <atomic>
#include <string_view>

#include "core/IAppManager.hpp"

namespace rivadisk::windows {

class WindowsAppManager final : public IAppManager {
public:
    [[nodiscard]] std::string_view backendName() const noexcept override;
    [[nodiscard]] AppInventoryResult listApplications() override;
    [[nodiscard]] AppLeftoverScanResult scanLeftovers(
        const std::vector<InstalledApp>& apps, const ProgressCallback& progress = {}) override;
    void requestCancel() override;

private:
    std::atomic_bool m_cancelled{false};
};

}  // namespace rivadisk::windows
