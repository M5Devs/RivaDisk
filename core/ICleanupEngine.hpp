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
    [[nodiscard]] virtual std::vector<CleanupRule> loadRules() const = 0;

    /// Project-artifact rules (Schema v1) imported from MangoDisk. They are
    /// exposed for project-aware scanners and the UI's project-artifact group.
    [[nodiscard]] virtual std::vector<ProjectArtifactRule> loadProjectArtifactRules() const {
        return {};
    }

    /// Read-only evaluation: applicable rules and their matched roots, with
    /// exact reclaimable byte counts. Deletes nothing.
    [[nodiscard]] virtual CleanupScanResult scanRules(
        const std::vector<CleanupRule>& rules,
        const ProgressCallback& progress = {}) = 0;

    /// Alias used by the UI and older callers; read-only.
    [[nodiscard]] virtual CleanupScanResult previewCleanup(
        const std::vector<CleanupRule>& rules,
        const ProgressCallback& progress = {}) {
        return scanRules(rules, progress);
    }

    /// Executes a plan. `request.dryRun == true` must only simulate deletion
    /// and report what would be released. Without `request.permanent`, every
    /// item is moved to the platform trash.
    [[nodiscard]] virtual CleanupOutcome executeCleanup(
        const CleanupRequest& request,
        const ProgressCallback& progress = {}) = 0;

    /// Compatibility aliases for the M1/M2 interface.
    [[nodiscard]] CleanupScanResult scan(const std::vector<CleanupRule>& rules,
                                         const ProgressCallback& progress = {}) {
        return scanRules(rules, progress);
    }
    [[nodiscard]] CleanupOutcome execute(const CleanupRequest& request,
                                         const ProgressCallback& progress = {}) {
        return executeCleanup(request, progress);
    }

    virtual void requestCancel() = 0;
};

}  // namespace rivadisk
