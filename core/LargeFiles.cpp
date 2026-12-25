// RivaDisk - GPLv3 - see LICENSE

#include "core/LargeFiles.hpp"

#include <algorithm>
#include <queue>
#include <utility>

namespace rivadisk {
namespace {

struct EntryWorseFirst {
    bool operator()(const LargeFileEntry& left, const LargeFileEntry& right) const noexcept {
        if (left.size != right.size) {
            return left.size > right.size;  // small sizes surface first
        }
        if (left.allocatedSize != right.allocatedSize) {
            return left.allocatedSize > right.allocatedSize;
        }
        return left.path > right.path;
    }
};

struct PendingNode {
    const FileNode* node = nullptr;
    std::filesystem::path path;
};

std::filesystem::path nodePath(const PendingNode& pending) {
    if (!pending.node->path.empty()) {
        return pending.node->path;
    }
    if (pending.path.empty()) {
        return std::filesystem::path(pending.node->name);
    }
    return pending.path / pending.node->name;
}

}  // namespace

std::vector<LargeFileEntry> findLargestFiles(const FileNode& root,
                                             const LargeFileOptions& options) {
    std::vector<LargeFileEntry> result;
    if (options.maxResults == 0 || options.categories == 0) {
        return result;
    }

    std::priority_queue<LargeFileEntry, std::vector<LargeFileEntry>, EntryWorseFirst> heap;
    std::vector<PendingNode> stack;
    stack.push_back(PendingNode{&root, root.path.parent_path()});

    while (!stack.empty()) {
        const PendingNode pending = std::move(stack.back());
        stack.pop_back();
        const FileNode& node = *pending.node;
        const std::filesystem::path path = nodePath(pending);

        if (node.isRegularFile()) {
            const FileCategory category = classifyFile(node.name);
            const bool categoryAllowed = (options.categories & fileCategoryMask(category)) != 0;
            const bool sizeAllowed = node.size >= options.minSize &&
                                     (node.size > 0 || options.includeZeroSize);
            if (categoryAllowed && sizeAllowed) {
                LargeFileEntry entry;
                entry.node = &node;
                entry.path = path;
                entry.name = node.name;
                entry.size = node.size;
                entry.allocatedSize = node.allocatedSize;
                entry.modifiedAtUnixNs = node.modifiedAtUnixNs;
                entry.category = category;
                heap.push(std::move(entry));
                if (heap.size() > options.maxResults) {
                    heap.pop();
                }
            }
        }

        for (const FileNode& child : node.children) {
            stack.push_back(PendingNode{&child, path});
        }
    }

    result.reserve(heap.size());
    while (!heap.empty()) {
        result.push_back(heap.top());
        heap.pop();
    }
    std::sort(result.begin(), result.end(), [](const LargeFileEntry& left,
                                               const LargeFileEntry& right) {
        if (left.size != right.size) {
            return left.size > right.size;
        }
        if (left.allocatedSize != right.allocatedSize) {
            return left.allocatedSize > right.allocatedSize;
        }
        return left.path < right.path;
    });
    return result;
}

}  // namespace rivadisk
