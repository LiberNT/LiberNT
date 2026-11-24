/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that opening a window station by name leaves no reference behind
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include "precomp.h"

#define STATION_ROUNDS 20
#define OPENS_PER_ROUND 5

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

static VOID
OpenStationRound(ULONG Round)
{
    WCHAR Name[64];
    HWINSTA Created, Opened;
    ULONG Open;

    wsprintfW(Name, L"LntOpenByName%lu", Round);
    Created = CreateWindowStationW(Name, 0, WINSTA_ALL_ACCESS, NULL);
    ok(Created != NULL, "CreateWindowStationW(%ls) failed: %lu\n", Name, GetLastError());
    if (!Created)
        return;

    for (Open = 0; Open < OPENS_PER_ROUND; Open++)
    {
        Opened = OpenWindowStationW(Name, FALSE, WINSTA_ENUMDESKTOPS);
        ok(Opened != NULL && Opened != Created, "OpenWindowStationW(%ls) returned %p: %lu\n", Name, Opened,
           GetLastError());
        if (Opened)
            ok(CloseWindowStation(Opened), "closing an opened %ls failed: %lu\n", Name, GetLastError());
    }

    Opened = CreateWindowStationW(Name, 0, WINSTA_ALL_ACCESS, NULL);
    ok(Opened != NULL && Opened != Created, "CreateWindowStationW of the existing %ls returned %p: %lu\n", Name,
       Opened, GetLastError());
    if (Opened)
        ok(CloseWindowStation(Opened), "closing a reopened %ls failed: %lu\n", Name, GetLastError());

    ok(CloseWindowStation(Created), "closing the created %ls failed: %lu\n", Name, GetLastError());
    SetLastError(0xdeadbeef);
    Opened = OpenWindowStationW(Name, FALSE, WINSTA_ENUMDESKTOPS);
    ok(Opened == NULL && GetLastError() == ERROR_FILE_NOT_FOUND,
       "%ls could still be opened after its last handle closed: %p, %lu\n", Name, Opened, GetLastError());
    if (Opened)
        CloseWindowStation(Opened);
}

static VOID
OpenDeniedStation(VOID)
{
    SECURITY_DESCRIPTOR Descriptor;
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), &Descriptor, FALSE };
    ACL Empty;
    HWINSTA Created, Opened;

    InitializeAcl(&Empty, sizeof(Empty), ACL_REVISION);
    InitializeSecurityDescriptor(&Descriptor, SECURITY_DESCRIPTOR_REVISION);
    SetSecurityDescriptorDacl(&Descriptor, TRUE, &Empty, FALSE);
    Created = CreateWindowStationW(L"LntOpenByNameDenied", 0, WINSTA_ALL_ACCESS, &Attributes);
    ok(Created != NULL, "CreateWindowStationW with an empty DACL failed: %lu\n", GetLastError());
    if (!Created)
        return;

    SetLastError(0xdeadbeef);
    Opened = OpenWindowStationW(L"LntOpenByNameDenied", FALSE, WINSTA_ENUMDESKTOPS);
    ok(Opened == NULL && GetLastError() == ERROR_ACCESS_DENIED,
       "opening a station whose DACL grants nothing returned %p: %lu\n", Opened, GetLastError());
    if (Opened)
        CloseWindowStation(Opened);
    ok(CloseWindowStation(Created), "closing the denied station failed: %lu\n", GetLastError());
}

START_TEST(WindowStationOpenByName)
{
    LONG Before, After;
    ULONG Round, Wait;

    Before = AtomTableBlocks();
    if (Before < 0)
    {
        skip("Pool tag information is not available\n");
        return;
    }

    for (Round = 0; Round < STATION_ROUNDS; Round++)
        OpenStationRound(Round);
    OpenDeniedStation();

    for (Wait = 0; Wait < 50 && (After = AtomTableBlocks()) != Before; Wait++)
        Sleep(100);
    ok(After == Before, "%u stations opened by name left %ld atom tables behind (%ld -> %ld)\n",
       STATION_ROUNDS, After - Before, Before, After);
}
