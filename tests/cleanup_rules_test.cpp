// RivaDisk - GPLv3 - see LICENSE

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "core/CleanupSafety.hpp"
#include "core/RuleEvaluator.hpp"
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

std::filesystem::path makeFixture() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root = std::filesystem::temp_directory_path() /
                      ("rivadisk-m4-rules-" + std::to_string(stamp));
    std::filesystem::create_directories(root / "nested" / "deeper");
    {
        std::ofstream(root / "cache.tmp", std::ios::binary) << "1234567890";
        std::ofstream(root / "keep.db", std::ios::binary) << "database";
        std::ofstream(root / "nested" / "nested.tmp", std::ios::binary) << "abcd";
        std::ofstream(root / "nested" / "deeper" / "deep.log", std::ios::binary) << "log";
    }
    return root;
}

}  // namespace

int main() {
    using namespace rivadisk;

    const RuleCatalog catalog = RuleLoader::loadDirectory(RuleLoader::defaultRulesDirectory());
    check(catalog.issues.empty(), "all imported rules load without issues");
    check(catalog.rules.size() == 260, "260 Schema v3 cleanup rules imported");
    check(catalog.projectArtifacts.size() == 31, "31 project-artifact rules imported");
    for (const CleanupRule& rule : catalog.rules) {
        check(rule.schemaVersion == 3, "cleanup rule schema is v3");
        check(!rule.id.empty() && !rule.roots.empty(), "cleanup rule has id and roots");
        check(rule.verified, "imported cleanup rules are verified");
    }
    for (const ProjectArtifactRule& rule : catalog.projectArtifacts) {
        check(rule.schemaVersion == 1, "project artifact schema is v1");
        check(!rule.platforms.empty() && !rule.artifacts.empty(),
              "project artifact rule has platform and artifacts");
    }

    const RuleCatalog linuxCatalog = RuleLoader::loadDirectory(
        RuleLoader::defaultRulesDirectory(), "linux");
    check(!linuxCatalog.rules.empty(), "linux has cleanup rules");
    check(linuxCatalog.issues.empty(), "platform-filtered load has no issues");
    for (const CleanupRule& rule : linuxCatalog.rules) {
        check(rule.platform == "linux", "platform filter keeps only linux rules");
    }

    const auto malformed = RuleLoader::parseDocument("bad.toml",
                                                     "id = \"bad\"\nschema_version = 99\n");
    check(!malformed.issues.empty(), "malformed schema is reported");

    std::string unknownDocument = test::fixtureRule("${temp}/unknown");
    const std::size_t verification = unknownDocument.find("[verification]");
    unknownDocument.insert(verification, "unexpected_key = true\n");
    const auto unknownKey = RuleLoader::parseDocument("unknown.toml", unknownDocument);
    check(!unknownKey.issues.empty(), "unknown key is rejected");

#ifdef _WIN32
    check(cleanup::isProtectedPath("C:\\Windows"), "Windows system tree is protected");
    check(cleanup::isProtectedPath("C:\\Program Files"), "Program Files is protected");
    check(cleanup::isProtectedPath("C:\\Windows\\System32"), "System32 is protected");
    check(!cleanup::isProtectedPath("C:\\RivaDiskTemp"), "temporary directory is usable for matching cleanup");
#else
    check(cleanup::isProtectedPath("/"), "root is protected");
    check(cleanup::isProtectedPath("/usr/share"), "system tree is protected");
    check(cleanup::isProtectedPath("/System/Library"), "macOS system tree is protected");
    check(cleanup::isProtectedPath("/bin"), "bin is protected");
    check(!cleanup::isProtectedPath("/tmp"), "temporary directory is usable for matching cleanup");
#endif

    const auto fixture = makeFixture();
    test::TestSystemUtils systemUtils(fixture / "home", fixture);
    test::TestTrash trash;
    RuleEvaluator evaluator(systemUtils);

    const std::string document = test::fixtureRule(
        "${temp}", "{ kind = \"extensionIn\", values = [\"tmp\"] }");
    const RuleCatalog parsed = RuleLoader::parseDocument("fixture.toml", document);
    check(parsed.issues.empty(), "fixture rule parses");
    check(parsed.rules.size() == 1, "fixture rule count");
    if (parsed.rules.empty()) {
        std::filesystem::remove_all(fixture);
        return 1;
    }
    const CleanupRule& rule = parsed.rules.front();
    check(evaluator.isApplicable(rule), "fixture applicability is true");
    const auto roots = evaluator.resolveRoots(rule);
    check(roots.size() == 1, "one resolved root");
    if (!roots.empty()) {
        std::vector<std::string> problems;
        const CleanupItem item = evaluator.measureRoot(rule, roots.front(), problems);
        check(problems.empty(), "measurement has no safety problems");
        check(item.fileCount == 2, "matcher selected two .tmp files");
        check(item.bytes == 14, "matcher measured exact bytes");
    }

    const CleanupMatcher nameGlob{
        CleanupMatcherKind::NameGlob, {"*.tmp"}, 0, 0, 0, {}};
    std::error_code error;
    const auto status = std::filesystem::symlink_status(fixture / "cache.tmp", error);
    check(!error, "fixture status readable");
    check(RuleEvaluator::matcherMatches(nameGlob, fixture, fixture / "cache.tmp", status),
          "name glob matches");
    check(!RuleEvaluator::matcherMatches(nameGlob, fixture, fixture / "keep.db", status),
          "name glob rejects");

    const CleanupMatcher depth{CleanupMatcherKind::MaxDepth, {}, 0, 0, 1, {}};
    check(RuleEvaluator::matcherMatches(depth, fixture, fixture / "cache.tmp", status),
          "max depth accepts direct child");
    check(!RuleEvaluator::matcherMatches(depth, fixture, fixture / "nested" / "nested.tmp", status),
          "max depth rejects grandchild");

    std::error_code ec;
    std::filesystem::create_symlink(fixture, fixture / "link", ec);
    if (!ec) {
        const auto linkRule = RuleLoader::parseDocument(
            "link.toml", test::fixtureRule("${temp}/link", "{ kind = \"all\" }"));
        if (!linkRule.rules.empty()) {
            const auto linkRoots = evaluator.resolveRoots(linkRule.rules.front());
            check(linkRoots.empty(), "symlinked root is never resolved");
        }
    }

    std::filesystem::remove_all(fixture, ec);
    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "cleanup_rules: all checks passed\n";
    return 0;
}
