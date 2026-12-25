// RivaDisk - GPLv3 - see LICENSE
// M2: NTFS fast path through FSCTL_ENUM_USN_DATA with OpenFileById() size
// queries, plus a parallel FindFirstFileExW walker for non-NTFS, non-elevated
// or subdirectory scans. Reparse points are never traversed.

#pragma once

#include <atomic>
#include <string_view>

#include "core/IDiskScanner.hpp"

namespace rivadisk::windows {

class WindowsDiskScanner final : public IDiskScanner {
public:
    [[nodiscard]] std::string_view backendName() const noexcept override;

    ScanResult scan(const ScanOptions& options, const ProgressCallback& progress = {},
                    const PartialResultCallback& partial = {}) override;

    void requestCancel() override;
    [[nodiscard]] bool isScanning() const noexcept override;

private:
    std::atomic_bool m_cancelled{false};
    std::atomic_bool m_cancelPending{false};
    std::atomic_bool m_scanning{false};
};

}  // namespace rivadisk::windows
