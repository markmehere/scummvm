## Scope & Goal
Proof-of-concept (PoC) integration bringing a subset of OXT-Beyond C++ code into ScummVM's Macromedia Director engine to support HyperCard stacks paired with Director movies, targeting:

- *Cosmic Osmo and the Worlds Beyond the Mackerel*
- *Spelnux and the Caves of Mr. Seudo*

This is **not** a PR-ready contribution to upstream ScummVM. Optimize for a working PoC, while favoring ScummVM types and helpers where practical so a future port stays tractable.

## Three-stage Approach
1. **Import & untangle (complete):** Python-assisted extraction of OXT-Beyond sources into `engines/director/hc/`. Repeat only if additional modules are needed.
2. **Stand-up & debugging output (current):** Stand-up basic functionality. Wire imports, inspect internal structures, dump debug files (e.g. bitmaps, instance data as JSON, etc.), render bitmaps/cards to screen, and integrate `libscript` for basic scripting.
3. **Integration & polish (later):** Trigger Director movies from scripts, add cursors, and tighten end-to-end behavior.

## Soft Constraints
Do **not** pull in OXT-Beyond's runtime/IDE entire "build" graph (`MCStack`, `MCCard`, and generally `MCObject`). Those types drag in heavy IDE/3D/media/crypto/physics/UI dependencies that are irrelevant to HyperCard (a 1990s B&W program that fit on one floppy disk) loading.
- Prefer working directly from the `hc_import` / "no-build" (`hcnb`) layer (`MCHcstak`, `MCHccard`, `MCHcbmap`, `MCHcsnd`).
- Avoid `MCAudioClip` unless strictly required; prefer ScummVM's audio/resource handling.
- Avoid `MCVideoClip` the only "video" in HyperCard is the Director movies
- Prefer ScummVM platform abstractions (e.g. sound, media, resource fork handling) over OXT-Beyond platform shims. Standard C/C++ is acceptable in PoC/debug code when it avoids dependency tangles.
- Limit major or substantial changes to the `hc` directory and subdirectories as we may want to reimport later. For `hc` directory changes OXT-Beyond typing, support functions, platform shims are more acceptable than elsewhere.

## Key Paths
- `engines/director/director.cpp` — Director engine entry point and core loop.
- `engines/director/hc_import_bridge.cpp` — Bridge between Director and imported HyperCard/OXT loading code.
- `engines/director/window.cpp` — Window/rendering integration.
- `engines/director/archive.cpp` — Implements `Archive` (forward-declared in `common/archive.h`).
- `common/` — ScummVM shared utilities (`common/archive.cpp`, `common/events.h`, `common/macresman.cpp`).
- `engines/director/hc/` — Imported OXT sources and headers (messy, tightly coupled; platform prefixes like `em-*`, `lnx*`, `mac-*`/`osx-*`, `windows-*`/`w32*`, `*android*`; `exec-*` for execution).
- `engines/director/hc/hcnb.cpp` — `hc_import` ("no build") entry points (`MCHcstak`, `MCHccard`, `MCHcbmap` [most stack bitmaps, data fork], `MCHcsnd` [resource fork]). There is a `engines/director/hc/hc.cpp` which is the build version of this code - not used by this project but possibly useful for reference.
- `engines/director/hc/libfoundation/` — OXT core types and support routines.
- `engines/director/hc/libscript/` — HyperTalk parsing/execution support.

## Working Rules for Changes
- Keep diffs scoped to the active Stage 2 task; do not refactor unrelated `engines/director/hc/` files or fix style drift wholesale.
- Do not add third-party dependencies to satisfy `MCStack` transitives; stub, isolate, or route through ScummVM instead.
- Report blockers or missing symbols with the exact file, symbol, and dependency chain.
- Ask the developer to trial/verify changes when needed rather than guessing and looping continuously.
- Use `debug(...)` (`#include "common/debug.h"`) for targeted diagnostics on nontrivial flows, big behind-the-scene processing updates or bugs; keep output sparse (maybe ~50 lines in a run, never thousands).
- Minimize exploration and token spend: read only directly relevant files, avoid rolling repo-wide searches. Working, readable PoC code takes priority over strict ScummVM compliance, consistent with this previously forbidden functions have been removed from the banned list in this version of the repo.
