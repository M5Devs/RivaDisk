// RivaDisk - GPLv3 - see LICENSE
// Qt-free rule evaluator: applicability gates, root-template expansion,
// matcher-tree evaluation and read-only measurement.

#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "core/CleanupTypes.hpp"
#include "core/ISystemUtils.hpp"

namespace rivadisk {

struct ResolvedCleanupRoot {
    CleanupRoot spec;
    std::filesystem::path path;
};

class RuleEvaluator {
public:
    explicit RuleEvaluator(const ISystemUtils& systemUtils);

    [[nodiscard]] bool isApplicable(const CleanupRule& rule,
                                    std::string* reason = nullptr) const;

    [[nodiscard]] std::vector<ResolvedCleanupRoot> resolveRoots(const CleanupRule& rule) const;

    [[nodiscard]] bool matches(const CleanupRule& rule, const std::filesystem::path& root,
                               const std::filesystem::path& path,
                               const std::filesystem::file_status& status) const;

    /// Measures one expanded root without deleting anything. Safety violations
    /// are reported in `problems` and produce no item.
    [[nodiscard]] CleanupItem measureRoot(const CleanupRule& rule,
                                          const ResolvedCleanupRoot& root,
                                          std::vector<std::string>& problems) const;

    [[nodiscard]] static bool matcherMatches(const CleanupMatcher& matcher,
                                             const std::filesystem::path& root,
                                             const std::filesystem::path& path,
                                             const std::filesystem::file_status& status);

private:
    [[nodiscard]] bool evaluateApplicability(const CleanupApplicability& probe,
                                             const CleanupRule& rule,
                                             std::string* reason) const;
    [[nodiscard]] bool executableAvailable(std::string_view name) const;
    [[nodiscard]] bool rootIsUsable(const std::filesystem::path& path) const;

    const ISystemUtils& m_systemUtils;
};

}  // namespace rivadisk
