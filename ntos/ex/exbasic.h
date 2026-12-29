/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Report basic memory and processor group information
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

static inline
VOID
ExpFillBasicInformation(
    _Out_ PSYSTEM_BASIC_INFORMATION Basic,
    _In_ KAFFINITY Affinity,
    _In_ CCHAR Count)
{
    RtlZeroMemory(Basic, sizeof(*Basic));

    Basic->Reserved = 0;
    Basic->TimerResolution = KeQueryTimeIncrement();
    Basic->PageSize = PAGE_SIZE;
    Basic->NumberOfPhysicalPages = MmNumberOfPhysicalPages;
    Basic->LowestPhysicalPageNumber = (ULONG)MmLowestPhysicalPage;
    Basic->HighestPhysicalPageNumber = (ULONG)MmHighestPhysicalPage;
    Basic->AllocationGranularity = MM_ALLOCATION_GRANULARITY;
    Basic->MinimumUserModeAddress = (ULONG_PTR)MM_LOWEST_USER_ADDRESS;
    Basic->MaximumUserModeAddress = (ULONG_PTR)MM_HIGHEST_USER_ADDRESS;
    Basic->ActiveProcessorsAffinityMask = Affinity;
    Basic->NumberOfProcessors = Count;
}
