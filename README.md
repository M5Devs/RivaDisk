# RivaDisk

**A fast, native disk space analyzer and deep cleaner for Linux, Windows, macOS and Android.**

RivaDisk is a C++20 / Qt6 reimplementation of the ideas in
[MangoDisk](https://github.com/harry0703/MangoDisk) — a safety-first disk cleaner
and space analyzer. It keeps the parts that make MangoDisk pleasant (a quiet
sidebar, treemap-based space analysis, declarative cleanup rules, previewed
deletions) and replaces the Tauri/Rust/WebView stack with a native Qt6 binary
and direct OS interfaces.

**License:** GPL-3.0-or-later. See [LICENSE](LICENSE).
**Status:** Milestone 6 — real scanning, interactive analysis, a deep-cleanup
engine backed by 291 MangoDisk-compatible TOML rules, project-artifact detection,
content-based duplicate discovery with smart keep-one selection, installed-app
inventory with leftover scanning, startup-item management, privacy cleanup,
optional AI explanations, local action history, host diagnostics, and
cross-platform CI/packaging. Every destructive path is Trash-first and
explicitly confirmed.

---

## Why another disk analyzer?

* **Native, not a web app.** Qt6 Widgets, no embedded browser, low memory use.
* **Syscall-level analysis.** Linux/Android use `openat` + `getdents64` +
  `statx` (with `fstatat64` fallback down to Android 4.4); Windows reads the NTFS
  MFT via `FSCTL_ENUM_USN_DATA` with a `FindFirstFileExW` fallback; macOS uses
  `getattrlistbulk` with APFS firmlink awareness.
* **Honest numbers.** Scans report what they could not read (permission denied,
  I/O errors, excluded mounts) instead of silently under-reporting usage.
* **Safety first.** Cleanup rules are declarative TOML, validated before use,
  measured before deletion, dry-run by default, and never follow symlinks.
* **Readable layering.** OS-specific code lives only in `platform/<os>/`; the
  core is Qt-free and testable; the UI sees interfaces only.

## Current state (M6)

| Area | State |
| --- | --- |
| CMake build (C++20 / C17, Qt6 Widgets + Concurrent + Network) | working |
| `core/` contracts: `FileNode`, `IDiskScanner`, `ICleanupEngine`, `IDuplicateFinder`, `ISystemUtils` | complete, Qt-free |
| `core/` analysis algorithms: file categories, Top-N large files, squarified treemap, sunburst layout, JSON/Markdown export | complete, Qt-free |
| `core/` cleanup: strict Schema v3 TOML loader, applicability/matcher evaluator, safety guards, shared cleanup engine | complete, Qt-free |
| `core/` M5 services: duplicate finder (size → partial xxHash → full streaming xxHash), project-artifact scanner, app/privacy/startup contracts | complete, Qt-free |
| `core/` M6 history: append-only JSONL action log with tolerant loader, Qt-free | complete, Qt-free |
| `platform/` M5 services: Linux XDG app inventory/leftovers + XDG/systemd startup + browser profiles; Windows registry app/startup + privacy profiles; macOS bundles/LaunchAgents/profiles | implemented; macOS/Windows compile gates apply |
| `platform/unix/linux/` | parallel `openat`/`getdents64`/`statx` scanner, `fstatat`/`stat64` fallback, Android storage roots; FreeDesktop Trash cleanup |
| `platform/windows/` | NTFS USN fast path + parallel `FindFirstFileExW` walker (Windows 7+); Recycle Bin cleanup |
| `platform/unix/macos/` | `getattrlistbulk` scanner + `getfsstat` volumes, APFS firmlink/dataless awareness (APPLE-only); `~/.Trash` cleanup |
| `ui/` | sidebar shell, threaded Space Analysis with interactive treemap/sunburst, Large Files table, Deep Cleanup page with project-workspace scanning, Duplicate Files page, Uninstaller/leftovers page, Startup page, Privacy page, optional AI explainer, History page, Maintenance/System Info page, Settings/About with license viewer |
| `rules/` | 291 MangoDisk Schema v3 + project-artifact TOML files with GPLv3 provenance, plus strict loader support |
| `rules/`, install, CPack | runtime rules lookup, `install` rules and TGZ/DEB/ZIP/NSIS/DragNDrop package configuration |
| CI | GitHub Actions for Linux (GCC + Qt6 + Xvfb), Windows (MSVC + Qt6, MinGW Win7+ syntax) and macOS (AppleClang + Qt6) |

The Space Analysis page is really wired: it lists the machine's volumes, runs
`IDiskScanner::scan()` on a `QtConcurrent` worker and publishes progress through
a GUI-thread bridge. Closing the page or the window cancels and joins the scan.
Real measurements from this environment: `/usr` (37,247 entries, 3.0 GiB) in
~165 ms with the debug build and four workers (~225k files/s).

M6 adds three local-first pages: **History** reads/writes an append-only JSONL
log of scans, cleanups and maintenance actions under the application data
directory; **Maintenance & System Info** shows real volumes, paths, elevation
and backend diagnostics, and offers only named safe actions (open Trash, open
app data/rules, refresh mounts, export diagnostics); **Settings & About** holds
the optional AI configuration, rules-directory status, provenance and a GPLv3
license viewer. No shell command runner or fake placeholder remains in the
sidebar.

The optional **AI explainer** is disabled by default. It uses an
OpenAI-compatible `/v1/chat/completions` endpoint through `Qt6::Network`; the
request contains only the item basename, size/type, file count and rule
metadata. File contents and full paths are never sent. JSON request building
and response parsing are pure functions covered offline by tests.

Scope limits kept explicit: the Windows USN path needs NTFS plus an elevated
process and only applies to a volume root (subdirectories fall back to the
walker); the walker does not deduplicate hardlinks; macOS sources are guarded by
`APPLE` and were not compiled in this Linux environment; Android scanning of
shared storage needs the usual `READ_EXTERNAL_STORAGE` / `MANAGE_EXTERNAL_STORAGE`
grant.

## Build

Requirements:

* CMake ≥ 3.21 and Ninja (or another generator)
* A C++20 compiler: GCC ≥ 11, Clang ≥ 15, MSVC 19.30+
* Qt6 ≥ 6.4 development packages (`Core`, `Gui`, `Widgets`, `Concurrent`, `Network`)

Debian/Ubuntu:

```bash
sudo apt install cmake ninja-build build-essential qt6-base-dev
```

Configure and build:

```bash
cmake --preset debug
cmake --build --preset debug
./build/debug/rivadisk
```

Without presets:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
```

`RIVADISK_RULES_DIR` overrides the cleanup-rule directory at runtime (the
configured default is `<source>/rules`).

Run the tests:

```bash
ctest --test-dir build/debug --output-on-failure
```

Suite (21 tests): `core_file_node`, `large_files`, `treemap_layout`,
`sunburst_layout`, `scan_export`, `history_log` (JSONL round-trip and tolerant
loading), `ai_explainer` (offline request/response serialization and privacy
checks), `duplicate_finder` (partial/full hash collision rejection, keep-one
strategies), `project_artifact` (Node/Rust/Python/CMake workspaces),
`cleanup_rules` (all 291 documents, strict keys, matcher/safety),
`cleanup_engine` (dry run, trash, permanent, no-trash refusal), `linux_services`
(app inventory, XDG cache/config leftovers, reversible autostart),
`privacy_cleaner` (categories, dry-run and Trash-first cleanup),
`platform_backend`, `ui_smoke`, `ui_treemap`, `ui_sunburst`, `ui_cleanup`
(including the M5 and M6 pages), `ui_scan`, `linux_scanner` and `linux_trash`.

Headless scan benchmark:

```bash
./build/debug/rivadisk_scan_bench /usr
./build/debug/rivadisk_scan_bench / --workers 8
```

### Windows

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
.\build\Release\rivadisk.exe
```

Qt6 must be discoverable through `CMAKE_PREFIX_PATH`, e.g.
`-DCMAKE_PREFIX_PATH=C:/Qt/6.8.2/msvc2022_64`.

The `platform/windows/` library targets Windows 7+ and imports no Windows
10-only APIs. The Qt6 GUI itself follows Qt's own platform floor (Windows 10);
linking `rivadisk_core` + `rivadisk_platform` from a native Win32 front end keeps
the scanner usable on older systems.

### macOS

```bash
cmake --preset release -DCMAKE_PREFIX_PATH="$(brew --prefix qt)"
cmake --build --preset release
./build/release/rivadisk
```

### Android

Use Qt's `qt-cmake` wrapper (it supplies the NDK toolchain and Qt host tools):

```bash
~/Qt/6.8.2/android_arm64_v8a/bin/qt-cmake -S . -B build/android \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-21 \
  -DQT_HOST_PATH=~/Qt/6.8.2/gcc_64
cmake --build build/android
```

The Linux/Android backend is selected automatically (`ANDROID` is also `UNIX`).
Shared-storage scans require the runtime storage permission; Android 4.4/32-bit
builds use the `stat64` fallback and `_FILE_OFFSET_BITS=64`.

## Platform support

| Platform | Scanner backend | Cleanup/Trash | App/startup/privacy | CI |
| --- | --- | --- | --- | --- |
| Linux | `openat` + `getdents64` + `statx`, `fstatat`/`stat64` fallback | FreeDesktop Trash | XDG/systemd/browser profiles | Ubuntu GCC + Qt6, Debug & Release, Xvfb, CPack TGZ |
| Windows | NTFS USN/MFT fast path + `FindFirstFileExW` fallback | Recycle Bin (`SHFileOperationW`) | Registry uninstall keys/Run keys/app data | MSVC + Qt6; MinGW `-D_WIN32_WINNT=0x0601` syntax gate |
| macOS | `getattrlistbulk` + `getfsstat` | `~/.Trash` | `.app` bundles/LaunchAgents/Library profiles | AppleClang + Qt6, first real macOS compile |
| Android | Linux scanner with storage permissions | platform shares (`Trash` unavailable) | not targeted in M6 | build locally with Qt `qt-cmake` |

## Packaging and CI

```bash
cmake --preset release
cmake --build --preset release
cpack --config build/release/CPackConfig.cmake -G TGZ -B package
```

`CPack` is configured for TGZ/DEB on Linux, ZIP/NSIS on Windows and
DragNDrop/TGZ on macOS. `install` places the binary, rules, license and docs;
`RIVADISK_RULES_DIR` still overrides the rules location at runtime.

The workflow at `.github/workflows/ci.yml` builds and runs `ctest` on
`ubuntu-latest`, `windows-latest` and `macos-latest`. The Windows job also runs
a MinGW syntax-only check over `platform/windows/*.cpp` with
`-D_WIN32_WINNT=0x0601 -Wall -Wextra -Wpedantic -Wshadow`.

## Layout

```text
RivaDisk/
├── CMakeLists.txt          # targets + platform selection
├── CMakePresets.json
├── ARCHITECTURE.md         # upstream analysis, design, feature mapping
├── core/                   # Qt-free contracts and value types
├── platform/unix/linux/    # Linux + Android scanner/system utils
├── platform/unix/macos/    # macOS scanner/system utils (APPLE only)
├── platform/windows/       # Windows 7+ NTFS/USN scanner/system utils
├── ui/                     # Qt6 Widgets shell, optional AI, history/maintenance
├── rules/                  # 291 imported Schema v3/project-artifact rules
├── third_party/            # vendored toml++ 3.5.2 and xxHash 0.8.3
├── .github/workflows/      # Linux/Windows/macOS CI
├── tools/                  # headless scan benchmark
└── tests/                  # core, platform, scanner and UI tests
```

The target graph is `rivadisk_core → rivadisk_platform → rivadisk_ui →
rivadisk`, with exactly one platform library compiled per build.

## Roadmap

| Milestone | Deliverable |
| --- | --- |
| M1 ✅ | Architecture, CMake targets, interfaces, platform stubs, Qt6 shell. |
| **M2 ✅** | Linux/Android, Windows and macOS scanners, threaded UI with live progress/cancel, coverage UI. |
| **M3 ✅** | Interactive treemap/sunburst drill-down, Top-N large files with filters, file categories, in-session history, JSON/Markdown export, file-manager reveal. |
| **M4 ✅** | 291 MangoDisk-compatible rules with GPLv3 provenance, strict TOML loader, matcher/applicability engine, dry-run planner, protected-root guards, Trash/permanent execution, verification and Deep Cleanup UI. |
| **M5 ✅** | Content-based duplicate finder with smart selection, project-artifact scanner wired to the cleanup page, installed-app inventory with leftover scanning, reversible startup management, privacy cleanup, and their Qt pages. |
| **M6 ✅** | Optional OpenAI-compatible AI file/rule explainer (metadata only, disabled by default), local JSONL action history, Maintenance/System Info page with safe triggers, polished Settings/About with GPLv3 viewer, install/CPack and 3-runner CI. |
| M7 | History comparison, localization, elevated helper for SYSTEM/root-owned data, deeper package-manager uninstall, AppImage/MSI polish, headless CLI. |

## Credits and license

RivaDisk is licensed under the **GNU General Public License v3.0 or later**.

It is inspired by **[MangoDisk](https://github.com/harry0703/MangoDisk)**
(GPL-3.0) by harry0703 and contributors. MangoDisk established the feature set,
the declarative cleanup-rule vocabulary and the safety model this project
follows. No MangoDisk source code is included in this milestone; see
`ARCHITECTURE.md` for the mapping and provenance notes.

Qt is a trademark of The Qt Company Ltd. RivaDisk uses Qt under the GPLv3 option.
