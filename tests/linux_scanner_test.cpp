// RivaDisk - GPLv3 - see LICENSE
// Real-filesystem tests for the Linux scanner: aggregation, hardlink
// accounting, symlink non-traversal, permission-denied coverage and
// cooperative cancellation.

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <system_error>
#include <vector>

#include "core/IPlatformFactory.hpp"

namespace {

int g_failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << '\n';
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

struct TempDir {
    std::filesystem::path path;

    TempDir() {
        std::string pattern = (std::filesystem::temp_directory_path() / "rivadisk-scan-XXXXXX").string();
        std::vector<char> buffer(pattern.begin(), pattern.end());
        buffer.push_back('\0');
        if (char* created = ::mkdtemp(buffer.data()); created != nullptr) {
            path = created;
        }
    }

    ~TempDir() {
        if (!path.empty()) {
            std::error_code error;
            std::filesystem::remove_all(path, error);
        }
    }
};

bool writeFile(const std::filesystem::path& path, std::size_t bytes) {
    const int fd = ::open(path.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0644);
    if (fd < 0) {
        return false;
    }
    const std::string data(bytes, 'x');
    const ssize_t written = ::write(fd, data.data(), data.size());
    ::close(fd);
    return written == static_cast<ssize_t>(bytes);
}

rivadisk::ByteCount allocatedOf(const std::filesystem::path& path) {
    struct stat info {};
    if (::lstat(path.c_str(), &info) != 0) {
        return 0;
    }
    return static_cast<rivadisk::ByteCount>(info.st_blocks) * 512ULL;
}

bool makeSymlink(const std::filesystem::path& target, const std::filesystem::path& link) {
    return ::symlink(target.c_str(), link.c_str()) == 0;
}

const rivadisk::FileNode* findChild(const rivadisk::FileNode& node, const std::string& name) {
    return node.findChild(name);
}

void testAggregationHardlinksSymlinksAndPermissions() {
    TempDir temp;
    CHECK(!temp.path.empty());
    if (temp.path.empty()) {
        return;
    }

    const auto root = temp.path;
    const auto dirA = root / "a";
    const auto dirB = dirA / "b";
    const auto dirEmpty = dirB / "empty";
    const auto dirC = root / "c";
    const auto dirLocked = root / "locked";

    std::error_code error;
    std::filesystem::create_directories(dirEmpty, error);
    std::filesystem::create_directories(dirC, error);
    std::filesystem::create_directories(dirLocked, error);
    CHECK(!error);

    CHECK(writeFile(dirA / "f1", 100));
    CHECK(writeFile(dirB / "f2", 200));
    CHECK(writeFile(dirC / "f3", 50));
    CHECK(writeFile(dirLocked / "secret", 10));

    CHECK(::link((dirA / "f1").c_str(), (dirC / "hard_f1").c_str()) == 0);
    CHECK(makeSymlink("a", root / "link_to_a"));

    const bool elevated = ::geteuid() == 0;
    CHECK(::chmod(dirLocked.c_str(), 0) == 0);

    std::unique_ptr<rivadisk::IPlatformFactory> factory = rivadisk::createPlatformFactory();
    auto scanner = factory->createDiskScanner();
    rivadisk::ScanOptions options;
    options.root = root;
    options.workerThreads = 4;

    const rivadisk::ScanResult result = scanner->scan(options);

    ::chmod(dirLocked.c_str(), 0700);

    CHECK(result.ok);
    CHECK(!result.cancelled);
    CHECK(result.error.empty());

    const std::uint64_t expectedFiles = elevated ? 5U : 4U;
    const rivadisk::ByteCount expectedLogical = elevated ? 360U : 350U;
    const rivadisk::ByteCount expectedAllocated =
        allocatedOf(dirA / "f1") + allocatedOf(dirB / "f2") + allocatedOf(dirC / "f3") +
        (elevated ? allocatedOf(dirLocked / "secret") : 0);

    CHECK(result.tree.size == expectedLogical);
    CHECK(result.tree.allocatedSize == expectedAllocated);
    CHECK(result.tree.fileCount == expectedFiles);
    CHECK(result.coverage.linksAndMounts == 1);
    CHECK(result.coverage.permissionDenied == (elevated ? 0U : 1U));
    CHECK(result.coverage.omitted() >= 1);
    CHECK(result.directoriesVisited == (elevated ? 6U : 5U));

    const rivadisk::FileNode* nodeA = findChild(result.tree, "a");
    CHECK(nodeA != nullptr);
    if (nodeA != nullptr) {
        CHECK(nodeA->isDirectory());
        CHECK(nodeA->size == 300);
        CHECK(nodeA->fileCount == 2);
        const auto* nodeB = findChild(*nodeA, "b");
        CHECK(nodeB != nullptr);
        if (nodeB != nullptr) {
            CHECK(nodeB->size == 200);
            CHECK(findChild(*nodeB, "empty") != nullptr);
        }
        const auto* file1 = findChild(*nodeA, "f1");
        CHECK(file1 != nullptr);
        if (file1 != nullptr) {
            CHECK(file1->size == 100);
            CHECK(file1->allocatedSize == allocatedOf(dirA / "f1"));
            CHECK(file1->modifiedAtUnixNs > 0);
            CHECK(!file1->path.empty());
        }
    }

    const rivadisk::FileNode* nodeC = findChild(result.tree, "c");
    CHECK(nodeC != nullptr);
    if (nodeC != nullptr) {
        CHECK(nodeC->size == 50);
        const auto* hardlink = findChild(*nodeC, "hard_f1");
        CHECK(hardlink != nullptr);
        if (hardlink != nullptr) {
            // The inode's bytes are charged at the lexicographically first path.
            CHECK(hardlink->size == 0);
            CHECK(hardlink->allocatedSize == 0);
        }
    }

    // Symlinks are omissions, never traversed.
    CHECK(findChild(result.tree, "link_to_a") == nullptr);

    const auto* locked = findChild(result.tree, "locked");
    CHECK(locked != nullptr);
    if (locked != nullptr) {
        CHECK(locked->isDirectory());
        if (elevated) {
            CHECK(findChild(*locked, "secret") != nullptr);
            CHECK(locked->size == 10);
        } else {
            CHECK(locked->fileCount == 0);
            CHECK(findChild(*locked, "secret") == nullptr);
        }
    }
}

void testHardlinkAccounting() {
    TempDir temp;
    CHECK(!temp.path.empty());
    if (temp.path.empty()) {
        return;
    }

    const auto root = temp.path;
    std::error_code error;
    std::filesystem::create_directories(root / "d1", error);
    std::filesystem::create_directories(root / "d2", error);
    CHECK(writeFile(root / "d1" / "base", 4096));
    CHECK(::link((root / "d1" / "base").c_str(), (root / "d2" / "alias").c_str()) == 0);

    auto scanner = rivadisk::createPlatformFactory()->createDiskScanner();
    rivadisk::ScanOptions options;
    options.root = root;

    const rivadisk::ScanResult result = scanner->scan(options);
    CHECK(result.ok);
    CHECK(result.tree.size == 4096);
    CHECK(result.tree.allocatedSize == allocatedOf(root / "d1" / "base"));
    CHECK(result.tree.fileCount == 2);
    CHECK(result.coverage.linksAndMounts == 0);

    const auto* d1 = findChild(result.tree, "d1");
    const auto* d2 = findChild(result.tree, "d2");
    CHECK(d1 != nullptr);
    CHECK(d2 != nullptr);
    if (d1 != nullptr && d2 != nullptr) {
        const auto* base = findChild(*d1, "base");
        const auto* alias = findChild(*d2, "alias");
        CHECK(base != nullptr);
        CHECK(alias != nullptr);
        if (base != nullptr && alias != nullptr) {
            CHECK(base->size + alias->size == 4096);
            CHECK((base->size == 0) != (alias->size == 0));
        }
    }
}

void testCancellationAndReuse() {
    TempDir temp;
    CHECK(!temp.path.empty());
    if (temp.path.empty()) {
        return;
    }

    const auto root = temp.path;
    constexpr int kDirectories = 200;
    constexpr int kFilesPerDirectory = 3;
    std::error_code error;
    for (int dir = 0; dir < kDirectories; ++dir) {
        const auto path = root / ("dir" + std::to_string(dir));
        std::filesystem::create_directories(path, error);
        for (int file = 0; file < kFilesPerDirectory; ++file) {
            if (!writeFile(path / ("f" + std::to_string(file)), 32)) {
                CHECK(false);
            }
        }
    }

    auto scanner = rivadisk::createPlatformFactory()->createDiskScanner();
    rivadisk::ScanOptions options;
    options.root = root;
    options.workerThreads = 4;

    bool cancelRequested = false;
    const rivadisk::ScanResult cancelled = scanner->scan(
        options, [&scanner, &cancelRequested](const rivadisk::ScanProgress& progress) {
            if (!cancelRequested && progress.entriesVisited > 0) {
                cancelRequested = true;
                scanner->requestCancel();
            }
        });

    CHECK(cancelRequested);
    CHECK(cancelled.cancelled);
    CHECK(!cancelled.ok);
    CHECK(cancelled.error.empty());
    CHECK(!scanner->isScanning());

    // A cancelled scanner must be reusable.
    const rivadisk::ScanResult complete = scanner->scan(options);
    CHECK(complete.ok);
    CHECK(!complete.cancelled);
    CHECK(complete.tree.fileCount ==
          static_cast<std::uint64_t>(kDirectories) * kFilesPerDirectory);
    CHECK(complete.entriesVisited >=
          static_cast<std::uint64_t>(kDirectories) * kFilesPerDirectory);
    CHECK(complete.coverage.omitted() == 0);
}

void testStatxAndFstatatFallbackAgree() {
    TempDir temp;
    CHECK(!temp.path.empty());
    if (temp.path.empty()) {
        return;
    }
    std::error_code error;
    std::filesystem::create_directories(temp.path / "nested", error);
    CHECK(writeFile(temp.path / "one.bin", 128));
    CHECK(writeFile(temp.path / "nested" / "two.bin", 256));

    auto scanner = rivadisk::createPlatformFactory()->createDiskScanner();
    rivadisk::ScanOptions options;
    options.root = temp.path;

    const rivadisk::ScanResult primary = scanner->scan(options);
    CHECK(primary.ok);

    // Older Android kernels (and seccomp sandboxes) answer ENOSYS for statx;
    // the scanner must produce identical accounting through fstatat(2).
    CHECK(::setenv("RIVADISK_DISABLE_STATX", "1", 1) == 0);
    const rivadisk::ScanResult fallback = scanner->scan(options);
    ::unsetenv("RIVADISK_DISABLE_STATX");

    CHECK(fallback.ok);
    CHECK(fallback.tree.size == primary.tree.size);
    CHECK(fallback.tree.allocatedSize == primary.tree.allocatedSize);
    CHECK(fallback.tree.fileCount == primary.tree.fileCount);
    CHECK(fallback.entriesVisited == primary.entriesVisited);
    CHECK(fallback.coverage.omitted() == primary.coverage.omitted());
}

void testCancelBeforeStartIsConsumed() {
    TempDir temp;
    CHECK(!temp.path.empty());
    if (temp.path.empty()) {
        return;
    }
    CHECK(writeFile(temp.path / "payload.bin", 64));

    auto scanner = rivadisk::createPlatformFactory()->createDiskScanner();
    rivadisk::ScanOptions options;
    options.root = temp.path;

    // The UI can request cancellation before the worker thread reaches scan().
    scanner->requestCancel();
    const rivadisk::ScanResult cancelled = scanner->scan(options);
    CHECK(cancelled.cancelled);
    CHECK(!cancelled.ok);
    CHECK(cancelled.error.empty());

    const rivadisk::ScanResult reused = scanner->scan(options);
    CHECK(reused.ok);
    CHECK(!reused.cancelled);
    CHECK(reused.tree.size == 64);
}

void testInvalidRootsAndEmptyTree() {
    auto scanner = rivadisk::createPlatformFactory()->createDiskScanner();

    rivadisk::ScanOptions missing;
    missing.root = std::filesystem::temp_directory_path() / "rivadisk-does-not-exist-42";
    const rivadisk::ScanResult missingResult = scanner->scan(missing);
    CHECK(!missingResult.ok);
    CHECK(missingResult.error.code == "ENOENT");
    CHECK(!missingResult.error.message.empty());

    TempDir temp;
    CHECK(!temp.path.empty());
    if (temp.path.empty()) {
        return;
    }

    CHECK(writeFile(temp.path / "regular.bin", 12));
    rivadisk::ScanOptions fileRoot;
    fileRoot.root = temp.path / "regular.bin";
    const rivadisk::ScanResult fileResult = scanner->scan(fileRoot);
    CHECK(!fileResult.ok);
    CHECK(fileResult.error.code == "ENOTDIR");

    std::error_code error;
    std::filesystem::create_directories(temp.path / "empty", error);
    rivadisk::ScanOptions emptyRoot;
    emptyRoot.root = temp.path / "empty";
    const rivadisk::ScanResult emptyResult = scanner->scan(emptyRoot);
    CHECK(emptyResult.ok);
    CHECK(emptyResult.tree.fileCount == 0);
    CHECK(emptyResult.entriesVisited == 0);
    CHECK(emptyResult.directoriesVisited == 1);
}

}  // namespace

int main() {
    testAggregationHardlinksSymlinksAndPermissions();
    testHardlinkAccounting();
    testCancellationAndReuse();
    testStatxAndFstatatFallbackAgree();
    testCancelBeforeStartIsConsumed();
    testInvalidRootsAndEmptyTree();

    if (g_failures != 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "linux_scanner: all checks passed\n";
    return 0;
}
