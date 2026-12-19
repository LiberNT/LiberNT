/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that inbox driver INFs carry the inbox driver date, so dated vendor drivers outrank them
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <setupapi.h>

static const PCWSTR InboxInfs[] =
{
    L"inteli2c.inf",
    L"intelgpio.inf",
    L"netbasic.inf",
};

static VOID
CheckInboxDate(PCWSTR Name)
{
    WCHAR Path[MAX_PATH], Date[32] = L"";
    INFCONTEXT Context;
    HINF Inf;

    GetWindowsDirectoryW(Path, ARRAYSIZE(Path));
    lstrcatW(Path, L"\\inf\\");
    lstrcatW(Path, Name);
    if (GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES)
    {
        skip("%ls is not installed\n", Name);
        return;
    }
    Inf = SetupOpenInfFileW(Path, NULL, INF_STYLE_WIN4, NULL);
    ok(Inf != INVALID_HANDLE_VALUE, "SetupOpenInfFileW(%ls) failed: %lu\n", Name, GetLastError());
    if (Inf == INVALID_HANDLE_VALUE)
        return;
    ok(SetupFindFirstLineW(Inf, L"Version", L"DriverVer", &Context) &&
       SetupGetStringFieldW(&Context, 1, Date, ARRAYSIZE(Date), NULL),
       "%ls has no DriverVer date: %lu\n", Name, GetLastError());
    ok(!wcscmp(Date, L"06/21/2006"), "%ls is dated %ls, a vendor driver of the same rank dated before it loses\n",
       Name, Date);
    SetupCloseInfFile(Inf);
}

START_TEST(InboxDriverDate)
{
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(InboxInfs); Index++)
        CheckInboxDate(InboxInfs[Index]);
}
