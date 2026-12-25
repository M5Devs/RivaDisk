// RivaDisk - GPLv3 - see LICENSE

#include "platform/windows/WindowsCleanupEngine.hpp"

namespace rivadisk::windows {

WindowsCleanupEngine::WindowsCleanupEngine()
    : m_systemUtils(std::make_unique<WindowsSystemUtils>()),
      m_trash(std::make_unique<WindowsTrashService>()),
      m_engine(std::make_unique<CleanupEngine>(*m_systemUtils, *m_trash,
                                               RuleLoader::defaultRulesDirectory(), "windows")) {}

std::string_view WindowsCleanupEngine::backendName() const noexcept {
    return "win32/cleanup+rules-v3+recycle-bin";
}

std::vector<CleanupRule> WindowsCleanupEngine::loadRules() const {
    return m_engine->loadRules();
}

std::vector<ProjectArtifactRule> WindowsCleanupEngine::loadProjectArtifactRules() const {
    return m_engine->loadProjectArtifactRules();
}

CleanupScanResult WindowsCleanupEngine::scanRules(const std::vector<CleanupRule>& rules,
                                                  const ProgressCallback& progress) {
    return m_engine->scanRules(rules, progress);
}

CleanupOutcome WindowsCleanupEngine::executeCleanup(const CleanupRequest& request,
                                                    const ProgressCallback& progress) {
    return m_engine->executeCleanup(request, progress);
}

void WindowsCleanupEngine::requestCancel() {
    m_engine->requestCancel();
}

}  // namespace rivadisk::windows
