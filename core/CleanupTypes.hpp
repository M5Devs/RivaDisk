// RivaDisk - GPLv3 - see LICENSE
// Data model for the declarative TOML cleanup rules and their execution
// results. Mirrors MangoDisk's rule schema (risk/category/action) while
// staying independent of any TOML library.

#pragma once

#include <cstdint>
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
    /// Walk a root and delete entries accepted by the rule's matcher.
    DeleteMatchingContents,
    /// The whole root is disposable (e.g. a cache directory).
    DeleteWholeRoot,
    /// Needs privileged or tool-specific logic; not expressible in TOML.
    SystemCommand,
};

/// One validated rule as exposed to the UI. `rootTemplates` still contain
/// variables such as `${home}`; resolution happens in ISystemUtils.
struct CleanupRule {
    std::string id;
    std::string title;
    std::string platform;
    std::string description;
    CleanupCategory category = CleanupCategory::System;
    CleanupRisk risk = CleanupRisk::Safe;
    CleanupAction action = CleanupAction::DeleteMatchingContents;
    bool defaultSelected = false;
    bool recommended = false;
    bool requiresAppClose = false;
    bool requiresElevation = false;
    bool verified = false;
    std::vector<std::string> rootTemplates;
};

enum class CleanupItemState : std::uint8_t {
    Ready,
    RequiresElevation,
    RequiresAppClose,
    Unavailable,
};

/// A measured, selectable cleanup candidate (a rule applied to a root).
struct CleanupItem {
    std::string ruleId;
    std::string title;
    std::filesystem::path path;
    ByteCount bytes = 0;
    std::uint64_t fileCount = 0;
    CleanupRisk risk = CleanupRisk::Safe;
    CleanupItemState state = CleanupItemState::Ready;
    bool selected = false;
};

struct CleanupScanResult {
    bool ok = false;
    bool cancelled = false;
    bool complete = true;
    ScanError error;
    std::vector<CleanupItem> items;
    ByteCount totalBytes = 0;
    std::uint64_t totalFiles = 0;
};

struct CleanupRequest {
    std::vector<CleanupItem> items;
    /// M1/M2 default: never delete unless the caller disabled dry-run and the
    /// UI collected explicit confirmation.
    bool dryRun = true;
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
    ScanError error;
    ByteCount releasedBytes = 0;
    std::uint64_t removedFiles = 0;
    std::uint64_t removedDirectories = 0;
    std::vector<CleanupFailure> failures;
};

}  // namespace rivadisk
