# AGENTS.md

## Goal
Proof of concept (PoC): use a subset of OXT-Beyond C++ inside ScummVM's Macromedia Director engine to run HyperCard stacks that are paired with Director movies such as:

- *Cosmic Osmo and the Worlds Beyond the Mackerel*
- *Spelunx and the Caves of Mr. Seudo*
- *The Manhole (both Masterpiece and the first edition)*

This is not an upstream PR. Working, readable code comes before ScummVM compliance. Still prefer ScummVM types and helpers, so that a later port stays tractable.

## Status
1. **Import and untangle (done):** OXT-Beyond sources are in `engines/director/hc/`. Import more only when a needed symbol requires it.
2. **Stand-up (current):** The importer runs through OXT code. Basic navigation, movies, sound and scripting work. The aim in this stage is about moving scripting from 20% functional to 98% functional.
3. **Integration and polish (later):** Tighten end-to-end behaviour.

## Previous task
Scripting has largely now been moved from the mock parser to the OXT parser.

Much of the functionality of the OXT parser came for "free" including loops. Some, like variable management, required refinement to match with HyperTalk. You will likely still need to refer to the [reference implementation](DONOTUSEhccomplete/) of the OXT parser. Remember not to use this code directly in the project, copy it to the `hc` directory and use it there.

A useful script debugger was also added [the printer of which you can see here](hc_script_print.cpp).

## Current task
The aim now is move OXT scripting from 60% to 98% functional. Some of the big missing pieces include:

* All `visual` transitions we accept but don't actually implement: including 516 `unlock screen with dissolve` (or `unlock screen with visual dissolve`) and another 266 with `scroll left`, `scroll right`, `barn door open`, `barn door close`, `wipe left`, `wipe right` or `checkerboard`. And 2393 `visual <effect>` with one of the above or `iris open`.
* Around 1200 button references we cannot execute: specifically 203 references to `loc of button`, 302 references to `loc of bg button`, 228 references to `show card button` (+32 to `show button`), 311 references to `hide card button` (+52 to `hide button`). Not to mention 1962 references to `set icon` and 103 to `get icon` because the icons are part of the button.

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
- Never use `MCVideoClip`. The only videos are the Director movies (until we get to The Manhole Masterpiece Edition which does use QuickTime videos).
- Prefer ScummVM for sound, media and resource forks. Standard C/C++ is fine in PoC and debug code.
- Compilation of ScummVM can be done in the root directory of the project - `scummvm` - simply using the command `make`.
- Unit tests can be run using `make test` but often use `.venv/bin/activate; make test/runner` because `python` is undefined on macOS.
- Add no third-party dependencies.
- Do NOT forget that a large number of interactions with the Director engine will be for files that do not have HyperCard stacks - these pure Director titles must continue to behave the same and work with lingo.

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
| `/common` (repo root) | ScummVM shared utilities |
| `test/engines/director` (repo root) | All unit tests related to this work |

Parsing starts in files such as `scriptpt`, `keywords`, `hndlrlst`, `newobj` and `operator`.

## Reference material
- `DONOTUSEhccomplete/`: Broader OXT source provided for reference. Not source-controlled and may be missing some files. Read-only. You may copy code from it into `hc/`, but never `#include` from it, add it to `module.mk` or modify it.
- `${SRCROOT}/osmo/scummvm-hc-dump/`: dumped stack data organised into several directories - each representing a stack - each stack has a `cards` directory including HyperTalk text files and JSON.
- `${SRCROOT}/osmo/scummvm-hc-dump/all-scripts.txt` and `all-json.txt`: the entire Cosmic Osmo dump, 50k-150k lines. The `all-scripts.txt` file includes all of the commands and HyperTalk syntax the OXT parser needs to handle.

**Search the dumps; never `cat` or open them in full.** Limit the output, for example `grep -n -i -m 20 'playMovie' <file>`.

## Working rules
- Change only what the current task needs. No unrelated refactoring or style fixes.
- Stubs must log their name and set an execution error. Never fake success. (Sole exception, developer-directed: `xmemory(1)` logs and returns normally — see HANDOFF.md.)
- Read only relevant files and avoid repo-wide searches.
- Use `debug(...)` from `common/debug.h` occassionally: about 50 lines per run, never thousands.
- The developer will ocassionally switch to Ask or Minimal reducing the tools available to you to force you to answer questions or think about things. In these modes editing files will fail and you _must_ inform the developer you are missing _write_ permissions. _Do not keep looping_ looking for a file with write permissions you will not find one.

## When blocked or finished
- For blockers and missing symbols, report the file, the symbol and the dependency chain.
- Do not loop on guesses. If you cannot verify something yourself, ask the developer to build or test it.
- State what you verified: compiled, linked or run.
