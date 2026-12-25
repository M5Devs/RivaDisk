// RivaDisk - GPLv3 - see LICENSE

#include "platform/unix/UnixDiskScanner.hpp"

#include <chrono>
#include <utility>

namespace rivadisk::unix {

std::string_view UnixDiskScanner::backendName() const noexcept {
    return "unix/getdents64+statx";
}

ScanResult UnixDiskScanner::scan(const ScanOptions& options, const ProgressCallback& progress,
                                 const PartialResultCallback& /*partial*/) {
    m_cancelled.store(false, std::memory_order_relaxed);
    m_scanning.store(true, std::memory_order_relaxed);

    const auto started = std::chrono::steady_clock::now();
    ScanResult result;
    result.root = options.root;

    ScanProgress announcement;
    announcement.phase = ScanPhase::Enumerating;
    announcement.currentPath = options.root;
    if (progress) {
        progress(announcement);
    }

    if (m_cancelled.load(std::memory_order_relaxed)) {
        result.cancelled = true;
        result.error = ScanError{"E_CANCELLED", "Scan cancelled before it started"};
    } else {
        // M2 replaces this with the native walker. The error is surfaced in the
        // UI verbatim instead of returning a plausible-looking empty tree.
        result.error = ScanError{
            "E_NOT_IMPLEMENTED",
            "Space analysis backend is a Milestone 1 stub; the getdents64/statx walker lands in M2",
        };
    }

    result.elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started);
    m_scanning.store(false, std::memory_order_relaxed);

    ScanProgress finished;
    finished.phase = result.error ? ScanPhase::Failed : ScanPhase::Finished;
    finished.currentPath = options.root;
    if (progress) {
        progress(finished);
    }
    return result;
}

void UnixDiskScanner::requestCancel() {
    m_cancelled.store(true, std::memory_order_relaxed);
}

bool UnixDiskScanner::isScanning() const noexcept {
    return m_scanning.load(std::memory_order_relaxed);
}

}  // namespace rivadisk::unix
