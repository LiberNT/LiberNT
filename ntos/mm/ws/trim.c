/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/ws/trim.c
 * PURPOSE:     Working-set trimming and page reclamation
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <mm/include/mm.h>

typedef struct _MI_AGED_RANGE
{
    ULONG64 Start;
    ULONG64 End;
} MI_AGED_RANGE, *PMI_AGED_RANGE;

static
BOOLEAN
MiTrimPage(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ PMI_VAD Vad,
    _In_ ULONG64 VirtualAddress,
    _Inout_ PMI_PTE Slot,
    _In_ ULONG TableFrame,
    _Inout_opt_ PMI_AGED_RANGE Aged)
{
    PMI_SYSTEM System = Space->System;
    MI_PTE Pte = MiArchPteRead(Slot);
    PMI_PFN Entry;
    ULONG Frame;
    ULONG Protection;
    KIRQL OldIrql;

    if (!MiArchPteIsValid(Pte))
        return FALSE;

    MI_ASSERT(!MI_VAD_IS_DIRECT(Vad));
    MI_ASSERT(MiPfnTracked(&System->Pfn, MiArchPteFrame(Pte)));
    Frame = (ULONG)MiArchPteFrame(Pte);
    if (!MiPfnTracked(&System->Pfn, Frame))
        return FALSE;
    Entry = &System->Pfn.Pfn[Frame];

    if (MI_PFN_FLAGS(Entry) & MI_PFN_FLAG_PAGE_TABLE)
        return FALSE;

    if (Aged != NULL && MiArchPteIsAccessed(Pte))
    {
        while (!MiArchPteCompareExchange(Slot, Pte, MiArchPteSetAccessed(Pte, FALSE)))
        {
            Pte = MiArchPteRead(Slot);
            MI_ASSERT(MiArchPteIsValid(Pte) && MiArchPteFrame(Pte) == Frame);
        }
        if (VirtualAddress < Aged->Start)
            Aged->Start = VirtualAddress;
        if (VirtualAddress + PAGE_SIZE > Aged->End)
            Aged->End = VirtualAddress + PAGE_SIZE;
        MI_ASSERT(Aged->Start < Aged->End);
        return FALSE;
    }

    if (MI_PFN_FLAGS(Entry) & MI_PFN_FLAG_PROTOTYPE)
        return MiTrimPrototypePage(Space, Vad, VirtualAddress, Slot, TableFrame);

    UNREFERENCED_PARAMETER(TableFrame);
    OldIrql = MiPfnLock(&System->Pfn, Frame);
    Protection = MiSoftProtection(Entry->OriginalPte);
    MiPfnUnlock(&System->Pfn, Frame, OldIrql);

    for (;;)
    {
        MI_PTE Transition = MiSoftMake(MiSoftTransition, Protection, Frame);

        MI_ASSERT(MiArchPteIsValid(Pte) && MiArchPteFrame(Pte) == Frame);
        if (MiArchPteCompareExchange(Slot, Pte, Transition))
            break;

        Pte = MiArchPteRead(Slot);
    }

    MiArchTlbInvalidate(VirtualAddress, 1, TRUE);

    if (MiArchPteIsDirty(Pte))
    {
        MiPfnSetModified(&System->Pfn, Frame);
        MiWriteWatchNoteWriteLocked(Space, VirtualAddress);
    }

    MiPfnShareDecrement(&System->Pfn, Frame, FALSE);
    MI_ATOMIC_ADD64(&Space->ResidentPages, -1);
    MI_ATOMIC_ADD64(&Space->ResidentPrivatePages, -1);
    MI_ASSERT(MI_ATOMIC_READ64(&Space->ResidentPrivatePages) >= 0);
    return TRUE;
}

ULONG
MiTrimAddressSpace(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG PageTarget,
    _In_ BOOLEAN Aggressive)
{
    MI_AGED_RANGE Aged = {~0ULL, 0};
    ULONG Trimmed = 0;
    ULONG64 Origin;
    ULONG Pass;

    MI_RW_ACQUIRE_EXCLUSIVE(&Space->Lock);
    MiPtFlushEmpty(Space);
    Origin = Space->TrimCursor;

    for (Pass = 0; Pass < 2 && Trimmed < PageTarget; Pass++)
    {
        ULONG64 Limit = (Pass == 0) ? ~0ULL : Origin;
        PMI_VAD_NODE Node;

        for (Node = MiVadFirst(&Space->VadRoot); Node != NULL && Trimmed < PageTarget; Node = MiVadNext(Node))
        {
            PMI_VAD Vad = CONTAINING_RECORD(Node, MI_VAD, Node);
            ULONG64 Va = Node->StartingVpn << PAGE_SHIFT;
            ULONG64 End = (Node->EndingVpn + 1) << PAGE_SHIFT;

            if (End <= Space->TrimCursor || MI_VAD_IS_DIRECT(Vad))
                continue;

            if (Va >= Limit)
                break;

            if (Va < Space->TrimCursor)
                Va = Space->TrimCursor;

            if (End > Limit)
                End = Limit;

            while (Va < End && Trimmed < PageTarget)
            {
                ULONG TableFrame;
                PMI_PTE Slot;
                ULONG64 Next;

                if (Space->LockRangeCount != 0 && MiLockRangeLocked(Space, Va, &Next))
                {
                    Va = (Next < End) ? Next : End;
                    continue;
                }

                Slot = MiPtLookup(Space, Va, &TableFrame);
                if (Slot == NULL)
                {
                    Va = MiPtNextTableBoundary(Space, Va);
                    continue;
                }

                if (MiTrimPage(Space, Vad, Va, Slot, TableFrame, Aggressive ? NULL : &Aged))
                    Trimmed++;

                Va += PAGE_SIZE;
            }

            Space->TrimCursor = (Va < End) ? Va : End;
        }

        if (Trimmed < PageTarget)
        {
            if (Pass == 0)
                Space->TrimCursor = 0;
            else
                Space->TrimCursor = Origin;
        }
    }

    if (Aged.End != 0)
        MiArchTlbInvalidate(Aged.Start, (Aged.End - Aged.Start) >> PAGE_SHIFT, TRUE);

    MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
    return Trimmed;
}

ULONG
MiTrimRange(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 Start,
    _In_ ULONG64 End)
{
    ULONG Trimmed = 0;
    PMI_VAD_NODE Node;

    MI_RW_ACQUIRE_EXCLUSIVE(&Space->Lock);
    MiPtFlushEmpty(Space);

    for (Node = MiVadFirst(&Space->VadRoot); Node != NULL; Node = MiVadNext(Node))
    {
        PMI_VAD Vad = CONTAINING_RECORD(Node, MI_VAD, Node);
        ULONG64 Va = Node->StartingVpn << PAGE_SHIFT;
        ULONG64 VadEnd = (Node->EndingVpn + 1) << PAGE_SHIFT;

        if (VadEnd <= Start)
            continue;
        if (Va >= End)
            break;
        if (Va < Start)
            Va = Start;

        if (VadEnd > End)
            VadEnd = End;

        if (MI_VAD_IS_DIRECT(Vad))
            continue;

        while (Va < VadEnd)
        {
            ULONG TableFrame;
            PMI_PTE Slot;
            ULONG64 Next;

            if (Space->LockRangeCount != 0 && MiLockRangeLocked(Space, Va, &Next))
            {
                Va = (Next < VadEnd) ? Next : VadEnd;
                continue;
            }

            Slot = MiPtLookup(Space, Va, &TableFrame);
            if (Slot == NULL)
            {
                Va = MiPtNextTableBoundary(Space, Va);
                continue;
            }

            if (MiTrimPage(Space, Vad, Va, Slot, TableFrame, NULL))
                Trimmed++;

            Va += PAGE_SIZE;
        }
    }

    MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
    return Trimmed;
}

static
VOID
MiReleaseViewRange(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ PMI_VAD Vad,
    _In_ ULONG64 Start,
    _In_ ULONG64 End)
{
    ULONG64 Va = Start;

    MI_ASSERT(Start < End);
    MI_ASSERT((Start >> PAGE_SHIFT) >= Vad->Node.StartingVpn);
    MI_ASSERT(((End - 1) >> PAGE_SHIFT) <= Vad->Node.EndingVpn);
    MI_ASSERT(((Start | End) & (PAGE_SIZE - 1)) == 0);
    while (Va < End)
    {
        ULONG TableFrame;
        PMI_PTE Slot;
        ULONG64 Next;
        MI_PTE Pte;

        if (Space->LockRangeCount != 0 && MiLockRangeLocked(Space, Va, &Next))
        {
            Va = (Next < End) ? Next : End;
            continue;
        }

        Slot = MiPtLookup(Space, Va, &TableFrame);
        if (Slot == NULL)
        {
            Va = MiPtNextTableBoundary(Space, Va);
            continue;
        }

        Pte = MiArchPteRead(Slot);
        if (MiArchPteIsValid(Pte) && MiPfnTracked(&Space->System->Pfn, MiArchPteFrame(Pte)) &&
            (MI_PFN_FLAGS(&Space->System->Pfn.Pfn[MiArchPteFrame(Pte)]) & MI_PFN_FLAG_PROTOTYPE))
        {
            MiTrimPage(Space, Vad, Va, Slot, TableFrame, NULL);
        }
        Va += PAGE_SIZE;
    }
}

static
LONG
MiVisitSegmentViewsLocked(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG64 End,
    _In_ BOOLEAN Search,
    _In_ BOOLEAN Release)
{
    PMI_VAD_NODE Node;
    LONG Views = 0;

    for (Node = MiVadFirst(&Space->VadRoot); Node != NULL; Node = MiVadNext(Node))
    {
        PMI_VAD Vad = CONTAINING_RECORD(Node, MI_VAD, Node);
        ULONG64 Base = Node->StartingVpn << PAGE_SHIFT;
        ULONG64 ViewStart;
        ULONG64 ViewEnd;
        ULONG64 Start;

        if (Vad->Segment != Segment || Vad->CacheView)
            continue;

        Views++;
        if (Search)
            break;
        if (Release ? MI_VAD_IS_DIRECT(Vad) : !MiViewWritesFile(Vad))
            continue;

        ViewStart = Vad->SegmentPageOffset << PAGE_SHIFT;
        ViewEnd = ViewStart + ((Node->EndingVpn + 1 - Node->StartingVpn) << PAGE_SHIFT);
        MI_ASSERT(ViewStart < ViewEnd);
        Start = (ViewStart > Offset) ? ViewStart : Offset;
        if (ViewEnd > End)
            ViewEnd = End;
        if (Start >= ViewEnd)
            continue;

        ViewEnd = Base + (ViewEnd - ViewStart);
        Start = Base + (Start - ViewStart);
        if (Release)
            MiReleaseViewRange(Space, Vad, Start, ViewEnd);
        else
            MiCollectRangeModifiedLocked(Space, Start, ViewEnd - Start);
    }

    return Views;
}

LONG
MiVisitSegmentViews(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG64 Length,
    _In_ BOOLEAN Release)
{
    ULONG64 End = (Length == 0) ? ~(ULONG64)(PAGE_SIZE - 1) : Offset + Length;
    LONG Views;

    MI_ASSERT(Segment->Kind == MiSegmentDataFile);
    MI_ASSERT(Length == 0 || Offset + Length > Offset);
    MI_RW_ACQUIRE_SHARED(&Space->Lock);
    Views = MiVisitSegmentViewsLocked(Space, Segment, 0, 0, TRUE, FALSE);
    MI_RW_RELEASE_SHARED(&Space->Lock);
    if (Views == 0)
        return 0;

    MI_RW_ACQUIRE_EXCLUSIVE(&Space->Lock);
    if (Release)
        MiPtFlushEmpty(Space);
    Views = MiVisitSegmentViewsLocked(Space, Segment, Offset & ~(ULONG64)(PAGE_SIZE - 1),
                                      (End + PAGE_SIZE - 1) & ~(ULONG64)(PAGE_SIZE - 1), FALSE, Release);
    MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
    return Views;
}

#if DBG || defined(MM_HOST_TEST)
static
VOID
MiAssertLockRangeState(_In_ PMI_ADDRESS_SPACE Space)
{
    ULONG64 Pages = 0;
    ULONG Index;

    MI_ASSERT(Space->LockRangeCount <= Space->LockRangeCapacity);
    MI_ASSERT((Space->LockRanges == NULL) == (Space->LockRangeCapacity == 0));
    for (Index = 0; Index < Space->LockRangeCount; Index++)
    {
        PMI_LOCK_RANGE Range = &Space->LockRanges[Index];

        MI_ASSERT(Range->Start < Range->End);
        MI_ASSERT(((Range->Start | Range->End) & (PAGE_SIZE - 1)) == 0);
        MI_ASSERT(Index == 0 || Space->LockRanges[Index - 1].End < Range->Start);
        Pages += (Range->End - Range->Start) >> PAGE_SHIFT;
    }
    MI_ASSERT(Pages == Space->LockedPages);
}
#else
#define MiAssertLockRangeState(Space) ((VOID)0)
#endif

static
ULONG
MiLockRangeSearch(
    _In_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress)
{
    ULONG Low = 0;
    ULONG High = Space->LockRangeCount;

    MI_ASSERT(Space->LockRangeCount <= Space->LockRangeCapacity);
    MI_ASSERT(Space->LockRangeCount == 0 || Space->LockRanges != NULL);
    while (Low < High)
    {
        ULONG Middle = Low + (High - Low) / 2;

        MI_ASSERT(Space->LockRanges[Middle].Start < Space->LockRanges[Middle].End);
        MI_ASSERT(Middle == 0 || Space->LockRanges[Middle - 1].End < Space->LockRanges[Middle].Start);
        MI_ASSERT(Middle + 1 == Space->LockRangeCount ||
                  Space->LockRanges[Middle].End < Space->LockRanges[Middle + 1].Start);
        if (Space->LockRanges[Middle].End <= VirtualAddress)
            Low = Middle + 1;
        else
            High = Middle;
    }

    return Low;
}

BOOLEAN
MiLockRangeLocked(
    _In_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _Out_ PULONG64 Next)
{
    ULONG Index = MiLockRangeSearch(Space, VirtualAddress);

    ASSERT(Space != NULL);

    if (Index == Space->LockRangeCount)
    {
        *Next = ~0ULL;
        return FALSE;
    }

    if (Space->LockRanges[Index].Start <= VirtualAddress)
    {
        *Next = Space->LockRanges[Index].End;
        return TRUE;
    }

    *Next = Space->LockRanges[Index].Start;
    return FALSE;
}

ULONG64
MiLockRangePages(
    _In_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 Start,
    _In_ ULONG64 End)
{
    ULONG64 Pages = 0;
    ULONG Index;

    for (Index = MiLockRangeSearch(Space, Start); Index < Space->LockRangeCount; Index++)
    {
        PMI_LOCK_RANGE Range = &Space->LockRanges[Index];
        ULONG64 From;
        ULONG64 To;

        if (Range->Start >= End)
            break;

        From = (Range->Start > Start) ? Range->Start : Start;
        To = (Range->End < End) ? Range->End : End;
        Pages += (To - From) >> PAGE_SHIFT;
    }

    return Pages;
}

static
BOOLEAN
MiLockRangeReserve(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG Count)
{
    PMI_LOCK_RANGE Ranges;
    ULONG Capacity;

    if (Count <= Space->LockRangeCapacity)
        return TRUE;

    Capacity = (Space->LockRangeCapacity != 0) ? Space->LockRangeCapacity * 2 : 8;
    if (Capacity < Count)
        Capacity = Count;

    Ranges = MI_ALLOCATE(Capacity * sizeof(*Ranges));
    if (Ranges == NULL)
        return FALSE;

    if (Space->LockRangeCount != 0)
        RtlCopyMemory(Ranges, Space->LockRanges, Space->LockRangeCount * sizeof(*Ranges));
    if (Space->LockRanges != NULL)
        MI_FREE(Space->LockRanges);

    Space->LockRanges = Ranges;
    Space->LockRangeCapacity = Capacity;
    return TRUE;
}

NTSTATUS
MiLockRangeAdd(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 Start,
    _In_ ULONG64 End)
{
    ULONG64 Pages;
    ULONG First;
    ULONG Last;

    MI_ASSERT(Start < End && ((Start | End) & (PAGE_SIZE - 1)) == 0);
    MiAssertLockRangeState(Space);
    if (!MiLockRangeReserve(Space, Space->LockRangeCount + 2))
        return STATUS_INSUFFICIENT_RESOURCES;

    Pages = ((End - Start) >> PAGE_SHIFT) - MiLockRangePages(Space, Start, End);

    First = MiLockRangeSearch(Space, Start);
    if (First != 0 && Space->LockRanges[First - 1].End == Start)
        First--;

    for (Last = First; Last < Space->LockRangeCount && Space->LockRanges[Last].Start <= End; Last++)
    {
        if (Space->LockRanges[Last].Start < Start)
            Start = Space->LockRanges[Last].Start;
        if (Space->LockRanges[Last].End > End)
            End = Space->LockRanges[Last].End;
    }

    if (Last == First)
    {
        RtlMoveMemory(&Space->LockRanges[First + 1], &Space->LockRanges[First],
                      (Space->LockRangeCount - First) * sizeof(MI_LOCK_RANGE));
        Space->LockRangeCount++;
    }
    else if (Last > First + 1)
    {
        RtlMoveMemory(&Space->LockRanges[First + 1], &Space->LockRanges[Last],
                      (Space->LockRangeCount - Last) * sizeof(MI_LOCK_RANGE));
        Space->LockRangeCount -= Last - First - 1;
    }

    Space->LockRanges[First].Start = Start;
    Space->LockRanges[First].End = End;
    MI_ASSERT(Start < End);
    MI_ASSERT(First == 0 || Space->LockRanges[First - 1].End < Start);
    MI_ASSERT(First + 1 == Space->LockRangeCount || End < Space->LockRanges[First + 1].Start);
    Space->LockedPages += Pages;
    MiAssertLockRangeState(Space);
    return STATUS_SUCCESS;
}

NTSTATUS
MiLockRangeRemove(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 Start,
    _In_ ULONG64 End)
{
    ULONG Index;

    MI_ASSERT(Start <= End && ((Start | End) & (PAGE_SIZE - 1)) == 0);
    MiAssertLockRangeState(Space);
    if (Start == End)
        return STATUS_SUCCESS;
    Index = MiLockRangeSearch(Space, Start);
    if (Index < Space->LockRangeCount && Space->LockRanges[Index].Start < Start &&
        Space->LockRanges[Index].End > End &&
        !MiLockRangeReserve(Space, Space->LockRangeCount + 1))
        return STATUS_INSUFFICIENT_RESOURCES;
    while (Index < Space->LockRangeCount && Space->LockRanges[Index].Start < End)
    {
        PMI_LOCK_RANGE Range = &Space->LockRanges[Index];
        ULONG64 From = (Range->Start > Start) ? Range->Start : Start;
        ULONG64 To = (Range->End < End) ? Range->End : End;

        MI_ASSERT(From < To);
        MI_ASSERT(Space->LockedPages >= ((To - From) >> PAGE_SHIFT));
        Space->LockedPages -= (To - From) >> PAGE_SHIFT;

        if (Range->Start < Start && Range->End > End)
        {
            RtlMoveMemory(&Space->LockRanges[Index + 1], &Space->LockRanges[Index],
                          (Space->LockRangeCount - Index) * sizeof(MI_LOCK_RANGE));
            Space->LockRangeCount++;
            Space->LockRanges[Index].End = Start;
            Space->LockRanges[Index + 1].Start = End;
            MiAssertLockRangeState(Space);
            return STATUS_SUCCESS;
        }

        if (Range->Start < Start)
        {
            Range->End = Start;
            Index++;
            continue;
        }

        if (Range->End > End)
        {
            Range->Start = End;
            MiAssertLockRangeState(Space);
            return STATUS_SUCCESS;
        }

        RtlMoveMemory(&Space->LockRanges[Index], &Space->LockRanges[Index + 1],
                      (Space->LockRangeCount - Index - 1) * sizeof(MI_LOCK_RANGE));
        Space->LockRangeCount--;
    }
    MiAssertLockRangeState(Space);
    return STATUS_SUCCESS;
}

NTSTATUS
MiUnlockVirtualRange(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 Start,
    _In_ ULONG64 End)
{
    NTSTATUS Status;

    MI_ASSERT(Start < End && ((Start | End) & (PAGE_SIZE - 1)) == 0);
    MI_RW_ACQUIRE_EXCLUSIVE(&Space->Lock);
    if (MiLockRangePages(Space, Start, End) == ((End - Start) >> PAGE_SHIFT))
        Status = MiLockRangeRemove(Space, Start, End);
    else
        Status = STATUS_NOT_LOCKED;
    MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);

    if (Status == STATUS_NOT_LOCKED)
        MiTrimRange(Space, Start, End);
    return Status;
}

VOID
MiLockRangeReset(
    _Inout_ PMI_ADDRESS_SPACE Space)
{
    MiAssertLockRangeState(Space);
    if (Space->LockRanges != NULL)
        MI_FREE(Space->LockRanges);

    Space->LockRanges = NULL;
    Space->LockRangeCount = 0;
    Space->LockRangeCapacity = 0;
    Space->LockedPages = 0;
    MiAssertLockRangeState(Space);
}

static
NTSTATUS
MiWritePageFileCluster(
    _Inout_ PMI_SYSTEM System,
    _In_ const ULONG *Frames,
    _In_ const ULONG64 *Slots,
    _In_ const BOOLEAN *Reused,
    _In_ ULONG Count)
{
    PMI_PAGEFILE PageFile = MiSystemGetPageFile(System);
    NTSTATUS Status;
    PVOID Mapping;
    ULONG i;

    MI_ASSERT(PageFile != NULL);
    MI_ASSERT(Count != 0 && Count <= MI_MAX_FILE_WRITE_PAGES);
#if DBG || defined(MM_HOST_TEST)
    for (i = 0; i < Count; i++)
    {
        MI_ASSERT(MiPfnTracked(&System->Pfn, Frames[i]));
        MI_ASSERT(MI_PFN_FLAGS(&System->Pfn.Pfn[Frames[i]]) & MI_PFN_FLAG_IN_FLIGHT);
        MI_ASSERT(Slots[i] != 0);
        MI_ASSERT(i == 0 || Slots[i] == Slots[i - 1] + 1);
    }
#endif
    if (PageFile->Ops.WriteFrames != NULL)
    {
        Status = PageFile->Ops.WriteFrames(PageFile->Context, Slots[0], Frames, Count);
    }
    else
    {
        MI_ASSERT(Count == 1 && PageFile->Ops.Write != NULL);
        Mapping = MiPfnMapFrame(&System->Pfn, Frames[0]);
        Status = PageFile->Ops.Write(PageFile->Context, Slots[0], Mapping);
        MiPfnUnmapFrame(&System->Pfn, Mapping);
    }

    for (i = 0; i < Count; i++)
    {
        if (!NT_SUCCESS(Status))
        {
            if (MiPfnWriteComplete(&System->Pfn, Frames[i], 0, FALSE) || !Reused[i])
                MiPageFileReleaseSlot(PageFile, Slots[i]);
        }
        else if (MiPfnWriteComplete(&System->Pfn, Frames[i],
                                    MiSoftMake(MiSoftPageFile, 0, Slots[i]), TRUE))
        {
            MiPageFileReleaseSlot(PageFile, Slots[i]);
        }
    }

    if (NT_SUCCESS(Status))
    {
        MI_ATOMIC_ADD64(&PageFile->PagesWritten, Count);
        MI_COUNT_EVENT(MmDirtyPagesWriteCount, Count);
        MI_COUNT_EVENT(MmDirtyWriteIoCount, 1);
    }

    return Status;
}

static
ULONG
MiTakeModifiedNeighbor(
    _Inout_ PMI_SYSTEM System,
    _In_ ULONG Frame)
{
    PMI_PFN Entry = &System->Pfn.Pfn[Frame];
    PMI_PFN Table;
    ULONG64 PteAddress;
    ULONG64 Next;
    ULONG TableFrame;
    ULONG Neighbor = MI_FRAME_INVALID;
    PVOID Mapping;
    UCHAR Flags;
    MI_PTE Pte;
    KIRQL OldIrql;

    MI_ASSERT(MI_PFN_FLAGS(Entry) & MI_PFN_FLAG_IN_FLIGHT);
    OldIrql = MiPfnLock(&System->Pfn, Frame);
    PteAddress = Entry->PteAddress;
    TableFrame = Entry->PteFrame;
    Flags = MI_PFN_FLAGS(Entry);
    MiPfnUnlock(&System->Pfn, Frame, OldIrql);

    if (PteAddress == 0 || (Flags & MI_PFN_FLAG_PROTOTYPE))
        return MI_FRAME_INVALID;

    Next = PteAddress + sizeof(MI_PTE);
    if ((Next & (PAGE_SIZE - 1)) == 0 || (Next >> PAGE_SHIFT) != TableFrame || !MiPfnTracked(&System->Pfn, TableFrame))
        return MI_FRAME_INVALID;

    Table = &System->Pfn.Pfn[TableFrame];
    OldIrql = MiPfnLock(&System->Pfn, TableFrame);
    if ((MI_PFN_FLAGS(Table) & (MI_PFN_FLAG_PAGE_TABLE | MI_PFN_FLAG_DELETED)) == MI_PFN_FLAG_PAGE_TABLE &&
        Table->State == MiPageActive && Table->ShareCount != 0)
    {
        Mapping = MiArchMapFrame(TableFrame);
        Pte = MiArchPteRead((PMI_PTE)((PUCHAR)Mapping + (Next & (PAGE_SIZE - 1))));
        MiArchUnmapFrame(Mapping);
        if (!MiArchPteIsValid(Pte) && MiSoftKind(Pte) == MiSoftTransition &&
            (ULONG)MiSoftValue(Pte) != Frame && (ULONG)MiSoftValue(Pte) != TableFrame &&
            MiPfnTakeModifiedFrame(&System->Pfn, (ULONG)MiSoftValue(Pte), Next))
        {
            Neighbor = (ULONG)MiSoftValue(Pte);
        }
    }
    MiPfnUnlock(&System->Pfn, TableFrame, OldIrql);

    return Neighbor;
}

ULONG
MiWriteModifiedFilePages(
    _Inout_ PMI_SYSTEM System,
    _In_ ULONG MaximumPages)
{
    ULONG64 Listed = 0;
    ULONG Written = 0;
    ULONG Attempts;
    ULONG Shard;

    for (Shard = 0; Shard < RTL_NUMBER_OF(System->Pfn.Shard) && Listed < MaximumPages; Shard++)
        Listed += MI_ATOMIC_READ64(&System->Pfn.Shard[Shard].List[MI_PFN_LIST_MODIFIED_FILE].Count);

    for (Attempts = 0; Attempts < Listed && Attempts < MaximumPages; Attempts++)
    {
        ULONG Frame;
        NTSTATUS Status;

        /* Others wait for the end of the write with the locks of the file held */
        MI_BLOCK_SUSPEND();
        Frame = MiPfnTakeModified(&System->Pfn, TRUE);
        if (Frame == MI_FRAME_INVALID)
        {
            MI_ALLOW_SUSPEND();
            break;
        }

        MI_ASSERT(MiPfnTracked(&System->Pfn, Frame));
        MI_ASSERT(MI_PFN_FLAGS(&System->Pfn.Pfn[Frame]) & MI_PFN_FLAG_IN_FLIGHT);
        MI_ASSERT(MI_PFN_FLAGS(&System->Pfn.Pfn[Frame]) & MI_PFN_FLAG_PROTOTYPE);
        Status = MiWritePrototypePage(System, Frame);
        MI_ALLOW_SUSPEND();

        /* The page of a busy file went back to the modified list. */
        if (Status == STATUS_CANT_WAIT)
            continue;
        if (!NT_SUCCESS(Status))
            break;
        Written++;
    }

    MI_ASSERT(Written <= MaximumPages);
    return Written;
}

static
ULONG
MiWriteModifiedPageFilePages(
    _Inout_ PMI_SYSTEM System,
    _In_ ULONG MaximumPages)
{
    PMI_PAGEFILE PageFile = MiSystemGetPageFile(System);
    ULONG Frames[MI_MAX_FILE_WRITE_PAGES];
    ULONG64 Slots[MI_MAX_FILE_WRITE_PAGES];
    BOOLEAN ClusterReused[MI_MAX_FILE_WRITE_PAGES];
    ULONG Limit;
    ULONG Count = 0;
    ULONG Written = 0;
    ULONG Attempts = 0;

    if (PageFile == NULL)
        return 0;
    Limit = (PageFile->Ops.WriteFrames != NULL) ? MI_MAX_FILE_WRITE_PAGES : 1;

    while (Written + Count < MaximumPages && Attempts++ < MaximumPages)
    {
        ULONG Frame = (Count != 0) ? MiTakeModifiedNeighbor(System, Frames[Count - 1]) : MI_FRAME_INVALID;
        PMI_PFN Entry;
        ULONG64 Slot;
        BOOLEAN Reused;
        NTSTATUS Status;
        MI_PTE Original;
        KIRQL OldIrql;

        if (Frame == MI_FRAME_INVALID)
            Frame = MiPfnTakeModified(&System->Pfn, FALSE);
        if (Frame == MI_FRAME_INVALID)
            break;

        MI_ASSERT(Written <= MaximumPages && Count <= MaximumPages - Written && Count < Limit);
        MI_ASSERT(MiPfnTracked(&System->Pfn, Frame));
        Entry = &System->Pfn.Pfn[Frame];
        MI_ASSERT(MI_PFN_FLAGS(Entry) & MI_PFN_FLAG_IN_FLIGHT);
        OldIrql = MiPfnLock(&System->Pfn, Frame);
        Original = Entry->OriginalPte;
        MiPfnUnlock(&System->Pfn, Frame, OldIrql);

        MI_ASSERT(!(MI_PFN_FLAGS(Entry) & MI_PFN_FLAG_PROTOTYPE) || MiSoftKind(Original) != MiSoftSubsection);
        Reused = (BOOLEAN)(MiSoftKind(Original) == MiSoftPageFile);
        Slot = Reused ? MiSoftValue(Original) : MiPageFileReserveSlot(PageFile);
        MI_ASSERT(!Reused || Slot != 0);
        if (Slot == 0)
        {
            MiPfnWriteComplete(&System->Pfn, Frame, 0, FALSE);
            break;
        }

        if (Count != 0 && Slot != Slots[Count - 1] + 1)
        {
            Status = MiWritePageFileCluster(System, Frames, Slots, ClusterReused, Count);
            if (!NT_SUCCESS(Status))
            {
                if (MiPfnWriteComplete(&System->Pfn, Frame, 0, FALSE) || !Reused)
                    MiPageFileReleaseSlot(PageFile, Slot);

                return Written;
            }

            Written += Count;
            Count = 0;
        }

        MI_ASSERT(Count < Limit);
        MI_ASSERT(Count == 0 || Slot == Slots[Count - 1] + 1);
        Frames[Count] = Frame;
        Slots[Count] = Slot;
        ClusterReused[Count] = Reused;
        Count++;

        if (Count == Limit)
        {
            Status = MiWritePageFileCluster(System, Frames, Slots, ClusterReused, Count);
            if (!NT_SUCCESS(Status))
                return Written;

            Written += Count;
            Count = 0;
        }
    }

    if (Count != 0 && NT_SUCCESS(MiWritePageFileCluster(System, Frames, Slots, ClusterReused, Count)))
        Written += Count;

    return Written;
}

ULONG
MiWriteModifiedPages(
    _Inout_ PMI_SYSTEM System,
    _In_ ULONG MaximumPages)
{
    ULONG Written = MiWriteModifiedFilePages(System, MaximumPages);

    MI_BLOCK_SUSPEND();
    Written += MiWriteModifiedPageFilePages(System, MaximumPages - Written);
    MI_ALLOW_SUSPEND();
    return Written;
}
