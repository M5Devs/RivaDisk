// RivaDisk - GPLv3 - see LICENSE

#include "platform/unix/linux/LinuxDuplicateFinder.hpp"

namespace rivadisk::linux {

std::string_view LinuxDuplicateFinder::backendName() const noexcept {
    return "unix/duplicates";
}

DuplicateScanResult LinuxDuplicateFinder::scan(const DuplicateScanOptions& /*options*/,
                                              const ProgressCallback& progress) {
    m_cancelled.store(false, std::memory_order_relaxed);

    DuplicateScanResult result;
    result.ok = false;
    result.error = ScanError{
        "E_NOT_IMPLEMENTED",
        "Duplicate detection is scheduled for Milestone 4",
    };
    if (progress) {
        ScanProgress event;
        event.phase = ScanPhase::Failed;
        progress(event);
    }
    return result;
}

void LinuxDuplicateFinder::requestCancel() {
    m_cancelled.store(true, std::memory_order_relaxed);
}

}  // namespace rivadisk::linux
