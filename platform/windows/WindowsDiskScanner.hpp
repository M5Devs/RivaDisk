// RivaDisk - GPLv3 - see LICENSE
// Milestone 1 skeleton. M2 will read the NTFS Master File Table once through
// FSCTL_ENUM_USN_DATA (falling back to a Win32 walk on ReFS/FAT), reconstruct
// the directory tree from parent references and aggregate in parallel.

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
    std::atomic_bool m_scanning{false};
};

}  // namespace rivadisk::windows
