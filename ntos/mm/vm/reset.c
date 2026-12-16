/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tracking of pages whose contents MEM_RESET gave up
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <mm/include/mm.h>

#define MI_VAD_END(v) (((v)->Node.EndingVpn + 1) << PAGE_SHIFT)
#define MI_RESET_BLOCK_PAGES 32768
#define MI_RESET_SEGMENT_PAGES (~0ULL >> PAGE_SHIFT)

typedef struct _MI_RESET_BLOCK
{
    MI_VAD_NODE Node;
    UCHAR Bits[MI_RESET_BLOCK_PAGES / 8];
} MI_RESET_BLOCK, *PMI_RESET_BLOCK;

static
PMI_RESET_BLOCK
MiResetFindBlock(
    _In_ PMI_VAD_ROOT Root,
    _In_ ULONG64 Vpn)
{
    PMI_VAD_NODE Node = MiVadFind(Root, Vpn);

    return Node != NULL ? CONTAINING_RECORD(Node, MI_RESET_BLOCK, Node) : NULL;
}

static
BOOLEAN
MiResetTestBlock(
    _In_ PMI_RESET_BLOCK Block,
    _In_ ULONG64 Vpn)
{
    ULONG64 Page = Vpn - Block->Node.StartingVpn;

    MI_ASSERT(Vpn >= Block->Node.StartingVpn && Vpn <= Block->Node.EndingVpn);
    return (BOOLEAN)((MI_ATOMIC_READ8(&Block->Bits[Page / 8]) >> (Page % 8)) & 1);
}

static
VOID
MiResetClearBlock(
    _Inout_ PMI_RESET_BLOCK Block,
    _In_ ULONG64 Vpn)
{
    ULONG64 Page = Vpn - Block->Node.StartingVpn;

    MI_ASSERT(Vpn >= Block->Node.StartingVpn && Vpn <= Block->Node.EndingVpn);
    MI_ATOMIC_AND8(&Block->Bits[Page / 8], ~(1u << (Page % 8)));
}

BOOLEAN
MiResetTestPageLocked(
    _In_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress)
{
    PMI_RESET_BLOCK Block;

    if (Space->ResetRoot.NodeCount == 0)
        return FALSE;
    Block = MiResetFindBlock(&Space->ResetRoot, VirtualAddress >> PAGE_SHIFT);
    return Block != NULL && MiResetTestBlock(Block, VirtualAddress >> PAGE_SHIFT);
}

VOID
MiResetNoteWriteLocked(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress)
{
    PMI_RESET_BLOCK Block;

    if (Space->ResetRoot.NodeCount == 0)
        return;
    Block = MiResetFindBlock(&Space->ResetRoot, VirtualAddress >> PAGE_SHIFT);
    if (Block != NULL)
        MiResetClearBlock(Block, VirtualAddress >> PAGE_SHIFT);
}

static
VOID
MiResetForgetPages(
    _Inout_ PMI_VAD_ROOT Root,
    _In_ ULONG64 First,
    _In_ ULONG64 Last)
{
    PMI_VAD_NODE Node;

    MI_ASSERT(First <= Last);
    while (First < Last && (Node = MiVadFindOverlap(Root, First, Last - 1)) != NULL)
    {
        PMI_RESET_BLOCK Block;
        PMI_VAD_NODE Lower;
        ULONG64 Vpn;
        ULONG64 Stop;
        ULONG Index;

        while (Node->StartingVpn > First &&
               (Lower = MiVadFindOverlap(Root, First, Node->StartingVpn - 1)) != NULL)
        {
            Node = Lower;
        }

        Block = CONTAINING_RECORD(Node, MI_RESET_BLOCK, Node);
        Vpn = First > Node->StartingVpn ? First : Node->StartingVpn;
        Stop = Last < Node->EndingVpn + 1 ? Last : Node->EndingVpn + 1;
        MI_ASSERT(Vpn < Stop);
        First = Stop;
        for (; Vpn < Stop; Vpn++)
            MiResetClearBlock(Block, Vpn);

        for (Index = 0; Index < sizeof(Block->Bits) && Block->Bits[Index] == 0; Index++)
            ;
        if (Index == sizeof(Block->Bits))
        {
            MiVadRemove(Root, &Block->Node);
            MI_FREE(Block);
        }
    }
}

VOID
MiResetForgetLocked(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 Start,
    _In_ ULONG64 End)
{
    MI_ASSERT(((Start | End) & (PAGE_SIZE - 1)) == 0 && Start <= End);
    MiResetForgetPages(&Space->ResetRoot, Start >> PAGE_SHIFT, End >> PAGE_SHIFT);
}

VOID
MiResetInitializeSegment(
    _Out_ PMI_SEGMENT Segment)
{
    MI_MUTEX_INIT(&Segment->ResetLock);
    MiVadRootInitialize(&Segment->ResetRoot, 0, MI_RESET_SEGMENT_PAGES);
}

VOID
MiResetDeleteSegment(
    _Inout_ PMI_SEGMENT Segment)
{
    MiResetForgetPages(&Segment->ResetRoot, 0, MI_RESET_SEGMENT_PAGES);
    MI_ASSERT(Segment->ResetRoot.NodeCount == 0);
}

static
NTSTATUS
MiResetMarkPage(
    _Inout_ PMI_VAD_ROOT Root,
    _In_ ULONG64 Vpn)
{
    PMI_RESET_BLOCK Block = MiResetFindBlock(Root, Vpn);
    ULONG64 Page;
    BOOLEAN Inserted;

    if (Block == NULL)
    {
        Block = MI_ALLOCATE(sizeof(*Block));
        if (Block == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;

        RtlZeroMemory(Block, sizeof(*Block));
        Block->Node.StartingVpn = Vpn - (Vpn % MI_RESET_BLOCK_PAGES);
        Block->Node.EndingVpn = Block->Node.StartingVpn + MI_RESET_BLOCK_PAGES - 1;
        Inserted = MiVadInsert(Root, &Block->Node);
        MI_ASSERT(Inserted);
        UNREFERENCED_PARAMETER(Inserted);
    }

    Page = Vpn - Block->Node.StartingVpn;
    MI_ATOMIC_OR8(&Block->Bits[Page / 8], 1u << (Page % 8));
    return STATUS_SUCCESS;
}

/* The write bit of the page is what tells a later undo that the page was written again */
static
BOOLEAN
MiResetCleanPageLocked(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _Inout_ PMI_PTE Slot,
    _In_ ULONG TableFrame)
{
    BOOLEAN Cleaned = FALSE;
    MI_PTE Pte;
    MI_PTE Clean;
    KIRQL OldIrql;

    OldIrql = MiPfnLock(&Space->System->Pfn, TableFrame);
    while (!Cleaned)
    {
        Pte = MiArchPteRead(Slot);
        if (!MiArchPteIsLeafDescriptor(Pte) || !MiArchPteIsWritable(Pte) || !MiArchPteIsDirty(Pte))
            break;

        Clean = MiArchPteSetDirty(Pte, FALSE);
        MI_ASSERT(MiArchPteIsLeafDescriptor(Clean) && MiArchPteIsWritable(Clean));
        MI_ASSERT(!MiArchPteIsDirty(Clean) && MiArchPteFrame(Clean) == MiArchPteFrame(Pte));
        Cleaned = MiArchPteCompareExchange(Slot, Pte, Clean);
        if (Cleaned)
            MiPfnSetModified(&Space->System->Pfn, (ULONG)MiArchPteFrame(Pte));
    }
    MiPfnUnlock(&Space->System->Pfn, TableFrame, OldIrql);
    return Cleaned;
}

static
BOOLEAN
MiResetPageWrittenLocked(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 Va)
{
    ULONG TableFrame;
    PMI_PTE Slot = MiPtLookup(Space, Va, &TableFrame);
    MI_PTE Pte;
    KIRQL OldIrql;

    if (Slot == NULL)
        return FALSE;

    OldIrql = MiPfnLock(&Space->System->Pfn, TableFrame);
    Pte = MiArchPteRead(Slot);
    MiPfnUnlock(&Space->System->Pfn, TableFrame, OldIrql);
    return (BOOLEAN)(MiArchPteIsLeafDescriptor(Pte) && MiArchPteIsWritable(Pte) && MiArchPteIsDirty(Pte));
}

static
NTSTATUS
MiResetPageLocked(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ PMI_VAD Vad,
    _In_ ULONG64 Va,
    _Inout_ PBOOLEAN Cleaned)
{
    ULONG TableFrame;
    PMI_PTE Slot = MiPtLookup(Space, Va, &TableFrame);
    NTSTATUS Status;

    if (Vad->Type == MiVadPrivate && !Vad->MemCommit && (Slot == NULL || MiArchPteRead(Slot) == 0))
        return STATUS_SUCCESS;

    Status = MiResetMarkPage(&Space->ResetRoot, Va >> PAGE_SHIFT);
    if (!NT_SUCCESS(Status))
        return Status;

    Space->HasWriteWatch = TRUE;
    if (Slot != NULL && MiResetCleanPageLocked(Space, Slot, TableFrame))
    {
        *Cleaned = TRUE;
        MiWriteWatchMarkLocked(Vad, Va);
    }
    return STATUS_SUCCESS;
}

static
BOOLEAN
MiUndoResetPageLocked(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 Va)
{
    PMI_RESET_BLOCK Block = MiResetFindBlock(&Space->ResetRoot, Va >> PAGE_SHIFT);

    return Block != NULL && MiResetTestBlock(Block, Va >> PAGE_SHIFT) && !MiResetPageWrittenLocked(Space, Va);
}

/* A page of a section is given up for all its views, but a view only notices its own writes */
static
NTSTATUS
MiResetViewLocked(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ PMI_VAD Vad,
    _In_ ULONG64 Start,
    _In_ ULONG64 End,
    _In_ BOOLEAN Undo)
{
    const BOOLEAN Tracked = !MI_VAD_IS_DIRECT(Vad);
    BOOLEAN Cleaned = FALSE;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG64 Va;
    ULONG64 Page;

    for (Va = Start; Va < End && (Undo || NT_SUCCESS(Status)); Va += PAGE_SIZE)
    {
        PMI_SEGMENT Segment = MiViewBackingPage(Vad, Va, &Page);
        PMI_RESET_BLOCK Block;
        ULONG TableFrame;
        PMI_PTE Slot;

        MI_MUTEX_ACQUIRE(&Segment->ResetLock);
        if (!Undo)
        {
            Status = MiResetMarkPage(&Segment->ResetRoot, Page);
        }
        else
        {
            Block = MiResetFindBlock(&Segment->ResetRoot, Page);
            if (Block == NULL || !MiResetTestBlock(Block, Page))
                Status = STATUS_PTE_CHANGED;
            else
                MiResetForgetPages(&Segment->ResetRoot, Page, Page + 1);
        }
        MI_MUTEX_RELEASE(&Segment->ResetLock);

        if (!Tracked)
            continue;
        if (Undo)
        {
            if (MiResetPageWrittenLocked(Space, Va))
                Status = STATUS_PTE_CHANGED;
        }
        else if (NT_SUCCESS(Status) && (Slot = MiPtLookup(Space, Va, &TableFrame)) != NULL &&
                 MiResetCleanPageLocked(Space, Slot, TableFrame))
        {
            Cleaned = TRUE;
            MiWriteWatchMarkLocked(Vad, Va);
        }
    }
    if (Cleaned)
        MiTlbInvalidateSpace(Space, Start, (Va - Start) >> PAGE_SHIFT);
    return Status;
}

NTSTATUS
MiResetVirtualMemory(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 Start,
    _In_ ULONG64 End,
    _In_ BOOLEAN Undo)
{
    NTSTATUS Status = STATUS_SUCCESS;
    PMI_VAD Vad;
    ULONG64 Va;
    BOOLEAN Cleaned = FALSE;

    MI_ASSERT(((Start | End) & (PAGE_SIZE - 1)) == 0 && Start < End);
    MI_RW_ACQUIRE_EXCLUSIVE(&Space->Lock);

    Vad = MiVadLocate(Space, Start);
    if (Vad == NULL || End > MI_VAD_END(Vad))
    {
        Status = STATUS_CONFLICTING_ADDRESSES;
    }
    else if (Vad->Segment != NULL && Vad->Segment->Kind != MiSegmentPageFileBacked)
    {
        Status = STATUS_USER_MAPPED_FILE;
    }
    else if (Vad->Segment != NULL)
    {
        Status = MiResetViewLocked(Space, Vad, Start, End, Undo);
    }
    else if (MI_VAD_IS_DIRECT(Vad))
    {
        Status = Undo ? STATUS_PTE_CHANGED : STATUS_SUCCESS;
    }
    else if (Undo)
    {
        for (Va = Start; Va < End; Va += PAGE_SIZE)
        {
            if (!MiUndoResetPageLocked(Space, Va))
                Status = STATUS_PTE_CHANGED;
        }
        MiResetForgetLocked(Space, Start, End);
    }
    else
    {
        for (Va = Start; NT_SUCCESS(Status) && Va < End; Va += PAGE_SIZE)
            Status = MiResetPageLocked(Space, Vad, Va, &Cleaned);
        if (Cleaned)
            MiTlbInvalidateSpace(Space, Start, (Va - Start) >> PAGE_SHIFT);
    }

    MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
    return Status;
}
