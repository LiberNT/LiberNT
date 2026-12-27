/*
 * PROJECT:     ReactOS NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/nt/ntmdl.c
 * PURPOSE:     NT memory descriptor list interfaces
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <mm/nt/mint.h>

#define MI_MDL_PFN_END ((PFN_NUMBER)-1)

BOOLEAN MmTrackLockedPages = FALSE;

static
ULONG
MiMdlPages(
    _In_ PMDL Mdl)
{
    return ADDRESS_AND_SIZE_TO_SPAN_PAGES(MmGetMdlVirtualAddress(Mdl), Mdl->ByteCount);
}

PMDL
NTAPI
MmCreateMdl(
    _In_opt_ PMDL Mdl,
    _In_ PVOID Base,
    _In_ SIZE_T Length)
{
    SIZE_T Size;

    if (Mdl == NULL)
    {
        Size = MmSizeOfMdl(Base, Length);
        Mdl = ExAllocatePoolWithTag(NonPagedPool, Size, TAG_MDL);
        if (Mdl == NULL)
            return NULL;
    }

    MmInitializeMdl(Mdl, Base, Length);
    return Mdl;
}

SIZE_T
NTAPI
MmSizeOfMdl(
    _In_ PVOID Base,
    _In_ SIZE_T Length)
{
    return sizeof(MDL) + (ADDRESS_AND_SIZE_TO_SPAN_PAGES(Base, Length) * sizeof(PFN_NUMBER));
}

VOID
NTAPI
MmBuildMdlForNonPagedPool(
    _Inout_ PMDL Mdl)
{
    PPFN_NUMBER Pages = MmGetMdlPfnArray(Mdl);
    ULONG Count = MiMdlPages(Mdl);
    BOOLEAN IoSpace = FALSE;
    ULONG i;

    ASSERT(Mdl->ByteCount != 0);
    ASSERT((Mdl->MdlFlags & (MDL_PAGES_LOCKED | MDL_MAPPED_TO_SYSTEM_VA | MDL_PARTIAL)) == 0);

    for (i = 0; i < Count; i++)
    {
        ULONG64 Physical = MiGetPhysicalAddress(&MiSystem.SystemSpace,
                                                (ULONG64)(ULONG_PTR)Mdl->StartVa + (ULONG64)i * PAGE_SIZE);

        ASSERT(Physical != 0);
        Pages[i] = (PFN_NUMBER)(Physical >> PAGE_SHIFT);

        if (!MiPfnTracked(&MiSystem.Pfn, Pages[i]))
            IoSpace = TRUE;
    }

    Mdl->Process = NULL;
    Mdl->MappedSystemVa = (PVOID)((PUCHAR)Mdl->StartVa + Mdl->ByteOffset);
    Mdl->MdlFlags &= ~MDL_IO_SPACE;
    Mdl->MdlFlags |= MDL_SOURCE_IS_NONPAGED_POOL;

    if (IoSpace)
        Mdl->MdlFlags |= MDL_IO_SPACE;
}

static
NTSTATUS
MiProbeAndLockNonpageablePages(
    _In_ PMDL Mdl,
    _In_ ULONG Count,
    _In_ BOOLEAN WriteAccess)
{
    PMI_ADDRESS_SPACE Space = &MiSystem.SystemSpace;
    PMI_PFN_DATABASE Db = &MiSystem.Pfn;
    PPFN_NUMBER Pages = MmGetMdlPfnArray(Mdl);
    ULONG64 Start = (ULONG64)(ULONG_PTR)Mdl->StartVa;
    ULONG i;

    if (Count == 0 || Start < Space->LowestVa || Start > Space->HighestVa ||
        ((ULONG64)Count << PAGE_SHIFT) - 1 > Space->HighestVa - Start)
        return STATUS_ACCESS_VIOLATION;

    for (i = 0; i < Count; i++)
    {
        ULONG64 Physical, Frame;
        MI_PTE Pte;

        if (!MiPtTranslate(Space, Start + (ULONG64)i * PAGE_SIZE, &Physical, &Pte) ||
            (WriteAccess && !MiArchPteIsWritable(Pte)))
        {
            MiUnlockFrames(&MiSystem, (const MI_FRAME_NUMBER *)Pages, i, WriteAccess);
            return STATUS_ACCESS_VIOLATION;
        }

        Frame = Physical >> PAGE_SHIFT;
        if (MiPfnTracked(Db, Frame) && Db->Pfn[Frame].State != MiPageUnusable)
        {
            KIRQL OldIrql = MiPfnLock(Db, (ULONG)Frame);

            if (!(MI_PFN_FLAGS(&Db->Pfn[Frame]) & MI_PFN_FLAG_PAGE_TABLE))
                MI_ATOMIC_WRITE32(&Db->Pfn[Frame].CacheFlags,
                                  MiArchPteLeafFlags(Pte) & MI_LEAF_CACHE_MASK);
            MiPfnReferenceLocked(Db, (ULONG)Frame);
            if (WriteAccess)
                MiSegmentWriteLockFrame(&MiSystem, (ULONG)Frame);
            MiPfnUnlock(Db, (ULONG)Frame, OldIrql);
        }
        Pages[i] = (PFN_NUMBER)Frame;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
MmPopulateContiguousUserPages(
    _In_ PVOID Address,
    _In_ ULONG Pages)
{
    PAGED_CODE();
    ASSERT(BYTE_OFFSET(Address) == 0);

    return MiPopulateContiguous(MiSpaceOfProcess(PsGetCurrentProcess()), (ULONG64)(ULONG_PTR)Address, Pages);
}

VOID
NTAPI
MmProbeAndLockPages(
    _Inout_ PMDL Mdl,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_ LOCK_OPERATION Operation)
{
    PVOID Base = MmGetMdlVirtualAddress(Mdl);
    PPFN_NUMBER Pages = MmGetMdlPfnArray(Mdl);
    ULONG Count = MiMdlPages(Mdl);
    PMI_ADDRESS_SPACE Space;
    ULONG Attempts = 0;
    NTSTATUS Status;
    ULONG i;

    ASSERT(Mdl->ByteCount != 0);
    ASSERT((Mdl->MdlFlags & (MDL_PAGES_LOCKED | MDL_MAPPED_TO_SYSTEM_VA | MDL_SOURCE_IS_NONPAGED_POOL |
                             MDL_PARTIAL | MDL_IO_SPACE)) == 0);

    if (MI_IS_SYSTEM_VA(Base))
    {
        if (AccessMode != KernelMode)
            ExRaiseStatus(STATUS_ACCESS_VIOLATION);

        Space = &MiSystem.SystemSpace;
        Mdl->Process = NULL;
    }
    else
    {
        if ((ULONG_PTR)Base + Mdl->ByteCount > (ULONG_PTR)MmHighestUserAddress + 1 ||
            (ULONG_PTR)Base + Mdl->ByteCount < (ULONG_PTR)Base)
        {
            ExRaiseStatus(STATUS_ACCESS_VIOLATION);
        }

        Space = MiSpaceOfProcess(PsGetCurrentProcess());
        Mdl->Process = PsGetCurrentProcess();
    }

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (KeGetCurrentIrql() > APC_LEVEL && Space == &MiSystem.SystemSpace)
    {
        Status = MiProbeAndLockNonpageablePages(Mdl, Count, Operation != IoReadAccess);
    }
    else
    {
        ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
        do
        {
            Status = MiLockPages(Space, (ULONG64)(ULONG_PTR)Mdl->StartVa, Count,
                                 (BOOLEAN)(AccessMode != KernelMode && Space != &MiSystem.SystemSpace),
                                 (BOOLEAN)(Operation != IoReadAccess), (PMI_FRAME_NUMBER)Pages);
        } while (NT_SUCCESS(MiWaitForMemory(Status, &Attempts)) && Status == STATUS_NO_MEMORY);
    }

    if (!NT_SUCCESS(Status))
    {
        Mdl->Process = NULL;
        ExRaiseStatus(Status);
    }

    for (i = 0; i < Count; i++)
    {
        if (!MiPfnTracked(&MiSystem.Pfn, Pages[i]))
            Mdl->MdlFlags |= MDL_IO_SPACE;
        else if (Operation != IoReadAccess)
            MiPfnExecCleanClear(&MiSystem.Pfn, (ULONG)Pages[i]);
    }

    Mdl->MdlFlags |= MDL_PAGES_LOCKED;
    if (Operation != IoReadAccess)
        Mdl->MdlFlags |= MDL_WRITE_OPERATION;
    else
        Mdl->MdlFlags &= ~MDL_WRITE_OPERATION;

    if (Mdl->Process != NULL)
        InterlockedExchangeAddSizeT(&Mdl->Process->NumberOfLockedPages, Count);
}

VOID
NTAPI
MmProbeAndLockProcessPages(
    _Inout_ PMDL Mdl,
    _In_ PEPROCESS Process,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_ LOCK_OPERATION Operation)
{
    KAPC_STATE ApcState;
    BOOLEAN Attached = FALSE;
    NTSTATUS Status = STATUS_SUCCESS;

    if (Process != PsGetCurrentProcess())
    {
        KeStackAttachProcess(&Process->Pcb, &ApcState);
        Attached = TRUE;
    }

    _SEH2_TRY
    {
        MmProbeAndLockPages(Mdl, AccessMode, Operation);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (Attached)
        KeUnstackDetachProcess(&ApcState);

    if (!NT_SUCCESS(Status))
        ExRaiseStatus(Status);
}

VOID
NTAPI
MmProbeAndLockSelectedPages(
    _Inout_ PMDL Mdl,
    _In_ PFILE_SEGMENT_ELEMENT PageList,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_ LOCK_OPERATION Operation)
{
    PPFN_NUMBER Pages = MmGetMdlPfnArray(Mdl);
    ULONG Count = MiMdlPages(Mdl);
    ULONG64 *Addresses;
    SIZE_T Bytes = (SIZE_T)Count * sizeof(*Addresses);
    PEPROCESS Process = PsGetCurrentProcess();
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Attempts = 0;
    BOOLEAN UserPages = FALSE;
    ULONG i;

    ASSERT(Mdl->ByteCount != 0);
    ASSERT((Mdl->MdlFlags & (MDL_PAGES_LOCKED | MDL_MAPPED_TO_SYSTEM_VA | MDL_SOURCE_IS_NONPAGED_POOL |
                             MDL_PARTIAL | MDL_IO_SPACE)) == 0);
    Mdl->Process = NULL;
    Addresses = ExAllocatePoolWithTag(NonPagedPool, Bytes, TAG_MDL);
    if (Addresses == NULL)
        ExRaiseStatus(STATUS_INSUFFICIENT_RESOURCES);

    _SEH2_TRY
    {
        if (AccessMode != KernelMode)
            ProbeForRead(PageList, Bytes, TYPE_ALIGNMENT(LARGE_INTEGER));
        RtlCopyMemory(Addresses, PageList, Bytes);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    for (i = 0; NT_SUCCESS(Status) && i < Count; i++)
        Addresses[i] = (ULONG64)(ULONG_PTR)Addresses[i];

    if (NT_SUCCESS(Status))
    {
        do
        {
            Status = MiLockSelectedPages(MiSpaceOfProcess(Process), Addresses, Count,
                                          (BOOLEAN)(AccessMode != KernelMode),
                                          (BOOLEAN)(Operation != IoReadAccess), (PMI_FRAME_NUMBER)Pages);
        } while (NT_SUCCESS(MiWaitForMemory(Status, &Attempts)) && Status == STATUS_NO_MEMORY);
    }

    if (NT_SUCCESS(Status))
    {
        for (i = 0; i < Count; i++)
        {
            if (Addresses[i] < (ULONG64)(ULONG_PTR)MmSystemRangeStart)
                UserPages = TRUE;
            if (!MiPfnTracked(&MiSystem.Pfn, Pages[i]))
                Mdl->MdlFlags |= MDL_IO_SPACE;
            else if (Operation != IoReadAccess)
                MiPfnExecCleanClear(&MiSystem.Pfn, (ULONG)Pages[i]);
        }
    }
    ExFreePoolWithTag(Addresses, TAG_MDL);
    if (!NT_SUCCESS(Status))
        ExRaiseStatus(Status);

    Mdl->MdlFlags |= MDL_PAGES_LOCKED;
    if (Operation != IoReadAccess)
        Mdl->MdlFlags |= MDL_WRITE_OPERATION;
    else
        Mdl->MdlFlags &= ~MDL_WRITE_OPERATION;
    if (UserPages)
    {
        Mdl->Process = Process;
        InterlockedExchangeAddSizeT(&Process->NumberOfLockedPages, Count);
    }
}

VOID
NTAPI
MmUnlockPages(
    _Inout_ PMDL Mdl)
{
    PPFN_NUMBER Pages = MmGetMdlPfnArray(Mdl);
    ULONG Count = MiMdlPages(Mdl);

    ASSERT(Mdl->MdlFlags & MDL_PAGES_LOCKED);
    ASSERT(!(Mdl->MdlFlags & (MDL_SOURCE_IS_NONPAGED_POOL | MDL_PARTIAL)));

    if (Mdl->MdlFlags & MDL_MAPPED_TO_SYSTEM_VA)
        MmUnmapLockedPages(Mdl->MappedSystemVa, Mdl);

    MiUnlockFrames(&MiSystem, (const MI_FRAME_NUMBER *)Pages, Count,
                   (BOOLEAN)((Mdl->MdlFlags & MDL_WRITE_OPERATION) != 0));

    if (Mdl->Process != NULL)
        InterlockedExchangeAddSizeT(&Mdl->Process->NumberOfLockedPages, -(SSIZE_T)Count);

    Mdl->MdlFlags &= ~(MDL_PAGES_LOCKED | MDL_IO_SPACE);
}

PVOID
NTAPI
MmMapLockedPagesSpecifyCache(
    _In_ PMDL Mdl,
    _In_ KPROCESSOR_MODE AccessMode,
    _In_ MEMORY_CACHING_TYPE CacheType,
    _In_opt_ PVOID BaseAddress,
    _In_ ULONG BugCheckOnFailure,
    _In_ ULONG Priority)
{
    PPFN_NUMBER Pages = MmGetMdlPfnArray(Mdl);
    ULONG Count = MiMdlPages(Mdl);
    ULONG Protection = (Priority & MdlMappingNoWrite) ? MI_PROT_READONLY : MI_PROT_READWRITE;
    ULONG Attempts = 0;
    MI_CACHE_TYPE Cache;
    NTSTATUS Status;
    ULONG64 Base;

    ASSERT(Mdl->ByteCount != 0);

    if ((ULONG)CacheType >= MmMaximumCacheType)
        return NULL;

    Cache = MiCacheTypeFromNt(CacheType);

    if (AccessMode == KernelMode)
    {
        ASSERT(!(Mdl->MdlFlags & (MDL_FREE_EXTRA_PTES | MDL_PARTIAL_HAS_BEEN_MAPPED)));
        ASSERT(Mdl->MdlFlags & (MDL_PAGES_LOCKED | MDL_PARTIAL | MDL_IO_SPACE | MDL_SOURCE_IS_NONPAGED_POOL));

        do
        {
            Status = MiMapFrames(&MiSystem, (const MI_FRAME_NUMBER *)Pages, Count, Cache, Protection, &Base);
        } while (Status == STATUS_NO_MEMORY && NT_SUCCESS(MiWaitForMemory(Status, &Attempts)));
        if (!NT_SUCCESS(Status))
        {
            if (BugCheckOnFailure && !(Mdl->MdlFlags & MDL_MAPPING_CAN_FAIL))
                KeBugCheckEx(NO_MORE_SYSTEM_PTES, 0, Count, 0, 0);

            return NULL;
        }

        Mdl->MappedSystemVa = (PVOID)(ULONG_PTR)(Base + Mdl->ByteOffset);
        Mdl->MdlFlags |= MDL_MAPPED_TO_SYSTEM_VA;

        if (Mdl->MdlFlags & MDL_PARTIAL)
            Mdl->MdlFlags |= MDL_PARTIAL_HAS_BEEN_MAPPED;

        return Mdl->MappedSystemVa;
    }

    if (BYTE_OFFSET(BaseAddress) != 0)
        ExRaiseStatus(STATUS_INVALID_ADDRESS);

    do
    {
        Base = (ULONG64)(ULONG_PTR)BaseAddress;
        Status = MiMapFramesUser(MiSpaceOfProcess(PsGetCurrentProcess()), (const MI_FRAME_NUMBER *)Pages, Count,
                                 Protection,
                                 (Cache == MiCacheNone) ? MI_LEAF_NOCACHE
                                     : ((Cache == MiCacheWriteCombined) ? MI_LEAF_WRITECOMBINE : 0),
                                 TRUE, &Base);
    } while (Status == STATUS_NO_MEMORY && NT_SUCCESS(MiWaitForMemory(Status, &Attempts)));
    if (!NT_SUCCESS(Status))
        ExRaiseStatus(Status);

    return (PVOID)(ULONG_PTR)(Base + Mdl->ByteOffset);
}

PVOID
NTAPI
MmMapLockedPages(
    _In_ PMDL Mdl,
    _In_ KPROCESSOR_MODE AccessMode)
{
    return MmMapLockedPagesSpecifyCache(Mdl, AccessMode, MmCached, NULL, TRUE, HighPagePriority);
}

VOID
NTAPI
MmUnmapLockedPages(
    _In_ PVOID BaseAddress,
    _In_ PMDL Mdl)
{
    PPFN_NUMBER Pages = MmGetMdlPfnArray(Mdl);
    ULONG Count = MiMdlPages(Mdl);
    ULONG64 Base = (ULONG64)(ULONG_PTR)PAGE_ALIGN(BaseAddress);

    if (!MI_IS_SYSTEM_VA(BaseAddress))
    {
        MiUnmapFramesUser(MiSpaceOfProcess(PsGetCurrentProcess()), Base, TRUE);
        return;
    }

    if (Mdl->MdlFlags & MDL_FREE_EXTRA_PTES)
    {
        ULONG Extra = (ULONG)Pages[Count];

        ASSERT(Mdl->MdlFlags & MDL_MAPPED_TO_SYSTEM_VA);
        ASSERT(Mdl->MappedSystemVa != NULL);
        ASSERT(Extra != 0);
        ASSERT(Extra <= MAXULONG - Count);
        Base -= (ULONG64)Extra << PAGE_SHIFT;
        Count += Extra;
        Mdl->MdlFlags &= ~MDL_FREE_EXTRA_PTES;
    }

    MiUnmapFrames(&MiSystem, Base, Count);
    Mdl->MdlFlags &= ~(MDL_MAPPED_TO_SYSTEM_VA | MDL_PARTIAL_HAS_BEEN_MAPPED);
    Mdl->MappedSystemVa = NULL;
}

NTSTATUS
NTAPI
MmAdvanceMdl(
    _Inout_ PMDL Mdl,
    _In_ ULONG NumberOfBytes)
{
    PPFN_NUMBER Pages = MmGetMdlPfnArray(Mdl);
    ULONG Total = MiMdlPages(Mdl);
    ULONG NewOffset;
    ULONG Skipped;

    if (NumberOfBytes >= Mdl->ByteCount)
        return STATUS_INVALID_PARAMETER_2;

    ASSERT(Mdl->ByteOffset < PAGE_SIZE);
    ASSERT(!(Mdl->MdlFlags & MDL_FREE_EXTRA_PTES) || (Mdl->MdlFlags & MDL_MAPPED_TO_SYSTEM_VA));
    NewOffset = Mdl->ByteOffset + NumberOfBytes;
    Skipped = NewOffset >> PAGE_SHIFT;
    ASSERT(Skipped < Total);

    if (Skipped != 0)
    {
        ULONG Extra = (Mdl->MdlFlags & MDL_FREE_EXTRA_PTES) ? (ULONG)Pages[Total] : 0;

        ASSERT(!(Mdl->MdlFlags & MDL_FREE_EXTRA_PTES) || Extra != 0);
        ASSERT(Extra <= MAXULONG - Skipped);
        if (Mdl->MdlFlags & MDL_PAGES_LOCKED)
        {
            MiUnlockFrames(&MiSystem, (const MI_FRAME_NUMBER *)Pages, Skipped,
                           (BOOLEAN)((Mdl->MdlFlags & MDL_WRITE_OPERATION) != 0));

            if (Mdl->Process != NULL)
                InterlockedExchangeAddSizeT(&Mdl->Process->NumberOfLockedPages, -(SSIZE_T)Skipped);
        }

        RtlMoveMemory(Pages, Pages + Skipped, (Total - Skipped) * sizeof(PFN_NUMBER));
        Mdl->StartVa = (PVOID)((PUCHAR)Mdl->StartVa + ((ULONG_PTR)Skipped << PAGE_SHIFT));

        if (Mdl->MdlFlags & MDL_MAPPED_TO_SYSTEM_VA)
        {
            Pages[Total - Skipped] = Extra + Skipped;
            Mdl->MdlFlags |= MDL_FREE_EXTRA_PTES;
        }
    }

    Mdl->ByteOffset = NewOffset & (PAGE_SIZE - 1);
    Mdl->ByteCount -= NumberOfBytes;

    if (Mdl->MdlFlags & MDL_MAPPED_TO_SYSTEM_VA)
        Mdl->MappedSystemVa = (PVOID)((PUCHAR)Mdl->MappedSystemVa + NumberOfBytes);

    return STATUS_SUCCESS;
}

static
BOOLEAN
MiMdlAllocationFails(
    _In_ ULONG64 Got,
    _In_ ULONG64 Wanted,
    _In_ ULONG64 Chunk,
    _In_ ULONG64 SkipBytes,
    _In_ ULONG Flags)
{
    ASSERT(Got <= Wanted);
    return Got == 0 || ((Flags & MM_ALLOCATE_FULLY_REQUIRED) && Got != Wanted) ||
           (Chunk != 0 && SkipBytes == 0 && Got != Wanted);
}

static
BOOLEAN
MiMdlAllocationMayWait(
    _In_ ULONG Flags)
{
    return !(Flags & MM_ALLOCATE_NO_WAIT) && KeGetCurrentIrql() <= APC_LEVEL && !PsGetCurrentThread()->MemoryMaker;
}

PMDL
NTAPI
MmAllocatePagesForMdlEx(
    _In_ PHYSICAL_ADDRESS LowAddress,
    _In_ PHYSICAL_ADDRESS HighAddress,
    _In_ PHYSICAL_ADDRESS SkipBytes,
    _In_ SIZE_T TotalBytes,
    _In_ MEMORY_CACHING_TYPE CacheType,
    _In_ ULONG Flags)
{
    static ULONG Cursor;
    ULONG FragmentationPass = 0;
    ULONG64 Skip = (ULONG64)SkipBytes.QuadPart;
    ULONG64 LowFrame = (ULONG64)LowAddress.QuadPart >> PAGE_SHIFT;
    ULONG64 HighFrame = (ULONG64)HighAddress.QuadPart >> PAGE_SHIFT;
    MI_CACHE_TYPE Cache = MiCacheTypeFromNt(CacheType);
    ULONG CacheFlags = (Cache == MiCacheNone) ? MI_LEAF_NOCACHE
        : ((Cache == MiCacheWriteCombined) ? MI_LEAF_WRITECOMBINE : 0);
    ULONG64 Wanted;
    PPFN_NUMBER Pages;
    ULONG64 Got = 0;
    ULONG64 Chunk = 0;
    PMDL Mdl;

    if ((Flags & 0xFFFFFC00) != 0 || (Skip & (PAGE_SIZE - 1)) != 0 || LowFrame > HighFrame)
        return NULL;

    /* TODO: MM_ALLOCATE_AND_HOT_REMOVE pages are not removed from the system */
    if ((Flags & MM_ALLOCATE_AND_HOT_REMOVE) &&
        ((Flags & MM_ALLOCATE_FULLY_REQUIRED) || KeGetCurrentIrql() != PASSIVE_LEVEL))
    {
        return NULL;
    }

    if ((Flags & MM_ALLOCATE_REQUIRE_CONTIGUOUS_CHUNKS) && Skip != 0 &&
        ((Skip & (Skip - 1)) != 0 || (TotalBytes & (Skip - 1)) != 0))
    {
        return NULL;
    }

    if (TotalBytes > 0xFFFFF000)
    {
        if (Flags & MM_ALLOCATE_FULLY_REQUIRED)
            return NULL;

        TotalBytes = 0xFFFFF000;
        if ((Flags & (MM_ALLOCATE_REQUIRE_CONTIGUOUS_CHUNKS | MM_ALLOCATE_FAST_LARGE_PAGES)) &&
            Skip != 0 && (Skip & (Skip - 1)) == 0)
        {
            TotalBytes &= ~(SIZE_T)(Skip - 1);
        }
    }

    Wanted = BYTES_TO_PAGES(TotalBytes);
    if (Wanted == 0)
        return NULL;

    if (Flags & MM_ALLOCATE_REQUIRE_CONTIGUOUS_CHUNKS)
        Chunk = (Skip != 0) ? (Skip >> PAGE_SHIFT) : Wanted;

    ASSERT(Chunk == 0 || (Chunk <= Wanted && Wanted % Chunk == 0));
    if (HighFrame >= MiSystem.Pfn.FrameCount)
        HighFrame = MiSystem.Pfn.FrameCount - 1;

    Mdl = MmCreateMdl(NULL, NULL, (SIZE_T)(Wanted << PAGE_SHIFT));
    if (Mdl == NULL)
        return NULL;

    Pages = MmGetMdlPfnArray(Mdl);

    for (;;)
    {
        while (Chunk != 0 && Got < Wanted && MiChargeCommit(&MiSystem.SystemSpace, (LONG64)Chunk))
        {
            ULONG First = MiPfnAllocateContiguous(&MiSystem.Pfn, (ULONG)Chunk, (ULONG)LowFrame, (ULONG)HighFrame,
                                                  SkipBytes.QuadPart != 0 ? (ULONG)Chunk : 0);
            ULONG64 Index;

            if (First == MI_FRAME_INVALID)
            {
                MiReturnCommit(&MiSystem.SystemSpace, (LONG64)Chunk);
                break;
            }

            ASSERT(First >= (ULONG)LowFrame && First <= (ULONG)HighFrame);
            ASSERT(First < MiSystem.Pfn.DirectFrames);
            ASSERT(Chunk <= MiSystem.Pfn.DirectFrames - First);
            ASSERT(Chunk - 1 <= (ULONG)HighFrame - First);
            ASSERT(Chunk <= Wanted - Got);
            for (Index = 0; Index < Chunk; Index++)
            {
                ULONG Frame = First + (ULONG)Index;

                if (!(Flags & MM_DONT_ZERO_ALLOCATION) && CacheFlags != MI_LEAF_WRITECOMBINE)
                    MI_ZERO_PAGE(MiArchMapFrame(Frame));

                if (CacheFlags == 0)
                    MiSystem.Pfn.Pfn[Frame].CacheFlags = 0;

                Pages[Got++] = Frame;
            }
        }

        while (Chunk == 0 && Got < Wanted && MiChargeCommit(&MiSystem.SystemSpace, 1))
        {
            ULONG Frame = MiPfnAllocatePageInRange(&MiSystem.Pfn, (ULONG)LowFrame, (ULONG)HighFrame, &Cursor);

            if (Frame == MI_FRAME_INVALID)
            {
                MiReturnCommit(&MiSystem.SystemSpace, 1);
                break;
            }

            ASSERT(Frame >= (ULONG)LowFrame && Frame <= (ULONG)HighFrame);
            ASSERT(Frame < MiSystem.Pfn.DirectFrames);
            if (!(Flags & MM_DONT_ZERO_ALLOCATION) && CacheFlags != MI_LEAF_WRITECOMBINE)
                MI_ZERO_PAGE(MiArchMapFrame(Frame));

            if (CacheFlags == 0)
                MiSystem.Pfn.Pfn[Frame].CacheFlags = 0;

            Pages[Got++] = Frame;
        }

        ASSERT(Got <= Wanted);
        if (!MiMdlAllocationFails(Got, Wanted, Chunk, (ULONG64)SkipBytes.QuadPart, Flags) ||
            !MiMdlAllocationMayWait(Flags) ||
            !MiRelieveFragmentation(&MiSystem, &MiProcessManager, &FragmentationPass))
        {
            break;
        }
    }

    ASSERT(Got <= Wanted);
    if (MiMdlAllocationFails(Got, Wanted, Chunk, (ULONG64)SkipBytes.QuadPart, Flags) ||
        (CacheFlags != 0 && !NT_SUCCESS(MiPfnSetCacheFrames(&MiSystem.Pfn, (const MI_FRAME_NUMBER *)Pages,
                                                            (ULONG)Got, CacheFlags))))
    {
        while (Got != 0)
        {
            MiPfnShareDecrement(&MiSystem.Pfn, (ULONG)Pages[--Got], TRUE);
            MiReturnCommit(&MiSystem.SystemSpace, 1);
        }

        ExFreePoolWithTag(Mdl, TAG_MDL);
        return NULL;
    }

    if (!(Flags & MM_DONT_ZERO_ALLOCATION) && CacheFlags == MI_LEAF_WRITECOMBINE)
    {
        ULONG64 Index;

        for (Index = 0; Index < Got; Index++)
        {
            ASSERT(MiSystem.Pfn.Pfn[Pages[Index]].CacheFlags == MI_LEAF_WRITECOMBINE);
            MI_ZERO_PAGE(MiArchMapFrame(Pages[Index]));
        }
    }

    if (Got != Wanted)
        Pages[Got] = MI_MDL_PFN_END;

    Mdl->ByteCount = (ULONG)(Got << PAGE_SHIFT);
    Mdl->MdlFlags |= MDL_PAGES_LOCKED;
    Mdl->Process = NULL;
    return Mdl;
}

PMDL
NTAPI
MmAllocatePagesForMdl(
    _In_ PHYSICAL_ADDRESS LowAddress,
    _In_ PHYSICAL_ADDRESS HighAddress,
    _In_ PHYSICAL_ADDRESS SkipBytes,
    _In_ SIZE_T TotalBytes)
{
    PMDL Mdl = MmAllocatePagesForMdlEx(LowAddress, HighAddress, SkipBytes, TotalBytes, MmCached, 0);
    ULONG i;

    if (Mdl != NULL)
    {
        PPFN_NUMBER Pages = MmGetMdlPfnArray(Mdl);
        for (i = 0; i < MiMdlPages(Mdl); i++)
        {
            ASSERT(MiSystem.Pfn.Pfn[Pages[i]].CacheFlags == 0);
            MiSystem.Pfn.Pfn[Pages[i]].CacheFlags = MI_PFN_CACHE_UNASSIGNED;
        }
    }
    return Mdl;
}

PMDL
NTAPI
MmAllocateNodePagesForMdlEx(
    _In_ PHYSICAL_ADDRESS LowAddress,
    _In_ PHYSICAL_ADDRESS HighAddress,
    _In_ PHYSICAL_ADDRESS SkipBytes,
    _In_ SIZE_T TotalBytes,
    _In_ MEMORY_CACHING_TYPE CacheType,
    _In_ ULONG IdealNode,
    _In_ ULONG Flags)
{
    UNREFERENCED_PARAMETER(IdealNode);
    return MmAllocatePagesForMdlEx(LowAddress, HighAddress, SkipBytes, TotalBytes, CacheType, Flags);
}

VOID
NTAPI
MmFreePagesFromMdl(
    _Inout_ PMDL Mdl)
{
    PPFN_NUMBER Pages = MmGetMdlPfnArray(Mdl);
    ULONG Count = MiMdlPages(Mdl);
    ULONG i;

    ASSERT(Mdl->MdlFlags & MDL_PAGES_LOCKED);
    ASSERT(!(Mdl->MdlFlags & MDL_IO_SPACE));

    for (i = 0; i < Count && Pages[i] != MI_MDL_PFN_END; i++)
        ASSERT(MiPfnTracked(&MiSystem.Pfn, Pages[i]));
    Count = i;
    MiPfnSetCacheFrames(&MiSystem.Pfn, (const MI_FRAME_NUMBER *)Pages, Count, 0);

    for (i = 0; i < Count; i++)
    {
        MiPfnShareDecrement(&MiSystem.Pfn, (ULONG)Pages[i], TRUE);
        MiReturnCommit(&MiSystem.SystemSpace, 1);
        Pages[i] = MI_MDL_PFN_END;
    }

    Mdl->MdlFlags &= ~MDL_PAGES_LOCKED;
}

NTSTATUS
NTAPI
MmProtectMdlSystemAddress(
    _In_ PMDL Mdl,
    _In_ ULONG NewProtect)
{
    ULONG Protection;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Mdl != NULL);
    if (!(Mdl->MdlFlags & MDL_MAPPED_TO_SYSTEM_VA) || !MI_IS_SYSTEM_VA(Mdl->MappedSystemVa))
        return STATUS_NOT_MAPPED_VIEW;

    if (!MiProtectionFromWin32(NewProtect, &Protection) || MI_PROT_IS_COPY(Protection) ||
        MI_PROT_IS_GUARD(Protection) || MI_PROT_CACHE(Protection) != 0)
    {
        return STATUS_INVALID_PAGE_PROTECTION;
    }

    return MiSystemProtect(&MiSystem, (ULONG64)(ULONG_PTR)PAGE_ALIGN(Mdl->MappedSystemVa), MiMdlPages(Mdl),
                           Protection);
}

NTSTATUS
NTAPI
MmAllocateMdlForIoSpace(
    _In_ PMM_PHYSICAL_ADDRESS_LIST PhysicalAddressList,
    _In_ SIZE_T NumberOfEntries,
    _Out_ PMDL *NewMdl)
{
    SIZE_T Total = 0;
    PPFN_NUMBER Pages;
    PMDL Mdl;
    SIZE_T i, Page = 0;

    for (i = 0; i < NumberOfEntries; i++)
    {
        SIZE_T Bytes = PhysicalAddressList[i].NumberOfBytes;

        if ((Bytes & (PAGE_SIZE - 1)) || (PhysicalAddressList[i].PhysicalAddress.QuadPart & (PAGE_SIZE - 1)) ||
            MiFrameIsRam((ULONG64)PhysicalAddressList[i].PhysicalAddress.QuadPart >> PAGE_SHIFT) ||
            Total + Bytes < Total || Total + Bytes > MAXULONG)
        {
            return STATUS_INVALID_PARAMETER_1;
        }

        Total += Bytes;
    }

    Mdl = IoAllocateMdl(NULL, (ULONG)Total, FALSE, FALSE, NULL);
    if (Mdl == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Pages = MmGetMdlPfnArray(Mdl);

    for (i = 0; i < NumberOfEntries; i++)
    {
        PFN_NUMBER First = (PFN_NUMBER)(PhysicalAddressList[i].PhysicalAddress.QuadPart >> PAGE_SHIFT);
        SIZE_T Count = PhysicalAddressList[i].NumberOfBytes >> PAGE_SHIFT;
        SIZE_T j;

        for (j = 0; j < Count; j++)
            Pages[Page++] = First + j;
    }

    Mdl->Process = NULL;
    Mdl->MdlFlags |= MDL_PAGES_LOCKED;
    *NewMdl = Mdl;
    return STATUS_SUCCESS;
}

VOID
NTAPI
MmMapMemoryDumpMdl(
    _Inout_ PMDL Mdl)
{
    PVOID BaseVa;

    if (Mdl->MdlFlags & MDL_MAPPED_TO_SYSTEM_VA)
        return;

    BaseVa = MmMapLockedPagesSpecifyCache(Mdl, KernelMode, MmCached, NULL, FALSE, HighPagePriority);
    DBG_UNREFERENCED_LOCAL_VARIABLE(BaseVa);
}

typedef struct _MI_SECURE_RANGE
{
    LIST_ENTRY Link;
    LIST_ENTRY ProcessLink;
    PEPROCESS Process;
    ULONG64 Start;
    ULONG64 End;
    ULONG Mode;
} MI_SECURE_RANGE, *PMI_SECURE_RANGE;

static LIST_ENTRY MiSecureRanges = { &MiSecureRanges, &MiSecureRanges };
static KSPIN_LOCK MiSecureRangeLock;

BOOLEAN
MiSecureRangeConflict(
    _In_ PEPROCESS Process,
    _In_ ULONG64 Start,
    _In_ ULONG64 End,
    _In_ BOOLEAN Release,
    _In_ ULONG NewProtection)
{
    BOOLEAN Conflict = FALSE;
    PMI_PROCESS Native;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    if (!MiProcessHasSecureRanges(Process))
        return FALSE;

    Native = MI_PROCESS_OF(Process);
    KeAcquireSpinLock(&MiSecureRangeLock, &OldIrql);

    for (Entry = Native->SecureRanges.Flink; Entry != &Native->SecureRanges && !Conflict; Entry = Entry->Flink)
    {
        PMI_SECURE_RANGE Range = CONTAINING_RECORD(Entry, MI_SECURE_RANGE, ProcessLink);

        ASSERT(Entry->Flink->Blink == Entry && Entry->Blink->Flink == Entry);
        ASSERT(Range->Process == Process);
        ASSERT(Native->SecureRangeCount > 0);
        ASSERT(Range->Mode == PAGE_READONLY || Range->Mode == PAGE_READWRITE);
        if (End <= Range->Start || Start >= Range->End)
            continue;

        if (Release || MI_PROT_IS_GUARD(NewProtection))
            Conflict = TRUE;
        else if (Range->Mode == PAGE_READWRITE)
            Conflict = (BOOLEAN)(!MI_PROT_IS_WRITABLE(NewProtection) && !MI_PROT_IS_COPY(NewProtection));
        else
            Conflict = (BOOLEAN)!MI_PROT_IS_READABLE(NewProtection);
    }

    KeReleaseSpinLock(&MiSecureRangeLock, OldIrql);
    return Conflict;
}

VOID
MiSecureRangePurgeProcess(
    _In_ PEPROCESS Process)
{
    LIST_ENTRY Purged;
    PMI_PROCESS Native;
    KIRQL OldIrql;

    if (!MiProcessHasSecureRanges(Process))
        return;

    Native = MI_PROCESS_OF(Process);
    InitializeListHead(&Purged);
    KeAcquireSpinLock(&MiSecureRangeLock, &OldIrql);

    while (!IsListEmpty(&Native->SecureRanges))
    {
        PMI_SECURE_RANGE Range = CONTAINING_RECORD(Native->SecureRanges.Flink, MI_SECURE_RANGE, ProcessLink);

        ASSERT(Range->Process == Process);
        ASSERT(Range->Link.Flink->Blink == &Range->Link && Range->Link.Blink->Flink == &Range->Link);
        ASSERT(Native->SecureRangeCount > 0);
        RemoveEntryList(&Range->ProcessLink);
        RemoveEntryList(&Range->Link);
        InsertTailList(&Purged, &Range->Link);
        InterlockedDecrement(&Native->SecureRangeCount);
    }
    ASSERT(Native->SecureRangeCount == 0);

    KeReleaseSpinLock(&MiSecureRangeLock, OldIrql);

    while (!IsListEmpty(&Purged))
        ExFreePoolWithTag(CONTAINING_RECORD(RemoveHeadList(&Purged), MI_SECURE_RANGE, Link), 'eSmM');
}

static
BOOLEAN
MiSecureRangeRemove(
    _In_ PMI_SECURE_RANGE Target)
{
    BOOLEAN Found = FALSE;
    PMI_PROCESS Current = MI_PROCESS_OF(PsGetCurrentProcess());
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    KeAcquireSpinLock(&MiSecureRangeLock, &OldIrql);

    if (Current != NULL)
    {
        ASSERT(Current->SecureRanges.Flink != NULL);
        for (Entry = Current->SecureRanges.Flink; Entry != &Current->SecureRanges; Entry = Entry->Flink)
        {
            if (Entry == &Target->ProcessLink)
            {
                Found = TRUE;
                break;
            }
        }
    }

    if (!Found)
    {
        for (Entry = MiSecureRanges.Flink; Entry != &MiSecureRanges; Entry = Entry->Flink)
        {
            if (Entry == &Target->Link)
            {
                Found = TRUE;
                break;
            }
        }
    }

    if (Found)
    {
        ASSERT(Target->Link.Flink->Blink == &Target->Link && Target->Link.Blink->Flink == &Target->Link);
        ASSERT(Target->ProcessLink.Flink->Blink == &Target->ProcessLink &&
               Target->ProcessLink.Blink->Flink == &Target->ProcessLink);
        ASSERT(Target->Process != NULL && MI_PROCESS_OF(Target->Process) != NULL);
        ASSERT(MI_PROCESS_OF(Target->Process)->SecureRangeCount > 0);
        RemoveEntryList(&Target->Link);
        RemoveEntryList(&Target->ProcessLink);
        InterlockedDecrement(&MI_PROCESS_OF(Target->Process)->SecureRangeCount);
    }

    KeReleaseSpinLock(&MiSecureRangeLock, OldIrql);
    return Found;
}

HANDLE
NTAPI
MmSecureVirtualMemory(
    _In_ PVOID Address,
    _In_ SIZE_T Length,
    _In_ ULONG Mode)
{
    PMI_ADDRESS_SPACE Space = MiSpaceOfProcess(PsGetCurrentProcess());
    ULONG64 Va = (ULONG64)(ULONG_PTR)PAGE_ALIGN(Address);
    ULONG64 End = (ULONG64)(ULONG_PTR)Address + Length;
    PMI_SECURE_RANGE Range;
    KIRQL OldIrql;

    if (Length == 0 || MI_IS_SYSTEM_VA(Address) || End < Va || (Mode != PAGE_READONLY && Mode != PAGE_READWRITE))
        return NULL;

    Range = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Range), 'eSmM');
    if (Range == NULL)
        return NULL;

    Range->Process = PsGetCurrentProcess();
    Range->Start = Va;
    Range->End = (End + PAGE_SIZE - 1) & ~((ULONG64)PAGE_SIZE - 1);
    Range->Mode = Mode;

    KeAcquireSpinLock(&MiSecureRangeLock, &OldIrql);
    ASSERT(MI_PROCESS_OF(Range->Process) != NULL);
    ASSERT(MI_PROCESS_OF(Range->Process)->SecureRangeCount >= 0);
    ASSERT(MI_PROCESS_OF(Range->Process)->SecureRangeCount < MAXLONG);
    InsertTailList(&MiSecureRanges, &Range->Link);
    InsertTailList(&MI_PROCESS_OF(Range->Process)->SecureRanges, &Range->ProcessLink);
    InterlockedIncrement(&MI_PROCESS_OF(Range->Process)->SecureRangeCount);
    KeReleaseSpinLock(&MiSecureRangeLock, OldIrql);

    while (Va < End)
    {
        MI_MEMORY_INFORMATION Info;

        if (!NT_SUCCESS(MiQueryVirtualMemory(Space, Va, &Info)) || Info.State != MI_MEM_COMMIT ||
            !MI_PROT_IS_ACCESSIBLE(Info.Protect) ||
            (Mode == PAGE_READWRITE && !MI_PROT_IS_WRITABLE(Info.Protect) && !MI_PROT_IS_COPY(Info.Protect)))
        {
            MiSecureRangeRemove(Range);
            ExFreePoolWithTag(Range, 'eSmM');
            return NULL;
        }

        ASSERT(Info.BaseAddress <= Va);
        ASSERT(Info.RegionSize > Va - Info.BaseAddress);
        ASSERT(Info.BaseAddress + Info.RegionSize > Va);
        Va = Info.BaseAddress + Info.RegionSize;
    }

    return (HANDLE)Range;
}

VOID
NTAPI
MmUnsecureVirtualMemory(
    _In_ HANDLE SecureMem)
{
    PMI_SECURE_RANGE Range = (PMI_SECURE_RANGE)SecureMem;

    if (Range != NULL && MiSecureRangeRemove(Range))
        ExFreePoolWithTag(Range, 'eSmM');
}
