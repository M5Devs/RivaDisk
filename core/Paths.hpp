// RivaDisk - GPLv3 - see LICENSE

#pragma once

#include <filesystem>

namespace rivadisk {

/// Directory holding the declarative TOML rules. Baked in at configure time so
/// a source-tree run finds rules/ without an install step.
[[nodiscard]] std::filesystem::path rulesDirectory();

/// Per-user location for scan history and caches (used from M6).
[[nodiscard]] std::filesystem::path applicationDataDirectory();

}  // namespace rivadisk
