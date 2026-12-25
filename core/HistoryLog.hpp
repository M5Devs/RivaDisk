// RivaDisk - GPLv3 - see LICENSE
// Lightweight, append-only action history. One JSON object per line keeps the
// format stream-friendly and easy to inspect; the core stays Qt-free so the
// same log can be written by the GUI, a CLI or tests.

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "core/Types.hpp"

namespace rivadisk {

enum class HistoryAction : std::uint8_t {
    Scan,
    Cleanup,
    Maintenance,
};

struct HistoryEntry {
    std::string timestamp;
    HistoryAction action = HistoryAction::Scan;
    std::string title;
    std::string detail;
    std::filesystem::path path;
    ByteCount bytes = 0;
    std::uint64_t files = 0;
    bool ok = true;
    bool dryRun = false;
};

[[nodiscard]] std::string_view historyActionName(HistoryAction action);
[[nodiscard]] HistoryAction parseHistoryAction(std::string_view text, bool* ok = nullptr);

[[nodiscard]] std::string historyEntryToJson(const HistoryEntry& entry);
[[nodiscard]] std::string historyToJsonLines(const std::vector<HistoryEntry>& entries);

struct HistoryLoadResult {
    bool ok = false;
    bool malformedLines = false;
    std::string error;
    std::vector<HistoryEntry> entries;
    std::vector<std::string> problems;
};

[[nodiscard]] HistoryLoadResult historyFromJsonLines(std::string_view text);

/// File-backed history. Writes are append-only; loading tolerates malformed
/// lines and reports them instead of discarding the whole log.
class HistoryLog {
public:
    explicit HistoryLog(std::filesystem::path path = {});

    [[nodiscard]] const std::filesystem::path& path() const noexcept { return m_path; }
    [[nodiscard]] const std::vector<HistoryEntry>& entries() const noexcept { return m_entries; }

    [[nodiscard]] bool append(const HistoryEntry& entry, std::string* error = nullptr);
    [[nodiscard]] HistoryLoadResult load();
    [[nodiscard]] bool clear(std::string* error = nullptr);

private:
    std::filesystem::path m_path;
    std::vector<HistoryEntry> m_entries;
};

}  // namespace rivadisk
