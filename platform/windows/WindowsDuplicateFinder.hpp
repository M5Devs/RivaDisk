// RivaDisk - GPLv3 - see LICENSE
// Milestone 1 skeleton. M4 adds MFT-assisted candidate collection, a persistent
// hash cache keyed by FILE_ID_INFO and content hashing off the GUI thread.

#pragma once

#include <atomic>
#include <string_view>

#include "core/IDuplicateFinder.hpp"

namespace rivadisk::windows {

class WindowsDuplicateFinder final : public IDuplicateFinder {
public:
    [[nodiscard]] std::string_view backendName() const noexcept override;

    DuplicateScanResult scan(const DuplicateScanOptions& options,
                             const ProgressCallback& progress = {}) override;

    void requestCancel() override;

private:
    std::atomic_bool m_cancelled{false};
};

}  // namespace rivadisk::windows
