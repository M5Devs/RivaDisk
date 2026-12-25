// RivaDisk - GPLv3 - see LICENSE

#include "core/Formatting.hpp"

#include <array>
#include <cmath>
#include <cstdio>

namespace rivadisk {
namespace {

constexpr std::array<std::string_view, 7> kUnits{"B", "KiB", "MiB", "GiB", "TiB", "PiB", "EiB"};

}  // namespace

std::string formatByteCount(ByteCount bytes, int precision) {
    double value = static_cast<double>(bytes);
    std::size_t unit = 0;
    while (value >= 1024.0 && unit + 1 < kUnits.size()) {
        value /= 1024.0;
        ++unit;
    }

    char buffer[64] = {};
    const int decimals = unit == 0 ? 0 : (precision < 0 ? 0 : precision);
    std::snprintf(buffer, sizeof(buffer), "%.*f %.*s", decimals, value,
                  static_cast<int>(kUnits[unit].size()), kUnits[unit].data());
    return std::string(buffer);
}

std::string formatPercent(ByteCount part, ByteCount total, int precision) {
    if (total == 0) {
        return "-";
    }
    const double ratio = 100.0 * static_cast<double>(part) / static_cast<double>(total);
    char buffer[32] = {};
    std::snprintf(buffer, sizeof(buffer), "%.*f%%", precision < 0 ? 0 : precision, ratio);
    return std::string(buffer);
}

std::string_view fileKindName(FileKind kind) noexcept {
    switch (kind) {
        case FileKind::Directory:
            return "directory";
        case FileKind::RegularFile:
            return "file";
        case FileKind::Symlink:
            return "symlink";
        case FileKind::Special:
            return "special";
    }
    return "unknown";
}

std::string_view scanPhaseName(ScanPhase phase) noexcept {
    switch (phase) {
        case ScanPhase::Idle:
            return "idle";
        case ScanPhase::Enumerating:
            return "enumerating";
        case ScanPhase::Hashing:
            return "hashing";
        case ScanPhase::Aggregating:
            return "aggregating";
        case ScanPhase::Finished:
            return "finished";
        case ScanPhase::Failed:
            return "failed";
        case ScanPhase::Cancelled:
            return "cancelled";
    }
    return "unknown";
}

}  // namespace rivadisk
