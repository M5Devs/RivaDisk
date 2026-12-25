// RivaDisk - GPLv3 - see LICENSE
// Scan report export shared by the GUI and a future headless CLI. The core
// stays Qt-free: callers pass a ScanResult and receive a string or a file.

#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

#include "core/FileCategories.hpp"
#include "core/IDiskScanner.hpp"

namespace rivadisk {

struct ScanExportOptions {
    std::size_t topDirectories = 20;
    std::size_t largeFiles = 100;
    ByteCount largeFileMinSize = 0;
    FileCategoryMask categories = kAllFileCategories;
};

struct ScanExportResult {
    bool ok = false;
    std::string error;
};

[[nodiscard]] std::string scanToJson(const ScanResult& result,
                                     const ScanExportOptions& options = {});
[[nodiscard]] std::string scanToMarkdown(const ScanResult& result,
                                         const ScanExportOptions& options = {});

[[nodiscard]] ScanExportResult exportScanJson(const ScanResult& result,
                                              const std::filesystem::path& destination,
                                              const ScanExportOptions& options = {});
[[nodiscard]] ScanExportResult exportScanMarkdown(const ScanResult& result,
                                                  const std::filesystem::path& destination,
                                                  const ScanExportOptions& options = {});

}  // namespace rivadisk
