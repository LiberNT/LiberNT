/*
 * PROJECT:     LiberNT qwinsta
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Show the sessions of Remote Desktop Services
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <stdlib.h>
#include <wchar.h>

#include <windef.h>
#include <winbase.h>
#include <winerror.h>
#include <wtsapi32.h>

#include <conutils.h>

#include <tscounter.h>
#include "resource.h"

#define NAME_WIDTH 26

static const PCWSTR States[] =
{
    L"Active", L"Conn", L"ConnQ", L"Shadow", L"Disc", L"Idle", L"Listen", L"Reset", L"Down", L"Init"
};

static BOOL
LocalServer(
    _In_ PCWSTR Name)
{
    WCHAR Computer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD Size = ARRAYSIZE(Computer);

    if (Name[0] == L'\\' && Name[1] == L'\\')
        Name += 2;
    if (!_wcsicmp(Name, L"localhost") || !wcscmp(Name, L".") || !wcscmp(Name, L"127.0.0.1") || !wcscmp(Name, L"::1"))
        return TRUE;
    return GetComputerNameW(Computer, &Size) && !_wcsicmp(Name, Computer);
}

#define SHOW_MODE    0x01
#define SHOW_FLOW    0x02
#define SHOW_CONNECT 0x04
#define SHOW_COUNTER 0x08
#define SHOW_VM      0x10

static ULONG
ShowOption(
    _In_ PCWSTR Option)
{
    if (!_wcsicmp(Option, L"mode"))
        return SHOW_MODE;
    if (!_wcsicmp(Option, L"flow"))
        return SHOW_FLOW;
    if (!_wcsicmp(Option, L"connect"))
        return SHOW_CONNECT;
    if (!_wcsicmp(Option, L"counter"))
        return SHOW_COUNTER;
    if (!_wcsicmp(Option, L"vm"))
        return SHOW_VM;
    return 0;
}

static UINT
HeaderOf(
    _In_ ULONG Show)
{
    if (Show & SHOW_VM)
        return IDS_HEADER_VM;
    if (Show & SHOW_MODE)
        return IDS_HEADER_MODE;
    if ((Show & (SHOW_FLOW | SHOW_CONNECT)) == (SHOW_FLOW | SHOW_CONNECT))
        return IDS_HEADER_FLOW_CONNECT;
    if (Show & SHOW_FLOW)
        return IDS_HEADER_FLOW;
    if (Show & SHOW_CONNECT)
        return IDS_HEADER_CONNECT;
    return IDS_HEADER;
}

static VOID
PrintError(
    _In_ DWORD Error)
{
    ConResPrintf(StdErr, IDS_ENUM_ERROR, Error);
    ConResPrintf(StdErr, IDS_ERROR, Error);
    if (ConMsgPuts(StdErr, FORMAT_MESSAGE_FROM_SYSTEM, NULL, Error, LANG_USER_DEFAULT) <= 0)
        ConPuts(StdErr, L"\n");
}

static VOID
PrintSession(
    _In_ const WTS_SESSION_INFOW *Session,
    _In_ DWORD Row,
    _In_ BOOL Current,
    _In_ ULONG Show)
{
    WCHAR Name[NAME_WIDTH + 1], Mark = Current ? L'>' : L' ';
    PCWSTR State = (ULONG)Session->State < ARRAYSIZE(States) ? States[Session->State] : L"";
    LPWSTR User = NULL;
    DWORD Size;

    lstrcpynW(Name, Session->pWinStationName ? Session->pWinStationName : L"", ARRAYSIZE(Name));
    if (!(Show & SHOW_VM))
        _wcslwr(Name);
    if ((Show & SHOW_VM) || !(Show & (SHOW_MODE | SHOW_FLOW | SHOW_CONNECT)))
    {
        if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, Session->SessionId, WTSUserName, &User, &Size))
            User = NULL;
    }
    if (Show & SHOW_VM)
        ConPrintf(StdOut, L"%4lu  %-26s%-20.20s%7lu   %-19s\n", Row, Name, User ? User : L"", Session->SessionId, State);
    else if (Show & SHOW_MODE)
    {
        ConPrintf(StdOut, L"%c%-26s%-8s%33snone%13s1\n", Mark, Name, State, L"", L"");
        if (Show & SHOW_FLOW)
            ConPrintf(StdOut, L"%33sflow:%36s\n", L"", L"");
        if (Show & SHOW_CONNECT)
            ConPrintf(StdOut, L"%33sconnect:%6scts%19s\n", L"", L"", L"");
    }
    else if ((Show & (SHOW_FLOW | SHOW_CONNECT)) == (SHOW_FLOW | SHOW_CONNECT))
        ConPrintf(StdOut, L"%c%-26s%37scts%19s\n", Mark, Name, L"", L"");
    else if (Show & SHOW_FLOW)
        ConPrintf(StdOut, L"%c%-26s%-8s%52s\n", Mark, Name, State, L"");
    else if (Show & SHOW_CONNECT)
        ConPrintf(StdOut, L"%c%-26s%-8s%25scts%19s\n", Mark, Name, State, L"", L"");
    else
        ConPrintf(StdOut, L"%c%-26s%-20.20s%7lu  %-8s%-12s%-8s\n", Mark, Name, User ? User : L"", Session->SessionId,
                  State, L"", L"");
    if (User)
        WTSFreeMemory(User);
}

static VOID
PrintCounters(VOID)
{
    BOOLEAN (WINAPI *GetCounters)(HANDLE, ULONG, PTS_COUNTER);
    TS_COUNTER Counters[3];
    HMODULE Winsta;
    ULONG Index;

    RtlZeroMemory(Counters, sizeof(Counters));
    for (Index = 0; Index < ARRAYSIZE(Counters); Index++)
        Counters[Index].counterHead.dwCounterID = TERMSRV_TOTAL_SESSIONS + Index;
    Winsta = LoadLibraryW(L"winsta.dll");
    GetCounters = Winsta ? (void *)GetProcAddress(Winsta, "WinStationGetTermSrvCountersValue") : NULL;
    if (!GetCounters || !GetCounters(NULL, ARRAYSIZE(Counters), Counters))
        return;
    ConResPrintf(StdOut, IDS_COUNTER_CREATED, Counters[0].dwValue);
    ConResPrintf(StdOut, IDS_COUNTER_DISCONNECTED, Counters[1].dwValue);
    ConResPrintf(StdOut, IDS_COUNTER_RECONNECTED, Counters[2].dwValue);
}

static BOOL
Matches(
    _In_ const WTS_SESSION_INFOW *Session,
    _In_opt_ PCWSTR Filter)
{
    LPWSTR User;
    WCHAR *End;
    DWORD Size;
    ULONG Id;
    BOOL Match;

    if (!Filter)
        return TRUE;
    Id = wcstoul(Filter, &End, 10);
    if (*Filter && !*End)
        return Id == Session->SessionId;
    if (Session->pWinStationName && !_wcsicmp(Session->pWinStationName, Filter))
        return TRUE;
    if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, Session->SessionId, WTSUserName, &User, &Size))
        return FALSE;
    Match = *User && !_wcsicmp(User, Filter);
    WTSFreeMemory(User);
    return Match;
}

int wmain(int argc, WCHAR *argv[])
{
    PCWSTR Filter = NULL, Server = NULL, Option;
    WTS_SESSION_INFOW *Sessions;
    DWORD Count, Index, Current = MAXDWORD, Row = 0;
    ULONG Show = 0, Flag;
    int Arg;

    ConInitStdStreams();

    for (Arg = 1; Arg < argc; Arg++)
    {
        if (argv[Arg][0] != L'/' && argv[Arg][0] != L'-')
        {
            if (Filter)
                goto invalid;
            Filter = argv[Arg];
            continue;
        }
        Option = argv[Arg] + 1;
        if (!wcscmp(Option, L"?"))
        {
            ConResPuts(StdOut, IDS_USAGE);
            return 0;
        }
        if (!_wcsnicmp(Option, L"server:", 7) && Option[7])
            Server = Option + 7;
        else if ((Flag = ShowOption(Option)) != 0)
            Show |= Flag;
        else
            goto invalid;
    }

    if (Server && !LocalServer(Server))
    {
        /* FIXME: sessions of another server are not queried */
        PrintError(RPC_S_SERVER_UNAVAILABLE);
        return 1;
    }
    if (!WTSEnumerateSessionsW(WTS_CURRENT_SERVER_HANDLE, 0, 1, &Sessions, &Count))
    {
        PrintError(GetLastError());
        return 1;
    }
    if (!Server && !ProcessIdToSessionId(GetCurrentProcessId(), &Current))
        Current = MAXDWORD;

    for (Index = 0; Index < Count; Index++)
    {
        if (!Matches(&Sessions[Index], Filter))
            continue;
        if (!Row)
            ConResPuts(StdOut, HeaderOf(Show));
        PrintSession(&Sessions[Index], Row++, Sessions[Index].SessionId == Current && !(Show & SHOW_VM), Show);
    }
    WTSFreeMemory(Sessions);
    if (Show & SHOW_COUNTER)
        PrintCounters();
    if (!Row && Filter)
        ConResPrintf(StdOut, IDS_NO_SESSION, Filter);
    return 0;

invalid:
    ConResPuts(StdErr, IDS_INVALID);
    ConResPuts(StdErr, IDS_USAGE);
    return 1;
}
