// RivaDisk - GPLv3 - see LICENSE

#pragma once

#include <functional>
#include <string_view>
#include <vector>

#include "core/DuplicateTypes.hpp"
#include "core/Types.hpp"

namespace rivadisk {

class IDuplicateFinder {
public:
    using ProgressCallback = std::function<void(const ScanProgress&)>;

    virtual ~IDuplicateFinder() = default;

    [[nodiscard]] virtual std::string_view backendName() const noexcept = 0;

    /// Two-phase detection: size bucket, then content hash. Results are grouped
    /// and sorted by reclaimable space.
    virtual DuplicateScanResult scan(const DuplicateScanOptions& options,
                                     const ProgressCallback& progress = {}) = 0;

    virtual void requestCancel() = 0;
};

}  // namespace rivadisk
