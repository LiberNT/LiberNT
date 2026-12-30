/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/nt/ntio.c
 * PURPOSE:     NT I/O memory mapping interfaces
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <mm/nt/mint.h>

PFN_NUMBER MmLowestPhysicalPage = (PFN_NUMBER)-1;
PFN_NUMBER MmHighestPhysicalPage;
PFN_COUNT MmNumberOfPhysicalPages;
PPHYSICAL_MEMORY_DESCRIPTOR MmPhysicalMemoryBlock;
BOOLEAN Mm64BitPhysicalAddress = TRUE;

static
BOOLEAN
MiIoSpaceProtection(
    _In_ ULONG Protect,
    _Out_ PULONG Protection,
    _Out_ MI_CACHE_TYPE *CacheType)
{
    if ((Protect & (PAGE_NOCACHE | PAGE_WRITECOMBINE)) == (PAGE_NOCACHE | PAGE_WRITECOMBINE) ||
        !MiProtectionFromWin32(Protect, Protection))
    {
        return FALSE;
    }

    if (MI_PROT_IS_NOACCESS(*Protection) || MI_PROT_IS_GUARD(*Protection) || MI_PROT_IS_COPY(*Protection) ||
        ((Protect & PAGE_WRITECOMBINE) && MI_PROT_IS_EXECUTE(*Protection)))
    {
        return FALSE;
    }

    *Protection &= MI_PROT_ACCESS_MASK;
    *CacheType = (Protect & PAGE_NOCACHE) ? MiCacheNone
                                          : ((Protect & PAGE_WRITECOMBINE) ? MiCacheWriteCombined : MiCacheFull);
    return TRUE;
}

PVOID
NTAPI
MmMapIoSpaceEx(
    _In_ PHYSICAL_ADDRESS PhysicalAddress,
    _In_ SIZE_T NumberOfBytes,
    _In_ ULONG Protect)
{
    MI_CACHE_TYPE CacheType;
    ULONG WaitAttempts = 0;
    ULONG Protection;
    NTSTATUS Status;
    ULONG64 Va;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);

    if (!MiIoSpaceProtection(Protect, &Protection, &CacheType))
        return NULL;

    /* TODO: at DISPATCH_LEVEL a mapping that needs a new page table gets only spare tables and free pages */
    do
    {
        Status = MiMapIoSpace(&MiSystem, (ULONG64)PhysicalAddress.QuadPart, NumberOfBytes, CacheType, Protection,
                              &Va);
    } while (Status == STATUS_NO_MEMORY && NT_SUCCESS(MiWaitForMemory(Status, &WaitAttempts)));

    if (!NT_SUCCESS(Status))
        return NULL;

    ASSERT(Va != 0);
    ASSERT(BYTE_OFFSET(Va) == BYTE_OFFSET(PhysicalAddress.QuadPart));
    return (PVOID)(ULONG_PTR)Va;
}

PVOID
NTAPI
MmMapIoSpace(
    _In_ PHYSICAL_ADDRESS PhysicalAddress,
    _In_ SIZE_T NumberOfBytes,
    _In_ MEMORY_CACHING_TYPE CacheType)
{
    ULONG Type = (ULONG)CacheType & 0xFF;

    if (Type >= MmMaximumCacheType)
        return NULL;

    return MmMapIoSpaceEx(PhysicalAddress, NumberOfBytes,
                          (Type == MmCached) ? PAGE_READWRITE
                                             : ((Type == MmWriteCombined) ? (PAGE_READWRITE | PAGE_WRITECOMBINE)
                                                                          : (PAGE_READWRITE | PAGE_NOCACHE)));
}

VOID
NTAPI
MmUnmapIoSpace(
    _In_ PVOID BaseAddress,
    _In_ SIZE_T NumberOfBytes)
{
    MiUnmapIoSpace(&MiSystem, (ULONG64)(ULONG_PTR)BaseAddress, NumberOfBytes);
}

PVOID
NTAPI
MmMapVideoDisplay(
    _In_ PHYSICAL_ADDRESS PhysicalAddress,
    _In_ SIZE_T NumberOfBytes,
    _In_ MEMORY_CACHING_TYPE CacheType)
{
    return MmMapIoSpace(PhysicalAddress, NumberOfBytes, CacheType);
}

VOID
NTAPI
MmUnmapVideoDisplay(
    _In_ PVOID BaseAddress,
    _In_ SIZE_T NumberOfBytes)
{
    MmUnmapIoSpace(BaseAddress, NumberOfBytes);
}

PVOID
NTAPI
MmAllocateContiguousNodeMemory(
    _In_ SIZE_T NumberOfBytes,
    _In_ PHYSICAL_ADDRESS LowestAcceptableAddress,
    _In_ PHYSICAL_ADDRESS HighestAcceptableAddress,
    _In_opt_ PHYSICAL_ADDRESS BoundaryAddressMultiple,
    _In_ ULONG Protect,
    _In_ NODE_REQUIREMENT PreferredNode)
{
    MI_CACHE_TYPE CacheType = (Protect & PAGE_NOCACHE) ? MiCacheNone
                                                        : ((Protect & PAGE_WRITECOMBINE) ? MiCacheWriteCombined
                                                                                         : MiCacheFull);
    ULONG Attempts = 0;
    ULONG WaitAttempts = 0;
    ULONG FragmentationPass = 0;
    ULONG Protection;
    NTSTATUS Status;
    ULONG64 Va;

    if ((Protect & (PAGE_NOCACHE | PAGE_WRITECOMBINE)) == (PAGE_NOCACHE | PAGE_WRITECOMBINE) ||
        !MiProtectionFromWin32(Protect, &Protection) || MI_PROT_IS_GUARD(Protection))
    {
        return NULL;
    }

    Protection &= MI_PROT_ACCESS_MASK;
    if ((Protection != MI_PROT_READWRITE && Protection != MI_PROT_EXECUTE_READWRITE) ||
        (Protection == MI_PROT_EXECUTE_READWRITE && CacheType != MiCacheFull) ||
        (BoundaryAddressMultiple.QuadPart & (PAGE_SIZE - 1)) != 0 ||
        (PreferredNode != MM_ANY_NODE_OK && PreferredNode >= KeNumberNodes))
    {
        return NULL;
    }

    /* TODO: PreferredNode does not steer the frame choice; any node is used */
    do
    {
        Status = MiAllocateContiguousMemory(&MiSystem, NumberOfBytes, (ULONG64)LowestAcceptableAddress.QuadPart,
                                            (ULONG64)HighestAcceptableAddress.QuadPart,
                                            (ULONG64)BoundaryAddressMultiple.QuadPart, CacheType, Protection, &Va);
    } while ((Status == STATUS_NO_MEMORY && NT_SUCCESS(MiWaitForMemory(Status, &WaitAttempts))) ||
             (Status == STATUS_INSUFFICIENT_RESOURCES && KeGetCurrentIrql() <= APC_LEVEL && Attempts++ < 2 &&
              MiBalanceMemory(&MiSystem, &MiProcessManager) != 0) ||
             (Status == STATUS_INSUFFICIENT_RESOURCES && KeGetCurrentIrql() <= APC_LEVEL &&
              !PsGetCurrentThread()->MemoryMaker &&
              MiRelieveFragmentation(&MiSystem, &MiProcessManager, &FragmentationPass)));

    return NT_SUCCESS(Status) ? (PVOID)(ULONG_PTR)Va : NULL;
}

PVOID
NTAPI
MmAllocateContiguousMemorySpecifyCacheNode(
    _In_ SIZE_T NumberOfBytes,
    _In_ PHYSICAL_ADDRESS LowestAcceptableAddress,
    _In_ PHYSICAL_ADDRESS HighestAcceptableAddress,
    _In_opt_ PHYSICAL_ADDRESS BoundaryAddressMultiple,
    _In_ MEMORY_CACHING_TYPE CacheType,
    _In_ NODE_REQUIREMENT PreferredNode)
{
    ULONG Protect;

    if (CacheType == MmCached)
        Protect = PAGE_EXECUTE_READWRITE;
    else if (CacheType == MmWriteCombined)
        Protect = PAGE_READWRITE | PAGE_WRITECOMBINE;
    else
        Protect = PAGE_READWRITE | PAGE_NOCACHE;

    return MmAllocateContiguousNodeMemory(NumberOfBytes, LowestAcceptableAddress, HighestAcceptableAddress,
                                          BoundaryAddressMultiple, Protect, PreferredNode);
}

PVOID
NTAPI
MmAllocateContiguousMemorySpecifyCache(
    _In_ SIZE_T NumberOfBytes,
    _In_ PHYSICAL_ADDRESS LowestAcceptableAddress,
    _In_ PHYSICAL_ADDRESS HighestAcceptableAddress,
    _In_opt_ PHYSICAL_ADDRESS BoundaryAddressMultiple,
    _In_ MEMORY_CACHING_TYPE CacheType)
{
    return MmAllocateContiguousMemorySpecifyCacheNode(NumberOfBytes, LowestAcceptableAddress,
                                                      HighestAcceptableAddress, BoundaryAddressMultiple, CacheType,
                                                      MM_ANY_NODE_OK);
}

PVOID
NTAPI
MmAllocateContiguousMemory(
    _In_ SIZE_T NumberOfBytes,
    _In_ PHYSICAL_ADDRESS HighestAcceptableAddress)
{
    PHYSICAL_ADDRESS Zero;

    Zero.QuadPart = 0;
    return MmAllocateContiguousNodeMemory(NumberOfBytes, Zero, HighestAcceptableAddress, Zero,
                                          PAGE_EXECUTE_READWRITE, MM_ANY_NODE_OK);
}

VOID
NTAPI
MmFreeContiguousMemorySpecifyCache(
    _In_ PVOID BaseAddress,
    _In_ SIZE_T NumberOfBytes,
    _In_ MEMORY_CACHING_TYPE CacheType)
{
    UNREFERENCED_PARAMETER(CacheType);
    UNREFERENCED_PARAMETER(NumberOfBytes);
    MiFreeContiguousMemory(&MiSystem, (ULONG64)(ULONG_PTR)BaseAddress);
}

VOID
NTAPI
MmFreeContiguousMemory(
    _In_ PVOID BaseAddress)
{
    MiFreeContiguousMemory(&MiSystem, (ULONG64)(ULONG_PTR)BaseAddress);
}

PVOID
NTAPI
MmAllocateNonCachedMemory(
    _In_ SIZE_T NumberOfBytes)
{
    ULONG Attempts = 0;
    NTSTATUS Status;
    ULONG64 Va;

    do
    {
        Status = MiAllocateNonCachedMemory(&MiSystem, NumberOfBytes, &Va);
    } while (Status == STATUS_INSUFFICIENT_RESOURCES && Attempts++ < 2 &&
             MiBalanceMemory(&MiSystem, &MiProcessManager) != 0);

    return NT_SUCCESS(Status) ? (PVOID)(ULONG_PTR)Va : NULL;
}

VOID
NTAPI
MmFreeNonCachedMemory(
    _In_ PVOID BaseAddress,
    _In_ SIZE_T NumberOfBytes)
{
    UNREFERENCED_PARAMETER(NumberOfBytes);
    MiFreeContiguousMemory(&MiSystem, (ULONG64)(ULONG_PTR)BaseAddress);
}

PHYSICAL_ADDRESS
NTAPI
MmGetPhysicalAddress(
    _In_ PVOID BaseAddress)
{
    PHYSICAL_ADDRESS Physical;
    ULONG64 Address = (ULONG64)(ULONG_PTR)BaseAddress;
    ULONG64 Mapped;

    Physical.QuadPart = MiTranslateCurrentAddress(Address, &Mapped, NULL) ? (LONGLONG)Mapped : 0;
    return Physical;
}

PVOID
NTAPI
MmGetVirtualForPhysical(
    _In_ PHYSICAL_ADDRESS PhysicalAddress)
{
    ULONG64 Frame = (ULONG64)PhysicalAddress.QuadPart >> PAGE_SHIFT;

    if (MiPfnTracked(&MiSystem.Pfn, Frame))
    {
        PMI_PFN Entry = &MiSystem.Pfn.Pfn[Frame];
        ULONG64 Slot = Entry->PteAddress;
        ULONG64 Va, Mapped;

        if (Slot != 0 && !(MI_PFN_FLAGS(Entry) & (MI_PFN_FLAG_PROTOTYPE | MI_PFN_FLAG_PAGE_TABLE)) &&
            MiPtVirtualAddressFromSlot(&MiSystem.SystemSpace, Slot, &Va) && MI_IS_SYSTEM_VA(Va) &&
            MiPtTranslate(&MiSystem.SystemSpace, Va, &Mapped, NULL) && (Mapped >> PAGE_SHIFT) == Frame)
        {
            return (PVOID)(ULONG_PTR)(Va + BYTE_OFFSET(PhysicalAddress.LowPart));
        }
    }

    return MiArchMapFrame((ULONG64)PhysicalAddress.QuadPart >> PAGE_SHIFT) == NULL
               ? NULL
               : (PVOID)((PUCHAR)MiArchMapFrame((ULONG64)PhysicalAddress.QuadPart >> PAGE_SHIFT) +
                         BYTE_OFFSET(PhysicalAddress.LowPart));
}

BOOLEAN
NTAPI
MmIsAddressValid(
    _In_ PVOID VirtualAddress)
{
    ULONG64 Physical;
    ULONG64 Address = (ULONG64)(ULONG_PTR)VirtualAddress;

    if (MiSystem.SystemSpace.System == NULL)
        return MiTranslateCurrentAddress(Address, &Physical, NULL);

    if (!MI_IS_SYSTEM_VA(VirtualAddress) && PsGetCurrentProcess()->Vm.Instance.VmWorkingSetList == NULL)
        return FALSE;

    return MiTranslateCurrentAddress(Address, &Physical, NULL);
}

BOOLEAN
NTAPI
MmIsNonPagedSystemAddressValid(
    _In_ PVOID VirtualAddress)
{
    return (BOOLEAN)(MI_IS_SYSTEM_VA(VirtualAddress) && MmIsAddressValid(VirtualAddress));
}

LOGICAL
NTAPI
MmIsIoSpaceActive(
    _In_ PHYSICAL_ADDRESS StartAddress,
    _In_ SIZE_T NumberOfBytes)
{
    ULONG64 First = (ULONG64)StartAddress.QuadPart >> PAGE_SHIFT;
    ULONG64 Last = ((ULONG64)StartAddress.QuadPart + NumberOfBytes - 1) >> PAGE_SHIFT;
    ULONG64 Frame;

    for (Frame = First; Frame <= Last; Frame++)
    {
        if (MiPfnTracked(&MiSystem.Pfn, Frame) && MiSystem.Pfn.Pfn[Frame].State != MiPageUnusable)
            return FALSE;
    }

    return TRUE;
}

ULONG64
MmGetPhysicalAddressLimit(VOID)
{
    ASSERT(MiArchDescribe()->PhysicalAddressBits < 64);
    return 1ULL << MiArchDescribe()->PhysicalAddressBits;
}

BOOLEAN
NTAPI
MmIsThisAnNtAsSystem(VOID)
{
    return (BOOLEAN)(SharedUserData->NtProductType != NtProductWinNt);
}

PPHYSICAL_MEMORY_RANGE
NTAPI
MmGetPhysicalMemoryRangesEx(
    _In_opt_ PVOID PartitionObject)
{
    PPHYSICAL_MEMORY_RANGE Ranges;
    ULONG Runs = (MmPhysicalMemoryBlock != NULL) ? MmPhysicalMemoryBlock->NumberOfRuns : 0;
    ULONG i;

    UNREFERENCED_PARAMETER(PartitionObject);

    Ranges = ExAllocatePoolWithTag(NonPagedPool, (Runs + 1) * sizeof(PHYSICAL_MEMORY_RANGE), 'hPmM');
    if (Ranges == NULL)
        return NULL;

    for (i = 0; i < Runs; i++)
    {
        Ranges[i].BaseAddress.QuadPart = (LONGLONG)MmPhysicalMemoryBlock->Run[i].BasePage << PAGE_SHIFT;
        Ranges[i].NumberOfBytes.QuadPart = (LONGLONG)MmPhysicalMemoryBlock->Run[i].PageCount << PAGE_SHIFT;
    }

    Ranges[Runs].BaseAddress.QuadPart = 0;
    Ranges[Runs].NumberOfBytes.QuadPart = 0;
    return Ranges;
}

PPHYSICAL_MEMORY_RANGE
NTAPI
MmGetPhysicalMemoryRanges(VOID)
{
    return MmGetPhysicalMemoryRangesEx(NULL);
}

NTSTATUS
NTAPI
MmAddPhysicalMemory(
    _In_ PPHYSICAL_ADDRESS StartAddress,
    _Inout_ PLARGE_INTEGER NumberOfBytes)
{
    UNREFERENCED_PARAMETER(StartAddress);
    UNREFERENCED_PARAMETER(NumberOfBytes);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
MmRemovePhysicalMemory(
    _In_ PPHYSICAL_ADDRESS StartAddress,
    _Inout_ PLARGE_INTEGER NumberOfBytes)
{
    UNREFERENCED_PARAMETER(StartAddress);
    UNREFERENCED_PARAMETER(NumberOfBytes);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
MmMarkPhysicalMemoryAsBad(
    _In_ PPHYSICAL_ADDRESS StartAddress,
    _Inout_ PLARGE_INTEGER NumberOfBytes)
{
    UNREFERENCED_PARAMETER(StartAddress);
    UNREFERENCED_PARAMETER(NumberOfBytes);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
NTAPI
MmMarkPhysicalMemoryAsGood(
    _In_ PPHYSICAL_ADDRESS StartAddress,
    _Inout_ PLARGE_INTEGER NumberOfBytes)
{
    UNREFERENCED_PARAMETER(StartAddress);
    UNREFERENCED_PARAMETER(NumberOfBytes);
    return STATUS_NOT_SUPPORTED;
}
