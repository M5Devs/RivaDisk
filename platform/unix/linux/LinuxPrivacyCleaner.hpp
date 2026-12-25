// RivaDisk - GPLv3 - see LICENSE

#pragma once

#include <string_view>

#include "core/IPrivacyCleaner.hpp"
#include "core/PrivacyCleaner.hpp"
#include "platform/unix/linux/LinuxSystemUtils.hpp"
#include "platform/unix/linux/LinuxTrashService.hpp"

namespace rivadisk::linux {

class LinuxPrivacyCleaner final : public IPrivacyCleaner {
public:
    LinuxPrivacyCleaner();
    [[nodiscard]] std::string_view backendName() const noexcept override;
    [[nodiscard]] PrivacyScanResult scan(const PrivacyScanOptions& options,
                                         const ProgressCallback& progress = {}) override;
    [[nodiscard]] PrivacyCleanResult clean(const std::vector<PrivacyItem>& items, bool permanent,
                                           bool dryRun) override;
    void requestCancel() override;

private:
    LinuxSystemUtils m_systemUtils;
    LinuxTrashService m_trash;
    PrivacyCleaner m_cleaner;
};

}  // namespace rivadisk::linux
