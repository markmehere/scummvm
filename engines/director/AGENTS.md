# AGENTS.md

## Goal
Proof of concept (PoC): use a subset of OXT-Beyond C++ inside ScummVM's Macromedia Director engine to run the HyperCard stacks that are paired with Director movies such as:

- *Cosmic Osmo and the Worlds Beyond the Mackerel*
- *Spelunx and the Caves of Mr. Seudo*
- *The Manhole*

This is not an upstream PR. Working, readable code comes before ScummVM compliance. Still prefer ScummVM types and helpers, so that a later port stays tractable.

## Status
1. **Import and untangle (done):** OXT-Beyond sources are in `engines/director/hc/`. Import more only when a needed symbol requires it.
2. **Stand-up (current):** The importer runs through OXT code. Basic navigation, movies, sound and scripting work.
3. **Integration and polish (later):** Tighten end-to-end behaviour.

## Current task
Move the real script functionality from the mock parser to the OXT parser.

| | Mock parser | OXT parser |
|---|---|---|
| Where | `mockRunScript()` in `engines/director/hc_mock_parser.cpp` | Code in `hc/`, currently exercised from `engines/director/director.cpp` |
| Strength | Hooked up to real engine functionality | Robust parsing and execution |
| Weakness | Naive line-by-line execution that skips most lines | Not yet connected to anything that plays a stack |

Commands handled by the mock parser include `put`, `play`, `playmovie` and `go`.

On each launch, `director.cpp` runs a test script through `MCExecContext::doscript()` (the real OXT parser). It exercises `global`, `put ... into`, `put ... after`, `&&` and word chunks. The debug output is a calculated resutl of this script:

```
osmo hypertalk: MUSIC='Blues Bass Piano Sax'
```

## Scope: 1990s HyperTalk only
Include only:
- parsing, variables, chunk expressions, operators, control flow and message handling
- the HyperCard commands, functions and properties that these titles use

Exclude everything else, including `libffi`, `libscript`, 3D, physics, HTTP and other networking, crypto, IDE/UI and modern media.

If a link error or include leads into an excluded subsystem, remove or stub the reference that pulls it in.

## Architecture rules
- Do not pull in the OXT runtime/IDE object graph (`MCObject`, `MCStack`, `MCCard` and related). It drags in the excluded subsystems.
- Load stacks through the "no-build" (`hcnb`) layer: `MCHcstak`, `MCHccard`, `MCHcbmap`, `MCHcsnd`.
- Avoid `MCAudioClip` unless strictly required.
- Never use `MCVideoClip`. The only video is the Director movies (until we get to The Manhole Masterpiece Edition which does use QuickTime videos).
- Prefer ScummVM for sound, media and resource forks. Standard C/C++ is fine in PoC and debug code.
- Compilation of ScummVM can be done in the root directory of the project - `scummvm` - simply using the command `make`.
- Add no third-party dependencies.

## Key paths
Relative to `engines/director/` unless noted.

| Path | Purpose |
|---|---|
| `director.cpp` | Engine entry point, core loop, test script |
| `hc_mock_parser.cpp` | Mock script parser being replaced |
| `hc_import_bridge.cpp` | Bridge between Director and the HyperCard loading code |
| `window.cpp` | Window and rendering integration |
| `archive.cpp` | Implements `Archive` (forward-declared in `common/archive.h`) |
| `hc/` | Imported OXT code, tightly coupled. `exec-*` is execution. Platform prefixes include `em-`, `lnx`, `mac-`, `osx-`, `w32`, `windows-` |
| `hc/hcnb.cpp` | `hcnb` entry points. `MCHcbmap` covers most bitmaps (data fork), `MCHcsnd` reads sounds (resource fork) |
| `hc/hc.cpp` | Full-build version of the importer. Reference only |
| `hc/libfoundation/` | OXT core types and support routines |
| `hc/util-core.cpp`, `hc/exec-core.h`, `hc/globals-core.cpp` | Interim files for the minimal engine. Add to these freely |
| `/common/` (repo root) | ScummVM shared utilities |

Parsing starts in files such as `scriptpt`, `keywords`, `hndlrlst`, `newobj` and `operator`.

## Reference material
- `DONOTUSEhccomplete/`: Broader OXT source provided for reference. Not source-controlled and may be missing some files. Read-only. You may copy code from it into `hc/`, but never `#include` from it, add it to `module.mk` or modify it.
- `${SRCROOT}/osmo/scummvm-hc-dump/`: dumped stack data organised into several directories - each representing a stack - each stack has a `cards` directory including HyperTalk text files and JSON.
- `${SRCROOT}/osmo/scummvm-hc-dump/all-scripts.txt` and `all-json.txt`: the entire Cosmic Osmo dump, 50k-150k lines. The `all-scripts.txt` file includes all of the commands and HyperTalk syntax the OXT parser needs to handle.

**Search the dumps; never `cat` or open them in full.** Limit the output, for example `grep -n -i -m 20 'playMovie' <file>`.

## Working rules
- Change only what the current task needs. No unrelated refactoring or style fixes.
- Stubs must log their name and set an execution error. Never fake success.
- Read only relevant files and avoid repo-wide searches (dump-processing scripts are the exception).
- Use `debug(...)` from `common/debug.h` sparingly: about 50 lines per run, never thousands.

## When blocked or finished
- For blockers and missing symbols, report the file, the symbol and the dependency chain.
- Do not loop on guesses. If you cannot verify something yourself, ask the developer to build or test it.
- State what you verified: compiled, linked or run.
