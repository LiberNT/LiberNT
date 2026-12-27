/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/fault/fault.c
 * PURPOSE:     Virtual memory fault handling
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <mm/include/mm.h>

PMI_VAD
MiVadLocate(
    _In_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress)
{
    PMI_VAD_NODE Node = MiVadFind(&Space->VadRoot, VirtualAddress >> PAGE_SHIFT);

    return (Node != NULL) ? CONTAINING_RECORD(Node, MI_VAD, Node) : NULL;
}

VOID
MiRepurposeStandbyPage(
    _Inout_ PMI_PFN_DATABASE Db,
    _In_ ULONG Frame)
{
    PMI_PFN Entry = &Db->Pfn[Frame];
    PMI_PTE Slot;

    if (Entry->PteAddress == 0)
        return;

    if (MI_PFN_FLAGS(Entry) & MI_PFN_FLAG_PROTOTYPE)
    {
        Slot = (PMI_PTE)(ULONG_PTR)Entry->PteAddress;
    }
    else
    {
        Slot = (PMI_PTE)((PUCHAR)MiArchMapFrame(Entry->PteAddress >> PAGE_SHIFT) +
                         (Entry->PteAddress & (PAGE_SIZE - 1)));

        if (MiSoftKind(Entry->OriginalPte) == MiSoftDemandZero)
        {
            PMI_ADDRESS_SPACE Space = Db->Pfn[Entry->PteFrame].PageTableOwner;

            MI_ASSERT(Space != NULL);
            MI_ATOMIC_ADD64(&Space->PrivatePages, -1);
        }
    }

    MiArchPteWrite(Slot, Entry->OriginalPte);
    Entry->PteAddress = 0;
}

static
VOID
MiReleaseBackingStore(
    _Inout_ PMI_SYSTEM System,
    _In_ MI_PTE SoftPte)
{
    PMI_PAGEFILE PageFile = MiSystemGetPageFile(System);

    if (PageFile != NULL && MiSoftKind(SoftPte) == MiSoftPageFile)
        MiPageFileReleaseSlot(PageFile, MiSoftValue(SoftPte));
}

VOID
MiReleasePageBacking(
    _Inout_ PMI_SYSTEM System,
    _In_ ULONG Frame)
{
    PMI_PFN Entry = &System->Pfn.Pfn[Frame];
    BOOLEAN InFlight;
    MI_PTE Original;
    KIRQL OldIrql;

    OldIrql = MiPfnLock(&System->Pfn, Frame);
    InFlight = (BOOLEAN)((MI_PFN_FLAGS(Entry) & MI_PFN_FLAG_IN_FLIGHT) != 0);
    MI_ATOMIC_OR8(&Entry->Flags, MI_PFN_FLAG_DELETED);
    Original = Entry->OriginalPte;
    MiPfnUnlock(&System->Pfn, Frame, OldIrql);

    if (!InFlight)
        MiReleaseBackingStore(System, Original);
}

VOID
MiDeletePte(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _Inout_ PMI_PTE Slot,
    _In_ ULONG TableFrame,
    _In_ MI_PTE NewValue)
{
    if (!MiCloneDeletePage(Space, VirtualAddress, Slot, TableFrame, NewValue))
        MiDeleteUnclonedPte(Space, VirtualAddress, Slot, TableFrame, NewValue);
}

VOID
MiDeleteUnclonedPte(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _Inout_ PMI_PTE Slot,
    _In_ ULONG TableFrame,
    _In_ MI_PTE NewValue)
{
    PMI_SYSTEM System = Space->System;
    ULONG64 SlotAddress = MiPtSlotAddress(Slot, TableFrame, VirtualAddress);
    MI_PTE Pte = MiArchPteRead(Slot);

    if (Pte == 0 && NewValue == 0)
        return;

    if (MiArchPteIsValid(Pte))
    {
        ULONG Frame = (ULONG)MiArchPteFrame(Pte);
        PMI_PFN Entry = &System->Pfn.Pfn[Frame];
        BOOLEAN Private = !(MI_PFN_FLAGS(Entry) & MI_PFN_FLAG_PROTOTYPE);

        MiPtWrite(Space, VirtualAddress, Slot, TableFrame, NewValue);

        if (Private)
            MI_ATOMIC_ADD64(&Space->PrivatePages, -1);

        if (Space->TlbBatch != NULL)
        {
            MiTlbBatchAdd(Space, VirtualAddress, Frame, NULL, NULL, Private);
        }
        else
        {
            MiArchTlbInvalidate(VirtualAddress, 1, TRUE);

            if (Private)
                MiReleasePageBacking(System, Frame);

            MiPfnShareDecrement(&System->Pfn, Frame, Private);
        }

        MI_ATOMIC_ADD64(&Space->ResidentPages, -1);
        if (Private)
            MI_ATOMIC_ADD64(&Space->ResidentPrivatePages, -1);
        MI_ASSERT(MI_ATOMIC_READ64(&Space->ResidentPrivatePages) >= 0);
        return;
    }

    if (MiSoftKind(Pte) == MiSoftTransition)
    {
        ULONG Frame = (ULONG)MiSoftValue(Pte);

        if (MiPfnReactivate(&System->Pfn, Frame, SlotAddress))
        {
            MI_ATOMIC_ADD64(&Space->PrivatePages, -1);
            MiReleasePageBacking(System, Frame);
            MiPtWrite(Space, VirtualAddress, Slot, TableFrame, NewValue);
            MiPfnShareDecrement(&System->Pfn, Frame, TRUE);
            return;
        }

        Pte = MiArchPteRead(Slot);
    }

    if (Pte == 0 || MiSoftKind(Pte) == MiSoftDemandZero || MiSoftKind(Pte) == MiSoftDecommitted)
    {
        MiPtWrite(Space, VirtualAddress, Slot, TableFrame, NewValue);
        return;
    }

    MI_ATOMIC_ADD64(&Space->PageFileGeneration, 1);

    if (MiSoftKind(Pte) == MiSoftPageFile || MiSoftKind(Pte) == MiSoftTransition)
        MI_ATOMIC_ADD64(&Space->PrivatePages, -1);

    MiReleaseBackingStore(System, Pte);
    MiPtWrite(Space, VirtualAddress, Slot, TableFrame, NewValue);
}

static
NTSTATUS
MiCheckSoftAccess(
    _In_ ULONG Protection,
    _In_ MI_FAULT_ACCESS Access)
{
    if (!MI_PROT_IS_ACCESSIBLE(Protection))
        return STATUS_ACCESS_VIOLATION;

    if (Access == MiFaultWrite && !MI_PROT_IS_WRITABLE(Protection) && !MI_PROT_IS_COPY(Protection))
        return STATUS_ACCESS_VIOLATION;

    if (Access == MiFaultExecute && !MI_PROT_IS_EXECUTE(Protection))
        return STATUS_ACCESS_VIOLATION;

    return STATUS_SUCCESS;
}

static
NTSTATUS
MiResolveValidFault(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _Inout_ PMI_PTE Slot,
    _In_ MI_PTE Pte,
    _In_ MI_FAULT_ACCESS Access,
    _In_ BOOLEAN UserMode,
    _In_ BOOLEAN ManagedWrite,
    _In_ BOOLEAN AllowExecutableWrite)
{
    ULONG Frame = (ULONG)MiArchPteFrame(Pte);
    MI_PTE Updated = Pte;

    MI_ASSERT(MiArchPteIsValid(Pte));
    if (UserMode && !MiArchPteIsUser(Pte))
        return STATUS_ACCESS_VIOLATION;

    if (Access == MiFaultExecute && !MiArchPteIsExecutable(Pte, UserMode))
        return STATUS_ACCESS_VIOLATION;

    if (Access == MiFaultWrite)
    {
        if (MiArchPteIsCopyOnWrite(Pte))
            return STATUS_PENDING_COPY;

        if (!MiArchPteIsWritable(Pte))
            return STATUS_ACCESS_VIOLATION;

        if (ManagedWrite && !AllowExecutableWrite &&
            !MiArchPteIsDirty(Pte) && MiArchPteIsExecutable(Pte, TRUE))
        {
            return STATUS_EXECUTABLE_MEMORY_WRITE;
        }

        if (!MiArchPteIsDirty(Pte))
        {
            Updated = MiArchPteSetDirty(Updated, TRUE);
            MiPfnSetModified(&Space->System->Pfn, Frame);
            MI_ATOMIC_ADD64(&Space->DirtyFaults, 1);
        }
    }

    if (!MiArchPteIsAccessed(Pte))
    {
        Updated = MiArchPteSetAccessed(Updated, TRUE);
        MI_ATOMIC_ADD64(&Space->AccessFaults, 1);
    }

    if (Updated != Pte)
        MiArchPteWrite(Slot, Updated);

    MiArchTlbInvalidate(VirtualAddress, 1, FALSE);
    return STATUS_SUCCESS;
}

NTSTATUS
MiMakePageValid(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _Inout_ PMI_PTE Slot,
    _In_ ULONG TableFrame,
    _In_ ULONG Frame,
    _In_ ULONG Protection,
    _In_ BOOLEAN Dirty)
{
    ULONG Flags = MI_SPACE_LEAF_OWNER(Space) | (Dirty ? MI_LEAF_DIRTY : 0);

    MI_ASSERT(Slot != NULL);
    MI_ASSERT((VirtualAddress & (PAGE_SIZE - 1)) == 0);
    MI_ASSERT(MiPfnTracked(&Space->System->Pfn, TableFrame));
    MI_ASSERT(MiPfnTracked(&Space->System->Pfn, Frame));
    MI_ASSERT(MI_ATOMIC_READ32(&Space->System->Pfn.Pfn[Frame].ShareCount) > 0);
    MI_ASSERT(MI_PROT_IS_ACCESSIBLE(Protection));
    MI_ASSERT(!MiArchPteIsValid(MiArchPteRead(Slot)));
    if (Dirty)
        MiPfnSetModified(&Space->System->Pfn, Frame);
    if (MI_PROT_IS_EXECUTE(Protection) && Space->System->Arch->RequiresExplicitIcacheSync &&
        !MiPfnExecCleanTest(&Space->System->Pfn, Frame))
    {
        PVOID Mapping;

        if (!MI_PROT_IS_WRITABLE(Protection))
            MiPfnExecCleanSet(&Space->System->Pfn, Frame);
        Mapping = MiPfnMapFrame(&Space->System->Pfn, Frame);
        MiArchSyncInstructionCache(Mapping, PAGE_SIZE);
        MiPfnUnmapFrame(&Space->System->Pfn, Mapping);
    }

    MiPtWrite(Space, VirtualAddress, Slot, TableFrame,
              MiArchPteMakeLeaf(Frame, MI_PROT_IS_GUARD(Protection) ? Protection & ~MI_PROT_GUARD : Protection, Flags));
    MI_ASSERT(MiArchPteIsValid(MiArchPteRead(Slot)));
    MI_ASSERT(MiArchPteFrame(MiArchPteRead(Slot)) == Frame);
    MI_ATOMIC_ADD64(&Space->ResidentPages, 1);
    if (!(MI_PFN_FLAGS(&Space->System->Pfn.Pfn[Frame]) & MI_PFN_FLAG_PROTOTYPE))
        MI_ATOMIC_ADD64(&Space->ResidentPrivatePages, 1);
    return STATUS_SUCCESS;
}

#define MI_FAULT_PAGE_IN_ATTEMPTS 64
#define MI_PAGEFILE_CLUSTER_PAGES MI_MAX_FILE_IO_PAGES

static
ULONG
MiPageFileGatherCluster(
    _In_ PMI_ADDRESS_SPACE Space,
    _In_ PMI_VAD Vad,
    _In_ ULONG64 PageVa,
    _In_ ULONG TableFrame,
    _In_ MI_PTE Pte,
    _Out_writes_(MI_PAGEFILE_CLUSTER_PAGES) MI_PTE *Ptes)
{
    ULONG Limit = MI_FAULT_READ_AHEAD();
    ULONG Count;

    MI_ASSERT(MiSoftKind(Pte) == MiSoftPageFile);
    if (Space->IsSystem)
        return 1;
    /* TODO: cluster system-space paging file reads and pages below the faulting one */
    if (Limit > MI_PAGEFILE_CLUSTER_PAGES - 1)
        Limit = MI_PAGEFILE_CLUSTER_PAGES - 1;

    Ptes[0] = Pte;
    for (Count = 1; Count <= Limit; Count++)
    {
        ULONG64 Va = PageVa + (ULONG64)Count * PAGE_SIZE;
        ULONG NeighborTable;
        PMI_PTE Neighbor;
        MI_PTE Value;
        ULONG Protection;

        if ((Va >> PAGE_SHIFT) > Vad->Node.EndingVpn)
            break;
        Neighbor = MiPtLookup(Space, Va, &NeighborTable);
        if (Neighbor == NULL || NeighborTable != TableFrame)
            break;
        Value = MiArchPteRead(Neighbor);
        if (MiArchPteIsValid(Value) || MiSoftKind(Value) != MiSoftPageFile ||
            MiSoftValue(Value) != MiSoftValue(Pte) + Count)
            break;
        Protection = MiSoftProtection(Value);
        if (!MI_PROT_IS_ACCESSIBLE(Protection) || MI_PROT_IS_GUARD(Protection) || MI_PROT_LEAF_CACHE(Protection) != 0)
            break;
        Ptes[Count] = Value;
    }

    MI_ASSERT(Count >= 1 && Count <= MI_PAGEFILE_CLUSTER_PAGES);
    return Count;
}

static
VOID
MiPageFileFreeCluster(
    _Inout_ PMI_SYSTEM System,
    _In_reads_(Count) const ULONG *Frames,
    _In_ ULONG Count)
{
    ULONG i;

    MI_ASSERT(Count >= 1 && Count <= MI_PAGEFILE_CLUSTER_PAGES);
    for (i = 1; i < Count; i++)
    {
        MI_ASSERT(Frames[i] != MI_FRAME_INVALID);
        MiPfnShareDecrement(&System->Pfn, Frames[i], TRUE);
    }
}

static
VOID
MiPageFileInstallCluster(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 PageVa,
    _In_ ULONG TableFrame,
    _In_reads_(Count) const ULONG *Frames,
    _In_reads_(Count) const MI_PTE *Ptes,
    _In_ ULONG Count)
{
    PMI_SYSTEM System = Space->System;
    ULONG i;

    MI_ASSERT(Count >= 1 && Count <= MI_PAGEFILE_CLUSTER_PAGES);
    MI_ASSERT(!Space->IsSystem || Count == 1);
    for (i = 1; i < Count; i++)
    {
        ULONG64 Va = PageVa + (ULONG64)i * PAGE_SIZE;
        ULONG NeighborTable;
        PMI_PTE Neighbor = MiPtLookup(Space, Va, &NeighborTable);

        MI_ASSERT(Frames[i] != MI_FRAME_INVALID && Frames[i] != Frames[0]);
        MI_ASSERT(MiSoftKind(Ptes[i]) == MiSoftPageFile && MiSoftValue(Ptes[i]) == MiSoftValue(Ptes[0]) + i);
        if (Neighbor == NULL || NeighborTable != TableFrame || MiArchPteRead(Neighbor) != Ptes[i])
        {
            MiPfnShareDecrement(&System->Pfn, Frames[i], TRUE);
            continue;
        }

        MiPfnInitializePage(&System->Pfn, Frames[i], MiPtSlotAddress(Neighbor, TableFrame, Va), TableFrame, Ptes[i], 0);
        MiArchPteWrite(Neighbor, MiSoftMake(MiSoftTransition, MiSoftProtection(Ptes[i]), Frames[i]));
        MiPfnShareDecrement(&System->Pfn, Frames[i], FALSE);
    }
}

static
NTSTATUS
MiFaultWorker(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _In_ MI_FAULT_ACCESS Access,
    _In_ BOOLEAN UserMode,
    _In_ BOOLEAN AllowExecutableWrite,
    _In_ BOOLEAN ConsumeGuard,
    _Out_opt_ PMI_FAULT_TRACE Trace)
{
    PMI_SYSTEM System = Space->System;
    ULONG64 PageVa = VirtualAddress & ~((ULONG64)PAGE_SIZE - 1);
    NTSTATUS Status;
    ULONG TableFrame;
    ULONG Protection;
    ULONG Frame;
    PMI_PTE Slot;
    PMI_VAD Vad;
    MI_PTE Pte;
    MI_PTE RawPte;
    ULONG64 SlotAddress;
    ULONG Attempts = 0;
    ULONG PageIns = 0;
    KIRQL OldIrql;
    BOOLEAN ManagedWrite;
    BOOLEAN WasValid = FALSE;
    BOOLEAN InPage;

    if (Trace)
        RtlZeroMemory(Trace, sizeof(*Trace));

    if (VirtualAddress < Space->LowestVa || VirtualAddress > Space->HighestVa ||
        MiArchIsSelfMapAddress(VirtualAddress))
    {
        return STATUS_ACCESS_VIOLATION;
    }

    MI_ATOMIC_ADD64(&Space->Faults, 1);

RetryAddress:
    MI_RW_ACQUIRE_SHARED(&Space->Lock);
    Vad = MiVadLocate(Space, PageVa);
    if (Vad == NULL)
    {
        MI_RW_RELEASE_SHARED(&Space->Lock);
        return STATUS_ACCESS_VIOLATION;
    }

    ManagedWrite = (BOOLEAN)(Access == MiFaultWrite && UserMode &&
                             Space->TrackExecutableWrites && !Vad->EcCode);

    if (!MI_ATOMIC_READ32(&Vad->PteTouched))
        MI_ATOMIC_CAS32(&Vad->PteTouched, TRUE, FALSE);

    if (MiCloneLookup(Space, PageVa) != NULL)
    {
        MI_RW_RELEASE_SHARED(&Space->Lock);
        Status = MiCloneFault(Space, PageVa, Access, ConsumeGuard);
        if (Status == STATUS_PENDING_COPY)
            goto RetryAddress;
        return Status;
    }

    Slot = Vad->Type == MiVadLarge
        ? MiPtLookupLevel(Space, PageVa, System->Arch->LargePageLevel, &TableFrame)
        : MiPtLookup(Space, PageVa, &TableFrame);
    if (Slot == NULL)
    {
        if (MI_VAD_IS_DIRECT(Vad) || (Vad->Type == MiVadPrivate && !Vad->MemCommit))
        {
            MI_RW_RELEASE_SHARED(&Space->Lock);
            return STATUS_ACCESS_VIOLATION;
        }

        Protection = (Vad->Type == MiVadPrivate) ? Vad->Protection
                                                   : MiViewPageProtection(Space, Vad, PageVa, 0);
        Status = MiCheckSoftAccess(Protection, Access);
        if (!NT_SUCCESS(Status) && (Protection & MI_PROT_NOACCESS) != MI_PROT_GUARD)
        {
            MI_RW_RELEASE_SHARED(&Space->Lock);
            return Status;
        }

        Slot = MiPtEnsure(Space, PageVa, &TableFrame);
        if (Slot == NULL)
        {
            MI_RW_RELEASE_SHARED(&Space->Lock);
            Status = STATUS_NO_MEMORY;
            goto Failed;
        }
    }

    OldIrql = MiPfnLock(&System->Pfn, TableFrame);

RetryPage:
    RawPte = Pte = MiArchPteRead(Slot);

    if (MiArchPteIsValid(Pte))
    {
        WasValid = TRUE;
        if (!MiArchPteIsLeafDescriptor(Pte) &&
            !(Vad->Type == MiVadLarge && MiArchPteIsBlock(Pte, System->Arch->LargePageLevel)))
        {
            Status = STATUS_ACCESS_VIOLATION;
            goto Complete;
        }

        Status = MiResolveValidFault(Space, PageVa, Slot, Pte, Access, UserMode,
                                     ManagedWrite, AllowExecutableWrite);
        if (Status == STATUS_PENDING_COPY)
        {
            WasValid = FALSE;
            Status = MiCopyOnWrite(Space, Vad, PageVa, Slot, TableFrame, Pte);
            if (Trace && NT_SUCCESS(Status))
                Trace->CopyOnWrite = TRUE;
        }
        goto Complete;
    }

    if (MI_VAD_IS_DIRECT(Vad))
    {
        Status = STATUS_ACCESS_VIOLATION;
        goto Complete;
    }

    if (Vad->Type != MiVadPrivate && (Pte == 0 || MiSoftKind(Pte) == MiSoftPrototype))
    {
        ULONG64 Page;
        PMI_SEGMENT Segment = MiViewBackingPage(Vad, PageVa, &Page);

        Status = MiResolvePrototypeFault(Space, Vad, PageVa, Slot, TableFrame, Access, ConsumeGuard);
        if (Status != STATUS_PENDING_PAGE_IN)
            goto Complete;

        MiSegmentReference(Segment);
        MiPfnUnlock(&System->Pfn, TableFrame, OldIrql);
        MI_RW_RELEASE_SHARED(&Space->Lock);

        Status = MiSegmentFaultInEx(Segment, Page, MI_FAULT_READ_AHEAD(), &InPage, Trace);
        MiSegmentDereference(Segment);
        if (!NT_SUCCESS(Status))
            goto Failed;
        if (InPage)
            MI_ATOMIC_ADD64(&Space->HardFaults, 1);
        if (++PageIns >= MI_FAULT_PAGE_IN_ATTEMPTS)
            return STATUS_NO_MEMORY;
        goto RetryAddress;
    }

    if (Pte == 0)
    {
        if (!Vad->MemCommit)
        {
            Status = STATUS_ACCESS_VIOLATION;
            goto Complete;
        }
        Pte = MiSoftMake(MiSoftDemandZero, Vad->Protection, 0);
    }

    if (MiSoftKind(Pte) == MiSoftDecommitted)
    {
        Status = STATUS_ACCESS_VIOLATION;
        goto Complete;
    }

    Protection = MiSoftProtection(Pte);
    if ((Protection & MI_PROT_NOACCESS) == MI_PROT_GUARD)
    {
        MI_PTE Cleared = MiSoftWithProtection(Pte, Protection & ~MI_PROT_GUARD);

        if (!ConsumeGuard)
        {
            Status = STATUS_GUARD_PAGE_VIOLATION;
            goto Complete;
        }

        if (MiSoftKind(Pte) == MiSoftTransition)
        {
            KIRQL PageIrql;

            Frame = (ULONG)MiSoftValue(Pte);
            PageIrql = MiPfnLock(&System->Pfn, Frame);
            if (MiArchPteRead(Slot) == Pte)
            {
                System->Pfn.Pfn[Frame].OriginalPte =
                    MiSoftWithProtection(System->Pfn.Pfn[Frame].OriginalPte, Protection & ~MI_PROT_GUARD);
                MiArchPteWrite(Slot, Cleared);
            }
            MiPfnUnlock(&System->Pfn, Frame, PageIrql);
        }
        else
        {
            MiPtWrite(Space, PageVa, Slot, TableFrame, Cleared);
        }
        Status = STATUS_GUARD_PAGE_VIOLATION;
        goto Complete;
    }

    Status = MiCheckSoftAccess(Protection, Access);
    if (!NT_SUCCESS(Status))
        goto Complete;

    SlotAddress = MiPtSlotAddress(Slot, TableFrame, PageVa);
    switch (MiSoftKind(Pte))
    {
        case MiSoftDemandZero:
            MiPfnUnlock(&System->Pfn, TableFrame, OldIrql);
            Frame = MiPfnAllocatePage(&System->Pfn, MI_ALLOCATE_ZEROED | (Space->IsSystem ? 0 : MI_ALLOCATE_HIGH));
            OldIrql = MiPfnLock(&System->Pfn, TableFrame);

            if (MiArchPteRead(Slot) != RawPte)
            {
                if (Frame != MI_FRAME_INVALID)
                    MiPfnShareDecrement(&System->Pfn, Frame, TRUE);
                goto RetryPage;
            }
            if (Frame == MI_FRAME_INVALID)
            {
                Status = STATUS_NO_MEMORY;
                break;
            }

            if (MI_PROT_LEAF_CACHE(Protection) != 0)
            {
                Status = MiPfnSetCache(&System->Pfn, Frame, MI_PROT_LEAF_CACHE(Protection));
                if (!NT_SUCCESS(Status))
                {
                    MiPfnShareDecrement(&System->Pfn, Frame, TRUE);
                    break;
                }
            }
            MiPfnInitializePage(&System->Pfn, Frame, SlotAddress, TableFrame,
                                MiSoftMake(MiSoftDemandZero, Protection, 0), 0);
            Status = MiMakePageValid(Space, PageVa, Slot, TableFrame, Frame, Protection,
                                     (BOOLEAN)(Access == MiFaultWrite ||
                                               (MI_PROT_IS_WRITABLE(Protection) && !MI_PROT_IS_EXECUTE(Protection) &&
                                                Vad->WriteWatchBits == NULL)));
            MI_ATOMIC_ADD64(&Space->DemandZeroFaults, 1);
            if (Trace)
                Trace->Kind = MiSoftDemandZero;
            MI_COUNT_EVENT(MmDemandZeroCount, 1);
            MI_ATOMIC_ADD64(&Space->PrivatePages, 1);
            break;

        case MiSoftTransition:
            Frame = (ULONG)MiSoftValue(Pte);
            if (!MiPfnReactivate(&System->Pfn, Frame, SlotAddress))
            {
                if (++Attempts < 8)
                    goto RetryPage;
                Status = STATUS_IN_PAGE_ERROR;
                break;
            }

            MI_ASSERT(System->Pfn.Pfn[Frame].PteFrame == TableFrame);
            Status = MiMakePageValid(Space, PageVa, Slot, TableFrame, Frame, Protection,
                                     (BOOLEAN)(Access == MiFaultWrite ||
                                               ((MI_PFN_FLAGS(&System->Pfn.Pfn[Frame]) & MI_PFN_FLAG_MODIFIED) &&
                                                Vad->WriteWatchBits == NULL &&
                                                !MiResetTestPageLocked(Space, PageVa))));
            MI_ATOMIC_ADD64(&Space->TransitionFaults, 1);
            if (Trace)
                Trace->Kind = MiSoftTransition;
            MI_COUNT_EVENT(MmTransitionCount, 1);
            break;

        case MiSoftPageFile:
        {
            PMI_PAGEFILE PageFile = MiSystemGetPageFile(System);
            ULONG Frames[MI_PAGEFILE_CLUSTER_PAGES];
            MI_PTE Ptes[MI_PAGEFILE_CLUSTER_PAGES];
            ULONG Cluster = 1;
            LONG64 Generation;
            PVOID Mapping;

            if (PageFile == NULL)
            {
                Status = STATUS_IN_PAGE_ERROR;
                break;
            }

            MiPfnUnlock(&System->Pfn, TableFrame, OldIrql);
            Frame = MiPfnAllocatePage(&System->Pfn, Space->IsSystem ? 0 : MI_ALLOCATE_HIGH);
            OldIrql = MiPfnLock(&System->Pfn, TableFrame);
            if (MiArchPteRead(Slot) != Pte)
            {
                if (Frame != MI_FRAME_INVALID)
                    MiPfnShareDecrement(&System->Pfn, Frame, TRUE);
                goto RetryPage;
            }
            if (Frame == MI_FRAME_INVALID)
            {
                Status = STATUS_NO_MEMORY;
                break;
            }

            Generation = MI_ATOMIC_READ64(&Space->PageFileGeneration);
            if (PageFile->Ops.ReadFrames != NULL)
                Cluster = MiPageFileGatherCluster(Space, Vad, PageVa, TableFrame, Pte, Ptes);
            MiPfnUnlock(&System->Pfn, TableFrame, OldIrql);
            MI_RW_RELEASE_SHARED(&Space->Lock);

            Frames[0] = Frame;
            for (ULONG i = 1; i < Cluster; i++)
            {
                Frames[i] = MiPfnAllocatePage(&System->Pfn, MI_ALLOCATE_HIGH);
                if (Frames[i] == MI_FRAME_INVALID)
                {
                    Cluster = i;
                    break;
                }
            }

            if (Cluster > 1)
            {
                Status = PageFile->Ops.ReadFrames(PageFile->Context, MiSoftValue(Pte), Frames, Cluster);
                if (!NT_SUCCESS(Status))
                {
                    MiPageFileFreeCluster(System, Frames, Cluster);
                    Cluster = 1;
                }
            }
            if (Cluster == 1)
            {
                Mapping = MiPfnMapFrame(&System->Pfn, Frame);
                Status = PageFile->Ops.Read(PageFile->Context, MiSoftValue(Pte), Mapping);
                MiPfnUnmapFrame(&System->Pfn, Mapping);
            }
            if (!NT_SUCCESS(Status))
            {
                MI_ASSERT(Cluster == 1);
                MiPfnShareDecrement(&System->Pfn, Frame, TRUE);
                if (Status == STATUS_INSUFFICIENT_RESOURCES || Status == STATUS_NO_MEMORY)
                    return STATUS_NO_MEMORY;
                return STATUS_IN_PAGE_ERROR;
            }

            MI_ATOMIC_ADD64(&PageFile->PagesRead, Cluster);
            if (Trace)
            {
                Trace->Kind = MiSoftPageFile;
                Trace->Bytes = Cluster * PAGE_SIZE;
                Trace->Offset = MiSoftValue(Pte) << PAGE_SHIFT;
                Trace->File = MiKmPagingFile(PageFile);
            }
            MI_COUNT_EVENT(MmPageReadCount, Cluster);
            MI_COUNT_EVENT(MmPageReadIoCount, 1);

            if (MI_PROT_LEAF_CACHE(Protection) != 0)
            {
                Status = MiPfnSetCache(&System->Pfn, Frame, MI_PROT_LEAF_CACHE(Protection));
                if (!NT_SUCCESS(Status))
                {
                    MiPageFileFreeCluster(System, Frames, Cluster);
                    MiPfnShareDecrement(&System->Pfn, Frame, TRUE);
                    return Status;
                }
            }

            MI_RW_ACQUIRE_SHARED(&Space->Lock);
            Vad = MiVadLocate(Space, PageVa);
            Slot = MiPtLookup(Space, PageVa, &TableFrame);
            if (Vad == NULL || Slot == NULL)
            {
                MiPageFileFreeCluster(System, Frames, Cluster);
                MiPfnShareDecrement(&System->Pfn, Frame, TRUE);
                MI_RW_RELEASE_SHARED(&Space->Lock);
                if (Vad == NULL)
                    return STATUS_ACCESS_VIOLATION;
                if (++PageIns >= MI_FAULT_PAGE_IN_ATTEMPTS)
                    return STATUS_NO_MEMORY;
                goto RetryAddress;
            }

            OldIrql = MiPfnLock(&System->Pfn, TableFrame);
            if (Generation != MI_ATOMIC_READ64(&Space->PageFileGeneration) || MiArchPteRead(Slot) != Pte)
            {
                MiPageFileFreeCluster(System, Frames, Cluster);
                MiPfnShareDecrement(&System->Pfn, Frame, TRUE);
                MiPfnUnlock(&System->Pfn, TableFrame, OldIrql);
                MI_RW_RELEASE_SHARED(&Space->Lock);
                if (++PageIns >= MI_FAULT_PAGE_IN_ATTEMPTS)
                    return STATUS_NO_MEMORY;
                goto RetryAddress;
            }

            SlotAddress = MiPtSlotAddress(Slot, TableFrame, PageVa);
            MI_ATOMIC_ADD64(&Space->PageFileGeneration, 1);
            MiPfnInitializePage(&System->Pfn, Frame, SlotAddress, TableFrame, Pte, 0);
            Status = MiMakePageValid(Space, PageVa, Slot, TableFrame, Frame, Protection,
                                     (BOOLEAN)(Access == MiFaultWrite));
            if (Access == MiFaultWrite)
            {
                MiPageFileReleaseSlot(PageFile, MiSoftValue(Pte));
                System->Pfn.Pfn[Frame].OriginalPte = MiSoftMake(MiSoftDemandZero, Protection, 0);
            }
            MiPageFileInstallCluster(Space, PageVa, TableFrame, Frames, Ptes, Cluster);
            MI_ATOMIC_ADD64(&Space->PageFileFaults, 1);
            MI_ATOMIC_ADD64(&Space->HardFaults, 1);
            break;
        }

        default:
            Status = STATUS_ACCESS_VIOLATION;
            break;
    }

Complete:
    if (NT_SUCCESS(Status) && ManagedWrite && !AllowExecutableWrite && !WasValid)
    {
        Pte = MiArchPteRead(Slot);
        if (MiArchPteIsLeafDescriptor(Pte) && MiArchPteIsWritable(Pte) &&
            MiArchPteIsExecutable(Pte, TRUE))
        {
            if (MiArchPteIsDirty(Pte))
            {
                MiArchPteWrite(Slot, MiArchPteSetDirty(Pte, FALSE));
                MiArchTlbInvalidate(PageVa, 1, TRUE);
            }
            Status = STATUS_EXECUTABLE_MEMORY_WRITE;
        }
    }
    MiPfnUnlock(&System->Pfn, TableFrame, OldIrql);
    MI_RW_RELEASE_SHARED(&Space->Lock);
    if (NT_SUCCESS(Status) || Status == STATUS_GUARD_PAGE_VIOLATION ||
        Status == STATUS_EXECUTABLE_MEMORY_WRITE)
        return Status;

Failed:
    MI_RW_ACQUIRE_EXCLUSIVE(&Space->Lock);
    MiPtPruneEmpty(Space, PageVa);
    MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
    return Status;
}

static
PMI_VAD
MiFindUntouchedRun(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 Start,
    _In_ ULONG Pages)
{
    PMI_VAD Vad = MiVadLocate(Space, Start);
    ULONG TableFrame;
    PMI_PTE Slot;
    ULONG i;

    if (Vad == NULL || Vad->Type != MiVadPrivate || !Vad->MemCommit || Vad->WriteWatchBits != NULL ||
        Vad->Node.EndingVpn < (Start >> PAGE_SHIFT) + Pages - 1)
    {
        return NULL;
    }
    if (!MI_PROT_IS_WRITABLE(Vad->Protection) || MI_PROT_IS_EXECUTE(Vad->Protection) ||
        MI_PROT_IS_COPY(Vad->Protection) || MI_PROT_IS_GUARD(Vad->Protection) || MI_PROT_LEAF_CACHE(Vad->Protection) != 0)
    {
        return NULL;
    }

    for (i = 0; i < Pages; i++)
    {
        ULONG64 Va = Start + ((ULONG64)i << PAGE_SHIFT);

        if (MiCloneLookup(Space, Va) != NULL)
            return NULL;
        Slot = MiPtLookup(Space, Va, &TableFrame);
        if (Slot != NULL && MiArchPteRead(Slot) != 0)
            return NULL;
    }
    return Vad;
}

NTSTATUS
MiPopulateContiguous(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 Start,
    _In_ ULONG Pages)
{
    PMI_PFN_DATABASE Db = &Space->System->Pfn;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG TableFrame;
    ULONG First;
    ULONG Done = 0;
    KIRQL OldIrql;
    PMI_PTE Slot;
    PMI_VAD Vad;
    ULONG i;

    MI_ASSERT((Start & (PAGE_SIZE - 1)) == 0);
    MI_ASSERT(Pages != 0 && (Pages & (Pages - 1)) == 0);

    if (Space->IsSystem || Start < Space->LowestVa || Start > Space->HighestVa ||
        ((ULONG64)Pages << PAGE_SHIFT) - 1 > Space->HighestVa - Start)
    {
        return STATUS_INVALID_PARAMETER;
    }

    MI_RW_ACQUIRE_SHARED(&Space->Lock);
    Vad = MiFindUntouchedRun(Space, Start, Pages);
    MI_RW_RELEASE_SHARED(&Space->Lock);
    if (Vad == NULL)
        return STATUS_NOT_SUPPORTED;

    First = MiPfnAllocateContiguous(Db, Pages, 0, Db->FrameCount - 1, Pages);
    if (First == MI_FRAME_INVALID)
        return STATUS_INSUFFICIENT_RESOURCES;
    MI_ASSERT(First % Pages == 0);
    for (i = 0; i < Pages; i++)
    {
        PVOID Mapping = MiPfnMapFrame(Db, First + i);

        RtlZeroMemory(Mapping, PAGE_SIZE);
        MiPfnUnmapFrame(Db, Mapping);
    }

    MI_RW_ACQUIRE_EXCLUSIVE(&Space->Lock);
    Vad = MiFindUntouchedRun(Space, Start, Pages);
    if (Vad == NULL)
        Status = STATUS_NOT_SUPPORTED;
    else if (!MI_ATOMIC_READ32(&Vad->PteTouched))
        MI_ATOMIC_CAS32(&Vad->PteTouched, TRUE, FALSE);

    while (NT_SUCCESS(Status) && Done < Pages)
    {
        ULONG64 Va = Start + ((ULONG64)Done << PAGE_SHIFT);

        Slot = MiPtEnsure(Space, Va, &TableFrame);
        if (Slot == NULL)
        {
            Status = STATUS_NO_MEMORY;
            break;
        }
        OldIrql = MiPfnLock(Db, TableFrame);
        MI_ASSERT(MiArchPteRead(Slot) == 0);
        MiPfnInitializePage(Db, First + Done, MiPtSlotAddress(Slot, TableFrame, Va), TableFrame,
                            MiSoftMake(MiSoftDemandZero, Vad->Protection, 0), 0);
        Status = MiMakePageValid(Space, Va, Slot, TableFrame, First + Done, Vad->Protection, TRUE);
        MiPfnUnlock(Db, TableFrame, OldIrql);
        MI_ASSERT(NT_SUCCESS(Status));
        MI_ATOMIC_ADD64(&Space->DemandZeroFaults, 1);
        MI_COUNT_EVENT(MmDemandZeroCount, 1);
        MI_ATOMIC_ADD64(&Space->PrivatePages, 1);
        Done++;
    }
    MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);

    for (i = Done; i < Pages; i++)
        MiPfnShareDecrement(Db, First + i, TRUE);
    return Status;
}

NTSTATUS
MiTraceFault(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _In_ MI_FAULT_ACCESS Access,
    _In_ BOOLEAN UserMode,
    _In_ BOOLEAN AllowExecutableWrite,
    _Out_opt_ PMI_FAULT_TRACE Trace)
{
    NTSTATUS Status = MiFaultWorker(Space, VirtualAddress, Access, UserMode, AllowExecutableWrite, TRUE, Trace);

    if (NT_SUCCESS(Status) && Access == MiFaultWrite && Space->HasWriteWatch)
        MiWriteWatchNoteWrite(Space, VirtualAddress);

    return Status;
}

NTSTATUS
MiFaultWithWriteAllowance(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _In_ MI_FAULT_ACCESS Access,
    _In_ BOOLEAN UserMode,
    _In_ BOOLEAN AllowExecutableWrite)
{
    return MiTraceFault(Space, VirtualAddress, Access, UserMode, AllowExecutableWrite, NULL);
}

NTSTATUS
MiFault(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _In_ MI_FAULT_ACCESS Access,
    _In_ BOOLEAN UserMode)
{
    return MiFaultWithWriteAllowance(Space, VirtualAddress, Access, UserMode, FALSE);
}

NTSTATUS
MiFaultForCopy(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _In_ BOOLEAN UserMode,
    _In_ BOOLEAN WriteAccess,
    _Out_opt_ PMI_FAULT_TRACE Trace)
{
    NTSTATUS Status = MiFaultWorker(Space, VirtualAddress, WriteAccess ? MiFaultWrite : MiFaultRead,
                                    UserMode, TRUE, FALSE, Trace);

    if (NT_SUCCESS(Status) && WriteAccess && Space->HasWriteWatch)
        MiWriteWatchNoteWrite(Space, VirtualAddress);

    return Status;
}

NTSTATUS
MiGrantUserExecute(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress)
{
    PMI_SYSTEM System = Space->System;
    ULONG64 PageVa = VirtualAddress & ~((ULONG64)PAGE_SIZE - 1);
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG TableFrame;
    PMI_PTE Slot;
    PMI_VAD Vad;
    MI_PTE Pte;
    MI_PTE Granted;
    KIRQL OldIrql;

    MI_RW_ACQUIRE_SHARED(&Space->Lock);
    Vad = MiVadLocate(Space, PageVa);
    if (Vad == NULL || Vad->Type == MiVadLarge || !Space->ExecuteData)
    {
        MI_RW_RELEASE_SHARED(&Space->Lock);
        return STATUS_ACCESS_VIOLATION;
    }

    Slot = MiPtLookup(Space, PageVa, &TableFrame);
    if (Slot != NULL)
    {
        OldIrql = MiPfnLock(&System->Pfn, TableFrame);
        Pte = MiArchPteRead(Slot);
        if (MiArchPteIsValid(Pte) && MiArchPteIsUser(Pte))
        {
            Granted = MiArchPteGrantUserExecute(Pte);
            if (Granted == 0)
            {
                Status = STATUS_ACCESS_VIOLATION;
            }
            else if (Granted != Pte && MiArchPteCompareExchange(Slot, Pte, Granted))
            {
                MiArchTlbInvalidate(PageVa, 1, FALSE);
            }
        }
        MiPfnUnlock(&System->Pfn, TableFrame, OldIrql);
    }

    MI_RW_RELEASE_SHARED(&Space->Lock);
    return Status;
}
