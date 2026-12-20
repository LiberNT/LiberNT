/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests that pseudo console handles release their memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef HRESULT (WINAPI *PCREATE_PSEUDO_CONSOLE)(COORD, HANDLE, HANDLE, DWORD, HPCON *);
typedef VOID (WINAPI *PCLOSE_PSEUDO_CONSOLE)(HPCON);

#define FAILED_CREATES 64
#define CLOSE_CYCLES 4
#define CLOSE_SNAPSHOT 3

static PCREATE_PSEUDO_CONSOLE pCreatePseudoConsole;
static PCLOSE_PSEUDO_CONSOLE pClosePseudoConsole;

static BOOL
IsBusyBlock(PVOID Block)
{
    PROCESS_HEAP_ENTRY Entry = { 0 };
    BOOL Found = FALSE;
    HANDLE Heap = GetProcessHeap();

    HeapLock(Heap);
    while (HeapWalk(Heap, &Entry))
    {
        if ((Entry.wFlags & PROCESS_HEAP_ENTRY_BUSY) && Entry.lpData == Block)
        {
            Found = TRUE;
            break;
        }
    }
    HeapUnlock(Heap);
    return Found;
}

static SIZE_T
BusyBytes(VOID)
{
    PROCESS_HEAP_ENTRY Entry = { 0 };
    SIZE_T Total = 0;
    HANDLE Heap = GetProcessHeap();

    HeapLock(Heap);
    while (HeapWalk(Heap, &Entry))
    {
        if (Entry.wFlags & PROCESS_HEAP_ENTRY_BUSY)
            Total += Entry.cbData;
    }
    HeapUnlock(Heap);
    return Total;
}

static DWORD WINAPI
DrainThread(PVOID Parameter)
{
    CHAR Buffer[512];
    DWORD Count;

    while (ReadFile((HANDLE)Parameter, Buffer, sizeof(Buffer), &Count, NULL) && Count)
        ;
    return 0;
}

static BOOL
CreateAndClose(PBOOL Leaked)
{
    COORD Size = { 80, 25 };
    HANDLE InRead, InWrite, OutRead, OutWrite, Drain;
    HANDLE Saved[CLOSE_SNAPSHOT];
    HPCON Console = NULL;
    HRESULT Result;
    BOOL Tracked;

    *Leaked = FALSE;
    if (!CreatePipe(&InRead, &InWrite, NULL, 0))
        return FALSE;
    if (!CreatePipe(&OutRead, &OutWrite, NULL, 0))
    {
        CloseHandle(InRead);
        CloseHandle(InWrite);
        return FALSE;
    }
    Result = pCreatePseudoConsole(Size, InRead, OutWrite, 0, &Console);
    ok(Result == S_OK, "CreatePseudoConsole returned 0x%08lx\n", Result);
    CloseHandle(InRead);
    CloseHandle(OutWrite);
    if (Result != S_OK)
    {
        CloseHandle(InWrite);
        CloseHandle(OutRead);
        return FALSE;
    }
    Drain = CreateThread(NULL, 0, DrainThread, OutRead, 0, NULL);
    ok(Drain != NULL, "CreateThread failed: %lu\n", GetLastError());

    Tracked = IsBusyBlock(Console);
    if (Tracked)
        CopyMemory(Saved, Console, sizeof(Saved));
    pClosePseudoConsole(Console);
    if (Tracked)
        *Leaked = IsBusyBlock(Console) && !memcmp(Console, Saved, sizeof(Saved));

    CloseHandle(InWrite);
    if (Drain)
    {
        ok(WaitForSingleObject(Drain, 10000) == WAIT_OBJECT_0, "the output pipe was not closed\n");
        CloseHandle(Drain);
    }
    CloseHandle(OutRead);
    return Tracked;
}

static VOID
TestCloseFreesHandle(VOID)
{
    ULONG i, Tracked = 0, Leaked = 0;
    BOOL Leak;

    for (i = 0; i < CLOSE_CYCLES; i++)
    {
        if (CreateAndClose(&Leak))
            Tracked++;
        if (Leak)
            Leaked++;
    }
    if (!Tracked)
    {
        skip("the pseudo console handle is not a process heap block\n");
        return;
    }
    ok(Leaked == 0, "%lu of %lu pseudo console blocks are still allocated and unchanged after ClosePseudoConsole\n",
       Leaked, Tracked);
}

static VOID
TestFailedCreateFreesHandle(VOID)
{
    COORD Size = { 80, 25 };
    HANDLE InRead, InWrite, Invalid = (HANDLE)(ULONG_PTR)0x7ffc;
    HPCON Console;
    HRESULT Result;
    SIZE_T Before, After;
    ULONG i, Failed = 0;

    if (!CreatePipe(&InRead, &InWrite, NULL, 0))
    {
        skip("CreatePipe failed: %lu\n", GetLastError());
        return;
    }
    Result = pCreatePseudoConsole(Size, InRead, Invalid, 0, &Console);
    ok(FAILED(Result), "CreatePseudoConsole with an invalid output handle returned 0x%08lx\n", Result);
    if (SUCCEEDED(Result))
    {
        pClosePseudoConsole(Console);
        CloseHandle(InRead);
        CloseHandle(InWrite);
        return;
    }

    Before = BusyBytes();
    for (i = 0; i < FAILED_CREATES; i++)
    {
        if (FAILED(pCreatePseudoConsole(Size, InRead, Invalid, 0, &Console)))
            Failed++;
    }
    After = BusyBytes();
    ok(Failed == FAILED_CREATES, "%lu of %u creations failed\n", Failed, FAILED_CREATES);
    ok(After <= Before + FAILED_CREATES * 8,
       "%u failed creations left %Iu more bytes allocated (%Iu before, %Iu after)\n",
       FAILED_CREATES, (size_t)(After - Before), (size_t)Before, (size_t)After);

    CloseHandle(InRead);
    CloseHandle(InWrite);
}

START_TEST(PseudoConsoleLifetime)
{
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");

    pCreatePseudoConsole = (PCREATE_PSEUDO_CONSOLE)GetProcAddress(Kernel32, "CreatePseudoConsole");
    pClosePseudoConsole = (PCLOSE_PSEUDO_CONSOLE)GetProcAddress(Kernel32, "ClosePseudoConsole");
    if (!pCreatePseudoConsole || !pClosePseudoConsole)
    {
        skip("the pseudo console API is not available\n");
        return;
    }
    TestCloseFreesHandle();
    TestFailedCreateFreesHandle();
}
