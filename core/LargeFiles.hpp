// RivaDisk - GPLv3 - see LICENSE
// Top-N large-file extraction over a completed scan. Uses a bounded min-heap so
// memory stays O(N) even for multi-million-file scans.

#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "core/FileCategories.hpp"
#include "core/FileNode.hpp"

namespace rivadisk {

struct LargeFileEntry {
    const FileNode* node = nullptr;
    std::filesystem::path path;
    std::string name;
    ByteCount size = 0;
    ByteCount allocatedSize = 0;
    std::int64_t modifiedAtUnixNs = 0;
    FileCategory category = FileCategory::Other;
};

struct LargeFileOptions {
    std::size_t maxResults = 100;
    /// Files smaller than this are ignored. 0 means "no size threshold".
    ByteCount minSize = 0;
    FileCategoryMask categories = kAllFileCategories;
    bool includeZeroSize = false;
};

/// Returns up to maxResults regular files, largest logical size first. Ties are
/// broken by allocated size and then path so output is deterministic.
[[nodiscard]] std::vector<LargeFileEntry> findLargestFiles(const FileNode& root,
                                                           const LargeFileOptions& options = {});

}  // namespace rivadisk
