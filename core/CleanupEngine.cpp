// RivaDisk - GPLv3 - see LICENSE

#include "core/CleanupEngine.hpp"

#include <algorithm>
#include <cstdint>
#include <set>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "core/CleanupSafety.hpp"
#include "core/RuleEvaluator.hpp"

namespace rivadisk {
namespace {

void report(const ICleanupEngine::ProgressCallback& progress, ScanPhase phase,
            const std::filesystem::path& path, ByteCount bytes, std::uint64_t entries) {
    if (!progress) return;
    ScanProgress event;
    event.phase = phase;
    event.currentPath = path;
    event.bytesDiscovered = bytes;
    event.entriesVisited = entries;
    progress(event);
}

bool samePath(const std::filesystem::path& left, const std::filesystem::path& right) {
    return cleanup::pathEqual(cleanup::lexicalAbsolute(left), cleanup::lexicalAbsolute(right));
}

std::uintmax_t safeFileSize(const std::filesystem::path& path) {
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    return error ? 0 : size;
}

}  // namespace

CleanupEngine::CleanupEngine(const ISystemUtils& systemUtils, ITrashService& trash,
                             std::filesystem::path rulesDirectory, std::string platform)
    : m_systemUtils(systemUtils),
      m_trash(trash),
      m_rulesDirectory(std::move(rulesDirectory)),
      m_platform(std::move(platform)) {}

std::string_view CleanupEngine::backendName() const noexcept {
    return "cleanup/rules-v3";
}

const RuleCatalog& CleanupEngine::catalog() const {
    if (!m_catalogLoaded) {
        m_catalog = RuleLoader::loadDirectory(m_rulesDirectory, m_platform);
        m_catalogLoaded = true;
    }
    return m_catalog;
}

std::vector<CleanupRule> CleanupEngine::loadRules() const {
    return catalog().rules;
}

std::vector<ProjectArtifactRule> CleanupEngine::loadProjectArtifactRules() const {
    return catalog().projectArtifacts;
}

CleanupScanResult CleanupEngine::scanRules(const std::vector<CleanupRule>& rules,
                                           const ProgressCallback& progress) {
    m_cancelled.store(false, std::memory_order_relaxed);
    return scanRulesInternal(rules, progress);
}

CleanupScanResult CleanupEngine::scanRulesInternal(const std::vector<CleanupRule>& rules,
                                                    const ProgressCallback& progress) {
    CleanupScanResult result;
    result.ok = true;
    RuleEvaluator evaluator(m_systemUtils);
    std::uint64_t visited = 0;
    for (const CleanupRule& rule : rules) {
        if (!m_platform.empty() && !rule.platform.empty() && rule.platform != m_platform) {
            result.problems.push_back(rule.id + ": rule platform does not match this backend");
            continue;
        }
        if (rule.action == CleanupAction::SystemCommand) {
            result.problems.push_back(rule.id + ": arbitrary system commands are not executable");
            continue;
        }
        if (m_cancelled.load(std::memory_order_relaxed)) {
            result.cancelled = true;
            result.complete = false;
            break;
        }
        std::string reason;
        if (!evaluator.isApplicable(rule, &reason)) {
            if (!reason.empty()) result.problems.push_back(rule.id + ": " + reason);
            continue;
        }
        const auto roots = evaluator.resolveRoots(rule);
        for (const ResolvedCleanupRoot& root : roots) {
            if (m_cancelled.load(std::memory_order_relaxed)) {
                result.cancelled = true;
                result.complete = false;
                break;
            }
            CleanupItem item = evaluator.measureRoot(rule, root, result.problems);
            ++visited;
            if (item.state == CleanupItemState::Unavailable) {
                continue;
            }
            if (item.bytes == 0 && item.fileCount == 0) {
                continue;
            }
            item.selected = rule.recommended;
            result.totalBytes += item.bytes;
            result.totalFiles += item.fileCount;
            result.items.push_back(std::move(item));
            report(progress, ScanPhase::Enumerating, root.path, result.totalBytes, visited);
        }
    }
    result.cancelled = result.cancelled || m_cancelled.load(std::memory_order_relaxed);
    result.complete = !result.cancelled;
    report(progress, result.cancelled ? ScanPhase::Cancelled : ScanPhase::Finished, {}, 
           result.totalBytes, visited);
    return result;
}

bool CleanupEngine::collectMatchingFiles(const CleanupRule& rule,
                                         const std::filesystem::path& root,
                                         std::vector<std::filesystem::path>& files,
                                         std::vector<std::string>& problems) const {
    RuleEvaluator evaluator(m_systemUtils);
    std::error_code error;
    const auto rootStatus = std::filesystem::symlink_status(root, error);
    if (error || cleanup::isProtectedPath(root) || std::filesystem::is_symlink(rootStatus)) {
        problems.push_back("unsafe cleanup root: " + root.string());
        return false;
    }
    if (std::filesystem::is_regular_file(rootStatus)) {
        if (evaluator.matches(rule, root, root, rootStatus)) files.push_back(root);
        return true;
    }
    std::vector<std::filesystem::path> stack{root};
    while (!stack.empty()) {
        const std::filesystem::path directory = std::move(stack.back());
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
            } else if (std::filesystem::is_regular_file(status) &&
                       evaluator.matches(rule, root, iterator->path(), status)) {
                files.push_back(iterator->path());
            }
        }
    }
    return true;
}

bool CleanupEngine::collectAllFiles(const std::filesystem::path& root,
                                   std::vector<std::filesystem::path>& files,
                                   std::vector<std::string>& problems) const {
    std::error_code error;
    const auto rootStatus = std::filesystem::symlink_status(root, error);
    if (error || cleanup::isProtectedPath(root) || std::filesystem::is_symlink(rootStatus)) {
        problems.push_back("unsafe cleanup root: " + root.string());
        return false;
    }
    if (std::filesystem::is_regular_file(rootStatus)) {
        files.push_back(root);
        return true;
    }
    std::vector<std::filesystem::path> stack{root};
    while (!stack.empty()) {
        const std::filesystem::path directory = std::move(stack.back());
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
                files.push_back(iterator->path());
            }
        }
    }
    return true;
}

void CleanupEngine::removeEmptyDirectories(const std::filesystem::path& root,
                                           std::uint64_t& removedDirectories) {
    std::vector<std::filesystem::path> directories;
    std::error_code error;
    for (std::filesystem::recursive_directory_iterator iterator(
             root, std::filesystem::directory_options::skip_permission_denied, error),
         end;
         iterator != end; iterator.increment(error)) {
        if (error) break;
        std::error_code statusError;
        const auto status = iterator->symlink_status(statusError);
        if (!statusError && std::filesystem::is_directory(status) &&
            !std::filesystem::is_symlink(status)) {
            directories.push_back(iterator->path());
        }
    }
    std::sort(directories.begin(), directories.end(), [](const auto& left, const auto& right) {
        return std::distance(left.begin(), left.end()) > std::distance(right.begin(), right.end());
    });
    for (const auto& directory : directories) {
        if (samePath(directory, root)) continue;
        std::error_code removeError;
        if (std::filesystem::is_empty(directory, removeError) && !removeError) {
            if (std::filesystem::remove(directory, removeError) && !removeError) {
                ++removedDirectories;
            }
        }
    }
}

bool CleanupEngine::removePermanently(const std::filesystem::path& path,
                                      ByteCount& releasedBytes,
                                      std::uint64_t& removedFiles,
                                      std::uint64_t& removedDirectories,
                                      std::vector<CleanupFailure>& failures) {
    std::error_code error;
    const auto status = std::filesystem::symlink_status(path, error);
    if (error) {
        failures.push_back(CleanupFailure{path, "inspect", error.message()});
        return false;
    }
    if (std::filesystem::is_symlink(status)) {
        failures.push_back(CleanupFailure{path, "delete", "symlink is never followed"});
        return false;
    }
    if (std::filesystem::is_regular_file(status)) {
        const ByteCount size = static_cast<ByteCount>(safeFileSize(path));
        if (!std::filesystem::remove(path, error) || error) {
            failures.push_back(CleanupFailure{path, "delete", error.message()});
            return false;
        }
        releasedBytes += size;
        ++removedFiles;
        return true;
    }
    if (!std::filesystem::is_directory(status)) {
        failures.push_back(CleanupFailure{path, "delete", "unsupported file type"});
        return false;
    }

    std::vector<std::filesystem::path> files;
    std::vector<std::filesystem::path> directories;
    std::vector<std::string> problems;
    if (!collectAllFiles(path, files, problems)) {
        for (const auto& problem : problems) {
            failures.push_back(CleanupFailure{path, "scan", problem});
        }
        return false;
    }
    std::error_code walkError;
    for (std::filesystem::recursive_directory_iterator iterator(
             path, std::filesystem::directory_options::skip_permission_denied, walkError),
         end;
         iterator != end; iterator.increment(walkError)) {
        if (walkError) break;
        std::error_code statusError;
        const auto entryStatus = iterator->symlink_status(statusError);
        if (!statusError && std::filesystem::is_directory(entryStatus) &&
            !std::filesystem::is_symlink(entryStatus)) {
            directories.push_back(iterator->path());
        } else if (!statusError && std::filesystem::is_symlink(entryStatus)) {
            failures.push_back(
                CleanupFailure{iterator->path(), "delete", "symlink is never followed"});
        }
    }
    for (const auto& file : files) {
        if (m_cancelled.load(std::memory_order_relaxed)) return false;
        const ByteCount size = static_cast<ByteCount>(safeFileSize(file));
        std::error_code removeError;
        if (!std::filesystem::remove(file, removeError) || removeError) {
            failures.push_back(CleanupFailure{file, "delete", removeError.message()});
        } else {
            releasedBytes += size;
            ++removedFiles;
        }
    }
    std::sort(directories.begin(), directories.end(), [](const auto& left, const auto& right) {
        return std::distance(left.begin(), left.end()) > std::distance(right.begin(), right.end());
    });
    for (const auto& directory : directories) {
        if (m_cancelled.load(std::memory_order_relaxed)) return false;
        std::error_code removeError;
        if (std::filesystem::remove(directory, removeError) && !removeError) {
            ++removedDirectories;
        }
    }
    std::error_code rootError;
    if (std::filesystem::remove(path, rootError) && !rootError) {
        ++removedDirectories;
    } else if (rootError) {
        failures.push_back(CleanupFailure{path, "delete-root", rootError.message()});
    }
    return true;
}

bool CleanupEngine::targetGone(const CleanupItem& item) const {
    std::error_code error;
    if (item.wholeRoot) {
        return !std::filesystem::exists(item.root, error) || error;
    }
    std::vector<std::filesystem::path> files;
    std::vector<std::string> problems;
    (void)collectMatchingFiles(item.rule, item.root, files, problems);
    return files.empty();
}

CleanupOutcome CleanupEngine::executeCleanup(const CleanupRequest& request,
                                             const ProgressCallback& progress) {
    m_cancelled.store(false, std::memory_order_relaxed);
    CleanupOutcome outcome;
    outcome.dryRun = request.dryRun;
    outcome.ok = true;
    if (request.items.empty()) {
        report(progress, ScanPhase::Finished, {}, 0, 0);
        return outcome;
    }
    if (request.dryRun) {
        for (const CleanupItem& item : request.items) {
            outcome.releasedBytes += item.bytes;
            outcome.removedFiles += item.fileCount;
        }
        outcome.verified = false;
        report(progress, ScanPhase::Finished, {}, outcome.releasedBytes, 0);
        return outcome;
    }
    if (!request.permanent && !m_trash.isAvailable()) {
        outcome.ok = false;
        outcome.error = ScanError{"E_TRASH_UNAVAILABLE",
                                  "no recoverable trash is available; permanent deletion must be explicit"};
        for (const CleanupItem& item : request.items) {
            outcome.failures.push_back(
                CleanupFailure{item.root, "trash", "trash is unavailable on this host"});
        }
        report(progress, ScanPhase::Failed, {}, 0, 0);
        return outcome;
    }

    std::filesystem::path freeSpacePath;
    for (const CleanupItem& item : request.items) {
        if (std::filesystem::exists(item.root)) {
            freeSpacePath = item.root;
            break;
        }
    }
    if (!freeSpacePath.empty()) {
        std::error_code error;
        const auto info = std::filesystem::space(freeSpacePath, error);
        if (!error) outcome.freeBytesBefore = static_cast<ByteCount>(info.free);
    }

    std::uint64_t visited = 0;
    for (const CleanupItem& item : request.items) {
        if (item.wholeRoot != (item.rule.action == CleanupAction::DeleteWholeRoot)) {
            outcome.failures.push_back(
                CleanupFailure{item.root, "safety", "execution action does not match the plan"});
            continue;
        }
        if (m_cancelled.load(std::memory_order_relaxed)) {
            outcome.cancelled = true;
            break;
        }
        report(progress, ScanPhase::Enumerating, item.root, outcome.releasedBytes, visited);
        const std::filesystem::path home = m_systemUtils.homeDirectory();
        if (item.root.empty() || cleanup::isProtectedPath(item.root) ||
            cleanup::isSymlinkOrUnknown(item.root) ||
            (!home.empty() && cleanup::pathEqual(cleanup::lexicalAbsolute(item.root),
                                                  cleanup::lexicalAbsolute(home)))) {
            outcome.failures.push_back(
                CleanupFailure{item.root, "safety", "protected or symlinked root"});
            continue;
        }
        if (item.wholeRoot &&
            cleanup::isProtectedWholeRoot(item.root, m_systemUtils.homeDirectory(),
                                          m_systemUtils.tempDirectory())) {
            outcome.failures.push_back(
                CleanupFailure{item.root, "safety", "protected whole-root target"});
            continue;
        }

        if (item.wholeRoot) {
            std::vector<std::filesystem::path> files;
            std::vector<std::string> problems;
            if (!collectAllFiles(item.root, files, problems)) {
                for (const auto& problem : problems) {
                    outcome.failures.push_back(CleanupFailure{item.root, "scan", problem});
                }
                continue;
            }
            ByteCount bytes = 0;
            for (const auto& file : files) bytes += static_cast<ByteCount>(safeFileSize(file));
            if (request.permanent) {
                (void)removePermanently(item.root, outcome.releasedBytes, outcome.removedFiles,
                                        outcome.removedDirectories, outcome.failures);
            } else {
                std::string error;
                if (m_trash.moveToTrash(item.root, &error)) {
                    outcome.releasedBytes += bytes;
                    outcome.removedFiles += files.size();
                    ++outcome.removedDirectories;
                } else {
                    outcome.failures.push_back(
                        CleanupFailure{item.root, "trash", error.empty() ? "move failed" : error});
                }
            }
        } else {
            std::vector<std::filesystem::path> files;
            std::vector<std::string> problems;
            if (!collectMatchingFiles(item.rule, item.root, files, problems)) {
                for (const auto& problem : problems) {
                    outcome.failures.push_back(CleanupFailure{item.root, "scan", problem});
                }
                continue;
            }
            for (const auto& file : files) {
                if (m_cancelled.load(std::memory_order_relaxed)) {
                    outcome.cancelled = true;
                    break;
                }
                const ByteCount size = static_cast<ByteCount>(safeFileSize(file));
                if (request.permanent) {
                    (void)removePermanently(file, outcome.releasedBytes, outcome.removedFiles,
                                            outcome.removedDirectories, outcome.failures);
                } else {
                    std::string error;
                    if (m_trash.moveToTrash(file, &error)) {
                        outcome.releasedBytes += size;
                        ++outcome.removedFiles;
                    } else {
                        outcome.failures.push_back(CleanupFailure{
                            file, "trash", error.empty() ? "move failed" : error});
                    }
                }
            }
            removeEmptyDirectories(item.root, outcome.removedDirectories);
        }
        ++visited;
    }

    if (!freeSpacePath.empty()) {
        std::error_code error;
        std::filesystem::path probe = freeSpacePath;
        while (!probe.empty() && !std::filesystem::exists(probe, error)) {
            probe = probe.parent_path();
        }
        if (!probe.empty()) {
            const auto info = std::filesystem::space(probe, error);
            if (!error) outcome.freeBytesAfter = static_cast<ByteCount>(info.free);
        }
    }
    outcome.cancelled = outcome.cancelled || m_cancelled.load(std::memory_order_relaxed);
    outcome.ok = outcome.failures.empty() && !outcome.cancelled;
    bool allGone = true;
    for (const CleanupItem& item : request.items) {
        if (!targetGone(item)) {
            allGone = false;
            break;
        }
    }
    outcome.verified = allGone && outcome.failures.empty() && !outcome.cancelled;
    if (outcome.cancelled) {
        outcome.error = ScanError{"E_CANCELLED", "cleanup was cancelled"};
    }
    report(progress, outcome.ok ? ScanPhase::Finished : ScanPhase::Failed, {},
           outcome.releasedBytes, visited);
    return outcome;
}

void CleanupEngine::requestCancel() {
    m_cancelled.store(true, std::memory_order_relaxed);
}

}  // namespace rivadisk
