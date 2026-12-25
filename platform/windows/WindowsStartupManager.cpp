// RivaDisk - GPLv3 - see LICENSE

#include "platform/windows/WindowsStartupManager.hpp"

#include <windows.h>

#include <algorithm>
#include <filesystem>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

namespace rivadisk::windows {
namespace {

constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunOnceKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce";
constexpr wchar_t kWowRunKey[] =
    L"Software\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kDisabledKey[] = L"Software\\RivaDisk\\DisabledStartup";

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

std::string queryString(HKEY key, const wchar_t* name) {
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

void enumerateRunKey(HKEY hive, const wchar_t* keyPath, const char* hiveName, bool writable,
                     std::vector<StartupEntry>& entries, std::atomic_bool& cancelled) {
    HKEY key = nullptr;
    if (::RegOpenKeyExW(hive, keyPath, 0, KEY_READ, &key) != ERROR_SUCCESS) return;
    for (DWORD index = 0;; ++index) {
        if (cancelled.load(std::memory_order_relaxed)) break;
        wchar_t valueName[512];
        DWORD nameLength = _countof(valueName);
        DWORD type = 0;
        DWORD bytes = 0;
        if (::RegEnumValueW(key, index, valueName, &nameLength, nullptr, &type, nullptr, &bytes) !=
            ERROR_SUCCESS) {
            break;
        }
        if (bytes == 0 || (type != REG_SZ && type != REG_EXPAND_SZ)) continue;
        std::vector<wchar_t> data(bytes / sizeof(wchar_t) + 1, L'\0');
        if (::RegQueryValueExW(key, valueName, nullptr, &type,
                               reinterpret_cast<LPBYTE>(data.data()), &bytes) != ERROR_SUCCESS) {
            continue;
        }
        StartupEntry entry;
        const std::string value = toUtf8(std::wstring(valueName, nameLength));
        entry.id = std::string("registry:") + hiveName + "|" + toUtf8(keyPath) + "|" + value;
        entry.name = value;
        entry.command = toUtf8(std::wstring(data.data()));
        entry.kind = StartupKind::RegistryRun;
        entry.scope = writable ? StartupScope::User : StartupScope::System;
        entry.sourcePath = std::filesystem::path(std::wstring(keyPath));
        entry.canToggle = writable;
        entry.description = writable ? "Current-user registry Run/RunOnce entry"
                                     : "Machine registry Run entry";
        entries.push_back(std::move(entry));
    }
    ::RegCloseKey(key);
}

void enumerateStartupFolder(const std::filesystem::path& directory, StartupScope scope,
                            bool writable, std::vector<StartupEntry>& entries,
                            std::atomic_bool& cancelled) {
    std::error_code error;
    if (!std::filesystem::is_directory(directory, error)) return;
    for (std::filesystem::directory_iterator iterator(
             directory, std::filesystem::directory_options::skip_permission_denied, error),
         end;
         iterator != end; iterator.increment(error)) {
        if (cancelled.load(std::memory_order_relaxed)) break;
        if (error) break;
        if (!iterator->is_regular_file(error)) continue;
        StartupEntry entry;
        entry.id = "folder:" + iterator->path().string();
        entry.name = iterator->path().filename().string();
        entry.command = entry.name;
        entry.kind = StartupKind::StartupFolder;
        entry.scope = scope;
        entry.sourcePath = iterator->path();
        entry.canToggle = writable;
        entry.description = writable ? "Current-user Startup folder" : "All-users Startup folder";
        entries.push_back(std::move(entry));
    }
}

}  // namespace

std::string_view WindowsStartupManager::backendName() const noexcept {
    return "win32/run-registry+startup-folder";
}

void WindowsStartupManager::requestCancel() {
    m_cancelled.store(true, std::memory_order_relaxed);
}

StartupListResult WindowsStartupManager::listEntries() {
    m_cancelled.store(false, std::memory_order_relaxed);
    StartupListResult result;
    enumerateRunKey(HKEY_CURRENT_USER, kRunKey, "HKCU", true, result.entries, m_cancelled);
    enumerateRunKey(HKEY_CURRENT_USER, kRunOnceKey, "HKCU", true, result.entries, m_cancelled);
    enumerateRunKey(HKEY_LOCAL_MACHINE, kRunKey, "HKLM", false, result.entries, m_cancelled);
    enumerateRunKey(HKEY_LOCAL_MACHINE, kRunOnceKey, "HKLM", false, result.entries, m_cancelled);
    enumerateRunKey(HKEY_LOCAL_MACHINE, kWowRunKey, "HKLM", false, result.entries, m_cancelled);

    const auto roaming = environment(L"APPDATA");
    const auto programData = environment(L"PROGRAMDATA");
    if (!roaming.empty()) {
        enumerateStartupFolder(std::filesystem::path(roaming) /
                                   "Microsoft/Windows/Start Menu/Programs/Startup",
                               StartupScope::User, true, result.entries, m_cancelled);
    }
    if (!programData.empty()) {
        enumerateStartupFolder(std::filesystem::path(programData) /
                                   "Microsoft/Windows/Start Menu/Programs/Startup",
                               StartupScope::System, false, result.entries, m_cancelled);
    }
    std::sort(result.entries.begin(), result.entries.end(),
              [](const auto& left, const auto& right) { return left.name < right.name; });
    result.ok = true;
    return result;
}

StartupActionResult WindowsStartupManager::setEnabled(const StartupEntry& entry, bool enabled) {
    StartupActionResult result;
    if (!entry.canToggle) {
        result.error = ScanError{"E_READ_ONLY", "system-scope startup entry is read-only"};
        return result;
    }
    if (entry.kind == StartupKind::StartupFolder) {
        std::error_code error;
        if (enabled) {
            std::filesystem::path disabled = entry.sourcePath;
            disabled += ".disabled";
            if (std::filesystem::exists(disabled, error)) {
                std::filesystem::rename(disabled, entry.sourcePath, error);
            }
        } else {
            std::filesystem::path disabled = entry.sourcePath;
            disabled += ".disabled";
            if (!std::filesystem::exists(disabled, error)) {
                std::filesystem::rename(entry.sourcePath, disabled, error);
            }
        }
        if (error) {
            result.error = ScanError{"E_STARTUP_FOLDER", error.message()};
        } else {
            result.ok = true;
        }
        return result;
    }
    if (entry.kind != StartupKind::RegistryRun) {
        result.error = ScanError{"E_UNSUPPORTED", "unsupported startup entry kind"};
        return result;
    }

    // id = registry:<hive>|<key path>|<value name>
    const std::string id = entry.id;
    const auto first = id.find('|');
    const auto second = id.find('|', first == std::string::npos ? 0 : first + 1);
    if (first == std::string::npos || second == std::string::npos) {
        result.error = ScanError{"E_REGISTRY_ID", "invalid registry startup id"};
        return result;
    }
    const std::string keyPath = id.substr(first + 1, second - first - 1);
    const std::string valueName = id.substr(second + 1);

    std::wstring keyPathW(keyPath.begin(), keyPath.end());
    std::wstring valueNameW(valueName.begin(), valueName.end());
    HKEY source = nullptr;
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, keyPathW.c_str(), 0, KEY_READ | KEY_WRITE, &source) !=
        ERROR_SUCCESS) {
        result.error = ScanError{"E_REGISTRY_OPEN", "cannot open current-user Run key"};
        return result;
    }
    HKEY disabled = nullptr;
    if (::RegCreateKeyExW(HKEY_CURRENT_USER, kDisabledKey, 0, nullptr, 0, KEY_READ | KEY_WRITE,
                          nullptr, &disabled, nullptr) != ERROR_SUCCESS) {
        ::RegCloseKey(source);
        result.error = ScanError{"E_REGISTRY_BACKUP", "cannot open backup key"};
        return result;
    }

    LONG status = ERROR_SUCCESS;
    if (enabled) {
        const std::string command = queryString(disabled, valueNameW.c_str());
        if (command.empty()) {
            status = ERROR_FILE_NOT_FOUND;
        } else {
            const std::wstring commandW(command.begin(), command.end());
            status = ::RegSetValueExW(source, valueNameW.c_str(), 0, REG_SZ,
                                      reinterpret_cast<const BYTE*>(commandW.c_str()),
                                      static_cast<DWORD>((commandW.size() + 1) * sizeof(wchar_t)));
            if (status == ERROR_SUCCESS) ::RegDeleteValueW(disabled, valueNameW.c_str());
        }
    } else {
        const std::string command = queryString(source, valueNameW.c_str());
        if (command.empty()) {
            status = ERROR_FILE_NOT_FOUND;
        } else {
            const std::wstring commandW(command.begin(), command.end());
            status = ::RegSetValueExW(disabled, valueNameW.c_str(), 0, REG_SZ,
                                      reinterpret_cast<const BYTE*>(commandW.c_str()),
                                      static_cast<DWORD>((commandW.size() + 1) * sizeof(wchar_t)));
            if (status == ERROR_SUCCESS) status = ::RegDeleteValueW(source, valueNameW.c_str());
        }
    }
    ::RegCloseKey(disabled);
    ::RegCloseKey(source);
    if (status != ERROR_SUCCESS) {
        result.error = ScanError{"E_REGISTRY_WRITE", "registry update failed"};
    } else {
        result.ok = true;
    }
    return result;
}

}  // namespace rivadisk::windows
