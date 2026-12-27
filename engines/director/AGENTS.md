## Goal
Proof of concept (PoC): use a subset of OXT-Beyond C++ in ScummVM's Macromedia Director engine to run HyperCard stacks paired with Director movies:

- *Cosmic Osmo and the Worlds Beyond the Mackerel*
- *Spelunx and the Caves of Mr. Seudo*

Not intended as an upstream PR. Working, readable code comes before ScummVM compliance, but prefer ScummVM types and helpers so a later port stays tractable.

## Status
1. **Import and untangle (complete):** OXT-Beyond sources extracted into `engines/director/hc/`. Import more only when a needed symbol requires it.
2. **Stand-up (current):** The importer already runs through OXT code. The current task is to make script execution work too.
3. **Integration and polish (later):** Trigger Director movies from scripts, add cursors, tighten end-to-end behaviour.

## Current task
Make this code in `engines/director/director.cpp` compile, link and run:

```cpp
const char *scriptText = "global MUSIC, BASS, PIANO\n"
	"put \"Bass\" into BASS\n"
	"put \"Piano\" into PIANO\n"
	"put \"Jazz\" && BASS && PIANO into MUSIC\n"
	"put \"Blues\" into word 1 of MUSIC\n"
	"put \" Sax\" after last word of MUSIC";
MCStringRef script = nullptr;
if (MCStringCreateWithCString(scriptText, script)) {
	MCExecContext ctxt;
	ctxt.doscript(ctxt, script, 1, 0);
	debug("osmo hypertalk: stat=%d hasError=%d", (int)ctxt.GetExecStat(), (int)ctxt.HasError());
	MCVariable *musicVar = MCVariable::lookupglobal_cstring("MUSIC");
	if (musicVar) {
		MCStringRef musicStr = nullptr;
		if (ctxt.ConvertToString(musicVar->getvalueref(), musicStr) && musicStr)
			debug("osmo hypertalk: MUSIC='%s'", MCStringGetCString(musicStr));
		if (musicStr)
			MCValueRelease(musicStr);
	} else {
		debug("osmo hypertalk: MUSIC global not found");
	}
	MCValueRelease(script);
} else {
	debug("osmo hypertalk: MCStringCreateWithCString failed");
}
```

**Done when:** it reports no error, logs `MUSIC='Blues Bass Piano Sax'`, and hits no stubs.

## Scope: 1990s HyperTalk only
The OXT engine is far larger than we need. We want only the core of 1990s HyperTalk: parsing, variables, chunk expressions, operators, control flow, message handling and the HyperCard commands, functions and properties that the two games use.

Cut everything else, including `libffi`, `libscript`, 3D, physics, HTTP and other networking, crypto, IDE/UI and modern media.

When a link error or include leads into one of these, remove or stub the reference that pulls it in. Do not import or link the subsystem.

## Architecture constraints
- Do not pull in the OXT runtime/IDE object graph (`MCObject`, `MCStack`, `MCCard` and related). It drags in unrelated UI, media, crypto, physics and 3D dependencies.
- Load stacks through the "no-build" (`hcnb`) layer: `MCHcstak`, `MCHccard`, `MCHcbmap`, `MCHcsnd`.
- Avoid `MCAudioClip` unless strictly required. Do not use `MCVideoClip`: the only video is the Director movies.
- Prefer ScummVM for sound, media and resource forks. Standard C/C++ is fine in PoC and debug code.
- No new third-party dependencies.

## Key paths
All under `engines/director/` unless noted.

| Path | Purpose |
|---|---|
| `director.cpp` | Engine entry point, core loop, current test script |
| `hc_import_bridge.cpp` | Bridge between Director and the HyperCard loading code |
| `window.cpp` | Window and rendering integration |
| `archive.cpp` | Implements `Archive` (forward-declared in `common/archive.h`) |
| `hc/` | Imported OXT code, tightly coupled. `exec-*` is execution; platform prefixes include `em-`, `lnx`, `mac-`, `osx-`, `w32`, `windows-` |
| `hc/hcnb.cpp` | `hcnb` entry points. `MCHcbmap` covers most bitmaps (data fork); `MCHcsnd` reads sounds (resource fork) |
| `hc/hc.cpp` | Full-build version of the importer. Reference only |
| `hc/libfoundation/` | OXT core types and support routines |
| `hc/util-core.cpp`, `hc/exec-core.h`, `hc/globals-core.cpp` | Interim files for the minimal engine. Add to these freely |
| `DONOTUSEhccomplete/` | Fuller OXT source, not source-controlled (may be absent). Read-only |
| `DONOTUSEhccomplete/scummvm-hc-dump/` | Dumped stack data: `*-scripts.txt` (about 90% of the project's scripts) and JSON |
| `osmo/scummvm-hc-dump/all-scripts.txt`, `all-json.txt` | Entire Cosmic Osmo dump, 50k-150k lines. **Search only, never read whole** |
| `/common/` (repo root) | ScummVM shared utilities |

`libscript` is not the HyperTalk engine. Parsing starts in files such as `scriptpt`, `keywords`, `hndlrlst`, `newobj` and `operator`.

**`DONOTUSEhccomplete` rule:** you may copy code from it into `hc/`. Never `#include` from it, add it to `module.mk`, or modify it.

## Working rules
- Keep diffs limited to the current task. No unrelated refactoring or style fixes.
- Stubs must log their name and set an execution error. Never fake success.
- For blockers and missing symbols, report the file, symbol and dependency chain.
- Do not loop on guesses. Ask the developer to build or test when you cannot verify something yourself.
- Say what you verified: compiled, linked or run.
- Use `debug(...)` from `common/debug.h` sparingly: about 50 lines per run, never thousands.
- Search `all-scripts.txt` and `all-json.txt` with `grep`, limiting output (for example `grep -n -i -m 20 'playMovie' <file>`). Never `cat` them or open them in full.
- Read only relevant files and avoid repo-wide searches. Exception: scripts may process the whole script dump if they print a short summary.
- Previously banned functions are permitted in this repository.

## After the current task
- Parse the full script dump and report the pass count and top failure causes.
- Add our own message dispatch (button, card, background, stack) without `MCObject`.
