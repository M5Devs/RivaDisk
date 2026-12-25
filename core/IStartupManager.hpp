// RivaDisk - GPLv3 - see LICENSE

#pragma once

#include <string_view>
#include <vector>

#include "core/StartupTypes.hpp"

namespace rivadisk {

class IStartupManager {
public:
    virtual ~IStartupManager() = default;

    [[nodiscard]] virtual std::string_view backendName() const noexcept = 0;
    [[nodiscard]] virtual StartupListResult listEntries() = 0;

    /// Disable first, delete never. System-scope entries are read-only unless
    /// the backend can safely write them.
    [[nodiscard]] virtual StartupActionResult setEnabled(const StartupEntry& entry, bool enabled) = 0;

    virtual void requestCancel() = 0;
};

}  // namespace rivadisk
