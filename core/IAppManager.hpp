// RivaDisk - GPLv3 - see LICENSE

#pragma once

#include <functional>
#include <string_view>
#include <vector>

#include "core/AppTypes.hpp"
#include "core/Types.hpp"

namespace rivadisk {

class IAppManager {
public:
    using ProgressCallback = std::function<void(const ScanProgress&)>;
    virtual ~IAppManager() = default;

    [[nodiscard]] virtual std::string_view backendName() const noexcept = 0;

    /// Read-only inventory. A missing package database is an empty inventory,
    /// not a fatal error.
    [[nodiscard]] virtual AppInventoryResult listApplications() = 0;

    /// Finds app-specific cache/config/data roots for the selected apps. It
    /// never removes anything; the UI sends selected leftovers to trash.
    [[nodiscard]] virtual AppLeftoverScanResult scanLeftovers(
        const std::vector<InstalledApp>& apps, const ProgressCallback& progress = {}) = 0;

    virtual void requestCancel() = 0;
};

}  // namespace rivadisk
