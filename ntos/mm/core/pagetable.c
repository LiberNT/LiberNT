/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/core/pagetable.c
 * PURPOSE:     Architecture-neutral page-table management
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <mm/include/mm.h>

FORCEINLINE
ULONG
MiPtIndex(const MI_ARCH_DESCRIPTOR *Arch, ULONG64 VirtualAddress, LONG Level)
{
    return (ULONG)((VirtualAddress >> Arch->Level[Level].Shift) & Arch->Level[Level].IndexMask);
}

static
PMI_PTE
MiPtWalk(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _In_ BOOLEAN Create,
    _In_ ULONG TargetLevel,
    _In_ ULONG AllocationFlags,
    _Inout_updates_opt_(*SpareCount) PULONG SpareFrames,
    _Inout_opt_ PULONG SpareCount,
    _Out_opt_ PULONG TableFrame)
{
    PMI_SYSTEM System = Space->System;
    const MI_ARCH_DESCRIPTOR *Arch = System->Arch;
    ULONG Frame = Space->RootFrame;
    LONG Level;

    if (TargetLevel >= Arch->PagingLevels)
        return NULL;

    for (Level = Arch->PagingLevels - 1; Level > (LONG)TargetLevel; Level--)
    {
        ULONG Index = MiPtIndex(Arch, VirtualAddress, Level);
        PMI_PTE Slot = MiPtSlot(Arch, MiArchMapFrame(Frame), (ULONG)Level, Index);
        MI_PTE Entry = MiArchPteRead(Slot);

        if (MiArchPteIsValid(Entry) && MiArchPteIsBlock(Entry, (ULONG)Level))
            return NULL;

        if (!MiArchPteIsValid(Entry))
        {
            ULONG Table;
            KIRQL OldIrql;

            if (!Create || Entry != 0)
                return NULL;

            Table = MiPfnAllocatePage(&System->Pfn, MI_ALLOCATE_ZEROED | AllocationFlags);
            if (Table == MI_FRAME_INVALID && SpareCount != NULL && *SpareCount != 0)
                Table = SpareFrames[--*SpareCount];

            if (Table == MI_FRAME_INVALID)
            {
                Entry = MiArchPteRead(Slot);
                if (!MiArchPteIsValid(Entry))
                    return NULL;
            }
            else
            {
                MiPfnInitializePage(&System->Pfn, Table,
                                    ((ULONG64)Frame << PAGE_SHIFT) + MiPtSlotOffset(Arch, (ULONG)Level, Index),
                                    Frame, 0, MI_PFN_FLAG_PAGE_TABLE);
                System->Pfn.Pfn[Table].PageTableOwner = Space;

                OldIrql = MiPfnLock(&System->Pfn, Frame);
                Entry = MiArchPteRead(Slot);
                if (!MiArchPteIsValid(Entry))
                {
                    Entry = MiArchPteMakeTable(Table, Space->IsSystem ? 0 : MI_LEAF_USER);
                    MI_ATOMIC_ADD32(&System->Pfn.Pfn[Frame].UsedEntries, 1);
                    MI_ATOMIC_ADD64(&Space->PageTablePages, 1);
                    MiArchPteWrite(Slot, Entry);
                    Table = MI_FRAME_INVALID;
                }
                MiPfnUnlock(&System->Pfn, Frame, OldIrql);

                if (Table != MI_FRAME_INVALID)
                    MiPfnShareDecrement(&System->Pfn, Table, TRUE);
            }

            if (MiArchPteIsBlock(Entry, (ULONG)Level))
                return NULL;
        }

        Frame = (ULONG)MiArchPteFrame(Entry);
    }

    if (TableFrame != NULL)
        *TableFrame = Frame;

    return MiPtSlot(Arch, MiArchMapFrame(Frame), TargetLevel, MiPtIndex(Arch, VirtualAddress, TargetLevel));
}

BOOLEAN
MiPtTranslateRoot(
    _In_ const MI_ARCH_DESCRIPTOR *Arch,
    _In_ ULONG64 RootFrame,
    _In_ ULONG64 VirtualAddress,
    _Out_ PULONG64 PhysicalAddress,
    _Out_opt_ PMI_PTE LeafPte)
{
    ULONG64 Frame = RootFrame;
    LONG Level;

    *PhysicalAddress = 0;

    if (MiArchTranslateWindow(VirtualAddress, PhysicalAddress, LeafPte))
        return TRUE;

    for (Level = Arch->PagingLevels - 1; Level >= 0; Level--)
    {
        PMI_PTE Table = MiArchMapFrame(Frame);
        PMI_PTE Slot;
        MI_PTE Entry;
        ULONG64 Span;

        if (Table == NULL)
            return FALSE;
        Slot = MiPtSlot(Arch, Table, (ULONG)Level, MiPtIndex(Arch, VirtualAddress, Level));
        Entry = MiArchPteRead(Slot);

        if (!MiArchPteIsValid(Entry) || (Level == 0 && !MiArchPteIsLeafDescriptor(Entry)))
            return FALSE;

        if (Level != 0 && !MiArchPteIsBlock(Entry, (ULONG)Level))
        {
            Frame = MiArchPteFrame(Entry);
            continue;
        }

        Span = 1ULL << Arch->Level[Level].Shift;
        *PhysicalAddress = ((MiArchPteFrame(Entry) << PAGE_SHIFT) & ~(Span - 1)) | (VirtualAddress & (Span - 1));

        if (LeafPte != NULL)
            *LeafPte = Entry;

        return TRUE;
    }

    return FALSE;
}

BOOLEAN
MiPtTranslate(
    _In_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _Out_ PULONG64 PhysicalAddress,
    _Out_opt_ PMI_PTE LeafPte)
{
    return MiPtTranslateRoot(Space->System->Arch, Space->RootFrame,
                             VirtualAddress, PhysicalAddress, LeafPte);
}

PMI_PTE
MiPtLookup(
    _In_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _Out_opt_ PULONG TableFrame)
{
    return MiPtWalk(Space, VirtualAddress, FALSE, 0, 0, NULL, NULL, TableFrame);
}

PMI_PTE
MiPtEnsure(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _Out_ PULONG TableFrame)
{
    return MiPtWalk(Space, VirtualAddress, TRUE, 0, 0, NULL, NULL, TableFrame);
}

PMI_PTE
MiPtLookupLevel(PMI_ADDRESS_SPACE Space, ULONG64 VirtualAddress, ULONG Level, PULONG TableFrame)
{
    return MiPtWalk(Space, VirtualAddress, FALSE, Level, 0, NULL, NULL, TableFrame);
}

PMI_PTE
MiPtEnsureLevel(PMI_ADDRESS_SPACE Space, ULONG64 VirtualAddress, ULONG Level, PULONG TableFrame)
{
    return MiPtWalk(Space, VirtualAddress, TRUE, Level, 0, NULL, NULL, TableFrame);
}

ULONG64
MiPtSlotAddress(
    _In_ PMI_PTE Slot,
    _In_ ULONG TableFrame,
    _In_ ULONG64 VirtualAddress)
{
    UNREFERENCED_PARAMETER(VirtualAddress);
    return ((ULONG64)TableFrame << PAGE_SHIFT) + ((ULONG_PTR)Slot & (PAGE_SIZE - 1));
}

NTSTATUS
MiPtSplitBootBlock(PMI_ADDRESS_SPACE Space, ULONG64 VirtualAddress, PMI_PTE AliasSlot, ULONG ParentFrame)
{
    PMI_SYSTEM System = Space->System;
    const MI_ARCH_DESCRIPTOR *Arch = System->Arch;
    MI_PTE Block = MiArchPteRead(AliasSlot);
    ULONG64 Pages = Arch->Level[0].EntryCount;
    ULONG64 First = MiArchPteFrame(Block) & ~(Pages - 1);
    ULONG Frame, Index;
    PMI_PTE Table;

    if (Arch->LargePageLevel != 1 || !MiArchPteIsBlock(Block, 1))
        return STATUS_INVALID_PARAMETER;

    Frame = MiPfnAllocatePage(&System->Pfn, MI_ALLOCATE_ZEROED);
    if (Frame == MI_FRAME_INVALID)
        return STATUS_NO_MEMORY;
    Table = MiArchMapFrame(Frame);
    for (Index = 0; Index < Pages; Index++)
        MiArchPteWrite(&Table[Index], MiArchPteBlockToPage(Block, First + Index));
    MiArchUnmapFrame(Table);
    MiPfnInitializePage(&System->Pfn, Frame,
                        ((ULONG64)ParentFrame << PAGE_SHIFT) +
                        MiPtSlotOffset(Arch, 1, MiPtIndex(Arch, VirtualAddress, 1)),
                        ParentFrame, 0, MI_PFN_FLAG_PAGE_TABLE | MI_PFN_FLAG_PINNED);
    System->Pfn.Pfn[Frame].PageTableOwner = Space;
    System->Pfn.Pfn[Frame].UsedEntries = (LONG)Pages;
    MI_ATOMIC_ADD64(&Space->PageTablePages, 1);
    MiArchWriteBootPte(AliasSlot, MiArchPteMakeTable(Frame, MiArchPteIsUser(Block) ? MI_LEAF_USER : 0));
    return STATUS_SUCCESS;
}

BOOLEAN
MiPtIsUserFrame(PMI_SYSTEM System, ULONG Frame)
{
    PMI_PFN Pfn = System->Pfn.Pfn;
    ULONG Table;
    ULONG Parent;
    ULONG Level;

    if (!MiPfnTracked(&System->Pfn, Frame))
        return FALSE;
    if (MI_PFN_FLAGS(&Pfn[Frame]) & (MI_PFN_FLAG_PAGE_TABLE | MI_PFN_FLAG_PROTOTYPE))
        return FALSE;

    Table = (ULONG)MI_ATOMIC_READ32(&Pfn[Frame].PteFrame);
    for (Level = 0; Level < System->Arch->PagingLevels; Level++)
    {
        if (Table == 0 || !MiPfnTracked(&System->Pfn, Table) || !(MI_PFN_FLAGS(&Pfn[Table]) & MI_PFN_FLAG_PAGE_TABLE))
            return FALSE;

        Parent = (ULONG)MI_ATOMIC_READ32(&Pfn[Table].PteFrame);
        if (Parent == 0)
            return Table != System->SystemSpace.RootFrame;

        Table = Parent;
    }

    return FALSE;
}

BOOLEAN
MiPtVirtualAddressFromSlot(
    _In_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 SlotAddress,
    _Out_ PULONG64 VirtualAddress)
{
    const MI_ARCH_DESCRIPTOR *Arch = Space->System->Arch;
    PMI_PFN_DATABASE Db = &Space->System->Pfn;
    ULONG64 RootBase = (ULONG64)Space->RootFrame << Arch->PageShift;
    ULONG64 RootBytes = (ULONG64)MiPtRootFrames(Arch) << Arch->PageShift;
    ULONG64 Va = 0;
    ULONG Level;

    for (Level = 0; Level < Arch->PagingLevels; Level++)
    {
        ULONG64 Frame = SlotAddress >> Arch->PageShift;
        BOOLEAN InRoot = SlotAddress - RootBase < RootBytes;
        ULONG64 Offset = InRoot ? SlotAddress - RootBase : SlotAddress & (Arch->PageSize - 1);

        MI_ASSERT(Offset % (Arch->PteBytes * Arch->Level[Level].SlotPtes) == 0);
        Va |= (Offset / (Arch->PteBytes * Arch->Level[Level].SlotPtes)) << Arch->Level[Level].Shift;

        if (InRoot)
        {
            if (Level != (ULONG)Arch->PagingLevels - 1)
                return FALSE;

            if (Space->IsSystem)
                Va |= ~((1ULL << Arch->VirtualAddressBits) - 1);

            *VirtualAddress = Va;
            return TRUE;
        }

        if (!MiPfnTracked(Db, Frame) || !(MI_PFN_FLAGS(&Db->Pfn[Frame]) & MI_PFN_FLAG_PAGE_TABLE))
            return FALSE;

        SlotAddress = Db->Pfn[Frame].PteAddress;
    }

    return FALSE;
}

ULONG64
MiPtNextTableBoundary(
    _In_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress)
{
    ULONG64 Span = 1ULL << Space->System->Arch->Level[1].Shift;

    return (VirtualAddress & ~(Span - 1)) + Span;
}

ULONG64
MiPtNextMappedBoundary(
    _In_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress)
{
    const MI_ARCH_DESCRIPTOR *Arch = Space->System->Arch;
    ULONG Frame = Space->RootFrame;
    LONG Level;

    for (Level = Arch->PagingLevels - 1; Level > 0; Level--)
    {
        PMI_PTE Slot = MiPtSlot(Arch, MiArchMapFrame(Frame), (ULONG)Level, MiPtIndex(Arch, VirtualAddress, Level));
        MI_PTE Entry = MiArchPteRead(Slot);

        if (!MiArchPteIsValid(Entry) || MiArchPteIsBlock(Entry, (ULONG)Level))
        {
            ULONG64 Span = 1ULL << Arch->Level[Level].Shift;

            MI_ASSERT(Span >= (1ULL << Arch->Level[1].Shift));
            return (VirtualAddress & ~(Span - 1)) + Span;
        }
        Frame = (ULONG)MiArchPteFrame(Entry);
    }

    return MiPtNextTableBoundary(Space, VirtualAddress);
}

static
VOID
MiPtReleaseTable(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG TableFrame,
    _In_ ULONG64 VirtualAddress)
{
    PMI_SYSTEM System = Space->System;

    while (TableFrame != Space->RootFrame)
    {
        PMI_PFN Table = &System->Pfn.Pfn[TableFrame];
        ULONG Parent = Table->PteFrame;
        PMI_PTE ParentSlot;
        ULONG i;

        if (MI_ATOMIC_READ32(&Table->UsedEntries) != 0 || (MI_PFN_FLAGS(Table) & MI_PFN_FLAG_PINNED))
            return;

        for (i = 0; i < MI_EMPTY_TABLE_CACHE_SIZE; i++)
        {
            if (Space->EmptyTable[i].Present && Space->EmptyTable[i].Frame == TableFrame)
                Space->EmptyTable[i].Present = FALSE;
        }
        MI_ASSERT(Table->PteAddress - ((ULONG64)Parent << PAGE_SHIFT) <
                  ((Parent == Space->RootFrame) ? (ULONG64)MiPtRootFrames(System->Arch) << PAGE_SHIFT : PAGE_SIZE));
        ParentSlot = (PMI_PTE)((PUCHAR)MiArchMapFrame(Parent) + (Table->PteAddress - ((ULONG64)Parent << PAGE_SHIFT)));
        MiArchPteWrite(ParentSlot, 0);
        MI_ATOMIC_ADD64(&Space->PageTablePages, -1);
        MI_ATOMIC_ADD32(&System->Pfn.Pfn[Parent].UsedEntries, -1);
        if (Space->TlbBatch != NULL)
        {
            MiTlbBatchAdd(Space, VirtualAddress, TableFrame, NULL, NULL, TRUE);
        }
        else
        {
            MiArchTlbInvalidate(VirtualAddress, 1, TRUE);
            MiPfnShareDecrement(&System->Pfn, TableFrame, TRUE);
        }
        TableFrame = Parent;
    }
}

static
VOID
MiPtReleaseEmptyLevel(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 Start,
    _In_ ULONG64 End,
    _In_ LONG Level)
{
    ULONG64 Span = 1ULL << Space->System->Arch->Level[Level + 1].Shift;
    ULONG64 Va = Start & ~(Span - 1);

    MI_ASSERT(Level >= 0 && Start <= End);
    for (;;)
    {
        ULONG Frame;

        if (MiPtLookupLevel(Space, Va, (ULONG)Level, &Frame) != NULL)
        {
            if (Level > 0)
                MiPtReleaseEmptyLevel(Space, Va < Start ? Start : Va, Va + Span - 1 > End ? End : Va + Span - 1,
                                      Level - 1);
            if (MiPtLookupLevel(Space, Va, (ULONG)Level, &Frame) != NULL)
                MiPtReleaseTable(Space, Frame, Va);
        }
        if (Va + Span - 1 >= End || Va + Span < Va)
            break;
        Va += Span;
    }
}

VOID
MiPtReleaseEmptyRange(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 Start,
    _In_ ULONG64 End)
{
    LONG Top = (LONG)Space->System->Arch->PagingLevels - 2;

    if (Top >= 0)
        MiPtReleaseEmptyLevel(Space, Start, End, Top);
}

VOID
MiPtFlushEmpty(PMI_ADDRESS_SPACE Space)
{
    ULONG i;

    for (i = 0; i < MI_EMPTY_TABLE_CACHE_SIZE; i++)
    {
        PMI_EMPTY_TABLE Entry = &Space->EmptyTable[i];

        if (Entry->Present)
        {
            Entry->Present = FALSE;
            MiPtReleaseTable(Space, Entry->Frame, Entry->Va);
        }
    }
}

VOID
MiPtCacheEmpty(PMI_ADDRESS_SPACE Space, ULONG TableFrame, ULONG64 VirtualAddress)
{
    PMI_PFN Table = &Space->System->Pfn.Pfn[TableFrame];
    PMI_EMPTY_TABLE Entry;
    ULONG i, Free = MI_EMPTY_TABLE_CACHE_SIZE;

    if (MI_ATOMIC_READ32(&Table->UsedEntries) != 0 || (MI_PFN_FLAGS(Table) & MI_PFN_FLAG_PINNED))
        return;
    MI_ASSERT(MI_PFN_FLAGS(Table) & MI_PFN_FLAG_PAGE_TABLE);
    for (i = 0; i < MI_EMPTY_TABLE_CACHE_SIZE; i++)
    {
        Entry = &Space->EmptyTable[i];
        if (Entry->Present && Entry->Frame == TableFrame)
        {
            Entry->Va = VirtualAddress;
            return;
        }
        if (!Entry->Present && Free == MI_EMPTY_TABLE_CACHE_SIZE)
            Free = i;
    }
    if (Free == MI_EMPTY_TABLE_CACHE_SIZE)
    {
        Free = Space->EmptyTableNext++ % MI_EMPTY_TABLE_CACHE_SIZE;
        Entry = &Space->EmptyTable[Free];
        Entry->Present = FALSE;
        MiPtReleaseTable(Space, Entry->Frame, Entry->Va);
    }
    Entry = &Space->EmptyTable[Free];
    Entry->Frame = TableFrame;
    Entry->Va = VirtualAddress;
    Entry->Present = TRUE;
}

VOID
MiPtPruneEmpty(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress)
{
    PMI_PFN_DATABASE Db = &Space->System->Pfn;
    const MI_ARCH_DESCRIPTOR *Arch = Space->System->Arch;
    ULONG Frame = Space->RootFrame;
    LONG Level;

    for (Level = Arch->PagingLevels - 1; Level >= 1; Level--)
    {
        PMI_PTE Slot = MiPtSlot(Arch, MiArchMapFrame(Frame), (ULONG)Level, MiPtIndex(Arch, VirtualAddress, Level));
        MI_PTE Pte = MiArchPteRead(Slot);
        ULONG Child;

        if (!MiArchPteIsValid(Pte))
            break;
        if (MiArchPteIsBlock(Pte, (ULONG)Level))
            return;

        Child = (ULONG)MiArchPteFrame(Pte);
        if (!MiPfnTracked(Db, Child) || Db->Pfn[Child].PteFrame != Frame ||
            !(MI_PFN_FLAGS(&Db->Pfn[Child]) & MI_PFN_FLAG_PAGE_TABLE))
        {
            return;
        }
        Frame = Child;
    }

    MiPtReleaseTable(Space, Frame, VirtualAddress);
}

VOID
MiPtWrite(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _Inout_ PMI_PTE Slot,
    _In_ ULONG TableFrame,
    _In_ MI_PTE Value)
{
    PMI_PFN Table;
    MI_PTE Old;

    if (!MiPfnTracked(&Space->System->Pfn, TableFrame))
    {
        MiArchPteWrite(Slot, Value);
        return;
    }
    Table = &Space->System->Pfn.Pfn[TableFrame];
    MI_ASSERT(MI_PFN_FLAGS(Table) & MI_PFN_FLAG_PAGE_TABLE);
    Old = MiArchPteRead(Slot);
    MiArchPteWrite(Slot, Value);

    if (MI_PFN_FLAGS(Table) & MI_PFN_FLAG_PINNED)
        return;

    if (Old == 0 && Value != 0)
    {
        LONG Previous = MI_ATOMIC_ADD32(&Table->UsedEntries, 1);

        MI_ASSERT(Previous >= 0 && (ULONG)Previous < PAGE_SIZE / sizeof(MI_PTE));
        UNREFERENCED_PARAMETER(Previous);
    }
    else if (Old != 0 && Value == 0)
    {
        LONG Previous = MI_ATOMIC_ADD32(&Table->UsedEntries, -1);

        MI_ASSERT(Previous > 0 && (ULONG)Previous <= PAGE_SIZE / sizeof(MI_PTE));
        if (Previous == 1 && (Space->TlbBatch == NULL || !Space->TlbBatch->DeferTables))
            MiPtReleaseTable(Space, TableFrame, VirtualAddress);
    }
}

MI_PTE
MiPtInvalidate(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _Inout_ PMI_PTE Slot,
    _In_ ULONG TableFrame,
    _In_ MI_PTE Value)
{
    PMI_PFN Table;
    MI_PTE Old = MiArchPteRead(Slot);
    ULONG64 Frame = MiArchPteFrame(Old);

    MI_ASSERT(MiArchPteIsValid(Old) && !MiArchPteIsValid(Value));
    UNREFERENCED_PARAMETER(Frame);
    while (!MiArchPteCompareExchange(Slot, Old, Value))
    {
        Old = MiArchPteRead(Slot);
        MI_ASSERT(MiArchPteIsValid(Old) && MiArchPteFrame(Old) == Frame);
    }

    if (Value != 0 || !MiPfnTracked(&Space->System->Pfn, TableFrame))
        return Old;

    Table = &Space->System->Pfn.Pfn[TableFrame];
    MI_ASSERT(MI_PFN_FLAGS(Table) & MI_PFN_FLAG_PAGE_TABLE);
    if (!(MI_PFN_FLAGS(Table) & MI_PFN_FLAG_PINNED))
    {
        LONG Previous = MI_ATOMIC_ADD32(&Table->UsedEntries, -1);

        MI_ASSERT(Previous > 0 && (ULONG)Previous <= PAGE_SIZE / sizeof(MI_PTE));
        if (Previous == 1 && (Space->TlbBatch == NULL || !Space->TlbBatch->DeferTables))
            MiPtReleaseTable(Space, TableFrame, VirtualAddress);
    }
    return Old;
}

NTSTATUS
MiPtPinRange(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _In_ ULONG64 Length)
{
    ULONG64 End = VirtualAddress + Length;
    ULONG64 Va = VirtualAddress;

    while (Va < End)
    {
        ULONG TableFrame;

        if (MiPtEnsure(Space, Va, &TableFrame) == NULL)
            return STATUS_NO_MEMORY;

        MI_ATOMIC_OR8(&Space->System->Pfn.Pfn[TableFrame].Flags, MI_PFN_FLAG_PINNED);
        Va = MiPtNextTableBoundary(Space, Va);
    }

    return STATUS_SUCCESS;
}

/* System PTE reservations may originate at DISPATCH_LEVEL. Their owner
 * serializes population with a spin lock; do not enter standby reclamation
 * (which can acquire address-space locks) while allocating these tables. */
NTSTATUS
MiPtPinSystemRange(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _In_ ULONG64 Length,
    _Inout_updates_opt_(*SpareCount) PULONG SpareFrames,
    _Inout_opt_ PULONG SpareCount)
{
    ULONG64 End = VirtualAddress + Length;
    ULONG64 Va = VirtualAddress;

    MI_ASSERT(Space->IsSystem);
    MI_ASSERT((SpareFrames == NULL) == (SpareCount == NULL));
    while (Va < End)
    {
        ULONG TableFrame;

        if (MiPtWalk(Space, Va, TRUE, 0, MI_ALLOCATE_NO_RECLAIM, SpareFrames, SpareCount, &TableFrame) == NULL)
            return STATUS_NO_MEMORY;

        MI_ATOMIC_OR8(&Space->System->Pfn.Pfn[TableFrame].Flags, MI_PFN_FLAG_PINNED);
        Va = MiPtNextTableBoundary(Space, Va);
    }

    return STATUS_SUCCESS;
}

VOID
MiPtUnpinRange(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _In_ ULONG64 Length)
{
    ULONG64 End = VirtualAddress + Length;
    ULONG64 Va = VirtualAddress;

    while (Va < End)
    {
        ULONG TableFrame;

        if (MiPtLookup(Space, Va, &TableFrame) != NULL)
        {
            MI_ATOMIC_AND8(&Space->System->Pfn.Pfn[TableFrame].Flags, (UCHAR)~MI_PFN_FLAG_PINNED);
            MiPtReleaseTable(Space, TableFrame, Va);
        }

        Va = MiPtNextTableBoundary(Space, Va);
    }
}

static
ULONG
MiPtCheckTable(
    _In_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG Frame,
    _In_ LONG Level,
    _Inout_ PULONG64 Tables)
{
    const MI_ARCH_DESCRIPTOR *Arch = Space->System->Arch;
    PMI_PTE Table = MiArchMapFrame(Frame);
    ULONG Entries = (ULONG)Arch->Level[Level].EntryCount;
    ULONG Errors = 0;
    LONG Used = 0;
    ULONG Index;

    for (Index = 0; Index < Entries; Index++)
    {
        MI_PTE Entry = MiArchPteRead(MiPtSlot(Arch, Table, (ULONG)Level, Index));

        if (Entry == 0)
            continue;

        if (Level == 0)
        {
            Used++;
            continue;
        }

        if (!MiArchPteIsValid(Entry))
        {
            if (Level == Arch->LargePageLevel && MiSoftKind(Entry) == MiSoftResident &&
                MiPfnTracked(&Space->System->Pfn, MiSoftValue(Entry)))
            {
                Used++;
                continue;
            }
            Errors++;
            continue;
        }

        if (MiArchPteIsBlock(Entry, (ULONG)Level))
        {
            if (Space == &Space->System->SystemSpace || (ULONG)Level + 1 < Arch->PagingLevels ||
                Index < ((Arch->SystemAddressStart >> Arch->Level[Level].Shift) & Arch->Level[Level].IndexMask))
                Used++;
            continue;
        }

        if (!MiPfnTracked(&Space->System->Pfn, MiArchPteFrame(Entry)))
            continue;

        {
            ULONG Child = (ULONG)MiArchPteFrame(Entry);
            PMI_PFN ChildPfn = &Space->System->Pfn.Pfn[Child];

            if (ChildPfn->PteFrame == Frame)
            {
                Used++;
                (*Tables)++;
                if (!(MI_PFN_FLAGS(ChildPfn) & MI_PFN_FLAG_PAGE_TABLE) || ChildPfn->State != MiPageActive)
                    Errors++;
                Errors += MiPtCheckTable(Space, Child, Level - 1, Tables);
            }
        }
    }

    if (!(MI_PFN_FLAGS(&Space->System->Pfn.Pfn[Frame]) & MI_PFN_FLAG_PINNED) &&
        Used != MI_ATOMIC_READ32(&Space->System->Pfn.Pfn[Frame].UsedEntries))
    {
        Errors++;
    }

    return Errors;
}

ULONG
MiPtCheck(
    _In_ PMI_ADDRESS_SPACE Space)
{
    ULONG64 Tables = 0;
    ULONG Errors = MiPtCheckTable(Space, Space->RootFrame, Space->System->Arch->PagingLevels - 1, &Tables);

    if ((LONG64)Tables != MI_ATOMIC_READ64(&Space->PageTablePages))
        Errors++;

    return Errors;
}
