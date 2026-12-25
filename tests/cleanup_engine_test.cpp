// RivaDisk - GPLv3 - see LICENSE
// Real core engine tests: matching, dry run, trash-first execution, permanent
// deletion, no-trash refusal, whole-root safety and post-verification.

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "core/CleanupEngine.hpp"
#include "core/RuleLoader.hpp"
#include "cleanup_test_support.hpp"

namespace {

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

std::filesystem::path makeRoot(const std::string& name) {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root = std::filesystem::temp_directory_path() /
                      ("rivadisk-m4-engine-" + name + "-" + std::to_string(stamp));
    std::filesystem::create_directories(root / "nested");
    {
        std::ofstream(root / "cache.tmp", std::ios::binary) << "1234567890";
        std::ofstream(root / "nested" / "small.tmp", std::ios::binary) << "1234";
        std::ofstream(root / "keep.db", std::ios::binary) << "db";
    }
    return root;
}

}  // namespace

int main() {
    using namespace rivadisk;

    const auto root = makeRoot("root");
    test::TestSystemUtils utils(root / "home", std::filesystem::temp_directory_path());
    test::TestTrash trash;
    CleanupEngine engine(utils, trash, RuleLoader::defaultRulesDirectory(), "linux");

    const auto parsed = RuleLoader::parseDocument(
        "engine.toml", test::fixtureRule("${temp}/" + root.filename().string(),
                                        "{ kind = \"extensionIn\", values = [\"tmp\"] }"));
    check(parsed.issues.empty(), "engine fixture parses");
    check(parsed.rules.size() == 1, "engine fixture rule");
    if (parsed.rules.empty()) {
        std::filesystem::remove_all(root);
        return 1;
    }
    const CleanupRule rule = parsed.rules.front();

    const CleanupScanResult scan = engine.scanRules({rule});
    check(scan.ok, "scan ok");
    check(scan.items.size() == 1, "scan item count");
    if (!scan.items.empty()) {
        check(scan.items.front().fileCount == 2, "scan matched two files");
        check(scan.items.front().bytes == 14, "scan bytes");
    }

    CleanupRequest request;
    request.items = scan.items;
    request.dryRun = true;
    const CleanupOutcome dry = engine.executeCleanup(request);
    check(dry.ok && dry.dryRun, "dry run ok");
    check(dry.releasedBytes == 14, "dry run reports bytes");
    check(std::filesystem::exists(root / "cache.tmp"), "dry run changes nothing");

    request.dryRun = false;
    request.permanent = false;
    const CleanupOutcome trashed = engine.executeCleanup(request);
    check(trashed.ok, "trash execution ok");
    check(trashed.verified, "trash execution verified");
    check(!std::filesystem::exists(root / "cache.tmp"), "trashed file is gone");
    check(trash.moved.size() == 2, "both files moved to trash");
    check(std::filesystem::exists(root / "keep.db"), "non-matching file remains");

    const auto secondRoot = makeRoot("permanent");
    const auto permanentParsed = RuleLoader::parseDocument(
        "permanent.toml",
        test::fixtureRule("${temp}/" + secondRoot.filename().string(),
                          "{ kind = \"extensionIn\", values = [\"tmp\"] }"));
    test::TestTrash permanentTrash;
    CleanupEngine permanentEngine(utils, permanentTrash, RuleLoader::defaultRulesDirectory(),
                                  "linux");
    const CleanupScanResult permanentScan = permanentEngine.scanRules({permanentParsed.rules.front()});
    CleanupRequest permanentRequest;
    permanentRequest.items = permanentScan.items;
    permanentRequest.dryRun = false;
    permanentRequest.permanent = true;
    const CleanupOutcome permanent = permanentEngine.executeCleanup(permanentRequest);
    check(permanent.ok && permanent.verified, "permanent execution verified");
    check(permanentTrash.moved.empty(), "permanent path does not use trash");
    check(!std::filesystem::exists(secondRoot / "cache.tmp"), "permanent delete removed file");

    const auto blockedRoot = makeRoot("blocked");
    const auto blockedParsed = RuleLoader::parseDocument(
        "blocked.toml", test::fixtureRule("${temp}/" + blockedRoot.filename().string(),
                                          "{ kind = \"extensionIn\", values = [\"tmp\"] }"));
    test::TestTrash unavailable(false);
    CleanupEngine blockedEngine(utils, unavailable, RuleLoader::defaultRulesDirectory(), "linux");
    const CleanupScanResult blockedScan = blockedEngine.scanRules({blockedParsed.rules.front()});
    CleanupRequest blockedRequest;
    blockedRequest.items = blockedScan.items;
    blockedRequest.dryRun = false;
    blockedRequest.permanent = false;
    const CleanupOutcome blocked = blockedEngine.executeCleanup(blockedRequest);
    check(!blocked.ok, "no-trash execution refuses");
    check(blocked.error.code == "E_TRASH_UNAVAILABLE", "no-trash error code");
    check(std::filesystem::exists(blockedRoot / "cache.tmp"), "no-trash leaves file untouched");

    const auto wholeRoot = makeRoot("whole");
    const auto wholeParsed = RuleLoader::parseDocument(
        "whole.toml", test::fixtureRule("${temp}/" + wholeRoot.filename().string(),
                                        "{ kind = \"all\" }", "deleteWholeRoot"));
    test::TestTrash wholeTrash;
    CleanupEngine wholeEngine(utils, wholeTrash, RuleLoader::defaultRulesDirectory(), "linux");
    const CleanupScanResult wholeScan = wholeEngine.scanRules({wholeParsed.rules.front()});
    check(wholeScan.items.size() == 1 && wholeScan.items.front().wholeRoot,
          "whole-root scan item");
    CleanupRequest wholeRequest;
    wholeRequest.items = wholeScan.items;
    wholeRequest.dryRun = false;
    wholeRequest.permanent = true;
    const CleanupOutcome whole = wholeEngine.executeCleanup(wholeRequest);
    check(whole.ok && whole.verified, "whole-root permanent execution verified");
    check(!std::filesystem::exists(wholeRoot), "whole root removed");

    std::filesystem::create_directories(root / "home");
    std::ofstream(root / "home" / "user-data.txt", std::ios::binary) << "do not delete";
    const auto protectedParsed = RuleLoader::parseDocument(
        "protected.toml", test::fixtureRule("${home}", "{ kind = \"all\" }",
                                            "deleteMatchingContents"));
    const CleanupScanResult protectedScan = engine.scanRules({protectedParsed.rules.front()});
    check(protectedScan.items.empty(), "home root is never offered");

    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::remove_all(secondRoot, ec);
    std::filesystem::remove_all(blockedRoot, ec);
    std::filesystem::remove_all(wholeRoot, ec);
    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "cleanup_engine: all checks passed\n";
    return 0;
}
