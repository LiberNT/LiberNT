# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The decision a Remote Desktop client goes through to take over the console session
# COPYRIGHT:   Copyright 2026 Mahmoud Ahmed <petv11@hotmail.com>
import argparse
import pathlib
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
source = (pathlib.Path(args.root) / 'base/system/winlogon/remote.c').read_text()


def start_of(name, after=0):
    index = source.index('\n' + name + '(', after)
    start = index
    while True:
        line_start = source.rfind('\n', 0, start) + 1
        line = source[line_start:start].strip()
        if line == '' or line.endswith('*/') or line.endswith(';') or line.endswith('}') or line.startswith('#'):
            break
        start = line_start - 1
    return start + 1 if source[start] == '\n' else start


connect = source.index('\nConnectRemote(')
implementation = source[start_of('IsConsoleSession'):start_of('UnlockForClient', connect)]

fixture = r'''
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned char UCHAR, BYTE, BOOLEAN;
typedef unsigned char *PUCHAR;
typedef unsigned short WCHAR;
typedef uint32_t DWORD, ULONG;
typedef int32_t LONG;
typedef int BOOL;
typedef void *PSID, *HANDLE, *HWND;

#define TRUE 1
#define FALSE 0
#define VOID void
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#define ERR(...) ((void)0)
#define TRACE(...) ((void)0)
#define UNICODE_NULL 0
#define SECURITY_MAX_SID_SIZE 68
#define WM_USER 0x0400
#define WLX_WM_SAS (WM_USER + 0x0259)
#define WLX_WM_REMOTE_CONTENTION (WM_USER + 0x0104)
#define WLX_SAS_TYPE_AUTHENTICATED 1
#define ROS_CONSOLE_DETACH 0xfffd0059
#define SDC_APPLY 0x00000080
#define SDC_TOPOLOGY_EXTERNAL 0x00000008
#define WTS_CONSOLE_CONNECT 1
#define WTS_CONSOLE_DISCONNECT 2
#define WTS_REMOTE_CONNECT 3
#define WTS_REMOTE_DISCONNECT 4
#define WTS_SESSION_LOGON 5
#define WTS_SESSION_LOGOFF 6
#define WTS_SESSION_LOCK 7
#define WTS_SESSION_UNLOCK 8
#define ERROR_SUCCESS 0
#define ERROR_ACCESS_DENIED 5
#define ERROR_NOT_SUPPORTED 50
#define ERROR_ALREADY_EXISTS 183
#define ERROR_IO_PENDING 997
#define LOGON_FAILED_OTHER 2
#define LOGON_WARNING 3
#define _In_
#define _In_opt_
#define _Out_
#define _Out_writes_bytes_(x)
#define _Inout_
#define _Inout_opt_
#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s failed\n", Scenario, __LINE__, #x); exit(1); } } while (0)

typedef enum _LOGON_STATE
{
    STATE_INIT,
    STATE_LOGGED_OFF,
    STATE_LOGGED_OFF_SAS,
    STATE_LOGGED_ON,
    STATE_LOGGED_ON_SAS,
    STATE_LOCKED,
    STATE_LOCKED_SAS,
    STATE_LOGGING_OFF,
    STATE_SHUTTING_DOWN,
    STATE_SHUT_DOWN,
    STATE_SCREENSAVER
} LOGON_STATE;

typedef struct { HWND SASWindow; LOGON_STATE LogonState; const WCHAR *UserName; const WCHAR *Domain; } WLSESSION, *PWLSESSION;
typedef struct { ULONG Connection; WCHAR UserName[514]; WCHAR Domain[256]; WCHAR Password[256]; } REMOTE_CONSOLE_MESSAGE, *PREMOTE_CONSOLE_MESSAGE;
typedef const WCHAR *PCWSTR;

/* The state remote.c keeps for the one session it serves */
static DWORD RemoteSessionId;
static BOOL RemoteConnected;
static BOOL RemoteLeftSession;
static HANDLE RemoteLogonDone;
static BOOL RemoteLogonPending;
static WCHAR RemoteLogonUser[257];
static WCHAR RemoteLogonDomain[256];
static WCHAR RemoteLogonPassword[256];
static BOOL RemoteContention;
static BOOL RemoteContentionLogon;
static ULONG RemoteContentionConnection;
static UCHAR RemoteContentionSid[SECURITY_MAX_SID_SIZE];

/* What the session and the system do, recorded */
static const char *Scenario;
static WCHAR SameUser[64];
static int WindowEvents[16], ServiceEvents[16], WindowEventCount, ServiceEventCount;
static int SasPosted, ContentionPosted, ConsoleDetached, UnlockCalls, DisplayCalls, DisplayResult;
static int UnlockWasLocked, RemoteOnly, SessionSidKnown, ContentionAnswered;
static DWORD ActiveConsoleSession;

static DWORD WTSGetActiveConsoleSessionId(void) { return ActiveConsoleSession; }
static void NotifyWindows(DWORD Event) { WindowEvents[WindowEventCount++] = (int)Event; }
static void NotifyServices(DWORD Event, DWORD Session)
{
    (void)Session;
    ServiceEvents[ServiceEventCount++] = (int)Event;
}
static void NotifyTimeChange(void) {}
static void SetRemoteRecord(BOOL Remote, BOOL Console, ULONG Connection)
{
    (void)Remote;
    (void)Console;
    (void)Connection;
}
static BOOL RemoteOnlySession(void) { return RemoteOnly; }
static BOOL PostMessageW(HWND Window, ULONG Message, ULONG wParam, ULONG lParam)
{
    (void)Window;
    (void)wParam;
    (void)lParam;
    if (Message == WLX_WM_SAS) ++SasPosted;
    else if (Message == WLX_WM_REMOTE_CONTENTION) ++ContentionPosted;
    return TRUE;
}
static LONG SetDisplayConfig(ULONG PathCount, void *Paths, ULONG ModeCount, void *Modes, ULONG Flags)
{
    (void)PathCount;
    (void)Paths;
    (void)ModeCount;
    (void)Modes;
    (void)Flags;
    ++DisplayCalls;
    return DisplayResult;
}
static ULONG NtUserCallTwoParam(ULONG First, ULONG Second, ULONG Code)
{
    (void)First;
    (void)Second;
    if (Code == ROS_CONSOLE_DETACH) ++ConsoleDetached;
    return ERROR_SUCCESS;
}
static BOOL ResetEvent(HANDLE Event) { (void)Event; return TRUE; }
static LONG StringCchCopyW(WCHAR *Destination, size_t Size, const WCHAR *Source)
{
    size_t i;
    for (i = 0; i + 1 < Size && Source[i]; ++i) Destination[i] = Source[i];
    Destination[i] = UNICODE_NULL;
    return 0;
}
static BOOL AskRemoteContention(PSID Sid, ULONG NoticeData)
{
    (void)Sid;
    (void)NoticeData;
    return ContentionAnswered;
}
static BOOL GetSessionUserSid(PWLSESSION Session, UCHAR *Sid, DWORD Size)
{
    (void)Session;
    if (!SessionSidKnown) return FALSE;
    memset(Sid, 0x11, Size);
    return TRUE;
}
static int _wcsicmp(const WCHAR *First, const WCHAR *Second)
{
    while (*First && *First == *Second)
    {
        ++First;
        ++Second;
    }
    return (int)*First - (int)*Second;
}

static BOOL Same(const WCHAR *First, const WCHAR *Second)
{
    while (*First && *First == *Second)
    {
        ++First;
        ++Second;
    }
    return *First == *Second;
}

static BOOL EqualSid(PSID First, PSID Second)
{
    return memcmp(First, Second, SECURITY_MAX_SID_SIZE) == 0;
}
static void DropRemoteClient(ULONG ErrorInfo, ULONG Notice, ULONG NoticeData)
{
    (void)ErrorInfo;
    (void)Notice;
    (void)NoticeData;
}
static BOOL AccountSid(const WCHAR *User, const WCHAR *Domain, UCHAR *Sid)
{
    (void)Domain;
    memset(Sid, Same(User, SameUser) ? 0x11 : 0x22, SECURITY_MAX_SID_SIZE);
    return TRUE;
}
static void UnlockForClient(PWLSESSION Session, BOOL WasLocked)
{
    (void)Session;
    ++UnlockCalls;
    UnlockWasLocked = WasLocked;
}

@implementation@

static WLSESSION Session;
static REMOTE_CONSOLE_MESSAGE Message;
static WCHAR SessionUser[64], SessionDomain[64], ExpectedDomain[64];

static void Set(WCHAR *Destination, const char *Source, size_t Size)
{
    size_t i;
    for (i = 0; i + 1 < Size && Source[i]; ++i) Destination[i] = (WCHAR)Source[i];
    Destination[i] = UNICODE_NULL;
}

static void Reset(void)
{
    Set(SameUser, "mahmoud", 64);
    Set(ExpectedDomain, "LIBERNT", 64);
    memset(&Session, 0, sizeof(Session));
    memset(&Message, 0, sizeof(Message));
    WindowEventCount = ServiceEventCount = 0;
    SasPosted = ContentionPosted = ConsoleDetached = UnlockCalls = DisplayCalls = 0;
    UnlockWasLocked = 0;
    DisplayResult = ERROR_SUCCESS;
    RemoteOnly = FALSE;
    SessionSidKnown = TRUE;
    ContentionAnswered = FALSE;
    ActiveConsoleSession = 7;
    RemoteSessionId = 7;
    RemoteConnected = FALSE;
    RemoteLeftSession = FALSE;
    RemoteLogonPending = FALSE;
    RemoteLogonDone = (HANDLE)1;
    RemoteContention = FALSE;
    RemoteLogonUser[0] = RemoteLogonDomain[0] = RemoteLogonPassword[0] = UNICODE_NULL;
    Session.SASWindow = (HWND)0x100;
}

static void Console(LOGON_STATE State, const char *User, const char *Domain)
{
    Session.LogonState = State;
    if (User)
    {
        Set(SessionUser, User, 64);
        Set(SessionDomain, Domain, 64);
        Session.UserName = SessionUser;
        Session.Domain = SessionDomain;
    }
    else
    {
        Session.UserName = NULL;
        Session.Domain = NULL;
    }
}

static void Client(const char *User, const char *Domain, const char *Password)
{
    Set(Message.UserName, User, 514);
    Set(Message.Domain, Domain, 256);
    Set(Message.Password, Password, 256);
    Message.Connection = 3;
}

static BOOL Notified(int *Events, int Count, int Event)
{
    int i;
    for (i = 0; i < Count; ++i)
        if (Events[i] == Event) return TRUE;
    return FALSE;
}

int main(void)
{
    Scenario = "a second client of a session that already has one is refused";
    Reset();
    RemoteConnected = TRUE;
    Console(STATE_LOGGED_ON, "mahmoud", "LIBERNT");
    Client("mahmoud", "LIBERNT", "secret");
    CHECK(ConnectRemote(&Session, &Message) == ERROR_ALREADY_EXISTS);
    CHECK(WindowEventCount == 0 && ServiceEventCount == 0 && DisplayCalls == 0);

    Scenario = "a client while nobody is signed in starts a remote logon";
    Reset();
    Console(STATE_LOGGED_OFF, NULL, NULL);
    Client("mahmoud", "LIBERNT", "secret");
    CHECK(ConnectRemote(&Session, &Message) == ERROR_IO_PENDING);
    CHECK(SasPosted == 1);
    CHECK(RemoteLogonPending == TRUE);
    CHECK(Same(RemoteLogonUser, SameUser));
    CHECK(Same(RemoteLogonDomain, ExpectedDomain));
    CHECK(RemoteConnected == FALSE);
    CHECK(DisplayCalls == 0 && ConsoleDetached == 0);

    Scenario = "a client without a password while nobody is signed in is refused";
    Reset();
    Console(STATE_LOGGED_OFF, NULL, NULL);
    Client("mahmoud", "LIBERNT", "");
    CHECK(ConnectRemote(&Session, &Message) == ERROR_NOT_SUPPORTED);
    CHECK(SasPosted == 0 && RemoteLogonPending == FALSE);

    Scenario = "the user signed in at the console takes the console from a client";
    Reset();
    Console(STATE_LOGGED_ON, "mahmoud", "LIBERNT");
    Client("mahmoud", "LIBERNT", "secret");
    CHECK(ConnectRemote(&Session, &Message) == ERROR_SUCCESS);
    CHECK(Notified(WindowEvents, WindowEventCount, WTS_CONSOLE_DISCONNECT));
    CHECK(Notified(ServiceEvents, ServiceEventCount, WTS_CONSOLE_DISCONNECT));
    CHECK(Notified(WindowEvents, WindowEventCount, WTS_SESSION_LOCK));
    CHECK(Notified(WindowEvents, WindowEventCount, WTS_REMOTE_CONNECT));
    CHECK(Notified(ServiceEvents, ServiceEventCount, WTS_REMOTE_CONNECT));
    CHECK(DisplayCalls == 1 && ConsoleDetached == 1);
    CHECK(RemoteConnected == TRUE && RemoteLeftSession == FALSE);
    CHECK(UnlockCalls == 1 && UnlockWasLocked == FALSE);

    Scenario = "another user than the one at the console is refused";
    Reset();
    Console(STATE_LOGGED_ON, "mahmoud", "LIBERNT");
    Client("kaelvar", "LIBERNT", "secret");
    CHECK(ConnectRemote(&Session, &Message) == ERROR_ACCESS_DENIED);
    CHECK(WindowEventCount == 0 && ServiceEventCount == 0 && DisplayCalls == 0);
    CHECK(RemoteConnected == FALSE);

    Scenario = "a locked session asks its user before the client is let in";
    Reset();
    ContentionAnswered = TRUE;
    Console(STATE_LOCKED, "mahmoud", "LIBERNT");
    Client("mahmoud", "LIBERNT", "secret");
    CHECK(ConnectRemote(&Session, &Message) == ERROR_SUCCESS);
    CHECK(ContentionPosted == 1);
    CHECK(UnlockCalls == 0);
    CHECK(RemoteConnected == TRUE);

    Scenario = "a locked session with nobody to ask is unlocked for the client";
    Reset();
    ContentionAnswered = FALSE;
    Console(STATE_LOCKED, "mahmoud", "LIBERNT");
    Client("mahmoud", "LIBERNT", "secret");
    CHECK(ConnectRemote(&Session, &Message) == ERROR_SUCCESS);
    CHECK(ContentionPosted == 0);
    CHECK(UnlockCalls == 1 && UnlockWasLocked == TRUE);

    Scenario = "a session of its own takes the client without a console to give away";
    Reset();
    RemoteOnly = TRUE;
    Console(STATE_LOGGED_ON, "mahmoud", "LIBERNT");
    Client("mahmoud", "LIBERNT", "secret");
    CHECK(ConnectRemote(&Session, &Message) == ERROR_SUCCESS);
    CHECK(Notified(WindowEvents, WindowEventCount, WTS_REMOTE_CONNECT));
    CHECK(!Notified(WindowEvents, WindowEventCount, WTS_CONSOLE_DISCONNECT));
    CHECK(DisplayCalls == 0 && ConsoleDetached == 0);
    CHECK(RemoteConnected == TRUE);

    Scenario = "a console the session already left is not given away again";
    Reset();
    RemoteLeftSession = TRUE;
    Console(STATE_LOGGED_ON, "mahmoud", "LIBERNT");
    Client("mahmoud", "LIBERNT", "secret");
    CHECK(ConnectRemote(&Session, &Message) == ERROR_SUCCESS);
    CHECK(!Notified(WindowEvents, WindowEventCount, WTS_CONSOLE_DISCONNECT));
    CHECK(ConsoleDetached == 1);
    CHECK(RemoteConnected == TRUE && RemoteLeftSession == FALSE);

    puts("winlogon.remote_connect: ok");
    return 0;
}
'''


program = fixture.replace('@implementation@', implementation)
with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory) / 'remote-connect.c'
    path.write_text(program)
    binary = pathlib.Path(directory) / 'remote-connect'
    subprocess.run([args.cc, '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', str(path), '-o', str(binary)],
                   check=True)
    subprocess.run([str(binary)], check=True)
