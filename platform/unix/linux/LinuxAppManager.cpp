// RivaDisk - GPLv3 - see LICENSE

#include "platform/unix/linux/LinuxAppManager.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <sstream>
#include <system_error>
#include <vector>

#include "core/CleanupSafety.hpp"
#include "platform/unix/linux/DesktopEntry.hpp"

namespace rivadisk::linux {
namespace {

std::vector<std::string> splitColon(const char* value) {
    std::vector<std::string> result;
    if (value == nullptr) return result;
    std::string text(value);
    std::stringstream stream(text);
    std::string item;
    while (std::getline(stream, item, ':')) {
        if (!item.empty()) result.push_back(item);
    }
    return result;
}

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

void measureTree(const std::filesystem::path& root, ByteCount& bytes, std::uint64_t& files) {
    std::vector<std::filesystem::path> stack{root};
    while (!stack.empty()) {
        const auto directory = std::move(stack.back());
        stack.pop_back();
        std::error_code error;
        for (std::filesystem::directory_iterator iterator(
                 directory, std::filesystem::directory_options::skip_permission_denied, error),
             end;
             iterator != end; iterator.increment(error)) {
            if (error) break;
            std::error_code statusError;
            const auto status = iterator->symlink_status(statusError);
            if (statusError || std::filesystem::is_symlink(status)) continue;
            if (std::filesystem::is_directory(status)) {
                stack.push_back(iterator->path());
            } else if (std::filesystem::is_regular_file(status)) {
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

std::string_view LinuxAppManager::backendName() const noexcept {
    return "linux/xdg-desktop-apps";
}

void LinuxAppManager::requestCancel() {
    m_cancelled.store(true, std::memory_order_relaxed);
}

AppInventoryResult LinuxAppManager::listApplications() {
    m_cancelled.store(false, std::memory_order_relaxed);
    AppInventoryResult result;
    const auto home = m_systemUtils.homeDirectory();
    const auto userData = m_systemUtils.resolvePathTemplate("${user_data}");
    std::vector<std::filesystem::path> directories;
    directories.push_back((userData.empty() ? home / ".local/share" : userData) / "applications");
    for (const auto& data : splitColon(std::getenv("XDG_DATA_DIRS"))) {
        directories.emplace_back(std::filesystem::path(data) / "applications");
    }
    directories.emplace_back("/usr/local/share/applications");
    directories.emplace_back("/usr/share/applications");
    directories.push_back(home / ".local/share/flatpak/exports/share/applications");
    directories.push_back("/var/lib/flatpak/exports/share/applications");

    std::set<std::string> seen;
    for (const auto& directory : directories) {
        std::error_code error;
        if (!std::filesystem::is_directory(directory, error)) continue;
        for (std::filesystem::recursive_directory_iterator iterator(
                 directory, std::filesystem::directory_options::skip_permission_denied, error),
             end;
             iterator != end; iterator.increment(error)) {
            if (m_cancelled.load(std::memory_order_relaxed)) break;
            if (error) break;
            if (!iterator->is_regular_file(error) || iterator->path().extension() != ".desktop") {
                continue;
            }
            const DesktopEntry entry = DesktopEntry::read(iterator->path());
            if (!entry.valid() || entry.get("Type", "Application") != "Application") continue;
            if (entry.boolean("NoDisplay", false)) continue;
            const std::string desktopId = iterator->path().stem().string();
            const std::string flatpak = entry.get("X-Flatpak");
            const std::string id = flatpak.empty() ? desktopId : flatpak;
            if (!seen.insert(id).second) continue;

            InstalledApp app;
            app.id = id;
            app.name = entry.get("Name", desktopId);
            app.version = entry.get("X-AppImage-Version", entry.get("Version"));
            app.description = entry.get("Comment");
            const std::string exec = entry.get("Exec");
            app.execPath = desktopExecutable(exec);
            const std::string icon = entry.get("Icon");
            app.iconPath = icon;
            if (!flatpak.empty() || iterator->path().string().find("flatpak") != std::string::npos) {
                app.source = AppSource::Flatpak;
            } else if (!entry.get("X-AppImage-Version").empty()) {
                app.source = AppSource::AppImage;
            } else {
                app.source = AppSource::Desktop;
            }
            result.apps.push_back(std::move(app));
        }
    }
    std::sort(result.apps.begin(), result.apps.end(), [](const auto& left, const auto& right) {
        return lower(left.name) < lower(right.name);
    });
    result.ok = true;
    return result;
}

AppLeftoverScanResult LinuxAppManager::scanLeftovers(const std::vector<InstalledApp>& apps,
                                                     const ProgressCallback& progress) {
    m_cancelled.store(false, std::memory_order_relaxed);
    AppLeftoverScanResult result;
    const auto home = m_systemUtils.homeDirectory();
    const auto cacheHome = m_systemUtils.resolvePathTemplate("${user_cache}");
    const auto configHome = m_systemUtils.resolvePathTemplate("${user_config}");
    const auto dataHome = m_systemUtils.resolvePathTemplate("${user_data}");
    const auto stateHome = m_systemUtils.resolvePathTemplate("${user_state}");
    struct Candidate {
        AppLeftoverKind kind;
        std::filesystem::path path;
    };
    std::set<std::filesystem::path> seen;
    for (const auto& app : apps) {
        if (m_cancelled.load(std::memory_order_relaxed)) break;
        if (app.id.empty() || app.id.find('/') != std::string::npos ||
            app.id.find('\\') != std::string::npos) {
            continue;
        }
        std::vector<Candidate> candidates{
            {AppLeftoverKind::Cache, (cacheHome.empty() ? home / ".cache" : cacheHome) / app.id},
            {AppLeftoverKind::Config, (configHome.empty() ? home / ".config" : configHome) / app.id},
            {AppLeftoverKind::Data, (dataHome.empty() ? home / ".local/share" : dataHome) / app.id},
            {AppLeftoverKind::State, (stateHome.empty() ? home / ".local/state" : stateHome) / app.id},
        };
        if (app.source == AppSource::Flatpak) {
            candidates.push_back({AppLeftoverKind::FlatpakData, home / ".var/app" / app.id});
        } else if (app.source == AppSource::Snap) {
            candidates.push_back({AppLeftoverKind::SnapData, home / "snap" / app.id});
        }
        for (const auto& candidate : candidates) {
            std::error_code error;
            if (cleanup::isSymlinkOrUnknown(candidate.path) ||
                cleanup::isProtectedPath(candidate.path) ||
                !std::filesystem::is_directory(candidate.path, error)) {
                continue;
            }
            const auto normalized = cleanup::lexicalAbsolute(candidate.path);
            if (!seen.insert(normalized).second) continue;
            ByteCount bytes = 0;
            std::uint64_t files = 0;
            measureTree(candidate.path, bytes, files);
            if (files == 0) continue;
            AppLeftover leftover;
            leftover.appId = app.id;
            leftover.appName = app.name;
            leftover.kind = candidate.kind;
            leftover.path = candidate.path;
            leftover.bytes = bytes;
            leftover.fileCount = files;
            leftover.selected = false;
            result.totalBytes += bytes;
            result.totalFiles += files;
            result.leftovers.push_back(std::move(leftover));
            if (progress) {
                ScanProgress event;
                event.phase = ScanPhase::Enumerating;
                event.currentPath = candidate.path;
                event.entriesVisited = result.leftovers.size();
                event.bytesDiscovered = result.totalBytes;
                progress(event);
            }
        }
    }
    std::sort(result.leftovers.begin(), result.leftovers.end(), [](const auto& left, const auto& right) {
        return left.bytes > right.bytes;
    });
    result.ok = true;
    result.cancelled = m_cancelled.load(std::memory_order_relaxed);
    return result;
}

}  // namespace rivadisk::linux
