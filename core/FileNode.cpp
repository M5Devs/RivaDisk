// RivaDisk - GPLv3 - see LICENSE

#include "core/FileNode.hpp"

#include <algorithm>
#include <numeric>
#include <utility>

namespace rivadisk {

FileNode::FileNode(std::string nodeName, FileKind nodeKind, ByteCount byteSize)
    : name(std::move(nodeName)), kind(nodeKind), size(byteSize), allocatedSize(byteSize) {
    if (!isDirectory()) {
        fileCount = 1;
    }
}

void FileNode::addChild(FileNode child) {
    children.push_back(std::move(child));
}

void FileNode::recomputeAggregates() {
    if (!isDirectory()) {
        fileCount = 1;
        return;
    }

    ByteCount sizeSum = 0;
    ByteCount allocatedSum = 0;
    std::uint64_t fileSum = 0;

    for (FileNode& child : children) {
        child.recomputeAggregates();
        sizeSum += child.size;
        allocatedSum += child.allocatedSize;
        fileSum += child.fileCount;
    }

    size = sizeSum;
    allocatedSize = allocatedSum;
    fileCount = fileSum;
}

void FileNode::sortChildrenBySize() {
    std::stable_sort(children.begin(), children.end(), [](const FileNode& lhs, const FileNode& rhs) {
        if (lhs.allocatedSize != rhs.allocatedSize) {
            return lhs.allocatedSize > rhs.allocatedSize;
        }
        return lhs.name < rhs.name;
    });
    for (FileNode& child : children) {
        child.sortChildrenBySize();
    }
}

const FileNode* FileNode::findChild(std::string_view childName) const {
    const auto it = std::find_if(children.begin(), children.end(), [childName](const FileNode& node) {
        return node.name == childName;
    });
    return it == children.end() ? nullptr : &*it;
}

std::uint64_t FileNode::depth() const {
    std::uint64_t deepest = 0;
    for (const FileNode& child : children) {
        deepest = std::max<std::uint64_t>(deepest, child.depth());
    }
    return deepest + 1;
}

std::size_t FileNode::nodeCount() const {
    std::size_t total = 1;
    for (const FileNode& child : children) {
        total += child.nodeCount();
    }
    return total;
}

}  // namespace rivadisk
