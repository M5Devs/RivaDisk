// RivaDisk - GPLv3 - see LICENSE

#include "platform/windows/WindowsCleanupEngine.hpp"

namespace rivadisk::windows {

std::string_view WindowsCleanupEngine::backendName() const noexcept {
    return "win32/cleanup";
}

std::vector<CleanupRule> WindowsCleanupEngine::loadRules() const {
    return {};
}

CleanupScanResult WindowsCleanupEngine::scan(const std::vector<CleanupRule>& /*rules*/,
                                             const ProgressCallback& progress) {
    m_cancelled.store(false, std::memory_order_relaxed);

    CleanupScanResult result;
    result.error = ScanError{"E_NOT_IMPLEMENTED",
                             "Declarative cleanup scanning is scheduled for Milestone 3"};
    if (progress) {
        ScanProgress event;
        event.phase = ScanPhase::Failed;
        progress(event);
    }
    return result;
}

CleanupOutcome WindowsCleanupEngine::execute(const CleanupRequest& request,
                                             const ProgressCallback& progress) {
    CleanupOutcome outcome;
    outcome.dryRun = request.dryRun;
    outcome.error = ScanError{"E_NOT_IMPLEMENTED",
                              "Cleanup execution is scheduled for Milestone 3; nothing was deleted"};
    if (progress) {
        ScanProgress event;
        event.phase = ScanPhase::Failed;
        progress(event);
    }
    return outcome;
}

void WindowsCleanupEngine::requestCancel() {
    m_cancelled.store(true, std::memory_order_relaxed);
}

}  // namespace rivadisk::windows
