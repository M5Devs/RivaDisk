// RivaDisk - GPLv3 - see LICENSE
// Parallel POSIX/Linux space scanner.
//
// A fixed pool of worker threads consumes directory tasks from a shared queue.
// Each worker opens a directory once with openat(2), drains it with getdents64(2)
// into a 64 KiB buffer, and stats every entry relative to the directory fd with
// statx(2). ENOSYS/EINVAL/EPERM switches to fstatat(2), or fstatat64(2) on
// 32-bit Android 4.4. Per-directory records are assembled into the FileNode tree
// after the workers finish, so no lock is ever held while walking.

#pragma once

#include <atomic>
#include <string_view>

#include "core/IDiskScanner.hpp"

namespace rivadisk::linux {

class LinuxDiskScanner final : public IDiskScanner {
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

}  // namespace rivadisk::linux
