/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that a desktop whose creation fails before it is complete is never listed and leaves its name free
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include "precomp.h"

#define FAILED_ROUNDS 20

typedef struct
{
    PCWSTR Name;
    BOOL Found;
} DESKTOP_SEARCH;

static BOOL CALLBACK
FindDesktop(LPWSTR Desktop, LPARAM Parameter)
{
    DESKTOP_SEARCH *Search = (DESKTOP_SEARCH *)Parameter;

    if (!lstrcmpiW(Desktop, Search->Name))
        Search->Found = TRUE;
    return TRUE;
}

static BOOL
DesktopListed(PCWSTR Name)
{
    DESKTOP_SEARCH Search = { Name, FALSE };

    EnumDesktopsW(GetProcessWindowStation(), FindDesktop, (LPARAM)&Search);
    return Search.Found;
}

static VOID
FailCreation(PCWSTR Fault, PCWSTR What)
{
    WCHAR Name[64];
    HANDLE Event;
    HDESK Desktop;
    DWORD Session = 0;
    ULONG Round, Failed = 0, Listed = 0;

    ProcessIdToSessionId(GetCurrentProcessId(), &Session);
    wsprintfW(Name, L"Global\\%ls-%lu", Fault, Session);
    Event = CreateEventW(NULL, TRUE, FALSE, Name);
    if (!Event)
    {
        skip("%ls: creating the fault event needs the global namespace: %lu\n", What, GetLastError());
        return;
    }

    Desktop = CreateDesktopW(L"LntPartialProbe", NULL, NULL, 0, GENERIC_ALL, NULL);
    if (Desktop)
    {
        CloseDesktop(Desktop);
        CloseHandle(Event);
        skip("%ls: this build has no creation fault hook\n", What);
        return;
    }

    for (Round = 0; Round < FAILED_ROUNDS; Round++)
    {
        wsprintfW(Name, L"LntPartial%ls%lu", What, Round);
        Desktop = CreateDesktopW(Name, NULL, NULL, 0, GENERIC_ALL, NULL);
        if (Desktop)
            CloseDesktop(Desktop);
        else
            Failed++;
        if (DesktopListed(Name))
            Listed++;
    }
    CloseHandle(Event);

    ok(Failed == FAILED_ROUNDS, "%ls: only %lu of %u desktop creations failed\n", What, Failed, FAILED_ROUNDS);
    ok(Listed == 0, "%ls: %lu failed desktops were listed in the window station\n", What, Listed);

    for (Round = 0; Round < FAILED_ROUNDS; Round++)
    {
        wsprintfW(Name, L"LntPartial%ls%lu", What, Round);
        Desktop = CreateDesktopW(Name, NULL, NULL, 0, GENERIC_ALL, NULL);
        ok(Desktop != NULL, "%ls: recreating %ls after the failure failed: %lu\n", What, Name, GetLastError());
        if (!Desktop)
            continue;
        ok(DesktopListed(Name), "%ls: the recreated %ls is not listed\n", What, Name);
        CloseDesktop(Desktop);
    }
}

START_TEST(DesktopPartialCreation)
{
    FailCreation(L"LiberNTDesktopSecurityFail", L"Security");
    FailCreation(L"LiberNTDesktopInfoFail", L"DesktopInfo");
    FailCreation(L"LiberNTUserHeapCreateFail", L"Heap");
}
