// RivaDisk - GPLv3 - see LICENSE

#pragma once

#include <string_view>

#include "core/IPrivacyCleaner.hpp"
#include "core/PrivacyCleaner.hpp"
#include "platform/windows/WindowsSystemUtils.hpp"
#include "platform/windows/WindowsTrashService.hpp"

namespace rivadisk::windows {

class WindowsPrivacyCleaner final : public IPrivacyCleaner {
public:
    WindowsPrivacyCleaner();
    [[nodiscard]] std::string_view backendName() const noexcept override;
    [[nodiscard]] PrivacyScanResult scan(const PrivacyScanOptions& options,
                                         const ProgressCallback& progress = {}) override;
    [[nodiscard]] PrivacyCleanResult clean(const std::vector<PrivacyItem>& items, bool permanent,
                                           bool dryRun) override;
    void requestCancel() override;

private:
    WindowsSystemUtils m_systemUtils;
    WindowsTrashService m_trash;
    PrivacyCleaner m_cleaner;
};

}  // namespace rivadisk::windows
