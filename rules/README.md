# RivaDisk cleanup rules

This directory holds declarative TOML rules for Deep Cleanup. **The M2 scanner
does not load them yet**; the layout and schema are frozen so the M3 loader can
be implemented against real files.

## Layout

```text
rules/
└── <platform>/<category>/<rule-id>.toml
```

* `platform` — `linux` (also Android), `windows`, `macos`.
* `category` — `system`, `browser`, `application`, `development`, `ai`,
  `container`, `project-artifacts`.

## Rule schema (schema_version = 3)

```toml
id = "system.user-temp"          # unique, dotted identifier
schema_version = 3
rule_version = 1
platform = "linux"
category = "system"
risk = "safe"                    # safe | recoverable | highImpact
default_selected = false
recommended_selected = false
required_stopped_processes = []

[[applicability]]                # gates: anyRootExists, pathExists, executableAvailable,
kind = "anyRootExists"           # applicationInstalled, applicationVersion, systemVersion,
                                 # fileSystemIn, capabilityAvailable, processRunning,
                                 # anyOf, allOf, not

[[roots]]
template = "${temp}"             # variables come from ISystemUtils::resolvePathTemplate
verified_rebuildable = true

[matcher]
kind = "allOf"                   # all, nameEquals, nameGlob, extensionIn, pathSegmentIn,
items = [                        # olderThan, largerThan, smallerThan, maxDepth,
  { kind = "olderThan", days = 7 },                  # allOf, anyOf, not
  { kind = "not", item = { kind = "extensionIn", values = ["db", "sqlite"] } },
]

[execution]
kind = "deleteMatchingContents"  # or deleteWholeRoot
requires_app_close = false

[verification]
lifecycle = "candidate"          # candidate | verified
evidence = "Why this location is disposable and how it is rebuilt"
verified_at = "2026-12-25"
verified_platform = "linux"
references = ["https://..."]
```

## Safety rules

1. A rule may only target disposable or reproducible data. Settings,
   credentials, databases, project sources and personal files are out of scope.
2. `risk = "safe"` means the application regenerates the data with no user
   action. Anything that requires downloading or rebuilding is `recoverable`.
3. Roots must be expressed with `${variable}` templates, never absolute home
   paths.
4. `matcher` must narrow, not broaden: prefer an age gate plus a name/extension
   filter, and exclude databases explicitly.
5. Every rule needs `verification.evidence` and at least one reference.
6. The engine re-validates paths at execution time; a rule cannot override the
   protected-path list or symlink policy.

The vocabulary intentionally mirrors MangoDisk's GPL-3.0 rule format so future
imports stay reviewable. Imported rules must keep their provenance and license
notice.
