// RivaDisk - GPLv3 - see LICENSE
// Squarified treemap geometry. Qt-free so the layout can be unit-tested and
// reused by a headless renderer.

#pragma once

#include <cstddef>
#include <vector>

namespace rivadisk {

struct TreemapRect {
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;

    [[nodiscard]] double area() const noexcept { return width * height; }
    [[nodiscard]] bool valid() const noexcept { return width > 0.0 && height > 0.0; }
};

struct TreemapPlacement {
    std::size_t index = 0;
    TreemapRect rect;
};

/// Squarified treemap (Bruls, Huizing & van Wijk). `values` are relative
/// weights; zero/negative/non-finite entries get no tile. Placements are
/// returned in input-index order and always fit within `bounds`.
[[nodiscard]] std::vector<TreemapPlacement> squarify(const std::vector<double>& values,
                                                     const TreemapRect& bounds);

}  // namespace rivadisk
