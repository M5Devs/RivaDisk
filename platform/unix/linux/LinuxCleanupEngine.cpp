// RivaDisk - GPLv3 - see LICENSE

#include "platform/unix/linux/LinuxCleanupEngine.hpp"

namespace rivadisk::linux {

LinuxCleanupEngine::LinuxCleanupEngine()
    : m_systemUtils(std::make_unique<LinuxSystemUtils>()),
      m_trash(std::make_unique<LinuxTrashService>()),
      m_engine(std::make_unique<CleanupEngine>(*m_systemUtils, *m_trash,
                                               RuleLoader::defaultRulesDirectory(), "linux")) {}

std::string_view LinuxCleanupEngine::backendName() const noexcept {
#ifdef __ANDROID__
    return "android/cleanup+rules-v3+no-trash";
#else
    return "linux/cleanup+rules-v3+trash";
#endif
}

std::vector<CleanupRule> LinuxCleanupEngine::loadRules() const {
    return m_engine->loadRules();
}

std::vector<ProjectArtifactRule> LinuxCleanupEngine::loadProjectArtifactRules() const {
    return m_engine->loadProjectArtifactRules();
}

CleanupScanResult LinuxCleanupEngine::scanRules(const std::vector<CleanupRule>& rules,
                                                const ProgressCallback& progress) {
    return m_engine->scanRules(rules, progress);
}

CleanupOutcome LinuxCleanupEngine::executeCleanup(const CleanupRequest& request,
                                                  const ProgressCallback& progress) {
    return m_engine->executeCleanup(request, progress);
}

void LinuxCleanupEngine::requestCancel() {
    m_engine->requestCancel();
}

}  // namespace rivadisk::linux
