#include "sysdefs.h"
#include "stackmock.h"
#include "libfoundation/foundation-system.h"

#ifndef __MC_GLOBALS__
#define __MC_GLOBALS__

class MCUIDCMock {
	public:
		Boolean wait(real8 duration, Boolean dispatch, Boolean anyevent);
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
extern intenum_t MCtextlineendings;
extern int16 MCmousex;
extern int16 MCmousey;
extern int16 MCerrorlock;
extern void *MCerrorptr;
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

#endif
