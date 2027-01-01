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

// Print the source line(s) around a parser-reported location.
// Handler parses report 1-based lines; doscript's start-line may be
// off by one, so the following line is printed too.
void hcPrintSourceLine(const char *scriptText, uint16 line, uint16 pos, const char *kind) {
	if (!scriptText || line == 0)
		return;
	Common::Array<Common::String> lines;
	const char *p = scriptText;
	while (true) {
		const char *eol = strchr(p, '\n');
		if (!eol) {
			lines.push_back(p);
			break;
		}
		lines.push_back(Common::String(p, eol - p));
		p = eol + 1;
	}
	for (uint32 off = 0; off < 2; ++off) {
		uint32 idx = (uint32)(line - 1) + off;
		if (idx < lines.size())
			warning("osmo hypertalk: %s at line %u:%u%s: %s", kind, line, pos, off ? " (next line)" : "", lines[idx].c_str());
	}
}

void hcPrintErrorBuffer(const char *scriptText, MCError *err, const char *kind) {
	if (!err)
		return;
	MCStringRef t_err = nullptr;
	if (err->copyasstringref(t_err) && t_err) {
		warning("osmo hypertalk: %s error: %s", kind, MCStringGetCString(t_err));
		MCValueRelease(t_err);
	}
	uint16 line = 0, pos = 0;
	err->geterrorloc(line, pos);
	hcPrintSourceLine(scriptText, line, pos, kind);
}

void hcLogLastError(const char *scriptText, const char *what, MCExecContext &ctxt) {
	warning("osmo hypertalk: %s failed, stat=%d", what, (int)ctxt.GetExecStat());
	hcPrintErrorBuffer(scriptText, MCperror, "parse");
	hcPrintErrorBuffer(scriptText, MCeerror, "exec");
}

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
	ctxt.doscript(ctxt, script, 1, 0);
	bool ok = !ctxt.HasError();
	debug("osmo hypertalk: stat=%d hasError=%d", (int)ctxt.GetExecStat(), (int)ctxt.HasError());
	if (!ok)
		hcLogLastError(scriptText, "script", ctxt);
	MCValueRelease(script);
	return ok;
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
	if (stat != PS_NORMAL)
		hcPrintErrorBuffer(scriptText, MCperror, "handler parse");
	s_handlerCache[scriptText] = handlerList;
	return handlerList;
}

} // namespace

bool hcRunHyperTalkHandler(const char *scriptText, const char *handlerName, bool &found) {
	found = false;
	if (!scriptText || !handlerName)
		return false;
	hcEnsureHyperTalkInit();

	MCHandlerlist *handlerList = hcHandlerListForScript(scriptText);
	if (!handlerList)
		return false;

	MCAutoStringRef t_nameStr;
	/* UNCHECKED */ MCStringCreateWithCString(handlerName, &t_nameStr);
	MCNameRef t_name = MCNameLookupCaseless(*t_nameStr);
	if (t_name == nil)
		return false;

	MCHandler *handler = nullptr;
	if (handlerList->findhandler(HT_MESSAGE, t_name, handler) != ES_NORMAL || handler == nullptr)
		return false;
	found = true;

	MCExecContext ctxt;
	ctxt.SetHandlerList(handlerList);
	handler->exec(ctxt, nullptr);
	bool ok = !ctxt.HasError();
	debug("osmo hypertalk: handler %s stat=%d hasError=%d", handlerName, (int)ctxt.GetExecStat(), (int)ctxt.HasError());
	if (!ok)
		hcLogLastError(scriptText, handlerName, ctxt);
	return ok;
}

} // namespace Director
