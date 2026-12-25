// RivaDisk - GPLv3 - see LICENSE

#pragma once

#include <functional>
#include <string_view>
#include <vector>

#include "core/PrivacyTypes.hpp"
#include "core/Types.hpp"

namespace rivadisk {

class IPrivacyCleaner {
public:
    using ProgressCallback = std::function<void(const ScanProgress&)>;
    virtual ~IPrivacyCleaner() = default;

    [[nodiscard]] virtual std::string_view backendName() const noexcept = 0;
    [[nodiscard]] virtual PrivacyScanResult scan(const PrivacyScanOptions& options,
                                                 const ProgressCallback& progress = {}) = 0;

    /// Trash-first by default. Browser data is only moved when the browser is
    /// closed; the UI is responsible for confirming that condition.
    [[nodiscard]] virtual PrivacyCleanResult clean(const std::vector<PrivacyItem>& items,
                                                   bool permanent = false,
                                                   bool dryRun = true) = 0;

    virtual void requestCancel() = 0;
};

}  // namespace rivadisk
