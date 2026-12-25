# RivaDisk native Win32 frontend (M7)

This directory is the Windows 7 SP1+ GUI. It deliberately contains no Qt
headers and links only the Qt-free backend libraries:

```text
rivadisk_core + rivadisk_platform + user32 gdi32 comctl32 shell32 ole32 shlwapi advapi32
```

## Build from Linux (MinGW-w64)

```bash
sudo apt install cmake ninja-build g++-mingw-w64-x86-64-posix
cmake --preset win32
cmake --build --preset win32
```

The result is `build/win32/rivadisk-win32.exe`, statically linked against the
MinGW runtime (`-static`). The executable imports only standard Windows DLLs;
`GetDpiForWindow` and `SetProcessDpiAwarenessContext` are resolved at runtime.

## Build on Windows

```powershell
cmake -S . -B build/win32 -DRIVADISK_BUILD_WIN32=ON -DBUILD_TESTING=ON
cmake --build build/win32 --config Release
ctest --test-dir build/win32 -C Release --output-on-failure
```

## Structure

| File | Purpose |
| --- | --- |
| `main.cpp` | `WinMain`, DPI bootstrap, common controls initialization |
| `Win32App.{hpp,cpp}` | sidebar, pages, workers, native controls and message routing |
| `Win32Treemap.{hpp,cpp}` | double-buffered GDI treemap using `core/TreemapLayout` |
| `Win32Util.hpp` | wide/narrow helpers, Win32 error text, dynamic DPI helper |
| `rivadisk.manifest` | Windows 7+ compatibility, Common Controls v6, DPI awareness |
| `rivadisk.rc` | version resource and manifest embedding |

## Threading

Blocking scans run in `std::thread`. Workers allocate their result and send it
to the UI thread with `PostMessageW`; the UI handler takes ownership. Closing
the window requests cancellation and joins scan/cleanup/project/duplicate
workers before backend objects are released.
