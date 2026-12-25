// RivaDisk - GPLv3 - see LICENSE
// Project-workspace scanner for MangoDisk project-artifact rules. It recognizes
// project roots by marker files and measures disposable artifact directories
// inside them; deletion is executed through CleanupEngine/ITrashService.

#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "core/CleanupTypes.hpp"
#include "core/ISystemUtils.hpp"

namespace rivadisk {

struct ProjectScanOptions {
    std::filesystem::path root;
    std::uint32_t maxDepth = 8;
    bool includeHidden = false;
    std::string platform;
};

struct ProjectInfo {
    std::filesystem::path root;
    std::string ruleId;
    std::string name;
};

struct ProjectArtifactScanResult {
    bool ok = false;
    bool cancelled = false;
    ScanError error;
    std::vector<ProjectInfo> projects;
    std::vector<CleanupItem> items;
    ByteCount totalBytes = 0;
    std::uint64_t totalFiles = 0;
    std::vector<std::string> problems;
};

class ProjectArtifactScanner {
public:
    using ProgressCallback = std::function<void(const ScanProgress&)>;

    ProjectArtifactScanner(std::vector<ProjectArtifactRule> rules, std::string platform = {});

    [[nodiscard]] ProjectArtifactScanResult scan(const ProjectScanOptions& options,
                                                 const ProgressCallback& progress = {});
    void requestCancel();

private:
    [[nodiscard]] bool matches(const ProjectArtifactRule& rule,
                               const std::filesystem::path& projectRoot) const;
    [[nodiscard]] bool artifactExists(const ProjectArtifactRule& rule,
                                      const std::filesystem::path& projectRoot,
                                      const ProjectArtifact& artifact,
                                      std::vector<std::filesystem::path>& roots) const;
    [[nodiscard]] bool measure(const std::filesystem::path& root, ByteCount& bytes,
                               std::uint64_t& files, std::vector<std::string>& problems) const;

    std::vector<ProjectArtifactRule> m_rules;
    std::string m_platform;
    std::atomic_bool m_cancelled{false};
};

}  // namespace rivadisk
