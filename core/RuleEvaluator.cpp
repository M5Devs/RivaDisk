// RivaDisk - GPLv3 - see LICENSE

#include "core/RuleEvaluator.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "core/CleanupSafety.hpp"

namespace rivadisk {
namespace {

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

bool platformEqual(std::string_view left, std::string_view right) {
#ifdef _WIN32
    return lower(std::string(left)) == lower(std::string(right));
#else
    return left == right;
#endif
}

bool wildcardMatch(std::string_view pattern, std::string_view value) {
    std::size_t patternIndex = 0;
    std::size_t valueIndex = 0;
    std::size_t starPattern = std::string_view::npos;
    std::size_t starValue = 0;
    while (valueIndex < value.size()) {
        if (patternIndex < pattern.size() && pattern[patternIndex] == '*') {
            starPattern = ++patternIndex;
            starValue = valueIndex;
        } else if (patternIndex < pattern.size() &&
                   (pattern[patternIndex] == '?' ||
                    platformEqual(std::string_view(&pattern[patternIndex], 1),
                                  std::string_view(&value[valueIndex], 1)))) {
            ++patternIndex;
            ++valueIndex;
        } else if (starPattern != std::string_view::npos) {
            patternIndex = starPattern;
            valueIndex = ++starValue;
        } else {
            return false;
        }
    }
    while (patternIndex < pattern.size() && pattern[patternIndex] == '*') {
        ++patternIndex;
    }
    return patternIndex == pattern.size();
}

std::vector<std::string> relativeComponents(const std::filesystem::path& root,
                                            const std::filesystem::path& path) {
    const std::filesystem::path relative = path.lexically_relative(root);
    std::vector<std::string> components;
    if (relative.empty() || relative == ".") {
        return components;
    }
    for (const auto& component : relative) {
        const std::string part = component.string();
        if (!part.empty() && part != ".") {
            components.push_back(part);
        }
    }
    return components;
}

bool fileAge(const std::filesystem::path& path,
             std::filesystem::file_time_type::duration& age) {
    std::error_code error;
    const auto modified = std::filesystem::last_write_time(path, error);
    if (error) return false;
    const auto now = std::filesystem::file_time_type::clock::now();
    if (modified > now) {
        age = std::filesystem::file_time_type::duration::zero();
    } else {
        age = now - modified;
    }
    return true;
}

bool isOlderThan(const std::filesystem::path& path, std::uint64_t days) {
    std::filesystem::file_time_type::duration age{};
    if (!fileAge(path, age)) return false;
    const auto threshold = std::chrono::duration_cast<std::filesystem::file_time_type::duration>(
        std::chrono::hours(24 * days));
    return age >= threshold;
}

bool isNewerThan(const std::filesystem::path& path, std::uint64_t days) {
    std::filesystem::file_time_type::duration age{};
    if (!fileAge(path, age)) return false;
    const auto threshold = std::chrono::duration_cast<std::filesystem::file_time_type::duration>(
        std::chrono::hours(24 * days));
    return age < threshold;
}

bool versionAtLeast(std::string_view actual, std::string_view minimum) {
    if (minimum.empty()) return true;
    auto components = [](std::string_view value) {
        std::vector<long long> result;
        std::stringstream stream{std::string(value)};
        std::string part;
        while (std::getline(stream, part, '.')) {
            try {
                result.push_back(std::stoll(part));
            } catch (...) {
                result.push_back(0);
            }
        }
        return result;
    };
    const auto left = components(actual);
    const auto right = components(minimum);
    if (left.empty()) return false;
    const std::size_t count = std::max(left.size(), right.size());
    for (std::size_t i = 0; i < count; ++i) {
        const long long l = i < left.size() ? left[i] : 0;
        const long long r = i < right.size() ? right[i] : 0;
        if (l != r) return l > r;
    }
    return true;
}

bool versionBelow(std::string_view actual, std::string_view maximumExclusive) {
    return maximumExclusive.empty() || !versionAtLeast(actual, maximumExclusive);
}

}  // namespace

RuleEvaluator::RuleEvaluator(const ISystemUtils& systemUtils) : m_systemUtils(systemUtils) {}

bool RuleEvaluator::matcherMatches(const CleanupMatcher& matcher, const std::filesystem::path& root,
                                   const std::filesystem::path& path,
                                   const std::filesystem::file_status& status) {
    switch (matcher.kind) {
        case CleanupMatcherKind::All:
            return true;
        case CleanupMatcherKind::NameEquals: {
            const std::string name = path.filename().string();
            return std::any_of(matcher.values.begin(), matcher.values.end(),
                               [&](const std::string& value) { return platformEqual(name, value); });
        }
        case CleanupMatcherKind::NameGlob: {
            const std::string name = path.filename().string();
            return std::any_of(matcher.values.begin(), matcher.values.end(),
                               [&](const std::string& pattern) {
                                   return wildcardMatch(pattern, name);
                               });
        }
        case CleanupMatcherKind::ExtensionIn: {
            std::string extension = path.extension().string();
            if (!extension.empty() && extension.front() == '.') extension.erase(extension.begin());
            return std::any_of(matcher.values.begin(), matcher.values.end(),
                               [&](const std::string& value) {
                                   std::string clean = value;
                                   if (!clean.empty() && clean.front() == '.') clean.erase(clean.begin());
                                   return platformEqual(extension, clean);
                               });
        }
        case CleanupMatcherKind::PathSegmentIn: {
            const auto components = relativeComponents(root, path);
            return std::any_of(components.begin(), components.end(),
                               [&](const std::string& component) {
                                   return std::any_of(
                                       matcher.values.begin(), matcher.values.end(),
                                       [&](const std::string& value) {
                                           return platformEqual(component, value);
                                       });
                               });
        }
        case CleanupMatcherKind::OlderThan:
            return isOlderThan(path, matcher.days);
        case CleanupMatcherKind::NewerThan:
            return isNewerThan(path, matcher.days);
        case CleanupMatcherKind::LargerThan: {
            std::error_code error;
            return std::filesystem::file_size(path, error) > matcher.bytes && !error;
        }
        case CleanupMatcherKind::SmallerThan: {
            std::error_code error;
            return std::filesystem::file_size(path, error) < matcher.bytes && !error;
        }
        case CleanupMatcherKind::MaxDepth:
            return relativeComponents(root, path).size() <= matcher.depth;
        case CleanupMatcherKind::AllOf:
            return std::all_of(matcher.items.begin(), matcher.items.end(),
                               [&](const CleanupMatcher& item) {
                                   return matcherMatches(item, root, path, status);
                               });
        case CleanupMatcherKind::AnyOf:
            return std::any_of(matcher.items.begin(), matcher.items.end(),
                               [&](const CleanupMatcher& item) {
                                   return matcherMatches(item, root, path, status);
                               });
        case CleanupMatcherKind::Not:
            return !matcher.items.empty() &&
                   !matcherMatches(matcher.items.front(), root, path, status);
    }
    return false;
}

bool RuleEvaluator::matches(const CleanupRule& rule, const std::filesystem::path& root,
                            const std::filesystem::path& path,
                            const std::filesystem::file_status& status) const {
    return matcherMatches(rule.matcher, root, path, status);
}

bool RuleEvaluator::rootIsUsable(const std::filesystem::path& path) const {
    if (path.empty() || cleanup::isProtectedPath(path) || cleanup::isSymlinkOrUnknown(path)) {
        return false;
    }
    const std::filesystem::path home = m_systemUtils.homeDirectory();
    if (!home.empty() && cleanup::pathEqual(cleanup::lexicalAbsolute(path),
                                             cleanup::lexicalAbsolute(home))) {
        return false;
    }
    std::error_code error;
    return std::filesystem::exists(path, error) && !error;
}

bool RuleEvaluator::executableAvailable(std::string_view name) const {
    if (name.empty()) return false;
    std::error_code error;
    const std::filesystem::path direct(name);
    if (direct.has_parent_path() && std::filesystem::exists(direct, error)) return true;
#ifdef _WIN32
    constexpr char separator = ';';
#else
    constexpr char separator = ':';
#endif
    const char* pathValue = std::getenv("PATH");
    if (pathValue == nullptr) return false;
    std::stringstream stream(pathValue);
    std::string directory;
    while (std::getline(stream, directory, separator)) {
        if (directory.empty()) continue;
        std::filesystem::path candidate = std::filesystem::path(directory) / name;
        if (std::filesystem::exists(candidate, error)) return true;
#ifdef _WIN32
        candidate += ".exe";
        if (std::filesystem::exists(candidate, error)) return true;
#endif
    }
    return false;
}

bool RuleEvaluator::evaluateApplicability(const CleanupApplicability& probe,
                                          const CleanupRule& rule,
                                          std::string* reason) const {
    switch (probe.kind) {
        case CleanupApplicabilityKind::AnyRootExists: {
            const auto roots = resolveRoots(rule);
            const bool exists = std::any_of(roots.begin(), roots.end(),
                                            [&](const ResolvedCleanupRoot& root) {
                                                return rootIsUsable(root.path);
                                            });
            if (!exists && reason != nullptr) *reason = "no cleanup root exists";
            return exists;
        }
        case CleanupApplicabilityKind::PathExists: {
            const bool exists = rootIsUsable(m_systemUtils.resolvePathTemplate(probe.templatePath));
            if (!exists && reason != nullptr) *reason = "applicability path is missing";
            return exists;
        }
        case CleanupApplicabilityKind::ApplicationInstalled: {
            const bool installed = std::any_of(probe.identifiers.begin(), probe.identifiers.end(),
                                               [&](const std::string& identifier) {
                                                   return executableAvailable(identifier);
                                               });
            if (!installed && reason != nullptr) *reason = "application is not installed";
            return installed;
        }
        case CleanupApplicabilityKind::ExecutableAvailable: {
            const bool available = std::any_of(probe.names.begin(), probe.names.end(),
                                               [&](const std::string& name) {
                                                   return executableAvailable(name);
                                               });
            if (!available && reason != nullptr) *reason = "required executable is missing";
            return available;
        }
        case CleanupApplicabilityKind::ApplicationVersion:
            if (reason != nullptr) *reason = "application version probing is unavailable";
            return false;
        case CleanupApplicabilityKind::SystemVersion: {
            const std::string version = m_systemUtils.capabilities().osVersion;
            const bool matches = !version.empty() && versionAtLeast(version, probe.minimum) &&
                                 versionBelow(version, probe.maximumExclusive);
            if (!matches && reason != nullptr) *reason = "OS version is outside the rule range";
            return matches;
        }
        case CleanupApplicabilityKind::FileSystemIn: {
            const auto volumes = m_systemUtils.volumes();
            const bool matches = std::any_of(volumes.begin(), volumes.end(),
                                             [&](const VolumeInfo& volume) {
                                                 return std::any_of(
                                                     probe.values.begin(), probe.values.end(),
                                                     [&](const std::string& value) {
                                                         return platformEqual(volume.fileSystem, value);
                                                     });
                                             });
            if (!matches && reason != nullptr) *reason = "required filesystem is unavailable";
            return matches;
        }
        case CleanupApplicabilityKind::CapabilityAvailable: {
            const SystemCapabilities capabilities = m_systemUtils.capabilities();
            const bool matches = std::any_of(probe.values.begin(), probe.values.end(),
                                             [&](const std::string& value) {
                                                 const std::string name = lower(value);
                                                 if (name == "mftscanning" || name == "mft") {
                                                     return capabilities.mftScanning;
                                                 }
                                                 if (name == "posixsyscalls" || name == "posix") {
                                                     return capabilities.posixSyscalls;
                                                 }
                                                 if (name == "privilegeelevation" || name == "elevation") {
                                                     return capabilities.privilegeElevation;
                                                 }
                                                 return false;
                                             });
            if (!matches && reason != nullptr) *reason = "required capability is unavailable";
            return matches;
        }
        case CleanupApplicabilityKind::ProcessRunning:
            if (reason != nullptr) *reason = "process probing is unavailable";
            return false;
        case CleanupApplicabilityKind::AnyOf:
            for (const auto& item : probe.items) {
                if (evaluateApplicability(item, rule, nullptr)) return true;
            }
            if (reason != nullptr) *reason = "no applicability alternative matched";
            return false;
        case CleanupApplicabilityKind::AllOf:
            for (const auto& item : probe.items) {
                if (!evaluateApplicability(item, rule, reason)) return false;
            }
            return true;
        case CleanupApplicabilityKind::Not:
            return !probe.items.empty() && !evaluateApplicability(probe.items.front(), rule, nullptr);
    }
    return false;
}

bool RuleEvaluator::isApplicable(const CleanupRule& rule, std::string* reason) const {
    if (rule.applicability.empty()) return false;
    for (const auto& probe : rule.applicability) {
        if (!evaluateApplicability(probe, rule, reason)) return false;
    }
    return true;
}

std::vector<ResolvedCleanupRoot> RuleEvaluator::resolveRoots(const CleanupRule& rule) const {
    std::vector<ResolvedCleanupRoot> resolved;
    std::vector<std::filesystem::path> seen;
    auto add = [&](const CleanupRoot& spec, const std::filesystem::path& path) {
        const std::filesystem::path normalized = cleanup::lexicalAbsolute(path);
        const std::filesystem::path home = m_systemUtils.homeDirectory();
        if (normalized.empty() || normalized.is_relative() ||
            cleanup::isProtectedPath(normalized) || cleanup::isSymlinkOrUnknown(normalized) ||
            (!home.empty() && cleanup::pathEqual(normalized, cleanup::lexicalAbsolute(home))) ||
            std::find(seen.begin(), seen.end(), normalized) != seen.end()) {
            return;
        }
        resolved.push_back(ResolvedCleanupRoot{spec, normalized});
        seen.push_back(normalized);
    };

    for (const CleanupRoot& root : rule.roots) {
        const std::filesystem::path base = cleanup::lexicalAbsolute(
            m_systemUtils.resolvePathTemplate(root.templatePath));
        const std::filesystem::path home = m_systemUtils.homeDirectory();
        if (base.empty() || base.is_relative() || cleanup::isProtectedPath(base) ||
            (!home.empty() && cleanup::pathEqual(base, cleanup::lexicalAbsolute(home)))) {
            continue;
        }
        if (root.kind == CleanupRootKind::Static) {
            add(root, base);
            continue;
        }
        std::error_code error;
        if (cleanup::isSymlinkOrUnknown(base) || !std::filesystem::is_directory(base, error)) {
            continue;
        }
        std::vector<std::filesystem::path> children;
        for (std::filesystem::directory_iterator iterator(
                 base, std::filesystem::directory_options::skip_permission_denied, error),
             end;
             iterator != end; iterator.increment(error)) {
            if (error) break;
            std::error_code statusError;
            const auto status = iterator->symlink_status(statusError);
            if (statusError || !std::filesystem::is_directory(status) ||
                std::filesystem::is_symlink(status)) {
                continue;
            }
            const std::string name = iterator->path().filename().string();
            const bool selected =
                root.includeAllChildren ||
                std::any_of(root.childNames.begin(), root.childNames.end(),
                            [&](const std::string& candidate) {
                                return platformEqual(name, candidate);
                            }) ||
                std::any_of(root.childPrefixes.begin(), root.childPrefixes.end(),
                            [&](const std::string& prefix) {
                                return name.size() >= prefix.size() &&
                                       platformEqual(name.substr(0, prefix.size()), prefix);
                            });
            if (selected) children.push_back(iterator->path());
        }
        for (const auto& child : children) {
            if (root.suffixes.empty()) {
                add(root, child);
                continue;
            }
            for (const std::string& suffix : root.suffixes) {
                const std::filesystem::path candidate =
                    cleanup::lexicalAbsolute(child / std::filesystem::path(suffix));
                if (cleanup::isWithin(base, candidate)) add(root, candidate);
            }
        }
    }
    return resolved;
}

CleanupItem RuleEvaluator::measureRoot(const CleanupRule& rule, const ResolvedCleanupRoot& root,
                                       std::vector<std::string>& problems) const {
    CleanupItem item;
    item.rule = rule;
    item.root = root.path;
    item.risk = rule.risk;
    item.category = rule.category;
    item.wholeRoot = rule.action == CleanupAction::DeleteWholeRoot;
    item.state = rule.requiresAppClose ? CleanupItemState::RequiresAppClose
                                       : CleanupItemState::Ready;
    if (rule.action == CleanupAction::SystemCommand) {
        item.state = CleanupItemState::Unavailable;
        item.note = "system-command rules require a dedicated platform cleaner";
        return item;
    }
    if (rule.action == CleanupAction::DeleteWholeRoot &&
        cleanup::isProtectedWholeRoot(root.path, m_systemUtils.homeDirectory(),
                                      m_systemUtils.tempDirectory())) {
        problems.push_back("refused protected whole-root target: " + root.path.string());
        item.state = CleanupItemState::Unavailable;
        item.note = "protected path";
        return item;
    }
    if (root.path.empty() || cleanup::isProtectedPath(root.path) ||
        cleanup::isSymlinkOrUnknown(root.path)) {
        problems.push_back("refused unsafe cleanup root: " + root.path.string());
        item.state = CleanupItemState::Unavailable;
        item.note = "protected or symlinked path";
        return item;
    }

    std::error_code error;
    const auto rootStatus = std::filesystem::symlink_status(root.path, error);
    if (error) {
        item.state = CleanupItemState::Unavailable;
        item.note = error.message();
        return item;
    }

    auto addFile = [&](const std::filesystem::path& path, const std::filesystem::file_status& status) {
        if (rule.action == CleanupAction::DeleteMatchingContents &&
            !matches(rule, root.path, path, status)) {
            return;
        }
        std::error_code sizeError;
        const ByteCount size = std::filesystem::file_size(path, sizeError);
        if (sizeError) return;
        item.bytes += size;
        ++item.fileCount;
    };

    if (std::filesystem::is_regular_file(rootStatus)) {
        addFile(root.path, rootStatus);
        return item;
    }
    if (!std::filesystem::is_directory(rootStatus)) {
        item.state = CleanupItemState::Unavailable;
        item.note = "not a regular file or directory";
        return item;
    }

    std::vector<std::filesystem::path> stack{root.path};
    while (!stack.empty()) {
        const std::filesystem::path directory = std::move(stack.back());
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
            if (std::filesystem::is_directory(status)) {
                stack.push_back(iterator->path());
            } else if (std::filesystem::is_regular_file(status)) {
                addFile(iterator->path(), status);
            }
        }
    }
    return item;
}

}  // namespace rivadisk
