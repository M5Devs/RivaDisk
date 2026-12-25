// RivaDisk - GPLv3 - see LICENSE

#include "platform/unix/macos/MacOSStartupManager.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>
#include <vector>

namespace rivadisk::macos {
namespace {

std::string plistString(const std::filesystem::path& path, const std::string& key) {
    std::ifstream stream(path);
    if (!stream) return {};
    std::stringstream buffer;
    buffer << stream.rdbuf();
    const std::string text = buffer.str();
    const auto token = "<key>" + key + "</key>";
    const auto position = text.find(token);
    if (position == std::string::npos) return {};
    const auto start = text.find("<string>", position + token.size());
    if (start == std::string::npos) return {};
    const auto end = text.find("</string>", start);
    if (end == std::string::npos) return {};
    return text.substr(start + 8, end - start - 8);
}

void appendLaunchAgents(const std::filesystem::path& directory, StartupScope scope, bool writable,
                        std::vector<StartupEntry>& entries, std::atomic_bool& cancelled) {
    std::error_code error;
    if (!std::filesystem::is_directory(directory, error)) return;
    for (std::filesystem::directory_iterator iterator(
             directory, std::filesystem::directory_options::skip_permission_denied, error),
         end;
         iterator != end; iterator.increment(error)) {
        if (cancelled.load(std::memory_order_relaxed)) break;
        if (error) break;
        if (!iterator->is_regular_file(error)) continue;
        const bool disabled = iterator->path().extension() == ".disabled";
        if (!disabled && iterator->path().extension() != ".plist") continue;
        StartupEntry entry;
        entry.id = "launchagent:" + iterator->path().string();
        entry.name = plistString(iterator->path(), "Label");
        if (entry.name.empty()) entry.name = iterator->path().stem().string();
        entry.command = plistString(iterator->path(), "Program");
        entry.kind = StartupKind::LaunchAgent;
        entry.scope = scope;
        entry.sourcePath = iterator->path();
        entry.enabled = !disabled;
        entry.canToggle = writable;
        entry.description = writable ? "User LaunchAgent" : "System LaunchAgent/Daemon";
        entries.push_back(std::move(entry));
    }
}

}  // namespace

std::string_view MacOSStartupManager::backendName() const noexcept {
    return "macos/launch-agents";
}

void MacOSStartupManager::requestCancel() {
    m_cancelled.store(true, std::memory_order_relaxed);
}

StartupListResult MacOSStartupManager::listEntries() {
    m_cancelled.store(false, std::memory_order_relaxed);
    StartupListResult result;
    const auto home = m_systemUtils.homeDirectory();
    appendLaunchAgents(home / "Library/LaunchAgents", StartupScope::User, true, result.entries,
                       m_cancelled);
    appendLaunchAgents("/Library/LaunchAgents", StartupScope::System, false, result.entries,
                       m_cancelled);
    appendLaunchAgents("/Library/LaunchDaemons", StartupScope::System, false, result.entries,
                       m_cancelled);
    std::sort(result.entries.begin(), result.entries.end(),
              [](const auto& left, const auto& right) { return left.name < right.name; });
    result.ok = true;
    return result;
}

StartupActionResult MacOSStartupManager::setEnabled(const StartupEntry& entry, bool enabled) {
    StartupActionResult result;
    if (!entry.canToggle || entry.scope != StartupScope::User) {
        result.error = ScanError{"E_READ_ONLY", "system-scope LaunchAgent is read-only"};
        return result;
    }
    std::error_code error;
    std::filesystem::path source = entry.sourcePath;
    if (enabled) {
        if (source.extension() != ".disabled") {
            result.error = ScanError{"E_ALREADY_ENABLED", "LaunchAgent is already enabled"};
            return result;
        }
        std::string name = source.filename().string();
        constexpr std::string_view kDisabledSuffix = ".disabled";
        if (name.size() <= kDisabledSuffix.size() ||
            name.compare(name.size() - kDisabledSuffix.size(), kDisabledSuffix.size(),
                         kDisabledSuffix) != 0) {
            result.error = ScanError{"E_LAUNCH_AGENT", "missing .disabled suffix"};
            return result;
        }
        name.erase(name.size() - kDisabledSuffix.size());
        std::filesystem::path target = source.parent_path() / name;
        std::filesystem::rename(source, target, error);
    } else {
        auto target = source;
        target += ".disabled";
        std::filesystem::rename(source, target, error);
    }
    if (error) {
        result.error = ScanError{"E_LAUNCH_AGENT", error.message()};
    } else {
        result.ok = true;
    }
    return result;
}

}  // namespace rivadisk::macos
