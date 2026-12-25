// RivaDisk - GPLv3 - see LICENSE
// Small dependency-free test for the aggregation primitives every backend and
// view depends on. Run with `ctest --test-dir build/debug`.

#include <iostream>
#include <string>

#include "core/FileNode.hpp"
#include "core/Formatting.hpp"

namespace {

int g_failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << '\n';
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void testFileNodeDefaults() {
    rivadisk::FileNode file("data.bin", rivadisk::FileKind::RegularFile, 2048);
    CHECK(file.isRegularFile());
    CHECK(!file.isDirectory());
    CHECK(file.size == 2048);
    CHECK(file.fileCount == 1);

    rivadisk::FileNode directory("dir", rivadisk::FileKind::Directory);
    CHECK(directory.isDirectory());
    CHECK(directory.fileCount == 0);
    CHECK(directory.size == 0);
}

void testAggregation() {
    using rivadisk::ByteCount;
    using rivadisk::FileKind;
    using rivadisk::FileNode;

    FileNode root("root", FileKind::Directory);

    FileNode media("media", FileKind::Directory);
    media.addChild(FileNode("a.mkv", FileKind::RegularFile, 1500));
    media.addChild(FileNode("b.mkv", FileKind::RegularFile, 500));

    FileNode docs("docs", FileKind::Directory);
    docs.addChild(FileNode("notes.txt", FileKind::RegularFile, 120));
    docs.addChild(FileNode("image.png", FileKind::RegularFile, 80));

    FileNode readme("readme.md", FileKind::RegularFile, 40);

    root.addChild(media);
    root.addChild(docs);
    root.addChild(readme);
    root.recomputeAggregates();

    CHECK(root.size == 2240);
    CHECK(root.allocatedSize == 2240);
    CHECK(root.fileCount == 5);
    CHECK(root.children.size() == 3);
    CHECK(root.findChild("docs") != nullptr);
    CHECK(root.findChild("missing") == nullptr);
    CHECK(root.findChild("docs")->fileCount == 2);
    CHECK(root.depth() == 3);
    CHECK(root.nodeCount() == 8);

    // Idempotent: a second pass must not double-count.
    root.recomputeAggregates();
    CHECK(root.size == static_cast<ByteCount>(2240));
    CHECK(root.fileCount == 5);
}

void testSorting() {
    using rivadisk::FileKind;
    using rivadisk::FileNode;

    FileNode root("root", FileKind::Directory);
    FileNode small("small", FileKind::RegularFile, 10);
    FileNode large("large", FileKind::RegularFile, 900);
    FileNode tieA("alpha", FileKind::RegularFile, 50);
    FileNode tieB("beta", FileKind::RegularFile, 50);

    root.addChild(small);
    root.addChild(large);
    root.addChild(tieB);
    root.addChild(tieA);
    root.sortChildrenBySize();

    CHECK(root.children[0].name == "large");
    CHECK(root.children[1].name == "alpha");
    CHECK(root.children[2].name == "beta");
    CHECK(root.children[3].name == "small");
}

void testFormatting() {
    CHECK(rivadisk::formatByteCount(0) == "0 B");
    CHECK(rivadisk::formatByteCount(999) == "999 B");
    CHECK(rivadisk::formatByteCount(1024) == "1.0 KiB");
    CHECK(rivadisk::formatByteCount(1536) == "1.5 KiB");
    CHECK(rivadisk::formatByteCount(3ULL * 1024 * 1024) == "3.0 MiB");
    CHECK(rivadisk::formatPercent(1, 4) == "25.0%");
    CHECK(rivadisk::formatPercent(5, 0) == "-");
}

}  // namespace

int main() {
    testFileNodeDefaults();
    testAggregation();
    testSorting();
    testFormatting();

    if (g_failures != 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "core_file_node: all checks passed\n";
    return 0;
}
