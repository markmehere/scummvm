#include "sysdefs.h"
#include "stackmock.h"
#include "libfoundation/foundation-system.h"

#ifndef __MC_GLOBALS__
#define __MC_GLOBALS__

class MCExecContext;

class MCUIDCMock {
	public:
		Boolean wait(real8 duration, Boolean dispatch, Boolean anyevent);
		Boolean abortkey();
		bool parsecolor(MCStringRef p_string, MCColor& r_color);
		bool parsecolor(MCStringRef s, MCColor& color, MCStringRef *cname);
		bool listmessages(MCExecContext& ctxt, MCListRef& r_list);
};

extern IO_handle IO_stdin;
extern IO_handle IO_stdout;
extern IO_handle IO_stderr;
extern uint16 MClook;
extern Streamnode *MCfiles;
extern bool MCmmap;
extern Streamnode *MCprocesses;
extern uint16 MCnsockets;
extern MCSocket **MCsockets;
extern bool MCtranslatechars;
extern uint16 MCnprocesses;
extern real8 MCmaxwait;
extern uint16 MCnfiles;
extern bool MCcloseendedprocesses;
extern uint16 MCmodifierstate;
extern real8 MCsockettimeout;
extern uint32 MCmajorosversion;
extern uint16 MCsiguser1;
extern uint16 MCsiguser2;
extern MCVariable *MCresult;
extern bool MCabortscript;
extern MCStackHandle MCdefaultstackptr;
extern real8 MCinfinity;
extern bool MCswapbytes;
extern uint32 MCsecuremode;
extern MCError *MCeerror;
extern MCError *MCperror;
extern intenum_t MCtextlineendings;
extern int16 MCmousex;
extern int16 MCmousey;
extern int16 MCerrorlock;
extern MCObject *MCerrorptr;
extern int32 MCshellfd;
extern bool MCnoui;
extern MCStringRef MCserialcontrolsettings;
extern MCStringRef MCfiletype;
extern bool X_open(int argc, MCStringRef argv[], MCStringRef envp[]);
extern int X_close(void);
extern MCStringRef MCcmd;
extern MCStringRef MCshellcmd;
extern bool MCaqua;
extern MCStringRef MChttpproxy;
extern MCUIDCMock *MCscreen;
extern bool MCalarm;
extern MCLocaleRef kMCBasicLocale;
extern MCVariable *MCglobals;
extern MCExecResultMode MCresultmode;
extern Boolean MCexplicitvariables;
extern Boolean MCexitall;
// Added for scriptpt/keywords/hndlrlst (player build, no debugger/hooks):
extern MCVariable *MCmb;   // the "msg" variable (message box history)
extern MCVariable *MCeach; // the "each" variable (repeat loops)
extern bool MCpreservevariables;
// Added for exec-engine.cpp: version/platform name refs, build number,
// empty back/front script lists, interrupt flag, target, and the
// execution-context stack used by MCEngineExecDo.
extern MCNameRef MCN_version_string;
extern MCNameRef MCN_platform_string;

extern MCObjectList *MCbackscripts;
extern MCObjectList *MCfrontscripts;
extern Boolean MCinterrupt;
extern MCObjectPtr MCtargetptr;
#ifndef MAX_CONTEXTS
#define MAX_CONTEXTS 16
#endif
extern MCExecContext *MCexecutioncontexts[MAX_CONTEXTS];
extern uint32 MCnexecutioncontexts;
extern Boolean MClockmessages;
extern Boolean MClockerrors;
extern MCObject *MCerrorlockptr;
extern Boolean MCallowinterrupts;
extern uinteger_t MCpendingstacklimit;
extern uinteger_t MCstacklimit;
extern Boolean MCnofiles;
extern uinteger_t MCrecursionlimit;
extern char *MCstackbottom;
extern MCObject *MCmenuobjectptr;
extern MCStringRef MCcommandname;
extern MCArrayRef MCcommandarguments;
extern int32 MCrandomseed;
extern bool MCtwelvetime;
extern MCLocaleRef kMCSystemLocale;
extern const char *MCexecutionerrors;
extern const char *MCparsingerrors;

// Debugger hooks are no-ops in the PoC (no debugger): trace is always
// off, breakpoints never hit. Declared here so handler/keyword
// execution compiles without the IDE debugger.
extern bool MCtrace;
extern int32 MCnbreakpoints;
extern int16 MCtrylock;
extern MCNameRef MCN_it;
void MCB_trace(MCExecContext& ctxt, uint16 line, uint16 pos);
bool MCB_error(MCExecContext& ctxt, uint16 line, uint16 pos, Exec_errors p_error);
void MCActionsRunAfterStatement(void);
bool MCIsGlobalHandler(MCNameRef name); // stub: always false in player core
void X_initialize_names(void); // mcstring.cpp: creates all MCN_*/MCM_* names

bool X_open(int argc, MCStringRef argv[], MCStringRef envp[]);
int X_close(void);

#endif
