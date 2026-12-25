// RivaDisk - GPLv3 - see LICENSE
// Linux app inventory, leftover scan and XDG autostart toggle.

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "platform/unix/linux/LinuxAppManager.hpp"
#include "platform/unix/linux/LinuxStartupManager.hpp"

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
                      ("rivadisk-linux-services-" +
                       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code error;
    std::filesystem::create_directories(root / "data/applications", error);
    std::filesystem::create_directories(root / "config/autostart", error);
    CHECK(!error);

    setenv("HOME", root.string().c_str(), 1);
    setenv("XDG_DATA_HOME", (root / "data").string().c_str(), 1);
    setenv("XDG_DATA_DIRS", (root / "data").string().c_str(), 1);
    setenv("XDG_CONFIG_HOME", (root / "config").string().c_str(), 1);

    writeFile(root / "data/applications/org.example.Riva.desktop",
              "[Desktop Entry]\nType=Application\nName=Riva Test App\n"
              "Exec=/usr/bin/riva-test --flag %U\nVersion=1.2\nComment=Test app\n");
    writeFile(root / "config/autostart/riva.desktop",
              "[Desktop Entry]\nType=Application\nName=Riva Autostart\n"
              "Exec=/usr/bin/riva-autostart\n");
    writeFile(root / ".cache/org.example.Riva/cache.bin", std::string(1024, 'c'));

    linux::LinuxAppManager apps;
    const AppInventoryResult inventory = apps.listApplications();
    CHECK(inventory.ok);
    bool foundApp = false;
    for (const auto& app : inventory.apps) {
        if (app.id == "org.example.Riva") {
            foundApp = true;
            CHECK(app.name == "Riva Test App");
            CHECK(app.version == "1.2");
            CHECK(app.source == AppSource::Desktop);
        }
    }
    CHECK(foundApp);

    std::vector<InstalledApp> selected;
    for (const auto& app : inventory.apps) {
        if (app.id == "org.example.Riva") selected.push_back(app);
    }
    const AppLeftoverScanResult leftovers = apps.scanLeftovers(selected);
    CHECK(leftovers.ok);
    CHECK(leftovers.leftovers.size() == 1);
    if (!leftovers.leftovers.empty()) {
        CHECK(leftovers.leftovers.front().kind == AppLeftoverKind::Cache);
        CHECK(leftovers.leftovers.front().bytes == 1024);
    }

    linux::LinuxStartupManager startup;
    const StartupListResult before = startup.listEntries();
    CHECK(before.ok);
    bool foundStartup = false;
    StartupEntry entry;
    for (const auto& candidate : before.entries) {
        if (candidate.name == "Riva Autostart") {
            foundStartup = true;
            entry = candidate;
            CHECK(candidate.enabled);
            CHECK(candidate.canToggle);
        }
    }
    CHECK(foundStartup);
    CHECK(!entry.sourcePath.empty());
    const StartupActionResult disabled = startup.setEnabled(entry, false);
    CHECK(disabled.ok);
    const StartupListResult afterDisabled = startup.listEntries();
    for (const auto& candidate : afterDisabled.entries) {
        if (candidate.name == "Riva Autostart") CHECK(!candidate.enabled);
    }
    const StartupActionResult enabled = startup.setEnabled(entry, true);
    CHECK(enabled.ok);
    const StartupListResult afterEnabled = startup.listEntries();
    for (const auto& candidate : afterEnabled.entries) {
        if (candidate.name == "Riva Autostart") CHECK(candidate.enabled);
    }

    std::filesystem::remove_all(root, error);
    if (g_failures != 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "linux_services: all checks passed\n";
    return 0;
}
