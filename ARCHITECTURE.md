# RivaDisk Architecture

> **Status: Milestone 1 (analysis & core skeleton).** This document records what
> MangoDisk does, how RivaDisk reproduces those features in C/C++ and Qt6, and
> what is intentionally still a stub. RivaDisk is licensed GPL-3.0-or-later,
> the same license as its upstream inspiration, so rule data and design ideas
> can be shared without a license conflict.

---

## 1. Upstream analysis: MangoDisk

MangoDisk (`https://github.com/harry0703/MangoDisk`, GPL-3.0, ~7.6k stars) is a
Tauri 2 desktop application: a Vue 3 + TypeScript frontend in `src/`, a Rust
workspace in `src-tauri/`, and declarative TOML policy in
`src-tauri/crates/mangodisk-core/rules/`.

### 1.1 Rust crate layout

| Crate | Role |
| --- | --- |
| `mangodisk-core` | Feature logic: storage analysis, cleanup rules/planners, duplicates, privacy, startup, uninstall, history, reporting, AI prompts. |
| `mangodisk-platform` | OS adapters: `linux/`, `macos/`, `windows/`, plus shared system-resource probes (CPU/GPU/disk/SMART). |
| `mangodisk-privileged` + `-privileged-protocol` | Out-of-process elevated helper (Windows) speaking a versioned protocol. |
| `mangodisk-cli` | Headless entry point over the same core. |

Key seams in `mangodisk-core`:

* `storage/analysis/` — walker, allocation, hierarchy, coverage/omissions,
  remainder pagination, deletion, export (JSON + Markdown, schema v5).
* `storage/duplicates/` — size buckets, hash cache, smart "keep one copy" selection.
* `storage/large_files/` — projection over the same scan index.
* `cleanup/` — rule catalog, matcher, planner, measurement, execution,
  exclusions, custom sessions.
* `privacy/`, `startup/`, `applications/`, `system_settings/`,
  `system_maintenance/`, `history/`, `reporting/`.

Tauri exposes 26 command modules (`src-tauri/src/commands/*.rs`), one per page,
and the frontend keeps one Pinia store per feature (`src/stores/*.ts`).

### 1.2 Feature inventory

1. **Deep cleanup** — caches, logs, browser data, developer toolchains, container
   build caches, AI model stores, project build artifacts; per-item selection
   with a pre-clean space estimate and a result dialog.
2. **Large files** — top-N list from the analysis index.
3. **Duplicate files** — content-exact grouping with smart selection.
4. **Disk space analysis** — treemap *and* sunburst charts, depth control,
   drill-down folder pane, detail table, coverage/omission reporting, scan
   history comparison, export to JSON/Markdown.
5. **Privacy cleanup** — browser history/cookies/cache, recent items, clipboard.
6. **Application uninstall** — app + leftover locations, running-process guards.
7. **Startup management** — launch agents/daemons (macOS), Run keys/services
   (Windows), XDG autostart (Linux).
8. **System optimization & maintenance** — settings toggles and repair scripts.
9. **History** — every cleanup/change with recovered bytes.
10. **Live system monitoring** — CPU/GPU/memory/network/disk, tray/floating panel.
11. **AI explanations** — per-item prompt templates under
    `mangodisk-core/src/ai/prompts/*.toml`.

### 1.3 Declarative cleanup rules

291 TOML files ship today:

| Scope | Count |
| --- | --- |
| `filesystem/linux/{application,system}` | 21 + 6 |
| `filesystem/macos/*` | 134 |
| `filesystem/windows/*` | 99 |
| `project-artifacts/*` | 31 |

Filesystem rules use schema version 3:

```toml
id = "system.user-temp"
schema_version = 3
rule_version = 1
platform = "linux"
category = "system"          # system | browser | application | development | ai | container
risk = "safe"                # safe | recoverable | highImpact
default_selected = true
recommended_selected = false
required_stopped_processes = []

[[applicability]]            # anyRootExists | pathExists | applicationInstalled |
kind = "anyRootExists"       # executableAvailable | applicationVersion | systemVersion |
                             # fileSystemIn | capabilityAvailable | processRunning |
                             # anyOf | allOf | not

[[roots]]
template = "${temp}"         # home, temp, local_app_data, roaming_app_data, system_root,
                             # program_files, program_data, user_library,
                             # application_support, darwin_user_cache
verified_rebuildable = true  # static | childDirectories + child_names/prefixes/suffixes

[matcher]
kind = "allOf"               # all | nameEquals | nameGlob | extensionIn | pathSegmentIn |
items = [                    # olderThan | largerThan | smallerThan | maxDepth |
  { kind = "olderThan", days = 7 },          # allOf | anyOf | not
  { kind = "not", item = { kind = "extensionIn", values = ["db"] } },
]

[execution]
kind = "deleteMatchingContents"   # or deleteWholeRoot
requires_app_close = false

[verification]
lifecycle = "verified"            # candidate | verified
evidence = "..."
verified_at = "2026-09-17"
verified_platform = "linux"
references = ["https://..."]
```

Project-artifact rules (schema 1) match a marker file (`CMakeLists.txt`,
`Cargo.toml`, `package.json`, ...) and list rebuildable relative directories
(`build/`, `target/`, `node_modules/`).

The safety model is encoded in the schema, enforced by Rust validation and
re-checked at runtime: roots must be disposable, matchers default to
all/age-gated, execution is dry-run first, and incomplete inventories block
deletion.

### 1.4 Analysis result contract

```text
AnalysisResult
├── policyVersion, scanMode (standard | fast), scanId, root, scannedAtMs
├── totalBytes, totalEntryCount, skippedCount, truncated
├── coverage { omissions{permissionDenied, readErrors, excluded, linkOrMount, other}, elevated }
├── entries[]        DirectoryEntryInfo: name, path, bytes, fileCount, isDirectory,
│                    modifiedAtMs, sizeStatus(complete|partial|unavailable),
│                    contentFingerprint, deletionProtection
└── directoryHierarchy[]  AnalysisDirectoryNode: bytes, fileCount, children[], files[]
```

Remainder pages (`AnalysisRemainderPage`) paginate the children that do not fit
in the chart/list budget. Exports never re-read the filesystem: they project the
retained snapshot, with depth 1..6 and 200/500/1000/2000/all entry budgets.

### 1.5 UI shell

`md-app-shell.vue` + `md-sidebar.vue` define a fixed left rail with grouped
navigation, then a single main view:

| Group | Pages |
| --- | --- |
| Storage | Deep Cleanup (start page), Large Files, Duplicate Files, Space Analysis |
| Privacy | Privacy Cleanup |
| System | Uninstall, Startup Items, Optimization, Maintenance |
| Footer | History, Settings |

Pages are lazily loaded chunks; long operations get an overlay with progress and
cancellation; destructive actions use dedicated confirmation dialogs. Analysis
shows a scope selector + scan button + two panes (ranked folder list, chart),
with the coverage notice below the chart.

### 1.6 Platform adapters worth copying in spirit

* **Linux** (`mangodisk-platform/src/linux/analysis.rs`): `openat`/`getdents`
  directory tasks on a work stack, parallel workers, omission accounting,
  `AtomicBool` cancellation, aggregated per-directory summaries.
* **Windows**: MFT/USN-based file layout, registry inventory, MSI/AppX/Run-key
  uninstall and startup, elevated helper process for SYSTEM-owned data.
* **macOS**: `FTS`/`getattrlistbulk`, allocated-content accounting, launchd
  enumeration, bundle identity.

---

## 2. RivaDisk design

### 2.1 Goals and non-goals

**Goals**

* Native C++20/Qt6 binary with no web view, no Node runtime, low RSS.
* Strict separation: OS/syscall code only under `platform/<os>/`.
* Safety-first cleanup: dry-run by default, coverage reporting, never guess.
* Rule data stays declarative TOML so adding a cache target needs no rebuild.
* Same GPL-3.0-or-later license, with credit to MangoDisk.

**Non-goals for M1**

* No real filesystem scanning, deleting, hashing or TOML parsing.
* No tray/floating monitor, no AI explanations, no localization yet.

### 2.2 Layer diagram

```text
┌──────────────────────────── ui/ (Qt6 Widgets) ────────────────────────────┐
│ MainWindow · Sidebar · AnalysisPage · TreemapView · PlaceholderPage       │
│                 ▲ interfaces only                    │ createPlatformFactory
└─────────────────┼────────────────────────────────────┼────────────────────┘
┌─────────────────┴───── core/ (Qt-free, C++20) ───────┴────────────────────┐
│ Types · FileNode · Formatting · CleanupTypes · DuplicateTypes ·           │
│ SystemTypes · IDiskScanner · ICleanupEngine · IDuplicateFinder ·          │
│ ISystemUtils · IPlatformFactory                                          │
└─────────────────▲────────────────────────────────────▲────────────────────┘
        ┌─────────┴──────────┐              ┌──────────┴──────────┐
        │ platform/unix/     │              │ platform/windows/   │
        │ getdents64 + statx │              │ FSCTL_ENUM_USN_DATA │
        │ statvfs, /proc     │              │ Win32 volumes, ACLs │
        └────────────────────┘              └─────────────────────┘
```

`core/` includes no Qt and no `<windows.h>`/`<sys/*>` header. `ui/` includes no
platform header; it receives `std::unique_ptr<IPlatformFactory>` from
`rivadisk::createPlatformFactory()`, which is defined exactly once by the
platform library chosen in `CMakeLists.txt` (`WIN32` → `platform/windows/`,
`UNIX` → `platform/unix/`).

### 2.3 Feature mapping

| MangoDisk feature | RivaDisk milestone | Core contract | Platform hook |
| --- | --- | --- | --- |
| Space analysis (treemap/sunburst) | M2 | `IDiskScanner`, `ScanResult`, `FileNode` | Linux `getdents64`/`statx`; Windows MFT |
| Coverage / omissions | M2 | `ScanCoverage` | per-`errno`/`GetLastError` mapping |
| Large files | M2 (view over scan) | `FileNode` + UI projection | — |
| Deep cleanup + TOML rules | M3 | `ICleanupEngine`, `CleanupRule` | template roots per OS |
| Duplicate finder | M4 | `IDuplicateFinder` | statx inode / `FILE_ID_INFO` |
| Uninstaller, startup, privacy | M5 | new `IApplicationInventory`, `IStartupManager`, `IPrivacyCleaner` | registry/launchd/XDG |
| History, export (JSON/Markdown) | M6 | `IHistoryStore`, exporter | — |
| Live monitoring | later | `ISystemMonitor` | per-OS counters |

### 2.4 Data model

`FileNode` is a value-semantics tree:

| Field | Meaning |
| --- | --- |
| `name`, `path`, `kind` | identity (`Directory`, `RegularFile`, `Symlink`, `Special`) |
| `size` | logical bytes; directories hold the recursive total |
| `allocatedSize` | on-disk footprint (block/sparse aware) |
| `fileCount` | recursive non-directory count |
| `modifiedAtUnixNs` | `0` when the backend cannot supply it |
| `children` | `std::vector<FileNode>` |

`recomputeAggregates()` is bottom-up and idempotent; `sortChildrenBySize()` is a
stable descending sort by allocated bytes. Both are covered by the CTest in
`tests/core_file_node_test.cpp`.

Results carry `ScanResult::coverage` rather than pretending a partial scan is
complete. `truncated` is reserved for UI row budgets, matching MangoDisk's
`truncated` flag.

### 2.5 Threading and cancellation

Backends expose *blocking* `scan()` methods plus a `requestCancel()` flag. This
keeps them usable from a CLI, a test and a Qt worker:

```text
GUI thread                     Worker (QThreadPool)             Backend
──────────                     ────────────────────             ───────
scanRequested ───────────────▶ ScannerTask::run ──────────────▶ IDiskScanner::scan
                               progress → queued signal ◀────── ScanProgress
cancelRequested ──────────────▶ requestCancel()  ──────────────▶ atomic flag
                               result   → queued signal ◀────── ScanResult
```

Rules: no widget touch from a worker, progress coalesced to ≤10 Hz, cancellation
checked once per directory batch, and a cancelled scan returns partial results
with `cancelled = true` instead of throwing.

### 2.6 Cleanup rule pipeline (M3 target)

```text
rules/<os>/<category>/*.toml
  → TOML document model (toml++)
  → schema validation (unknown keys rejected, root template validated)
  → CleanupRule (core/CleanupTypes.hpp)
  → applicability evaluation (ISystemUtils capabilities + paths)
  → scan: measure roots, apply matcher tree, emit CleanupItem
  → CleanupPlan (dry-run preview, per-item checkboxes)
  → execute: re-validate identity, delete bottom-up, never follow symlinks
  → CleanupOutcome (released bytes, failures with stage + reason)
```

Safety invariants are enforced in the engine, not the UI:

1. Dry-run unless the caller explicitly clears `CleanupRequest::dryRun` *and*
   the UI recorded a confirmation.
2. Roots are expanded through `ISystemUtils::resolvePathTemplate`; unknown
   variables make the rule unavailable, never `$HOME`-guessed.
3. Protected paths (home root, `/`, `C:\Windows`, user documents) are refused.
4. Symlinks and mount points are never traversed during deletion.
5. Existing rules keep MangoDisk's `risk` vocabulary so imported rule data maps
   1:1.

### 2.7 Duplicate strategy (M4 target)

1. Group files by exact size (skip `< minimumFileSize`).
2. Hash only groups with ≥2 members, reading a 64 KiB prefix first, then full
   content (BLAKE3) with a bounded cache keyed by device+inode.
3. Hard links are collapsed into one entry so a "duplicate" is never just the
   same inode twice.
4. Smart selection keeps the oldest copy outside temporary directories and marks
   the rest as reclaimable.

### 2.8 UI composition (M1)

```text
QMainWindow
├── Sidebar (QFrame, 236 px)
│   ├── brand block        "RivaDisk" + version
│   ├── group Storage      Space Analysis · Deep Cleanup · Large Files · Duplicate Files
│   ├── group Privacy      Privacy Cleanup
│   ├── group System       Uninstaller · Startup Items · Optimization · Maintenance
│   └── footer             History · Settings
├── QStackedWidget
│   ├── AnalysisPage        scope row + scan button + folder tree + treemap
│   ├── PlaceholderPages    planned-feature notes per milestone
│   └── AboutPage           backend identity, capabilities, license credit
└── QStatusBar              backend id · privilege level · GPLv3
```

`AnalysisPage` is the only page wired to a backend in M1. It lists real volumes
from `ISystemUtils::volumes()` (from `/proc/self/mounts` + `statvfs`) and calls
`IDiskScanner::scan()`; the stub answers `E_NOT_IMPLEMENTED`, which is rendered
verbatim in the message bar. That proves the full UI → core → platform path
without faking scan data.

Theming is a single Qt style sheet (`ui/Theme.cpp`) with the neutral dark
palette and card-style panels MangoDisk uses; no external assets are required.

### 2.9 Platform backend status (M1)

| Capability | `platform/unix` | `platform/windows` |
| --- | --- | --- |
| Volume enumeration | implemented (`/proc/self/mounts`, `statvfs`) | implemented (`GetLogicalDriveStringsW`) |
| Home/temp, template expansion | implemented (`HOME`, `TMPDIR`, XDG) | implemented (`USERPROFILE`, `GetTempPathW`) |
| Elevation state | implemented (`geteuid`) | implemented (`TokenElevation`) |
| Capability flags | implemented (`uname`) | implemented (registry build) |
| Disk scanning | `E_NOT_IMPLEMENTED` (M2) | `E_NOT_IMPLEMENTED` (M2) |
| Cleanup engine | empty rule set, `E_NOT_IMPLEMENTED` (M3) | same |
| Duplicate finder | `E_NOT_IMPLEMENTED` (M4) | same |

### 2.10 Milestones

| Milestone | Scope |
| --- | --- |
| **M1 (this)** | Architecture, CMake targets, core contracts, both platform stubs, Qt6 shell, verified build. |
| M2 | Linux `getdents64`/`statx` parallel scanner + Windows MFT reader, treemap/sunburst rendering, coverage badges, export. |
| M3 | TOML rule loader + validator, applicability/matcher engine, dry-run planner, native deleter, result history. |
| M4 | Duplicate finder with hash cache and smart selection. |
| M5 | Uninstaller, startup manager, privacy cleaner, elevated helper process. |
| M6 | History/compare, localization, packaging (AppImage/DEB, MSI), CLI. |

### 2.11 Build and layout

```text
RivaDisk/
├── CMakeLists.txt
├── CMakePresets.json
├── ARCHITECTURE.md
├── README.md
├── LICENSE                     GPL-3.0
├── core/                       OS-agnostic contracts and value types
│   ├── ApplicationInfo.hpp
│   ├── CleanupTypes.hpp
│   ├── DuplicateTypes.hpp
│   ├── FileNode.{hpp,cpp}
│   ├── Formatting.{hpp,cpp}
│   ├── ICleanupEngine.hpp
│   ├── IDiskScanner.hpp
│   ├── IDuplicateFinder.hpp
│   ├── IPlatformFactory.hpp
│   ├── ISystemUtils.hpp
│   ├── Paths.{hpp,cpp}
│   ├── SystemTypes.hpp
│   └── Types.hpp
├── platform/
│   ├── unix/                   Unix* classes + factory
│   └── windows/                Windows* classes + factory
├── ui/                         Qt6 Widgets shell
├── rules/
│   ├── README.md
│   └── linux/system/user-temp.toml
└── tests/
    └── core_file_node_test.cpp
```

Target graph:

```text
rivadisk_core (STATIC, Qt-free)
     ▲                      ▲
rivadisk_platform (STATIC)  │
     ▲                      │
rivadisk_ui (STATIC, Qt6) ──┘
     ▲
  rivadisk (executable, WIN32/MACOSX_BUNDLE)
```

CMake picks the platform directory once:

```cmake
if(WIN32)
  set(RIVADISK_PLATFORM_SOURCES platform/windows/...)
elseif(UNIX)
  set(RIVADISK_PLATFORM_SOURCES platform/unix/...)
else()
  message(FATAL_ERROR "RivaDisk requires a WIN32 or UNIX platform backend")
endif()
```

### 2.12 Licensing and provenance

* RivaDisk is GPL-3.0-or-later; `LICENSE` holds the verbatim GPLv3 text.
* MangoDisk is GPL-3.0 and is credited as the upstream inspiration in
  `README.md` and the About page.
* M1 contains no MangoDisk source code. The rule vocabulary and JSON field names
  were studied for interoperability; any TOML rule files imported later remain
  GPL-3.0 and must keep their provenance notice.
* Third-party code planned: Qt6 (LGPLv3/GPLv3), toml++ (MIT) for M3. Both are
  license-compatible with GPLv3; Qt6 is used dynamically.
