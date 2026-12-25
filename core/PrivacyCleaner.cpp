// RivaDisk - GPLv3 - see LICENSE

#include "core/PrivacyCleaner.hpp"

#include <algorithm>
#include <filesystem>
#include <set>
#include <system_error>
#include <utility>
#include <vector>

#include "core/CleanupSafety.hpp"

namespace rivadisk {
namespace {

struct BrowserRoot {
    std::string browser;
    std::string family;
    std::filesystem::path root;
};

bool categoryEnabled(const PrivacyScanOptions& options, PrivacyCategory category) {
    return (options.categories & (1U << static_cast<unsigned>(category))) != 0;
}

void measurePath(const std::filesystem::path& path, ByteCount& bytes, std::uint64_t& files) {
    std::error_code error;
    const auto status = std::filesystem::symlink_status(path, error);
    if (error || std::filesystem::is_symlink(status)) return;
    if (std::filesystem::is_regular_file(status)) {
        const auto size = std::filesystem::file_size(path, error);
        if (!error) {
            bytes += size;
            ++files;
        }
        return;
    }
    if (!std::filesystem::is_directory(status)) return;
    std::vector<std::filesystem::path> stack{path};
    while (!stack.empty()) {
        const auto directory = std::move(stack.back());
        stack.pop_back();
        std::error_code iteratorError;
        for (std::filesystem::directory_iterator iterator(
                 directory, std::filesystem::directory_options::skip_permission_denied,
                 iteratorError),
             end;
             iterator != end; iterator.increment(iteratorError)) {
            if (iteratorError) break;
            std::error_code statusError;
            const auto child = iterator->symlink_status(statusError);
            if (statusError || std::filesystem::is_symlink(child)) continue;
            if (std::filesystem::is_directory(child)) {
                stack.push_back(iterator->path());
            } else if (std::filesystem::is_regular_file(child)) {
                std::error_code sizeError;
                const auto size = std::filesystem::file_size(iterator->path(), sizeError);
                if (!sizeError) {
                    bytes += size;
                    ++files;
                }
            }
        }
    }
}

}  // namespace

PrivacyCleaner::PrivacyCleaner(const ISystemUtils& systemUtils, ITrashService& trash,
                               std::string platform)
    : m_systemUtils(systemUtils), m_trash(trash), m_platform(std::move(platform)) {}

std::string_view PrivacyCleaner::backendName() const noexcept {
    return "privacy/known-browser-profiles";
}

void PrivacyCleaner::requestCancel() {
    m_cancelled.store(true, std::memory_order_relaxed);
}

PrivacyScanResult PrivacyCleaner::scan(const PrivacyScanOptions& options,
                                       const ProgressCallback& progress) {
    m_cancelled.store(false, std::memory_order_relaxed);
    PrivacyScanResult result;
    const auto home = m_systemUtils.homeDirectory();
    std::vector<BrowserRoot> roots;
    std::vector<std::filesystem::path> recentRoots;

    if (m_platform == "windows") {
        const auto local = m_systemUtils.resolvePathTemplate("${local_app_data}");
        const auto roaming = m_systemUtils.resolvePathTemplate("${roaming_app_data}");
        roots.push_back({"Google Chrome", "chromium", local / "Google/Chrome/User Data"});
        roots.push_back({"Chromium", "chromium", local / "Chromium/User Data"});
        roots.push_back({"Microsoft Edge", "chromium", local / "Microsoft/Edge/User Data"});
        roots.push_back({"Brave", "chromium", local / "BraveSoftware/Brave-Browser/User Data"});
        roots.push_back({"Vivaldi", "chromium", local / "Vivaldi/User Data"});
        roots.push_back({"Firefox", "firefox", roaming / "Mozilla/Firefox/Profiles"});
        recentRoots.push_back(roaming / "Microsoft/Windows/Recent");
    } else if (m_platform == "macos") {
        const auto support = home / "Library/Application Support";
        roots.push_back({"Google Chrome", "chromium", support / "Google/Chrome"});
        roots.push_back({"Chromium", "chromium", support / "Chromium"});
        roots.push_back({"Microsoft Edge", "chromium", support / "Microsoft Edge"});
        roots.push_back({"Brave", "chromium", support / "BraveSoftware/Brave-Browser"});
        roots.push_back({"Vivaldi", "chromium", support / "Vivaldi"});
        roots.push_back({"Firefox", "firefox", support / "Firefox/Profiles"});
        recentRoots.push_back(support / "com.apple.sharedfilelist");
    } else {
        const auto config = m_systemUtils.resolvePathTemplate("${user_config}");
        const auto base = config.empty() ? home / ".config" : config;
        const auto cache = m_systemUtils.resolvePathTemplate("${user_cache}");
        const auto cacheBase = cache.empty() ? home / ".cache" : cache;
        const auto data = m_systemUtils.resolvePathTemplate("${user_data}");
        const auto dataBase = data.empty() ? home / ".local/share" : data;
        roots.push_back({"Google Chrome", "chromium", base / "google-chrome"});
        roots.push_back({"Chromium", "chromium", base / "chromium"});
        roots.push_back({"Microsoft Edge", "chromium", base / "microsoft-edge"});
        roots.push_back({"Brave", "chromium", base / "BraveSoftware/Brave-Browser"});
        roots.push_back({"Vivaldi", "chromium", base / "vivaldi"});
        roots.push_back({"Firefox", "firefox", home / ".mozilla/firefox"});
        roots.push_back({"Google Chrome", "chromium-cache", cacheBase / "google-chrome"});
        roots.push_back({"Chromium", "chromium-cache", cacheBase / "chromium"});
        roots.push_back({"Microsoft Edge", "chromium-cache", cacheBase / "microsoft-edge"});
        roots.push_back({"Brave", "chromium-cache", cacheBase / "BraveSoftware/Brave-Browser"});
        roots.push_back({"Vivaldi", "chromium-cache", cacheBase / "vivaldi"});
        roots.push_back({"Firefox", "firefox-cache", cacheBase / "mozilla/firefox"});
        recentRoots.push_back(dataBase / "recently-used.xbel");
    }

    std::set<std::filesystem::path> seen;
    auto addItem = [&](PrivacyCategory category, const std::string& browser,
                       const std::filesystem::path& path, bool requiresClosed,
                       CleanupRisk risk) {
        if (!categoryEnabled(options, category)) return;
        std::error_code error;
        if (path.empty() || cleanup::isSymlinkOrUnknown(path)) return;
        if (cleanup::isProtectedPath(path)) return;
        if (!seen.insert(cleanup::lexicalAbsolute(path)).second) return;
        ByteCount bytes = 0;
        std::uint64_t files = 0;
        measurePath(path, bytes, files);
        if (files == 0) return;
        PrivacyItem item;
        item.category = category;
        item.browser = browser;
        item.path = path;
        item.bytes = bytes;
        item.fileCount = files;
        item.selected = category == PrivacyCategory::BrowserCache ||
                        category == PrivacyCategory::RecentFiles;
        item.requiresBrowserClosed = requiresClosed;
        item.risk = risk;
        result.totalBytes += bytes;
        result.totalFiles += files;
        result.items.push_back(std::move(item));
        if (progress) {
            ScanProgress event;
            event.phase = ScanPhase::Enumerating;
            event.currentPath = path;
            event.entriesVisited = result.items.size();
            event.bytesDiscovered = result.totalBytes;
            progress(event);
        }
    };

    for (const auto& browser : roots) {
        if (m_cancelled.load(std::memory_order_relaxed)) break;
        std::error_code error;
        if (!std::filesystem::is_directory(browser.root, error)) continue;
        std::vector<std::filesystem::path> profiles;
        if (browser.family == "firefox" || browser.family == "firefox-cache") {
            for (std::filesystem::directory_iterator iterator(
                     browser.root, std::filesystem::directory_options::skip_permission_denied,
                     error),
                 end;
                 iterator != end; iterator.increment(error)) {
                if (iterator->is_directory(error)) profiles.push_back(iterator->path());
            }
        } else {
            for (std::filesystem::directory_iterator iterator(
                     browser.root, std::filesystem::directory_options::skip_permission_denied,
                     error),
                 end;
                 iterator != end; iterator.increment(error)) {
                const std::string name = iterator->path().filename().string();
                if (iterator->is_directory(error) &&
                    (name == "Default" || name.rfind("Profile ", 0) == 0)) {
                    profiles.push_back(iterator->path());
                }
            }
        }
        for (const auto& profile : profiles) {
            if (browser.family == "firefox-cache") {
                addItem(PrivacyCategory::BrowserCache, browser.browser, profile / "cache2", true,
                        CleanupRisk::Safe);
            } else if (browser.family == "chromium-cache") {
                addItem(PrivacyCategory::BrowserCache, browser.browser, profile / "Cache", true,
                        CleanupRisk::Safe);
                addItem(PrivacyCategory::BrowserCache, browser.browser, profile / "Code Cache", true,
                        CleanupRisk::Safe);
                addItem(PrivacyCategory::BrowserCache, browser.browser, profile / "GPUCache", true,
                        CleanupRisk::Safe);
            } else if (browser.family == "firefox") {
                addItem(PrivacyCategory::BrowserCache, browser.browser, profile / "cache2", true,
                        CleanupRisk::Safe);
                addItem(PrivacyCategory::BrowserHistory, browser.browser, profile / "places.sqlite",
                        true, CleanupRisk::Recoverable);
                addItem(PrivacyCategory::Cookies, browser.browser, profile / "cookies.sqlite", true,
                        CleanupRisk::HighImpact);
            } else {
                addItem(PrivacyCategory::BrowserCache, browser.browser, profile / "Cache", true,
                        CleanupRisk::Safe);
                addItem(PrivacyCategory::BrowserCache, browser.browser, profile / "Code Cache", true,
                        CleanupRisk::Safe);
                addItem(PrivacyCategory::BrowserCache, browser.browser, profile / "GPUCache", true,
                        CleanupRisk::Safe);
                addItem(PrivacyCategory::BrowserHistory, browser.browser, profile / "History", true,
                        CleanupRisk::Recoverable);
                addItem(PrivacyCategory::Cookies, browser.browser, profile / "Cookies", true,
                        CleanupRisk::HighImpact);
                addItem(PrivacyCategory::Cookies, browser.browser, profile / "Network/Cookies", true,
                        CleanupRisk::HighImpact);
            }
        }
    }
    for (const auto& recent : recentRoots) {
        addItem(PrivacyCategory::RecentFiles, "System", recent, false, CleanupRisk::Safe);
    }

    result.ok = true;
    result.cancelled = m_cancelled.load(std::memory_order_relaxed);
    if (progress) {
        ScanProgress event;
        event.phase = result.cancelled ? ScanPhase::Cancelled : ScanPhase::Finished;
        event.bytesDiscovered = result.totalBytes;
        event.entriesVisited = result.items.size();
        progress(event);
    }
    return result;
}

PrivacyCleanResult PrivacyCleaner::clean(const std::vector<PrivacyItem>& items, bool permanent,
                                         bool dryRun) {
    PrivacyCleanResult result;
    result.dryRun = dryRun;
    for (const auto& item : items) {
        if (m_cancelled.load(std::memory_order_relaxed)) break;
        std::error_code error;
        if (cleanup::isSymlinkOrUnknown(item.path) || cleanup::isProtectedPath(item.path)) {
            result.failures.push_back(CleanupFailure{item.path, "safety", "protected or symlink"});
            continue;
        }
        if (dryRun) {
            result.releasedBytes += item.bytes;
            ++result.removedItems;
            continue;
        }
        if (permanent) {
            std::uintmax_t removed = 0;
            if (std::filesystem::is_directory(item.path, error)) {
                removed = std::filesystem::remove_all(item.path, error);
            } else if (std::filesystem::remove(item.path, error)) {
                removed = 1;
            }
            if (error) {
                result.failures.push_back(CleanupFailure{item.path, "delete", error.message()});
            } else if (removed > 0) {
                result.releasedBytes += item.bytes;
                ++result.removedItems;
            }
        } else {
            std::string trashError;
            if (!m_trash.moveToTrash(item.path, &trashError)) {
                result.failures.push_back(CleanupFailure{item.path, "trash", trashError});
            } else {
                result.releasedBytes += item.bytes;
                ++result.removedItems;
            }
        }
    }
    result.ok = result.failures.empty();
    if (!result.ok) result.error = ScanError{"E_PRIVACY_CLEAN", "some privacy items could not be removed"};
    return result;
}

}  // namespace rivadisk
