// RivaDisk - GPLv3 - see LICENSE
// Declarative cleanup-rule model, matched items and execution results.
// Qt-free and shared by the loader, evaluator, platform engines and UI.

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "core/Types.hpp"

namespace rivadisk {

enum class CleanupRisk : std::uint8_t {
    Safe,        // regenerated automatically, no user data
    Recoverable, // re-downloaded or rebuilt, costs time only
    HighImpact,  // large or slow to restore; requires explicit confirmation
};

enum class CleanupCategory : std::uint8_t {
    System,
    Browser,
    Application,
    Development,
    Ai,
    Container,
    ProjectArtifacts,
};

enum class CleanupAction : std::uint8_t {
    DeleteMatchingContents,
    DeleteWholeRoot,
    SystemCommand,
};

enum class CleanupRootKind : std::uint8_t {
    Static,
    ChildDirectories,
};

enum class CleanupMatcherKind : std::uint8_t {
    All,
    NameEquals,
    NameGlob,
    ExtensionIn,
    PathSegmentIn,
    OlderThan,
    NewerThan,
    LargerThan,
    SmallerThan,
    MaxDepth,
    AllOf,
    AnyOf,
    Not,
};

/// A small, serialisable matcher tree. `items` holds the children for AllOf,
/// AnyOf and Not (exactly one child), and `values` holds string operands.
struct CleanupMatcher {
    CleanupMatcherKind kind = CleanupMatcherKind::All;
    std::vector<std::string> values;
    ByteCount bytes = 0;
    std::uint64_t days = 0;
    std::uint32_t depth = 0;
    std::vector<CleanupMatcher> items;
};

enum class CleanupApplicabilityKind : std::uint8_t {
    AnyRootExists,
    PathExists,
    ApplicationInstalled,
    ExecutableAvailable,
    ApplicationVersion,
    SystemVersion,
    FileSystemIn,
    CapabilityAvailable,
    ProcessRunning,
    AnyOf,
    AllOf,
    Not,
};

struct CleanupApplicability {
    CleanupApplicabilityKind kind = CleanupApplicabilityKind::AnyRootExists;
    std::string templatePath;
    std::vector<std::string> values;
    std::vector<std::string> identifiers;
    std::vector<std::string> names;
    std::string minimum;
    std::string maximumExclusive;
    std::vector<CleanupApplicability> items;
};

struct CleanupRoot {
    std::string templatePath;
    CleanupRootKind kind = CleanupRootKind::Static;
    std::vector<std::string> childNames;
    std::vector<std::string> childPrefixes;
    bool includeAllChildren = false;
    std::vector<std::string> suffixes;
    bool verifiedRebuildable = false;
};

struct CleanupExecution {
    CleanupAction kind = CleanupAction::DeleteMatchingContents;
    bool requiresAppClose = false;
};

enum class VerificationLifecycle : std::uint8_t {
    Candidate,
    Verified,
    Stable,
    Deprecated,
    Disabled,
};

struct CleanupVerification {
    VerificationLifecycle lifecycle = VerificationLifecycle::Candidate;
    std::string evidence;
    std::string verifiedAt;
    std::string verifiedPlatform;
    std::vector<std::string> references;
};

/// One validated Schema v3 rule. Roots still contain `${variable}` templates;
/// expansion happens in RuleEvaluator through ISystemUtils.
struct CleanupRule {
    std::string sourcePath;
    std::string id;
    std::string title;
    std::string platform;
    std::string description;
    std::uint32_t schemaVersion = 3;
    std::uint32_t ruleVersion = 1;
    CleanupCategory category = CleanupCategory::System;
    CleanupRisk risk = CleanupRisk::Safe;
    CleanupAction action = CleanupAction::DeleteMatchingContents;
    bool defaultSelected = false;
    bool recommended = false;
    bool requiresAppClose = false;
    bool requiresElevation = false;
    bool verified = false;
    std::vector<std::string> requiredStoppedProcesses;
    std::vector<CleanupApplicability> applicability;
    std::vector<CleanupRoot> roots;
    CleanupMatcher matcher;
    CleanupExecution execution;
    CleanupVerification verification;
};

/// Schema v1 project-artifact rules describe how to recognize a project and
/// which relative directories inside it are disposable build artifacts.
enum class ProjectArtifactKind : std::uint8_t {
    RelativeDirectory,
    DescendantDirectory,
};

struct ProjectArtifact {
    ProjectArtifactKind kind = ProjectArtifactKind::RelativeDirectory;
    std::string path;
    std::string name;
    std::uint32_t maxDepth = 0;
};

struct ProjectArtifactRule {
    std::string sourcePath;
    std::string id;
    std::string title;
    std::string description;
    std::uint32_t schemaVersion = 1;
    std::uint32_t ruleVersion = 1;
    std::vector<std::string> platforms;
    CleanupCategory category = CleanupCategory::ProjectArtifacts;
    CleanupRisk risk = CleanupRisk::Recoverable;
    bool defaultSelected = false;
    std::vector<std::string> fileNamesAny;
    std::vector<std::string> fileSuffixesAny;
    std::vector<std::string> relativePathsAll;
    std::vector<std::string> relativePathsAny;
    std::vector<ProjectArtifact> artifacts;
    CleanupVerification verification;
};

struct RuleIssue {
    std::filesystem::path sourcePath;
    std::string message;
};

struct RuleCatalog {
    std::vector<CleanupRule> rules;
    std::vector<ProjectArtifactRule> projectArtifacts;
    std::vector<RuleIssue> issues;
};

enum class CleanupItemState : std::uint8_t {
    Ready,
    RequiresElevation,
    RequiresAppClose,
    TrashUnavailable,
    Unavailable,
};

/// A measured, selectable cleanup candidate (one rule root).
struct CleanupItem {
    CleanupRule rule;
    std::filesystem::path root;
    ByteCount bytes = 0;
    std::uint64_t fileCount = 0;
    CleanupRisk risk = CleanupRisk::Safe;
    CleanupCategory category = CleanupCategory::System;
    CleanupItemState state = CleanupItemState::Ready;
    bool selected = false;
    bool wholeRoot = false;
    std::string note;
};

struct CleanupScanResult {
    bool ok = false;
    bool cancelled = false;
    bool complete = true;
    ScanError error;
    std::vector<CleanupItem> items;
    ByteCount totalBytes = 0;
    std::uint64_t totalFiles = 0;
    std::vector<std::string> problems;
};

struct CleanupRequest {
    std::vector<CleanupItem> items;
    /// True keeps every operation read-only and reports the projected result.
    bool dryRun = true;
    /// Permanent deletion is opt-in; the default is move-to-trash.
    bool permanent = false;
};

struct CleanupFailure {
    std::filesystem::path path;
    std::string stage;
    std::string reason;
};

struct CleanupOutcome {
    bool ok = false;
    bool cancelled = false;
    bool dryRun = true;
    /// True when the engine could re-check that the target is gone and the
    /// volume's free space moved in the expected direction.
    bool verified = false;
    ScanError error;
    ByteCount releasedBytes = 0;
    ByteCount freeBytesBefore = 0;
    ByteCount freeBytesAfter = 0;
    std::uint64_t removedFiles = 0;
    std::uint64_t removedDirectories = 0;
    std::vector<CleanupFailure> failures;
};

}  // namespace rivadisk
