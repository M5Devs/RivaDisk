// RivaDisk - GPLv3 - see LICENSE
// Small Win32 helpers shared by the native frontend. No Qt.

#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _WIN32_IE
#define _WIN32_IE 0x0600
#endif
#include <windows.h>
#include <commctrl.h>

#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>

#include "core/Formatting.hpp"
#include "core/Types.hpp"

namespace rivadisk::win32 {

inline std::wstring widen(std::string_view text) {
    if (text.empty()) return {};
    const int length = ::MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                             static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) return {};
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                          result.data(), length);
    return result;
}

inline std::string narrow(std::wstring_view text) {
    if (text.empty()) return {};
    const int length = ::WideCharToMultiByte(CP_UTF8, 0, text.data(),
                                             static_cast<int>(text.size()), nullptr, 0, nullptr,
                                             nullptr);
    if (length <= 0) return {};
    std::string result(static_cast<std::size_t>(length), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                          result.data(), length, nullptr, nullptr);
    return result;
}

inline std::wstring pathText(const std::filesystem::path& path) {
    return path.wstring();
}

inline std::filesystem::path pathFromText(const std::wstring& text) {
    return std::filesystem::path(text);
}

inline std::wstring bytesText(ByteCount bytes) {
    return widen(formatByteCount(bytes));
}


inline UINT dpiForWindow(HWND hwnd) {
    HMODULE user32 = ::GetModuleHandleW(L"user32.dll");
    if (user32 != nullptr) {
        using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
        FARPROC procedure = ::GetProcAddress(user32, "GetDpiForWindow");
        GetDpiForWindowFn getDpi = nullptr;
        static_assert(sizeof(getDpi) == sizeof(procedure));
        std::memcpy(&getDpi, &procedure, sizeof(procedure));
        if (getDpi != nullptr) {
            const UINT dpi = getDpi(hwnd);
            if (dpi != 0) return dpi;
        }
    }
    HDC dc = ::GetDC(hwnd);
    if (dc == nullptr) return 96;
    const UINT dpi = static_cast<UINT>(::GetDeviceCaps(dc, LOGPIXELSY));
    ::ReleaseDC(hwnd, dc);
    return dpi == 0 ? 96 : dpi;
}

inline void setFont(HWND control, HFONT font) {
    if (control != nullptr && font != nullptr) {
        ::SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    }
}

inline void copyToClipboard(HWND owner, const std::wstring& text) {
    if (!::OpenClipboard(owner)) return;
    ::EmptyClipboard();
    const std::size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (memory != nullptr) {
        void* destination = ::GlobalLock(memory);
        if (destination != nullptr) {
            std::memcpy(destination, text.c_str(), bytes);
            ::GlobalUnlock(memory);
            ::SetClipboardData(CF_UNICODETEXT, memory);
        } else {
            ::GlobalFree(memory);
        }
    }
    ::CloseClipboard();
}

inline std::wstring errorMessage(DWORD code) {
    wchar_t* buffer = nullptr;
    const DWORD length = ::FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);
    std::wstring result = length > 0 && buffer != nullptr ? std::wstring(buffer, length) : L"";
    if (buffer != nullptr) ::LocalFree(buffer);
    while (!result.empty() && (result.back() == L'\r' || result.back() == L'\n')) result.pop_back();
    if (result.empty()) result = L"Windows error " + std::to_wstring(code);
    return result;
}

inline void showError(HWND owner, const wchar_t* title, DWORD code) {
    const std::wstring message = errorMessage(code);
    ::MessageBoxW(owner, message.c_str(), title, MB_OK | MB_ICONERROR);
}

inline std::wstring fileNameText(const std::filesystem::path& path) {
    const std::wstring name = path.filename().wstring();
    return name.empty() ? path.wstring() : name;
}

}  // namespace rivadisk::win32
