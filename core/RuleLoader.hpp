// RivaDisk - GPLv3 - see LICENSE
// Qt-free loader for MangoDisk-compatible Schema v3 cleanup rules and
// Schema v1 project-artifact rules. Invalid documents are reported in
// RuleCatalog::issues instead of being silently dropped.

#pragma once

#include <filesystem>
#include <string>
#include <string_view>

#include "core/CleanupTypes.hpp"

namespace rivadisk {

class RuleLoader {
public:
    /// Recursively loads every .toml below `directory`. When `platform` is not
    /// empty, only rules for that platform (and matching project artifacts)
    /// are returned; malformed documents are reported for all platforms.
    [[nodiscard]] static RuleCatalog loadDirectory(const std::filesystem::path& directory,
                                                   std::string_view platform = {});

    /// Parses one document. Primarily exposed for tests and packaged rule
    /// updates; `sourceName` only labels issues.
    [[nodiscard]] static RuleCatalog parseDocument(std::string_view sourceName,
                                                   std::string_view content,
                                                   std::string_view platform = {});

    /// Default rules directory baked in by CMake (RIVADISK_RULES_DIR).
    [[nodiscard]] static std::filesystem::path defaultRulesDirectory();
};

}  // namespace rivadisk
