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
            RdpClientStart(&Second, USER, NULL);
            ok(RdpClientWaitConnected(&Second), "the second connection could not connect: 0x%08x\n", Second.Error);
            for (Wait = 0; Wait < 900 && !Second.Disconnected; Wait++)
                Sleep(100);
            for (Index = 0; Index < Second.NotifyCount; Index++)
                trace("second connection notification %ld: 0x%08x data %u\n", Index, Second.NotifyType[Index],
                      Second.NotifyData[Index]);
            ok(Second.Disconnected, "the second connection stayed\n");
            ok(Second.ErrorInfo == ERRINFO_LOGOFF_BY_USER, "the second connection ended with error info 0x%x\n",
               Second.ErrorInfo);
            ok(Second.NotifyCount >= 1 && Second.NotifyType[0] == 0xFFFFFFF8 && Second.NotifyData[0] == 3,
               "the second connection was not asked about the busy session\n");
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

#define LOGON_MSG_SESSION_BUSY_OPTIONS 0xFFFFFFF8
#define LOGON_MSG_BUMP_OPTIONS         0xFFFFFFFB
#define LOGON_MSG_SESSION_TERMINATE    0xFFFFFFFD
#define LOGON_MSG_SESSION_CONTINUE     0xFFFFFFFE
#define LOGON_WARNING                  3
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
    DWORD Wait, Asked;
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
        RdpClientStart(&Second, USER, NULL);
        ok(RdpClientWaitConnected(&Second), "%s: the second connection could not connect: 0x%08x\n", Names[Answer],
           Second.Error);
        ok(RdpClientWaitNotify(&Second, LOGON_MSG_SESSION_BUSY_OPTIONS, 20000),
           "%s: the second connection was not asked about the busy session\n", Names[Answer]);
        Asked = GetTickCount();
        Index = FindNotify(&Second, LOGON_MSG_SESSION_BUSY_OPTIONS);
        if (Index >= 0)
        {
            ok(Second.NotifyData[Index] == LOGON_WARNING, "%s: the busy question came with data %u\n", Names[Answer],
               Second.NotifyData[Index]);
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
            ok(Index >= 0 && Second.NotifyData[Index] == LOGON_WARNING,
               "%s: the second connection was not told the session goes on\n", Names[Answer]);
        }
        else
        {
            ok(Second.Disconnected, "%s: the second connection stayed\n", Names[Answer]);
            ok(Second.ErrorInfo == ERRINFO_LOGOFF_BY_USER, "%s: the second connection ended with error info 0x%x\n",
               Names[Answer], Second.ErrorInfo);
            Index = FindNotify(&Second, LOGON_MSG_SESSION_TERMINATE);
            if (Answer == BusyNo)
            {
                ok(Index >= 0 && Second.NotifyData[Index] == LOGON_WARNING,
                   "%s: the second connection was not told the session ends\n", Names[Answer]);
                ok(Wait < 15000, "%s: the second connection ended %lu ms after the question\n", Names[Answer], Wait);
            }
            else
            {
                ok(Index < 0, "%s: the second connection was told the session ends\n", Names[Answer]);
                ok(Wait >= 25000, "%s: the second connection ended %lu ms after the question\n", Names[Answer], Wait);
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
