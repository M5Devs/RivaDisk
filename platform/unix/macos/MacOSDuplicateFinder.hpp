// RivaDisk - GPLv3 - see LICENSE
// Milestone 1 skeleton. M4 adds size bucketing, a bounded hash cache and
// partial-content hashing to avoid reading multi-gigabyte files twice.

#pragma once

#include <atomic>
#include <string_view>

#include "core/IDuplicateFinder.hpp"

namespace rivadisk::macos {

class MacOSDuplicateFinder final : public IDuplicateFinder {
public:
    [[nodiscard]] std::string_view backendName() const noexcept override;

    DuplicateScanResult scan(const DuplicateScanOptions& options,
                             const ProgressCallback& progress = {}) override;

    void requestCancel() override;

private:
    std::atomic_bool m_cancelled{false};
};

}  // namespace rivadisk::macos
