// RivaDisk - GPLv3 - see LICENSE

#include "platform/windows/WindowsPrivacyCleaner.hpp"

namespace rivadisk::windows {

WindowsPrivacyCleaner::WindowsPrivacyCleaner()
    : m_cleaner(m_systemUtils, m_trash, "windows") {}

std::string_view WindowsPrivacyCleaner::backendName() const noexcept {
    return m_cleaner.backendName();
}

PrivacyScanResult WindowsPrivacyCleaner::scan(const PrivacyScanOptions& options,
                                              const ProgressCallback& progress) {
    return m_cleaner.scan(options, progress);
}

PrivacyCleanResult WindowsPrivacyCleaner::clean(const std::vector<PrivacyItem>& items,
                                                bool permanent, bool dryRun) {
    return m_cleaner.clean(items, permanent, dryRun);
}

void WindowsPrivacyCleaner::requestCancel() {
    m_cleaner.requestCancel();
}

}  // namespace rivadisk::windows
