/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test how the session of the console user moves between the console and a Remote Desktop client
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <winnls.h>
#include <wingdi.h>
#include <winuser.h>
#include <wtsapi32.h>
#include <lm.h>
#include <dbt.h>
#include <initguid.h>
#include <ntddvdeo.h>
#include "rdpclient.h"

#define ERRINFO_RPC_INITIATED_DISCONNECT 0x00000001
#define ERRINFO_LOGOFF_BY_USER           0x0000000C
#define LOGON_MSG_BUMP_OPTIONS           0xFFFFFFFB
#define LOGON_MSG_SESSION_TERMINATE      0xFFFFFFFD

typedef DWORD (WINAPI *ACTIVE_CONSOLE)(VOID);
typedef BOOL (WINAPI *QUERY_SESSION)(HANDLE, DWORD, WTS_INFO_CLASS, LPWSTR *, DWORD *);
typedef VOID (WINAPI *FREE_MEMORY)(PVOID);
typedef BOOL (WINAPI *ENUMERATE_SESSIONS)(HANDLE, DWORD, DWORD, PWTS_SESSION_INFOW *, DWORD *);

static ACTIVE_CONSOLE ActiveConsole;
static QUERY_SESSION QuerySession;
static FREE_MEMORY FreeMemory;
static ENUMERATE_SESSIONS EnumerateSessions;

/* winpr links WTS functions of its own, so the system's are looked up */
static BOOL
LoadSessionFunctions(VOID)
{
    HMODULE Wtsapi = LoadLibraryW(L"wtsapi32.dll");

    ActiveConsole = (ACTIVE_CONSOLE)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"),
                                                           "WTSGetActiveConsoleSessionId");
    if (Wtsapi)
    {
        QuerySession = (QUERY_SESSION)(void *)GetProcAddress(Wtsapi, "WTSQuerySessionInformationW");
        FreeMemory = (FREE_MEMORY)(void *)GetProcAddress(Wtsapi, "WTSFreeMemory");
        EnumerateSessions = (ENUMERATE_SESSIONS)(void *)GetProcAddress(Wtsapi, "WTSEnumerateSessionsW");
    }
    return ActiveConsole && QuerySession && FreeMemory && EnumerateSessions;
}

static BOOL
QueryString(DWORD Session, WTS_INFO_CLASS Class, PWSTR Text, DWORD Count)
{
    WCHAR *Value;
    DWORD Size;

    Text[0] = 0;
    if (!QuerySession(WTS_CURRENT_SERVER_HANDLE, Session, Class, &Value, &Size))
        return FALSE;
    lstrcpynW(Text, Value, Count);
    FreeMemory(Value);
    return TRUE;
}

static DWORD
QueryNumber(DWORD Session, WTS_INFO_CLASS Class)
{
    WCHAR *Value;
    DWORD Size, Number = MAXDWORD;

    if (!QuerySession(WTS_CURRENT_SERVER_HANDLE, Session, Class, &Value, &Size))
        return MAXDWORD;
    if (Size == sizeof(USHORT))
        Number = *(USHORT *)Value;
    else if (Size >= sizeof(DWORD))
        Number = *(DWORD *)Value;
    FreeMemory(Value);
    return Number;
}

/* A session shown to a client draws to the remote display adapter, not to the disconnected display */
static VOID
CheckRemoteDisplay(VOID)
{
    DISPLAY_DEVICEW Device = { sizeof(Device) };
    DWORD Index;
    BOOL Found = FALSE;

    for (Index = 0; !Found && EnumDisplayDevicesW(NULL, Index, &Device, 0); Index++)
    {
        Found = (Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) != 0;
        if (!Found)
            Device.cb = sizeof(Device);
    }
    /* Windows 11 lists no display device in a session shown to a client */
    trace("primary display '%ls' '%ls', %lu devices\n", Found ? Device.DeviceString : L"", Found ? Device.DeviceID : L"",
          Index);
    ok(!Found || wcsstr(Device.DeviceString, L"Remote Display") != NULL, "the session draws to '%ls'\n",
       Device.DeviceString);
}

static DWORD
UserSession(PCWSTR User)
{
    PWTS_SESSION_INFOW Sessions;
    WCHAR Name[128];
    DWORD Count, Index, Found = MAXDWORD;

    if (!EnumerateSessions(WTS_CURRENT_SERVER_HANDLE, 0, 1, &Sessions, &Count))
        return MAXDWORD;
    for (Index = 0; Index < Count && Found == MAXDWORD; Index++)
    {
        if (QueryString(Sessions[Index].SessionId, WTSUserName, Name, ARRAYSIZE(Name)) && !_wcsicmp(Name, User))
            Found = Sessions[Index].SessionId;
    }
    FreeMemory(Sessions);
    return Found;
}

static BOOL
ConsoleMoved(DWORD Console)
{
    DWORD Now = ActiveConsole();
    return Now != Console && Now != MAXDWORD;
}

/* A client of another user gets a session of its own; the console session nobody signed in to stays the console */
static VOID
SignInNextToConsole(DWORD Console)
{
    RDP_CLIENT Client;
    WCHAR Name[128];
    DWORD Session = MAXDWORD, Wait;

    if (!RdpTestAddUser(L"rdpfree"))
        return;
    RdpClientStart(&Client, "rdpfree", NULL);
    ok(RdpClientWaitConnected(&Client), "rdpfree could not connect: 0x%08x\n", Client.Error);
    for (Wait = 0; Wait < 120 && Client.Alive && (Session = UserSession(L"rdpfree")) == MAXDWORD; Wait++)
        Sleep(1000);
    ok(Session != MAXDWORD && Session != Console, "rdpfree signed in to session %lu, the console is %lu\n", Session,
       Console);
    ok(ActiveConsole() == Console, "the console went from session %lu to %lu\n", Console, ActiveConsole());
    ok(QueryString(Console, WTSUserName, Name, ARRAYSIZE(Name)) && !Name[0],
       "'%ls' is signed in at the console session %lu\n", Name, Console);
    RdpClientStop(&Client);
    NetUserDel(NULL, L"rdpfree");
}

/* What a top-level window of the session hears while the session moves: T time change, D display change,
   A and R arrival and removal of a monitor interface; C a monitor that arrived in that time was removed or
   arrived again */
typedef struct _SESSION_WATCH
{
    HANDLE Thread, Ready;
    DWORD ThreadId;
    HWND Window;
    volatile LONG Count;
    char Events[64];
    DWORD Arrived;
    WCHAR Monitors[8][128];
} SESSION_WATCH;

static SESSION_WATCH Watch;

static VOID
WatchEvent(char Event)
{
    LONG Index = InterlockedIncrement(&Watch.Count) - 1;
    if (Index < (LONG)sizeof(Watch.Events) - 1)
        Watch.Events[Index] = Event;
}

static VOID
WatchMonitor(BOOL Arrival, PCWSTR Name)
{
    DWORD Index;

    WatchEvent(Arrival ? 'A' : 'R');
    for (Index = 0; Index < Watch.Arrived; Index++)
    {
        if (!_wcsicmp(Watch.Monitors[Index], Name))
        {
            WatchEvent('C');
            return;
        }
    }
    if (Arrival && Watch.Arrived < ARRAYSIZE(Watch.Monitors))
        lstrcpynW(Watch.Monitors[Watch.Arrived++], Name, ARRAYSIZE(Watch.Monitors[0]));
}

static LRESULT CALLBACK
WatchProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    const DEV_BROADCAST_HDR *Header = (const DEV_BROADCAST_HDR *)LParam;

    if (Message == WM_TIMECHANGE)
        WatchEvent('T');
    else if (Message == WM_DISPLAYCHANGE)
        WatchEvent('D');
    else if (Message == WM_DEVICECHANGE && Header && Header->dbch_devicetype == DBT_DEVTYP_DEVICEINTERFACE &&
             (WParam == DBT_DEVICEARRIVAL || WParam == DBT_DEVICEREMOVECOMPLETE))
        WatchMonitor(WParam == DBT_DEVICEARRIVAL, ((const DEV_BROADCAST_DEVICEINTERFACE_W *)Header)->dbcc_name);
    return DefWindowProcW(Window, Message, WParam, LParam);
}

static DWORD WINAPI
WatchThread(PVOID Parameter)
{
    DEV_BROADCAST_DEVICEINTERFACE_W Filter = { sizeof(Filter), DBT_DEVTYP_DEVICEINTERFACE };
    WNDCLASSW Class = { 0 };
    HDEVNOTIFY Notify;
    MSG Message;

    Class.lpfnWndProc = WatchProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"RdpSessionWatch";
    RegisterClassW(&Class);
    Watch.Window = CreateWindowExW(0, Class.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 10, 10, NULL, NULL,
                                   Class.hInstance, NULL);
    Filter.dbcc_classguid = GUID_DEVINTERFACE_MONITOR;
    Notify = Watch.Window ? RegisterDeviceNotificationW(Watch.Window, &Filter, DEVICE_NOTIFY_WINDOW_HANDLE) : NULL;
    ok(Notify != NULL, "the monitor interfaces cannot be watched: %lu\n", GetLastError());
    SetEvent(Watch.Ready);
    while (GetMessageW(&Message, NULL, 0, 0) > 0)
        DispatchMessageW(&Message);
    if (Notify)
        UnregisterDeviceNotification(Notify);
    if (Watch.Window)
        DestroyWindow(Watch.Window);
    return 0;
}

static VOID
StartWatch(VOID)
{
    ZeroMemory(&Watch, sizeof(Watch));
    Watch.Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    Watch.Thread = CreateThread(NULL, 0, WatchThread, NULL, 0, &Watch.ThreadId);
    ok(Watch.Thread != NULL, "the watch thread did not start: %lu\n", GetLastError());
    if (Watch.Thread)
        WaitForSingleObject(Watch.Ready, 10000);
    CloseHandle(Watch.Ready);
}

static const char *
StopWatch(VOID)
{
    if (!Watch.Thread)
        return "";
    PostThreadMessageW(Watch.ThreadId, WM_QUIT, 0, 0);
    WaitForSingleObject(Watch.Thread, 10000);
    CloseHandle(Watch.Thread);
    Watch.Thread = NULL;
    return Watch.Events;
}

START_TEST(ConsoleMove)
{
    RDP_TEST_SETUP Setup;
    RDP_CLIENT Client;
    char Password[128], User[128];
    WCHAR Name[128], Station[64];
    DWORD Console, NewConsole, Wait;
    const char *Events;

    if (!GetEnvironmentVariableA("RDPTEST_CONSOLE_PASSWORD", Password, sizeof(Password)))
    {
        skip("RDPTEST_CONSOLE_PASSWORD does not give the password of the console user\n");
        return;
    }
    if (!LoadSessionFunctions())
    {
        skip("No session functions\n");
        return;
    }
    Console = ActiveConsole();
    if (Console == MAXDWORD || !QueryString(Console, WTSUserName, Name, ARRAYSIZE(Name)) || !Name[0])
    {
        skip("Nobody is signed in at the console, which is session %lu\n", Console);
        return;
    }
    WideCharToMultiByte(CP_ACP, 0, Name, -1, User, sizeof(User), NULL, NULL);
    if (!RdpTestStart(&Setup))
        return;

    StartWatch();
    RdpClientStartAs(&Client, User, Password);
    ok(RdpClientWaitConnected(&Client), "%s could not connect: 0x%08x\n", User, Client.Error);
    if (Client.Alive)
    {
        for (Wait = 0; Wait < 300 && !ConsoleMoved(Console); Wait++)
            Sleep(100);
        Sleep(5000);
        Events = StopWatch();
        trace("messages while the session moved to the client: '%s'\n", Events);
        ok(strchr(Events, 'T') && (!strchr(Events, 'D') || strchr(Events, 'T') < strchr(Events, 'D')),
           "the session was not told that the time may have changed before its display moved: '%s'\n", Events);
        ok(Watch.Arrived == 1 && !strchr(Events, 'C'), "the monitor of the client did not arrive just once: '%s'\n",
           Events);
        NewConsole = ActiveConsole();
        ok(NewConsole != Console && NewConsole != MAXDWORD, "the console stayed in session %lu\n", NewConsole);
        for (Wait = 0; Wait < 300 && QueryNumber(Console, WTSConnectState) != WTSActive; Wait++)
            Sleep(100);
        ok(QueryNumber(Console, WTSClientProtocolType) == WTS_PROTOCOL_TYPE_RDP,
           "session %lu of %s has protocol type %lu\n", Console, User, QueryNumber(Console, WTSClientProtocolType));
        ok(QueryNumber(Console, WTSConnectState) == WTSActive, "session %lu of %s is in state %lu\n", Console, User,
           QueryNumber(Console, WTSConnectState));
        QueryString(Console, WTSWinStationName, Station, ARRAYSIZE(Station));
        ok(!_wcsnicmp(Station, L"RDP-Tcp#", 8), "session %lu of %s is on station '%ls'\n", Console, User, Station);
        CheckRemoteDisplay();
        for (Wait = 0; Wait < 300 && QueryNumber(NewConsole, WTSConnectState) != WTSConnected; Wait++)
            Sleep(100);
        ok(QueryNumber(NewConsole, WTSConnectState) == WTSConnected, "the console session %lu is in state %lu\n",
           NewConsole, QueryNumber(NewConsole, WTSConnectState));
        ok(QueryString(NewConsole, WTSUserName, Name, ARRAYSIZE(Name)) && !Name[0],
           "'%ls' is signed in at the console session %lu\n", Name, NewConsole);
        QueryString(NewConsole, WTSWinStationName, Station, ARRAYSIZE(Station));
        ok(!_wcsicmp(Station, L"Console"), "the console session %lu is on station '%ls'\n", NewConsole, Station);

        RdpClientStop(&Client);
        for (Wait = 0; Wait < 300 && QueryNumber(Console, WTSConnectState) != WTSDisconnected; Wait++)
            Sleep(100);
        ok(QueryNumber(Console, WTSConnectState) == WTSDisconnected, "session %lu of %s is in state %lu\n", Console,
           User, QueryNumber(Console, WTSConnectState));
        ok(ActiveConsole() == NewConsole, "the console went from session %lu to %lu\n", NewConsole, ActiveConsole());
        SignInNextToConsole(NewConsole);
    }
    else
    {
        StopWatch();
        RdpClientStop(&Client);
    }
    RdpTestEnd(&Setup);
}

/* The harness signs the user in at the physical console while the test waits */
START_TEST(ConsoleReturn)
{
    RDP_TEST_SETUP Setup;
    RDP_CLIENT Client;
    char Password[128], User[128];
    WCHAR Name[128], Station[64];
    DWORD Console, NewConsole, Wait;

    if (!GetEnvironmentVariableA("RDPTEST_CONSOLE_PASSWORD", Password, sizeof(Password)) ||
        !GetEnvironmentVariableA("RDPTEST_CONSOLE_SIGNIN", User, sizeof(User)))
    {
        skip("RDPTEST_CONSOLE_PASSWORD and RDPTEST_CONSOLE_SIGNIN are needed\n");
        return;
    }
    if (!LoadSessionFunctions())
    {
        skip("No session functions\n");
        return;
    }
    Console = ActiveConsole();
    if (Console == MAXDWORD || !QueryString(Console, WTSUserName, Name, ARRAYSIZE(Name)) || !Name[0])
    {
        skip("Nobody is signed in at the console, which is session %lu\n", Console);
        return;
    }
    WideCharToMultiByte(CP_ACP, 0, Name, -1, User, sizeof(User), NULL, NULL);
    if (!RdpTestStart(&Setup))
        return;

    RdpClientStartAs(&Client, User, Password);
    ok(RdpClientWaitConnected(&Client), "%s could not connect: 0x%08x\n", User, Client.Error);
    if (Client.Alive)
    {
        for (Wait = 0; Wait < 300 && !ConsoleMoved(Console); Wait++)
            Sleep(100);
        NewConsole = ActiveConsole();
        ok(NewConsole != Console && NewConsole != MAXDWORD, "the console stayed in session %lu\n", NewConsole);
        trace("sign in as %s at the console of session %lu\n", User, NewConsole);
        for (Wait = 0; Wait < 1800 && ActiveConsole() != Console; Wait++)
            Sleep(100);
        ok(ActiveConsole() == Console, "the console is session %lu, not %lu\n", ActiveConsole(), Console);
        for (Wait = 0; Wait < 300 && !Client.Disconnected; Wait++)
            Sleep(100);
        ok(Client.Disconnected, "the client of session %lu stayed connected\n", Console);
        ok(Client.ErrorInfo == ERRINFO_RPC_INITIATED_DISCONNECT, "the client ended with error info 0x%x\n",
           Client.ErrorInfo);
        for (Wait = 0; Wait < 300 && QueryNumber(Console, WTSConnectState) != WTSActive; Wait++)
            Sleep(100);
        ok(QueryNumber(Console, WTSConnectState) == WTSActive, "session %lu of %s is in state %lu\n", Console, User,
           QueryNumber(Console, WTSConnectState));
        ok(QueryNumber(Console, WTSClientProtocolType) == 0, "session %lu of %s has protocol type %lu\n", Console,
           User, QueryNumber(Console, WTSClientProtocolType));
        QueryString(Console, WTSWinStationName, Station, ARRAYSIZE(Station));
        ok(!_wcsicmp(Station, L"Console"), "session %lu of %s is on station '%ls'\n", Console, User, Station);
        for (Wait = 0; Wait < 300 && QueryNumber(NewConsole, WTSConnectState) != MAXDWORD; Wait++)
            Sleep(100);
        ok(QueryNumber(NewConsole, WTSConnectState) == MAXDWORD, "the console session %lu is still in state %lu\n",
           NewConsole, QueryNumber(NewConsole, WTSConnectState));
    }
    RdpClientStop(&Client);
    RdpTestEnd(&Setup);
}

/* Runs outside the console session; the harness signs the user in at the boot console session nobody is signed in to */
START_TEST(ConsoleTakeover)
{
    RDP_TEST_SETUP Setup;
    RDP_CLIENT Client;
    char Password[128], User[128];
    WCHAR Name[128], Station[64];
    DWORD Console, Own, Remote = MAXDWORD, Wait;

    if (!GetEnvironmentVariableA("RDPTEST_CONSOLE_PASSWORD", Password, sizeof(Password)) ||
        !GetEnvironmentVariableA("RDPTEST_TAKEOVER_USER", User, sizeof(User)))
    {
        skip("RDPTEST_CONSOLE_PASSWORD and RDPTEST_TAKEOVER_USER are needed\n");
        return;
    }
    if (!LoadSessionFunctions())
    {
        skip("No session functions\n");
        return;
    }
    Console = ActiveConsole();
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &Own) || Own == Console)
    {
        skip("The test runs in the console session %lu\n", Console);
        return;
    }
    if (Console == MAXDWORD || !QueryString(Console, WTSUserName, Name, ARRAYSIZE(Name)) || Name[0])
    {
        skip("'%ls' is signed in at the console, which is session %lu\n", Name, Console);
        return;
    }
    MultiByteToWideChar(CP_ACP, 0, User, -1, Name, ARRAYSIZE(Name));
    if (!RdpTestStart(&Setup))
        return;

    RdpClientStartAs(&Client, User, Password);
    ok(RdpClientWaitConnected(&Client), "%s could not connect: 0x%08x\n", User, Client.Error);
    if (Client.Alive)
    {
        for (Wait = 0; Wait < 600 && (Remote = UserSession(Name)) == MAXDWORD; Wait++)
            Sleep(100);
        ok(Remote != MAXDWORD && Remote != Console, "%s got session %lu next to the console session %lu\n", User,
           Remote, Console);
        ok(ActiveConsole() == Console, "the console went from session %lu to %lu\n", Console, ActiveConsole());
        trace("sign in as %s at the console of session %lu\n", User, Console);
        for (Wait = 0; Wait < 1800 && ActiveConsole() != Remote; Wait++)
            Sleep(100);
        ok(ActiveConsole() == Remote, "the console is session %lu, not %lu\n", ActiveConsole(), Remote);
        for (Wait = 0; Wait < 300 && !Client.Disconnected; Wait++)
            Sleep(100);
        ok(Client.Disconnected, "the client of session %lu stayed connected\n", Remote);
        ok(Client.ErrorInfo == ERRINFO_RPC_INITIATED_DISCONNECT, "the client ended with error info 0x%x\n",
           Client.ErrorInfo);
        for (Wait = 0; Wait < 300 && QueryNumber(Remote, WTSConnectState) != WTSActive; Wait++)
            Sleep(100);
        ok(QueryNumber(Remote, WTSConnectState) == WTSActive, "session %lu of %s is in state %lu\n", Remote, User,
           QueryNumber(Remote, WTSConnectState));
        ok(QueryNumber(Remote, WTSClientProtocolType) == 0, "session %lu of %s has protocol type %lu\n", Remote, User,
           QueryNumber(Remote, WTSClientProtocolType));
        QueryString(Remote, WTSWinStationName, Station, ARRAYSIZE(Station));
        ok(!_wcsicmp(Station, L"Console"), "session %lu of %s is on station '%ls'\n", Remote, User, Station);
        for (Wait = 0; Wait < 300 && QueryNumber(Console, WTSConnectState) != MAXDWORD; Wait++)
            Sleep(100);
        ok(QueryNumber(Console, WTSConnectState) == MAXDWORD, "the boot console session %lu is still in state %lu\n",
           Console, QueryNumber(Console, WTSConnectState));
    }
    RdpClientStop(&Client);
    RdpTestEnd(&Setup);
}

/* The harness signs another user in at the physical console while the test waits, and nobody answers the question */
START_TEST(ConsoleContention)
{
    RDP_TEST_SETUP Setup;
    RDP_CLIENT Client;
    char Password[128], User[128], Other[128];
    WCHAR Name[128], OtherName[128];
    DWORD Console, NewConsole, Wait;

    if (!GetEnvironmentVariableA("RDPTEST_CONSOLE_PASSWORD", Password, sizeof(Password)) ||
        !GetEnvironmentVariableA("RDPTEST_CONTENTION_USER", Other, sizeof(Other)))
    {
        skip("RDPTEST_CONSOLE_PASSWORD and RDPTEST_CONTENTION_USER are needed\n");
        return;
    }
    if (!LoadSessionFunctions())
    {
        skip("No session functions\n");
        return;
    }
    Console = ActiveConsole();
    if (Console == MAXDWORD || !QueryString(Console, WTSUserName, Name, ARRAYSIZE(Name)) || !Name[0])
    {
        skip("Nobody is signed in at the console, which is session %lu\n", Console);
        return;
    }
    WideCharToMultiByte(CP_ACP, 0, Name, -1, User, sizeof(User), NULL, NULL);
    MultiByteToWideChar(CP_ACP, 0, Other, -1, OtherName, ARRAYSIZE(OtherName));
    if (!RdpTestStart(&Setup))
        return;

    RdpClientStartAs(&Client, User, Password);
    ok(RdpClientWaitConnected(&Client), "%s could not connect: 0x%08x\n", User, Client.Error);
    if (Client.Alive)
    {
        for (Wait = 0; Wait < 300 && !ConsoleMoved(Console); Wait++)
            Sleep(100);
        NewConsole = ActiveConsole();
        ok(NewConsole != Console && NewConsole != MAXDWORD, "the console stayed in session %lu\n", NewConsole);
        trace("sign in as %s at the console of session %lu and continue\n", Other, NewConsole);
        for (Wait = 0; Wait < 3000 && !Client.Disconnected; Wait++)
            Sleep(100);
        ok(Client.Disconnected, "the client of session %lu stayed connected\n", Console);
        ok(Client.ErrorInfo == ERRINFO_RPC_INITIATED_DISCONNECT, "the client ended with error info 0x%x\n",
           Client.ErrorInfo);
        for (Wait = 0; Wait < 300 && QueryNumber(Console, WTSConnectState) != WTSDisconnected; Wait++)
            Sleep(100);
        ok(QueryNumber(Console, WTSConnectState) == WTSDisconnected, "session %lu of %s is in state %lu\n", Console,
           User, QueryNumber(Console, WTSConnectState));
        for (Wait = 0; Wait < 600 && (!QueryString(NewConsole, WTSUserName, Name, ARRAYSIZE(Name)) ||
                                      _wcsicmp(Name, OtherName)); Wait++)
            Sleep(100);
        ok(!_wcsicmp(Name, OtherName), "'%ls' is signed in at the console session %lu\n", Name, NewConsole);
        ok(QueryNumber(NewConsole, WTSConnectState) == WTSActive, "the console session %lu is in state %lu\n",
           NewConsole, QueryNumber(NewConsole, WTSConnectState));
        ok(ActiveConsole() == NewConsole, "the console went from session %lu to %lu\n", NewConsole, ActiveConsole());
    }
    RdpClientStop(&Client);
    RdpTestEnd(&Setup);
}

#define CONTENDER "rdpbump"
#define SCANCODE_ENTER 0x1C

static VOID
CheckConsoleKept(DWORD Console, PCWSTR User)
{
    WCHAR Name[128];

    ok(ActiveConsole() == Console, "the console went from session %lu to %lu\n", Console, ActiveConsole());
    ok(QueryString(Console, WTSUserName, Name, ARRAYSIZE(Name)) && !_wcsicmp(Name, User),
       "'%ls' is signed in at the console session %lu, not '%ls'\n", Name, Console, User);
    ok(QueryNumber(Console, WTSConnectState) == WTSActive, "the console session %lu is in state %lu\n", Console,
       QueryNumber(Console, WTSConnectState));
}

static VOID
TraceNotifications(PRDP_CLIENT Client)
{
    LONG Index;

    for (Index = 0; Index < Client->NotifyCount; Index++)
        trace("notification %ld: 0x%08x data %u\n", Index, Client->NotifyType[Index], Client->NotifyData[Index]);
}

/* Another user connects while the console user is active; the client is asked first */
START_TEST(RemoteContention)
{
    RDP_TEST_SETUP Setup;
    RDP_CLIENT Client;
    WCHAR User[128];
    DWORD Console, Asked, Wait;

    if (!LoadSessionFunctions())
    {
        skip("No session functions\n");
        return;
    }
    Console = ActiveConsole();
    if (Console == MAXDWORD || !QueryString(Console, WTSUserName, User, ARRAYSIZE(User)) || !User[0])
    {
        skip("Nobody is signed in at the console, which is session %lu\n", Console);
        return;
    }
    if (!RdpTestStart(&Setup))
        return;
    if (RdpTestAddUser(L"" CONTENDER))
    {
        RdpClientStart(&Client, CONTENDER, NULL);
        ok(RdpClientWaitConnected(&Client), "%s could not connect: 0x%08x\n", CONTENDER, Client.Error);
        ok(RdpClientWaitNotify(&Client, LOGON_MSG_BUMP_OPTIONS, 60000), "%s was not offered to bump the console user\n",
           CONTENDER);
        trace("%ld notifications, first 0x%08x data %u\n", Client.NotifyCount, Client.NotifyType[0],
              Client.NotifyData[0]);
        Sleep(3000);
        ok(!Client.Disconnected, "%s was disconnected while asked: 0x%x\n", CONTENDER, Client.ErrorInfo);
        CheckConsoleKept(Console, User);
        RdpClientPressKey(&Client, SCANCODE_ENTER);
        for (Wait = 0; Wait < 200 && !Client.Disconnected; Wait++)
            Sleep(100);
        ok(Client.Disconnected, "%s stayed connected after declining\n", CONTENDER);
        ok(RdpClientWaitNotify(&Client, LOGON_MSG_SESSION_TERMINATE, 0), "%s was not told the session ends\n",
           CONTENDER);
        trace("declined: error info 0x%x\n", Client.ErrorInfo);
        TraceNotifications(&Client);
        RdpClientStop(&Client);
        CheckConsoleKept(Console, User);

        RdpClientStart(&Client, CONTENDER, NULL);
        ok(RdpClientWaitConnected(&Client), "%s could not connect again: 0x%08x\n", CONTENDER, Client.Error);
        ok(RdpClientWaitNotify(&Client, LOGON_MSG_BUMP_OPTIONS, 60000),
           "%s was not offered to bump the console user again\n", CONTENDER);
        Asked = GetTickCount();
        for (Wait = 0; Wait < 900 && !Client.Disconnected; Wait++)
            Sleep(100);
        ok(Client.Disconnected, "%s stayed connected without an answer\n", CONTENDER);
        ok(Client.ErrorInfo == ERRINFO_LOGOFF_BY_USER, "unanswered: error info 0x%x\n", Client.ErrorInfo);
        trace("unanswered: ended after %lu ms\n", GetTickCount() - Asked);
        ok(GetTickCount() - Asked >= 20000, "%s was dropped after only %lu ms\n", CONTENDER, GetTickCount() - Asked);
        RdpClientStop(&Client);
        CheckConsoleKept(Console, User);
    }
    NetUserDel(NULL, L"" CONTENDER);
    RdpTestEnd(&Setup);
}

typedef BOOL (WINAPI *DISCONNECT_SESSION)(HANDLE, DWORD, BOOL);
typedef BOOL (WINAPI *CONNECT_SESSION)(ULONG, ULONG, PWSTR, BOOL);

static VOID
TraceSessions(PCSTR When)
{
    PWTS_SESSION_INFOW Sessions;
    DWORD Count, Index;

    if (!EnumerateSessions(WTS_CURRENT_SERVER_HANDLE, 0, 1, &Sessions, &Count))
    {
        trace("%s: WTSEnumerateSessionsW failed: %lu\n", When, GetLastError());
        return;
    }
    for (Index = 0; Index < Count; Index++)
        trace("%s: session %lu '%ls' state %u\n", When, Sessions[Index].SessionId, Sessions[Index].pWinStationName,
              Sessions[Index].State);
    FreeMemory(Sessions);
}

static BOOL
FindListener(DWORD *Session, PWSTR Name, DWORD Count)
{
    PWTS_SESSION_INFOW Sessions;
    DWORD Found, Index;

    if (!EnumerateSessions(WTS_CURRENT_SERVER_HANDLE, 0, 1, &Sessions, &Found))
        return FALSE;
    for (Index = 0; Index < Found; Index++)
    {
        if (Sessions[Index].State == WTSListen && !_wcsicmp(Sessions[Index].pWinStationName, L"RDP-Tcp"))
        {
            *Session = Sessions[Index].SessionId;
            lstrcpynW(Name, Sessions[Index].pWinStationName, Count);
            FreeMemory(Sessions);
            return TRUE;
        }
    }
    FreeMemory(Sessions);
    return FALSE;
}

/* The session of the console user is disconnected from its client and connected to the console through wtsapi32 */
START_TEST(SessionControl)
{
    RDP_TEST_SETUP Setup;
    RDP_CLIENT Client;
    DISCONNECT_SESSION DisconnectSession;
    CONNECT_SESSION ConnectSession;
    char Password[128], User[128];
    WCHAR Name[128], Station[64], WidePassword[128];
    DWORD Console, NewConsole, Listener, Wait;
    BOOL Done;

    if (!GetEnvironmentVariableA("RDPTEST_CONSOLE_PASSWORD", Password, sizeof(Password)))
    {
        skip("RDPTEST_CONSOLE_PASSWORD does not give the password of the console user\n");
        return;
    }
    if (!LoadSessionFunctions())
    {
        skip("No session functions\n");
        return;
    }
    DisconnectSession = (DISCONNECT_SESSION)(void *)GetProcAddress(GetModuleHandleW(L"wtsapi32.dll"),
                                                                    "WTSDisconnectSession");
    ConnectSession = (CONNECT_SESSION)(void *)GetProcAddress(GetModuleHandleW(L"wtsapi32.dll"), "WTSConnectSessionW");
    Console = ActiveConsole();
    if (!DisconnectSession || !ConnectSession || Console == MAXDWORD ||
        !QueryString(Console, WTSUserName, Name, ARRAYSIZE(Name)) || !Name[0])
    {
        skip("Nobody is signed in at the console, which is session %lu\n", Console);
        return;
    }
    WideCharToMultiByte(CP_ACP, 0, Name, -1, User, sizeof(User), NULL, NULL);
    MultiByteToWideChar(CP_ACP, 0, Password, -1, WidePassword, ARRAYSIZE(WidePassword));
    if (!RdpTestStart(&Setup))
        return;

    TraceSessions("at the console");
    ok(FindListener(&Listener, Station, ARRAYSIZE(Station)), "no RDP-Tcp listener is listed\n");
    trace("listener %lu '%ls'\n", Listener, Station);

    RdpClientStartAs(&Client, User, Password);
    ok(RdpClientWaitConnected(&Client), "%s could not connect: 0x%08x\n", User, Client.Error);
    if (Client.Alive)
    {
        for (Wait = 0; Wait < 300 && (!ConsoleMoved(Console) || QueryNumber(Console, WTSConnectState) != WTSActive);
             Wait++)
            Sleep(100);
        NewConsole = ActiveConsole();
        TraceSessions("connected");
        ok(QueryNumber(NewConsole, WTSConnectState) == WTSConnected, "the console session %lu is in state %lu\n",
           NewConsole, QueryNumber(NewConsole, WTSConnectState));

        SetLastError(0xdeadbeef);
        Done = DisconnectSession(WTS_CURRENT_SERVER_HANDLE, Console, TRUE);
        ok(Done, "WTSDisconnectSession(%lu) failed: %lu\n", Console, GetLastError());
        for (Wait = 0; Wait < 100 && !Client.Disconnected; Wait++)
            Sleep(100);
        ok(Client.Disconnected, "the client of session %lu stayed connected\n", Console);
        ok(Client.ErrorInfo == ERRINFO_LOGOFF_BY_USER, "the client ended with error info 0x%x\n", Client.ErrorInfo);
        for (Wait = 0; Wait < 100 && QueryNumber(Console, WTSConnectState) != WTSDisconnected; Wait++)
            Sleep(100);
        ok(QueryNumber(Console, WTSConnectState) == WTSDisconnected, "session %lu is in state %lu\n", Console,
           QueryNumber(Console, WTSConnectState));
        QueryString(Console, WTSWinStationName, Station, ARRAYSIZE(Station));
        ok(!Station[0], "the disconnected session %lu is on station '%ls'\n", Console, Station);
        TraceSessions("disconnected");

        SetLastError(0xdeadbeef);
        Done = ConnectSession(Console, NewConsole, WidePassword, TRUE);
        ok(Done, "WTSConnectSessionW(%lu, %lu) failed: %lu\n", Console, NewConsole, GetLastError());
        for (Wait = 0; Wait < 300 && ActiveConsole() != Console; Wait++)
            Sleep(100);
        ok(ActiveConsole() == Console, "the console is session %lu, not %lu\n", ActiveConsole(), Console);
        ok(QueryNumber(Console, WTSConnectState) == WTSActive, "session %lu is in state %lu\n", Console,
           QueryNumber(Console, WTSConnectState));
        QueryString(Console, WTSWinStationName, Station, ARRAYSIZE(Station));
        ok(!_wcsicmp(Station, L"Console"), "session %lu is on station '%ls'\n", Console, Station);
        for (Wait = 0; Wait < 300 && QueryNumber(NewConsole, WTSConnectState) != MAXDWORD; Wait++)
            Sleep(100);
        ok(QueryNumber(NewConsole, WTSConnectState) == MAXDWORD, "the old console session %lu is in state %lu\n",
           NewConsole, QueryNumber(NewConsole, WTSConnectState));
        TraceSessions("connected to the console");
    }
    RdpClientStop(&Client);
    RdpTestEnd(&Setup);
}

#define INPUT_PAUSE_SESSIONS 32

/* Winlogon creates this pipe only after its console attach returns; listing the pipe directory leaves its instances free */
static BOOL RemoteConsolePipe(DWORD Session)
{
    WCHAR Name[64];
    WIN32_FIND_DATAW Find;
    HANDLE Search;

    _snwprintf(Name, ARRAYSIZE(Name), L"\\\\.\\pipe\\LiberNT-RemoteConsole-%lu", Session);
    Name[ARRAYSIZE(Name) - 1] = 0;
    Search = FindFirstFileW(Name, &Find);
    if (Search == INVALID_HANDLE_VALUE)
        return FALSE;
    FindClose(Search);
    return TRUE;
}

/* A console session whose raw input thread has not published itself yet still takes the console at once */
START_TEST(ConsoleMoveInputPending)
{
    RDP_TEST_SETUP Setup;
    RDP_CLIENT Client;
    char Password[128], User[128];
    WCHAR Name[128];
    HANDLE Arrived[INPUT_PAUSE_SESSIONS] = { 0 }, Release[INPUT_PAUSE_SESSIONS] = { 0 };
    DWORD Console, NewConsole = MAXDWORD, Wait, Moved, Elapsed, Session;
    BOOL Held = FALSE;

    if (!GetEnvironmentVariableA("RDPTEST_CONSOLE_PASSWORD", Password, sizeof(Password)))
    {
        skip("RDPTEST_CONSOLE_PASSWORD does not give the password of the console user\n");
        return;
    }
    if (!LoadSessionFunctions())
    {
        skip("No session functions\n");
        return;
    }
    Console = ActiveConsole();
    if (Console == MAXDWORD || !QueryString(Console, WTSUserName, Name, ARRAYSIZE(Name)) || !Name[0])
    {
        skip("Nobody is signed in at the console, which is session %lu\n", Console);
        return;
    }
    WideCharToMultiByte(CP_ACP, 0, Name, -1, User, sizeof(User), NULL, NULL);

    for (Session = 1; Session < INPUT_PAUSE_SESSIONS; Session++)
    {
        WCHAR Event[96];

        if (Session == Console)
            continue;
        _snwprintf(Event, ARRAYSIZE(Event), L"Global\\LiberNTStationPauseRitArrived-%lu", Session);
        Event[ARRAYSIZE(Event) - 1] = 0;
        Arrived[Session] = CreateEventW(NULL, TRUE, FALSE, Event);
        _snwprintf(Event, ARRAYSIZE(Event), L"Global\\LiberNTStationPauseRitRelease-%lu", Session);
        Event[ARRAYSIZE(Event) - 1] = 0;
        Release[Session] = CreateEventW(NULL, TRUE, FALSE, Event);
        ok(Arrived[Session] && Release[Session], "the raw input pause of session %lu was not created: %lu\n", Session,
           GetLastError());
        ok(!RemoteConsolePipe(Session), "session %lu has a remote console pipe before the client connects\n", Session);
    }

    if (RdpTestStart(&Setup))
    {
        RdpClientStartAs(&Client, User, Password);
        ok(RdpClientWaitConnected(&Client), "%s could not connect: 0x%08x\n", User, Client.Error);
        for (Wait = 0; Client.Alive && Wait < 300 && !ConsoleMoved(Console); Wait++)
            Sleep(100);
        NewConsole = ActiveConsole();
        Moved = GetTickCount();
        if (NewConsole != Console && NewConsole < INPUT_PAUSE_SESSIONS && Arrived[NewConsole])
            Held = WaitForSingleObject(Arrived[NewConsole], 10000) == WAIT_OBJECT_0;
        if (!Held)
        {
            skip("the raw input thread of the console session %lu did not stop at its pause\n", NewConsole);
        }
        else
        {
            for (Wait = 0; Wait < 300 && QueryNumber(NewConsole, WTSConnectState) != WTSConnected; Wait++)
                Sleep(100);
            Elapsed = GetTickCount() - Moved;
            for (Wait = 0; Wait < 50 && !RemoteConsolePipe(NewConsole); Wait++)
                Sleep(100);
            ok(RemoteConsolePipe(NewConsole),
               "winlogon of session %lu did not finish taking the console while its raw input thread waited\n", NewConsole);
            ok(QueryNumber(NewConsole, WTSConnectState) == WTSConnected, "the console session %lu is in state %lu\n",
               NewConsole, QueryNumber(NewConsole, WTSConnectState));
            ok(Elapsed < 5000, "the console session %lu took %lu ms to connect while its raw input thread waited\n",
               NewConsole, Elapsed);
            ok(WaitForSingleObject(Release[NewConsole], 0) == WAIT_TIMEOUT,
               "the raw input thread of session %lu was released before the console was taken\n", NewConsole);
        }
    }

    for (Session = 1; Session < INPUT_PAUSE_SESSIONS; Session++)
    {
        if (Release[Session])
        {
            SetEvent(Release[Session]);
            CloseHandle(Release[Session]);
        }
        if (Arrived[Session])
            CloseHandle(Arrived[Session]);
    }
    if (Setup.Started)
    {
        if (Held)
        {
            Sleep(2000);
            ok(ActiveConsole() == NewConsole, "the console left session %lu once its raw input thread started\n",
               NewConsole);
        }
        RdpClientStop(&Client);
        RdpTestEnd(&Setup);
    }
}
