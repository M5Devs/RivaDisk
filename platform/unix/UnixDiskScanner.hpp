// RivaDisk - GPLv3 - see LICENSE
// Milestone 1 skeleton. The real walker will open directories with openat(2)
// + O_DIRECTORY and read them with getdents64(2), stat with statx(2)
// (STATX_BTIME/STATX_ALL) and aggregate in parallel worker threads, mirroring
// MangoDisk's `mangodisk-platform/src/linux/analysis.rs`.

#pragma once

#include <atomic>
#include <string_view>

#include "core/IDiskScanner.hpp"

namespace rivadisk::unix {

class UnixDiskScanner final : public IDiskScanner {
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

}  // namespace rivadisk::unix
