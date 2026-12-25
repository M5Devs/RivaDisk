// RivaDisk - GPLv3 - see LICENSE
// Shared chart colors. Category colors stay stable across treemap and sunburst.

#pragma once

#include <QColor>

#include <algorithm>
#include <functional>
#include <string>

#include "core/FileCategories.hpp"
#include "core/FileNode.hpp"

namespace rivadisk::ui {

inline QColor categoryColor(FileCategory category) {
    switch (category) {
        case FileCategory::Archive:
            return QColor(0xb5, 0x6f, 0x3f);
        case FileCategory::Video:
            return QColor(0xa8, 0x4a, 0x6a);
        case FileCategory::DiskImage:
            return QColor(0x8a, 0x5c, 0xb8);
        case FileCategory::AiModel:
            return QColor(0x2f, 0x8f, 0x83);
        case FileCategory::Executable:
            return QColor(0x3f, 0x6f, 0xb5);
        case FileCategory::Other:
            return QColor(0x6d, 0x7c, 0x94);
    }
    return QColor(0x6d, 0x7c, 0x94);
}

inline QColor depthColor(int depth) {
    static const QColor palette[] = {
        QColor(0x3f, 0x6f, 0xb5), QColor(0x2f, 0x8f, 0x83), QColor(0x5d, 0x6f, 0xa8),
        QColor(0x4a, 0x83, 0x4d), QColor(0x7c, 0x63, 0xa8), QColor(0x8a, 0x6d, 0x4f),
        QColor(0x4f, 0x8c, 0xff), QColor(0x6d, 0x7c, 0x94),
    };
    constexpr int count = static_cast<int>(sizeof(palette) / sizeof(palette[0]));
    return palette[std::max(0, depth) % count];
}

inline QColor nodeColor(const FileNode& node, int depth) {
    if (!node.isDirectory()) {
        return categoryColor(classifyFile(node.name));
    }
    const std::size_t hash = std::hash<std::string>{}(node.name);
    return depthColor(depth + static_cast<int>(hash % 4));
}

}  // namespace rivadisk::ui
