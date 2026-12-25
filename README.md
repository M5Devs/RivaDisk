# RivaDisk

**A fast, native disk space analyzer and deep cleaner for Linux and Windows.**

RivaDisk is a C++20 / Qt6 reimplementation of the ideas in
[MangoDisk](https://github.com/harry0703/MangoDisk) — a safety-first disk cleaner
and space analyzer. It keeps the parts that make MangoDisk pleasant (a quiet
sidebar, treemap-based space analysis, declarative cleanup rules, previewed
deletions) and replaces the Tauri/Rust/WebView stack with a native Qt6 binary
and direct OS interfaces.

**License:** GPL-3.0-or-later. See [LICENSE](LICENSE).
**Status:** Milestone 1 — architecture, core interfaces and a buildable UI
skeleton. Scanning, cleanup and duplicate detection are deliberately stubbed.

---

## Why another disk analyzer?

* **Native, not a web app.** Qt6 Widgets, no embedded browser, low memory use.
* **Syscall-level analysis.** Linux uses `getdents64` / `statx`; Windows will
  read the NTFS MFT via `FSCTL_ENUM_USN_DATA` instead of walking directories.
* **Honest numbers.** Scans report what they could not read (permission denied,
  I/O errors, excluded mounts) instead of silently under-reporting usage.
* **Safety first.** Cleanup rules are declarative TOML, validated before use,
  measured before deletion, dry-run by default, and never follow symlinks.
* **Readable layering.** OS-specific code lives only in `platform/<os>/`; the
  core is Qt-free and testable; the UI sees interfaces only.

## Current state (M1)

| Area | State |
| --- | --- |
| CMake build (C++20 / C17, Qt6 Widgets) | working |
| `core/` contracts: `FileNode`, `IDiskScanner`, `ICleanupEngine`, `IDuplicateFinder`, `ISystemUtils` | complete |
| `platform/unix/` | volume/home/temp/elevation/template expansion implemented; scanner, cleanup and duplicates stubbed |
| `platform/windows/` | Win32 volumes/home/temp/elevation/template expansion implemented; MFT scanner, cleanup and duplicates stubbed |
| `ui/` | sidebar shell, Space Analysis page, backend diagnostics, planned-feature pages |
| `rules/` | schema documented, one sample rule, loader arrives in M3 |

The Space Analysis page is really wired: it lists the machine's volumes from the
platform backend and calls `IDiskScanner::scan()`. The stub answers
`E_NOT_IMPLEMENTED`, which the page displays verbatim — no fake scan data.

## Build

Requirements:

* CMake ≥ 3.21 and Ninja (or another generator)
* A C++20 compiler: GCC ≥ 11, Clang ≥ 15, MSVC 19.30+
* Qt6 ≥ 6.4 development packages (`Core`, `Gui`, `Widgets`)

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

### Windows

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
.\build\Release\rivadisk.exe
```

Qt6 must be discoverable through `CMAKE_PREFIX_PATH`, e.g.
`-DCMAKE_PREFIX_PATH=C:/Qt/6.8.2/msvc2022_64`.

## Layout

```text
RivaDisk/
├── CMakeLists.txt          # targets + platform selection
├── CMakePresets.json
├── ARCHITECTURE.md         # upstream analysis, design, feature mapping
├── core/                   # Qt-free contracts and value types
├── platform/unix/          # POSIX backend (stubs for M2–M4)
├── platform/windows/       # Win32/NTFS backend (stubs for M2–M4)
├── ui/                     # Qt6 Widgets shell
├── rules/                  # declarative cleanup rules (schema + sample)
└── tests/                  # dependency-free core tests
```

The target graph is `rivadisk_core → rivadisk_platform → rivadisk_ui →
rivadisk`, with exactly one platform library compiled per build.

## Roadmap

| Milestone | Deliverable |
| --- | --- |
| M1 | Architecture, CMake targets, interfaces, platform stubs, Qt6 shell. |
| M2 | Parallel Linux scanner (`getdents64`/`statx`) and Windows MFT reader, treemap/sunburst, coverage UI, export. |
| M3 | TOML rule loader, matcher engine, dry-run planner, safe deleter, history. |
| M4 | Duplicate finder with hash cache and smart selection. |
| M5 | Uninstaller, startup manager, privacy cleaner, elevated helper. |
| M6 | History comparison, localization, packaging, headless CLI. |

## Credits and license

RivaDisk is licensed under the **GNU General Public License v3.0 or later**.

It is inspired by **[MangoDisk](https://github.com/harry0703/MangoDisk)**
(GPL-3.0) by harry0703 and contributors. MangoDisk established the feature set,
the declarative cleanup-rule vocabulary and the safety model this project
follows. No MangoDisk source code is included in this milestone; see
`ARCHITECTURE.md` for the mapping and provenance notes.

Qt is a trademark of The Qt Company Ltd. RivaDisk uses Qt under the GPLv3 option.
