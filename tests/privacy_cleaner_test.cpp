// RivaDisk - GPLv3 - see LICENSE
// Privacy profile discovery, category masks, dry-run and Trash-first cleanup.

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "core/PrivacyCleaner.hpp"
#include "platform/unix/linux/LinuxSystemUtils.hpp"

namespace {

int g_failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "FAIL line " << line << ": " << expression << '\n';
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void writeFile(const std::filesystem::path& path, std::size_t bytes) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    stream << std::string(bytes, 'p');
}

class FakeTrash final : public rivadisk::ITrashService {
public:
    [[nodiscard]] bool isAvailable() const noexcept override { return true; }
    bool moveToTrash(const std::filesystem::path& path, std::string* error) override {
        std::error_code status;
        if (!std::filesystem::exists(path, status)) {
            if (error != nullptr) *error = "missing";
            return false;
        }
        std::error_code removeError;
        std::filesystem::remove_all(path, removeError);
        if (removeError) {
            if (error != nullptr) *error = removeError.message();
            return false;
        }
        ++moved;
        return true;
    }
    int moved = 0;
};

}  // namespace

int main() {
    using namespace rivadisk;
    const auto root = std::filesystem::temp_directory_path() /
                      ("rivadisk-privacy-" +
                       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code error;
    std::filesystem::create_directories(root, error);
    CHECK(!error);

    setenv("HOME", root.string().c_str(), 1);
    setenv("XDG_CONFIG_HOME", (root / "config").string().c_str(), 1);
    setenv("XDG_CACHE_HOME", (root / "cache").string().c_str(), 1);

    const auto chrome = root / "config/google-chrome/Default";
    writeFile(chrome / "Cache/cache.bin", 512);
    writeFile(chrome / "History", 1024);
    writeFile(chrome / "Cookies", 2048);
    writeFile(chrome / "Network/Cookies", 2048);
    writeFile(root / "cache/google-chrome/Default/Cache/cache.bin", 256);
    const auto firefox = root / "config/mozilla/firefox/profile.default";
    writeFile(firefox / "places.sqlite", 4096);
    writeFile(firefox / "cookies.sqlite", 2048);
    writeFile(root / "cache/mozilla/firefox/profile.default/cache2/cache.bin", 128);
    writeFile(root / ".local/share/recently-used.xbel", 64);

    linux::LinuxSystemUtils utils;
    FakeTrash trash;
    PrivacyCleaner cleaner(utils, trash, "linux");
    PrivacyScanOptions options;
    options.categories = 0xffffffffU;
    const PrivacyScanResult result = cleaner.scan(options);
    CHECK(result.ok);
    CHECK(result.totalBytes > 0);
    bool cache = false;
    bool history = false;
    bool cookies = false;
    bool recent = false;
    bool needsClosed = false;
    std::vector<PrivacyItem> cacheItems;
    for (const auto& item : result.items) {
        if (item.category == PrivacyCategory::BrowserCache) {
            cache = true;
            cacheItems.push_back(item);
        }
        if (item.category == PrivacyCategory::BrowserHistory) history = true;
        if (item.category == PrivacyCategory::Cookies) cookies = true;
        if (item.category == PrivacyCategory::RecentFiles) recent = true;
        if (item.category == PrivacyCategory::Cookies) needsClosed = item.requiresBrowserClosed;
    }
    CHECK(cache);
    CHECK(history);
    CHECK(cookies);
    CHECK(recent);
    CHECK(needsClosed);
    CHECK(!cacheItems.empty());

    if (!cacheItems.empty()) {
        const PrivacyCleanResult dry = cleaner.clean({cacheItems.front()}, false, true);
        CHECK(dry.ok);
        CHECK(dry.removedItems == 1);
        CHECK(trash.moved == 0);
        CHECK(std::filesystem::exists(cacheItems.front().path));

        const PrivacyCleanResult moved = cleaner.clean({cacheItems.front()}, false, false);
        CHECK(moved.ok);
        CHECK(moved.removedItems == 1);
        CHECK(trash.moved == 1);
        CHECK(!std::filesystem::exists(cacheItems.front().path));
    }

    PrivacyScanOptions onlyRecent;
    onlyRecent.categories = 1U << static_cast<unsigned>(PrivacyCategory::RecentFiles);
    const PrivacyScanResult limited = cleaner.scan(onlyRecent);
    CHECK(limited.ok);
    for (const auto& item : limited.items) CHECK(item.category == PrivacyCategory::RecentFiles);

    std::filesystem::remove_all(root, error);
    if (g_failures != 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "privacy_cleaner: all checks passed\n";
    return 0;
}
