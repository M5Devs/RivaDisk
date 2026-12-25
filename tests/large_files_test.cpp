// RivaDisk - GPLv3 - see LICENSE

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "core/FileCategories.hpp"
#include "core/FileNode.hpp"
#include "core/LargeFiles.hpp"

namespace {

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

rivadisk::FileNode makeFile(const std::string& name, std::uint64_t size,
                            std::uint64_t allocated = 0) {
    rivadisk::FileNode file(name, rivadisk::FileKind::RegularFile, size);
    file.path = "/root/" + name;
    file.allocatedSize = allocated == 0 ? size : allocated;
    file.fileCount = 1;
    return file;
}

rivadisk::FileNode makeDirectory(const std::string& name) {
    rivadisk::FileNode directory(name, rivadisk::FileKind::Directory);
    directory.path = "/root/" + name;
    return directory;
}

}  // namespace

int main() {
    using rivadisk::FileCategory;
    using rivadisk::FileCategoryMask;
    using rivadisk::LargeFileOptions;
    using rivadisk::findLargestFiles;

    check(rivadisk::classifyFile("movie.MP4") == FileCategory::Video, "video extension");
    check(rivadisk::classifyFile("model.gguf") == FileCategory::AiModel, "AI extension");
    check(rivadisk::classifyFile("disk.qcow2") == FileCategory::DiskImage, "disk image extension");
    check(rivadisk::classifyFile("backup.tar.zst") == FileCategory::Archive, "archive extension");
    check(rivadisk::classifyFile("setup.EXE") == FileCategory::Executable, "executable extension");
    check(rivadisk::classifyFile("notes.txt") == FileCategory::Other, "other extension");
    check(rivadisk::classifyFile("README") == FileCategory::Other, "no extension");

    rivadisk::FileNode root("root", rivadisk::FileKind::Directory);
    root.path = "/root";
    root.addChild(makeFile("model.gguf", 9000, 9500));
    root.addChild(makeFile("movie.mp4", 5000));
    root.addChild(makeFile("a.zip", 1000));
    root.addChild(makeFile("tool.exe", 3000));
    root.addChild(makeFile("blob.bin", 2000));
    root.addChild(makeFile("empty.txt", 0));
    rivadisk::FileNode deep = makeDirectory("deep");
    deep.addChild(makeFile("disk.iso", 8000));
    root.addChild(std::move(deep));
    root.recomputeAggregates();

    LargeFileOptions options;
    options.maxResults = 3;
    auto files = findLargestFiles(root, options);
    check(files.size() == 3, "top-3 count");
    if (files.size() == 3) {
        check(files[0].name == "model.gguf", "top-3 first");
        check(files[1].name == "disk.iso", "top-3 second");
        check(files[2].name == "movie.mp4", "top-3 third");
        check(files[0].category == FileCategory::AiModel, "category assigned");
    }

    options.minSize = 6000;
    files = findLargestFiles(root, options);
    check(files.size() == 2, "threshold count");
    check(files[0].name == "model.gguf" && files[1].name == "disk.iso", "threshold order");

    options.minSize = 0;
    options.maxResults = 100;
    options.categories = rivadisk::fileCategoryMask(FileCategory::Video);
    files = findLargestFiles(root, options);
    check(files.size() == 1 && files[0].name == "movie.mp4", "category filter");

    options.categories = rivadisk::fileCategoryMask(FileCategory::AiModel) |
                         rivadisk::fileCategoryMask(FileCategory::Archive);
    files = findLargestFiles(root, options);
    check(files.size() == 2, "multi-category filter count");
    check(files[0].name == "model.gguf" && files[1].name == "a.zip", "multi-category order");

    options.categories = rivadisk::kAllFileCategories;
    files = findLargestFiles(root, options);
    check(files.size() == 6, "zero-byte excluded by default");
    options.includeZeroSize = true;
    files = findLargestFiles(root, options);
    check(files.size() == 7, "zero-byte included on request");

    options.maxResults = 0;
    files = findLargestFiles(root, options);
    check(files.empty(), "zero result limit");

    rivadisk::FileNode ties("ties", rivadisk::FileKind::Directory);
    ties.path = "/ties";
    ties.addChild(makeFile("b.bin", 100));
    ties.addChild(makeFile("a.bin", 100));
    options.maxResults = 2;
    options.includeZeroSize = false;
    files = findLargestFiles(ties, options);
    check(files.size() == 2 && files[0].name == "a.bin", "path tie-break");

    rivadisk::FileNode allocatedTies("allocated-ties", rivadisk::FileKind::Directory);
    allocatedTies.path = "/allocated-ties";
    allocatedTies.addChild(makeFile("z.bin", 100, 100));
    allocatedTies.addChild(makeFile("a.bin", 100, 300));
    options.maxResults = 1;
    files = findLargestFiles(allocatedTies, options);
    check(files.size() == 1 && files[0].name == "a.bin", "allocated tie-break");

    rivadisk::FileNode onlyDirectories("empty", rivadisk::FileKind::Directory);
    onlyDirectories.path = "/empty";
    files = findLargestFiles(onlyDirectories, options);
    check(files.empty(), "empty tree");

    if (failures == 0) {
        std::cout << "large_files: all checks passed\n";
        return 0;
    }
    return 1;
}
