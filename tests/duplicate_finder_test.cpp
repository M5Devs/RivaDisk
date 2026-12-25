// RivaDisk - GPLv3 - see LICENSE

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "core/DuplicateFinder.hpp"

namespace {

int g_failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << '\n';
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void writeFile(const std::filesystem::path& path, const std::string& content) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    stream.write(content.data(), static_cast<std::streamsize>(content.size()));
}

}  // namespace

int main() {
    using namespace rivadisk;
    const auto root = std::filesystem::temp_directory_path() /
                      ("rivadisk-dups-" +
                       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code error;
    std::filesystem::create_directories(root, error);
    CHECK(!error);

    const std::string duplicate(32 * 1024, 'D');
    writeFile(root / "a/one.bin", duplicate);
    writeFile(root / "b/two.bin", duplicate);

    std::string different = duplicate;
    different[100] = 'X';
    writeFile(root / "c/different.bin", different);

    // Same size, same first and last 4 KiB, different middle: the partial hash
    // collides but the full hash must reject it.
    std::string collisionOne(16 * 1024, 'M');
    std::string collisionTwo = collisionOne;
    std::fill(collisionOne.begin(), collisionOne.begin() + 4096, 'H');
    std::fill(collisionTwo.begin(), collisionTwo.begin() + 4096, 'H');
    std::fill(collisionOne.end() - 4096, collisionOne.end(), 'T');
    std::fill(collisionTwo.end() - 4096, collisionTwo.end(), 'T');
    collisionOne[5000] = 'A';
    collisionTwo[5000] = 'B';
    writeFile(root / "collision/one.bin", collisionOne);
    writeFile(root / "collision/two.bin", collisionTwo);

    DuplicateScanOptions options;
    options.locations.push_back({root, ScanLocationMode::Include});
    options.minimumFileSize = 1;
    DuplicateFinder finder;
    const DuplicateScanResult result = finder.scan(options);
    CHECK(result.ok);
    CHECK(!result.cancelled);
    CHECK(result.groups.size() == 1);
    if (result.groups.size() == 1) {
        const auto& group = result.groups.front();
        CHECK(group.fileCount == 2);
        CHECK(group.bytesPerFile == duplicate.size());
        CHECK(group.reclaimableBytes == duplicate.size());
        int keepers = 0;
        for (const auto& entry : group.entries) {
            if (entry.keepRecommended) ++keepers;
        }
        CHECK(keepers == 1);
        CHECK(hasRemainingCopy(group, {group.entries[0].path}));
        CHECK(!hasRemainingCopy(group, {group.entries[0].path, group.entries[1].path}));
    }

    DuplicateGroup selection;
    selection.entries.resize(3);
    selection.entries[0].path = root / "a";
    selection.entries[1].path = root / "b";
    selection.entries[2].path = root / "c";
    selection.entries[0].modifiedAtUnixNs = 100;
    selection.entries[1].modifiedAtUnixNs = 300;
    selection.entries[2].modifiedAtUnixNs = 200;
    applySmartSelection(selection, DuplicateKeepStrategy::Newest);
    CHECK(selection.entries[1].keepRecommended);
    applySmartSelection(selection, DuplicateKeepStrategy::Oldest);
    CHECK(selection.entries[0].keepRecommended);
    applySmartSelection(selection, DuplicateKeepStrategy::ShortestPath);
    int keepers = 0;
    for (const auto& entry : selection.entries) {
        if (entry.keepRecommended) ++keepers;
    }
    CHECK(keepers == 1);

    std::filesystem::remove_all(root, error);
    if (g_failures != 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "duplicate_finder: all checks passed\n";
    return 0;
}
