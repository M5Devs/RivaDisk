// RivaDisk - GPLv3 - see LICENSE
// Native Win32 entry point. Deliberately free of Qt and C++/WinRT.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <ole2.h>

#include <cstring>

#include "win32/Win32App.hpp"

namespace {

// Windows 10's per-monitor-v2 API is resolved at runtime so the same binary
// remains loadable on Windows 7 SP1, where only SetProcessDPIAware exists.
void enableDpiAwareness() {
    HMODULE user32 = ::GetModuleHandleW(L"user32.dll");
    if (user32 != nullptr) {
        using SetDpiAwarenessContext = BOOL(WINAPI*)(HANDLE);
        FARPROC procedure = ::GetProcAddress(user32, "SetProcessDpiAwarenessContext");
        SetDpiAwarenessContext setContext = nullptr;
        static_assert(sizeof(setContext) == sizeof(procedure));
        std::memcpy(&setContext, &procedure, sizeof(procedure));
        if (setContext != nullptr) {
            // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 == (HANDLE)-4
            if (setContext(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4)))) return;
        }
    }
    ::SetProcessDPIAware();
}

}  // namespace

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int showCommand) {
    enableDpiAwareness();
    INITCOMMONCONTROLSEX controls{};
    controls.dwSize = sizeof(controls);
    controls.dwICC = ICC_WIN95_CLASSES | ICC_LISTVIEW_CLASSES | ICC_TREEVIEW_CLASSES |
                     ICC_STANDARD_CLASSES | ICC_BAR_CLASSES;
    ::InitCommonControlsEx(&controls);
    const HRESULT ole = ::OleInitialize(nullptr);
    rivadisk::win32::Win32App app(instance);
    int result = 1;
    if (app.create(showCommand)) result = app.run();
    if (SUCCEEDED(ole)) ::OleUninitialize();
    return result;
}
