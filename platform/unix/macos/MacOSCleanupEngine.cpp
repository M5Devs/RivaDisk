// RivaDisk - GPLv3 - see LICENSE

#include "platform/unix/macos/MacOSCleanupEngine.hpp"

namespace rivadisk::macos {

MacOSCleanupEngine::MacOSCleanupEngine()
    : m_systemUtils(std::make_unique<MacOSSystemUtils>()),
      m_trash(std::make_unique<MacOSTrashService>()),
      m_engine(std::make_unique<CleanupEngine>(*m_systemUtils, *m_trash,
                                               RuleLoader::defaultRulesDirectory(), "macos")) {}

std::string_view MacOSCleanupEngine::backendName() const noexcept {
    return "macos/cleanup+rules-v3+trash";
}

std::vector<CleanupRule> MacOSCleanupEngine::loadRules() const {
    return m_engine->loadRules();
}

std::vector<ProjectArtifactRule> MacOSCleanupEngine::loadProjectArtifactRules() const {
    return m_engine->loadProjectArtifactRules();
}

CleanupScanResult MacOSCleanupEngine::scanRules(const std::vector<CleanupRule>& rules,
                                                const ProgressCallback& progress) {
    return m_engine->scanRules(rules, progress);
}

CleanupOutcome MacOSCleanupEngine::executeCleanup(const CleanupRequest& request,
                                                  const ProgressCallback& progress) {
    return m_engine->executeCleanup(request, progress);
}

void MacOSCleanupEngine::requestCancel() {
    m_engine->requestCancel();
}

}  // namespace rivadisk::macos
