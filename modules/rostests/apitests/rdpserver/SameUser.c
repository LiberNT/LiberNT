/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test how a second Remote Desktop connection of the same user ends the first one
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <lm.h>
#include <wtsapi32.h>
#include "rdpclient.h"

#define USER "rdpsame"
#define ERRINFO_RPC_INITIATED_DISCONNECT 0x00000001
#define LOGON_MSG_SESSION_BUSY_OPTIONS   0xFFFFFFF8
#define LOGON_MSG_SESSION_TERMINATE      0xFFFFFFFD
#define LOGON_MSG_SESSION_CONTINUE       0xFFFFFFFE

typedef BOOL (WINAPI *ENUMERATE_PROCESSES)(HANDLE, DWORD, DWORD, PWTS_PROCESS_INFOW *, DWORD *);
typedef BOOL (WINAPI *QUERY_SESSION)(HANDLE, DWORD, WTS_INFO_CLASS, LPWSTR *, DWORD *);
typedef VOID (WINAPI *FREE_MEMORY)(PVOID);
typedef BOOL (WINAPI *LOGOFF_SESSION)(HANDLE, DWORD, BOOL);

/* winpr links WTS functions of its own, so the system's come from wtsapi32.dll */
static BOOL
DesktopStarted(VOID)
{
    static ENUMERATE_PROCESSES EnumerateProcesses;
    static QUERY_SESSION QuerySession;
    static FREE_MEMORY FreeMemory;
    WTS_PROCESS_INFOW *Processes;
    HMODULE Wtsapi;
    WCHAR *Name;
    DWORD Count, Size, Index;
    BOOL Started = FALSE;

    if (!FreeMemory && (Wtsapi = LoadLibraryW(L"wtsapi32.dll")))
    {
        EnumerateProcesses = (ENUMERATE_PROCESSES)(void *)GetProcAddress(Wtsapi, "WTSEnumerateProcessesW");
        QuerySession = (QUERY_SESSION)(void *)GetProcAddress(Wtsapi, "WTSQuerySessionInformationW");
        FreeMemory = (FREE_MEMORY)(void *)GetProcAddress(Wtsapi, "WTSFreeMemory");
    }
    if (!EnumerateProcesses || !QuerySession || !FreeMemory ||
        !EnumerateProcesses(WTS_CURRENT_SERVER_HANDLE, 0, 1, &Processes, &Count))
        return FALSE;
    for (Index = 0; Index < Count && !Started; Index++)
    {
        if (!Processes[Index].SessionId || !Processes[Index].pProcessName ||
            _wcsicmp(Processes[Index].pProcessName, L"explorer.exe"))
            continue;
        if (QuerySession(WTS_CURRENT_SERVER_HANDLE, Processes[Index].SessionId, WTSUserName, &Name, &Size))
        {
            Started = !_wcsicmp(Name, L"" USER);
            FreeMemory(Name);
        }
    }
    FreeMemory(Processes);
    return Started;
}

static VOID
LogoffUser(VOID)
{
    ENUMERATE_PROCESSES EnumerateProcesses;
    QUERY_SESSION QuerySession;
    FREE_MEMORY FreeMemory;
    LOGOFF_SESSION LogoffSession;
    WTS_PROCESS_INFOW *Processes;
    HMODULE Wtsapi = LoadLibraryW(L"wtsapi32.dll");
    WCHAR *Name;
    DWORD Count, Size, Index;

    if (!Wtsapi)
        return;
    EnumerateProcesses = (ENUMERATE_PROCESSES)(void *)GetProcAddress(Wtsapi, "WTSEnumerateProcessesW");
    QuerySession = (QUERY_SESSION)(void *)GetProcAddress(Wtsapi, "WTSQuerySessionInformationW");
    FreeMemory = (FREE_MEMORY)(void *)GetProcAddress(Wtsapi, "WTSFreeMemory");
    LogoffSession = (LOGOFF_SESSION)(void *)GetProcAddress(Wtsapi, "WTSLogoffSession");
    if (!EnumerateProcesses || !QuerySession || !FreeMemory || !LogoffSession ||
        !EnumerateProcesses(WTS_CURRENT_SERVER_HANDLE, 0, 1, &Processes, &Count))
        return;
    for (Index = 0; Index < Count; Index++)
    {
        if (!Processes[Index].SessionId ||
            !QuerySession(WTS_CURRENT_SERVER_HANDLE, Processes[Index].SessionId, WTSUserName, &Name, &Size))
            continue;
        if (!_wcsicmp(Name, L"" USER))
            LogoffSession(WTS_CURRENT_SERVER_HANDLE, Processes[Index].SessionId, TRUE);
        FreeMemory(Name);
    }
    FreeMemory(Processes);
}

START_TEST(SameUser)
{
    RDP_TEST_SETUP Setup;
    RDP_CLIENT First, Second;
    DWORD Wait;

    if (!RdpTestStart(&Setup))
        return;
    if (RdpTestAddUser(L"" USER))
    {
        RdpClientStart(&First, USER, NULL);
        ok(RdpClientWaitConnected(&First), "the first connection could not connect: 0x%08x\n", First.Error);
        if (First.Alive)
        {
            RdpClientAcceptBump(&First);
            for (Wait = 0; Wait < 180 && !DesktopStarted(); Wait++)
                Sleep(1000);
            ok(DesktopStarted(), "the desktop of the first connection did not start\n");
            Sleep(5000);
            RdpClientStart(&Second, USER, NULL);
            ok(RdpClientWaitConnected(&Second), "the second connection could not connect: 0x%08x\n", Second.Error);
            for (Wait = 0; Wait < 300 && !First.Disconnected; Wait++)
                Sleep(100);
            ok(First.Disconnected, "the first connection was not disconnected\n");
            ok(First.ErrorInfo == ERRINFO_RPC_INITIATED_DISCONNECT, "the first connection ended with error info 0x%x\n",
               First.ErrorInfo);
            ok(!Second.Disconnected && Second.Alive, "the second connection ended: 0x%08x, error info 0x%x\n",
               Second.Error, Second.ErrorInfo);
            RdpClientStop(&Second);
        }
        RdpClientStop(&First);
    }
    NetUserDel(NULL, L"" USER);
    RdpTestEnd(&Setup);
}

#define ERRINFO_LOGOFF_BY_USER 0x0000000C

/* The second connection comes while the first one, which bumped the console user, is still signing in */
START_TEST(SameUserEarly)
{
    RDP_TEST_SETUP Setup;
    RDP_CLIENT First, Second;
    RDP_SESSION_SET Before;
    DWORD Wait, Console, Bumped, NewConsole = MAXDWORD;
    LONG Index;

    if (!RdpTestStart(&Setup))
        return;
    if (RdpTestAddUser(L"" USER))
    {
        RdpClientStart(&First, USER, NULL);
        ok(RdpClientWaitConnected(&First), "the first connection could not connect: 0x%08x\n", First.Error);
        if (First.Alive)
        {
            Console = WTSGetActiveConsoleSessionId();
            if (!RdpClientAcceptBump(&First))
            {
                skip("Nobody is active at the console, so the first connection did not have to bump anyone\n");
                RdpClientStop(&First);
                NetUserDel(NULL, L"" USER);
                RdpTestEnd(&Setup);
                return;
            }
            Bumped = GetTickCount();
            Sleep(1000);
            ok(!DesktopStarted(), "the desktop started before the second connection\n");
            ok(RdpTestSessions(&Before), "the sessions before the second connection could not be listed\n");
            RdpClientStart(&Second, USER, NULL);
            ok(RdpClientWaitConnected(&Second), "the second connection could not connect: 0x%08x\n", Second.Error);
            ok(RdpClientWaitNotify(&Second, LOGON_MSG_SESSION_BUSY_OPTIONS, 20000),
               "the second connection was not asked about the busy session\n");
            ok(Second.NotifyCount >= 1 && Second.NotifyType[0] == LOGON_MSG_SESSION_BUSY_OPTIONS &&
               RdpTestNewSession(&Before, Second.NotifyData[0]),
               "the busy question names session %u, not the one of the second connection\n", Second.NotifyData[0]);
            for (Wait = 0; Wait < 900 && !Second.Disconnected; Wait++)
                Sleep(100);
            for (Index = 0; Index < Second.NotifyCount; Index++)
                trace("second connection notification %ld: 0x%08x data %u\n", Index, Second.NotifyType[Index],
                      Second.NotifyData[Index]);
            ok(Second.Disconnected, "the second connection stayed\n");
            ok(Second.ErrorInfo == ERRINFO_LOGOFF_BY_USER, "the second connection ended with error info 0x%x\n",
               Second.ErrorInfo);
            for (Wait = 0; Wait < 180 && !DesktopStarted(); Wait++)
                Sleep(1000);
            ok(DesktopStarted(), "the desktop of the first connection did not start\n");
            ok(!First.Disconnected && First.Alive, "the first connection ended: 0x%08x, error info 0x%x\n", First.Error,
               First.ErrorInfo);
            for (Wait = 0; Wait < 1200; Wait++)
            {
                NewConsole = WTSGetActiveConsoleSessionId();
                if (NewConsole != Console && NewConsole != MAXDWORD)
                    break;
                Sleep(100);
            }
            Wait = GetTickCount() - Bumped;
            trace("the console went from session %lu to %lu %lu ms after the bump\n", Console, NewConsole, Wait);
            ok(NewConsole != Console && NewConsole != MAXDWORD, "the console has no session of its own: %lu\n",
               NewConsole);
            RdpClientStop(&Second);
        }
        RdpClientStop(&First);
    }
    NetUserDel(NULL, L"" USER);
    RdpTestEnd(&Setup);
}

#define SCANCODE_TAB                   0x0F
#define SCANCODE_RETURN                0x1C

typedef enum _BUSY_ANSWER
{
    BusyNoAnswer,
    BusyNo,
    BusyYes
} BUSY_ANSWER;

static LONG
FindNotify(PRDP_CLIENT Client, UINT32 Type)
{
    LONG Index;

    for (Index = 0; Index < Client->NotifyCount; Index++)
    {
        if (Client->NotifyType[Index] == Type)
            return Index;
    }
    return -1;
}

static VOID
TestSessionBusy(BUSY_ANSWER Answer)
{
    static const char *Names[] = { "no answer", "No", "Yes" };
    RDP_CLIENT First, Second;
    RDP_SESSION_SET Before;
    DWORD Wait, Asked, Question = 0;
    LONG Index;

    if (!RdpTestAddUser(L"" USER))
        return;
    RdpClientStart(&First, USER, NULL);
    ok(RdpClientWaitConnected(&First), "%s: the first connection could not connect: 0x%08x\n", Names[Answer],
       First.Error);
    if (First.Alive)
    {
        if (!RdpClientAcceptBump(&First))
        {
            skip("%s: nobody is active at the console, so the first connection does not wait for anyone\n",
                 Names[Answer]);
            RdpClientStop(&First);
            LogoffUser();
            NetUserDel(NULL, L"" USER);
            return;
        }
        Sleep(3000);
        ok(!DesktopStarted(), "%s: the desktop started before the second connection\n", Names[Answer]);
        ok(RdpTestSessions(&Before), "%s: the sessions before the second connection could not be listed\n",
           Names[Answer]);
        RdpClientStart(&Second, USER, NULL);
        ok(RdpClientWaitConnected(&Second), "%s: the second connection could not connect: 0x%08x\n", Names[Answer],
           Second.Error);
        ok(RdpClientWaitNotify(&Second, LOGON_MSG_SESSION_BUSY_OPTIONS, 20000),
           "%s: the second connection was not asked about the busy session\n", Names[Answer]);
        Asked = GetTickCount();
        Index = FindNotify(&Second, LOGON_MSG_SESSION_BUSY_OPTIONS);
        if (Index >= 0)
        {
            Question = Second.NotifyData[Index];
            ok(RdpTestNewSession(&Before, Question),
               "%s: the busy question names session %lu, not the one of the second connection\n", Names[Answer],
               Question);
            Sleep(3000);
            if (Answer == BusyYes)
            {
                RdpClientPressKey(&Second, SCANCODE_TAB);
                Sleep(1000);
            }
            if (Answer != BusyNoAnswer)
                RdpClientPressKey(&Second, SCANCODE_RETURN);
        }
        for (Wait = 0; Wait < 600 && !Second.Disconnected && !First.Disconnected; Wait++)
            Sleep(100);
        Wait = GetTickCount() - Asked;
        for (Index = 0; Index < Second.NotifyCount; Index++)
            trace("%s: second connection notification %ld: 0x%08x data %u\n", Names[Answer], Index,
                  Second.NotifyType[Index], Second.NotifyData[Index]);
        trace("%s: a connection ended %lu ms after the question\n", Names[Answer], Wait);
        if (Answer == BusyYes)
        {
            ok(First.Disconnected, "%s: the first connection stayed\n", Names[Answer]);
            ok(First.ErrorInfo == ERRINFO_LOGOFF_BY_USER, "%s: the first connection ended with error info 0x%x\n",
               Names[Answer], First.ErrorInfo);
            ok(!Second.Disconnected && Second.Alive, "%s: the second connection ended: 0x%08x, error info 0x%x\n",
               Names[Answer], Second.Error, Second.ErrorInfo);
            for (Wait = 0; Wait < 100 && FindNotify(&Second, LOGON_MSG_SESSION_CONTINUE) < 0; Wait++)
                Sleep(100);
            Index = FindNotify(&Second, LOGON_MSG_SESSION_CONTINUE);
            ok(Index >= 0, "%s: the second connection was not told the session goes on\n", Names[Answer]);
            if (Index >= 0)
                ok(Second.NotifyData[Index] == Question, "%s: the session goes on in session %u, not %lu\n",
                   Names[Answer], Second.NotifyData[Index], Question);
        }
        else
        {
            ok(Second.Disconnected, "%s: the second connection stayed\n", Names[Answer]);
            ok(Second.ErrorInfo == ERRINFO_LOGOFF_BY_USER, "%s: the second connection ended with error info 0x%x\n",
               Names[Answer], Second.ErrorInfo);
            Index = FindNotify(&Second, LOGON_MSG_SESSION_TERMINATE);
            if (Answer == BusyNo)
            {
                ok(Index >= 0, "%s: the second connection was not told the session ends\n", Names[Answer]);
                if (Index >= 0)
                    ok(Second.NotifyData[Index] == Question, "%s: the end is told for session %u, not %lu\n",
                       Names[Answer], Second.NotifyData[Index], Question);
                /* TODO: how soon a "no" answer ends the second connection needs a non-timing check */
            }
            else
            {
                ok(Index < 0, "%s: the second connection was told the session ends\n", Names[Answer]);
                /* TODO: that an unanswered question ends the second connection only at its timeout needs a non-timing check */
            }
            ok(!First.Disconnected && First.Alive, "%s: the first connection ended: 0x%08x, error info 0x%x\n",
               Names[Answer], First.Error, First.ErrorInfo);
        }
        for (Wait = 0; Wait < 180 && !DesktopStarted(); Wait++)
            Sleep(1000);
        ok(DesktopStarted(), "%s: the desktop of the remaining connection did not start\n", Names[Answer]);
        RdpClientStop(&Second);
    }
    RdpClientStop(&First);
    LogoffUser();
    NetUserDel(NULL, L"" USER);
}

/* A second connection that comes while the first one of the same user waits to sign in is asked whether to give that up */
static VOID
RunSessionBusy(BUSY_ANSWER Answer)
{
    RDP_TEST_SETUP Setup;

    if (!RdpTestStart(&Setup))
        return;
    TestSessionBusy(Answer);
    RdpTestEnd(&Setup);
}

START_TEST(SessionBusy)
{
    RunSessionBusy(BusyNoAnswer);
}

START_TEST(SessionBusyNo)
{
    RunSessionBusy(BusyNo);
}

START_TEST(SessionBusyYes)
{
    RunSessionBusy(BusyYes);
}

#define BUSY_EXTRA 3

/* Each further connection that comes while a busy question of the same user is open is asked in a session of its own */
START_TEST(SessionBusyMany)
{
    RDP_TEST_SETUP Setup;
    RDP_SESSION_SET Before;
    RDP_CLIENT First, Extra[BUSY_EXTRA + 1];
    DWORD Wait, Session[BUSY_EXTRA + 1] = { 0 };
    LONG Index, Other, Found;

    if (!RdpTestStart(&Setup))
        return;
    if (!RdpTestAddUser(L"" USER))
    {
        RdpTestEnd(&Setup);
        return;
    }
    RdpClientStart(&First, USER, NULL);
    ok(RdpClientWaitConnected(&First), "the first connection could not connect: 0x%08x\n", First.Error);
    if (First.Alive && !RdpClientAcceptBump(&First))
    {
        skip("nobody is active at the console, so the first connection does not wait for anyone\n");
    }
    else if (First.Alive)
    {
        ok(RdpTestSessions(&Before), "the sessions before the extra connections could not be listed\n");
        for (Index = 0; Index <= BUSY_EXTRA; Index++)
            RdpClientStart(&Extra[Index], USER, NULL);
        for (Index = 0; Index <= BUSY_EXTRA; Index++)
        {
            ok(RdpClientWaitConnected(&Extra[Index]), "connection %ld could not connect: 0x%08x\n", Index + 2,
               Extra[Index].Error);
            ok(RdpClientWaitNotify(&Extra[Index], LOGON_MSG_SESSION_BUSY_OPTIONS, 20000),
               "connection %ld was not asked about the busy session\n", Index + 2);
            Found = FindNotify(&Extra[Index], LOGON_MSG_SESSION_BUSY_OPTIONS);
            if (Found >= 0)
                Session[Index] = Extra[Index].NotifyData[Found];
        }
        for (Index = 0; Index <= BUSY_EXTRA; Index++)
        {
            ok(RdpTestNewSession(&Before, Session[Index]), "connection %ld was asked in session %lu, which is not new\n",
               Index + 2, Session[Index]);
            for (Other = 0; Other < Index; Other++)
                ok(Session[Other] != Session[Index], "connections %ld and %ld were both asked in session %lu\n",
                   Other + 2, Index + 2, Session[Index]);
            ok(!Extra[Index].Disconnected, "connection %ld ended: error info 0x%x\n", Index + 2,
               Extra[Index].ErrorInfo);
        }
        ok(!First.Disconnected, "the first connection ended: error info 0x%x\n", First.ErrorInfo);
        for (Wait = 0; Wait < 180 && !DesktopStarted(); Wait++)
            Sleep(1000);
        for (Index = BUSY_EXTRA; Index >= 0; Index--)
            RdpClientStop(&Extra[Index]);
    }
    RdpClientStop(&First);
    LogoffUser();
    NetUserDel(NULL, L"" USER);
    RdpTestEnd(&Setup);
}
