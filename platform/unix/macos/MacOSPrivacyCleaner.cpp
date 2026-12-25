// RivaDisk - GPLv3 - see LICENSE

#include "platform/unix/macos/MacOSPrivacyCleaner.hpp"

namespace rivadisk::macos {

MacOSPrivacyCleaner::MacOSPrivacyCleaner()
    : m_cleaner(m_systemUtils, m_trash, "macos") {}

std::string_view MacOSPrivacyCleaner::backendName() const noexcept {
    return m_cleaner.backendName();
}

PrivacyScanResult MacOSPrivacyCleaner::scan(const PrivacyScanOptions& options,
                                            const ProgressCallback& progress) {
    return m_cleaner.scan(options, progress);
}

PrivacyCleanResult MacOSPrivacyCleaner::clean(const std::vector<PrivacyItem>& items,
                                              bool permanent, bool dryRun) {
    return m_cleaner.clean(items, permanent, dryRun);
}

void MacOSPrivacyCleaner::requestCancel() {
    m_cleaner.requestCancel();
}

}  // namespace rivadisk::macos
