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

#include <cstdio>

#include "common/debug.h"

#include "hc/hc.h"
#include "hc/osspec.h"
#include "hc/globals-core.h"
#include "hc/exec.h"
#include "hc/variable.h"
#include "hc/hndlrlst.h"
#include "hc/handler.h"
#include "hc/mcerror.h"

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
	if (!ok) {
		fprintf(stderr, "osmo hypertalk: script failed, stat=%d\n", (int)ctxt.GetExecStat());
		MCStringRef t_err = nullptr;
		if (MCperror && MCperror->copyasstringref(t_err) && t_err) {
			fprintf(stderr, "osmo hypertalk: parse error: %s\n", MCStringGetCString(t_err));
			MCValueRelease(t_err);
		}
		if (MCeerror && MCeerror->copyasstringref(t_err) && t_err) {
			fprintf(stderr, "osmo hypertalk: exec error: %s\n", MCStringGetCString(t_err));
			MCValueRelease(t_err);
		}
	}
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

void hcLogLastError(const char *what, MCExecContext &ctxt) {
	fprintf(stderr, "osmo hypertalk: %s failed, stat=%d\n", what, (int)ctxt.GetExecStat());
	MCStringRef t_err = nullptr;
	if (MCperror && MCperror->copyasstringref(t_err) && t_err) {
		fprintf(stderr, "osmo hypertalk: parse error: %s\n", MCStringGetCString(t_err));
		MCValueRelease(t_err);
	}
	if (MCeerror && MCeerror->copyasstringref(t_err) && t_err) {
		fprintf(stderr, "osmo hypertalk: exec error: %s\n", MCStringGetCString(t_err));
		MCValueRelease(t_err);
	}
}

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
		MCStringRef t_err = nullptr;
		if (MCperror && MCperror->copyasstringref(t_err) && t_err) {
			fprintf(stderr, "osmo hypertalk: handler parse error: %s\n", MCStringGetCString(t_err));
			MCValueRelease(t_err);
		}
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
		hcLogLastError(handlerName, ctxt);
	return ok;
}

} // namespace Director
