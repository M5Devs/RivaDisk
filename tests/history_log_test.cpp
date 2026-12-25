// RivaDisk - GPLv3 - see LICENSE
// History JSONL serialization, tolerant loading and append/clear lifecycle.

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "core/HistoryLog.hpp"

namespace {

int failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << '\n';
        ++failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

}  // namespace

int main() {
    using namespace rivadisk;

    const std::string serialized = historyEntryToJson(HistoryEntry{
        "2026-12-25T19:00:00Z", HistoryAction::Cleanup, "Clean \"cache\"", "line\nnext", "/tmp/a b",
        4096, 3, true, false});
    CHECK(serialized.find("\"action\":\"cleanup\"") != std::string::npos);
    CHECK(serialized.find("Clean \\\"cache\\\"") != std::string::npos);
    CHECK(serialized.find("line\\nnext") != std::string::npos);
    CHECK(serialized.find("\"bytes\":4096") != std::string::npos);

    const HistoryLoadResult parsed = historyFromJsonLines(serialized + "\n");
    CHECK(parsed.ok);
    CHECK(!parsed.malformedLines);
    CHECK(parsed.entries.size() == 1);
    if (!parsed.entries.empty()) {
        const HistoryEntry& entry = parsed.entries.front();
        CHECK(entry.action == HistoryAction::Cleanup);
        CHECK(entry.title == "Clean \"cache\"");
        CHECK(entry.detail == "line\nnext");
        CHECK(entry.path == std::filesystem::path("/tmp/a b"));
        CHECK(entry.bytes == 4096);
        CHECK(entry.files == 3);
        CHECK(entry.ok);
        CHECK(!entry.dryRun);
    }

    const std::string multiple = historyToJsonLines({
        HistoryEntry{"t1", HistoryAction::Scan, "Scan", "", "/", 1, 2, true, false},
        HistoryEntry{"t2", HistoryAction::Maintenance, "Maintenance", "", "/tmp", 0, 0, false, true},
    });
    const HistoryLoadResult loaded = historyFromJsonLines(multiple);
    CHECK(loaded.ok);
    CHECK(loaded.entries.size() == 2);
    CHECK(historyActionName(HistoryAction::Maintenance) == "maintenance");

    const HistoryLoadResult tolerant =
        historyFromJsonLines("{\"action\":\"scan\",\"title\":\"ok\"}\nnot json\n");
    CHECK(tolerant.ok);
    CHECK(tolerant.malformedLines);
    CHECK(tolerant.entries.size() == 1);
    CHECK(tolerant.problems.size() == 1);

    const auto root = std::filesystem::temp_directory_path() /
                      ("rivadisk-history-" +
                       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code error;
    std::filesystem::create_directories(root, error);
    CHECK(!error);
    HistoryLog log(root / "nested" / "history.jsonl");
    CHECK(log.append(HistoryEntry{"", HistoryAction::Scan, "First scan", "ok", root, 10, 2, true,
                                  false}));
    CHECK(log.append(HistoryEntry{"", HistoryAction::Cleanup, "Trash run", "moved", root, 20, 1,
                                  true, false}));
    CHECK(log.entries().size() == 2);
    const HistoryLoadResult reloaded = log.load();
    CHECK(reloaded.ok);
    CHECK(reloaded.entries.size() == 2);
    CHECK(!reloaded.entries.front().timestamp.empty());
    CHECK(log.clear());
    CHECK(log.load().entries.empty());
    std::filesystem::remove_all(root, error);
    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "history_log: all checks passed\n";
    return 0;
}
