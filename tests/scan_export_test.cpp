// RivaDisk - GPLv3 - see LICENSE

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#include "core/FileNode.hpp"
#include "core/ScanExport.hpp"

namespace {

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

bool contains(const std::string& haystack, const std::string& needle) {
    return haystack.find(needle) != std::string::npos;
}

rivadisk::FileNode makeFile(const std::string& name, std::uint64_t size,
                            const std::filesystem::path& path) {
    rivadisk::FileNode file(name, rivadisk::FileKind::RegularFile, size);
    file.path = path;
    file.allocatedSize = size + 512;
    file.modifiedAtUnixNs = 1700000000000000000LL;
    file.fileCount = 1;
    return file;
}

}  // namespace

int main() {
    using namespace rivadisk;

    ScanResult result;
    result.ok = true;
    result.root = std::filesystem::path("/tmp/riva \"quoted\"");
    result.entriesVisited = 9;
    result.directoriesVisited = 3;
    result.elapsed = std::chrono::milliseconds(123);
    result.coverage.permissionDenied = 2;
    result.coverage.readErrors = 1;
    result.coverage.linksAndMounts = 4;

    result.tree = FileNode("riva \"quoted\"", FileKind::Directory);
    result.tree.path = result.root;
    FileNode docs("docs", FileKind::Directory);
    docs.path = result.root / "docs";
    docs.addChild(makeFile("report.gguf", 9000, docs.path / "report.gguf"));
    docs.addChild(makeFile("empty.txt", 0, docs.path / "empty.txt"));
    result.tree.addChild(std::move(docs));
    FileNode media("media", FileKind::Directory);
    media.path = result.root / "media";
    media.addChild(makeFile("clip.mp4", 5000, media.path / "clip.mp4"));
    result.tree.addChild(std::move(media));
    result.tree.recomputeAggregates();

    ScanExportOptions options;
    options.topDirectories = 10;
    options.largeFiles = 10;

    const std::string json = scanToJson(result, options);
    check(!json.empty(), "json not empty");
    check(json.front() == '{', "json starts with object");
    check(json.find("\"format\": \"rivadisk-scan\"") != std::string::npos, "json format marker");
    check(contains(json, "\"root\": \"/tmp/riva \\\"quoted\\\"\""), "json escapes quotes");
    check(contains(json, "\"largeFiles\""), "json has largeFiles");
    check(contains(json, "\"report.gguf\""), "json has large file");
    check(contains(json, "\"AI Models\""), "json has category");
    check(contains(json, "\"permissionDenied\": 2"), "json coverage");
    check(contains(json, "\"logicalBytes\": 14000"), "json summary logical bytes");

    const std::string markdown = scanToMarkdown(result, options);
    check(contains(markdown, "# RivaDisk scan report"), "markdown title");
    check(contains(markdown, "## Largest directories"), "markdown directories");
    check(contains(markdown, "## Largest files"), "markdown files");
    check(contains(markdown, "docs"), "markdown directory name");
    check(contains(markdown, "clip.mp4"), "markdown file name");
    check(contains(markdown, "AI Models"), "markdown category");
    check(contains(markdown, "Total omitted"), "markdown coverage");

    const std::filesystem::path directory =
        std::filesystem::temp_directory_path() / "rivadisk-export-test";
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    const auto jsonPath = directory / "scan.json";
    const auto mdPath = directory / "scan.md";
    check(exportScanJson(result, jsonPath, options).ok, "write json");
    check(exportScanMarkdown(result, mdPath, options).ok, "write markdown");

    std::ifstream jsonFile(jsonPath, std::ios::binary);
    const std::string readJson((std::istreambuf_iterator<char>(jsonFile)),
                               std::istreambuf_iterator<char>());
    check(readJson == json, "json file round-trip");
    std::ifstream mdFile(mdPath, std::ios::binary);
    const std::string readMd((std::istreambuf_iterator<char>(mdFile)),
                             std::istreambuf_iterator<char>());
    check(readMd == markdown, "markdown file round-trip");

    const auto badPath = directory / "missing" / "scan.json";
    check(!exportScanJson(result, badPath, options).ok, "missing directory fails");

    ScanExportOptions limited;
    limited.largeFiles = 1;
    limited.topDirectories = 1;
    const std::string limitedJson = scanToJson(result, limited);
    check(contains(limitedJson, "\"topDirectories\": ["), "limited top directories");
    check(contains(limitedJson, "\"largeFiles\": ["), "limited large files");

    std::filesystem::remove_all(directory, error);

    if (failures == 0) {
        std::cout << "scan_export: all checks passed\n";
        return 0;
    }
    return 1;
}
