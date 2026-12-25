// RivaDisk - GPLv3 - see LICENSE

#include "core/SunburstLayout.hpp"

#include <algorithm>
#include <utility>
#include <vector>

namespace rivadisk {
namespace {

constexpr double kMinimumSpanDegrees = 0.02;

struct Child {
    const FileNode* node = nullptr;
    double value = 0.0;
};

std::vector<Child> childrenOf(const FileNode& node) {
    std::vector<Child> children;
    children.reserve(node.children.size());
    for (const FileNode& child : node.children) {
        const ByteCount value = child.allocatedSize > 0 ? child.allocatedSize : child.size;
        if (value > 0) {
            children.push_back(Child{&child, static_cast<double>(value)});
        }
    }
    std::sort(children.begin(), children.end(), [](const Child& left, const Child& right) {
        if (left.value != right.value) {
            return left.value > right.value;
        }
        return left.node->name < right.node->name;
    });
    return children;
}

struct Frame {
    const FileNode* node = nullptr;
    double startDegrees = 0.0;
    double spanDegrees = 0.0;
    int ring = 0;
};

}  // namespace

std::vector<SunburstSegment> sunburstLayout(const FileNode& root,
                                            const SunburstLayoutOptions& options) {
    std::vector<SunburstSegment> segments;
    if (options.maxRings <= 0 || options.maxSegments == 0 || !root.isDirectory()) {
        return segments;
    }
    const ByteCount rootBytes = root.allocatedSize > 0 ? root.allocatedSize : root.size;
    if (rootBytes == 0) {
        return segments;
    }
    const double hole = std::clamp(options.holeFraction, 0.0, 0.9);
    const double ringWidth = (1.0 - hole) / static_cast<double>(options.maxRings);

    std::vector<Frame> frames;
    frames.push_back(Frame{&root, options.startDegrees, 360.0, 0});
    for (std::size_t frameIndex = 0; frameIndex < frames.size(); ++frameIndex) {
        if (segments.size() >= options.maxSegments) {
            break;
        }
        const Frame frame = frames[frameIndex];
        if (frame.node == nullptr || !frame.node->isDirectory() ||
            frame.ring >= options.maxRings) {
            continue;
        }
        const ByteCount parentBytes =
            frame.node->allocatedSize > 0 ? frame.node->allocatedSize : frame.node->size;
        if (parentBytes == 0) {
            continue;
        }
        double cursor = frame.startDegrees;
        for (const Child& child : childrenOf(*frame.node)) {
            if (segments.size() >= options.maxSegments) {
                break;
            }
            const double span =
                frame.spanDegrees * (child.value / static_cast<double>(parentBytes));
            if (span <= kMinimumSpanDegrees) {
                continue;
            }
            SunburstSegment segment;
            segment.node = child.node;
            segment.startDegrees = cursor;
            segment.spanDegrees = span;
            segment.innerRadius = hole + ringWidth * frame.ring;
            segment.outerRadius = hole + ringWidth * (frame.ring + 1);
            segment.ring = frame.ring;
            segments.push_back(segment);
            if (child.node->isDirectory() && frame.ring + 1 < options.maxRings) {
                frames.push_back(Frame{child.node, cursor, span, frame.ring + 1});
            }
            cursor += span;
        }
    }
    return segments;
}

}  // namespace rivadisk
