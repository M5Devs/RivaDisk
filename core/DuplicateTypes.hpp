// RivaDisk - GPLv3 - see LICENSE
// Duplicate-finder model: content-identical groups discovered across one or
// more roots, with MangoDisk's "keep at least one copy" smart-selection hint.

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "core/Types.hpp"

namespace rivadisk {

enum class DuplicateMatchMode : std::uint8_t {
    /// Size pre-filter + full content hash (MangoDisk behaviour).
    SameContent,
    /// Size and file name only; cheap, can be wrong, kept for quick previews.
    SameNameAndSize,
};

enum class ScanLocationMode : std::uint8_t {
    Include,
    Exclude,
};

enum class DuplicateKeepStrategy : std::uint8_t {
    Newest,
    Oldest,
    ShortestPath,
};

struct ScanLocation {
    std::filesystem::path path;
    ScanLocationMode mode = ScanLocationMode::Include;
};

struct DuplicateScanOptions {
    std::vector<ScanLocation> locations;
    DuplicateMatchMode matchMode = DuplicateMatchMode::SameContent;
    ByteCount minimumFileSize = 1;
    /// Never cross mount points / volume boundaries.
    bool stayOnOneFileSystem = true;
    bool includeHidden = true;
};

struct DuplicateFileEntry {
    std::string name;
    std::filesystem::path path;
    ByteCount bytes = 0;
    ByteCount allocatedBytes = 0;
    std::int64_t modifiedAtUnixNs = 0;
    /// Smart-selection suggestion: keep this copy, offer the others.
    bool keepRecommended = true;
};

struct DuplicateGroup {
    std::string id;
    DuplicateMatchMode matchMode = DuplicateMatchMode::SameContent;
    /// Hex digest for SameContent mode; empty otherwise.
    std::string fingerprint;
    ByteCount bytesPerFile = 0;
    std::uint64_t fileCount = 0;
    ByteCount reclaimableBytes = 0;
    std::vector<DuplicateFileEntry> entries;
};

struct DuplicateScanResult {
    bool ok = false;
    bool cancelled = false;
    bool truncated = false;
    ScanError error;
    std::vector<DuplicateGroup> groups;
    std::uint64_t scannedFiles = 0;
    std::uint64_t duplicateFiles = 0;
    ByteCount duplicateBytes = 0;
    ByteCount reclaimableBytes = 0;
    std::vector<std::string> problems;
};

}  // namespace rivadisk
