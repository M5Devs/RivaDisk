// RivaDisk - GPLv3 - see LICENSE

#include "core/ScanExport.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <queue>
#include <sstream>
#include <string_view>
#include <utility>
#include <vector>

#include "core/Formatting.hpp"
#include "core/LargeFiles.hpp"

namespace rivadisk {
namespace {

std::string pathToUtf8(const std::filesystem::path& path) {
#if defined(__ANDROID__)
    // NDK r25's libc++ path::u8string() still returns std::string.
    return path.u8string();
#else
    const std::u8string text = path.u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
#endif
}

std::string isoUtcNow() {
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
#if defined(_WIN32)
    gmtime_s(&tm, &now);
#else
    gmtime_r(&now, &tm);
#endif
    char buffer[32] = {};
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buffer;
}

std::string jsonEscape(std::string_view text) {
    std::string escaped;
    escaped.reserve(text.size() + 8);
    for (const unsigned char c : text) {
        switch (c) {
            case '"':
                escaped += "\\\"";
                break;
            case '\\':
                escaped += "\\\\";
                break;
            case '\b':
                escaped += "\\b";
                break;
            case '\f':
                escaped += "\\f";
                break;
            case '\n':
                escaped += "\\n";
                break;
            case '\r':
                escaped += "\\r";
                break;
            case '\t':
                escaped += "\\t";
                break;
            default:
                if (c < 0x20) {
                    char buffer[7] = {};
                    std::snprintf(buffer, sizeof(buffer), "\\u%04x", c);
                    escaped += buffer;
                } else {
                    escaped.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    return escaped;
}

std::string jsonString(std::string_view text) {
    return "\"" + jsonEscape(text) + "\"";
}

std::string markdownCell(std::string_view text) {
    std::string cell;
    cell.reserve(text.size());
    for (const char c : text) {
        if (c == '|') {
            cell += "\\|";
        } else if (c == '\n' || c == '\r') {
            cell.push_back(' ');
        } else {
            cell.push_back(c);
        }
    }
    return cell;
}

struct DirectoryAggregate {
    std::filesystem::path path;
    std::string name;
    ByteCount size = 0;
    ByteCount allocatedSize = 0;
    std::uint64_t fileCount = 0;
};

struct DirectoryWorseFirst {
    bool operator()(const DirectoryAggregate& left, const DirectoryAggregate& right) const {
        if (left.allocatedSize != right.allocatedSize) {
            return left.allocatedSize > right.allocatedSize;
        }
        return left.path > right.path;
    }
};

std::vector<DirectoryAggregate> topDirectories(const FileNode& root, std::size_t limit) {
    std::vector<DirectoryAggregate> result;
    if (limit == 0) {
        return result;
    }
    std::priority_queue<DirectoryAggregate, std::vector<DirectoryAggregate>, DirectoryWorseFirst>
        heap;
    struct Pending {
        const FileNode* node = nullptr;
        std::filesystem::path path;
    };
    std::vector<Pending> stack;
    stack.push_back(Pending{&root, root.path.parent_path()});
    while (!stack.empty()) {
        const Pending pending = std::move(stack.back());
        stack.pop_back();
        const FileNode& node = *pending.node;
        const std::filesystem::path path =
            node.path.empty() ? pending.path / node.name : node.path;
        if (node.isDirectory() && &node != &root) {
            heap.push(DirectoryAggregate{path, node.name, node.size, node.allocatedSize,
                                         node.fileCount});
            if (heap.size() > limit) {
                heap.pop();
            }
        }
        for (const FileNode& child : node.children) {
            stack.push_back(Pending{&child, path});
        }
    }
    result.reserve(heap.size());
    while (!heap.empty()) {
        result.push_back(heap.top());
        heap.pop();
    }
    std::sort(result.begin(), result.end(),
              [](const DirectoryAggregate& left, const DirectoryAggregate& right) {
                  if (left.allocatedSize != right.allocatedSize) {
                      return left.allocatedSize > right.allocatedSize;
                  }
                  return left.path < right.path;
              });
    return result;
}

std::vector<LargeFileEntry> largeFiles(const ScanResult& result,
                                       const ScanExportOptions& options) {
    LargeFileOptions fileOptions;
    fileOptions.maxResults = options.largeFiles;
    fileOptions.minSize = options.largeFileMinSize;
    fileOptions.categories = options.categories;
    fileOptions.includeZeroSize = false;
    return findLargestFiles(result.tree, fileOptions);
}

void writeCoverageJson(std::ostringstream& out, const ScanCoverage& coverage,
                       std::string_view indent) {
    out << indent << "\"coverage\": {\n";
    out << indent << "  \"permissionDenied\": " << coverage.permissionDenied << ",\n";
    out << indent << "  \"readErrors\": " << coverage.readErrors << ",\n";
    out << indent << "  \"excluded\": " << coverage.excluded << ",\n";
    out << indent << "  \"linksAndMounts\": " << coverage.linksAndMounts << ",\n";
    out << indent << "  \"other\": " << coverage.other << ",\n";
    out << indent << "  \"omitted\": " << coverage.omitted() << "\n";
    out << indent << "},\n";
}

void writeCoverageMarkdown(std::ostringstream& out, const ScanCoverage& coverage) {
    out << "| Metric | Count |\n| --- | ---: |\n";
    out << "| Permission denied | " << coverage.permissionDenied << " |\n";
    out << "| Read errors | " << coverage.readErrors << " |\n";
    out << "| Excluded | " << coverage.excluded << " |\n";
    out << "| Links / other mounts | " << coverage.linksAndMounts << " |\n";
    out << "| Other | " << coverage.other << " |\n";
    out << "| **Total omitted** | **" << coverage.omitted() << "** |\n";
}

}  // namespace

std::string scanToJson(const ScanResult& result, const ScanExportOptions& options) {
    const std::vector<DirectoryAggregate> directories =
        topDirectories(result.tree, options.topDirectories);
    const std::vector<LargeFileEntry> files = largeFiles(result, options);
    const std::uint64_t nodeCount = result.tree.nodeCount();
    const std::uint64_t directoryCount =
        nodeCount >= result.tree.fileCount ? nodeCount - result.tree.fileCount : 0;

    std::ostringstream out;
    out << "{\n";
    out << "  \"format\": \"rivadisk-scan\",\n";
    out << "  \"version\": 1,\n";
    out << "  \"generatedAt\": " << jsonString(isoUtcNow()) << ",\n";
    out << "  \"root\": " << jsonString(pathToUtf8(result.root)) << ",\n";
    out << "  \"ok\": " << (result.ok ? "true" : "false") << ",\n";
    out << "  \"cancelled\": " << (result.cancelled ? "true" : "false") << ",\n";
    out << "  \"truncated\": " << (result.truncated ? "true" : "false") << ",\n";
    out << "  \"elapsedMs\": " << result.elapsed.count() << ",\n";
    out << "  \"entriesVisited\": " << result.entriesVisited << ",\n";
    out << "  \"directoriesVisited\": " << result.directoriesVisited << ",\n";
    if (!result.error.empty()) {
        out << "  \"error\": {\"code\": " << jsonString(result.error.code)
            << ", \"message\": " << jsonString(result.error.message) << "},\n";
    }
    out << "  \"summary\": {\n";
    out << "    \"logicalBytes\": " << result.tree.size << ",\n";
    out << "    \"allocatedBytes\": " << result.tree.allocatedSize << ",\n";
    out << "    \"fileCount\": " << result.tree.fileCount << ",\n";
    out << "    \"directoryCount\": " << directoryCount << "\n";
    out << "  },\n";
    writeCoverageJson(out, result.coverage, "  ");
    out << "  \"topDirectories\": [";
    for (std::size_t i = 0; i < directories.size(); ++i) {
        const DirectoryAggregate& directory = directories[i];
        out << (i == 0 ? "\n" : ",\n");
        out << "    {\"path\": " << jsonString(pathToUtf8(directory.path))
            << ", \"name\": " << jsonString(directory.name)
            << ", \"logicalBytes\": " << directory.size
            << ", \"allocatedBytes\": " << directory.allocatedSize
            << ", \"fileCount\": " << directory.fileCount << "}";
    }
    out << (directories.empty() ? "],\n" : "\n  ],\n");
    out << "  \"largeFiles\": [";
    for (std::size_t i = 0; i < files.size(); ++i) {
        const LargeFileEntry& file = files[i];
        out << (i == 0 ? "\n" : ",\n");
        out << "    {\"path\": " << jsonString(pathToUtf8(file.path))
            << ", \"name\": " << jsonString(file.name)
            << ", \"category\": " << jsonString(fileCategoryName(file.category))
            << ", \"sizeBytes\": " << file.size
            << ", \"allocatedBytes\": " << file.allocatedSize
            << ", \"modifiedAtUnixNs\": " << file.modifiedAtUnixNs << "}";
    }
    out << (files.empty() ? "]\n" : "\n  ]\n");
    out << "}\n";
    return out.str();
}

std::string scanToMarkdown(const ScanResult& result, const ScanExportOptions& options) {
    const std::vector<DirectoryAggregate> directories =
        topDirectories(result.tree, options.topDirectories);
    const std::vector<LargeFileEntry> files = largeFiles(result, options);
    const std::uint64_t nodeCount = result.tree.nodeCount();
    const std::uint64_t directoryCount =
        nodeCount >= result.tree.fileCount ? nodeCount - result.tree.fileCount : 0;

    std::ostringstream out;
    out << "# RivaDisk scan report\n\n";
    out << "- **Root:** `" << markdownCell(pathToUtf8(result.root)) << "`\n";
    out << "- **Generated:** " << isoUtcNow() << "\n";
    out << "- **Status:** " << (result.ok ? "complete" : (result.cancelled ? "cancelled" : "failed"))
        << "\n";
    out << "- **Duration:** " << result.elapsed.count() << " ms\n";
    if (!result.error.empty()) {
        out << "- **Error:** `" << markdownCell(result.error.code) << "` — "
            << markdownCell(result.error.message) << "\n";
    }
    out << "\n## Summary\n\n";
    out << "| Metric | Value |\n| --- | ---: |\n";
    out << "| Logical size | " << formatByteCount(result.tree.size) << " |\n";
    out << "| Allocated size | " << formatByteCount(result.tree.allocatedSize) << " |\n";
    out << "| Files | " << result.tree.fileCount << " |\n";
    out << "| Directories | " << directoryCount << " |\n";
    out << "| Entries visited | " << result.entriesVisited << " |\n";
    out << "\n## Coverage\n\n";
    writeCoverageMarkdown(out, result.coverage);

    out << "\n## Largest directories\n\n";
    if (directories.empty()) {
        out << "_No directory data._\n";
    } else {
        out << "| # | Directory | Allocated | Logical | Files |\n";
        out << "| ---: | --- | ---: | ---: | ---: |\n";
        for (std::size_t i = 0; i < directories.size(); ++i) {
            const DirectoryAggregate& directory = directories[i];
            out << "| " << (i + 1) << " | `" << markdownCell(pathToUtf8(directory.path))
                << "` | " << formatByteCount(directory.allocatedSize) << " | "
                << formatByteCount(directory.size) << " | " << directory.fileCount << " |\n";
        }
    }

    out << "\n## Largest files\n\n";
    if (files.empty()) {
        out << "_No file data._\n";
    } else {
        out << "| # | File | Category | Size | Modified (UTC ns) |\n";
        out << "| ---: | --- | --- | ---: | ---: |\n";
        for (std::size_t i = 0; i < files.size(); ++i) {
            const LargeFileEntry& file = files[i];
            out << "| " << (i + 1) << " | `" << markdownCell(pathToUtf8(file.path)) << "` | "
                << fileCategoryName(file.category) << " | " << formatByteCount(file.size) << " | "
                << file.modifiedAtUnixNs << " |\n";
        }
    }
    out << "\n_Generated by RivaDisk (GPL-3.0-or-later)._\n";
    return out.str();
}

ScanExportResult exportScanJson(const ScanResult& result,
                                const std::filesystem::path& destination,
                                const ScanExportOptions& options) {
    const std::string content = scanToJson(result, options);
    std::ofstream out(destination, std::ios::binary | std::ios::trunc);
    if (!out) {
        return ScanExportResult{false, "cannot open " + pathToUtf8(destination) + " for writing"};
    }
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    if (!out) {
        return ScanExportResult{false, "write failed for " + pathToUtf8(destination)};
    }
    return ScanExportResult{true, {}};
}

ScanExportResult exportScanMarkdown(const ScanResult& result,
                                    const std::filesystem::path& destination,
                                    const ScanExportOptions& options) {
    const std::string content = scanToMarkdown(result, options);
    std::ofstream out(destination, std::ios::binary | std::ios::trunc);
    if (!out) {
        return ScanExportResult{false, "cannot open " + pathToUtf8(destination) + " for writing"};
    }
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
    if (!out) {
        return ScanExportResult{false, "write failed for " + pathToUtf8(destination)};
    }
    return ScanExportResult{true, {}};
}

}  // namespace rivadisk
