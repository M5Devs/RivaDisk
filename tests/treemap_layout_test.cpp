// RivaDisk - GPLv3 - see LICENSE

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <vector>

#include "core/TreemapLayout.hpp"

namespace {

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

bool close(double left, double right, double epsilon = 1e-6) {
    return std::abs(left - right) <= epsilon;
}

double intersectionArea(const rivadisk::TreemapRect& left, const rivadisk::TreemapRect& right) {
    const double x = std::max(0.0, std::min(left.x + left.width, right.x + right.width) -
                                      std::max(left.x, right.x));
    const double y = std::max(0.0, std::min(left.y + left.height, right.y + right.height) -
                                      std::max(left.y, right.y));
    return x * y;
}

}  // namespace

int main() {
    using rivadisk::TreemapRect;
    using rivadisk::squarify;

    check(squarify({}, TreemapRect{0, 0, 100, 100}).empty(), "empty values");
    check(squarify({0, 0, 0}, TreemapRect{0, 0, 100, 100}).empty(), "all zero values");
    check(squarify({1, 2}, TreemapRect{0, 0, 0, 100}).empty(), "zero-width bounds");
    check(squarify({1, 2}, TreemapRect{0, 0, 100, -1}).empty(), "negative bounds");
    check(squarify({std::numeric_limits<double>::quiet_NaN(),
                    std::numeric_limits<double>::infinity(), -5},
                   TreemapRect{0, 0, 100, 100})
              .empty(),
          "non-finite values");

    auto single = squarify({10}, TreemapRect{0, 0, 100, 50});
    check(single.size() == 1, "single tile count");
    if (single.size() == 1) {
        check(close(single[0].rect.x, 0) && close(single[0].rect.y, 0), "single origin");
        check(close(single[0].rect.width, 100) && close(single[0].rect.height, 50),
              "single fills bounds");
    }

    const TreemapRect bounds{10, 20, 300, 200};
    const std::vector<double> values{6, 3, 1, 0, 0.5};
    const auto placements = squarify(values, bounds);
    check(placements.size() == 4, "zero weights omitted");
    double area = 0.0;
    for (const auto& placement : placements) {
        const auto& rect = placement.rect;
        area += rect.area();
        check(rect.x >= bounds.x - 1e-6 && rect.y >= bounds.y - 1e-6, "tile inside origin");
        check(rect.x + rect.width <= bounds.x + bounds.width + 1e-6, "tile inside right");
        check(rect.y + rect.height <= bounds.y + bounds.height + 1e-6, "tile inside bottom");
        check(rect.width > 0 && rect.height > 0, "positive tile");
    }
    check(close(area, bounds.area(), 1e-4), "areas fill bounds");
    for (std::size_t i = 0; i < placements.size(); ++i) {
        for (std::size_t j = i + 1; j < placements.size(); ++j) {
            check(intersectionArea(placements[i].rect, placements[j].rect) < 1e-6,
                  "tiles do not overlap");
        }
    }

    auto equal = squarify({1, 1, 1, 1}, TreemapRect{0, 0, 100, 100});
    check(equal.size() == 4, "equal tile count");
    for (const auto& placement : equal) {
        const double ratio = std::max(placement.rect.width / placement.rect.height,
                                      placement.rect.height / placement.rect.width);
        check(ratio <= 1.5, "squarified aspect ratio");
    }

    auto zeroMixed = squarify({0, 5, 0, 5}, TreemapRect{0, 0, 100, 100});
    check(zeroMixed.size() == 2, "zero mixed count");
    if (zeroMixed.size() == 2) {
        check(close(zeroMixed[0].rect.area() + zeroMixed[1].rect.area(), 10000.0, 1e-4),
              "zero mixed area");
        check(zeroMixed[0].index == 1 && zeroMixed[1].index == 3, "original indexes kept");
    }

    auto tiny = squarify({1e-12, 1e-12}, TreemapRect{0, 0, 10, 10});
    check(tiny.size() == 2, "tiny values still layout");

    if (failures == 0) {
        std::cout << "treemap_layout: all checks passed\n";
        return 0;
    }
    return 1;
}
