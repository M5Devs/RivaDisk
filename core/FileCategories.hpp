// RivaDisk - GPLv3 - see LICENSE
// File categories shared by the large-file table, treemap/sunburst colors and
// exporters. Pure C++ so the classification is identical everywhere.

#pragma once

#include <cstdint>
#include <string_view>

namespace rivadisk {

enum class FileCategory : std::uint8_t {
    Archive,
    Video,
    DiskImage,
    AiModel,
    Executable,
    Other,
};

using FileCategoryMask = std::uint32_t;

constexpr FileCategoryMask fileCategoryMask(FileCategory category) noexcept {
    return 1U << static_cast<unsigned>(category);
}

inline constexpr FileCategoryMask kAllFileCategories =
    (1U << 6U) - 1U;

[[nodiscard]] std::string_view fileCategoryName(FileCategory category) noexcept;

/// Extension-based classification of a file name (case-insensitive). The name
/// may be a full path; only the final component is inspected.
[[nodiscard]] FileCategory classifyFile(std::string_view fileName) noexcept;

}  // namespace rivadisk
