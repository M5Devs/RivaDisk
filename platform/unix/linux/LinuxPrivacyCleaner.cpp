// RivaDisk - GPLv3 - see LICENSE

#include "platform/unix/linux/LinuxPrivacyCleaner.hpp"

namespace rivadisk::linux {

LinuxPrivacyCleaner::LinuxPrivacyCleaner()
    : m_cleaner(m_systemUtils, m_trash, "linux") {}

std::string_view LinuxPrivacyCleaner::backendName() const noexcept {
    return m_cleaner.backendName();
}

PrivacyScanResult LinuxPrivacyCleaner::scan(const PrivacyScanOptions& options,
                                            const ProgressCallback& progress) {
    return m_cleaner.scan(options, progress);
}

PrivacyCleanResult LinuxPrivacyCleaner::clean(const std::vector<PrivacyItem>& items,
                                              bool permanent, bool dryRun) {
    return m_cleaner.clean(items, permanent, dryRun);
}

void LinuxPrivacyCleaner::requestCancel() {
    m_cleaner.requestCancel();
}

}  // namespace rivadisk::linux
