/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Many processes running at once each see only their own page at the same virtual address
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define CHILD_COUNT     300
#define ROUNDS          400
#define PAGE_WORDS      (4096 / sizeof(ULONG64))
#define FIXED_ADDRESS   ((PVOID)(ULONG_PTR)0x40000000)

static
ULONG64
Pattern(
    _In_ ULONG Index,
    _In_ ULONG Word)
{
    return ((ULONG64)(Index + 1) << 32) | (Word * 0x9E3779B1UL);
}

static
VOID
RunChild(
    _In_ ULONG Index,
    _In_ PCSTR Ready,
    _In_ PCSTR Go,
    _In_ DWORD ParentId)
{
    volatile ULONG64 *Page;
    HANDLE ReadySemaphore, Handles[2];
    ULONG Round, Word, Mismatches = 0;

    ReadySemaphore = OpenSemaphoreA(SEMAPHORE_MODIFY_STATE, FALSE, Ready);
    Handles[0] = OpenEventA(SYNCHRONIZE, FALSE, Go);
    Handles[1] = OpenProcess(SYNCHRONIZE, FALSE, ParentId);
    if (!ReadySemaphore || !Handles[0] || !Handles[1])
        ExitProcess(2);

    Page = VirtualAlloc(FIXED_ADDRESS, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (Page != FIXED_ADDRESS)
        ExitProcess(3);
    for (Word = 0; Word < PAGE_WORDS; Word++)
        Page[Word] = Pattern(Index, Word);

    ReleaseSemaphore(ReadySemaphore, 1, NULL);
    if (WaitForMultipleObjects(2, Handles, FALSE, INFINITE) != WAIT_OBJECT_0)
        ExitProcess(4);

    for (Round = 0; Round < ROUNDS; Round++)
    {
        for (Word = 0; Word < PAGE_WORDS; Word++)
        {
            if (Page[Word] != Pattern(Index, Word))
                Mismatches++;
        }
        SwitchToThread();
    }

    ExitProcess(Mismatches ? 0x100 + min(Mismatches, 0xFF) : 0);
}

START_TEST(ProcessAddressSpaceIsolation)
{
    static PROCESS_INFORMATION Children[CHILD_COUNT];
    CHAR Path[MAX_PATH], CommandLine[MAX_PATH + 160], Ready[64], Go[64];
    STARTUPINFOA Startup = { sizeof(Startup) };
    HANDLE ReadySemaphore, GoEvent;
    ULONG Started = 0, Waited = 0, Clean = 0, Isolation = 0, Other = 0;
    char **Arguments;
    ULONG i;

    if (winetest_get_mainargs(&Arguments) >= 7 && !strcmp(Arguments[2], "child"))
    {
        RunChild(strtoul(Arguments[3], NULL, 10), Arguments[4], Arguments[5], strtoul(Arguments[6], NULL, 10));
        return;
    }

    sprintf(Ready, "Local\\AddressSpaceIsolationReady%lu", GetCurrentProcessId());
    sprintf(Go, "Local\\AddressSpaceIsolationGo%lu", GetCurrentProcessId());
    ReadySemaphore = CreateSemaphoreA(NULL, 0, CHILD_COUNT, Ready);
    GoEvent = CreateEventA(NULL, TRUE, FALSE, Go);
    ok(ReadySemaphore != NULL && GoEvent != NULL, "CreateSemaphore/CreateEvent failed: %lu\n", GetLastError());
    if (!ReadySemaphore || !GoEvent)
        return;
    GetModuleFileNameA(NULL, Path, sizeof(Path));

    for (i = 0; i < CHILD_COUNT; i++)
    {
        snprintf(CommandLine, sizeof(CommandLine), "\"%s\" ProcessAddressSpaceIsolation child %lu %s %s %lu", Path, i, Ready, Go, GetCurrentProcessId());
        if (!CreateProcessA(NULL, CommandLine, NULL, NULL, FALSE, DETACHED_PROCESS, NULL, NULL, &Startup, &Children[i]))
            break;
        CloseHandle(Children[i].hThread);
        Started++;
    }
    ok(Started == CHILD_COUNT, "started %lu of %u children, error %lu\n", Started, CHILD_COUNT, GetLastError());

    for (i = 0; i < Started; i++)
    {
        if (WaitForSingleObject(ReadySemaphore, 60000) != WAIT_OBJECT_0)
            break;
    }
    ok(i == Started, "%lu of %lu children mapped their page\n", i, Started);
    SetEvent(GoEvent);

    for (i = 0; i < Started; i++)
    {
        DWORD ExitCode = 0xFFFFFFFF;

        if (WaitForSingleObject(Children[i].hProcess, 120000) == WAIT_OBJECT_0)
        {
            Waited++;
            GetExitCodeProcess(Children[i].hProcess, &ExitCode);
            if (ExitCode == 0)
                Clean++;
            else if (ExitCode >= 0x100 && ExitCode < 0x200)
                Isolation++;
            else
                Other++;
        }
        else
        {
            TerminateProcess(Children[i].hProcess, 1);
            WaitForSingleObject(Children[i].hProcess, 10000);
        }
        CloseHandle(Children[i].hProcess);
    }

    ok(Waited == Started, "%lu of %lu children exited\n", Waited, Started);
    ok(Isolation == 0, "%lu children read another process's data at their own address\n", Isolation);
    ok(Other == 0, "%lu children failed to set up\n", Other);
    ok(Clean == CHILD_COUNT, "%lu of %u children ran clean\n", Clean, CHILD_COUNT);

    CloseHandle(GoEvent);
    CloseHandle(ReadySemaphore);
}
