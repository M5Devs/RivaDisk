// RivaDisk - GPLv3 - see LICENSE
// In-memory directory tree produced by an IDiskScanner and consumed by the
// treemap, sunburst, large-file list, deletion preview and exporters.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/Types.hpp"

namespace rivadisk {

struct FileNode {
    std::string name;
    std::filesystem::path path;
    FileKind kind = FileKind::Directory;

    /// For files: logical size. For directories: recursive total after
    /// recomputeAggregates(); a freshly built tree may hold 0 here.
    ByteCount size = 0;
    /// On-disk footprint (block-aligned on POSIX, allocation size on NTFS).
    /// Used to show the space a deletion actually releases.
    ByteCount allocatedSize = 0;
    /// Recursive count of non-directory entries. Files report 1.
    std::uint64_t fileCount = 0;
    /// Unix epoch nanoseconds; 0 means "unknown" (some backends omit it).
    std::int64_t modifiedAtUnixNs = 0;

    std::vector<FileNode> children;

    FileNode() = default;
    FileNode(std::string nodeName, FileKind nodeKind, ByteCount byteSize = 0);

    [[nodiscard]] bool isDirectory() const noexcept { return kind == FileKind::Directory; }
    [[nodiscard]] bool isRegularFile() const noexcept { return kind == FileKind::RegularFile; }

    void addChild(FileNode child);
    /// Recomputes size, allocatedSize and fileCount bottom-up. Directory
    /// values are replaced by the sum of their children.
    void recomputeAggregates();
    /// Orders directory children by allocated size, largest first (stable).
    void sortChildrenBySize();

    [[nodiscard]] const FileNode* findChild(std::string_view childName) const;
    [[nodiscard]] std::uint64_t depth() const;
    [[nodiscard]] std::size_t nodeCount() const;
};

}  // namespace rivadisk
