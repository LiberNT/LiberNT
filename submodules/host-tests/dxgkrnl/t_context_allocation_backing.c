/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A context allocation whose backing is already write-combined pages asks for no contiguous memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/vidmm.c"
#include "drivers/directx/dxgkrnl/vidmm_worker_drain_core.c"
#include "drivers/directx/dxgkrnl/residency_core.c"
#include <hostrt.h>

static ULONG PageRequests;
static ULONG ContiguousRequests;
static MEMORY_CACHING_TYPE PageCacheType;

PMDL NTAPI MmAllocatePagesForMdlEx(PHYSICAL_ADDRESS LowAddress, PHYSICAL_ADDRESS HighAddress, PHYSICAL_ADDRESS SkipBytes,
                                   SIZE_T TotalBytes, MEMORY_CACHING_TYPE CacheType, ULONG Flags)
{
    PMDL Mdl;

    (void)LowAddress; (void)HighAddress; (void)SkipBytes; (void)Flags;
    PageRequests++;
    PageCacheType = CacheType;
    Mdl = ExAllocatePoolZero(NonPagedPool, sizeof(MDL) + TotalBytes, 'ldmT');
    HOST_CHECK(Mdl != NULL);
    Mdl->ByteCount = (ULONG)TotalBytes;
    Mdl->MappedSystemVa = Mdl + 1;
    return Mdl;
}

PVOID NTAPI MmMapLockedPagesSpecifyCache(PMDL Mdl, KPROCESSOR_MODE AccessMode, MEMORY_CACHING_TYPE CacheType,
                                         PVOID RequestedAddress, ULONG BugCheckOnFailure, ULONG Priority)
{
    (void)AccessMode; (void)CacheType; (void)RequestedAddress; (void)BugCheckOnFailure; (void)Priority;
    return Mdl->MappedSystemVa;
}

VOID NTAPI MmUnmapLockedPages(PVOID BaseAddress, PMDL Mdl)
{
    (void)BaseAddress; (void)Mdl;
}

VOID NTAPI MmFreePagesFromMdl(PMDL Mdl)
{
    (void)Mdl;
}

PVOID NTAPI MmAllocateContiguousMemorySpecifyCache(SIZE_T NumberOfBytes, PHYSICAL_ADDRESS LowestAcceptableAddress,
                                                   PHYSICAL_ADDRESS HighestAcceptableAddress,
                                                   PHYSICAL_ADDRESS BoundaryAddressMultiple,
                                                   MEMORY_CACHING_TYPE CacheType)
{
    (void)NumberOfBytes; (void)LowestAcceptableAddress; (void)HighestAcceptableAddress;
    (void)BoundaryAddressMultiple; (void)CacheType;
    ContiguousRequests++;
    return NULL;
}

PHYSICAL_ADDRESS NTAPI MmGetPhysicalAddress(PVOID BaseAddress)
{
    PHYSICAL_ADDRESS Address;

    Address.QuadPart = (LONGLONG)(ULONG_PTR)BaseAddress;
    return Address;
}

VOID FASTCALL KeInvalidateRangeAllCaches(PVOID BaseAddress, ULONG Length)
{
    (void)BaseAddress; (void)Length;
}

BOOLEAN DxgkPagingCoreReadContextResourceHints(PVOID DriverAllocation, PULONG AllocationClass, PVOID *ContextResource)
{
    (void)DriverAllocation;
    *AllocationClass = 0;
    *ContextResource = NULL;
    return FALSE;
}

BOOLEAN DxgkBeginKmdTransaction(PDXGKRNL_ADAPTER Adapter)
{
    (void)Adapter;
    return FALSE;
}

BOOLEAN DxgkAcquireKmdCall(PDXGKRNL_ADAPTER Adapter)
{
    (void)Adapter;
    return TRUE;
}

VOID DxgkReleaseKmdCall(PDXGKRNL_ADAPTER Adapter)
{
    (void)Adapter;
}

int main(void)
{
    static DXGKRNL_ADAPTER Adapter;
    static DXGKRNL_DEVICE Device;
    DXGK_SEGMENTPREFERENCE Preferred;
    DXGK_SEGMENTBANKPREFERENCE Bank;
    DXGK_ALLOCATIONINFOFLAGS Flags;
    HANDLE Allocation = NULL;

    Device.Adapter = &Adapter;
    Preferred.Value = 0;
    Bank.Value = 0;
    Flags.Value = 0;
    Flags.CpuVisible = 1;

    (VOID)DxgkVidMmCreateContextAllocation(&Adapter, &Device, (HANDLE)(ULONG_PTR)0x1234, 0x22000, PAGE_SIZE, 1, 0,
                                           Preferred, Bank, Flags, FALSE, &Allocation);
    HOST_CHECK_MSG(PageRequests == 1, "%u page requests for the backing", PageRequests);
    HOST_CHECK_MSG(PageCacheType == MmWriteCombined, "the backing pages were requested with caching %d",
                   (int)PageCacheType);
    HOST_CHECK_MSG(ContiguousRequests == 0,
                   "a context allocation backed by write-combined pages asked for contiguous memory %u times",
                   ContiguousRequests);
    return HOST_CHECK_DONE();
}
