# RivaDisk Architecture

> **Status: Milestone 8 (native Android application, Qt-free JNI).**
> This document records what MangoDisk does, how RivaDisk reproduces those
> features in C/C++ and Qt6, and what is intentionally still a stub. RivaDisk is
> licensed GPL-3.0-or-later, the same license as its upstream inspiration, so
> rule data and design ideas can be shared without a license conflict.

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
* A native Android front end (Gradle + Kotlin/Java + NDK) that reuses the same
  Qt-free scanner/duplicate core rather than duplicating it in Java.
* Strict separation: OS/syscall code only under `platform/<os>/`.
* Safety-first cleanup: dry-run by default, coverage reporting, never guess.
* Rule data stays declarative TOML so adding a cache target needs no rebuild.
* Same GPL-3.0-or-later license, with credit to MangoDisk.

**Non-goals after M8**

* Package-manager uninstallation is still driven by the native package tool,
  not reimplemented; RivaDisk inventories apps and scans leftovers safely.
* No elevated helper, tray/floating monitor, live system monitor, localization
  or headless CLI yet. The optional AI explainer is deliberately narrow:
  metadata-only questions, no chat history and no file-content upload.
* The Qt6/History/AI/Settings surfaces remain the full-featured desktop UI; the
  M7 Win32 and M8 Android frontends intentionally cover analysis, cleanup,
  duplicates and app/startup management, not the AI settings or JSONL history
  pages.
* Android cleanup in M8 deliberately targets the application's own cache and
  code-cache directories. It does not yet execute the desktop TOML rule engine
  or touch `/data/system`; those require root and a separate privilege model.
* Android app inventory/startup uses the platform PackageManager. It is not a
  rewrite of the Linux XDG inventory; it is the platform-correct Android view.

### 2.2 Layer diagram

```text
┌──────────────────────────── ui/ (Qt6 Widgets) ────────────────────────────┐
│ MainWindow · Sidebar · AnalysisPage · TreemapView · SunburstView ·         │
│ LargeFilesPage · DuplicatesPage · UninstallerPage · StartupPage ·          │
│ PrivacyPage · HistoryPage · MaintenancePage · AboutPage · ScanStore        │
│ AiExplainer · AiExplainDialog (optional, metadata-only)                     │
│                 ▲ interfaces only                    │ createPlatformFactory
└─────────────────┼────────────────────────────────────┼────────────────────┘
┌─────────────────┴───── core/ (Qt-free, C++20) ───────┴────────────────────┐
│ Types · FileNode · Formatting · CleanupTypes · DuplicateTypes ·           │
│ SystemTypes · FileCategories · LargeFiles · TreemapLayout ·               │
│ SunburstLayout · ScanExport · IDiskScanner · ICleanupEngine ·              │
│ IDuplicateFinder · ProjectArtifactScanner · IAppManager ·                  │
│ IStartupManager · IPrivacyCleaner · ITrashService · ISystemUtils ·         │
│ IPlatformFactory · HistoryLog (JSONL action history)                      │
└─────────────────▲────────────────────────────────────▲────────────────────┘
   ┌───────────────────────┐  ┌───────────────────────┐  ┌───────────────────────┐
   │ platform/unix/linux   │  │ platform/unix/macos   │  │ platform/windows      │
   │ openat + getdents64   │  │ getattrlistbulk       │  │ FSCTL_ENUM_USN_DATA   │
   │ statx → fstatat/stat64│  │ getfsstat, firmlinks  │  │ FindFirstFileExW      │
   └───────────────────────┘  └───────────────────────┘  └───────────────────────┘
```

Two parallel frontends sit beside `ui/`: `win32/` includes only Win32 headers
and links `rivadisk_core` + `rivadisk_platform` directly with no Qt dependency;
`android/` is a Gradle application whose Java/Kotlin UI calls a small JNI bridge
(`android/app/src/main/cpp/rivadisk_jni.cpp`) that links the same Qt-free core
and `platform/unix/linux/` scanner/duplicate engine. No scanning or duplicate
algorithm is reimplemented in Java or Kotlin.

`core/` includes no Qt and no `<windows.h>`/`<sys/*>` header. `ui/` includes no
platform header; it receives `std::unique_ptr<IPlatformFactory>` from
`rivadisk::createPlatformFactory()`, which is defined exactly once by the
platform library chosen in `CMakeLists.txt` (`WIN32` → `platform/windows/`,
`APPLE` → `platform/unix/macos/`, `UNIX` → `platform/unix/linux/`, which also
covers Android).

### 2.3 Feature mapping

| MangoDisk feature | RivaDisk milestone | Core contract | Platform hook |
| --- | --- | --- | --- |
| Space analysis (treemap/sunburst) | M3 ✅ | `IDiskScanner`, `ScanResult`, `FileNode`, `TreemapLayout` | Linux `getdents64`/`statx`; Windows MFT/USN; macOS `getattrlistbulk` |
| Coverage / omissions | M2 ✅ | `ScanCoverage` | per-`errno`/`GetLastError` mapping |
| Large files | M3 ✅ | `LargeFiles` (bounded min-heap) | file metadata from the scan |
| File categories / color coding | M3 ✅ | `FileCategories` | — |
| Scan export (JSON/Markdown) | M3 ✅ | `ScanExport` | — |
| Deep cleanup + TOML rules | M4 | `ICleanupEngine`, `CleanupRule` | template roots per OS |
| Duplicate finder | M5 ✅ | `IDuplicateFinder`, `DuplicateTypes` | streaming xxHash over include roots |
| Project build artifacts | M5 ✅ | `ProjectArtifactScanner`, `ProjectArtifactRule` | relative/descendant artifact matching |
| Uninstaller / application inventory | M5 ✅ | `IAppManager`, `InstalledApp`, `AppLeftover` | XDG `.desktop`, macOS bundles, registry uninstall keys |
| Startup items | M5 ✅ | `IStartupManager`, `StartupEntry` | XDG/systemd, registry Run, LaunchAgents |
| Privacy cleanup | M5 ✅ | `IPrivacyCleaner`, `PrivacyTypes` | browser profile/config roots and recent-file stores |
| Native Win32 UI | M7 ✅ | `win32/Win32App`, `win32/Win32Treemap` | `win32/` + standard Win32 DLLs, no Qt |
| Native Android UI | M8 ✅ | `RivaNativeBridge`, Kotlin fragments, `TreemapCanvasView` | JNI → `LinuxDiskScanner`/`LinuxDuplicateFinder`; PackageManager for app/startup views |
| Optional AI explanations | M6 ✅ | `ui/AiExplainer`, pure metadata/request/response helpers | OpenAI-compatible HTTP(S) endpoint via Qt6::Network |
| Action history | M6 ✅ | `HistoryLog` (append-only JSONL) | application data directory |
| Maintenance / system info | M6 ✅ | `ISystemUtils`, `ITrashService::location()` | open Trash/app data/rules; refresh mounts; export diagnostics |
| History comparison | M9 | `IHistoryStore` | — |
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

### 2.6 Cleanup rule pipeline (M4 implemented)

```text
rules/<os>/<category>/*.toml
  → toml++ document model (vendored third_party/toml++, MIT)
  → RuleLoader: Schema v3 cleanup + Schema v1 project-artifact validation
  → CleanupRule / ProjectArtifactRule (core/CleanupTypes.hpp)
  → RuleEvaluator: applicability gates + root-template expansion
  → scan: walk roots, apply the matcher tree, emit CleanupItem
  → CleanupPage: dry-run preview, per-item checkboxes, verification details
  → execute: re-validate identity, move to Trash or delete bottom-up,
             skip every symlink, never follow mount points
  → CleanupOutcome: released bytes, free-space snapshot, failures with
                    stage + reason, post-cleanup verification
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

### 2.7 Duplicate strategy (M5 implemented)

1. Group files by exact size (skip `< minimumFileSize`).
2. Hash only groups with ≥2 members, using xxHash64 over a 4 KiB prefix plus
   4 KiB suffix, then stream the full file in 1 MiB chunks.
3. A byte-for-byte comparison verifies every full-hash bucket before a group is
   emitted, so a hash collision never becomes a deletion suggestion.
4. Smart selection supports newest, oldest and shortest-path keep strategies and
   always leaves at least one copy in each group.

### 2.8 UI composition (M6)

```text
QMainWindow
├── Sidebar (QFrame, 236 px)
│   ├── brand block        "RivaDisk" + version
│   ├── group Storage      Space Analysis · Deep Cleanup · Large Files · Duplicate Files
│   ├── group Privacy      Privacy Cleanup
│   ├── group System       Uninstaller · Startup Items · Maintenance
│   └── footer             History · Settings
├── QStackedWidget
│   ├── AnalysisPage        scope + history/export + folder tree + chart stack
│   ├── CleanupPage         rule categories, project workspace, details, Trash/dry-run
│   ├── DuplicatesPage      grouped files, keep strategy, Trash
│   ├── UninstallerPage     app inventory + leftover Trash
│   ├── StartupPage         reversible per-user startup toggles
│   ├── PrivacyPage         category selection, close-browser warning, Trash
│   ├── LargeFilesPage      Top-N table, category/min-size/search filters
│   ├── HistoryPage         JSONL action history, refresh/clear, open log folder
│   ├── MaintenancePage     volumes, paths, elevation, trash, export diagnostics
│   └── AboutPage           AI settings, backend identity, rules, GPLv3 viewer
└── QStatusBar              backend id · privilege level · GPLv3
```

`AnalysisPage` lists real volumes from `ISystemUtils::volumes()` and runs
`IDiskScanner::scan()` on a `QtConcurrent` worker. Progress is published through
a `ScanBridge` object that lives in the GUI thread: the worker posts copies of
`ScanProgress` with `QMetaObject::invokeMethod(..., Qt::QueuedConnection)`, so no
scan data is read from two threads. The page refreshes the live summary every
200 ms, supports Cancel, shows partial results after cancellation, and joins the
worker in its destructor before `MainWindow` releases the scanner.

The M3 chart area is a `QStackedWidget` holding a cached squarified `TreemapView`
and a concentric `SunburstView`. Both share the same `FileNode` pointers, support
hover tooltips, single-click selection synchronized with the folder tree, and
double-click drill-down. Breadcrumb links, Up/Reset, and the tree all call the
same zoom path, so the two charts never disagree. A `ScanStore` shares the
immutable latest `ScanResult` with `LargeFilesPage`; selecting an older scan from
the history combo swaps the same snapshot into both pages without rescanning.
Exports project the retained snapshot to JSON or Markdown; they never touch the
filesystem again. `CleanupPage` loads the platform-filtered catalog, runs
`ICleanupEngine::scanRules()` on a worker, groups measured roots by category and
shows each rule's verification evidence. The default action is Move to Trash;
permanent deletion is gated by a typed `DELETE` confirmation and every execution
is re-validated against the same safety guards in core. `ISystemUtils::openInFileManager()` reveals a file or folder
through `xdg-open` (Linux), `open`/`-R` (macOS), or `ShellExecuteW` (Windows).

M6 removes the last visible placeholders. `HistoryPage` owns a `HistoryLog`
backed by `applicationDataDirectory()/history.jsonl`; the analysis page records
successful, failed and cancelled scans, the cleanup page records dry runs and
executions, and maintenance actions append their own entries. The maintenance
page reads real `ISystemUtils::volumes()` and `ITrashService::location()` data;
its buttons are limited to opening known local folders, refreshing mounts and
exporting a diagnostics text file, each recorded in history. Settings exposes the
AI configuration, rules directory, capabilities, upstream provenance and the
GPLv3 text loaded from `LICENSE`.

### 2.8.1 Optional AI explainer (M6)

`ui/AiExplainer` is Qt-only and never enters `core/` or `platform/`. Its pure
functions are unit-tested offline:

* `aiMetadata()` emits only the basename, type, size, file count, rule id,
  category, risk and source. It never emits the full path or file contents.
* `aiRequestBody()` wraps that object in a two-message OpenAI-compatible chat
  request with `stream=false`.
* `aiParseResponse()` accepts `choices[0].message.content`,
  `choices[0].text` and `output_text`, and maps HTTP/error JSON into a safe
  failure.
* `AiExplainer` owns one `QNetworkAccessManager`; it applies a 45 s transfer
  timeout and an `Authorization: Bearer` header only when a key is configured.
  Settings are local `QSettings` values and the feature is disabled by default.

The "Explain with AI" action is available for Space Analysis selections, Large
Files context menus and measured cleanup rules. The dialog displays the exact
metadata sent, so the privacy boundary is visible before a request.

Theming is a single Qt style sheet (`ui/Theme.cpp`) with the neutral dark
palette and card-style panels MangoDisk uses; no external assets are required.

### 2.9 Scan engines (M2)

All three scanners implement the same contract: a value-semantics `FileNode`
tree aggregated with the non-zero-winding sizes used by the treemap, allocated
bytes from block counts (POSIX) or allocation sizes (Windows), hardlink-aware
accounting, symlink/reparse omission, and cooperative cancellation.

**Linux and Android (`platform/unix/linux/`)**

* `openat(2)` via raw `syscall(SYS_openat)` + `getdents64(2)` into a 64 KiB
  per-worker buffer; a shared work queue feeds N workers (hardware concurrency,
  capped at 32, override with `ScanOptions::workerThreads`).
* Metadata uses raw `statx(2)` through a 256-byte kernel-ABI mirror, so Android
  NDKs that never exposed the libc wrapper still work. `ENOSYS`, `EINVAL` or
  `EPERM` (Android 3.4–4.10 kernels, seccomp, odd FUSE mounts) permanently
  switches the scan to `fstatat(2)`; `RIVADISK_DISABLE_STATX=1` forces that path
  for tests.
* 32-bit Android (KitKat, API 19) has no 64-bit `off_t` in `struct stat`; the
  fallback uses `fstatat64`/`struct stat64` (and `fstat64` for directory mtimes).
  Desktop 32-bit builds get `_FILE_OFFSET_BITS=64`.
* Device IDs are canonicalised with the Linux `dev_t` encoding, so a scan that
  switches from statx to fstatat halfway still compares mount boundaries
  correctly. Hardlinks are charged once per `(device, inode)`.
* `stayOnOneFileSystem` compares canonical device IDs; symlinks, other special
  files and depth-limited entries are counted in `ScanCoverage`. Multiply-linked
  inodes are charged once at the lexicographically first path in a post-walk
  pass, so the charged node does not depend on worker scheduling.

**Windows (`platform/windows/`)**

* Fast path only for an elevated process scanning an NTFS volume root:
  `FSCTL_QUERY_USN_JOURNAL` then paginated `FSCTL_ENUM_USN_DATA`. USN v2 records
  are parsed with explicit little-endian reads; sequence numbers are masked to
  the 48-bit file reference so parent/child links join reliably.
* Sizes come from parallel `OpenFileById(...FILE_READ_ATTRIBUTES)` +
  `GetFileInformationByHandleEx(FileStandardInfo)` calls, one per unique inode;
  extra hardlinks keep their node but report zero bytes.
* Before returning, up to eight reconstructed paths are validated with
  `GetFileAttributesExW`. Any mismatch, missing privilege, non-NTFS volume or
  unsupported journal falls back to the walker instead of trusting the graph.
* Fallback: parallel `FindFirstFileExW` with `FindExInfoBasic` +
  `FIND_FIRST_EX_LARGE_FETCH`, retried with `FindExInfoStandard` and finally
  `FindFirstFileW` when older NT/Wine returns `ERROR_INVALID_PARAMETER`.
  Reparse points are never traversed. The walker does not deduplicate hardlinks
  (it would need a per-file handle); the UI reports it as a coverage limitation.
* Target baseline is `_WIN32_WINNT=0x0601` (Windows 7). No Windows 10-only API is
  imported; newer UI features must be resolved with `GetProcAddress`.

**macOS (`platform/unix/macos/`)**

* `getattrlistbulk(2)` enumerates names, object types, device IDs, file IDs,
  timestamps and `ATTR_FILE_ALLOCSIZE`/`DATALENGTH` in 64 KiB batches, parsed
  with bounds-checked length-prefixed attributes and a variable-length
  `attrreference_t` name decoder. Workers share the same queue/progress design.
* `/usr/share/firmlinks` is loaded at scan start. APFS firmlinks legitimately
  cross the system/data-volume device boundary; all other device changes are
  omissions. APFS dataless (iCloud placeholder) files keep their logical length
  with zero allocated blocks and are never opened, so a scan does not trigger
  materialisation.
* `MacOSSystemUtils` enumerates volumes with `getfsstat(2)` and resolves
  `~/Library/Caches`, `~/Library/Application Support`, etc. The macOS directory
  is compiled only on `APPLE`; the scanner is additionally wrapped in
  `#if defined(__APPLE__)` so an accidental glob on Linux produces an empty TU.

### 2.10 Platform backend status (M5)

| Capability | `platform/unix/linux` | `platform/windows` | `platform/unix/macos` |
| --- | --- | --- | --- |
| Volume enumeration | implemented (`/proc/self/mounts`, `statvfs`; Android storage roots) | implemented (`GetLogicalDriveStringsW`) | implemented (`getfsstat`) |
| Home/temp, templates | implemented (`HOME`, `TMPDIR`, XDG, `${android_storage}`) | implemented (`USERPROFILE`, `GetTempPathW`) | implemented (`HOME`/`getpwuid`, `confstr`, Library dirs) |
| Elevation | `geteuid` | `TokenElevation` | `geteuid` |
| Disk scanning | implemented: parallel `getdents64` + `statx`, fstatat/stat64 fallback | implemented: NTFS USN fast path + `FindFirstFileExW` fallback | implemented: `getattrlistbulk` + firmlink awareness (compiled on macOS only) |
| Cleanup engine | shared `core/CleanupEngine` + FreeDesktop Trash | shared engine + Recycle Bin (`SHFileOperationW`) | shared engine + `~/.Trash` |
| Duplicate finder | implemented (shared xxHash pipeline) | implemented (shared) | implemented (shared) |
| App inventory / leftovers | XDG desktop entries, caches/config/data/state, Flatpak/Snap roots | registry uninstall keys + app-data roots | `.app` bundles + `~/Library` leftovers |
| Startup manager | XDG autostart + systemd user units | Run/RunOnce + Startup folders (HKCU writable) | LaunchAgents/LaunchDaemons (user agents writable) |
| Privacy cleaner | Chromium/Firefox profiles, caches, history, cookies, recent files | Chromium/Firefox profiles + Windows Recent | Chromium/Firefox + shared-file lists |

Verification in this repository's Linux environment: 21 CTest suites cover the
scan engine, visualizations, cleanup path, duplicate pipeline, project-artifact
scanner, Linux app/startup services, privacy cleaner, AI request/response
serialization, JSONL history round-trips, all M5 and M6 pages, the full
291-document rule catalog, matcher/applicability evaluation, dry-run/trash/
permanent execution, protected-root rejection and valid `.trashinfo` output.
The suite also runs under headless Xvfb. Windows core/platform sources are
compiled natively on `windows-latest` and cross-linked from Linux with
`x86_64-w64-mingw32-g++-posix -D_WIN32_WINNT=0x0601` into
`rivadisk-win32.exe`; the CI macOS job is the first real AppleClang build of
`platform/unix/macos/`.

### 2.11 Milestones

| Milestone | Scope |
| --- | --- |
| M1 ✅ | Architecture, CMake targets, core contracts, platform stubs, Qt6 shell, verified build. |
| **M2 ✅** | Parallel Linux/Android scanner, Windows NTFS/USN fast path + walker, macOS `getattrlistbulk`, background UI with live progress/cancel, coverage UI, verifiable tests. |
| **M3 ✅** | File categories, bounded Top-N large files, squarified treemap, interactive treemap/sunburst with breadcrumb drill-down, large-files table, in-session history, JSON/Markdown export, file-manager reveal. |
| **M4 ✅** | MangoDisk Schema v3 + project-artifact import with GPLv3 provenance, strict Qt-free TOML loader, applicability/matcher evaluator, protected-root guards, dry-run measurement, FreeDesktop/Recycle Bin/`~/.Trash` execution, explicit permanent deletion, post-cleanup verification and the cleanup UI. |
| **M5 ✅** | Content-based duplicate finder + smart selection, project-artifact scanning, app inventory/leftovers, startup manager, privacy cleaner and their Qt pages. |
| **M6 ✅** | Optional metadata-only AI explainer with offline-tested JSON, JSONL history, Maintenance/System Info + safe triggers, Settings/About with GPLv3 viewer, install/CPack and 3-runner CI. |
| **M7 ✅** | Native Win32 GUI (`win32/`) for Windows 7+ with zero Qt dependency, Win7 manifest, dynamic DPI APIs, threaded analysis, GDI treemap, cleanup/duplicates/apps views, native/cross CI. |
| **M8 ✅** | Native Android app (`android/`) with Gradle/Kotlin/Java, NDK/JNI bridge over the shared Qt-free core + Linux engine, `minSdk 19` → `targetSdk 35`, four ABIs, scoped-storage permission flow, treemap analysis, large files, cache cleanup, duplicates, installed apps/boot receivers, APK CI. |
| M9 | History/compare, localization, elevated helper, deeper package-manager uninstall, AppImage/MSI polish, CLI. |

### 2.12 Build and layout

```text
RivaDisk/
├── CMakeLists.txt
├── CMakePresets.json
├── ARCHITECTURE.md
├── README.md
├── LICENSE                     GPL-3.0
├── cmake/
│   └── mingw-w64-x86_64.cmake  Linux → Windows cross toolchain
├── win32/                      native Win32 frontend (no Qt)
│   ├── main.cpp
│   ├── Win32App.{hpp,cpp}
│   ├── Win32Treemap.{hpp,cpp}
│   ├── Win32Util.hpp
│   ├── README.md
│   ├── rivadisk.manifest
│   └── rivadisk.rc
├── android/                    native Android app (Gradle, Kotlin/Java, NDK)
│   ├── settings.gradle.kts
│   ├── build.gradle.kts
│   ├── gradle/wrapper/
│   ├── gradlew
│   └── app/
│       ├── build.gradle.kts
│       └── src/main/
│           ├── AndroidManifest.xml
│           ├── cpp/              JNI bridge + CMake core/linux reuse
│           ├── java/dev/M5Devs/rivadisk/  Java models/JNI + Kotlin UI
│           └── res/              layouts, menu, values, icons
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
│   ├── unix/
│   │   ├── linux/               Linux + Android: Linux* classes + factory
│   │   └── macos/               macOS: MacOS* classes + factory (APPLE only)
│   └── windows/                 Windows 7+: Windows* classes + factory
├── ui/                          Qt6 Widgets shell (MainWindow, AnalysisPage…)
├── rules/
│   ├── README.md
│   └── linux/system/user-temp.toml
├── tools/
│   └── scan_bench.cpp           headless scanner benchmark
└── tests/
    ├── core_file_node_test.cpp
    ├── platform_integration_test.cpp
    ├── linux_scanner_test.cpp
    └── ui_scan_test.cpp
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

rivadisk_platform (STATIC)
     ▲
rivadisk-win32 (executable, WIN32, no Qt)  [RIVADISK_BUILD_WIN32=ON]
```

CMake picks the platform directory once:

```cmake
if(WIN32)
  set(RIVADISK_PLATFORM_DIR platform/windows)       # Windows 7+
elseif(APPLE)
  set(RIVADISK_PLATFORM_DIR platform/unix/macos)    # Darwin
elseif(UNIX)
  set(RIVADISK_PLATFORM_DIR platform/unix/linux)    # Linux + Android
else()
  message(FATAL_ERROR "RivaDisk requires WIN32, APPLE or UNIX")
endif()
```

### 2.13 Licensing and provenance

* RivaDisk is GPL-3.0-or-later; `LICENSE` holds the verbatim GPLv3 text.
* MangoDisk is GPL-3.0 and is credited as the upstream inspiration in
  `README.md` and the About page.
* RivaDisk contains no MangoDisk source code. The rule vocabulary and JSON field names
  were studied for interoperability; any TOML rule files imported later remain
  GPL-3.0 and must keep their provenance notice.
* Third-party code: Qt6 (LGPLv3/GPLv3) and toml++ 3.5.2 (MIT), vendored as a
  single header under `third_party/toml++/`. Both are license-compatible with
  GPLv3; Qt6 is used dynamically.
* The 291 TOML rules under `rules/` are imported from MangoDisk commit
  `2db64eee81c4e2680ca49eb761bd0ac8def035a5` under GPL-3.0. Provenance and the
  upstream license are recorded in `rules/README.md` and
  `rules/UPSTREAM-LICENSE-GPL-3.0.txt`.

### 2.14 Native Win32 frontend (M7)

`win32/` is a second presentation layer, not a wrapper around Qt. It includes
`<windows.h>`/`<commctrl.h>` and links `rivadisk_core` and
`rivadisk_platform` directly. The build option and cross toolchain are:

```bash
cmake -S . -B build/win32 -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake \
  -DRIVADISK_BUILD_WIN32=ON -DBUILD_TESTING=ON
cmake --build build/win32
```

When the option is enabled, CMake does not call `find_package(Qt6)`, does not
create `rivadisk_ui`, and installs/package the `rivadisk-win32` target instead.
The target is compiled for `_WIN32_WINNT=0x0601`, `UNICODE` and `_UNICODE`,
uses a Common Controls v6 manifest (`win32/rivadisk.manifest`), and links only
`user32`, `gdi32`, `comctl32`, `shell32`, `ole32`, `shlwapi`, `advapi32` (plus
the platform/static core). MinGW uses `-static`; an import inspection must show
no Qt and no `libwinpthread-1.dll`.

#### Lifecycle and threading

```text
WinMain
  ├─ resolve SetProcessDpiAwarenessContext via GetProcAddress
  ├─ InitCommonControlsEx
  ├─ Win32App (factory + scanner/cleanup/duplicate/app/startup services)
  └─ message loop
       ├─ WM_APP_SCAN_PROGRESS  ← PostMessageW from scan worker
       ├─ WM_APP_SCAN_DONE      ← heap-allocated ScanResult*
       ├─ WM_APP_CLEANUP_DONE   ← heap-allocated CleanupOutcome*
       └─ WM_APP_DUPLICATE_DONE ← heap-allocated DuplicateScanResult*
```

Workers own blocking backend calls; the UI thread owns every HWND and every
`FileNode`/result pointer. Completion payloads are allocated by the worker and
deleted by the GUI handler, so no backend object is shared across threads.
Closing the window requests cancellation and joins all workers before the
platform services are released.

#### Native views

* **Sidebar** — `SysTreeView32` with Space Analysis, Large Files, Deep
  Cleanup, Duplicate Files and Apps & Startup. `TVN_SELCHANGED` switches the
  visible control group and re-runs DPI-aware layout.
* **Space Analysis** — `CBS_DROPDOWNLIST` volume selector plus editable path,
  Scan/Cancel/Up/Reset, `Win32Treemap`, and a `SysListView32` of the selected
  folder. `Win32Treemap` calls `core::squarify`, paints through a compatible
  memory DC (double buffering), draws hover tooltips, and posts selection/zoom
  messages to the parent. The list and treemap are synchronized in both
  directions.
* **Large Files** — `core::findLargestFiles`; `LVN_COLUMNCLICK` changes a
  stable sort over the bounded result vector. Right-click offers Explorer and
  copied path.
* **Deep Cleanup** — loads Windows Schema v3 rules and project-artifact rules,
  scans through `ICleanupEngine`, shows checkboxes/risk/state/reclaimable bytes,
  and executes Recycle Bin or permanently-delete requests only after explicit
  confirmation. Project workspaces are measured with `ProjectArtifactScanner`.
* **Duplicates** — `IDuplicateFinder` results grouped by content hash; Smart
  Select leaves one `keepRecommended` copy unchecked in every group and the
  action path enforces the same invariant even if a user checks all rows.
* **Apps & Startup** — `IAppManager` and `IStartupManager` populate two native
  report views; only `canToggle` startup entries can be flipped.

#### Compatibility and DPI

The binary imports no Windows 10-only entry points. DPI awareness is selected at
runtime: `SetProcessDpiAwarenessContext(PER_MONITOR_AWARE_V2)` when available,
otherwise `SetProcessDPIAware`; `GetDpiForWindow` is also resolved dynamically
and falls back to `GetDeviceCaps(LOGPIXELSY)`. `WM_DPICHANGED` recreates the UI
font, applies the suggested window rectangle, and re-runs `layout()`.

CI has two independent Win32 gates: a native `windows-latest` job that builds
`rivadisk-win32.exe` and runs the portable core/platform tests, and a Linux
`win32-cross` job that links the same executable with
`x86_64-w64-mingw32-g++-posix` and rejects Qt or non-static runtime imports.


### 2.15 Native Android application (M8)

`android/` is a standard Gradle project (`settings.gradle.kts`, root
`build.gradle.kts`, `app/build.gradle.kts`, checked-in wrapper). It targets
`compileSdk 35`, `targetSdk 35`, `minSdk 19` and packages `armeabi-v7a`,
`arm64-v8a`, `x86` and `x86_64` JNI libraries. The application is not a second
scanner: the JNI layer is a value-conversion and handle-ownership boundary over
`core/` and `platform/unix/linux/`.

```text
MainActivity (AppCompat + BottomNavigationView)
  ├─ SpaceAnalysisFragment ── TreemapCanvasView + volume selector
  ├─ LargeFilesFragment ───── ScanViewModel → nativeListLargeFiles(handle)
  ├─ CleanupFragment ─────── nativeFindJunk(app cache roots) / nativeDeletePaths
  ├─ DuplicatesFragment ───── nativeFindDuplicates(roots) → grouped list
  ├─ AppsStartupFragment ──── PackageManager + BOOT_COMPLETED receivers
  └─ AboutFragment ────────── GPLv3, upstream credit, version
             │
       RivaNativeBridge.java
             │ JNI (no Qt, C++20)
   LinuxDiskScanner / LinuxDuplicateFinder / std::filesystem cleanup
             │
       rivadisk_core (Qt-free static library)
```

#### JNI contract and ownership

* `nativeScan(path, options, callback)` returns a `long` handle backed by a
  `shared_ptr<ScanSession>` in a mutex-protected table. Every later
  `nativeTreemap(handle, path, w, h)` call only reads that immutable tree; the
  UI never receives raw pointers.
* `nativeListVolumes`, `nativeListLargeFiles`, `nativeFindDuplicates` and
  `nativeBackendName` are stateless JNI exports. Duplicate scanning runs on a
  worker coroutine with an `ActiveFinderGuard` so `nativeCancelScan()` can reach
  the active scanner or finder exactly once.
* Progress callbacks attach the worker to the JavaVM with a portable
  `attachCurrentThread` helper (Android's JNI signature differs from the
  desktop JDK). Java object construction uses verified descriptors for
  `NativeScanSummary`, `NativeVolume`, `NativeTreemapTile`, `NativeLargeFile`,
  `NativeDuplicate*` and `NativeCleanupTarget`.
* `nativeReleaseScan(handle)` erases the session under the mutex. The Kotlin
  `ScanViewModel` releases the previous handle when a new scan starts and in the
  ViewModel's `onCleared()`.
* Cleanup is intentionally native too: `nativeFindJunk` walks only the roots
  supplied by the Kotlin fragment (its own cache/code-cache/external-cache),
  skips symlinks and permission-denied entries, and returns byte/file totals.
  `nativeDeletePaths` calls `std::filesystem::remove_all` only after the UI's
  explicit confirmation dialog.

#### KitKat → Android 15 compatibility

* API 19-22: storage permissions are install-time grants.
* API 23-29: `READ_EXTERNAL_STORAGE` is requested at runtime; `WRITE` is also
  requested through API 28.
* API 30+: `MANAGE_EXTERNAL_STORAGE` is required for whole-filesystem
  traversal; the helper opens the per-app All files access page and falls back
  to the global page on OEMs that hide the per-app intent.
* The scanner's `statx` path uses a raw 256-byte kernel ABI mirror and falls
  back to `fstatat64`/`stat64` on old kernels and 32-bit userspace.
* The JNI CMake targets compile with `_FILE_OFFSET_BITS=64`. libc++ on 32-bit
  KitKat hides `fseeko`/`ftello` (API 24+) when that macro is set, so the
  Android core subset avoids `std::fstream`; duplicate file I/O uses
  `open` + `pread` and volume enumeration reads `/proc/self/mounts` with
  `fopen`/`fgets`. This keeps 64-bit file sizes without requiring API 24.
* Android package/startup inventory uses `PackageManager`; `<queries>` declares
  launcher and `BOOT_COMPLETED` visibility so Android 11+ package visibility
  rules are respected.

The M8 CI job installs SDK 35/build-tools 35, NDK 25.2.9519653 and CMake 3.22.1,
builds `:app:assembleDebug`, and uploads the APK. The same debug build was
verified locally in this repository's Linux container for all four ABIs.
