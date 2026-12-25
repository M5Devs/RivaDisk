// RivaDisk - GPLv3 - see LICENSE

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "core/ProjectArtifactScanner.hpp"
#include "core/RuleLoader.hpp"

namespace {

int g_failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << '\n';
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void writeFile(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    stream << text;
}

}  // namespace

int main() {
    using namespace rivadisk;
    const auto root = std::filesystem::temp_directory_path() /
                      ("rivadisk-projects-" +
                       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code error;
    std::filesystem::create_directories(root, error);
    CHECK(!error);

    writeFile(root / "node/package.json", "{}");
    writeFile(root / "node/node_modules/pkg/index.js", "module.exports = 1;");
    writeFile(root / "rust/Cargo.toml", "[package]");
    writeFile(root / "rust/target/debug/cache.bin", std::string(1024, 'r'));
    writeFile(root / "python/pyproject.toml", "[project]");
    writeFile(root / "python/__pycache__/mod.pyc", std::string(512, 'p'));
    writeFile(root / "cmake/CMakeLists.txt", "project(x)");
    writeFile(root / "cmake/build/CMakeCache.txt", std::string(2048, 'c'));
    writeFile(root / "plain/readme.txt", "not a project");

    const RuleCatalog catalog = RuleLoader::loadDirectory(RuleLoader::defaultRulesDirectory());
    CHECK(catalog.issues.empty());
    CHECK(!catalog.projectArtifacts.empty());
    ProjectArtifactScanner scanner(catalog.projectArtifacts);
    ProjectScanOptions options;
    options.root = root;
    options.maxDepth = 6;
    const ProjectArtifactScanResult result = scanner.scan(options);
    CHECK(result.ok);
    CHECK(!result.cancelled);
    CHECK(result.projects.size() >= 4);
    CHECK(result.items.size() >= 4);
    CHECK(result.totalBytes > 0);

    bool foundNode = false;
    bool foundTarget = false;
    bool foundCache = false;
    bool foundBuild = false;
    for (const auto& item : result.items) {
        if (item.root.filename() == "node_modules") foundNode = true;
        if (item.root.filename() == "target") foundTarget = true;
        if (item.root.filename() == "__pycache__") foundCache = true;
        if (item.root.filename() == "build") foundBuild = true;
        CHECK(item.wholeRoot);
        CHECK(item.rule.action == CleanupAction::DeleteWholeRoot);
        CHECK(item.fileCount > 0);
    }
    CHECK(foundNode);
    CHECK(foundTarget);
    CHECK(foundCache);
    CHECK(foundBuild);

    std::filesystem::remove_all(root, error);
    if (g_failures != 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "project_artifact: all checks passed\n";
    return 0;
}
