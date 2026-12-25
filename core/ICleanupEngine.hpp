// RivaDisk - GPLv3 - see LICENSE
// Deep-cleanup backend: loads declarative TOML rules, measures their roots and
// executes a confirmed cleanup plan. Deletion policy (dry-run, protection,
// elevated-access rules) stays in core-facing implementations, never in the UI.

#pragma once

#include <functional>
#include <string_view>
#include <vector>

#include "core/CleanupTypes.hpp"
#include "core/Types.hpp"

namespace rivadisk {

class ICleanupEngine {
public:
    using ProgressCallback = std::function<void(const ScanProgress&)>;

    virtual ~ICleanupEngine() = default;

    [[nodiscard]] virtual std::string_view backendName() const noexcept = 0;

    /// Parses and validates every rule shipped in `rules/` for this platform.
    /// Invalid rules are reported, never silently dropped.
    virtual std::vector<CleanupRule> loadRules() const = 0;

    /// Measures the supplied rules without touching the filesystem contents.
    virtual CleanupScanResult scan(const std::vector<CleanupRule>& rules,
                                   const ProgressCallback& progress = {}) = 0;

    /// Executes a plan. `request.dryRun == true` must only simulate deletion
    /// and report what would be released.
    virtual CleanupOutcome execute(const CleanupRequest& request,
                                   const ProgressCallback& progress = {}) = 0;

    virtual void requestCancel() = 0;
};

}  // namespace rivadisk
