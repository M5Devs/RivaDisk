// RivaDisk - GPLv3 - see LICENSE
// Shared, Qt-free cleanup engine. Platform backends supply ISystemUtils and
// ITrashService; all matching, safety and verification logic stays here.

#pragma once

#include <atomic>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "core/ICleanupEngine.hpp"
#include "core/ISystemUtils.hpp"
#include "core/ITrashService.hpp"
#include "core/RuleLoader.hpp"

namespace rivadisk {

class CleanupEngine final : public ICleanupEngine {
public:
    CleanupEngine(const ISystemUtils& systemUtils, ITrashService& trash,
                  std::filesystem::path rulesDirectory = RuleLoader::defaultRulesDirectory(),
                  std::string platform = {});

    [[nodiscard]] std::string_view backendName() const noexcept override;
    [[nodiscard]] std::vector<CleanupRule> loadRules() const override;
    [[nodiscard]] std::vector<ProjectArtifactRule> loadProjectArtifactRules() const override;

    [[nodiscard]] CleanupScanResult scanRules(
        const std::vector<CleanupRule>& rules,
        const ProgressCallback& progress = {}) override;
    [[nodiscard]] CleanupOutcome executeCleanup(
        const CleanupRequest& request,
        const ProgressCallback& progress = {}) override;

    void requestCancel() override;

    [[nodiscard]] const RuleCatalog& catalog() const;

private:
    [[nodiscard]] CleanupScanResult scanRulesInternal(const std::vector<CleanupRule>& rules,
                                                       const ProgressCallback& progress);
    [[nodiscard]] bool collectMatchingFiles(const CleanupRule& rule,
                                             const std::filesystem::path& root,
                                             std::vector<std::filesystem::path>& files,
                                             std::vector<std::string>& problems) const;
    [[nodiscard]] bool collectAllFiles(const std::filesystem::path& root,
                                       std::vector<std::filesystem::path>& files,
                                       std::vector<std::string>& problems) const;
    void removeEmptyDirectories(const std::filesystem::path& root,
                                std::uint64_t& removedDirectories);
    [[nodiscard]] bool removePermanently(const std::filesystem::path& path,
                                         ByteCount& releasedBytes,
                                         std::uint64_t& removedFiles,
                                         std::uint64_t& removedDirectories,
                                         std::vector<CleanupFailure>& failures);
    [[nodiscard]] bool targetGone(const CleanupItem& item) const;

    const ISystemUtils& m_systemUtils;
    ITrashService& m_trash;
    std::filesystem::path m_rulesDirectory;
    std::string m_platform;
    mutable RuleCatalog m_catalog;
    mutable bool m_catalogLoaded = false;
    std::atomic_bool m_cancelled{false};
};

}  // namespace rivadisk
