# RivaDisk cleanup rules

This directory contains the declarative rule catalog used by the Milestone 4
Deep Cleanup engine. The loader lives in Qt-free `core/RuleLoader.*`; the
evaluator and safety guards live in `core/RuleEvaluator.*` and
`core/CleanupSafety.*`.

## Provenance

The rules under `linux/`, `macos/`, `windows/` and `project-artifacts/` were
imported **unchanged** from MangoDisk:

* Upstream: <https://github.com/harry0703/MangoDisk>
* Upstream path: `src-tauri/crates/mangodisk-core/rules/`
* Imported commit: `2db64eee81c4e2680ca49eb761bd0ac8def035a5`
* Upstream license: GNU General Public License v3.0
* A copy of the upstream license is kept at
  [`UPSTREAM-LICENSE-GPL-3.0.txt`](UPSTREAM-LICENSE-GPL-3.0.txt).

RivaDisk is also GPL-3.0-or-later. The TOML documents retain their original
verification evidence and references. The directory name is the only packaging
change: upstream `filesystem/<platform>/` became `rules/<platform>/`.

MangoDisk remains the upstream author of the rule data and schema. RivaDisk owns
only the C++ loader, evaluator, safety policy, trash implementation and UI.

## Layout

```text
rules/
├── linux/<category>/<rule-id>.toml
├── macos/<category>/<rule-id>.toml
├── windows/<category>/<rule-id>.toml
├── project-artifacts/<rule-id>.toml
├── README.md
└── UPSTREAM-LICENSE-GPL-3.0.txt
```

Categories are `system`, `browser`, `application`, `development`, `ai` and
`container`. Project-artifact rules use their own Schema v1 and are not
platform-category cleanup rules.

## Schema v3 (cleanup rules)

```toml
id = "app.slack-cache"             # dotted, unique per platform
schema_version = 3
rule_version = 1
platform = "linux"                 # linux | macos | windows
category = "application"
risk = "safe"                      # safe | recoverable | highImpact
default_selected = true
recommended_selected = true        # optional; defaults to default_selected
required_stopped_processes = ["slack"]

[[applicability]]                  # AND between top-level probes
kind = "anyOf"                     # anyRootExists, pathExists, applicationInstalled,
                                   # executableAvailable, applicationVersion,
                                   # systemVersion, fileSystemIn, capabilityAvailable,
                                   # processRunning, anyOf, allOf, not
items = [
  { kind = "applicationInstalled", identifiers = ["slack"] },
  { kind = "anyRootExists" },
]

[[roots]]
template = "${home}/.cache/Slack/Cache"
verified_rebuildable = true        # optional; required for recommended recovery

[[roots]]
template = "${local_app_data}"
kind = "childDirectories"          # static | childDirectories
child_names = ["Slack"]            # exact direct-child names
child_prefixes = ["Profile "]      # or direct-child prefixes
include_all_children = false       # or select every direct child
suffixes = ["Cache", "GPUCache"]   # relative subtree under each selected child

[matcher]
kind = "allOf"                     # all, nameEquals, nameGlob, extensionIn,
                                   # pathSegmentIn, olderThan, newerThan,
                                   # largerThan, smallerThan, maxDepth,
                                   # allOf, anyOf, not
items = [
  { kind = "olderThan", days = 7 },
  { kind = "not", item = { kind = "extensionIn", values = ["db", "sqlite"] } },
]

[execution]
kind = "deleteMatchingContents"    # or deleteWholeRoot
requires_app_close = false

[verification]
lifecycle = "verified"             # candidate | verified | stable | deprecated | disabled
evidence = "Why this location is disposable and how it is rebuilt"
verified_at = "2026-09-17"
verified_platform = "linux"
references = ["https://..."]
```

The loader rejects unknown keys, invalid platform/category/risk values,
unsupported matcher or applicability kinds, duplicate roots, unknown root
variables, and documents with a schema version other than 3. Issues are kept in
`RuleCatalog::issues` with the source path; a bad rule never enters the measured
catalog.

### Root variables

| Variable | Linux | macOS | Windows |
| --- | --- | --- | --- |
| `${home}` | ✓ | ✓ | ✓ |
| `${temp}` | ✓ | ✓ | ✓ |
| `${local_app_data}` | | | ✓ |
| `${roaming_app_data}` | | | ✓ |
| `${system_root}` | | | ✓ |
| `${program_files}` | | | ✓ |
| `${program_data}` | | | ✓ |
| `${user_cache}` | ✓ (`XDG_CACHE_HOME`) | ✓ (`~/Library/Caches`) | |
| `${user_config}` | ✓ (`XDG_CONFIG_HOME`) | ✓ (`~/Library/Application Support`) | |
| `${user_data}` | ✓ (`XDG_DATA_HOME`) | ✓ (`~/Library/Application Support`) | |
| `${user_state}` | ✓ (`XDG_STATE_HOME`) | ✓ (`~/Library/Saved Application State`) | |
| `${user_library}` | | ✓ (`~/Library`) | |
| `${application_support}` | | ✓ (`~/Library/Application Support`) | |
| `${darwin_user_cache}` | | ✓ (`$TMPDIR/../C`) | |
| `${android_storage}`, `${sdcard}` | Android only | | |

`ISystemUtils::resolvePathTemplate()` performs expansion. Unknown variables
return an empty path and make the rule unavailable; they are never guessed.

## Project-artifact Schema v1

Project rules detect a project by marker files and describe disposable relative
artifacts:

```toml
id = "project.node-build-artifacts"
schema_version = 1
rule_version = 1
platforms = ["macos", "windows", "linux"]
category = "development"
risk = "recoverable"
default_selected = false

[match]
file_names_any = ["package.json"]
file_suffixes_any = [".ipynb"]
relative_paths_all = []
relative_paths_any = []

[[artifacts]]
kind = "relativeDirectory"         # relative to the project root
path = "node_modules"

[[artifacts]]
kind = "descendantDirectory"       # bounded search below the project root
name = "__pycache__"
max_depth = 32

[verification]
lifecycle = "verified"
evidence = ["https://..."]
verified_at = "2026-07-31"
```

`RuleCatalog` exposes these separately as `projectArtifacts`; they are not
silently converted into destructive cache rules.

## Safety policy enforced by C++

1. A rule may only target disposable or reproducible data. Settings,
   credentials, databases, project sources and personal files are out of scope.
2. `risk = "safe"` means the application regenerates the data with no user
   action. Anything requiring a download or rebuild is `recoverable`.
3. Roots are templates, never absolute home paths.
4. The evaluator refuses critical OS roots (`/`, `/usr`, `/bin`, `/System`,
   `C:\Windows`, …), the current home root and symlinked roots. Symlinks are
   never followed while measuring or deleting.
5. `deleteWholeRoot` additionally refuses the home root, the temporary directory
   itself and broad OS trees, and is never selected by default.
6. Execution re-validates every path. Nothing is deleted without
   `CleanupRequest::dryRun == false`; the default non-dry-run mode moves content
   to the platform trash. Permanent deletion requires `permanent == true` and an
   explicit UI confirmation.
7. Linux uses `$XDG_DATA_HOME/Trash/{files,info}` with a valid `.trashinfo`
   document per item. Android/no-trash hosts fail closed; they never silently
   become permanent deletion. Windows uses `SHFileOperationW` with
   `FOF_ALLOWUNDO`; macOS moves to `~/.Trash`.
8. The engine reports exact released bytes, per-path failures with a stage, and
   a post-cleanup verification flag rather than claiming success blindly.
