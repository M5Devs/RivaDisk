// RivaDisk - GPLv3 - see LICENSE
// Cross-platform browser/recent-file discovery and trash-first privacy cleanup.
// Only known profile locations are inspected; no generic home-wide deletion.

#pragma once

#include <atomic>
#include <string>
#include <string_view>

#include "core/IPrivacyCleaner.hpp"
#include "core/ITrashService.hpp"
#include "core/ISystemUtils.hpp"

namespace rivadisk {

class PrivacyCleaner final : public IPrivacyCleaner {
public:
    PrivacyCleaner(const ISystemUtils& systemUtils, ITrashService& trash, std::string platform);

    [[nodiscard]] std::string_view backendName() const noexcept override;
    [[nodiscard]] PrivacyScanResult scan(const PrivacyScanOptions& options,
                                         const ProgressCallback& progress = {}) override;
    [[nodiscard]] PrivacyCleanResult clean(const std::vector<PrivacyItem>& items,
                                           bool permanent = false,
                                           bool dryRun = true) override;
    void requestCancel() override;

private:
    const ISystemUtils& m_systemUtils;
    ITrashService& m_trash;
    std::string m_platform;
    std::atomic_bool m_cancelled{false};
};

}  // namespace rivadisk
