// RivaDisk - GPLv3 - see LICENSE

#include "core/TreemapLayout.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace rivadisk {
namespace {

struct Item {
    std::size_t index = 0;
    double area = 0.0;
};

double worstAspect(const std::vector<Item>& row, double side) {
    if (row.empty() || side <= 0.0) {
        return 0.0;
    }
    const double rowArea = std::accumulate(
        row.begin(), row.end(), 0.0, [](double sum, const Item& item) { return sum + item.area; });
    if (rowArea <= 0.0) {
        return 0.0;
    }
    const double thickness = rowArea / side;
    double worst = 1.0;
    for (const Item& item : row) {
        const double other = item.area / thickness;
        if (other <= 0.0) {
            continue;
        }
        worst = std::max(worst, std::max(thickness / other, other / thickness));
    }
    return worst;
}

void layoutRow(const std::vector<Item>& row, TreemapRect& remaining,
               std::vector<TreemapPlacement>& placements) {
    if (row.empty() || !remaining.valid()) {
        return;
    }
    const double rowArea = std::accumulate(
        row.begin(), row.end(), 0.0, [](double sum, const Item& item) { return sum + item.area; });
    if (rowArea <= 0.0) {
        return;
    }

    if (remaining.width >= remaining.height) {
        const double thickness = std::min(remaining.height, rowArea / remaining.width);
        double x = remaining.x;
        for (const Item& item : row) {
            const double width = thickness > 0.0 ? item.area / thickness : 0.0;
            placements.push_back(TreemapPlacement{item.index,
                                                  TreemapRect{x, remaining.y, width, thickness}});
            x += width;
        }
        remaining.y += thickness;
        remaining.height = std::max(0.0, remaining.height - thickness);
    } else {
        const double thickness = std::min(remaining.width, rowArea / remaining.height);
        double y = remaining.y;
        for (const Item& item : row) {
            const double height = thickness > 0.0 ? item.area / thickness : 0.0;
            placements.push_back(TreemapPlacement{item.index,
                                                  TreemapRect{remaining.x, y, thickness, height}});
            y += height;
        }
        remaining.x += thickness;
        remaining.width = std::max(0.0, remaining.width - thickness);
    }
}

}  // namespace

std::vector<TreemapPlacement> squarify(const std::vector<double>& values,
                                       const TreemapRect& bounds) {
    std::vector<TreemapPlacement> placements;
    if (!bounds.valid() || values.empty()) {
        return placements;
    }

    std::vector<Item> items;
    items.reserve(values.size());
    double total = 0.0;
    for (std::size_t i = 0; i < values.size(); ++i) {
        const double value = values[i];
        if (std::isfinite(value) && value > 0.0) {
            items.push_back(Item{i, value});
            total += value;
        }
    }
    if (items.empty() || total <= 0.0) {
        return placements;
    }

    std::sort(items.begin(), items.end(), [](const Item& left, const Item& right) {
        if (left.area != right.area) {
            return left.area > right.area;
        }
        return left.index < right.index;
    });

    const double scale = bounds.area() / total;
    for (Item& item : items) {
        item.area *= scale;
    }

    TreemapRect remaining = bounds;
    std::vector<Item> row;
    std::size_t next = 0;
    while (next < items.size() && remaining.valid()) {
        // Rows are laid along the long side; layoutRow() uses the same side.
        const double side = std::max(remaining.width, remaining.height);
        row.clear();
        double currentWorst = 0.0;
        while (next < items.size()) {
            row.push_back(items[next]);
            const double candidate = worstAspect(row, side);
            if (row.size() > 1 && currentWorst > 0.0 && candidate > currentWorst) {
                row.pop_back();
                break;
            }
            currentWorst = candidate;
            ++next;
        }
        layoutRow(row, remaining, placements);
    }

    std::sort(placements.begin(), placements.end(),
              [](const TreemapPlacement& left, const TreemapPlacement& right) {
                  return left.index < right.index;
              });
    return placements;
}

}  // namespace rivadisk
