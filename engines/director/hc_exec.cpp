/* ScummVM - Graphic Adventure Engine
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#include "hc_exec.h"

#include "common/debug.h"
#include "common/textconsole.h" // warning()

#include "hc/hc.h"
#include "hc/osspec.h"
#include "hc/globals-core.h"
#include "hc/exec.h"
#include "hc/variable.h"
#include "hc/hndlrlst.h"
#include "hc/handler.h"
#include "hc/mcerror.h"
#include "hc_script_print.h" // hc_indent_script for the marked dump below
#include "hc/hc_errornames.h" // generated id -> message tables
#include "common/textconsole.h" // warning() (already included above)

#include "common/array.h"
#include "common/hash-str.h"
#include "common/hashmap.h"

namespace Director {

static bool s_hcInitialized = false;
static MCHandlerlist *s_hcHandlerList = nullptr;

void hcEnsureHyperTalkInit() {
	if (s_hcInitialized)
		return;
	MCInitialize();
	MCS_init();
	X_open(0, nullptr, nullptr);
	s_hcInitialized = true;
}

namespace {

// MCError buffers accumulate "id,line,pos" entries with no clearing
// between statements, so only the last entry is meaningful. Decode
// it to a message (hc_errornames.h) instead of dumping the buffer.
struct HcErrorEntry {
	int id;
	int line;
	int pos;
	bool valid;
	HcErrorEntry() : id(0), line(0), pos(0), valid(false) {}
};

// Reported errors come in pairs: the underlying error first, then
// EE_HANDLER_BADSTATEMENT wrapping it. Surface the first
// non-wrapper entry as the cause.
HcErrorEntry hcErrorEntry(MCError *err) {
	HcErrorEntry entry;
	if (!err)
		return entry;
	MCStringRef t_err = nullptr;
	if (!err->copyasstringref(t_err) || !t_err)
		return entry;
	const char *t_cstr = MCStringGetCString(t_err);
	Common::String buf = t_cstr ? t_cstr : "";
	MCValueRelease(t_err);
	const char *p = buf.c_str();
	while (*p) {
		int id = 0, line = 0, pos = 0;
		if (sscanf(p, "%d,%d,%d", &id, &line, &pos) == 3) {
			if (!entry.valid || (entry.id == EE_HANDLER_BADSTATEMENT && id != EE_HANDLER_BADSTATEMENT)) {
				entry.id = id;
				entry.line = line;
				entry.pos = pos;
				entry.valid = true;
				if (id != EE_HANDLER_BADSTATEMENT)
					break;
			}
		}
		const char *eol = strchr(p, '\n');
		if (!eol)
			break;
		p = eol + 1;
	}
	return entry;
}

// Dump the script to the debug console, indented exactly as the success-path
// print (hc_indent_script), with the error line marked >>>.
void hcDumpMarkedScript(const char *scriptText, int markedLine) {
	if (!scriptText)
		return;
	Common::String indented = hc_indent_script(scriptText);
	Common::String out;
	int lineno = 0;
	const char *p = indented.c_str();
	while (*p) {
		++lineno;
		const char *eol = strchr(p, '\n');
		uint32 len = eol ? (uint32)(eol - p) : strlen(p);
		if (!out.empty())
			out += '\n';
		out += (lineno == markedLine) ? ">>> " : "    ";
		out += Common::String(p, len);
		if (!eol)
			break;
		p = eol + 1;
	}
	debug("osmo hypertalk: script:\n%s", out.c_str());
}

int hcPrintErrorBuffer(MCError *err, const char *kind, const char *const *messages, uint32 messageCount) {
	HcErrorEntry entry = hcErrorEntry(err);
	if (!entry.valid)
		return 0;
	const char *msg = (entry.id >= 0 && (uint32)entry.id < messageCount) ? messages[entry.id] : "";
	warning("osmo hypertalk: %s error %d (%s) at line %d:%d", kind, entry.id, msg && *msg ? msg : "?", entry.line, entry.pos);
	return entry.line;
}

// lineOffset adjusts parser line numbers to script lines (doscript's
// start line makes its reported lines one less than the text's).
void hcLogLastError(const char *scriptText, const char *what, MCExecContext &ctxt, int lineOffset = 0) {
	warning("osmo hypertalk: %s failed, stat=%d", what, (int)ctxt.GetExecStat());
	int parseLine = hcPrintErrorBuffer(MCperror, "parse", kHcParseErrorMessages, kHcParseErrorMessagesCount);
	int execLine = hcPrintErrorBuffer(MCeerror, "exec", kHcExecErrorMessages, kHcExecErrorMessagesCount);
	int marked = (execLine ? execLine : parseLine) + lineOffset;
	if (marked > 0)
		hcDumpMarkedScript(scriptText, marked);
}

void hcClearErrors() {
	if (MCperror)
		MCperror->clear();
	if (MCeerror)
		MCeerror->clear();
}

// MCperror/MCeerror are process-global, and `go` runs nested idle
// handlers while an outer handler is mid-flight. Snapshot/restore
// around each run so a nested handler's errors (and its latched
// `thrown` flag, which suppresses later adds) cannot poison or be
// misattributed to the outer script.
struct HcErrorSnapshot {
	MCError perr;
	MCError eerr;
	void save() {
		if (MCperror)
			perr.copyfrom(*MCperror);
		if (MCeerror)
			eerr.copyfrom(*MCeerror);
	}
	void restore() {
		if (MCperror)
			MCperror->copyfrom(perr);
		if (MCeerror)
			MCeerror->copyfrom(eerr);
	}
};

} // namespace

bool hcRunHyperTalkScript(const char *scriptText) {
	hcEnsureHyperTalkInit();

	MCStringRef script = nullptr;
	if (!MCStringCreateWithCString(scriptText, script)) {
		debug("osmo hypertalk: MCStringCreateWithCString failed");
		return false;
	}

	MCExecContext ctxt;
	// doscript runs handlerless: MCScriptPoint takes the handler list
	// from the context, and MCGlobal::parse dereferences it unguarded.
	// Give it a standalone list, kept for the process lifetime (its
	// globals are also in the MCglobals list).
	if (!s_hcHandlerList)
		s_hcHandlerList = new MCHandlerlist();
	ctxt.SetHandlerList(s_hcHandlerList);
	HcErrorSnapshot t_snapshot;
	t_snapshot.save();
	hcClearErrors();
	ctxt.doscript(ctxt, script, 1, 0);
	bool ok = !ctxt.HasError();
	debug("osmo hypertalk: stat=%d hasError=%d", (int)ctxt.GetExecStat(), (int)ctxt.HasError());
	if (!ok)
		hcLogLastError(scriptText, "script", ctxt, 1);
	t_snapshot.restore();
	MCValueRelease(script);
	return ok;
}

void hcSetClickLoc(int32_t x, int32_t y) {
	MCSetClickLoc(x, y);
}

void hcSetCurrentCardId(int32_t id) {
	MCSetCurrentCardId(id);
}

bool hcGetGlobalString(const char *name, Common::String &value) {
	hcEnsureHyperTalkInit();

	MCVariable *var = MCVariable::lookupglobal_cstring(name);
	if (!var)
		return false;

	MCExecContext ctxt;
	MCStringRef str = nullptr;
	if (!ctxt.ConvertToString(var->getvalueref(), str) || !str)
		return false;
	const char *cstr = MCStringGetCString(str);
	value = cstr ? cstr : "";
	MCValueRelease(str);
	return true;
}

namespace {


// Handler lists parsed from script text, cached by script pointer
// (stack-owned script strings and literals are stable). Lists are
// intentionally leaked for the process lifetime, like the handlerless
// list above: handler globals live in them.
Common::HashMap<Common::String, MCHandlerlist *> s_handlerCache;

MCHandlerlist *hcHandlerListForScript(const char *scriptText) {
	Common::HashMap<Common::String, MCHandlerlist *>::iterator it = s_handlerCache.find(scriptText);
	if (it != s_handlerCache.end())
		return it->_value;

	MCHandlerlist *handlerList = new MCHandlerlist();
	MCStringRef script = nullptr;
	if (!MCStringCreateWithCString(scriptText, script)) {
		debug("osmo hypertalk: MCStringCreateWithCString failed");
		delete handlerList;
		return nullptr;
	}
	// A null object is explicit inert execution in MCHandlerlist::parse.
	Parse_stat stat = handlerList->parse(nullptr, script);
	MCValueRelease(script);
	if (stat != PS_NORMAL) {
		int line = hcPrintErrorBuffer(MCperror, "handler parse", kHcParseErrorMessages, kHcParseErrorMessagesCount);
		if (line > 0)
			hcDumpMarkedScript(scriptText, line);
	}
	s_handlerCache[scriptText] = handlerList;
	return handlerList;
}

} // namespace

bool hcRunHyperTalkHandler(const char *scriptText, const char *handlerName, bool &found) {
	found = false;
	if (!scriptText || !handlerName)
		return false;
	hcEnsureHyperTalkInit();

	HcErrorSnapshot t_snapshot;
	t_snapshot.save();

	MCHandlerlist *handlerList = hcHandlerListForScript(scriptText);
	if (!handlerList) {
		t_snapshot.restore();
		return false;
	}

	MCAutoStringRef t_nameStr;
	/* UNCHECKED */ MCStringCreateWithCString(handlerName, &t_nameStr);
	MCNameRef t_name = MCNameLookupCaseless(*t_nameStr);
	if (t_name == nil) {
		t_snapshot.restore();
		return false;
	}

	MCHandler *handler = nullptr;
	if (handlerList->findhandler(HT_MESSAGE, t_name, handler) != ES_NORMAL || handler == nullptr) {
		t_snapshot.restore();
		return false;
	}
	found = true;

	MCExecContext ctxt;
	ctxt.SetHandlerList(handlerList);
	// Upstream dispatch sets the current handler before exec (the
	// object layer does it there); without it GetIt()/handler-scoped
	// lookups see no handler and `get` fails.
	ctxt.SetHandler(handler);
	if (MCeerror)
		MCeerror->clear();
	handler->exec(ctxt, nullptr);
	ctxt.SetHandler(nullptr);
	bool ok = !ctxt.HasError();
	debug("osmo hypertalk: handler %s stat=%d hasError=%d", handlerName, (int)ctxt.GetExecStat(), (int)ctxt.HasError());
	if (!ok)
		hcLogLastError(scriptText, handlerName, ctxt);
	t_snapshot.restore();
	return ok;
}

} // namespace Director
