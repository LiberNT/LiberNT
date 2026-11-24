/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that a desktop whose heap cannot be created leaves no heap mapping behind
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include "precomp.h"

#define FAILED_ROUNDS 50

typedef struct
{
    ULONG Tag;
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

static SIZE_T
TagUsage(ULONG Tag)
{
    typedef LONG (NTAPI *PQUERY)(ULONG, PVOID, ULONG, PULONG);
    PQUERY Query = (PQUERY)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation");
    TEST_POOLTAG_INFORMATION *Info;
    ULONG Size = 1 << 20, Length = 0, i;
    SIZE_T Used = 0;

    Info = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Info && Query && Query(22, Info, Size, &Length) >= 0)
    {
        for (i = 0; i < Info->Count; i++)
        {
            if (Info->TagInfo[i].Tag == Tag)
                Used = Info->TagInfo[i].NonPagedUsed + Info->TagInfo[i].PagedUsed;
        }
    }
    if (Info)
        HeapFree(GetProcessHeap(), 0, Info);
    return Used;
}

START_TEST(DesktopHeapCreateFailure)
{
    WCHAR Name[64];
    HANDLE Fail;
    HDESK Desktop;
    DWORD Session = 0;
    SIZE_T Before, After;
    ULONG Round, Failed = 0;

    ProcessIdToSessionId(GetCurrentProcessId(), &Session);
    wsprintfW(Name, L"Global\\LiberNTUserHeapCreateFail-%lu", Session);
    Fail = CreateEventW(NULL, TRUE, FALSE, Name);
    if (!Fail)
    {
        skip("Creating the fault event needs the global namespace: %lu\n", GetLastError());
        return;
    }

    Desktop = CreateDesktopW(L"LntHeapFailProbe", NULL, NULL, 0, GENERIC_ALL, NULL);
    if (Desktop)
    {
        CloseDesktop(Desktop);
        CloseHandle(Fail);
        skip("This build has no heap creation fault hook\n");
        return;
    }

    Before = TagUsage('rCmM');
    for (Round = 0; Round < FAILED_ROUNDS; Round++)
    {
        wsprintfW(Name, L"LntHeapFail%lu", Round);
        Desktop = CreateDesktopW(Name, NULL, NULL, 0, GENERIC_ALL, NULL);
        if (Desktop)
            CloseDesktop(Desktop);
        else
            Failed++;
    }
    After = TagUsage('rCmM');
    CloseHandle(Fail);

    ok(Failed == FAILED_ROUNDS, "only %lu of %u desktop creations failed\n", Failed, FAILED_ROUNDS);
    ok(After < Before + 256 * 1024,
       "%lu failed desktop creations left %lu bytes of section memory behind (%lu -> %lu)\n",
       Failed, (ULONG)(After - Before), (ULONG)Before, (ULONG)After);

    Desktop = CreateDesktopW(L"LntHeapFailAfter", NULL, NULL, 0, GENERIC_ALL, NULL);
    ok(Desktop != NULL, "CreateDesktopW failed after the fault was cleared: %lu\n", GetLastError());
    if (Desktop)
        CloseDesktop(Desktop);
}
