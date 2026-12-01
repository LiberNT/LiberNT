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

/* FIXME: the line, flow and connection settings, the counters and the sessions of virtual machines are not shown */
static BOOL
SettingsOption(
    _In_ PCWSTR Option)
{
    return !_wcsicmp(Option, L"mode") || !_wcsicmp(Option, L"flow") || !_wcsicmp(Option, L"connect") ||
           !_wcsicmp(Option, L"counter") || !_wcsicmp(Option, L"vm");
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
    _In_ BOOL Current)
{
    WCHAR Name[NAME_WIDTH + 1];
    LPWSTR User = NULL;
    DWORD Size;

    lstrcpynW(Name, Session->pWinStationName ? Session->pWinStationName : L"", ARRAYSIZE(Name));
    _wcslwr(Name);
    if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, Session->SessionId, WTSUserName, &User, &Size))
        User = NULL;
    ConPrintf(StdOut, L"%c%-26s%-20.20s%7lu  %-8s%-12s%-8s\n", Current ? L'>' : L' ', Name, User ? User : L"",
              Session->SessionId,
              (ULONG)Session->State < ARRAYSIZE(States) ? States[Session->State] : L"", L"", L"");
    if (User)
        WTSFreeMemory(User);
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
    DWORD Count, Index, Current = MAXDWORD;
    BOOL Shown = FALSE;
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
        else if (!SettingsOption(Option))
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
        if (!Shown)
            ConResPuts(StdOut, IDS_HEADER);
        Shown = TRUE;
        PrintSession(&Sessions[Index], Sessions[Index].SessionId == Current);
    }
    WTSFreeMemory(Sessions);
    if (!Shown && Filter)
        ConResPrintf(StdOut, IDS_NO_SESSION, Filter);
    return 0;

invalid:
    ConResPuts(StdErr, IDS_INVALID);
    ConResPuts(StdErr, IDS_USAGE);
    return 1;
}
