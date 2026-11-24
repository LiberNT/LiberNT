/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that queries against the process window station leave no reference behind
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include "precomp.h"

#define QUERY_ROUNDS 20

typedef struct
{
    UCHAR Tag[4];
    ULONG PagedAllocs;
    ULONG PagedFrees;
    SIZE_T PagedUsed;
    ULONG NonPagedAllocs;
    ULONG NonPagedFrees;
    SIZE_T NonPagedUsed;
} TEST_POOLTAG;

typedef struct
{
    ULONG Count;
    TEST_POOLTAG TagInfo[1];
} TEST_POOLTAG_INFORMATION;

static LONG
AtomTableBlocks(VOID)
{
    typedef LONG (NTAPI *PQUERY)(ULONG, PVOID, ULONG, PULONG);
    PQUERY Query = (PQUERY)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation");
    TEST_POOLTAG_INFORMATION *Info;
    ULONG Size = 1 << 20, Index;
    LONG Blocks = -1;

    Info = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Info && Query && Query(22, Info, Size, NULL) >= 0)
    {
        Blocks = 0;
        for (Index = 0; Index < Info->Count; Index++)
        {
            if (!memcmp(Info->TagInfo[Index].Tag, "AtoT", 4))
            {
                Blocks = (LONG)(Info->TagInfo[Index].PagedAllocs - Info->TagInfo[Index].PagedFrees +
                                Info->TagInfo[Index].NonPagedAllocs - Info->TagInfo[Index].NonPagedFrees);
            }
        }
    }
    if (Info)
        HeapFree(GetProcessHeap(), 0, Info);
    return Blocks;
}

START_TEST(WindowStationProcessQuery)
{
    HWINSTA Original, Station, Opened;
    LONG Before, After;
    ULONG Round, Wait;
    int Layouts;

    Before = AtomTableBlocks();
    if (Before < 0)
    {
        skip("Pool tag information is not available\n");
        return;
    }
    Original = GetProcessWindowStation();
    Station = CreateWindowStationW(L"LntProcessQuery", 0, WINSTA_ALL_ACCESS, NULL);
    ok(Station != NULL, "CreateWindowStationW failed: %lu\n", GetLastError());
    if (!Station)
        return;

    ok(SetProcessWindowStation(Station), "SetProcessWindowStation failed: %lu\n", GetLastError());
    for (Round = 0; Round < QUERY_ROUNDS; Round++)
    {
        Layouts = GetKeyboardLayoutList(0, NULL);
        ok(Layouts >= 0, "GetKeyboardLayoutList returned %d\n", Layouts);
    }
    ok(SetProcessWindowStation(Original), "restoring the process window station failed: %lu\n", GetLastError());
    ok(CloseWindowStation(Station), "CloseWindowStation failed: %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Opened = OpenWindowStationW(L"LntProcessQuery", FALSE, WINSTA_ENUMDESKTOPS);
    ok(Opened == NULL && GetLastError() == ERROR_FILE_NOT_FOUND,
       "the station could still be opened after its last handle closed: %p, %lu\n", Opened, GetLastError());
    if (Opened)
        CloseWindowStation(Opened);

    for (Wait = 0; Wait < 50 && (After = AtomTableBlocks()) != Before; Wait++)
        Sleep(100);
    ok(After == Before, "%u keyboard layout queries left %ld atom tables behind (%ld -> %ld)\n",
       QUERY_ROUNDS, After - Before, Before, After);
}
