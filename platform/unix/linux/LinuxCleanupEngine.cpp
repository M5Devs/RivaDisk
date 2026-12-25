// RivaDisk - GPLv3 - see LICENSE

#include "platform/unix/linux/LinuxCleanupEngine.hpp"

namespace rivadisk::linux {

std::string_view LinuxCleanupEngine::backendName() const noexcept {
    return "unix/cleanup";
}

std::vector<CleanupRule> LinuxCleanupEngine::loadRules() const {
    // M3 reads rules/linux/**/*.toml through the TOML loader. Returning an
    // empty set (instead of invented rules) keeps M1 honest.
    return {};
}

CleanupScanResult LinuxCleanupEngine::scan(const std::vector<CleanupRule>& /*rules*/,
                                          const ProgressCallback& progress) {
    m_cancelled.store(false, std::memory_order_relaxed);

    CleanupScanResult result;
    result.ok = false;
    result.error = ScanError{
        "E_NOT_IMPLEMENTED",
        "Declarative cleanup scanning is scheduled for Milestone 3",
    };
    if (progress) {
        ScanProgress event;
        event.phase = ScanPhase::Failed;
        progress(event);
    }
    return result;
}

CleanupOutcome LinuxCleanupEngine::execute(const CleanupRequest& request,
                                          const ProgressCallback& progress) {
    CleanupOutcome outcome;
    outcome.dryRun = request.dryRun;
    outcome.ok = false;
    outcome.error = ScanError{
        "E_NOT_IMPLEMENTED",
        "Cleanup execution is scheduled for Milestone 3; nothing was deleted",
    };
    if (progress) {
        ScanProgress event;
        event.phase = ScanPhase::Failed;
        progress(event);
    }
    return outcome;
}

void LinuxCleanupEngine::requestCancel() {
    m_cancelled.store(true, std::memory_order_relaxed);
}

}  // namespace rivadisk::linux
