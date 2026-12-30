/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for OfferVirtualMemory and ReclaimVirtualMemory
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define PAGE 0x1000
#define PAGES 16

static DWORD (WINAPI *pOfferVirtualMemory)(PVOID, SIZE_T, ULONG);
static DWORD (WINAPI *pReclaimVirtualMemory)(void const *, SIZE_T);

static DWORD Protection(BYTE *Address)
{
    MEMORY_BASIC_INFORMATION Information;

    return VirtualQuery(Address, &Information, sizeof(Information)) ? Information.Protect : ~0u;
}

static void CheckPages(const char *Name, BYTE *Memory, UINT First, UINT Count)
{
    UINT i;

    for (i = 0; i < PAGES; i++)
    {
        const BOOL Offered = i >= First && i < First + Count;

        ok(Protection(Memory + i * PAGE) == (Offered ? PAGE_NOACCESS : PAGE_READWRITE), "%s: page %u has the protection 0x%lx\n",
           Name, i, Protection(Memory + i * PAGE));
    }
}

START_TEST(OfferVirtualMemory)
{
    HMODULE Module = GetModuleHandleW(L"kernelbase.dll");
    BYTE *Memory;
    DWORD Result;
    int Priority, i;

    pOfferVirtualMemory = (void *)GetProcAddress(Module, "OfferVirtualMemory");
    pReclaimVirtualMemory = (void *)GetProcAddress(Module, "ReclaimVirtualMemory");
    ok(pOfferVirtualMemory && pReclaimVirtualMemory, "OfferVirtualMemory or ReclaimVirtualMemory is missing\n");
    if (!pOfferVirtualMemory || !pReclaimVirtualMemory)
        return;

    Memory = VirtualAlloc(NULL, PAGES * PAGE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ok(Memory != NULL, "no memory\n");
    if (!Memory)
        return;

    SetLastError(0xbeef);
    ok_long(pOfferVirtualMemory(NULL, PAGE, 1), ERROR_INVALID_PARAMETER);
    ok_long(pOfferVirtualMemory(NULL, 0, 1), ERROR_INVALID_PARAMETER);
    ok_long(pOfferVirtualMemory(Memory, 0, 1), ERROR_INVALID_PARAMETER);
    ok_long(pOfferVirtualMemory(Memory + 1, PAGE, 1), ERROR_INVALID_PARAMETER);
    ok_long(pOfferVirtualMemory(Memory, PAGE + 1, 1), ERROR_INVALID_PARAMETER);
    ok_long(pOfferVirtualMemory(Memory, 1, 1), ERROR_INVALID_PARAMETER);
    ok_long(pReclaimVirtualMemory(NULL, PAGE), ERROR_INVALID_PARAMETER);
    ok_long(pReclaimVirtualMemory(Memory, 0), ERROR_INVALID_PARAMETER);
    ok_long(pReclaimVirtualMemory(Memory + 1, PAGE), ERROR_INVALID_PARAMETER);
    ok_long(pReclaimVirtualMemory(Memory, PAGE + 1), ERROR_INVALID_PARAMETER);
    CheckPages("after the errors", Memory, 0, 0);

    for (Priority = -1; Priority <= 5; Priority++)
    {
        const BOOL Valid = Priority >= 1 && Priority <= 4;

        for (i = 0; i < PAGES * PAGE; i++)
            Memory[i] = (BYTE)(i / PAGE + i % 251);

        Result = pOfferVirtualMemory(Memory + 2 * PAGE, 3 * PAGE, Priority);
        ok(Result == (Valid ? ERROR_SUCCESS : ERROR_INVALID_PARAMETER), "priority %d: %lu\n", Priority, Result);
        CheckPages("offered", Memory, 2, Valid ? 3 : 0);
        if (!Valid)
        {
            ok_long(pReclaimVirtualMemory(Memory + 2 * PAGE, 3 * PAGE), ERROR_INVALID_PARAMETER);
            continue;
        }

        Result = pReclaimVirtualMemory(Memory + 2 * PAGE, 3 * PAGE);
        ok(Result == ERROR_SUCCESS || Result == ERROR_BUSY, "priority %d: the pages come back with %lu\n", Priority, Result);
        CheckPages("reclaimed", Memory, 0, 0);
        for (i = 0; i < PAGES * PAGE; i++)
        {
            const BOOL Offered = i >= 2 * PAGE && i < 5 * PAGE;

            if (Memory[i] != (BYTE)(i / PAGE + i % 251) && !(Offered && Result == ERROR_BUSY))
                break;
        }
        ok(i == PAGES * PAGE, "priority %d: the byte at 0x%x is lost\n", Priority, i);
    }
    ok(GetLastError() == 0xbeef, "the last error is %lu\n", GetLastError());
    VirtualFree(Memory, 0, MEM_RELEASE);
}
