// RivaDisk - GPLv3 - see LICENSE

#include <cmath>
#include <iostream>
#include <vector>

#include "core/FileNode.hpp"
#include "core/SunburstLayout.hpp"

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
}  // namespace

int main() {
    using namespace rivadisk;

    FileNode root("root", FileKind::Directory);
    root.path = "/root";
    FileNode lib("lib", FileKind::Directory);
    lib.path = "/root/lib";
    FileNode large("large.so", FileKind::RegularFile, 600);
    large.path = lib.path / "large.so";
    large.allocatedSize = 600;
    large.fileCount = 1;
    lib.addChild(std::move(large));
    FileNode small("small.so", FileKind::RegularFile, 400);
    small.path = lib.path / "small.so";
    small.allocatedSize = 400;
    small.fileCount = 1;
    lib.addChild(std::move(small));
    root.addChild(std::move(lib));
    FileNode media("media.mp4", FileKind::RegularFile, 900);
    media.path = "/root/media.mp4";
    media.allocatedSize = 900;
    media.fileCount = 1;
    root.addChild(std::move(media));
    FileNode docs("docs", FileKind::Directory);
    docs.path = "/root/docs";
    FileNode note("note.txt", FileKind::RegularFile, 300);
    note.path = docs.path / "note.txt";
    note.allocatedSize = 300;
    note.fileCount = 1;
    docs.addChild(std::move(note));
    root.addChild(std::move(docs));
    root.recomputeAggregates();

    const auto segments = sunburstLayout(root);
    check(segments.size() == 6, "segment count");
    check(segments[0].node == &root.children[0], "largest child first");
    check(close(segments[0].startDegrees, 90.0), "start angle");
    check(segments[0].ring == 0, "root children on ring 0");
    check(close(segments[0].innerRadius, 0.25), "hole fraction");
    check(close(segments[0].outerRadius, 0.4375), "ring width");

    double ring0Span = 0.0;
    for (const auto& segment : segments) {
        if (segment.ring == 0) {
            ring0Span += segment.spanDegrees;
        }
    }
    check(close(ring0Span, 360.0, 1e-6), "ring 0 spans a full circle");

    const SunburstSegment* libSegment = nullptr;
    for (const auto& segment : segments) {
        if (segment.node == &root.children[0] && segment.ring == 0) {
            libSegment = &segment;
        }
    }
    check(libSegment != nullptr, "lib segment present");
    if (libSegment != nullptr) {
        double libChildSpan = 0.0;
        const FileNode& libNode = root.children[0];
        for (const auto& segment : segments) {
            if (segment.ring != 1) {
                continue;
            }
            for (const FileNode& child : libNode.children) {
                if (segment.node == &child) {
                    libChildSpan += segment.spanDegrees;
                }
            }
        }
        check(close(libChildSpan, libSegment->spanDegrees, 1e-6), "children fill parent span");
    }

    SunburstLayoutOptions singleRing;
    singleRing.maxRings = 1;
    const auto onlyRing0 = sunburstLayout(root, singleRing);
    for (const auto& segment : onlyRing0) {
        check(segment.ring == 0, "maxRings respected");
    }

    SunburstLayoutOptions oneSegment;
    oneSegment.maxSegments = 1;
    check(sunburstLayout(root, oneSegment).size() == 1, "maxSegments respected");

    SunburstLayoutOptions wideHole;
    wideHole.holeFraction = 0.5;
    const auto wide = sunburstLayout(root, wideHole);
    check(!wide.empty() && close(wide.front().innerRadius, 0.5), "custom hole fraction");

    FileNode empty("empty", FileKind::Directory);
    check(sunburstLayout(empty).empty(), "empty tree has no segments");

    if (failures == 0) {
        std::cout << "sunburst_layout: all checks passed\n";
        return 0;
    }
    return 1;
}
