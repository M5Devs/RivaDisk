// RivaDisk - GPLv3 - see LICENSE

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "core/CleanupTypes.hpp"
#include "core/Types.hpp"

namespace rivadisk {

enum class PrivacyCategory : std::uint8_t {
    BrowserCache,
    BrowserHistory,
    Cookies,
    RecentFiles,
};

struct PrivacyItem {
    PrivacyCategory category = PrivacyCategory::BrowserCache;
    std::string browser;
    std::filesystem::path path;
    ByteCount bytes = 0;
    std::uint64_t fileCount = 0;
    bool selected = false;
    bool requiresBrowserClosed = false;
    CleanupRisk risk = CleanupRisk::Safe;
    std::string note;
};

struct PrivacyScanOptions {
    std::uint32_t categories = 0xffffffffU;
};

struct PrivacyScanResult {
    bool ok = false;
    bool cancelled = false;
    ScanError error;
    std::vector<PrivacyItem> items;
    ByteCount totalBytes = 0;
    std::uint64_t totalFiles = 0;
    std::vector<std::string> problems;
};

struct PrivacyCleanResult {
    bool ok = false;
    bool dryRun = true;
    ScanError error;
    ByteCount releasedBytes = 0;
    std::uint64_t removedItems = 0;
    std::vector<CleanupFailure> failures;
};

}  // namespace rivadisk
