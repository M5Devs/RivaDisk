// RivaDisk - GPLv3 - see LICENSE

#include "platform/windows/WindowsDiskScanner.hpp"

#include <chrono>

namespace rivadisk::windows {

std::string_view WindowsDiskScanner::backendName() const noexcept {
    return "win32/mft";
}

ScanResult WindowsDiskScanner::scan(const ScanOptions& options, const ProgressCallback& progress,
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
        result.error = ScanError{
            "E_NOT_IMPLEMENTED",
            "NTFS MFT scanning (FSCTL_ENUM_USN_DATA) is scheduled for Milestone 2",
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

void WindowsDiskScanner::requestCancel() {
    m_cancelled.store(true, std::memory_order_relaxed);
}

bool WindowsDiskScanner::isScanning() const noexcept {
    return m_scanning.load(std::memory_order_relaxed);
}

}  // namespace rivadisk::windows
