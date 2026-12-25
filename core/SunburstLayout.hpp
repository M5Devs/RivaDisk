// RivaDisk - GPLv3 - see LICENSE
// Sunburst geometry: angular segments on concentric rings. Qt-free so the
// layout can be tested independently from the painter.

#pragma once

#include <cstddef>
#include <vector>

#include "core/FileNode.hpp"

namespace rivadisk {

struct SunburstSegment {
    const FileNode* node = nullptr;
    double startDegrees = 0.0;
    double spanDegrees = 0.0;
    /// Radii are normalized to the widget's outer radius (0..1).
    double innerRadius = 0.0;
    double outerRadius = 0.0;
    int ring = 0;
};

struct SunburstLayoutOptions {
    int maxRings = 4;
    std::size_t maxSegments = 900;
    double startDegrees = 90.0;
    double holeFraction = 0.25;
};

/// Breadth-first sunburst: root children are ring 0, their directories expand
/// into ring 1, and so on. Children are ordered largest first. Segments are
/// omitted once maxSegments is reached or a slice is too small to be useful.
[[nodiscard]] std::vector<SunburstSegment> sunburstLayout(
    const FileNode& root, const SunburstLayoutOptions& options = {});

}  // namespace rivadisk
