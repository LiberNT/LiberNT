/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * PURPOSE:     Report basic region information from an NVS address space
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

static inline
NTSTATUS
MiQueryBasicInformation(
    _In_ PMI_ADDRESS_SPACE Space,
    _In_ PVOID BaseAddress,
    _Out_ PMEMORY_BASIC_INFORMATION Basic)
{
    MI_MEMORY_INFORMATION Info;
    ULONG64 Lowest, Query;
    NTSTATUS Status;

    RtlZeroMemory(Basic, sizeof(*Basic));

    if ((ULONG_PTR)BaseAddress > (ULONG_PTR)MmHighestUserAddress)
        return STATUS_INVALID_PARAMETER;

    Lowest = Space->LowestVa;
    Query = ((ULONG64)(ULONG_PTR)BaseAddress < Lowest) ? Lowest : (ULONG64)(ULONG_PTR)BaseAddress;
    Status = MiQueryVirtualMemory(Space, Query, &Info);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Query != (ULONG64)(ULONG_PTR)BaseAddress && Info.State != MI_MEM_FREE)
    {
        Info.BaseAddress = Lowest;
        Info.RegionSize = 0;
        Info.State = MI_MEM_FREE;
    }

    if (Info.State == MI_MEM_FREE && Query != (ULONG64)(ULONG_PTR)BaseAddress)
    {
        Info.RegionSize += Info.BaseAddress - (ULONG64)(ULONG_PTR)PAGE_ALIGN(BaseAddress);
        Info.BaseAddress = (ULONG64)(ULONG_PTR)PAGE_ALIGN(BaseAddress);
    }

    Basic->BaseAddress = (PVOID)(ULONG_PTR)Info.BaseAddress;
    Basic->RegionSize = (SIZE_T)Info.RegionSize;

    if (Info.State == MI_MEM_FREE)
    {
        if (Info.BaseAddress + Info.RegionSize > (ULONG64)(ULONG_PTR)MmHighestUserAddress + 1)
            Basic->RegionSize = (SIZE_T)((ULONG64)(ULONG_PTR)MmHighestUserAddress + 1 - Info.BaseAddress);

        Basic->State = MEM_FREE;
        Basic->Protect = PAGE_NOACCESS;
        return STATUS_SUCCESS;
    }

    Basic->AllocationBase = (PVOID)(ULONG_PTR)Info.AllocationBase;
    Basic->AllocationProtect = MiProtectionToWin32(Info.AllocationProtect);
    Basic->State = (Info.State == MI_MEM_COMMIT) ? MEM_COMMIT : MEM_RESERVE;
    Basic->Protect = (Info.State == MI_MEM_COMMIT) ? MiProtectionToWin32(Info.Protect) : 0;
    Basic->Type = (Info.Type == MI_MEM_PRIVATE || Info.AllocationBase == MI_SHARED_USER_DATA_VA)
                      ? MEM_PRIVATE : ((Info.Type == MI_MEM_IMAGE) ? MEM_IMAGE : MEM_MAPPED);
    return STATUS_SUCCESS;
}
