// RivaDisk - GPLv3 - see LICENSE

#pragma once

#include <string_view>

#include "core/IPrivacyCleaner.hpp"
#include "core/PrivacyCleaner.hpp"
#include "platform/unix/macos/MacOSSystemUtils.hpp"
#include "platform/unix/macos/MacOSTrashService.hpp"

namespace rivadisk::macos {

class MacOSPrivacyCleaner final : public IPrivacyCleaner {
public:
    MacOSPrivacyCleaner();
    [[nodiscard]] std::string_view backendName() const noexcept override;
    [[nodiscard]] PrivacyScanResult scan(const PrivacyScanOptions& options,
                                         const ProgressCallback& progress = {}) override;
    [[nodiscard]] PrivacyCleanResult clean(const std::vector<PrivacyItem>& items, bool permanent,
                                           bool dryRun) override;
    void requestCancel() override;

private:
    MacOSSystemUtils m_systemUtils;
    MacOSTrashService m_trash;
    PrivacyCleaner m_cleaner;
};

}  // namespace rivadisk::macos
