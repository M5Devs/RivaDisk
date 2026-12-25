// RivaDisk - GPLv3 - see LICENSE

#include "platform/windows/WindowsDuplicateFinder.hpp"

namespace rivadisk::windows {

std::string_view WindowsDuplicateFinder::backendName() const noexcept {
    return "win32/duplicates";
}

DuplicateScanResult WindowsDuplicateFinder::scan(const DuplicateScanOptions& /*options*/,
                                                 const ProgressCallback& progress) {
    m_cancelled.store(false, std::memory_order_relaxed);

    DuplicateScanResult result;
    result.error =
        ScanError{"E_NOT_IMPLEMENTED", "Duplicate detection is scheduled for Milestone 4"};
    if (progress) {
        ScanProgress event;
        event.phase = ScanPhase::Failed;
        progress(event);
    }
    return result;
}

void WindowsDuplicateFinder::requestCancel() {
    m_cancelled.store(true, std::memory_order_relaxed);
}

}  // namespace rivadisk::windows
