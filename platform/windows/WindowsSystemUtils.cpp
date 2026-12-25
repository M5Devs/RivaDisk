// RivaDisk - GPLv3 - see LICENSE

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

#include "platform/windows/WindowsSystemUtils.hpp"

#include <cwchar>
#include <string>
#include <unordered_map>
#include <vector>

namespace rivadisk::windows {
namespace {

std::string toUtf8(const std::wstring& wide) {
    if (wide.empty()) {
        return {};
    }
    const int length = ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                                             nullptr, 0, nullptr, nullptr);
    if (length <= 0) {
        return {};
    }
    std::string utf8(static_cast<std::size_t>(length), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), utf8.data(), length,
                          nullptr, nullptr);
    return utf8;
}

std::wstring environmentValue(const wchar_t* name) {
    const DWORD needed = ::GetEnvironmentVariableW(name, nullptr, 0);
    if (needed == 0) {
        return {};
    }
    std::wstring value(needed, L'\0');
    const DWORD written = ::GetEnvironmentVariableW(name, value.data(), needed);
    value.resize(written);
    return value;
}

std::wstring registryString(HKEY root, const wchar_t* subKey, const wchar_t* valueName) {
    DWORD bytes = 0;
    DWORD type = 0;
    if (::RegGetValueW(root, subKey, valueName, RRF_RT_REG_SZ, &type, nullptr, &bytes) !=
            ERROR_SUCCESS ||
        bytes == 0) {
        return {};
    }
    std::wstring value(bytes / sizeof(wchar_t), L'\0');
    if (::RegGetValueW(root, subKey, valueName, RRF_RT_REG_SZ, &type, value.data(), &bytes) !=
        ERROR_SUCCESS) {
        return {};
    }
    value.resize(wcslen(value.c_str()));
    return value;
}

std::vector<std::wstring> logicalDrives() {
    std::vector<std::wstring> drives;
    DWORD size = ::GetLogicalDriveStringsW(0, nullptr);
    if (size == 0) {
        return drives;
    }
    std::wstring buffer(size, L'\0');
    if (::GetLogicalDriveStringsW(size, buffer.data()) == 0) {
        return drives;
    }
    for (const wchar_t* cursor = buffer.c_str(); *cursor != L'\0'; cursor += wcslen(cursor) + 1) {
        drives.emplace_back(cursor);
    }
    return drives;
}

}  // namespace

std::string_view WindowsSystemUtils::backendName() const noexcept {
    return "win32/volumes";
}

SystemCapabilities WindowsSystemUtils::capabilities() const {
    constexpr const wchar_t* kCurrentVersion =
        L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";

    SystemCapabilities caps;
    caps.osName = "Windows";
    caps.osVersion = toUtf8(registryString(HKEY_LOCAL_MACHINE, kCurrentVersion, L"CurrentBuildNumber"));
    if (caps.osVersion.empty()) {
        caps.osVersion = toUtf8(registryString(HKEY_LOCAL_MACHINE, kCurrentVersion, L"ProductName"));
    }

    SYSTEM_INFO info{};
    ::GetNativeSystemInfo(&info);
    switch (info.wProcessorArchitecture) {
        case PROCESSOR_ARCHITECTURE_AMD64:
            caps.architecture = "x86_64";
            break;
        case PROCESSOR_ARCHITECTURE_ARM64:
            caps.architecture = "arm64";
            break;
        case PROCESSOR_ARCHITECTURE_INTEL:
            caps.architecture = "x86";
            break;
        default:
            caps.architecture = "unknown";
            break;
    }

    caps.mftScanning = true;
    caps.privilegeElevation = true;
    // Those arrive with M5; the M1 build reports them as unavailable.
    return caps;
}

std::vector<VolumeInfo> WindowsSystemUtils::volumes() const {
    std::vector<VolumeInfo> result;

    for (const std::wstring& drive : logicalDrives()) {
        const UINT type = ::GetDriveTypeW(drive.c_str());
        if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE && type != DRIVE_REMOTE) {
            continue;
        }

        ULARGE_INTEGER available{};
        ULARGE_INTEGER total{};
        ULARGE_INTEGER freeBytes{};
        if (!::GetDiskFreeSpaceExW(drive.c_str(), &available, &total, &freeBytes)) {
            continue;
        }

        wchar_t label[MAX_PATH] = {};
        wchar_t fileSystem[MAX_PATH] = {};
        ::GetVolumeInformationW(drive.c_str(), label, MAX_PATH, nullptr, nullptr, nullptr, fileSystem,
                                MAX_PATH);

        VolumeInfo volume;
        volume.device = toUtf8(drive);
        volume.mountPoint = std::filesystem::path(drive);
        volume.label = toUtf8(label);
        if (volume.label.empty()) {
            volume.label = volume.device;
        }
        volume.fileSystem = toUtf8(fileSystem);
        volume.id = volume.device;
        volume.totalBytes = total.QuadPart;
        volume.freeBytes = freeBytes.QuadPart;
        volume.availableBytes = available.QuadPart;
        volume.removable = type == DRIVE_REMOVABLE;
        volume.ready = true;
        volume.isRootVolume = drive.size() >= 2 && drive[0] == L'C';
        result.push_back(std::move(volume));
    }

    return result;
}

std::filesystem::path WindowsSystemUtils::homeDirectory() const {
    return std::filesystem::path(environmentValue(L"USERPROFILE"));
}

std::filesystem::path WindowsSystemUtils::tempDirectory() const {
    wchar_t buffer[MAX_PATH + 1] = {};
    const DWORD length = ::GetTempPathW(MAX_PATH + 1, buffer);
    if (length == 0) {
        return {};
    }
    return std::filesystem::path(std::wstring(buffer, length));
}

bool WindowsSystemUtils::isElevated() const noexcept {
    HANDLE token = nullptr;
    if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return false;
    }
    TOKEN_ELEVATION elevation{};
    DWORD returned = 0;
    const BOOL ok = ::GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation),
                                          &returned);
    ::CloseHandle(token);
    return ok == TRUE && elevation.TokenIsElevated != 0;
}

bool WindowsSystemUtils::openInFileManager(const std::filesystem::path& target) const {
    if (target.empty()) {
        return false;
    }
    std::error_code error;
    const bool directory = std::filesystem::is_directory(target, error);
    const std::wstring path = target.wstring();
    HINSTANCE launched = nullptr;
    if (directory) {
        launched = ::ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    } else {
        const std::wstring parameters = L"/select,\"" + path + L"\"";
        launched = ::ShellExecuteW(nullptr, L"open", L"explorer.exe", parameters.c_str(), nullptr,
                                   SW_SHOWNORMAL);
    }
    return reinterpret_cast<INT_PTR>(launched) > 32;
}

std::filesystem::path WindowsSystemUtils::resolvePathTemplate(std::string_view tmpl) const {
    const std::filesystem::path home = homeDirectory();
    const std::filesystem::path localAppData(environmentValue(L"LOCALAPPDATA"));
    const std::filesystem::path roamingAppData(environmentValue(L"APPDATA"));
    const std::filesystem::path systemRoot(environmentValue(L"SystemRoot"));
    const std::filesystem::path programFiles(environmentValue(L"ProgramFiles"));
    const std::filesystem::path programData(environmentValue(L"ProgramData"));

    std::unordered_map<std::string, std::filesystem::path> variables;
    variables.emplace("home", home);
    variables.emplace("temp", tempDirectory());
    variables.emplace("local_app_data", localAppData);
    variables.emplace("roaming_app_data", roamingAppData);
    variables.emplace("system_root", systemRoot);
    variables.emplace("program_files", programFiles);
    variables.emplace("program_data", programData);

    // The template is UTF-8; build a UTF-8 result and let path decode it, so
    // non-ASCII user names survive the trip.
    std::u8string expanded;
    expanded.reserve(tmpl.size() + 16);
    for (std::size_t i = 0; i < tmpl.size();) {
        if (tmpl.compare(i, 2, "${") == 0) {
            const std::size_t close = tmpl.find('}', i + 2);
            if (close == std::string_view::npos) {
                return {};
            }
            const std::string name(tmpl.substr(i + 2, close - i - 2));
            const auto it = variables.find(name);
            if (it == variables.end() || it->second.empty()) {
                return {};
            }
            const std::string part = toUtf8(it->second.wstring());
            expanded.append(reinterpret_cast<const char8_t*>(part.data()), part.size());
            i = close + 1;
            continue;
        }
        expanded.push_back(static_cast<char8_t>(tmpl[i]));
        ++i;
    }
    return std::filesystem::path(expanded);
}

}  // namespace rivadisk::windows
