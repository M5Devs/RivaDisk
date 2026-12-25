// RivaDisk - GPLv3 - see LICENSE

#include "platform/windows/WindowsAppManager.hpp"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <set>
#include <string>
#include <system_error>
#include <vector>

#include "core/CleanupSafety.hpp"

namespace rivadisk::windows {
namespace {

std::string toUtf8(const std::wstring& text) {
    if (text.empty()) return {};
    const int length = ::WideCharToMultiByte(CP_UTF8, 0, text.data(),
                                             static_cast<int>(text.size()), nullptr, 0, nullptr,
                                             nullptr);
    std::string result(static_cast<std::size_t>(length), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(),
                          length, nullptr, nullptr);
    return result;
}

std::wstring environment(const wchar_t* name) {
    DWORD length = ::GetEnvironmentVariableW(name, nullptr, 0);
    if (length == 0) return {};
    std::wstring value(length, L'\0');
    const DWORD written = ::GetEnvironmentVariableW(name, value.data(), length);
    if (written == 0) return {};
    value.resize(written);
    return value;
}

std::string normalize(std::string value) {
    std::string result;
    for (unsigned char ch : value) {
        if (std::isalnum(ch) != 0) result.push_back(static_cast<char>(std::tolower(ch)));
    }
    return result;
}

std::string registryString(HKEY key, const wchar_t* name) {
    DWORD type = 0;
    DWORD bytes = 0;
    if (::RegQueryValueExW(key, name, nullptr, &type, nullptr, &bytes) != ERROR_SUCCESS) return {};
    if (type != REG_SZ && type != REG_EXPAND_SZ) return {};
    std::wstring value(bytes / sizeof(wchar_t) + 1, L'\0');
    if (::RegQueryValueExW(key, name, nullptr, &type,
                           reinterpret_cast<LPBYTE>(value.data()), &bytes) != ERROR_SUCCESS) {
        return {};
    }
    value.resize(bytes / sizeof(wchar_t));
    while (!value.empty() && value.back() == L'\0') value.pop_back();
    return toUtf8(value);
}

void collectUninstallKey(HKEY root, const wchar_t* path, std::vector<InstalledApp>& apps,
                         std::set<std::string>& seen, std::atomic_bool& cancelled) {
    HKEY key = nullptr;
    if (::RegOpenKeyExW(root, path, 0, KEY_READ, &key) != ERROR_SUCCESS) return;
    for (DWORD index = 0;; ++index) {
        if (cancelled.load(std::memory_order_relaxed)) break;
        wchar_t subkey[512];
        DWORD length = _countof(subkey);
        if (::RegEnumKeyExW(key, index, subkey, &length, nullptr, nullptr, nullptr, nullptr) !=
            ERROR_SUCCESS) {
            break;
        }
        HKEY appKey = nullptr;
        if (::RegOpenKeyExW(key, subkey, 0, KEY_READ, &appKey) != ERROR_SUCCESS) continue;
        const std::string name = registryString(appKey, L"DisplayName");
        if (name.empty()) {
            ::RegCloseKey(appKey);
            continue;
        }
        const std::string systemComponent = registryString(appKey, L"SystemComponent");
        if (systemComponent == "1") {
            ::RegCloseKey(appKey);
            continue;
        }
        if (!registryString(appKey, L"ParentKeyName").empty()) {
            ::RegCloseKey(appKey);
            continue;
        }
        InstalledApp app;
        app.id = toUtf8(subkey);
        app.name = name;
        app.version = registryString(appKey, L"DisplayVersion");
        app.publisher = registryString(appKey, L"Publisher");
        app.description = registryString(appKey, L"Comments");
        app.execPath = std::filesystem::path(registryString(appKey, L"InstallLocation"));
        app.iconPath = std::filesystem::path(registryString(appKey, L"DisplayIcon"));
        app.source = AppSource::Registry;
        ::RegCloseKey(appKey);
        if (!seen.insert(app.id).second) continue;
        apps.push_back(std::move(app));
    }
    ::RegCloseKey(key);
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

std::string_view WindowsAppManager::backendName() const noexcept {
    return "win32/uninstall-registry";
}

void WindowsAppManager::requestCancel() {
    m_cancelled.store(true, std::memory_order_relaxed);
}

AppInventoryResult WindowsAppManager::listApplications() {
    m_cancelled.store(false, std::memory_order_relaxed);
    AppInventoryResult result;
    std::set<std::string> seen;
    collectUninstallKey(HKEY_LOCAL_MACHINE,
                        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall", result.apps,
                        seen, m_cancelled);
    collectUninstallKey(HKEY_LOCAL_MACHINE,
                        L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
                        result.apps, seen, m_cancelled);
    collectUninstallKey(HKEY_CURRENT_USER,
                        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall", result.apps,
                        seen, m_cancelled);
    std::sort(result.apps.begin(), result.apps.end(),
              [](const auto& left, const auto& right) { return left.name < right.name; });
    result.ok = true;
    return result;
}

AppLeftoverScanResult WindowsAppManager::scanLeftovers(const std::vector<InstalledApp>& apps,
                                                       const ProgressCallback& progress) {
    m_cancelled.store(false, std::memory_order_relaxed);
    AppLeftoverScanResult result;
    const auto local = environment(L"LOCALAPPDATA");
    const auto roaming = environment(L"APPDATA");
    const auto programData = environment(L"PROGRAMDATA");
    std::vector<std::pair<AppLeftoverKind, std::filesystem::path>> roots{
        {AppLeftoverKind::Cache, local},
        {AppLeftoverKind::Config, roaming},
        {AppLeftoverKind::Data, programData},
    };
    std::set<std::filesystem::path> seen;
    for (const auto& app : apps) {
        if (m_cancelled.load(std::memory_order_relaxed)) break;
        const std::string idKey = normalize(app.id);
        const std::string nameKey = normalize(app.name);
        if (idKey.empty() && nameKey.empty()) continue;
        for (const auto& [kind, base] : roots) {
            if (base.empty()) continue;
            std::error_code error;
            for (std::filesystem::directory_iterator iterator(
                     base, std::filesystem::directory_options::skip_permission_denied, error),
                 end;
                 iterator != end; iterator.increment(error)) {
                if (error) break;
                if (!iterator->is_directory(error)) continue;
                const std::string child = normalize(iterator->path().filename().string());
                if (child.empty()) continue;
                if (child != idKey && child != nameKey && child.find(nameKey) == std::string::npos) {
                    continue;
                }
                const auto path = cleanup::lexicalAbsolute(iterator->path());
                if (cleanup::isSymlinkOrUnknown(path) || cleanup::isProtectedPath(path) ||
                    !seen.insert(path).second) {
                    continue;
                }
                ByteCount bytes = 0;
                std::uint64_t files = 0;
                measureTree(iterator->path(), bytes, files);
                if (files == 0) continue;
                AppLeftover leftover;
                leftover.appId = app.id;
                leftover.appName = app.name;
                leftover.kind = kind;
                leftover.path = iterator->path();
                leftover.bytes = bytes;
                leftover.fileCount = files;
                leftover.selected = false;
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
    }
    std::sort(result.leftovers.begin(), result.leftovers.end(),
              [](const auto& left, const auto& right) { return left.bytes > right.bytes; });
    result.ok = true;
    result.cancelled = m_cancelled.load(std::memory_order_relaxed);
    return result;
}

}  // namespace rivadisk::windows
