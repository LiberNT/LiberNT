/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the graphics page protections do to an allocation and to a protection change
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define GRAPHICS_NOACCESS  0x00800
#define GRAPHICS_READWRITE 0x02000
#define GRAPHICS_COHERENT  0x20000
#define GRAPHICS_NOCACHE   0x40000

static
VOID
TestAllocate(VOID)
{
    static const struct
    {
        ULONG Type;
        ULONG Protect;
        NTSTATUS Status;
    } Tests[] =
    {
        { MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE, STATUS_SUCCESS },
        { MEM_RESERVE | MEM_COMMIT, GRAPHICS_NOACCESS, STATUS_NOT_SUPPORTED },
        { MEM_RESERVE | MEM_COMMIT, GRAPHICS_READWRITE, STATUS_NOT_SUPPORTED },
        { MEM_RESERVE | MEM_COMMIT, GRAPHICS_NOCACHE, STATUS_NOT_SUPPORTED },
        { MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE | GRAPHICS_NOACCESS, STATUS_NOT_SUPPORTED },
        { MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE | GRAPHICS_READWRITE, STATUS_NOT_SUPPORTED },
        { MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE | GRAPHICS_COHERENT, STATUS_NOT_SUPPORTED },
        { MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE | PAGE_READONLY | GRAPHICS_READWRITE, STATUS_NOT_SUPPORTED },
        { MEM_RESERVE | MEM_COMMIT, 0xFFFFFFFF, STATUS_NOT_SUPPORTED },
        { MEM_RESERVE | MEM_COMMIT, 0, STATUS_INVALID_PAGE_PROTECTION },
        { MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE | PAGE_READONLY, STATUS_INVALID_PAGE_PROTECTION },
        { MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE | 0x80000, STATUS_INVALID_PAGE_PROTECTION },
        { MEM_RESERVE, PAGE_READWRITE | GRAPHICS_READWRITE, STATUS_NOT_SUPPORTED },
        { MEM_RESERVE | MEM_PHYSICAL, PAGE_READWRITE | GRAPHICS_READWRITE, STATUS_NOT_SUPPORTED },
        { MEM_RESERVE | MEM_PHYSICAL, GRAPHICS_READWRITE, STATUS_INVALID_PAGE_PROTECTION },
        { MEM_RESET, PAGE_READWRITE | GRAPHICS_READWRITE, STATUS_NOT_SUPPORTED },
        { MEM_RESET | MEM_COMMIT, PAGE_READWRITE | GRAPHICS_READWRITE, STATUS_INVALID_PARAMETER },
        { 0, PAGE_READWRITE | GRAPHICS_READWRITE, STATUS_INVALID_PARAMETER },
    };
    NTSTATUS Status;
    PVOID Base;
    SIZE_T Size;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        Base = NULL;
        Size = PAGE_SIZE;
        Status = NtAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &Size, Tests[i].Type, Tests[i].Protect);
        ok(Status == Tests[i].Status, "Type 0x%lx, protection 0x%lx: Status = 0x%08lx, expected 0x%08lx\n",
           Tests[i].Type, Tests[i].Protect, Status, Tests[i].Status);
        if (NT_SUCCESS(Status))
        {
            Size = 0;
            NtFreeVirtualMemory(NtCurrentProcess(), &Base, &Size, MEM_RELEASE);
        }
    }
}

static
VOID
TestProtect(VOID)
{
    static const struct
    {
        ULONG Protect;
        NTSTATUS Status;
    } Tests[] =
    {
        { GRAPHICS_READWRITE, STATUS_INVALID_PAGE_PROTECTION },
        { GRAPHICS_NOCACHE, STATUS_INVALID_PAGE_PROTECTION },
        { PAGE_READWRITE | GRAPHICS_NOACCESS, STATUS_NOT_SUPPORTED },
        { PAGE_READWRITE | GRAPHICS_READWRITE, STATUS_NOT_SUPPORTED },
        { PAGE_READWRITE | PAGE_READONLY | GRAPHICS_READWRITE, STATUS_INVALID_PAGE_PROTECTION },
        { PAGE_READWRITE | GRAPHICS_READWRITE | PAGE_TARGETS_NO_UPDATE, STATUS_NOT_SUPPORTED },
        { 0xFFFFFFFF, STATUS_INVALID_PAGE_PROTECTION },
        { PAGE_READONLY, STATUS_SUCCESS },
    };
    PVOID Base = NULL, Page;
    SIZE_T Size = PAGE_SIZE;
    NTSTATUS Status;
    ULONG Old, i;

    Status = NtAllocateVirtualMemory(NtCurrentProcess(), &Base, 0, &Size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        Page = Base;
        Size = PAGE_SIZE;
        Status = NtProtectVirtualMemory(NtCurrentProcess(), &Page, &Size, Tests[i].Protect, &Old);
        ok(Status == Tests[i].Status, "Protection 0x%lx: Status = 0x%08lx, expected 0x%08lx\n",
           Tests[i].Protect, Status, Tests[i].Status);
    }

    Size = 0;
    NtFreeVirtualMemory(NtCurrentProcess(), &Base, &Size, MEM_RELEASE);
}

START_TEST(NtAllocateVirtualMemoryProtect)
{
    TestAllocate();
    TestProtect();
}
