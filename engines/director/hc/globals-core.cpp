#include "libfoundation/foundation.h"
#include "libfoundation/foundation-system.h"
#include "common/scummsys.h"
#include "sysdefs.h"
#include "stackmock.h"
#include "globals-core.h"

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
intenum_t MCtextlineendings;
int16 MCmousex;
int16 MCmousey;
int16 MCerrorlock;
void *MCerrorptr;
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

bool X_open(int argc, MCStringRef argv[], MCStringRef envp[])
{
	MCValueAssign(MCfiletype, MCSTR("ttxtTEXT"));
	return true;
}

int X_close(void)
{
	MCValueRelease(MCfiletype);
	return 0;
}

Boolean MCUIDCMock::wait(real8 duration, Boolean dispatch, Boolean anyevent) {
	return False;
}
