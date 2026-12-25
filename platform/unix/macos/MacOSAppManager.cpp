// RivaDisk - GPLv3 - see LICENSE

#include "platform/unix/macos/MacOSAppManager.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <system_error>
#include <vector>

#include "core/CleanupSafety.hpp"

namespace rivadisk::macos {
namespace {

std::string plistString(const std::filesystem::path& plist, const std::string& key) {
    std::ifstream stream(plist);
    if (!stream) return {};
    std::stringstream buffer;
    buffer << stream.rdbuf();
    const std::string text = buffer.str();
    const std::string token = "<key>" + key + "</key>";
    const auto position = text.find(token);
    if (position == std::string::npos) return {};
    const auto start = text.find("<string>", position + token.size());
    if (start == std::string::npos) return {};
    const auto end = text.find("</string>", start);
    if (end == std::string::npos) return {};
    return text.substr(start + 8, end - start - 8);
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

std::string_view MacOSAppManager::backendName() const noexcept {
    return "macos/app-bundles";
}

void MacOSAppManager::requestCancel() {
    m_cancelled.store(true, std::memory_order_relaxed);
}

AppInventoryResult MacOSAppManager::listApplications() {
    m_cancelled.store(false, std::memory_order_relaxed);
    AppInventoryResult result;
    const auto home = m_systemUtils.homeDirectory();
    std::set<std::string> seen;
    for (const auto& root : {std::filesystem::path("/Applications"), home / "Applications"}) {
        std::error_code error;
        if (!std::filesystem::is_directory(root, error)) continue;
        for (std::filesystem::directory_iterator iterator(
                 root, std::filesystem::directory_options::skip_permission_denied, error),
             end;
             iterator != end; iterator.increment(error)) {
            if (m_cancelled.load(std::memory_order_relaxed)) break;
            if (error) break;
            if (!iterator->is_directory(error) || iterator->path().extension() != ".app") continue;
            const auto info = iterator->path() / "Contents/Info.plist";
            const std::string bundle = plistString(info, "CFBundleIdentifier");
            const std::string name = plistString(info, "CFBundleName");
            const std::string id = bundle.empty() ? iterator->path().stem().string() : bundle;
            if (!seen.insert(id).second) continue;
            InstalledApp app;
            app.id = id;
            app.name = name.empty() ? iterator->path().stem().string() : name;
            app.version = plistString(info, "CFBundleShortVersionString");
            app.publisher = plistString(info, "CFBundleExecutable");
            app.execPath = iterator->path();
            app.source = AppSource::MacBundle;
            result.apps.push_back(std::move(app));
        }
    }
    std::sort(result.apps.begin(), result.apps.end(),
              [](const auto& left, const auto& right) { return left.name < right.name; });
    result.ok = true;
    return result;
}

AppLeftoverScanResult MacOSAppManager::scanLeftovers(const std::vector<InstalledApp>& apps,
                                                     const ProgressCallback& progress) {
    m_cancelled.store(false, std::memory_order_relaxed);
    AppLeftoverScanResult result;
    const auto home = m_systemUtils.homeDirectory();
    std::set<std::filesystem::path> seen;
    for (const auto& app : apps) {
        if (m_cancelled.load(std::memory_order_relaxed)) break;
        if (app.id.empty() || app.id.find('/') != std::string::npos) continue;
        struct Candidate {
            AppLeftoverKind kind;
            std::filesystem::path path;
        };
        const std::vector<Candidate> candidates{
            {AppLeftoverKind::Cache, home / "Library/Caches" / app.id},
            {AppLeftoverKind::Config, home / "Library/Preferences" / (app.id + ".plist")},
            {AppLeftoverKind::Data, home / "Library/Application Support" / app.id},
            {AppLeftoverKind::State, home / "Library/Saved Application State" /
                                                (app.id + ".savedState")},
        };
        for (const auto& candidate : candidates) {
            std::error_code error;
            if (cleanup::isSymlinkOrUnknown(candidate.path) ||
                cleanup::isProtectedPath(candidate.path)) {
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
            result.totalBytes += bytes;
            result.totalFiles += files;
            result.leftovers.push_back(std::move(leftover));
            if (progress) {
                ScanProgress event;
                event.phase = ScanPhase::Enumerating;
                event.currentPath = leftover.path;
                event.entriesVisited = result.leftovers.size();
                event.bytesDiscovered = result.totalBytes;
                progress(event);
            }
        }
    }
    std::sort(result.leftovers.begin(), result.leftovers.end(),
              [](const auto& left, const auto& right) { return left.bytes > right.bytes; });
    result.ok = true;
    return result;
}

}  // namespace rivadisk::macos
