// RivaDisk - GPLv3 - see LICENSE
// Milestone 1 skeleton. M4 adds size bucketing, a bounded hash cache and
// partial-content hashing to avoid reading multi-gigabyte files twice.

#pragma once

#include <string_view>

#include "core/DuplicateFinder.hpp"
#include "core/IDuplicateFinder.hpp"

namespace rivadisk::linux {

class LinuxDuplicateFinder final : public IDuplicateFinder {
public:
    [[nodiscard]] std::string_view backendName() const noexcept override;

    DuplicateScanResult scan(const DuplicateScanOptions& options,
                             const ProgressCallback& progress = {}) override;

    void requestCancel() override;

private:
    DuplicateFinder m_finder;
};

}  // namespace rivadisk::linux
