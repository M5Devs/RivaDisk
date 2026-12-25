// RivaDisk - GPLv3 - see LICENSE

#include "core/ProjectArtifactScanner.hpp"

#include <algorithm>
#include <set>
#include <system_error>
#include <utility>

#include "core/CleanupSafety.hpp"
#include "core/Formatting.hpp"

namespace rivadisk {
namespace {

bool hasSuffix(const std::filesystem::path& path, std::string_view suffix) {
    const std::string name = path.filename().string();
    return name.size() >= suffix.size() &&
           name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0;
}

void report(const ProjectArtifactScanner::ProgressCallback& callback, ScanPhase phase,
            const std::filesystem::path& path, std::uint64_t entries, ByteCount bytes) {
    if (!callback) return;
    ScanProgress event;
    event.phase = phase;
    event.currentPath = path;
    event.entriesVisited = entries;
    event.bytesDiscovered = bytes;
    callback(event);
}

std::set<std::string> ignoredProjectDirectories() {
    return {".git", ".hg", ".svn", "node_modules", "target", "build", "dist", ".venv",
            "venv", "__pycache__", ".tox", ".next", ".nuxt", ".cache"};
}

}  // namespace

ProjectArtifactScanner::ProjectArtifactScanner(std::vector<ProjectArtifactRule> rules,
                                               std::string platform)
    : m_rules(std::move(rules)), m_platform(std::move(platform)) {}

void ProjectArtifactScanner::requestCancel() {
    m_cancelled.store(true, std::memory_order_relaxed);
}

bool ProjectArtifactScanner::matches(const ProjectArtifactRule& rule,
                                     const std::filesystem::path& projectRoot) const {
    std::error_code error;
    bool hasCondition = false;
    if (!rule.fileNamesAny.empty()) {
        hasCondition = true;
        const bool found = std::any_of(rule.fileNamesAny.begin(), rule.fileNamesAny.end(),
                                       [&](const std::string& name) {
                                           return std::filesystem::is_regular_file(projectRoot / name,
                                                                                   error);
                                       });
        if (!found) return false;
    }
    if (!rule.fileSuffixesAny.empty()) {
        hasCondition = true;
        bool found = false;
        for (std::filesystem::directory_iterator iterator(
                 projectRoot, std::filesystem::directory_options::skip_permission_denied, error),
             end;
             iterator != end && !error; iterator.increment(error)) {
            if (iterator->is_regular_file(error)) {
                for (const std::string& suffix : rule.fileSuffixesAny) {
                    if (hasSuffix(iterator->path(), suffix)) {
                        found = true;
                        break;
                    }
                }
            }
            if (found) break;
        }
        if (!found) return false;
    }
    if (!rule.relativePathsAll.empty()) {
        hasCondition = true;
        for (const std::string& relative : rule.relativePathsAll) {
            if (!std::filesystem::exists(projectRoot / relative, error)) return false;
        }
    }
    if (!rule.relativePathsAny.empty()) {
        hasCondition = true;
        bool found = false;
        for (const std::string& relative : rule.relativePathsAny) {
            if (std::filesystem::exists(projectRoot / relative, error)) {
                found = true;
                break;
            }
        }
        if (!found) return false;
    }
    return hasCondition;
}

bool ProjectArtifactScanner::artifactExists(const ProjectArtifactRule& rule,
                                            const std::filesystem::path& projectRoot,
                                            const ProjectArtifact& artifact,
                                            std::vector<std::filesystem::path>& roots) const {
    (void)rule;
    if (artifact.kind == ProjectArtifactKind::RelativeDirectory) {
        std::error_code error;
        const auto candidate = (projectRoot / artifact.path).lexically_normal();
        if (candidate.empty() || !cleanup::isWithin(projectRoot, candidate) ||
            cleanup::isProtectedPath(candidate)) {
            return false;
        }
        const auto status = std::filesystem::symlink_status(candidate, error);
        if (error || std::filesystem::is_symlink(status) ||
            !std::filesystem::is_directory(status)) {
            return false;
        }
        roots.push_back(candidate);
        return true;
    }

    std::error_code error;
    std::vector<std::filesystem::path> stack{projectRoot};
    std::uint32_t depth = 0;
    bool found = false;
    while (!stack.empty() && depth <= artifact.maxDepth &&
           !m_cancelled.load(std::memory_order_relaxed)) {
        const auto directory = std::move(stack.back());
        stack.pop_back();
        std::error_code iterateError;
        for (std::filesystem::directory_iterator iterator(
                 directory, std::filesystem::directory_options::skip_permission_denied,
                 iterateError),
             end;
             iterator != end; iterator.increment(iterateError)) {
            if (iterateError) break;
            std::error_code statusError;
            const auto status = iterator->symlink_status(statusError);
            if (statusError || std::filesystem::is_symlink(status)) continue;
            if (!std::filesystem::is_directory(status)) continue;
            if (iterator->path().filename() == artifact.name) {
                roots.push_back(iterator->path());
                found = true;
            }
            if (depth + 1 <= artifact.maxDepth) stack.push_back(iterator->path());
        }
        ++depth;
    }
    return found;
}

bool ProjectArtifactScanner::measure(const std::filesystem::path& root, ByteCount& bytes,
                                     std::uint64_t& files,
                                     std::vector<std::string>& problems) const {
    std::error_code error;
    const auto rootStatus = std::filesystem::symlink_status(root, error);
    if (error || std::filesystem::is_symlink(rootStatus) ||
        !std::filesystem::is_directory(rootStatus)) {
        problems.push_back("unsafe project artifact: " + root.string());
        return false;
    }
    std::vector<std::filesystem::path> stack{root};
    while (!stack.empty() && !m_cancelled.load(std::memory_order_relaxed)) {
        const auto directory = std::move(stack.back());
        stack.pop_back();
        std::error_code iterateError;
        for (std::filesystem::directory_iterator iterator(
                 directory, std::filesystem::directory_options::skip_permission_denied,
                 iterateError),
             end;
             iterator != end; iterator.increment(iterateError)) {
            if (iterateError) {
                problems.push_back("cannot read " + directory.string() + ": " +
                                   iterateError.message());
                break;
            }
            std::error_code statusError;
            const auto status = iterator->symlink_status(statusError);
            if (statusError || std::filesystem::is_symlink(status)) continue;
            if (std::filesystem::is_directory(status)) {
                stack.push_back(iterator->path());
            } else if (std::filesystem::is_regular_file(status)) {
                std::error_code sizeError;
                const auto size = std::filesystem::file_size(iterator->path(), sizeError);
                if (!sizeError) {
                    bytes += size;
                    ++files;
                }
            }
        }
    }
    return true;
}

ProjectArtifactScanResult ProjectArtifactScanner::scan(const ProjectScanOptions& options,
                                                       const ProgressCallback& progress) {
    m_cancelled.store(false, std::memory_order_relaxed);
    ProjectArtifactScanResult result;
    std::error_code error;
    const auto rootStatus = std::filesystem::symlink_status(options.root, error);
    if (error || !std::filesystem::is_directory(rootStatus) ||
        std::filesystem::is_symlink(rootStatus)) {
        result.error = ScanError{"E_PROJECT_ROOT", "workspace root is not a readable directory"};
        return result;
    }

    std::vector<ProjectArtifactRule> rules;
    for (const auto& rule : m_rules) {
        if (!m_platform.empty() &&
            std::find(rule.platforms.begin(), rule.platforms.end(), m_platform) ==
                rule.platforms.end()) {
            continue;
        }
        rules.push_back(rule);
    }

    const auto ignored = ignoredProjectDirectories();
    std::vector<std::filesystem::path> stack{options.root};
    std::vector<std::uint32_t> depths{0};
    std::set<std::filesystem::path> seenArtifacts;
    std::set<std::filesystem::path> seenProjects;
    std::uint64_t visited = 0;

    while (!stack.empty() && !m_cancelled.load(std::memory_order_relaxed)) {
        const auto directory = std::move(stack.back());
        const std::uint32_t depth = depths.back();
        stack.pop_back();
        depths.pop_back();
        ++visited;

        for (const auto& rule : rules) {
            if (!matches(rule, directory)) continue;
            const auto key = directory / rule.id;
            if (!seenProjects.insert(key).second) continue;
            ProjectInfo info;
            info.root = directory;
            info.ruleId = rule.id;
            info.name = rule.title.empty() ? rule.id : rule.title;
            result.projects.push_back(info);

            for (const auto& artifact : rule.artifacts) {
                std::vector<std::filesystem::path> roots;
                if (!artifactExists(rule, directory, artifact, roots)) continue;
                for (const auto& artifactRoot : roots) {
                    if (!seenArtifacts.insert(artifactRoot).second) continue;
                    ByteCount bytes = 0;
                    std::uint64_t files = 0;
                    if (!measure(artifactRoot, bytes, files, result.problems)) continue;
                    if (bytes == 0 && files == 0) continue;
                    CleanupRule cleanupRule;
                    cleanupRule.id = "project." + rule.id;
                    cleanupRule.title = rule.title.empty() ? rule.id : rule.title;
                    cleanupRule.platform = m_platform;
                    cleanupRule.category = CleanupCategory::ProjectArtifacts;
                    cleanupRule.risk = rule.risk;
                    cleanupRule.action = CleanupAction::DeleteWholeRoot;
                    cleanupRule.defaultSelected = false;
                    cleanupRule.recommended = false;
                    cleanupRule.description = rule.description;
                    cleanupRule.verification = rule.verification;
                    cleanupRule.verified = rule.verification.lifecycle ==
                                               VerificationLifecycle::Verified ||
                                           rule.verification.lifecycle ==
                                               VerificationLifecycle::Stable;
                    CleanupItem item;
                    item.rule = std::move(cleanupRule);
                    item.root = artifactRoot;
                    item.bytes = bytes;
                    item.fileCount = files;
                    item.risk = rule.risk;
                    item.category = CleanupCategory::ProjectArtifacts;
                    item.wholeRoot = true;
                    item.selected = false;
                    item.note = "project artifact in " + directory.string();
                    result.totalBytes += bytes;
                    result.totalFiles += files;
                    result.items.push_back(std::move(item));
                }
            }
        }

        if (depth >= options.maxDepth) continue;
        std::error_code iterateError;
        for (std::filesystem::directory_iterator iterator(
                 directory, std::filesystem::directory_options::skip_permission_denied,
                 iterateError),
             end;
             iterator != end; iterator.increment(iterateError)) {
            if (iterateError) {
                result.problems.push_back("cannot read " + directory.string() + ": " +
                                          iterateError.message());
                break;
            }
            std::error_code statusError;
            const auto status = iterator->symlink_status(statusError);
            if (statusError || std::filesystem::is_symlink(status) ||
                !std::filesystem::is_directory(status)) {
                continue;
            }
            const std::string name = iterator->path().filename().string();
            if (!options.includeHidden && !name.empty() && name.front() == '.') continue;
            if (ignored.count(name) != 0) continue;
            stack.push_back(iterator->path());
            depths.push_back(depth + 1);
        }
        if ((visited & 0x3ff) == 0) report(progress, ScanPhase::Enumerating, directory, visited,
                                           result.totalBytes);
    }

    result.ok = true;
    result.cancelled = m_cancelled.load(std::memory_order_relaxed);
    report(progress, result.cancelled ? ScanPhase::Cancelled : ScanPhase::Finished, {},
           visited, result.totalBytes);
    return result;
}

}  // namespace rivadisk
