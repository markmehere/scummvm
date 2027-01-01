#include "libfoundation/foundation.h"
#include "libfoundation/foundation-system.h"
#include "common/scummsys.h"
#include "mcerror.h"
#include "sysdefs.h"
#include "mcstring.h"
#include "mcutility.h"
#include "stackmock.h"
#include "globals-core.h"
#include "hcwait-sink.h" // PoC wait pump sink (see MCUIDCMock::wait below)

IO_handle IO_stdin;
IO_handle IO_stdout;
IO_handle IO_stderr;
uint16 MClook;
Streamnode *MCfiles;
bool MCmmap;
Streamnode *MCprocesses;
uint16 MCnsockets;
MCSocket **MCsockets;
bool MCtranslatechars;
uint16 MCnprocesses;
real8 MCmaxwait;
uint16 MCnfiles;
bool MCcloseendedprocesses;
uint16 MCmodifierstate;
real8 MCsockettimeout = 10.0;
uint32 MCmajorosversion = 0;
MCVariable *MCresult;
bool MCabortscript;
MCStackHandle MCdefaultstackptr;
real8 MCinfinity;
bool MCswapbytes;
uint32 MCsecuremode;
MCError *MCeerror;
MCError *MCperror;
intenum_t MCtextlineendings;
int16 MCmousex;
int16 MCmousey;
int16 MCerrorlock;
MCObject *MCerrorptr = nil;
int32 MCshellfd = -1;
bool MCnoui;
MCStringRef MCserialcontrolsettings;
MCStringRef MCfiletype;
MCStringRef MCcmd = nullptr;
MCStringRef MCshellcmd;
bool MCaqua;
MCStringRef MChttpproxy;
uint16 MCsiguser1 = 0;
uint16 MCsiguser2 = 0;
bool MCalarm = false;
MCLocaleRef kMCBasicLocale = nil;
int g_notify_pipe[2] = {-1, -1};
MCVariable *MCglobals = nil;
MCExecResultMode MCresultmode;
Boolean MCexplicitvariables;
Boolean MCexitall;
MCVariable *MCmb;
MCVariable *MCeach;
MCUIDCMock *MCscreen; // was only extern'd; exec.o links against it
bool MCpreservevariables = false;
// MCN_version_string/MCN_platform_string/MCN_it are defined in mcstring.cpp
// (legacy MCN_* names); X_open below initializes them.

MCObjectList *MCbackscripts = nil;
MCObjectList *MCfrontscripts = nil;
Boolean MCinterrupt = false;
MCObjectPtr MCtargetptr;
MCExecContext *MCexecutioncontexts[MAX_CONTEXTS];
uint32 MCnexecutioncontexts = 0;
Boolean MClockmessages = false;
Boolean MClockerrors = false;
MCObject *MCerrorlockptr = nil;
Boolean MCallowinterrupts = true;
uinteger_t MCpendingstacklimit = 0;
uinteger_t MCstacklimit = 0;
Boolean MCnofiles = false;
uinteger_t MCrecursionlimit = 0;
char *MCstackbottom = nil;
MCObject *MCmenuobjectptr = nil;
MCStringRef MCcommandname = nil;
MCArrayRef MCcommandarguments = nil;
int32 MCrandomseed = 0;
bool MCtwelvetime = false;
MCLocaleRef kMCSystemLocale = nil;
const char *MCexecutionerrors = "";
const char *MCparsingerrors = "";
MCString MCtruemcstring(MCtruestring);
MCString MCfalsemcstring(MCfalsestring);
bool MCtrace = false;
int32 MCnbreakpoints = 0;
int16 MCtrylock = 0;


void MCB_trace(MCExecContext& ctxt, uint16 line, uint16 pos)
{
	(void)ctxt;
	(void)line;
	(void)pos;
}

bool MCB_error(MCExecContext& ctxt, uint16 line, uint16 pos, Exec_errors p_error)
{
	(void)ctxt;
	(void)line;
	(void)pos;
	(void)p_error;
	return false;
}

void MCActionsRunAfterStatement(void)
{
}

// Player core has no global-handler hook registry, so no name resolves
// as a global handler here; command/function resolution falls back to
// the handler list path in keywords.cpp.
bool MCIsGlobalHandler(MCNameRef name)
{
	(void)name;
	return false;
}

bool X_open(int argc, MCStringRef argv[], MCStringRef envp[])
{
	MCValueAssign(MCfiletype, MCSTR("ttxtTEXT"));
	MCperror = new (nothrow) MCError();
	MCeerror = new (nothrow) MCError();
	// doscript() ends with MCscreen->abortkey(); mock always says "no".
	MCscreen = new (nothrow) MCUIDCMock();
	// Initialize all legacy MCN_*/MCM_* names (mcstring.cpp table).
	// Without this, findvar() compares against nil MCN_msg and crashes.
	X_initialize_names();

	return true;
}

int X_close(void)
{
	MCValueRelease(MCfiletype);
	delete MCperror;
	delete MCeerror;
	return 0;
}

// PoC wait pump: the registered Director-side sink (hc_wait.cpp
// in the engine, a recording fake in tests) does the actual
// sleeping/event-polling. No sink => abort (true), never spin.
static Director::HcWaitSink *s_waitSink = nullptr;

void Director::hcSetWaitSink(HcWaitSink *sink) {
	s_waitSink = sink;
}

Director::HcWaitSink *Director::hcGetWaitSink() {
	return s_waitSink;
}

Boolean MCUIDCMock::wait(real8 duration, Boolean dispatch, Boolean anyevent) {
	if (!s_waitSink)
		return true;
	return s_waitSink->wait(duration, dispatch == True, anyevent == True) ? True : False;
}

Boolean MCUIDCMock::abortkey() {
	return false;
}

bool MCUIDCMock::parsecolor(MCStringRef p_string, MCColor& r_color)
{
	return false;
}

bool MCUIDCMock::parsecolor(MCStringRef s, MCColor& color, MCStringRef *cname)
{
	return false;
}

bool MCUIDCMock::listmessages(MCExecContext& ctxt, MCListRef& r_list)
{
	(void)ctxt;
	// No message queue in the PoC: pending messages are always empty,
	// which is what an idle HyperCard returns here.
	return MCListCreateMutable('\n', r_list);
}
