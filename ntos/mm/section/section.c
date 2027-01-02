/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntoskrnl/nvs/section/section.c
 * PURPOSE:     Memory section and mapped-view management
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <mm/include/mm.h>
#include "../../kdbg/kdbbreak.h"

#define MI_SEGMENT_CHUNK_SHIFT  9
#define MI_SEGMENT_CHUNK_PAGES  (1ULL << MI_SEGMENT_CHUNK_SHIFT)
#define MI_SEGMENT_FIRST_CHUNK_PAGES 16ULL
#define MI_SEGMENT_NODE_SHIFT   5
#define MI_SEGMENT_NODE_SLOTS   (1UL << MI_SEGMENT_NODE_SHIFT)
#define MI_SEGMENT_HEIGHT_MASK  7UL
#define MI_UNUSED_SCAN_PAGES    512UL
#define MI_UNUSED_SHED_SHARE    8UL
#define MI_UNUSED_SWEEP_SHARE   8UL
#define MI_PAGE_ALIGN_DOWN(a)   ((a) & ~((ULONG64)PAGE_SIZE - 1))
#define MI_PAGE_ALIGN_UP(a)     (((a) + PAGE_SIZE - 1) & ~((ULONG64)PAGE_SIZE - 1))
#define MI_VAD_START(v)         ((v)->Node.StartingVpn << PAGE_SHIFT)
#define MI_VAD_END(v)           (((v)->Node.EndingVpn + 1) << PAGE_SHIFT)

FORCEINLINE
ULONG64
MiSegmentPages(
    _In_ PMI_SEGMENT Segment)
{
    return (ULONG64)MI_ATOMIC_READ64(&Segment->PageCount);
}

FORCEINLINE
ULONG64
MiSegmentSize(
    _In_ PMI_SEGMENT Segment)
{
    return (ULONG64)MI_ATOMIC_READ64(&Segment->SizeInBytes);
}

FORCEINLINE
ULONG64
MiSegmentChunkNumber(
    _In_ ULONG64 Page)
{
    if (Page < MI_SEGMENT_FIRST_CHUNK_PAGES)
        return 0;

    return 1 + ((Page - MI_SEGMENT_FIRST_CHUNK_PAGES) >> MI_SEGMENT_CHUNK_SHIFT);
}

FORCEINLINE
ULONG64
MiSegmentChunkFirstPage(
    _In_ ULONG64 Number)
{
    if (Number == 0)
        return 0;

    return MI_SEGMENT_FIRST_CHUNK_PAGES + ((Number - 1) << MI_SEGMENT_CHUNK_SHIFT);
}

FORCEINLINE
ULONG64
MiSegmentChunkPages(
    _In_ ULONG64 Number)
{
    return (Number == 0) ? MI_SEGMENT_FIRST_CHUNK_PAGES : MI_SEGMENT_CHUNK_PAGES;
}

typedef struct _MI_SEGMENT_NODE
{
    PVOID volatile Slot[MI_SEGMENT_NODE_SLOTS];
    ULONG64 CleanEpoch[MI_SEGMENT_NODE_SLOTS];
} MI_SEGMENT_NODE, *PMI_SEGMENT_NODE;

C_ASSERT(((MI_MAXIMUM_SEGMENT_PAGES >> MI_SEGMENT_CHUNK_SHIFT) >> (MI_SEGMENT_HEIGHT_MASK * MI_SEGMENT_NODE_SHIFT)) == 0);

FORCEINLINE
PMI_SEGMENT_NODE
MiSegmentRootNode(
    _In_opt_ PVOID Root,
    _Out_ PULONG Height)
{
    *Height = (ULONG)((ULONG_PTR)Root & MI_SEGMENT_HEIGHT_MASK);
    MI_ASSERT((Root == NULL) == (*Height == 0));
    return (PMI_SEGMENT_NODE)((ULONG_PTR)Root & ~(ULONG_PTR)MI_SEGMENT_HEIGHT_MASK);
}

static
PMI_SEGMENT_NODE
MiSegmentAllocateNode(VOID)
{
    PMI_SEGMENT_NODE Node = MI_ALLOCATE(sizeof(*Node));

    if (Node != NULL)
    {
        MI_ASSERT(((ULONG_PTR)Node & MI_SEGMENT_HEIGHT_MASK) == 0);
        RtlZeroMemory(Node, sizeof(*Node));
    }

    return Node;
}

static
VOID
MiSegmentFreeNodes(
    _In_ PMI_SEGMENT_NODE Node,
    _In_ ULONG Height)
{
    ULONG i;

    MI_ASSERT(Height != 0 && Height <= MI_SEGMENT_HEIGHT_MASK);

    for (i = 0; i < MI_SEGMENT_NODE_SLOTS && Height > 1; i++)
    {
        if (Node->Slot[i] != NULL)
            MiSegmentFreeNodes(Node->Slot[i], Height - 1);
    }

    MI_FREE(Node);
}

static
PVOID volatile *
MiSegmentChunkSlot(
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG64 Number,
    _In_ BOOLEAN Create,
    _Out_opt_ PULONG64 NextNumber)
{
    ULONG Height;
    PMI_SEGMENT_NODE Node = MiSegmentRootNode(MI_ATOMIC_READ_POINTER(&Segment->ChunkRoot), &Height);
    ULONG Level;

    if (NextNumber != NULL)
        *NextNumber = Number + 1;

    if (Node == NULL || (Number >> (Height * MI_SEGMENT_NODE_SHIFT)) != 0)
        return NULL;

    for (Level = Height - 1; Level != 0; Level--)
    {
        PVOID volatile *Slot = &Node->Slot[(Number >> (Level * MI_SEGMENT_NODE_SHIFT)) & (MI_SEGMENT_NODE_SLOTS - 1)];
        PMI_SEGMENT_NODE Child = MI_ATOMIC_READ_POINTER(Slot);

        if (Child == NULL && Create)
        {
            PMI_SEGMENT_NODE New = MiSegmentAllocateNode();

            if (New == NULL)
                return NULL;

            MI_ATOMIC_WRITE_POINTER(Slot, New);
            Child = New;
        }

        if (Child == NULL)
        {
            if (NextNumber != NULL)
                *NextNumber = ((Number >> (Level * MI_SEGMENT_NODE_SHIFT)) + 1) << (Level * MI_SEGMENT_NODE_SHIFT);
            return NULL;
        }

        Node = Child;
    }

    return &Node->Slot[Number & (MI_SEGMENT_NODE_SLOTS - 1)];
}

static VOID MiSegmentReleasePage(_Inout_ PMI_SEGMENT Segment, _Inout_ PMI_PTE Proto, _In_ ULONG Frame);

static
PMI_PTE
MiSegmentProtoPresent(
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page)
{
    ULONG64 Number = MiSegmentChunkNumber(Page);
    PVOID volatile *Slot = MiSegmentChunkSlot(Segment, Number, FALSE, NULL);
    PMI_PTE Chunk = (Slot != NULL) ? MI_ATOMIC_READ_POINTER(Slot) : NULL;

    return (Chunk != NULL) ? &Chunk[Page - MiSegmentChunkFirstPage(Number)] : NULL;
}

static
PMI_PTE
MiSegmentProto(
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page)
{
    PMI_PTE Proto = MiSegmentProtoPresent(Segment, Page);

    MI_ASSERT(Proto != NULL);
    return Proto;
}

static
MI_PTE
MiSegmentDefaultProto(
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page)
{
    if (Segment->Kind == MiSegmentDataFile)
        return MiSoftMake(MiSoftSubsection, Segment->Protection, Page << (PAGE_SHIFT - MI_SECTOR_SHIFT));

    if (Segment->Kind == MiSegmentPageFileBacked)
        return MiSoftMake(Segment->Reserved ? MiSoftDecommitted : MiSoftDemandZero, Segment->Protection, 0);

    return 0;
}

static
PLIST_ENTRY
MiSegmentChunkBucket(
    _In_ PMI_SYSTEM System,
    _In_ ULONG64 PageNumber)
{
    return &System->SegmentChunkHash[PageNumber & (RTL_NUMBER_OF(System->SegmentChunkHash) - 1)];
}

static
VOID
MiSegmentLinkChunksLocked(
    _Inout_ PMI_SEGMENT Segment)
{
    PMI_CHUNK_INDEX Index;
    ULONG i;

    ASSERT(Segment != NULL);

    for (Index = Segment->ChunkIndex; Index != NULL && !Index->Linked; Index = Index->Next)
    {
        for (i = 0; i < Index->PageCount; i++)
            InsertTailList(MiSegmentChunkBucket(Segment->System, (Index->Base >> PAGE_SHIFT) + i), &Index->Page[i].Link);
        Index->Linked = TRUE;
    }
}

FORCEINLINE
BOOLEAN
MiSegmentSparse(
    _In_ PMI_SEGMENT Segment)
{
    return (BOOLEAN)(Segment->Kind == MiSegmentDataFile ||
                     (Segment->Kind == MiSegmentPageFileBacked && Segment->Reserved));
}

static
MI_PTE
MiSegmentProtoRead(
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page)
{
    PMI_PTE Proto = MiSegmentProtoPresent(Segment, Page);

    return (Proto != NULL) ? MiArchPteRead(Proto) : MiSegmentDefaultProto(Segment, Page);
}

FORCEINLINE
ULONG64
MiSegmentNextChunkPage(
    _In_ ULONG64 Page)
{
    return MiSegmentChunkFirstPage(MiSegmentChunkNumber(Page) + 1);
}

static
ULONG64
MiSegmentSkipAbsent(
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page)
{
    ULONG64 Next;

    MiSegmentChunkSlot(Segment, MiSegmentChunkNumber(Page), FALSE, &Next);
    MI_ASSERT(Next > MiSegmentChunkNumber(Page));
    return MiSegmentChunkFirstPage(Next);
}

static
PMI_CHUNK_INDEX
MiSegmentAllocateChunk(
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG64 Number,
    _In_ BOOLEAN Defaults)
{
    ULONG64 Entries = MiSegmentChunkPages(Number);
    PMI_PTE Chunk = MI_ALLOCATE(Entries * sizeof(MI_PTE));
    PMI_CHUNK_INDEX Index;
    ULONG64 i;

    if (Chunk == NULL)
        return NULL;

    Index = MI_ALLOCATE(sizeof(*Index));
    if (Index == NULL)
    {
        MI_FREE(Chunk);
        return NULL;
    }

    RtlZeroMemory(Chunk, Entries * sizeof(MI_PTE));
    if (Defaults)
    {
        for (i = 0; i < Entries; i++)
            MiArchPteWrite(&Chunk[i], MiSegmentDefaultProto(Segment, MiSegmentChunkFirstPage(Number) + i));
    }

    RtlZeroMemory(Index, sizeof(*Index));
    Index->Segment = Segment;
    Index->Base = (ULONG64)(ULONG_PTR)Chunk;
    Index->Number = Number;
    Index->PageCount = (ULONG)(((Index->Base + Entries * sizeof(MI_PTE) - 1) >> PAGE_SHIFT) -
                               (Index->Base >> PAGE_SHIFT) + 1);
    MI_ASSERT(Index->PageCount <= RTL_NUMBER_OF(Index->Page));
    Index->Page[0].Index = Index;
    Index->Page[1].Index = Index;
    return Index;
}

static
PMI_PTE
MiSegmentProtoEnsure(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page)
{
    PMI_PTE Proto = MiSegmentProtoPresent(Segment, Page);
    ULONG64 Number = MiSegmentChunkNumber(Page);
    PVOID volatile *Slot;
    PMI_CHUNK_INDEX Index;
    KIRQL OldIrql;

    if (Proto != NULL)
        return Proto;

    Slot = MiSegmentChunkSlot(Segment, Number, TRUE, NULL);
    if (Slot == NULL)
        return NULL;

    Index = MiSegmentAllocateChunk(Segment, Number, TRUE);
    if (Index == NULL)
        return NULL;

    MI_SPIN_ACQUIRE(&Segment->System->SegmentListLock, &OldIrql);
    if (*Slot == NULL)
    {
        Index->Next = Segment->ChunkIndex;
        Segment->ChunkIndex = Index;
        MiSegmentLinkChunksLocked(Segment);
        MI_ATOMIC_WRITE_POINTER(Slot, (PVOID)(ULONG_PTR)Index->Base);
        Index = NULL;
    }
    MI_SPIN_RELEASE(&Segment->System->SegmentListLock, OldIrql);

    if (Index != NULL)
    {
        MI_FREE((PVOID)(ULONG_PTR)Index->Base);
        MI_FREE(Index);
    }

    return MiSegmentProtoPresent(Segment, Page);
}

static
VOID
MiSegmentUnlinkChunksLocked(
    _Inout_ PMI_SEGMENT Segment)
{
    PMI_CHUNK_INDEX Index;
    ULONG i;

    ASSERT(Segment != NULL);

    for (Index = Segment->ChunkIndex; Index != NULL; Index = Index->Next)
    {
        if (!Index->Linked)
            continue;
        for (i = 0; i < Index->PageCount; i++)
            RemoveEntryList(&Index->Page[i].Link);
        Index->Linked = FALSE;
    }
}

static
NTSTATUS
MiSegmentRaiseTree(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 LastNumber)
{
    ULONG Height;
    PMI_SEGMENT_NODE Node = MiSegmentRootNode(Segment->ChunkRoot, &Height);

    while (Node == NULL || (LastNumber >> (Height * MI_SEGMENT_NODE_SHIFT)) != 0)
    {
        PMI_SEGMENT_NODE Root = MiSegmentAllocateNode();

        if (Root == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;

        Height++;
        while (Node == NULL && (LastNumber >> (Height * MI_SEGMENT_NODE_SHIFT)) != 0)
            Height++;
        MI_ASSERT(Height <= MI_SEGMENT_HEIGHT_MASK);

        Root->Slot[0] = Node;
        MI_ATOMIC_WRITE_POINTER(&Segment->ChunkRoot, (PVOID)((ULONG_PTR)Root | Height));
        Node = Root;
    }

    return STATUS_SUCCESS;
}

static
NTSTATUS
MiSegmentGrow(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 NewPageCount)
{
    ULONG64 Number;
    ULONG64 Page;
    NTSTATUS Status;

    MI_ASSERT(NewPageCount != 0 && NewPageCount >= MiSegmentPages(Segment));

    Status = MiSegmentRaiseTree(Segment, MiSegmentChunkNumber(NewPageCount - 1));
    if (!NT_SUCCESS(Status))
        return Status;

    if (MiSegmentSparse(Segment))
    {
        MI_ATOMIC_WRITE64(&Segment->PageCount, (LONG64)NewPageCount);
        return STATUS_SUCCESS;
    }

    for (Page = MiSegmentPages(Segment); Page < NewPageCount; Page = MiSegmentNextChunkPage(Page))
    {
        PVOID volatile *Slot;
        PMI_CHUNK_INDEX Index;

        Number = MiSegmentChunkNumber(Page);
        Slot = MiSegmentChunkSlot(Segment, Number, TRUE, NULL);
        if (Slot == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        if (*Slot != NULL)
            continue;

        Index = MiSegmentAllocateChunk(Segment, Number, FALSE);
        if (Index == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;

        Index->Next = Segment->ChunkIndex;
        Segment->ChunkIndex = Index;
        MI_ATOMIC_WRITE_POINTER(Slot, (PVOID)(ULONG_PTR)Index->Base);
    }

    for (Page = MiSegmentPages(Segment); Page < NewPageCount; Page++)
        MiArchPteWrite(MiSegmentProto(Segment, Page), MiSegmentDefaultProto(Segment, Page));

    MI_ATOMIC_WRITE64(&Segment->PageCount, (LONG64)NewPageCount);
    return STATUS_SUCCESS;
}

static
BOOLEAN
MiSegmentChargeCommit(
    _Inout_ PMI_SEGMENT Segment,
    _In_ LONG64 Pages)
{
    if (!MiChargeSystemCommit(Segment->System, Pages, TRUE))
        return FALSE;

    Segment->CommitCharge += Pages;
    return TRUE;
}

static
VOID
MiSegmentReturnCommit(
    _Inout_ PMI_SEGMENT Segment,
    _In_ LONG64 Pages)
{
    MI_ASSERT(Pages >= 0 && Pages <= Segment->CommitCharge);
    Segment->CommitCharge -= Pages;
    MI_ATOMIC_ADD64(&Segment->System->CommittedPages, -Pages);
}

static
MI_PTE
MiSegmentSettledOriginalPte(
    _In_ PMI_SYSTEM System,
    _In_ ULONG Frame,
    _In_ PMI_PTE Proto)
{
    PMI_PFN Entry = &System->Pfn.Pfn[Frame];

    for (;;)
    {
        KIRQL OldIrql = MiPfnLock(&System->Pfn, Frame);
        MI_PTE OriginalPte = Entry->OriginalPte;
        BOOLEAN Busy = (BOOLEAN)((MI_PFN_FLAGS(Entry) & MI_PFN_FLAG_IN_FLIGHT) != 0);

        MI_ASSERT(Entry->PteAddress == (ULONG64)(ULONG_PTR)Proto);
        MI_ASSERT(Entry->State == MiPageActive && Entry->ReferenceCount != 0);
        MiPfnUnlock(&System->Pfn, Frame, OldIrql);
        if (!Busy)
            return OriginalPte;
        MI_PAUSE();
    }
}

/* Pages that come from the file while Segment->Lock is free: a file system lock orders before that one */
typedef struct _MI_FILE_READ
{
    LIST_ENTRY Link;
    ULONG64 First;
    ULONG64 Last;
    BOOLEAN Stale;
} MI_FILE_READ, *PMI_FILE_READ;

static
VOID
MiSegmentBeginFileRead(
    _Inout_ PMI_SEGMENT Segment,
    _Out_ PMI_FILE_READ Read,
    _In_ ULONG64 First,
    _In_ ULONG Count)
{
    KIRQL OldIrql;

    MI_ASSERT(Segment->Kind == MiSegmentDataFile);
    MI_ASSERT(Segment->CachedData == NULL);
    MI_ASSERT(Count != 0);
    Read->First = First;
    Read->Last = First + Count;
    Read->Stale = FALSE;
    MI_SPIN_ACQUIRE(&Segment->ReadsLock, &OldIrql);
    InsertTailList(&Segment->Reads, &Read->Link);
    MI_SPIN_RELEASE(&Segment->ReadsLock, OldIrql);
    MI_MUTEX_RELEASE(&Segment->Lock);
}

/* FALSE where the file has changed since the read began */
static
BOOLEAN
MiSegmentEndFileRead(
    _Inout_ PMI_SEGMENT Segment,
    _Inout_ PMI_FILE_READ Read)
{
    KIRQL OldIrql;

    MI_MUTEX_ACQUIRE(&Segment->Lock);
    MI_SPIN_ACQUIRE(&Segment->ReadsLock, &OldIrql);
    MI_ASSERT(Read->Link.Flink->Blink == &Read->Link);
    MI_ASSERT(Read->Link.Blink->Flink == &Read->Link);
    RemoveEntryList(&Read->Link);
    MI_SPIN_RELEASE(&Segment->ReadsLock, OldIrql);
    return (BOOLEAN)!Read->Stale;
}

static
VOID
MiSegmentFileChanged(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 First,
    _In_ ULONG64 Last)
{
    PLIST_ENTRY Link;
    KIRQL OldIrql;

    MI_SPIN_ACQUIRE(&Segment->ReadsLock, &OldIrql);
    for (Link = Segment->Reads.Flink; Link != &Segment->Reads; Link = Link->Flink)
    {
        PMI_FILE_READ Read = CONTAINING_RECORD(Link, MI_FILE_READ, Link);

        MI_ASSERT(Read->First < Read->Last);
        if (Read->First < Last && First < Read->Last)
            Read->Stale = TRUE;
    }
    MI_SPIN_RELEASE(&Segment->ReadsLock, OldIrql);
}

static
VOID
MiSegmentForgetWriteLocks(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG Frame)
{
    PMI_PFN_DATABASE Db = &Segment->System->Pfn;
    KIRQL OldIrql = MiPfnLock(Db, Frame);

    if ((MI_PFN_FLAGS(&Db->Pfn[Frame]) & MI_PFN_FLAG_PROTOTYPE) && Db->Pfn[Frame].WriteLocks != 0)
    {
        Db->Pfn[Frame].WriteLocks = 0;
        MiAdjustSegmentCount(&Segment->WriteLockedPages, -1);
    }
    MiPfnUnlock(Db, Frame, OldIrql);
}

/* Without Wait, a page that is being written stays where it is */
static
BOOLEAN
MiSegmentDiscardPageEx(
    _Inout_ PMI_SEGMENT Segment,
    _Inout_ PMI_PTE Proto,
    _In_ BOOLEAN Wait)
{
    PMI_SYSTEM System = Segment->System;

    for (;;)
    {
        MI_PTE Pte = MiArchPteRead(Proto);
        MI_SOFT_KIND Kind = MiSoftKind(Pte);
        MI_PTE OriginalPte;
        ULONG Frame;

        if (Kind == MiSoftPageFile)
        {
            PMI_PAGEFILE PageFile = MiSystemGetPageFile(System);

            if (PageFile != NULL)
                MiPageFileReleaseSlot(PageFile, MiSoftValue(Pte));

            MiArchPteWrite(Proto, MiSoftMake(MiSoftDemandZero, MiSoftProtection(Pte), 0));
            return TRUE;
        }

        if (Kind != MiSoftTransition)
            return TRUE;

        Frame = (ULONG)MiSoftValue(Pte);
        if (!MiPfnReactivate(&System->Pfn, Frame, (ULONG64)(ULONG_PTR)Proto))
            continue;

        /* The writer takes pages from the lists only, so this one stays idle when it is idle now */
        if (!Wait && (MI_PFN_FLAGS(&System->Pfn.Pfn[Frame]) & MI_PFN_FLAG_IN_FLIGHT) != 0)
        {
            MiPfnShareDecrement(&System->Pfn, Frame, FALSE);
            return FALSE;
        }

        OriginalPte = MiSegmentSettledOriginalPte(System, Frame, Proto);
        if (MiSoftKind(OriginalPte) == MiSoftPageFile)
            MiArchPteWrite(Proto, MiSoftMake(MiSoftDemandZero, MiSoftProtection(Pte), 0));
        else
            MiArchPteWrite(Proto, OriginalPte);

        MiSegmentForgetWriteLocks(Segment, Frame);
        MiReleasePageBacking(System, Frame);
        MiPfnShareDecrement(&System->Pfn, Frame, TRUE);
        return TRUE;
    }
}

static
VOID
MiSegmentDiscardPage(
    _Inout_ PMI_SEGMENT Segment,
    _Inout_ PMI_PTE Proto)
{
    MiSegmentDiscardPageEx(Segment, Proto, TRUE);
}

static
VOID
MiSegmentWaitForWriters(
    _Inout_ PMI_SEGMENT Segment)
{
    PMI_SYSTEM System = Segment->System;
    ULONG64 Page;

    for (Page = 0; Page < MiSegmentPages(Segment); Page++)
    {
        PMI_PTE Proto = MiSegmentProtoPresent(Segment, Page);

        if (Proto == NULL)
        {
            Page = MiSegmentSkipAbsent(Segment, Page) - 1;
            continue;
        }

        for (;;)
        {
            MI_PTE Pte = MiArchPteRead(Proto);
            PMI_PFN Entry;
            BOOLEAN Busy;
            KIRQL OldIrql;

            if (MiSoftKind(Pte) != MiSoftTransition)
                break;

            Entry = &System->Pfn.Pfn[MiSoftValue(Pte)];
            OldIrql = MiPfnLock(&System->Pfn, (ULONG)MiSoftValue(Pte));
            Busy = (BOOLEAN)(Entry->PteAddress == (ULONG64)(ULONG_PTR)Proto && (MI_PFN_FLAGS(Entry) & MI_PFN_FLAG_IN_FLIGHT));
            MiPfnUnlock(&System->Pfn, (ULONG)MiSoftValue(Pte), OldIrql);

            if (!Busy)
                break;

            MI_PAUSE();
        }
    }
}

static
VOID
MiSegmentDelete(
    _Inout_ PMI_SEGMENT Segment,
    _In_ BOOLEAN Listed)
{
    PMI_SYSTEM System = Segment->System;
    BOOLEAN Created = Listed;
    PMI_SEGMENT_NODE Node;
    ULONG Height;
    ULONG64 Page;

    if (Segment->Kind == MiSegmentDataFile &&
        (Segment->FileOps.Write != NULL || Segment->FileOps.WriteFrames != NULL))
    {
        MiSegmentFlush(Segment, 0, MiSegmentSize(Segment));
        MiSegmentWaitForWriters(Segment);
        MiSegmentFlush(Segment, 0, MiSegmentSize(Segment));
    }

    while (Listed)
    {
        KIRQL OldIrql;

        MI_SPIN_ACQUIRE(&System->SegmentListLock, &OldIrql);
        if (Segment->ActiveWriters == 0)
        {
            RemoveEntryList(&Segment->SystemLink);
            MiSegmentUnlinkChunksLocked(Segment);
            Listed = FALSE;
        }
        MI_SPIN_RELEASE(&System->SegmentListLock, OldIrql);

        if (Listed)
            MI_PAUSE();
    }

    MI_MUTEX_ACQUIRE(&Segment->Lock);

    for (Page = 0; Page < MiSegmentPages(Segment); Page++)
    {
        PMI_PTE Proto = MiSegmentProtoPresent(Segment, Page);

        if (Proto == NULL)
        {
            Page = MiSegmentSkipAbsent(Segment, Page) - 1;
            continue;
        }

        if (Segment->LargeFrames != NULL && MiSoftKind(MiArchPteRead(Proto)) == MiSoftResident)
        {
            MiPfnShareDecrement(&System->Pfn, (ULONG)MiSoftValue(MiArchPteRead(Proto)), TRUE);
            MiArchPteWrite(Proto, 0);
        }
        else
        {
            MI_ASSERT(MiSoftKind(MiArchPteRead(Proto)) != MiSoftResident);
            MiSegmentDiscardPage(Segment, Proto);
        }
    }

    MI_MUTEX_RELEASE(&Segment->Lock);

    MI_ATOMIC_ADD64(&Segment->System->CommittedPages, -Segment->CommitCharge);

    while (Segment->ChunkIndex != NULL)
    {
        PMI_CHUNK_INDEX Index = Segment->ChunkIndex;

        MI_ASSERT(!Index->Linked);
        Segment->ChunkIndex = Index->Next;
        MI_FREE((PVOID)(ULONG_PTR)Index->Base);
        MI_FREE(Index);
    }

    Node = MiSegmentRootNode(Segment->ChunkRoot, &Height);
    if (Node != NULL)
        MiSegmentFreeNodes(Node, Height);

    if (Segment->Layout != NULL)
        MI_FREE(Segment->Layout);
    if (Segment->LargeFrames != NULL)
        MI_FREE(Segment->LargeFrames);

    if (Created && Segment->FileOps.Release != NULL)
        Segment->FileOps.Release(Segment->FileContext);

    if (Segment->CfgEntries)
        MI_FREE(Segment->CfgEntries);
    if (Segment->Fixups != NULL)
        MiDeleteImageFixups(Segment->Fixups);
    MiResetDeleteSegment(Segment);
    MI_FREE(Segment);
}

static
NTSTATUS
MiSegmentCreateEx(
    _Inout_ PMI_SYSTEM System,
    _In_ UCHAR Kind,
    _In_ ULONG64 SizeInBytes,
    _In_ ULONG Protection,
    _In_opt_ PMI_FILE_OPS FileOps,
    _In_opt_ PVOID FileContext,
    _In_opt_ PMI_SEGMENT_LAYOUT Layout,
    _In_ ULONG LayoutCount,
    _In_ BOOLEAN Reserved,
    _Out_ PMI_SEGMENT *SegmentOut)
{
    ULONG64 PageCount = MI_PAGE_ALIGN_UP(SizeInBytes) >> PAGE_SHIFT;
    PMI_SEGMENT Segment;
    NTSTATUS Status;
    KIRQL OldIrql;
    ULONG i;

    *SegmentOut = NULL;

    if (SizeInBytes == 0 || PageCount > MI_MAXIMUM_SEGMENT_PAGES)
        return STATUS_SECTION_TOO_BIG;

    if (!MI_PROT_IS_ACCESSIBLE(Protection))
        return STATUS_INVALID_PAGE_PROTECTION;

    if (MI_PROT_CACHE(Protection) != 0 && Kind != MiSegmentPageFileBacked)
        return STATUS_NOT_SUPPORTED;

    if (Kind != MiSegmentPageFileBacked && (FileOps == NULL || FileOps->Read == NULL))
        return STATUS_INVALID_PARAMETER;

    if (Kind == MiSegmentImage && (Layout == NULL || LayoutCount == 0))
        return STATUS_INVALID_PARAMETER;

    Segment = MI_ALLOCATE(sizeof(*Segment));
    if (Segment == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(Segment, sizeof(*Segment));
    Segment->System = System;
    Segment->Kind = Kind;
    Segment->Reserved = Reserved;
    Segment->Protection = (Protection & MI_PROT_ACCESS_MASK) | MI_PROT_CACHE(Protection);
    MI_ATOMIC_WRITE64(&Segment->SizeInBytes, (LONG64)SizeInBytes);
    Segment->ReferenceCount = 1;
    Segment->FileContext = FileContext;
    MI_MUTEX_INIT(&Segment->Lock);
    MiResetInitializeSegment(Segment);
    MI_MUTEX_INIT(&Segment->FlushLock);
    InitializeListHead(&Segment->PendingReads);
    InitializeListHead(&Segment->ReadDrains);
    MI_SPIN_INIT(&Segment->ReadsLock);
    InitializeListHead(&Segment->Reads);

    if (FileOps != NULL)
        Segment->FileOps = *FileOps;

    if (Kind == MiSegmentPageFileBacked && !Reserved && !MiSegmentChargeCommit(Segment, (LONG64)PageCount))
    {
        MI_FREE(Segment);
        return STATUS_COMMITMENT_LIMIT;
    }

    Status = MiSegmentGrow(Segment, PageCount);
    if (!NT_SUCCESS(Status))
    {
        MiSegmentDelete(Segment, FALSE);
        return Status;
    }

    if (Kind == MiSegmentImage)
    {
        Segment->Layout = MI_ALLOCATE(LayoutCount * sizeof(MI_SEGMENT_LAYOUT));
        if (Segment->Layout == NULL)
        {
            MiSegmentDelete(Segment, FALSE);
            return STATUS_INSUFFICIENT_RESOURCES;
        }

        RtlCopyMemory(Segment->Layout, Layout, LayoutCount * sizeof(MI_SEGMENT_LAYOUT));
        Segment->LayoutCount = LayoutCount;
    }

    for (i = 0; i < LayoutCount && Kind == MiSegmentImage; i++)
    {
        ULONG64 Page;

        if (Layout[i].FirstPage + Layout[i].PageCount > PageCount ||
            Layout[i].FileBytes > (Layout[i].PageCount << PAGE_SHIFT) ||
            (Layout[i].FileOffset & ((1u << MI_SECTOR_SHIFT) - 1)))
        {
            MiSegmentDelete(Segment, FALSE);
            return STATUS_INVALID_PARAMETER;
        }

        for (Page = 0; Page < Layout[i].PageCount; Page++)
        {
            ULONG PageProtection = Layout[i].Protection & MI_PROT_ACCESS_MASK;

            if (MI_PROT_IS_WRITABLE(PageProtection))
                PageProtection = MI_PROT_IS_EXECUTE(PageProtection) ? MI_PROT_EXECUTE_WRITECOPY : MI_PROT_WRITECOPY;

            MiArchPteWrite(MiSegmentProto(Segment, Layout[i].FirstPage + Page),
                           ((Page << PAGE_SHIFT) < Layout[i].FileBytes)
                               ? MiSoftMake(MiSoftSubsection, PageProtection,
                                            (Layout[i].FileOffset + (Page << PAGE_SHIFT)) >> MI_SECTOR_SHIFT)
                               : MiSoftMake(MiSoftDemandZero, PageProtection, 0));
        }
    }

    MI_SPIN_ACQUIRE(&System->SegmentListLock, &OldIrql);
    InsertTailList(&System->SegmentList, &Segment->SystemLink);
    MiSegmentLinkChunksLocked(Segment);
    MI_SPIN_RELEASE(&System->SegmentListLock, OldIrql);

    *SegmentOut = Segment;
    return STATUS_SUCCESS;
}

NTSTATUS
MiSegmentCreate(
    _Inout_ PMI_SYSTEM System,
    _In_ UCHAR Kind,
    _In_ ULONG64 SizeInBytes,
    _In_ ULONG Protection,
    _In_opt_ PMI_FILE_OPS FileOps,
    _In_opt_ PVOID FileContext,
    _In_opt_ PMI_SEGMENT_LAYOUT Layout,
    _In_ ULONG LayoutCount,
    _Out_ PMI_SEGMENT *SegmentOut)
{
    return MiSegmentCreateEx(System, Kind, SizeInBytes, Protection, FileOps, FileContext, Layout, LayoutCount, FALSE,
                             SegmentOut);
}

NTSTATUS
MiSegmentCreateReserved(
    _Inout_ PMI_SYSTEM System,
    _In_ ULONG64 SizeInBytes,
    _In_ ULONG Protection,
    _In_opt_ PMI_FILE_OPS FileOps,
    _In_opt_ PVOID FileContext,
    _Out_ PMI_SEGMENT *SegmentOut)
{
    return MiSegmentCreateEx(System, MiSegmentPageFileBacked, SizeInBytes, Protection, FileOps, FileContext, NULL, 0,
                             TRUE, SegmentOut);
}

NTSTATUS
MiSegmentCommitPages(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 FirstPage,
    _In_ ULONG64 PageCount)
{
    NTSTATUS Status = STATUS_SUCCESS;
    LONG64 Needed = 0;
    ULONG64 Last;
    ULONG64 Page;

    if (Segment->Kind != MiSegmentPageFileBacked || !Segment->Reserved)
        return STATUS_SUCCESS;

    MI_MUTEX_ACQUIRE(&Segment->Lock);

    Last = MiSegmentPages(Segment);
    if (FirstPage < Last && PageCount < Last - FirstPage)
        Last = FirstPage + PageCount;

    for (Page = FirstPage; Page < Last; Page++)
    {
        PMI_PTE Proto = MiSegmentProtoPresent(Segment, Page);

        if (Proto == NULL)
        {
            ULONG64 Next = MiSegmentSkipAbsent(Segment, Page);

            if (Next > Last)
                Next = Last;
            Needed += (LONG64)(Next - Page);
            Page = Next - 1;
        }
        else if (MiSoftKind(MiArchPteRead(Proto)) == MiSoftDecommitted)
        {
            Needed++;
        }
    }

    if (Needed != 0 && !MiSegmentChargeCommit(Segment, Needed))
        Status = STATUS_COMMITMENT_LIMIT;

    for (Page = FirstPage; Page < Last && NT_SUCCESS(Status); Page = MiSegmentNextChunkPage(Page))
    {
        if (MiSegmentProtoEnsure(Segment, Page) == NULL)
        {
            MiSegmentReturnCommit(Segment, Needed);
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
    }

    if (NT_SUCCESS(Status))
    {
        for (Page = FirstPage; Page < Last; Page++)
        {
            PMI_PTE Proto = MiSegmentProto(Segment, Page);
            MI_PTE Pte = MiArchPteRead(Proto);

            if (MiSoftKind(Pte) == MiSoftDecommitted)
                MiArchPteWrite(Proto, MiSoftMake(MiSoftDemandZero, MiSoftProtection(Pte), 0));
        }
    }

    MI_MUTEX_RELEASE(&Segment->Lock);
    return Status;
}

NTSTATUS
MiSegmentCreateLarge(PMI_SYSTEM System, ULONG64 SizeInBytes, ULONG Protection,
                      PMI_FILE_OPS FileOps, PVOID FileContext, PMI_SEGMENT *SegmentOut)
{
    ULONG64 Large = System->Arch->LargePageSize, Count, Block;
    ULONG Pages;
    PMI_SEGMENT Segment;
    NTSTATUS Status;

    *SegmentOut = NULL;
    if (!System->Arch->SupportsLargePages || Large == 0 || System->Arch->LargePageLevel == 0)
        return STATUS_NOT_SUPPORTED;
    if (SizeInBytes == 0 || (SizeInBytes & (Large - 1)) != 0)
        return STATUS_INVALID_PARAMETER;
    if (!MI_PROT_IS_ACCESSIBLE(Protection) || MI_PROT_IS_COPY(Protection) || MI_PROT_IS_GUARD(Protection))
        return STATUS_INVALID_PAGE_PROTECTION;
    Count = SizeInBytes / Large;
    if (Count > (~(SIZE_T)0) / sizeof(ULONG))
        return STATUS_SECTION_TOO_BIG;
    Status = MiSegmentCreate(System, MiSegmentPageFileBacked, SizeInBytes, Protection,
                             NULL, NULL, NULL, 0, &Segment);
    if (!NT_SUCCESS(Status))
        return Status;
    Segment->LargeFrames = MI_ALLOCATE((SIZE_T)Count * sizeof(ULONG));
    if (Segment->LargeFrames == NULL)
    {
        MiSegmentDereferenceAndClose(Segment);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Pages = (ULONG)(Large >> PAGE_SHIFT);
    for (Block = 0; Block < Count; Block++)
    {
        ULONG Frame = MiPfnAllocateContiguous(&System->Pfn, Pages, 0, System->Pfn.FrameCount - 1, Pages);
        ULONG i;

        if (Frame == MI_FRAME_INVALID)
        {
            MiSegmentDereferenceAndClose(Segment);
            return STATUS_NO_MEMORY;
        }
        Segment->LargeFrames[Block] = Frame;
        for (i = 0; i < Pages; i++)
        {
            PMI_PTE Proto = MiSegmentProto(Segment, Block * Pages + i);
            PVOID Mapping = MiArchMapFrame(Frame + i);

            RtlZeroMemory(Mapping, PAGE_SIZE);
            MiArchUnmapFrame(Mapping);
            if (MI_PROT_LEAF_CACHE(Protection) != 0)
            {
                Status = MiPfnSetCache(&System->Pfn, Frame + i, MI_PROT_LEAF_CACHE(Protection));
                if (!NT_SUCCESS(Status))
                {
                    ULONG Remaining;

                    for (Remaining = i; Remaining < Pages; Remaining++)
                        MiPfnShareDecrement(&System->Pfn, Frame + Remaining, TRUE);
                    MiSegmentDereferenceAndClose(Segment);
                    return Status;
                }
            }
            MiPfnInitializePage(&System->Pfn, Frame + i, (ULONG64)(ULONG_PTR)Proto, 0,
                                MiArchPteRead(Proto), MI_PFN_FLAG_PROTOTYPE);
            MiArchPteWrite(Proto, MiSoftMake(MiSoftResident, Protection, Frame + i));
        }
    }
    if (FileOps != NULL)
        Segment->FileOps = *FileOps;
    Segment->FileContext = FileContext;
    *SegmentOut = Segment;
    return STATUS_SUCCESS;
}

NTSTATUS
MiSegmentAdoptFrame(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page,
    _In_ ULONG Frame)
{
    PMI_SYSTEM System = Segment->System;
    NTSTATUS Status = STATUS_SUCCESS;
    PMI_PTE Proto;
    MI_PTE Pte;

    if (Segment->Kind != MiSegmentPageFileBacked || !MiPfnTracked(&System->Pfn, Frame))
        return STATUS_INVALID_PARAMETER;

    MI_MUTEX_ACQUIRE(&Segment->Lock);

    if (Page >= MiSegmentPages(Segment))
    {
        Status = STATUS_INVALID_PARAMETER;
    }
    else
    {
        Proto = MiSegmentProto(Segment, Page);
        Pte = MiArchPteRead(Proto);

        if (MiSoftKind(Pte) != MiSoftDemandZero)
        {
            Status = STATUS_CONFLICTING_ADDRESSES;
        }
        else
        {
            MiPfnInitializePage(&System->Pfn, Frame, (ULONG64)(ULONG_PTR)Proto, 0, Pte, MI_PFN_FLAG_PROTOTYPE);
            MiPfnSetModified(&System->Pfn, Frame);
            MiArchPteWrite(Proto, MiSoftMake(MiSoftResident, MiSoftProtection(Pte), Frame));
        }
    }

    MI_MUTEX_RELEASE(&Segment->Lock);
    return Status;
}

VOID
MiSegmentReleaseAdoptedFrame(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page)
{
    PMI_PTE Proto = MiSegmentProto(Segment, Page);
    MI_PTE Pte = MiArchPteRead(Proto);

    if (MiSoftKind(Pte) == MiSoftResident)
        MiSegmentReleasePage(Segment, Proto, (ULONG)MiSoftValue(Pte));
}

static
VOID
MiAssertUnusedSegments(
    _In_ PMI_SYSTEM System)
{
    UNREFERENCED_PARAMETER(System);
    MI_ASSERT((System->UnusedSegmentCount == 0) == IsListEmpty(&System->UnusedSegmentList));
    MI_ASSERT(System->UnusedSegmentList.Flink->Blink == &System->UnusedSegmentList);
    MI_ASSERT(System->UnusedSegmentList.Blink->Flink == &System->UnusedSegmentList);
}

static
VOID
MiUnlinkUnusedSegment(
    _Inout_ PMI_SYSTEM System,
    _Inout_ PMI_SEGMENT Segment)
{
    MI_ASSERT(Segment->State == MI_SEGMENT_UNUSED);
    MI_ASSERT(MI_ATOMIC_READ32(&Segment->ReferenceCount) == 0);
    MI_ASSERT(System->UnusedSegmentCount != 0);
    MI_ASSERT(Segment->UnusedLink.Flink->Blink == &Segment->UnusedLink);
    MI_ASSERT(Segment->UnusedLink.Blink->Flink == &Segment->UnusedLink);

    if (System->UnusedSegmentSweep == &Segment->UnusedLink)
        System->UnusedSegmentSweep = Segment->UnusedLink.Flink;
    RemoveEntryList(&Segment->UnusedLink);
    System->UnusedSegmentCount--;
    MiAssertUnusedSegments(System);
}

VOID
MiSegmentReference(
    _Inout_ PMI_SEGMENT Segment)
{
    LONG Previous = MI_ATOMIC_ADD32(&Segment->ReferenceCount, 1);

    MI_ASSERT(Previous > 0 && Previous < 0x7fffffff);
    UNREFERENCED_PARAMETER(Previous);
}

BOOLEAN
MiSegmentTryReference(
    _Inout_ PMI_SEGMENT Segment)
{
    PMI_SYSTEM System = Segment->System;
    KIRQL OldIrql;

    for (;;)
    {
        LONG Count = MI_ATOMIC_READ32(&Segment->ReferenceCount);

        MI_ASSERT(Count >= 0 && Count < 0x7fffffff);
        if (Count != 0)
        {
            if (MI_ATOMIC_CAS32(&Segment->ReferenceCount, Count + 1, Count) == Count)
                return TRUE;

            continue;
        }

        MI_SPIN_ACQUIRE(&System->SegmentListLock, &OldIrql);
        MiAssertUnusedSegments(System);

        if (Segment->State == MI_SEGMENT_UNUSED)
        {
            MiUnlinkUnusedSegment(System, Segment);
            Segment->State = MI_SEGMENT_ACTIVE;
            Segment->DeleteWhenIdle = FALSE;
            MI_ATOMIC_ADD32(&Segment->ReferenceCount, 1);
            MI_SPIN_RELEASE(&System->SegmentListLock, OldIrql);
            MI_ATOMIC_ADD64(&System->UnusedSegmentHits, 1);
            return TRUE;
        }

        if (Segment->State == MI_SEGMENT_DELETING)
        {
            MI_SPIN_RELEASE(&System->SegmentListLock, OldIrql);
            return FALSE;
        }

        MI_SPIN_RELEASE(&System->SegmentListLock, OldIrql);
        MI_PAUSE();
    }
}

static
BOOLEAN
MiSegmentFindFrame(
    _Inout_ PMI_SEGMENT Segment,
    _Inout_ PULONG64 Page,
    _In_ ULONG64 MaximumSteps)
{
    if (MiSegmentIsResident(Segment, Segment->HeldPage << PAGE_SHIFT, PAGE_SIZE))
        return TRUE;

    for (; *Page < MiSegmentPages(Segment) && MaximumSteps != 0; MaximumSteps--)
    {
        PMI_PTE Proto = MiSegmentProtoPresent(Segment, *Page);
        MI_SOFT_KIND Kind;

        if (Proto == NULL)
        {
            *Page = MiSegmentSkipAbsent(Segment, *Page);
            continue;
        }

        Kind = MiSoftKind(MiArchPteRead(Proto));
        if (Kind == MiSoftResident || Kind == MiSoftTransition)
        {
            Segment->HeldPage = *Page;
            return TRUE;
        }

        (*Page)++;
    }

    return FALSE;
}

BOOLEAN
MiSegmentHoldsFrames(
    _Inout_ PMI_SEGMENT Segment)
{
    ULONG64 Page = 0;
    BOOLEAN Holds;

    MI_MUTEX_ACQUIRE(&Segment->Lock);
    Holds = MiSegmentFindFrame(Segment, &Page, ~0ULL);
    MI_MUTEX_RELEASE(&Segment->Lock);
    return Holds;
}

static
BOOLEAN
MiSegmentRelease(
    _Inout_ PMI_SEGMENT Segment,
    _In_ BOOLEAN AllowCache,
    _In_ BOOLEAN CloseLater,
    _Out_opt_ PMI_SEGMENT *DeferredDelete)
{
    PMI_SYSTEM System = Segment->System;
    PMI_SEGMENT Victim = NULL;
    BOOLEAN Closed = FALSE;
    BOOLEAN Exceeded = FALSE;
    BOOLEAN FileBacked;
    BOOLEAN Cacheable;
    KIRQL OldIrql;

    if (DeferredDelete != NULL)
        *DeferredDelete = NULL;

    for (;;)
    {
        LONG Count = MI_ATOMIC_READ32(&Segment->ReferenceCount);

        MI_ASSERT(Count > 0);
        if (Count <= 1)
            break;

        if (MI_ATOMIC_CAS32(&Segment->ReferenceCount, Count - 1, Count) == Count)
            return FALSE;
    }

    FileBacked = AllowCache && System->UnusedSegmentLimit != 0 && Segment->Kind != MiSegmentPageFileBacked &&
                 Segment->FileOps.Release != NULL;
    Cacheable = FileBacked && MiSegmentHoldsFrames(Segment);

    MI_SPIN_ACQUIRE(&System->SegmentListLock, &OldIrql);
    MiAssertUnusedSegments(System);
    MI_ASSERT(MI_ATOMIC_READ32(&Segment->ReferenceCount) > 0);

    if (MI_ATOMIC_ADD32(&Segment->ReferenceCount, -1) - 1 != 0)
    {
        MI_SPIN_RELEASE(&System->SegmentListLock, OldIrql);
        return FALSE;
    }

    MI_ASSERT(Segment->State == MI_SEGMENT_ACTIVE);
    MI_ASSERT(!Segment->DeleteWhenIdle);
    if (Cacheable && !Segment->CloseWhenUnused && System->UnusedSegmentLimit != 0)
    {
        Segment->State = MI_SEGMENT_UNUSED;
        InsertTailList(&System->UnusedSegmentList, &Segment->UnusedLink);
        System->UnusedSegmentCount++;
        Exceeded = System->UnusedSegmentCount > System->UnusedSegmentLimit;
    }
    else if (FileBacked && (CloseLater || !Segment->CloseWhenUnused) && System->UnusedSegmentLimit != 0 &&
             System->UnusedSegmentsExceeded != NULL)
    {
        Segment->State = MI_SEGMENT_UNUSED;
        Segment->DeleteWhenIdle = TRUE;
        InsertHeadList(&System->UnusedSegmentList, &Segment->UnusedLink);
        System->UnusedSegmentCount++;
        Exceeded = TRUE;
    }
    else
    {
        Segment->State = MI_SEGMENT_DELETING;
        Victim = Segment;
        Closed = TRUE;
    }

    MiAssertUnusedSegments(System);
    MI_SPIN_RELEASE(&System->SegmentListLock, OldIrql);

    if (Exceeded && System->UnusedSegmentsExceeded != NULL)
        System->UnusedSegmentsExceeded(System);

    if (DeferredDelete != NULL)
        *DeferredDelete = Victim;
    else if (Victim != NULL)
        MiSegmentDelete(Victim, TRUE);

    return Closed;
}

VOID
MiSegmentDereference(
    _Inout_ PMI_SEGMENT Segment)
{
    MiSegmentRelease(Segment, TRUE, FALSE, NULL);
}

/* The caller may hold file system locks that the close of the file needs */
VOID
MiSegmentDereferenceCloseLater(
    _Inout_ PMI_SEGMENT Segment)
{
    MiSegmentRelease(Segment, TRUE, TRUE, NULL);
}

BOOLEAN
MiSegmentDereferenceAndClose(
    _Inout_ PMI_SEGMENT Segment)
{
    return MiSegmentRelease(Segment, FALSE, FALSE, NULL);
}

/* The pages behind the cut are only dropped with the last reference: others may have written them since */
VOID
MiSegmentDereferenceAndCut(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset)
{
    PMI_SEGMENT Victim;

    MI_ASSERT((Offset & (PAGE_SIZE - 1)) == 0);
    MiSegmentRelease(Segment, FALSE, FALSE, &Victim);
    if (Victim == NULL)
        return;

    MiSegmentPurge(Victim, Offset, 0);
    MiSegmentDelete(Victim, TRUE);
}

VOID
MiSegmentCloseWhenUnused(
    _Inout_ PMI_SEGMENT Segment)
{
    PMI_SYSTEM System = Segment->System;
    KIRQL OldIrql;

    MI_SPIN_ACQUIRE(&System->SegmentListLock, &OldIrql);
    MI_ASSERT(Segment->State == MI_SEGMENT_ACTIVE);
    MI_ASSERT(MI_ATOMIC_READ32(&Segment->ReferenceCount) > 0);
    Segment->CloseWhenUnused = TRUE;
    MI_SPIN_RELEASE(&System->SegmentListLock, OldIrql);
}

ULONG
MiSegmentPurgeUnused(
    _Inout_ PMI_SYSTEM System,
    _In_ ULONG MaximumCount)
{
    ULONG Purged = 0;

    while (Purged < MaximumCount)
    {
        PMI_SEGMENT Victim = NULL;
        KIRQL OldIrql;

        MI_SPIN_ACQUIRE(&System->SegmentListLock, &OldIrql);
        MiAssertUnusedSegments(System);

        if (!IsListEmpty(&System->UnusedSegmentList))
        {
            Victim = CONTAINING_RECORD(System->UnusedSegmentList.Flink, MI_SEGMENT, UnusedLink);
            MiUnlinkUnusedSegment(System, Victim);
            Victim->State = MI_SEGMENT_DELETING;
        }

        MI_SPIN_RELEASE(&System->SegmentListLock, OldIrql);

        if (Victim == NULL)
            break;

        MiSegmentDelete(Victim, TRUE);
        Purged++;
    }

    return Purged;
}

static
ULONG
MiSegmentSweepUnused(
    _Inout_ PMI_SYSTEM System)
{
    LONG64 Repurposed = MI_ATOMIC_READ64(&System->Pfn.Repurposed);
    PMI_SEGMENT Scanned = NULL;
    ULONG64 Page = 0;
    ULONG Swept = 0;
    KIRQL OldIrql;

    if (Repurposed - System->UnusedSegmentSweepMark <= MI_PEEK(System->UnusedSegmentCount) / MI_UNUSED_SWEEP_SHARE)
        return 0;

    MI_SPIN_ACQUIRE(&System->SegmentListLock, &OldIrql);
    MI_ASSERT(System->UnusedSegmentSweep == NULL);
    System->UnusedSegmentSweepMark = Repurposed;
    System->UnusedSegmentSweep = System->UnusedSegmentList.Flink;

    while (System->UnusedSegmentSweep != &System->UnusedSegmentList)
    {
        PMI_SEGMENT Segment = CONTAINING_RECORD(System->UnusedSegmentSweep, MI_SEGMENT, UnusedLink);
        PMI_SEGMENT Victim = NULL;

        if (Segment != Scanned)
        {
            Scanned = Segment;
            Page = 0;
        }

        if (MiSegmentFindFrame(Segment, &Page, MI_UNUSED_SCAN_PAGES))
        {
            System->UnusedSegmentSweep = Segment->UnusedLink.Flink;
        }
        else if (Page >= MiSegmentPages(Segment))
        {
            Victim = Segment;
            MiUnlinkUnusedSegment(System, Victim);
            Victim->State = MI_SEGMENT_DELETING;
        }

        MI_SPIN_RELEASE(&System->SegmentListLock, OldIrql);

        if (Victim != NULL)
        {
            Scanned = NULL;
            MiSegmentDelete(Victim, TRUE);
            Swept++;
        }

        MI_SPIN_ACQUIRE(&System->SegmentListLock, &OldIrql);
    }

    System->UnusedSegmentSweep = NULL;
    MI_SPIN_RELEASE(&System->SegmentListLock, OldIrql);
    return Swept;
}

ULONG
MiSegmentTrimUnused(
    _Inout_ PMI_SYSTEM System)
{
    ULONG Trimmed = 0;
    ULONG Shed = 0;

    if (MiPfnAvailablePages(&System->Pfn) < System->LowMemoryPages)
        Shed = MI_PEEK(System->UnusedSegmentCount) / MI_UNUSED_SHED_SHARE + 1;

    for (;;)
    {
        PMI_SEGMENT Victim = NULL;
        KIRQL OldIrql;

        MI_SPIN_ACQUIRE(&System->SegmentListLock, &OldIrql);
        MiAssertUnusedSegments(System);

        if (!IsListEmpty(&System->UnusedSegmentList))
        {
            Victim = CONTAINING_RECORD(System->UnusedSegmentList.Flink, MI_SEGMENT, UnusedLink);
            if (System->UnusedSegmentCount <= System->UnusedSegmentLimit && !Victim->DeleteWhenIdle && Trimmed >= Shed)
                Victim = NULL;
        }

        if (Victim != NULL)
        {
            MiUnlinkUnusedSegment(System, Victim);
            Victim->State = MI_SEGMENT_DELETING;
        }

        MI_SPIN_RELEASE(&System->SegmentListLock, OldIrql);

        if (Victim == NULL)
            break;

        MiSegmentDelete(Victim, TRUE);
        Trimmed++;
    }

    return Trimmed + MiSegmentSweepUnused(System);
}

static
PMI_SEGMENT
MiSegmentFindPrototypeLocked(
    _In_ PMI_SYSTEM System,
    _In_ ULONG64 PteAddress,
    _Out_ PULONG64 Page)
{
    PLIST_ENTRY Bucket = MiSegmentChunkBucket(System, PteAddress >> PAGE_SHIFT);
    PLIST_ENTRY Link;

    for (Link = Bucket->Flink; Link != Bucket; Link = Link->Flink)
    {
        PMI_CHUNK_INDEX Index = CONTAINING_RECORD(Link, MI_CHUNK_LINK, Link)->Index;

        if (PteAddress >= Index->Base && PteAddress < Index->Base + MiSegmentChunkPages(Index->Number) * sizeof(MI_PTE))
        {
            *Page = MiSegmentChunkFirstPage(Index->Number) + (PteAddress - Index->Base) / sizeof(MI_PTE);
            return Index->Segment;
        }
    }

    *Page = 0;
    return NULL;
}

static
PMI_SEGMENT
MiSegmentFromPrototype(
    _Inout_ PMI_SYSTEM System,
    _In_ ULONG64 PteAddress,
    _Out_ PULONG64 Page)
{
    PMI_SEGMENT Found;
    KIRQL OldIrql;

    MI_SPIN_ACQUIRE(&System->SegmentListLock, &OldIrql);
    Found = MiSegmentFindPrototypeLocked(System, PteAddress, Page);
    if (Found != NULL)
        Found->ActiveWriters++;
    MI_SPIN_RELEASE(&System->SegmentListLock, OldIrql);
    return Found;
}

VOID
MiSegmentWriteLockFrame(
    _Inout_ PMI_SYSTEM System,
    _In_ ULONG Frame)
{
    PMI_PFN Entry = &System->Pfn.Pfn[Frame];
    PMI_SEGMENT Segment;
    ULONG64 Page;
    KIRQL OldIrql;

    MI_ASSERT(MI_PFN_FLAGS(Entry) & MI_PFN_FLAG_LOCK);
    MI_ASSERT(Entry->ReferenceCount != 0);

    if ((MI_PFN_FLAGS(Entry) & (MI_PFN_FLAG_PROTOTYPE | MI_PFN_FLAG_DELETED)) != MI_PFN_FLAG_PROTOTYPE)
        return;

    if (Entry->WriteLocks != 0)
    {
        Entry->WriteLocks++;
        MI_ASSERT(Entry->WriteLocks <= Entry->ReferenceCount);
        return;
    }

    MI_SPIN_ACQUIRE(&System->SegmentListLock, &OldIrql);
    Segment = MiSegmentFindPrototypeLocked(System, Entry->PteAddress, &Page);
    if (Segment != NULL)
    {
        Entry->WriteLocks = 1;
        MiAdjustSegmentCount(&Segment->WriteLockedPages, 1);
    }
    MI_SPIN_RELEASE(&System->SegmentListLock, OldIrql);
}

VOID
MiSegmentWriteUnlockFrame(
    _Inout_ PMI_SYSTEM System,
    _In_ ULONG Frame)
{
    PMI_PFN Entry = &System->Pfn.Pfn[Frame];
    PMI_SEGMENT Segment;
    ULONG64 Page;
    KIRQL OldIrql;

    MI_ASSERT(MI_PFN_FLAGS(Entry) & MI_PFN_FLAG_LOCK);
    MI_ASSERT(Entry->ReferenceCount != 0);

    if (!(MI_PFN_FLAGS(Entry) & MI_PFN_FLAG_PROTOTYPE) || Entry->WriteLocks == 0)
        return;

    if (--Entry->WriteLocks != 0)
        return;

    MI_SPIN_ACQUIRE(&System->SegmentListLock, &OldIrql);
    Segment = MiSegmentFindPrototypeLocked(System, Entry->PteAddress, &Page);
    if (Segment != NULL)
        MiAdjustSegmentCount(&Segment->WriteLockedPages, -1);
    MI_SPIN_RELEASE(&System->SegmentListLock, OldIrql);
}

static
ULONG
MiSegmentPageBytes(
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page,
    _In_ ULONG64 FileOffset)
{
    ULONG64 End = MiSegmentSize(Segment);
    ULONG i;

    if (Segment->Kind == MiSegmentImage)
    {
        for (i = Segment->LayoutCount; i != 0; i--)
        {
            PMI_SEGMENT_LAYOUT Entry = &Segment->Layout[i - 1];
            ULONG64 Done;

            if (Page < Entry->FirstPage || Page - Entry->FirstPage >= Entry->PageCount)
                continue;

            Done = (Page - Entry->FirstPage) << PAGE_SHIFT;
            if (Done >= Entry->FileBytes)
                return 0;
            return (Entry->FileBytes - Done < PAGE_SIZE) ? (ULONG)(Entry->FileBytes - Done) : PAGE_SIZE;
        }
        return 0;
    }

    if (FileOffset >= End)
        return 0;

    return (End - FileOffset < PAGE_SIZE) ? (ULONG)(End - FileOffset) : PAGE_SIZE;
}

static
ULONG
MiSegmentReadBytes(
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page,
    _In_ ULONG64 FileOffset)
{
    ULONG Bytes = MiSegmentPageBytes(Segment, Page, FileOffset);

    if (Bytes != 0 && Segment->Kind != MiSegmentImage && Segment->FileOps.WholePageReads)
        return PAGE_SIZE;
    return Bytes;
}

BOOLEAN
MiImagePageExists(
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page)
{
    MI_ASSERT(Segment->Kind == MiSegmentImage);
    MI_ASSERT(Page < MiSegmentPages(Segment));
    return (BOOLEAN)(MiArchPteRead(MiSegmentProto(Segment, Page)) != 0);
}

static
NTSTATUS
MiSegmentAcquirePage(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page,
    _Inout_ PMI_PTE Proto,
    _In_ BOOLEAN AllowIo,
    _Out_ PULONG FrameOut);

static
VOID
MiSegmentReleasePage(
    _Inout_ PMI_SEGMENT Segment,
    _Inout_ PMI_PTE Proto,
    _In_ ULONG Frame);

static
VOID
MiSegmentLockForRead(
    _Inout_ PMI_SEGMENT Segment)
{
    PMI_SEGMENT Data = NULL;

    if (Segment->Kind == MiSegmentImage && Segment->FileOps.ReferenceData != NULL)
        Data = Segment->FileOps.ReferenceData(Segment->FileContext);

    MI_ASSERT(Data == NULL || Data->Kind == MiSegmentDataFile);
    MI_MUTEX_ACQUIRE(&Segment->Lock);
    MI_ASSERT(Segment->CachedData == NULL);
    /* A data segment never has one and reads the field while its lock is free */
    if (Data != NULL)
        Segment->CachedData = Data;
}

static
VOID
MiSegmentUnlockAfterRead(
    _Inout_ PMI_SEGMENT Segment)
{
    PMI_SEGMENT Data = Segment->CachedData;

    MI_ASSERT(Data == NULL || Segment->Kind == MiSegmentImage);
    if (Data != NULL)
        Segment->CachedData = NULL;
    MI_MUTEX_RELEASE(&Segment->Lock);
    if (Data != NULL)
        MiSegmentDereferenceCloseLater(Data);
}

static
BOOLEAN
MiSegmentIsCached(
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG Bytes)
{
    PMI_SEGMENT Data = Segment->CachedData;

    if (Data == NULL || Offset > MiSegmentSize(Data) || Bytes > MiSegmentSize(Data) - Offset)
        return FALSE;
    return MiSegmentIsResident(Data, Offset, Bytes);
}

static
BOOLEAN
MiSegmentCopyCached(
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG Bytes,
    _Out_writes_bytes_(Bytes) PVOID Buffer)
{
    PMI_SEGMENT Data = Segment->CachedData;
    ULONG Done = 0;

    MI_ASSERT(Bytes != 0);
    MI_ASSERT(Bytes <= PAGE_SIZE);
    /* The image header uses the single-page normalization callback. */
    if (Offset == 0 || !MiSegmentIsCached(Segment, Offset, Bytes))
        return FALSE;

    /* An image segment lock orders before the lock of its data segment. */
    MI_ASSERT(Data != Segment);
    MI_MUTEX_ACQUIRE(&Data->Lock);
    while (Done < Bytes)
    {
        ULONG64 Page = (Offset + Done) >> PAGE_SHIFT;
        ULONG PageOffset = (ULONG)((Offset + Done) & (PAGE_SIZE - 1));
        ULONG Length = (Bytes - Done < PAGE_SIZE - PageOffset) ? Bytes - Done : PAGE_SIZE - PageOffset;
        PMI_PTE Proto = MiSegmentProtoPresent(Data, Page);
        PUCHAR Mapping;
        ULONG Frame;

        if (Proto == NULL || !MiSegmentIsResident(Data, Page << PAGE_SHIFT, PAGE_SIZE) ||
            MiSegmentAcquirePage(Data, Page, Proto, FALSE, &Frame) != STATUS_SUCCESS)
            break;
        Mapping = MiPfnMapFrame(&Data->System->Pfn, Frame);
        RtlCopyMemory((PUCHAR)Buffer + Done, Mapping + PageOffset, Length);
        MiPfnUnmapFrame(&Data->System->Pfn, Mapping);
        MiSegmentReleasePage(Data, Proto, Frame);
        Done += Length;
    }
    MI_MUTEX_RELEASE(&Data->Lock);
    return (BOOLEAN)(Done == Bytes);
}

static
NTSTATUS
MiSegmentReadFile(
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG Bytes,
    _Out_writes_bytes_(Bytes) PVOID Buffer)
{
    if (MiSegmentCopyCached(Segment, Offset, Bytes, Buffer))
        return STATUS_SUCCESS;
    return Segment->FileOps.Read(Segment->FileContext, Offset, Bytes, Buffer);
}

static
NTSTATUS
MiSegmentReadImageFilePage(
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page,
    _Out_writes_bytes_(PAGE_SIZE) PVOID Buffer)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Bytes = 0;
    ULONG i;

    MI_ASSERT(Segment->Kind == MiSegmentImage);
    for (i = Segment->LayoutCount; i != 0; i--)
    {
        PMI_SEGMENT_LAYOUT Entry = &Segment->Layout[i - 1];
        ULONG64 Offset;

        if (Page < Entry->FirstPage || Page - Entry->FirstPage >= Entry->PageCount)
            continue;

        Offset = Entry->FileOffset + ((Page - Entry->FirstPage) << PAGE_SHIFT);
        Bytes = MiSegmentPageBytes(Segment, Page, Offset);
        if (Bytes != 0)
        {
            Status = MiSegmentReadFile(Segment, Offset, Bytes, Buffer);
            MI_COUNT_EVENT(MmPageReadIoCount, 1);
        }
        break;
    }

    if (Bytes < PAGE_SIZE)
        RtlZeroMemory((PUCHAR)Buffer + Bytes, PAGE_SIZE - Bytes);
    return Status;
}

static
NTSTATUS
MiSegmentReadPageEdges(
    _In_ PMI_SEGMENT Segment,
    _In_ const MI_IMAGE_FIXUPS *Fixups,
    _In_ ULONG64 Page,
    _In_ ULONG ScratchFrame,
    _Out_writes_bytes_(MI_FIXUP_EDGE_BYTES) PUCHAR Head,
    _Out_writes_bytes_(MI_FIXUP_EDGE_BYTES) PUCHAR Tail)
{
    const MI_FIXUP_ORIGINAL *Original = MiFindPageEdges(Fixups, Page);
    NTSTATUS Status;
    PUCHAR Mapping;

    MI_ASSERT(Page < MiSegmentPages(Segment));
    if (Original != NULL)
    {
        RtlCopyMemory(Head, Original->Head, MI_FIXUP_EDGE_BYTES);
        RtlCopyMemory(Tail, Original->Tail, MI_FIXUP_EDGE_BYTES);
        return STATUS_SUCCESS;
    }
    Mapping = MiArchMapFrame(ScratchFrame);
    Status = MiSegmentReadImageFilePage(Segment, Page, Mapping);
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Head, Mapping, MI_FIXUP_EDGE_BYTES);
        RtlCopyMemory(Tail, Mapping + PAGE_SIZE - MI_FIXUP_EDGE_BYTES, MI_FIXUP_EDGE_BYTES);
    }
    MiArchUnmapFrame(Mapping);
    return Status;
}

static
NTSTATUS
MiSegmentReadFixupEdges(
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page,
    _In_ ULONG Count,
    _In_ ULONG ScratchFrame,
    _Out_writes_bytes_(MI_FIXUP_EDGE_BYTES) PUCHAR Before,
    _Out_writes_bytes_(MI_FIXUP_EDGE_BYTES) PUCHAR After)
{
    UCHAR Unused[MI_FIXUP_EDGE_BYTES];
    NTSTATUS Status = STATUS_SUCCESS;

    MI_ASSERT(Segment->Fixups != NULL);
    MI_ASSERT(Count != 0);
    RtlZeroMemory(Before, MI_FIXUP_EDGE_BYTES);
    RtlZeroMemory(After, MI_FIXUP_EDGE_BYTES);
    if (MiPageFixupEdges(Segment->Fixups, Page) & MI_FIXUP_CARRIED_MASK)
    {
        MI_ASSERT(Page != 0);
        Status = MiSegmentReadPageEdges(Segment, Segment->Fixups, Page - 1, ScratchFrame, Unused, Before);
    }
    if (NT_SUCCESS(Status) && (MiPageFixupEdges(Segment->Fixups, Page + Count - 1) & MI_FIXUP_NEEDS_AFTER))
        Status = MiSegmentReadPageEdges(Segment, Segment->Fixups, Page + Count, ScratchFrame, After, Unused);
    return Status;
}

static
VOID
MiSegmentFixFrames(
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page,
    _In_reads_(Count) const ULONG *Frames,
    _In_ ULONG Count,
    _In_reads_bytes_(MI_FIXUP_EDGE_BYTES) const UCHAR *Before,
    _In_reads_bytes_(MI_FIXUP_EDGE_BYTES) const UCHAR *After)
{
    UCHAR Head[MI_FIXUP_EDGE_BYTES];
    UCHAR Next[MI_FIXUP_EDGE_BYTES];
    UCHAR Tail[MI_FIXUP_EDGE_BYTES];

    RtlCopyMemory(Next, After, sizeof(Next));
    while (Count != 0)
    {
        PUCHAR Mapping;

        Count--;
        RtlCopyMemory(Tail, Before, sizeof(Tail));
        if (Count != 0)
        {
            Mapping = MiArchMapFrame(Frames[Count - 1]);
            RtlCopyMemory(Tail, Mapping + PAGE_SIZE - sizeof(Tail), sizeof(Tail));
            MiArchUnmapFrame(Mapping);
        }
        Mapping = MiArchMapFrame(Frames[Count]);
        RtlCopyMemory(Head, Mapping, sizeof(Head));
        if (MiPageHasFixups(Segment->Fixups, Page + Count))
            MiApplyPageFixups(Segment->Fixups, Page + Count, Mapping, Tail, Next);
        MiArchUnmapFrame(Mapping);
        RtlCopyMemory(Next, Head, sizeof(Next));
    }
}

static
ULONG
MiOffsetInPage(
    _In_ ULONG64 PageStart,
    _In_ ULONG64 Offset)
{
    if (Offset <= PageStart)
        return 0;
    return (Offset - PageStart < PAGE_SIZE) ? (ULONG)(Offset - PageStart) : PAGE_SIZE;
}

/* STATUS_RETRY: the page or its file changed while Segment->Lock was free for the read */
static
NTSTATUS
MiSegmentMaterialize(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page,
    _Inout_ PMI_PTE Proto,
    _In_ ULONG64 ZeroFrom,
    _In_ ULONG64 ZeroTo,
    _Out_ PULONG FrameOut)
{
    PMI_SYSTEM System = Segment->System;
    MI_PTE Pte = MiArchPteRead(Proto);
    MI_SOFT_KIND Kind = MiSoftKind(Pte);
    NTSTATUS Status = STATUS_SUCCESS;
    MI_PTE Original = Pte;
    UCHAR Before[MI_FIXUP_EDGE_BYTES], After[MI_FIXUP_EDGE_BYTES];
    PVOID Mapping;
    ULONG Frame;
    ULONG ZeroStart = 0;
    ULONG ZeroEnd = 0;
    BOOLEAN Fixed;
    BOOLEAN Zero;

    MI_ASSERT(ZeroFrom <= ZeroTo);
    if (Kind != MiSoftSubsection && Kind != MiSoftDemandZero && Kind != MiSoftPageFile)
        return STATUS_ACCESS_VIOLATION;

    if (Kind == MiSoftSubsection)
    {
        ZeroStart = MiOffsetInPage(MiSoftValue(Pte) << MI_SECTOR_SHIFT, ZeroFrom);
        ZeroEnd = MiOffsetInPage(MiSoftValue(Pte) << MI_SECTOR_SHIFT, ZeroTo);
    }
    Zero = (BOOLEAN)(Kind == MiSoftDemandZero || ZeroEnd - ZeroStart == PAGE_SIZE);
    Frame = MiPfnAllocatePage(&System->Pfn, Zero ? MI_ALLOCATE_ZEROED : 0);
    if (Frame == MI_FRAME_INVALID)
        return STATUS_NO_MEMORY;

    if (MI_PROT_LEAF_CACHE(Segment->Protection) != 0)
    {
        Status = MiPfnSetCache(&System->Pfn, Frame, MI_PROT_LEAF_CACHE(Segment->Protection));
        if (!NT_SUCCESS(Status))
        {
            MiPfnShareDecrement(&System->Pfn, Frame, TRUE);
            return Status;
        }
    }

    Fixed = (BOOLEAN)(Segment->Fixups != NULL && Kind == MiSoftSubsection && MiPageHasFixups(Segment->Fixups, Page));
    if (Fixed)
        Status = MiSegmentReadFixupEdges(Segment, Page, 1, Frame, Before, After);

    if (Kind == MiSoftSubsection && !Zero)
    {
        ULONG64 Offset = MiSoftValue(Pte) << MI_SECTOR_SHIFT;
        ULONG Bytes = MiSegmentReadBytes(Segment, Page, Offset);

        Mapping = MiArchMapFrame(Frame);
        if (Bytes != 0 && NT_SUCCESS(Status))
        {
            MI_FILE_READ Read;

            if (Segment->Kind == MiSegmentDataFile)
                MiSegmentBeginFileRead(Segment, &Read, Page, 1);
            Status = MiSegmentReadFile(Segment, Offset, Bytes, Mapping);
            if (Segment->Kind == MiSegmentDataFile &&
                (!MiSegmentEndFileRead(Segment, &Read) || MiArchPteRead(Proto) != Pte))
            {
                MiArchUnmapFrame(Mapping);
                MiPfnShareDecrement(&System->Pfn, Frame, TRUE);
                return STATUS_RETRY;
            }
            MI_COUNT_EVENT(MmPageReadCount, 1);
            MI_COUNT_EVENT(MmPageReadIoCount, 1);
        }

        if (NT_SUCCESS(Status) && Bytes < PAGE_SIZE)
            RtlZeroMemory((PUCHAR)Mapping + Bytes, PAGE_SIZE - Bytes);
        if (NT_SUCCESS(Status) && ZeroStart < ZeroEnd)
            RtlZeroMemory((PUCHAR)Mapping + ZeroStart, ZeroEnd - ZeroStart);

        MiArchUnmapFrame(Mapping);
        MI_ATOMIC_ADD64(&Segment->PagesRead, 1);
    }
    else if (Kind == MiSoftPageFile)
    {
        PMI_PAGEFILE PageFile = MiSystemGetPageFile(System);

        if (PageFile == NULL)
        {
            Status = STATUS_IN_PAGE_ERROR;
        }
        else
        {
            Mapping = MiArchMapFrame(Frame);
            Status = PageFile->Ops.Read(PageFile->Context, MiSoftValue(Pte), Mapping);
            MiArchUnmapFrame(Mapping);
            MI_ATOMIC_ADD64(&PageFile->PagesRead, 1);
            MI_COUNT_EVENT(MmPageReadCount, 1);
            MI_COUNT_EVENT(MmPageReadIoCount, 1);
        }
    }

    if (NT_SUCCESS(Status) && Fixed)
        MiSegmentFixFrames(Segment, Page, &Frame, 1, Before, After);

    if (!NT_SUCCESS(Status))
    {
        MiPfnShareDecrement(&System->Pfn, Frame, TRUE);
        if (Status == STATUS_INSUFFICIENT_RESOURCES || Status == STATUS_NO_MEMORY)
            return STATUS_NO_MEMORY;
        return STATUS_IN_PAGE_ERROR;
    }

    MiPfnInitializePage(&System->Pfn, Frame, (ULONG64)(ULONG_PTR)Proto, 0, Original, MI_PFN_FLAG_PROTOTYPE);
    MiArchPteWrite(Proto, MiSoftMake(MiSoftResident, MiSoftProtection(Pte), Frame));
    if (Kind == MiSoftDemandZero)
        MI_COUNT_EVENT(MmDemandZeroCount, 1);
    *FrameOut = Frame;
    return STATUS_SUCCESS;
}

static
NTSTATUS
MiSegmentAcquirePage(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page,
    _Inout_ PMI_PTE Proto,
    _In_ BOOLEAN AllowIo,
    _Out_ PULONG FrameOut)
{
    PMI_SYSTEM System = Segment->System;
    NTSTATUS Status;

    for (;;)
    {
        MI_PTE Pte = MiArchPteRead(Proto);
        ULONG Frame;

        switch (MiSoftKind(Pte))
        {
            case MiSoftResident:
                Frame = (ULONG)MiSoftValue(Pte);
                if (!MiPfnShareIncrementIfMapped(&System->Pfn, Frame, Proto, Pte))
                    continue;

                *FrameOut = Frame;
                return STATUS_SUCCESS;

            case MiSoftTransition:
                Frame = (ULONG)MiSoftValue(Pte);
                if (!MiPfnReactivateEx(&System->Pfn, Frame, (ULONG64)(ULONG_PTR)Proto, Proto, Pte,
                                       MiSoftMake(MiSoftResident, MiSoftProtection(Pte), Frame)))
                {
                    continue;
                }

                *FrameOut = Frame;
                return STATUS_SUCCESS;

            default:
                if (!AllowIo && (MiSoftKind(Pte) == MiSoftSubsection || MiSoftKind(Pte) == MiSoftPageFile))
                    return STATUS_PENDING_PAGE_IN;

                Status = MiSegmentMaterialize(Segment, Page, Proto, ~0ULL, ~0ULL, FrameOut);
                if (Status == STATUS_RETRY)
                    continue;
                return Status;
        }
    }
}

static
VOID
MiSegmentReleasePage(
    _Inout_ PMI_SEGMENT Segment,
    _Inout_ PMI_PTE Proto,
    _In_ ULONG Frame)
{
    MI_PTE Pte = MiArchPteRead(Proto);

    MI_ASSERT(MiSoftKind(Pte) == MiSoftResident && MiSoftValue(Pte) == Frame);
    MiPfnShareDecrementEx(&Segment->System->Pfn, Frame, FALSE, Proto,
                          MiSoftMake(MiSoftTransition, MiSoftProtection(Pte), Frame));
}

NTSTATUS
MiReadImageSegment(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _Out_ PVOID Buffer,
    _In_ ULONG Length)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Done = 0;

    if (Segment->Kind != MiSegmentImage || Offset > MiSegmentSize(Segment) ||
        Length > MiSegmentSize(Segment) - Offset)
        return STATUS_INVALID_PARAMETER;

    MiSegmentLockForRead(Segment);
    while (Done < Length)
    {
        ULONG64 Address = Offset + Done;
        ULONG PageOffset = (ULONG)(Address & (PAGE_SIZE - 1));
        ULONG Bytes = (Length - Done < PAGE_SIZE - PageOffset) ? Length - Done : PAGE_SIZE - PageOffset;
        PMI_PTE Proto = MiSegmentProto(Segment, Address >> PAGE_SHIFT);
        ULONG Frame;
        PVOID Mapping;

        Status = MiSegmentAcquirePage(Segment, Address >> PAGE_SHIFT, Proto, TRUE, &Frame);
        if (!NT_SUCCESS(Status))
            break;
        Mapping = MiPfnMapFrame(&Segment->System->Pfn, Frame);
        RtlCopyMemory((PUCHAR)Buffer + Done, (PUCHAR)Mapping + PageOffset, Bytes);
        MiPfnUnmapFrame(&Segment->System->Pfn, Mapping);
        MiSegmentReleasePage(Segment, Proto, Frame);
        Done += Bytes;
    }
    MiSegmentUnlockAfterRead(Segment);
    return Status;
}

BOOLEAN
MiSegmentCopyResident(
    _Inout_ PMI_SEGMENT Segment,
    _Inout_ PVOID Buffer,
    _In_ ULONG Length)
{
    BOOLEAN Changed = FALSE;
    ULONG Done = 0;

    if (Segment->Kind != MiSegmentDataFile)
        return FALSE;

    MI_MUTEX_ACQUIRE(&Segment->Lock);
    if (Length > MiSegmentSize(Segment))
        Length = (ULONG)MiSegmentSize(Segment);
    while (Done < Length)
    {
        ULONG Bytes = (Length - Done < PAGE_SIZE) ? Length - Done : PAGE_SIZE;
        PMI_PTE Proto = MiSegmentProtoPresent(Segment, Done >> PAGE_SHIFT);
        MI_SOFT_KIND Kind = MiSoftKind(MiSegmentProtoRead(Segment, Done >> PAGE_SHIFT));
        ULONG Frame;
        ULONG Same;

        if (Proto != NULL && (Kind == MiSoftResident || Kind == MiSoftTransition) &&
            MiSegmentAcquirePage(Segment, Done >> PAGE_SHIFT, Proto, FALSE, &Frame) == STATUS_SUCCESS)
        {
            PUCHAR Mapping = MiPfnMapFrame(&Segment->System->Pfn, Frame);

            for (Same = 0; Same < Bytes && ((PUCHAR)Buffer)[Done + Same] == Mapping[Same]; Same++)
                ;
            if (Same != Bytes)
            {
                RtlCopyMemory((PUCHAR)Buffer + Done, Mapping, Bytes);
                Changed = TRUE;
            }
            MiPfnUnmapFrame(&Segment->System->Pfn, Mapping);
            MiSegmentReleasePage(Segment, Proto, Frame);
        }
        Done += Bytes;
    }
    MI_MUTEX_RELEASE(&Segment->Lock);
    return Changed;
}

static
NTSTATUS
MiSegmentReadPrecedingBytes(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page,
    _Out_writes_bytes_(MI_FIXUP_EDGE_BYTES) PUCHAR Before)
{
    PMI_PTE Proto = MiSegmentProto(Segment, Page - 1);
    PUCHAR Mapping;
    ULONG Frame;
    NTSTATUS Status;

    MI_ASSERT(Page != 0);
    MI_ASSERT(Segment->Fixups == NULL);
    Status = MiSegmentAcquirePage(Segment, Page - 1, Proto, TRUE, &Frame);
    if (!NT_SUCCESS(Status))
        return Status;
    Mapping = MiPfnMapFrame(&Segment->System->Pfn, Frame);
    RtlCopyMemory(Before, Mapping + PAGE_SIZE - MI_FIXUP_EDGE_BYTES, MI_FIXUP_EDGE_BYTES);
    MiPfnUnmapFrame(&Segment->System->Pfn, Mapping);
    MiSegmentReleasePage(Segment, Proto, Frame);
    return STATUS_SUCCESS;
}

static
NTSTATUS
MiSegmentReadFollowingBytes(
    _Inout_ PMI_SEGMENT Segment,
    _In_ const MI_IMAGE_FIXUPS *Fixups,
    _In_ ULONG64 Page,
    _Out_writes_bytes_(MI_FIXUP_EDGE_BYTES) PUCHAR After)
{
    PMI_PFN_DATABASE Pfn = &Segment->System->Pfn;
    UCHAR Unused[MI_FIXUP_EDGE_BYTES];
    ULONG Frame = MiPfnAllocatePage(Pfn, 0);
    NTSTATUS Status;

    if (Frame == MI_FRAME_INVALID)
        return STATUS_NO_MEMORY;
    Status = MiSegmentReadPageEdges(Segment, Fixups, Page + 1, Frame, After, Unused);
    MiPfnShareDecrement(Pfn, Frame, TRUE);
    return Status;
}

NTSTATUS
MiRelocateImageSegment(
    _Inout_ PMI_SEGMENT Segment,
    _In_ PMI_IMAGE_FIXUPS Fixups,
    _In_ ULONG64 Delta,
    _In_ ULONG64 NewBase,
    _In_ ULONG64 BaseOffset,
    _In_ ULONG BaseBytes)
{
    PMI_PFN_DATABASE Pfn = &Segment->System->Pfn;
    UCHAR Before[MI_FIXUP_EDGE_BYTES], After[MI_FIXUP_EDGE_BYTES], Head[MI_FIXUP_EDGE_BYTES];
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN NextPresent = FALSE;
    ULONG64 Page;

    MI_ASSERT(BaseBytes == sizeof(ULONG) || BaseBytes == sizeof(ULONG64));
    if (Segment->Kind != MiSegmentImage || Fixups->PageCount != MiSegmentPages(Segment) ||
        BaseOffset > MiSegmentSize(Segment) || BaseBytes > MiSegmentSize(Segment) - BaseOffset)
        return STATUS_INVALID_PARAMETER;

    MiSegmentLockForRead(Segment);
    if (MI_ATOMIC_READ32(&Segment->MappedViews) != 0 || Segment->Fixups != NULL)
    {
        MiSegmentUnlockAfterRead(Segment);
        return STATUS_CONFLICTING_ADDRESSES;
    }
    Fixups->Delta = Delta;
    Fixups->NewBase = NewBase;
    Fixups->BaseOffset = BaseOffset;
    Fixups->BaseBytes = BaseBytes;

    RtlZeroMemory(After, sizeof(After));
    for (Page = MiSegmentPages(Segment); Page != 0 && NT_SUCCESS(Status);)
    {
        PMI_PTE Proto = MiSegmentProto(Segment, --Page);
        MI_SOFT_KIND Kind = MiSoftKind(MiArchPteRead(Proto));
        MI_SOFT_KIND Original;
        BOOLEAN Private;
        PUCHAR Mapping;
        ULONG Frame;

        if (Kind != MiSoftResident && Kind != MiSoftTransition && Kind != MiSoftPageFile)
        {
            NextPresent = FALSE;
            continue;
        }
        Status = MiSegmentAcquirePage(Segment, Page, Proto, TRUE, &Frame);
        if (!NT_SUCCESS(Status))
            break;
        Original = MiSoftKind(MiSegmentSettledOriginalPte(Segment->System, Frame, Proto));
        Private = (BOOLEAN)(Original == MiSoftPageFile ||
                            (MI_PFN_FLAGS(&Pfn->Pfn[Frame]) & MI_PFN_FLAG_MODIFIED) != 0);
        if (!NextPresent && (MiPageFixupEdges(Fixups, Page) & MI_FIXUP_NEEDS_AFTER))
            Status = MiSegmentReadFollowingBytes(Segment, Fixups, Page, After);
        RtlZeroMemory(Before, sizeof(Before));
        if (NT_SUCCESS(Status) && (MiPageFixupEdges(Fixups, Page) & MI_FIXUP_CARRIED_MASK))
            Status = MiSegmentReadPrecedingBytes(Segment, Page, Before);
        if (NT_SUCCESS(Status))
        {
            Mapping = MiPfnMapFrame(Pfn, Frame);
            RtlCopyMemory(Head, Mapping, sizeof(Head));
            if (Private && !MiSavePageEdges(Fixups, Page, Mapping))
                Status = STATUS_INSUFFICIENT_RESOURCES;
            else if ((Private || Original == MiSoftSubsection) && MiPageHasFixups(Fixups, Page))
            {
                MiApplyPageFixups(Fixups, Page, Mapping, Before, After);
                if (Private)
                    MiPfnSetModified(Pfn, Frame);
            }
            MiPfnUnmapFrame(Pfn, Mapping);
            RtlCopyMemory(After, Head, sizeof(After));
            NextPresent = TRUE;
        }
        MiSegmentReleasePage(Segment, Proto, Frame);
    }
    if (NT_SUCCESS(Status))
        Segment->Fixups = Fixups;
    MiSegmentUnlockAfterRead(Segment);
    return Status;
}

static
ULONG
MiSegmentReadCluster(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page,
    _In_ ULONG64 Last,
    _In_ ULONG64 ValidDataLength);

static
VOID
MiSegmentMakePagePrivate(
    _Inout_ PMI_SYSTEM System,
    _In_ ULONG Frame)
{
    PMI_PFN Entry = &System->Pfn.Pfn[Frame];
    KIRQL OldIrql = MiPfnLock(&System->Pfn, Frame);

    Entry->OriginalPte = MiSoftMake(MiSoftDemandZero, MiSoftProtection(Entry->OriginalPte), 0);
    MiPfnUnlock(&System->Pfn, Frame, OldIrql);
    MiPfnSetModified(&System->Pfn, Frame);
}

NTSTATUS
MiDetachImageFromFile(
    _Inout_ PMI_SEGMENT Segment)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG64 Pages = MiSegmentPages(Segment);
    LONG64 Charge;
    ULONG64 Page;

    if (Segment->Kind != MiSegmentImage)
        return STATUS_INVALID_PARAMETER;

    MiSegmentLockForRead(Segment);
    if (MI_ATOMIC_READ32(&Segment->MappedViews) != 0)
    {
        MiSegmentUnlockAfterRead(Segment);
        return STATUS_CONFLICTING_ADDRESSES;
    }
    Charge = (LONG64)Pages - Segment->CommitCharge;
    MI_ASSERT(Charge >= 0);
    if (Charge != 0 && !MiSegmentChargeCommit(Segment, Charge))
    {
        MiSegmentUnlockAfterRead(Segment);
        return STATUS_COMMITMENT_LIMIT;
    }
    MI_ASSERT(Segment->CommitCharge == (LONG64)Pages);

    for (Page = 0; Page < Pages; Page++)
    {
        PMI_PTE Proto = MiSegmentProto(Segment, Page);
        MI_SOFT_KIND Kind = MiSoftKind(MiArchPteRead(Proto));
        ULONG Frame;

        if (Kind != MiSoftSubsection && Kind != MiSoftResident && Kind != MiSoftTransition)
            continue;
        if (Kind == MiSoftSubsection)
            MiSegmentReadCluster(Segment, Page, Pages, ~0ULL);
        Status = MiSegmentAcquirePage(Segment, Page, Proto, TRUE, &Frame);
        if (!NT_SUCCESS(Status))
            break;
        if (MiSoftKind(MiSegmentSettledOriginalPte(Segment->System, Frame, Proto)) == MiSoftSubsection)
            MiSegmentMakePagePrivate(Segment->System, Frame);
        MiSegmentReleasePage(Segment, Proto, Frame);
    }
    MiSegmentUnlockAfterRead(Segment);
    return Status;
}

NTSTATUS
MiReplaceImagePages(
    _Inout_ PMI_SEGMENT Segment,
    _In_reads_(PageCount) PUCHAR *Pages,
    _In_ ULONG PageCount)
{
    PMI_SYSTEM System = Segment->System;
    ULONG Page;
    LONG64 Charge = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    if (Segment->Kind != MiSegmentImage || PageCount != MiSegmentPages(Segment))
        return STATUS_INVALID_PARAMETER;

    MiSegmentLockForRead(Segment);
    if (MI_ATOMIC_READ32(&Segment->MappedViews) != 0)
    {
        MiSegmentUnlockAfterRead(Segment);
        return STATUS_CONFLICTING_ADDRESSES;
    }
    for (Page = 0; Page < PageCount; Page++)
        Charge += (Pages[Page] != NULL);
    if (!MiSegmentChargeCommit(Segment, Charge))
    {
        MiSegmentUnlockAfterRead(Segment);
        return STATUS_COMMITMENT_LIMIT;
    }
    for (Page = 0; Page < PageCount; Page++)
    {
        PMI_PTE Proto;
        ULONG Frame;
        PVOID Mapping;

        if (Pages[Page] == NULL)
            continue;
        Proto = MiSegmentProto(Segment, Page);
        Status = MiSegmentAcquirePage(Segment, Page, Proto, TRUE, &Frame);
        if (!NT_SUCCESS(Status))
            break;
        Mapping = MiPfnMapFrame(&System->Pfn, Frame);
        RtlCopyMemory(Mapping, Pages[Page], PAGE_SIZE);
        MiPfnUnmapFrame(&System->Pfn, Mapping);
        MiSegmentMakePagePrivate(System, Frame);
        MiSegmentReleasePage(Segment, Proto, Frame);
    }
    MiSegmentUnlockAfterRead(Segment);
    return Status;
}

static
ULONG
MiPteProtection(
    _In_ PMI_ADDRESS_SPACE Space,
    _In_ MI_PTE Pte)
{
    BOOLEAN Execute = MiArchPteIsExecutable(Pte, (BOOLEAN)!Space->IsSystem);
    ULONG Cache = MI_PROT_FROM_LEAF_CACHE(MiArchPteLeafFlags(Pte));

    if (MiArchPteIsWritable(Pte))
        return (Execute ? MI_PROT_EXECUTE_READWRITE : MI_PROT_READWRITE) | Cache;

    if (MiArchPteIsCopyOnWrite(Pte))
        return (Execute ? MI_PROT_EXECUTE_WRITECOPY : MI_PROT_WRITECOPY) | Cache;

    return (Execute ? MI_PROT_EXECUTE_READ : MI_PROT_READONLY) | Cache;
}

static
ULONG
MiViewDefaultProtection(
    _In_ PMI_VAD Vad,
    _In_ ULONG64 VirtualAddress)
{
    PMI_SEGMENT Segment = Vad->Segment;
    ULONG64 Page = Vad->SegmentPageOffset + ((VirtualAddress - MI_VAD_START(Vad)) >> PAGE_SHIFT);

    if (Vad->Type != MiVadImage)
        return Vad->Protection;

    if (Vad->CfgScp && VirtualAddress >= MI_VAD_END(Vad) - PAGE_SIZE)
        return MI_PROT_EXECUTE_READ;

    if (Page >= MiSegmentPages(Segment) || MiArchPteRead(MiSegmentProto(Segment, Page)) == 0)
        return MI_PROT_NOACCESS;

    return MiSoftProtection(MiArchPteRead(MiSegmentProto(Segment, Page))) & MI_PROT_ACCESS_MASK;
}

static
LONG64
MiViewDefaultCharge(
    _In_ PMI_VAD Vad,
    _In_ ULONG64 Start,
    _In_ ULONG64 End)
{
    LONG64 Pages = 0;

    MI_ASSERT(Start >= MI_VAD_START(Vad));
    MI_ASSERT(End <= MI_VAD_END(Vad));
    if (Vad->Type != MiVadImage)
        return MI_PROT_IS_COPY(Vad->Protection) ? (LONG64)((End - Start) >> PAGE_SHIFT) : 0;

    for (; Start < End; Start += PAGE_SIZE)
        Pages += MI_PROT_IS_COPY(MiViewDefaultProtection(Vad, Start)) ? 1 : 0;
    return Pages;
}

static
LONG64
MiViewCharge(
    _In_ PMI_ADDRESS_SPACE Space,
    _In_ PMI_VAD Vad,
    _In_ ULONG64 Start,
    _In_ ULONG64 End,
    _In_opt_ const ULONG *Protection)
{
    PMI_SYSTEM System = Space->System;
    LONG64 Pages = 0;

    while (Start < End)
    {
        ULONG64 TableEnd = MiPtNextTableBoundary(Space, Start);
        PMI_PTE Slot = MiPtLookup(Space, Start, NULL);
        BOOLEAN Clones;

        if (TableEnd > End)
            TableEnd = End;
        if (Slot == NULL)
        {
            if (Protection == NULL)
                Pages += MiViewDefaultCharge(Vad, Start, TableEnd);
            else if (MI_PROT_IS_COPY(*Protection))
                Pages += (LONG64)((TableEnd - Start) >> PAGE_SHIFT);
            Start = TableEnd;
            continue;
        }

        Clones = MiCloneIntersects(Space, Start, TableEnd);
        for (; Start < TableEnd; Start += PAGE_SIZE, Slot++)
        {
            MI_PTE Pte = MiArchPteRead(Slot);
            BOOLEAN Shared = (BOOLEAN)(Pte == 0 || (!MiArchPteIsValid(Pte) && MiSoftKind(Pte) == MiSoftPrototype) ||
                                       (MiArchPteIsValid(Pte) &&
                                        (!MiPfnTracked(&System->Pfn, MiArchPteFrame(Pte)) ||
                                         (MI_PFN_FLAGS(&System->Pfn.Pfn[MiArchPteFrame(Pte)]) &
                                          MI_PFN_FLAG_PROTOTYPE) != 0)));

            if (!Shared || (Clones && MiCloneLookup(Space, Start) != NULL) ||
                MI_PROT_IS_COPY(Protection != NULL ? *Protection : MiViewPteProtection(Space, Vad, Start, Pte)))
                Pages++;
        }
    }
    return Pages;
}

BOOLEAN
MiViewPageCommitted(
    _In_ PMI_VAD Vad,
    _In_ ULONG64 VirtualAddress)
{
    PMI_SEGMENT Segment = Vad->Segment;
    ULONG64 Page;

    if (Segment == NULL || !Segment->Reserved)
        return TRUE;

    Page = Vad->SegmentPageOffset + ((VirtualAddress - MI_VAD_START(Vad)) >> PAGE_SHIFT);
    return (BOOLEAN)(Page < MiSegmentPages(Segment) &&
                     MiSoftKind(MiSegmentProtoRead(Segment, Page)) != MiSoftDecommitted);
}

ULONG64
MiViewUncommittedEnd(
    _In_ PMI_VAD Vad,
    _In_ ULONG64 VirtualAddress)
{
    PMI_SEGMENT Segment = Vad->Segment;
    ULONG64 Page;
    ULONG64 Next;

    if (Segment == NULL || !Segment->Reserved)
        return VirtualAddress;

    Page = Vad->SegmentPageOffset + ((VirtualAddress - MI_VAD_START(Vad)) >> PAGE_SHIFT);
    if (Page >= MiSegmentPages(Segment) || MiSegmentProtoPresent(Segment, Page) != NULL)
        return VirtualAddress;

    Next = MiSegmentSkipAbsent(Segment, Page) - Page;
    if (Next > (MI_VAD_END(Vad) - VirtualAddress) >> PAGE_SHIFT)
        return MI_VAD_END(Vad);

    return VirtualAddress + (Next << PAGE_SHIFT);
}

ULONG
MiViewPageProtection(
    _In_ PMI_ADDRESS_SPACE Space,
    _In_ PMI_VAD Vad,
    _In_ ULONG64 VirtualAddress,
    _In_ MI_PTE Pte)
{
    PMI_CLONE_REF Clone = MiCloneLookup(Space, VirtualAddress);

    if (Clone != NULL)
        return Clone->Protection;

    return MiViewPteProtection(Space, Vad, VirtualAddress, Pte);
}

ULONG
MiViewPteProtection(
    _In_ PMI_ADDRESS_SPACE Space,
    _In_ PMI_VAD Vad,
    _In_ ULONG64 VirtualAddress,
    _In_ MI_PTE Pte)
{
    ULONG Protection;

    if (MiArchPteIsValid(Pte))
        return MiPteProtection(Space, Pte);

    if (MiSoftKind(Pte) == MiSoftPrototype)
        return MiSoftProtection(Pte);

    Protection = MiViewDefaultProtection(Vad, VirtualAddress);
    return Protection;
}

BOOLEAN
MiViewPteIsDefault(
    _In_ PMI_ADDRESS_SPACE Space,
    _In_ PMI_VAD Vad,
    _In_ ULONG64 VirtualAddress,
    _In_ MI_PTE Pte)
{
    if (Vad->Segment == NULL || (!MiArchPteIsValid(Pte) && MiSoftKind(Pte) != MiSoftPrototype))
        return FALSE;

    return MiViewPteProtection(Space, Vad, VirtualAddress, Pte) == MiViewDefaultProtection(Vad, VirtualAddress);
}

static
VOID
MiReleaseViewPageEx(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ PMI_VAD Vad,
    _In_ ULONG64 VirtualAddress,
    _Inout_ PMI_PTE Slot,
    _In_ ULONG TableFrame,
    _In_ MI_PTE NewValue,
    _In_ BOOLEAN Clones)
{
    PMI_SYSTEM System = Space->System;
    PMI_SEGMENT Segment = Vad->Segment;
    MI_PTE Pte = MiArchPteRead(Slot);
    ULONG64 Page;
    ULONG Frame;

    if (Clones && MiCloneDeletePage(Space, VirtualAddress, Slot, TableFrame, NewValue))
        return;

    if (!MiArchPteIsValid(Pte) || !MiPfnTracked(&System->Pfn, MiArchPteFrame(Pte)) ||
        !(MI_PFN_FLAGS(&System->Pfn.Pfn[MiArchPteFrame(Pte)]) & MI_PFN_FLAG_PROTOTYPE))
    {
        if (Pte == NewValue)
            return;
        if (!MiArchPteIsValid(Pte) && MiSoftKind(Pte) == MiSoftPrototype)
            MiPtWrite(Space, VirtualAddress, Slot, TableFrame, NewValue);
        else
            MiDeleteUnclonedPte(Space, VirtualAddress, Slot, TableFrame, NewValue);

        return;
    }

    Frame = (ULONG)MiArchPteFrame(Pte);
    Segment = MiViewBackingPage(Vad, VirtualAddress, &Page);

    Pte = MiPtInvalidate(Space, VirtualAddress, Slot, TableFrame, NewValue);
    if (MiArchPteIsDirty(Pte))
        MiPfnSetModified(&System->Pfn, Frame);

    if (Space->TlbBatch != NULL)
    {
        MiTlbBatchAdd(Space, VirtualAddress, Frame, Segment, MiSegmentProto(Segment, Page), FALSE);
    }
    else
    {
        MiTlbInvalidateSpace(Space, VirtualAddress, 1);
        MiSegmentReleasePage(Segment, MiSegmentProto(Segment, Page), Frame);
    }

    MI_ATOMIC_ADD64(&Space->ResidentPages, -1);
}

static
VOID
MiReleaseViewPage(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ PMI_VAD Vad,
    _In_ ULONG64 VirtualAddress,
    _Inout_ PMI_PTE Slot,
    _In_ ULONG TableFrame,
    _In_ MI_PTE NewValue)
{
    MiReleaseViewPageEx(Space, Vad, VirtualAddress, Slot, TableFrame, NewValue, TRUE);
}

static
VOID
MiTlbBatchFlush(
    _Inout_ PMI_ADDRESS_SPACE Space)
{
    PMI_TLB_BATCH Batch = Space->TlbBatch;
    PMI_SYSTEM System = Space->System;
    UCHAR Invalidate;
    ULONG i;

    MI_ASSERT(Batch != NULL && Batch->Count <= MI_TLB_BATCH_SIZE);
    MI_ASSERT(Batch->Invalidate <= MI_TLB_INVALIDATE_ALL);
#if DBG || defined(MM_HOST_TEST)
    for (i = 0; i < Batch->Count; i++)
    {
        PMI_TLB_BATCH_ENTRY Entry = &Batch->Entry[i];

        MI_ASSERT((Entry->Va & (PAGE_SIZE - 1)) == 0);
        MI_ASSERT(i == 0 || Batch->Entry[i - 1].Va <= Entry->Va);
        MI_ASSERT(MiPfnTracked(&System->Pfn, Entry->Frame));
        MI_ASSERT(MI_ATOMIC_READ32(&System->Pfn.Pfn[Entry->Frame].ShareCount) > 0);
        MI_ASSERT((Entry->Segment == NULL) == (Entry->Proto == NULL));
        MI_ASSERT(Entry->Clone == NULL || (Entry->Segment == NULL && !Entry->Private));
        MI_ASSERT(Entry->Segment == NULL || !Entry->Private);
    }
#endif
    MI_ASSERT(Batch->CoverStart <= Batch->CoverEnd);
    Invalidate = Batch->Invalidate;
    if (Invalidate == MI_TLB_INVALIDATE_NONE && Batch->CoverEnd != Batch->CoverStart)
        Invalidate = MI_TLB_INVALIDATE_RANGES;
    for (i = 0; i < Batch->Count && Invalidate == MI_TLB_INVALIDATE_NONE; i++)
    {
        if (Batch->Entry[i].Segment == NULL)
            Invalidate = MI_TLB_INVALIDATE_RANGES;
    }

    if (Invalidate == MI_TLB_INVALIDATE_ALL)
        MiArchTlbInvalidateAll(TRUE);

    if (Invalidate == MI_TLB_INVALIDATE_RANGES && (Batch->Count != 0 || Batch->CoverEnd != Batch->CoverStart))
    {
        ULONG64 Low = Batch->CoverStart;
        ULONG64 High = Batch->CoverEnd;

        if (Batch->Count != 0)
        {
            MI_ASSERT(Batch->Entry[Batch->Count - 1].Va >= Batch->Entry[0].Va);
            if (Low == High || Batch->Entry[0].Va < Low)
                Low = Batch->Entry[0].Va;
            if (Low == High || Batch->Entry[Batch->Count - 1].Va + PAGE_SIZE > High)
                High = Batch->Entry[Batch->Count - 1].Va + PAGE_SIZE;
        }
        MI_ASSERT(High > Low);
        MiTlbInvalidateSpace(Space, Low, (High - Low) >> PAGE_SHIFT);
    }
    Batch->CoverStart = Batch->CoverEnd = 0;

    for (i = 0; i < Batch->Count; i++)
    {
        PMI_TLB_BATCH_ENTRY Entry = &Batch->Entry[i];

        if (Entry->Clone != NULL)
        {
            MiCloneReleaseBatched(Entry->Clone, Entry->Frame);
        }
        else if (Entry->Segment != NULL)
        {
            MiSegmentReleasePage(Entry->Segment, Entry->Proto, Entry->Frame);
        }
        else
        {
            if (Entry->Private && !(MI_PFN_FLAGS(&System->Pfn.Pfn[Entry->Frame]) & MI_PFN_FLAG_PAGE_TABLE))
                MiReleasePageBacking(System, Entry->Frame);

            MiPfnShareDecrement(&System->Pfn, Entry->Frame, Entry->Private);
        }
    }

    Batch->Count = 0;
}

BOOLEAN
MiTlbBatchBegin(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _Out_ PMI_TLB_BATCH Batch)
{
    MI_ASSERT(Space->TlbBatch != Batch);
    Batch->Count = 0;
    Batch->DeferTables = FALSE;
    Batch->Invalidate = MI_TLB_INVALIDATE_RANGES;
    Batch->CoverStart = Batch->CoverEnd = 0;

    if (Space->TlbBatch != NULL)
        return FALSE;

    Space->TlbBatch = Batch;
    return TRUE;
}

/* The next flush of the batch also covers [Start, End), for PTEs cleared without a batch entry */
VOID
MiTlbBatchCover(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 Start,
    _In_ ULONG64 End)
{
    PMI_TLB_BATCH Batch = Space->TlbBatch;

    MI_ASSERT(Batch != NULL);
    MI_ASSERT(Start < End);
    MI_ASSERT(((Start | End) & (PAGE_SIZE - 1)) == 0);
    if (Batch->CoverStart == Batch->CoverEnd || Start < Batch->CoverStart)
        Batch->CoverStart = Start;
    if (End > Batch->CoverEnd)
        Batch->CoverEnd = End;
}

VOID
MiTlbBatchEnd(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ BOOLEAN Owner)
{
    MI_ASSERT(Space->TlbBatch != NULL);
    if (!Owner)
        return;

    MiTlbBatchFlush(Space);
    Space->TlbBatch = NULL;
}

static
VOID
MiTlbBatchInsert(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _In_ ULONG Frame,
    _In_opt_ PMI_SEGMENT Segment,
    _In_opt_ PMI_PTE Proto,
    _In_opt_ PMI_CLONE_PAGE Clone,
    _In_ BOOLEAN Private)
{
    PMI_TLB_BATCH Batch = Space->TlbBatch;
    ULONG Index;
    PMI_TLB_BATCH_ENTRY Entry;

    MI_ASSERT(Batch != NULL && Batch->Count < MI_TLB_BATCH_SIZE);
    MI_ASSERT((VirtualAddress & (PAGE_SIZE - 1)) == 0);
    MI_ASSERT(MiPfnTracked(&Space->System->Pfn, Frame));
    MI_ASSERT(MI_ATOMIC_READ32(&Space->System->Pfn.Pfn[Frame].ShareCount) > 0);
    MI_ASSERT((Segment == NULL) == (Proto == NULL));
    MI_ASSERT(Clone == NULL || (Segment == NULL && !Private));
    MI_ASSERT(Segment == NULL || !Private);
    MI_ASSERT(Batch->Invalidate != MI_TLB_INVALIDATE_NONE || Segment != NULL);
    Index = Batch->Count++;
    while (Index != 0 && Batch->Entry[Index - 1].Va > VirtualAddress)
    {
        Batch->Entry[Index] = Batch->Entry[Index - 1];
        Index--;
    }
    Entry = &Batch->Entry[Index];

    Entry->Va = VirtualAddress;
    Entry->Frame = Frame;
    Entry->Segment = Segment;
    Entry->Proto = Proto;
    Entry->Clone = Clone;
    Entry->Private = Private;

    if (Batch->Count == MI_TLB_BATCH_SIZE)
        MiTlbBatchFlush(Space);
}

VOID
MiTlbBatchAdd(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _In_ ULONG Frame,
    _In_opt_ PMI_SEGMENT Segment,
    _In_opt_ PMI_PTE Proto,
    _In_ BOOLEAN Private)
{
    MiTlbBatchInsert(Space, VirtualAddress, Frame, Segment, Proto, NULL, Private);
}

VOID
MiTlbBatchAddClone(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _In_ ULONG Frame,
    _Inout_ PMI_CLONE_PAGE Page)
{
    MiTlbBatchInsert(Space, VirtualAddress, Frame, NULL, NULL, Page, FALSE);
}

#define MI_FAULT_AROUND_PAGES 16

static
VOID
MiPrototypeFaultAround(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ PMI_VAD Vad,
    _In_ ULONG64 VirtualAddress,
    _Inout_ PMI_PTE Slot,
    _In_ ULONG TableFrame)
{
    PMI_SEGMENT Segment = Vad->Segment;
    ULONG64 Start = VirtualAddress & ~(((ULONG64)MI_FAULT_AROUND_PAGES << PAGE_SHIFT) - 1);
    ULONG64 End = Start + ((ULONG64)MI_FAULT_AROUND_PAGES << PAGE_SHIFT);
    ULONG64 TableStart = MiPtNextTableBoundary(Space, VirtualAddress) - (1ULL << Space->System->Arch->Level[1].Shift);
    ULONG64 Va;

    if (Start < MI_VAD_START(Vad))
        Start = MI_VAD_START(Vad);
    if (Start < TableStart)
        Start = TableStart;
    if (End > MI_VAD_END(Vad))
        End = MI_VAD_END(Vad);

    for (Va = Start; Va < End; Va += PAGE_SIZE)
    {
        PMI_PTE Neighbor = Slot + ((LONG64)(Va - VirtualAddress) >> PAGE_SHIFT);
        ULONG64 Page = Vad->SegmentPageOffset + ((Va - MI_VAD_START(Vad)) >> PAGE_SHIFT);
        ULONG Protection;
        PMI_PTE Proto;
        MI_PTE ProtoPte;
        ULONG Frame;

        if (Va == VirtualAddress || MiArchPteRead(Neighbor) != 0 || Page >= MiSegmentPages(Segment) ||
            !MiViewPageCommitted(Vad, Va))
        {
            continue;
        }

        Protection = MiViewDefaultProtection(Vad, Va);
        if (!MI_PROT_IS_ACCESSIBLE(Protection) || (Protection & MI_PROT_NOACCESS) == MI_PROT_GUARD ||
            (MI_PROT_IS_EXECUTE(Protection) && Space->System->Arch->RequiresExplicitIcacheSync))
        {
            continue;
        }

        Proto = MiSegmentProtoPresent(Segment, Page);
        if (Proto == NULL)
            continue;
        ProtoPte = MiArchPteRead(Proto);
        Frame = (ULONG)MiSoftValue(ProtoPte);
        if (MiSoftKind(ProtoPte) != MiSoftResident ||
            !MiPfnShareIncrementIfMapped(&Space->System->Pfn, Frame, Proto, ProtoPte))
        {
            continue;
        }

        MiMakePageValid(Space, Va, Neighbor, TableFrame, Frame, Protection, FALSE);
    }
}

NTSTATUS
MiResolvePrototypeFault(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ PMI_VAD Vad,
    _In_ ULONG64 VirtualAddress,
    _Inout_ PMI_PTE Slot,
    _In_ ULONG TableFrame,
    _In_ MI_FAULT_ACCESS Access,
    _In_ BOOLEAN ConsumeGuard)
{
    ULONG64 Page;
    PMI_SEGMENT Segment = MiViewBackingPage(Vad, VirtualAddress, &Page);
    ULONG Protection;
    NTSTATUS Status;
    MI_PTE ProtoPte;
    PMI_PTE Proto;
    MI_PTE Pte;
    ULONG Frame;

    Pte = MiArchPteRead(Slot);

    if (Page >= MiSegmentPages(Segment))
        return STATUS_ACCESS_VIOLATION;

    Protection = (MiSoftKind(Pte) == MiSoftPrototype) ? MiSoftProtection(Pte)
                                                      : MiViewDefaultProtection(Vad, VirtualAddress);

    if ((Protection & MI_PROT_NOACCESS) == MI_PROT_GUARD)
    {
        if (ConsumeGuard)
            MiPtWrite(Space, VirtualAddress, Slot, TableFrame,
                      MiSoftMake(MiSoftPrototype, Protection & ~MI_PROT_GUARD, 0));
        return STATUS_GUARD_PAGE_VIOLATION;
    }

    if (!MI_PROT_IS_ACCESSIBLE(Protection) ||
        (Access == MiFaultWrite && !MI_PROT_IS_WRITABLE(Protection) && !MI_PROT_IS_COPY(Protection)) ||
        (Access == MiFaultExecute && !MI_PROT_IS_EXECUTE(Protection)))
    {
        return STATUS_ACCESS_VIOLATION;
    }

    Proto = MiSegmentProtoPresent(Segment, Page);
    if (Proto == NULL)
    {
        if (MiSoftKind(MiSegmentDefaultProto(Segment, Page)) == MiSoftDecommitted)
            return STATUS_ACCESS_VIOLATION;
        return STATUS_PENDING_PAGE_IN;
    }
    ProtoPte = MiArchPteRead(Proto);
    Frame = (ULONG)MiSoftValue(ProtoPte);

    if (MiSoftKind(ProtoPte) == MiSoftDecommitted)
        return STATUS_ACCESS_VIOLATION;

    if (!((MiSoftKind(ProtoPte) == MiSoftResident &&
           MiPfnShareIncrementIfMapped(&Space->System->Pfn, Frame, Proto, ProtoPte)) ||
          (MiSoftKind(ProtoPte) == MiSoftTransition &&
           MiPfnReactivateEx(&Space->System->Pfn, Frame, (ULONG64)(ULONG_PTR)Proto, Proto, ProtoPte,
                             MiSoftMake(MiSoftResident, MiSoftProtection(ProtoPte), Frame)))))
    {
        return STATUS_PENDING_PAGE_IN;
    }
    if (MiSoftKind(ProtoPte) == MiSoftTransition)
        MI_COUNT_EVENT(MmTransitionCount, 1);

    Status = MiMakePageValid(Space, VirtualAddress, Slot, TableFrame, Frame, Protection,
                             (BOOLEAN)(Access == MiFaultWrite && MI_PROT_IS_WRITABLE(Protection)));
    MI_ATOMIC_ADD64(&Space->PrototypeFaults, 1);
    if (NT_SUCCESS(Status) && (Access != MiFaultWrite) && !Space->IsSystem)
        MiPrototypeFaultAround(Space, Vad, VirtualAddress, Slot, TableFrame);
    return Status;
}

VOID
MiPrefaultCacheView(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 VirtualAddress,
    _In_ ULONG64 Length,
    _In_ MI_FAULT_ACCESS Access)
{
    PMI_SYSTEM System = Space->System;
    ULONG64 Va = VirtualAddress & ~((ULONG64)PAGE_SIZE - 1);
    ULONG64 End = VirtualAddress + Length;
    PMI_VAD Vad;

    MI_ASSERT(Space == &System->SystemSpace);
    MI_ASSERT(Access == MiFaultRead || Access == MiFaultWrite);
    MI_ASSERT(Length != 0);
    MI_ASSERT(End > VirtualAddress);

    MI_RW_ACQUIRE_SHARED(&Space->Lock);
    Vad = MiVadLocate(Space, Va);
    if (Vad == NULL || Vad->Type != MiVadMapped || Vad->Segment == NULL)
    {
        MI_RW_RELEASE_SHARED(&Space->Lock);
        return;
    }
    MI_ASSERT(MI_VAD_START(Vad) <= Va);
    if (End > MI_VAD_END(Vad))
        End = MI_VAD_END(Vad);
    if (!MI_ATOMIC_READ32(&Vad->PteTouched))
        MI_ATOMIC_CAS32(&Vad->PteTouched, TRUE, FALSE);

    while (Va < End)
    {
        ULONG64 TableEnd = MiPtNextTableBoundary(Space, Va);
        ULONG TableFrame;
        PMI_PTE Slot = MiPtEnsure(Space, Va, &TableFrame);
        KIRQL OldIrql;

        if (Slot == NULL)
            break;
        if (TableEnd > End)
            TableEnd = End;

        OldIrql = MiPfnLock(&System->Pfn, TableFrame);
        for (; Va < TableEnd; Va += PAGE_SIZE, Slot++)
        {
            MI_PTE Pte = MiArchPteRead(Slot);

            if (MiArchPteIsValid(Pte) || (Pte != 0 && MiSoftKind(Pte) != MiSoftPrototype))
                continue;
            (VOID)MiResolvePrototypeFault(Space, Vad, Va, Slot, TableFrame, Access, FALSE);
        }
        MiPfnUnlock(&System->Pfn, TableFrame, OldIrql);
    }

    MI_RW_RELEASE_SHARED(&Space->Lock);
}

NTSTATUS
MiCopyOnWrite(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ PMI_VAD Vad,
    _In_ ULONG64 VirtualAddress,
    _Inout_ PMI_PTE Slot,
    _In_ ULONG TableFrame,
    _In_ MI_PTE Pte)
{
    PMI_SYSTEM System = Space->System;
    ULONG OldFrame = (ULONG)MiArchPteFrame(Pte);
    ULONG Protection = MiArchPteIsExecutable(Pte, (BOOLEAN)!Space->IsSystem) ? MI_PROT_EXECUTE_READWRITE
                                                                            : MI_PROT_READWRITE;
    PVOID Source;
    PVOID Target;
    ULONG Frame;

    if (Vad->Type == MiVadPrivate || !(MI_PFN_FLAGS(&System->Pfn.Pfn[OldFrame]) & MI_PFN_FLAG_PROTOTYPE))
        return STATUS_ACCESS_VIOLATION;

    Frame = MiPfnAllocatePage(&System->Pfn, Space->IsSystem ? 0 : MI_ALLOCATE_HIGH);
    if (Frame == MI_FRAME_INVALID)
        return STATUS_NO_MEMORY;

    Source = MiPfnMapFrame(&System->Pfn, OldFrame);
    Target = MiPfnMapFrame(&System->Pfn, Frame);
    KdbCopyUserPage(Target, Source, OldFrame);
    MiPfnUnmapFrame(&System->Pfn, Target);
    MiPfnUnmapFrame(&System->Pfn, Source);

    if (MI_PROT_FROM_LEAF_CACHE(MiArchPteLeafFlags(Pte)) != 0)
    {
        ULONG Cache = MI_PROT_FROM_LEAF_CACHE(MiArchPteLeafFlags(Pte));
        NTSTATUS Status = MiPfnSetCache(&System->Pfn, Frame, MI_PROT_LEAF_CACHE(Cache | MI_PROT_READWRITE));

        if (!NT_SUCCESS(Status))
        {
            MiPfnShareDecrement(&System->Pfn, Frame, TRUE);
            return Status;
        }
        Protection |= Cache;
    }

    MiPfnInitializePage(&System->Pfn, Frame, MiPtSlotAddress(Slot, TableFrame, VirtualAddress), TableFrame,
                        MiSoftMake(MiSoftDemandZero, Protection, 0), 0);

    MiReleaseViewPage(Space, Vad, VirtualAddress, Slot, TableFrame, MiSoftMake(MiSoftPrototype, Protection, 0));
    MiMakePageValid(Space, VirtualAddress, Slot, TableFrame, Frame, Protection, TRUE);

    MI_ASSERT(Vad->CommitCharge > 0);
    MI_ATOMIC_ADD64(&Space->PrivatePages, 1);
    MI_ATOMIC_ADD64(&Space->CopyOnWriteFaults, 1);
    MI_COUNT_EVENT(MmCopyOnWriteCount, 1);
    return STATUS_SUCCESS;
}

BOOLEAN
MiTrimPrototypePage(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ PMI_VAD Vad,
    _In_ ULONG64 VirtualAddress,
    _Inout_ PMI_PTE Slot,
    _In_ ULONG TableFrame)
{
    MI_PTE Pte = MiArchPteRead(Slot);
    ULONG Protection = MiPteProtection(Space, Pte);
    ULONG Default;

    if (MiCloneTrimPage(Space, VirtualAddress, Slot, TableFrame))
        return TRUE;

    Default = MiViewDefaultProtection(Vad, VirtualAddress);

    MiReleaseViewPage(Space, Vad, VirtualAddress, Slot, TableFrame,
                      (Protection == Default) ? 0 : MiSoftMake(MiSoftPrototype, Protection, 0));
    return TRUE;
}

BOOLEAN
MiViewProtectionAllowed(
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG Maximum,
    _In_ ULONG Protection)
{
    if (!MI_PROT_IS_ACCESSIBLE(Protection))
        return TRUE;

    if (Segment->Kind == MiSegmentImage)
        return TRUE;

    if (Maximum == 0)
        Maximum = Segment->Protection;

    if (MI_PROT_IS_READABLE(Protection) &&
        (!MI_PROT_IS_READABLE(Maximum) || !MI_PROT_IS_READABLE(Segment->Protection)))
    {
        return FALSE;
    }

    if (MI_PROT_IS_WRITABLE(Protection) &&
        (!MI_PROT_IS_WRITABLE(Maximum) || !MI_PROT_IS_WRITABLE(Segment->Protection)))
    {
        return FALSE;
    }

    if (MI_PROT_IS_EXECUTE(Protection) &&
        (!MI_PROT_IS_EXECUTE(Maximum) || !MI_PROT_IS_EXECUTE(Segment->Protection)))
    {
        return FALSE;
    }

    return TRUE;
}

static
ULONG
MiViewAccess(
    _In_ ULONG Protection)
{
    ULONG Access;

    if (!MI_PROT_IS_ACCESSIBLE(Protection))
        return 0;

    Access = 1;
    if (MI_PROT_IS_WRITABLE(Protection))
        Access |= 2;
    if (MI_PROT_IS_EXECUTE(Protection))
        Access |= 4;
    return Access;
}

BOOLEAN
MiViewProtectionCompatible(
    _In_ PMI_VAD Vad,
    _In_ ULONG Protection)
{
    ULONG Requested;

    if (Vad->Type == MiVadImage)
        return TRUE;

    Requested = MiViewAccess(Protection);
    return (MiViewAccess(Vad->Protection) & Requested) == Requested;
}

NTSTATUS
MiSetMappedViewProtection(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ PMI_VAD Vad,
    _In_ ULONG64 Start,
    _In_ ULONG64 End,
    _In_ ULONG Protection)
{
    PMI_SYSTEM System = Space->System;
    NTSTATUS Status = STATUS_SUCCESS;
    LONG64 Charge, Extra, Now;
    ULONG64 Va;
    BOOLEAN Publish = (BOOLEAN)(Space->CfgBitmap && Vad->Type == MiVadMapped &&
                                !(Protection & MI_PROT_CFG_NO_UPDATE) && MI_PROT_IS_EXECUTE(Protection));

    Protection &= ~MI_PROT_CFG_NO_UPDATE;
    if (Protection != MI_PROT_NOACCESS && !MiProtApplyCache(&Protection, MI_PROT_CACHE(Vad->Segment->Protection)))
        return STATUS_INVALID_PAGE_PROTECTION;
    if (Publish)
    {
        Status = MiCfgPrepareRangeLocked(Space, Start, End);
        if (!NT_SUCCESS(Status))
            return Status;
    }

    if (Vad->Type == MiVadImage && MI_PROT_IS_WRITABLE(Protection))
        Protection = (Protection & ~MI_PROT_ACCESS_MASK) |
                     (MI_PROT_IS_EXECUTE(Protection) ? MI_PROT_EXECUTE_WRITECOPY : MI_PROT_WRITECOPY);

    Charge = MiViewCharge(Space, Vad, Start, End, NULL);
    Extra = MiViewCharge(Space, Vad, Start, End, &Protection) - Charge;
    if (Extra > 0)
    {
        if (!MiChargeCommit(Space, Extra))
            return STATUS_COMMITMENT_LIMIT;
        Vad->CommitCharge += Extra;
        Charge += Extra;
    }

    for (Va = Start; Va < End && NT_SUCCESS(Status); Va += PAGE_SIZE)
    {
        ULONG TableFrame;
        PMI_PTE Slot = MiPtEnsure(Space, Va, &TableFrame);
        MI_PTE Pte;

        if (Slot == NULL)
        {
            Status = STATUS_NO_MEMORY;
            break;
        }

        Pte = MiArchPteRead(Slot);

        if (MiCloneProtectPage(Space, Va, Slot, TableFrame, Protection))
            continue;

        if (Pte == 0 || (!MiArchPteIsValid(Pte) && MiSoftKind(Pte) == MiSoftPrototype) ||
            (MiArchPteIsValid(Pte) && MiPfnTracked(&System->Pfn, MiArchPteFrame(Pte)) &&
             (MI_PFN_FLAGS(&System->Pfn.Pfn[MiArchPteFrame(Pte)]) & MI_PFN_FLAG_PROTOTYPE)))
        {
            MiReleaseViewPage(Space, Vad, Va, Slot, TableFrame, MiSoftMake(MiSoftPrototype, Protection, 0));
        }
        else
        {
            ULONG Private = Protection;

            if (MI_PROT_IS_COPY(Private))
                Private = (Private & ~MI_PROT_ACCESS_MASK) |
                          (MI_PROT_IS_EXECUTE(Private) ? MI_PROT_EXECUTE_READWRITE : MI_PROT_READWRITE);

            Status = MiSetPrivatePageProtection(Space, Va, Private);
        }
    }

    if (Extra < 0 || !NT_SUCCESS(Status))
    {
        Now = MiViewCharge(Space, Vad, Start, End, NULL);
        MI_ASSERT(Now <= Charge);
        MI_ASSERT(Vad->CommitCharge >= Charge - Now);
        Vad->CommitCharge -= Charge - Now;
        MiReturnCommit(Space, Charge - Now);
    }
    if (Publish && NT_SUCCESS(Status))
        MiCfgFillRangeLocked(Space, Start, End, 0xff);
    return Status;
}

NTSTATUS
MiProtectMappedView(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ PMI_VAD Vad,
    _In_ ULONG64 Start,
    _In_ ULONG64 End,
    _In_ ULONG Protection)
{
    ULONG Access = Protection & ~MI_PROT_CFG_NO_UPDATE;
    if (Vad->CfgScp && End > MI_VAD_END(Vad) - PAGE_SIZE && Access != MI_PROT_EXECUTE_READ)
        return STATUS_SECTION_PROTECTION;
    if (!MiViewProtectionAllowed(Vad->Segment, Vad->MaximumProtection, Access))
        return STATUS_SECTION_PROTECTION;
    if (!MiViewProtectionCompatible(Vad, Access))
        return STATUS_INVALID_PAGE_PROTECTION;

    return MiSetMappedViewProtection(Space, Vad, Start, End, Protection);
}

static
PMI_SEGMENT
MiDetachMappedView(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _Inout_ PMI_VAD Vad,
    _In_ BOOLEAN RetainTables,
    _In_ BOOLEAN Stale)
{
    PMI_SEGMENT Segment = Vad->Segment;
    ULONG64 End = MI_VAD_END(Vad);
    ULONG64 Va = MI_VAD_START(Vad);
    MI_TLB_BATCH Batch;
    BOOLEAN Owner = MiTlbBatchBegin(Space, &Batch);
    BOOLEAN Deferred = Space->TlbBatch->DeferTables;

    MiCfgFillRangeLocked(Space, Va, End, 0);
    MI_ASSERT(Vad->CommitCharge == MiViewCharge(Space, Vad, Va, End, NULL));
    MI_ASSERT(!Stale || Owner);
    MI_ASSERT(!Stale || Space == &Space->System->SystemSpace);
    MI_ASSERT(!Stale || Vad->CacheView);
    Space->TlbBatch->DeferTables = TRUE;
    if (Stale)
        Batch.Invalidate = MI_TLB_INVALIDATE_NONE;

    while (Va < End)
    {
        ULONG64 TableVa = Va;
        ULONG64 TableEnd = MiPtNextTableBoundary(Space, Va);
        ULONG TableFrame;
        PMI_PTE Slot = MiPtLookup(Space, Va, &TableFrame);
        BOOLEAN Clones;

        if (TableEnd > End)
            TableEnd = End;
        if (Slot == NULL)
        {
            Va = TableEnd;
            continue;
        }

        Clones = MiCloneIntersects(Space, Va, TableEnd);
        for (; Va < TableEnd; Va += PAGE_SIZE, Slot++)
        {
            if (MiArchPteRead(Slot) != 0)
                MiReleaseViewPageEx(Space, Vad, Va, Slot, TableFrame, 0, Clones);
        }
        if (!Deferred && !Stale)
        {
            if (RetainTables && !Space->IsSystem)
                MiPtCacheEmpty(Space, TableFrame, TableVa);
            else
                MiPtPruneEmpty(Space, TableVa);
        }
    }

    Space->TlbBatch->DeferTables = Deferred;
    if (Vad->CfgPage != NULL && !Owner)
        MiTlbBatchFlush(Space);
    MiTlbBatchEnd(Space, Owner);
    if (Vad->CfgPage != NULL)
    {
        MiSegmentDereference(Vad->CfgPage);
        Vad->CfgPage = NULL;
    }
    MiReturnCommit(Space, Vad->CommitCharge);
    MiResetForgetLocked(Space, Vad->Node.StartingVpn << PAGE_SHIFT, (Vad->Node.EndingVpn + 1) << PAGE_SHIFT);
    MiVadRemove(&Space->VadRoot, &Vad->Node);

    MiAdjustSegmentCount(&Segment->MappedViews, -1);
    if (!Vad->CacheView)
        MiAdjustTruncationViews(Segment, -1);
    if (MiViewWritesFile(Vad))
        MiAdjustSegmentCount(&Segment->WritableViews, -1);
    if (Vad->WritableUser)
        MiAdjustSegmentCount(&Segment->WritableUserViews, -1);
    return Segment;
}

VOID
MiRemoveMappedView(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _Inout_ PMI_VAD Vad)
{
    PMI_SEGMENT Segment = MiDetachMappedView(Space, Vad, FALSE, FALSE);

    MI_FREE(Vad);
    MiSegmentDereference(Segment);
}

NTSTATUS
MiMapView(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _Inout_ PMI_SEGMENT Segment,
    _Inout_ PULONG64 BaseAddress,
    _In_ ULONG64 SectionOffset,
    _Inout_ PULONG64 ViewSize,
    _In_ ULONG Protection,
    _In_ ULONG AllocationType)
{
    return MiMapViewEx(Space, Segment, BaseAddress, SectionOffset, ViewSize, Protection, AllocationType, ~0ULL, 0, TRUE);
}

typedef struct _MI_CFG_PAGE_SOURCE
{
    LIST_ENTRY Link;
    PMI_SEGMENT Backing;
    VOID (*Build)(PVOID Page, ULONG64 Bitmap, BOOLEAN ExportSuppression);
    ULONG64 Bitmap;
    BOOLEAN ExportSuppression;
} MI_CFG_PAGE_SOURCE, *PMI_CFG_PAGE_SOURCE;

static NTSTATUS
MiReadCfgPage(PVOID Context, ULONG64 Offset, ULONG Length, PVOID Buffer)
{
    PMI_CFG_PAGE_SOURCE Source = Context;
    if (Offset != 0 || Length != PAGE_SIZE)
        return STATUS_INVALID_PARAMETER;
    Source->Build(Buffer, Source->Bitmap, Source->ExportSuppression);
    return STATUS_SUCCESS;
}

static VOID
MiReleaseCfgPageSource(PVOID Context)
{
    PMI_CFG_PAGE_SOURCE Source = Context;
    PMI_SYSTEM System = Source->Backing->System;
    MI_MUTEX_ACQUIRE(&System->CfgPageLock);
    RemoveEntryList(&Source->Link);
    MI_MUTEX_RELEASE(&System->CfgPageLock);
    MI_FREE(Source);
}

static NTSTATUS
MiInstallCfgPageLocked(PMI_ADDRESS_SPACE Space, PMI_VAD Vad)
{
    PMI_SYSTEM System = Space->System;
    ULONG64 Bitmap = Space->CfgBitmap && (Vad->Segment->CfgInstrumented || Vad->Segment->CfgSystemDll) ?
                     MI_VAD_START(Space->CfgBitmap) : 0;
    BOOLEAN ExportSuppression = (BOOLEAN)(Bitmap != 0 && Space->CfgExportSuppression);
    MI_FILE_OPS Ops = {0};
    PMI_CFG_PAGE_SOURCE Source;
    PLIST_ENTRY Entry;
    NTSTATUS Status = STATUS_SUCCESS;

    /* These weak references share immutable code only for identical bindings. */
    Vad->CfgNeutral = (Bitmap == 0);
    MI_MUTEX_ACQUIRE(&System->CfgPageLock);
    for (Entry = System->CfgPages.Flink; Entry != &System->CfgPages; Entry = Entry->Flink)
    {
        Source = CONTAINING_RECORD(Entry, MI_CFG_PAGE_SOURCE, Link);
        if (Source->Build == Vad->Segment->BuildCfgPage && Source->Bitmap == Bitmap &&
            Source->ExportSuppression == ExportSuppression && MiSegmentTryReference(Source->Backing))
        {
            Vad->CfgPage = Source->Backing;
            goto Done;
        }
    }

    Source = MI_ALLOCATE(sizeof(*Source));
    if (Source == NULL)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Done;
    }
    Source->Build = Vad->Segment->BuildCfgPage;
    Source->Bitmap = Bitmap;
    Source->ExportSuppression = ExportSuppression;
    Ops.Read = MiReadCfgPage;
    Ops.Release = MiReleaseCfgPageSource;
    Status = MiSegmentCreate(System, MiSegmentDataFile, PAGE_SIZE, MI_PROT_EXECUTE_READ,
                             &Ops, Source, NULL, 0, &Source->Backing);
    if (NT_SUCCESS(Status))
    {
        MiSegmentCloseWhenUnused(Source->Backing);
        InsertTailList(&System->CfgPages, &Source->Link);
        Vad->CfgPage = Source->Backing;
    }
    else
    {
        MI_FREE(Source);
    }
Done:
    MI_MUTEX_RELEASE(&System->CfgPageLock);
    return Status;
}

static
NTSTATUS
MiMapViewInternal(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _Inout_ PMI_SEGMENT Segment,
    _Inout_ PULONG64 BaseAddress,
    _In_ ULONG64 SectionOffset,
    _Inout_ PULONG64 ViewSize,
    _In_ ULONG Protection,
    _In_ ULONG AllocationType,
    _In_ ULONG64 LowestAddress,
    _In_ ULONG64 HighestAddress,
    _In_ ULONG MaximumProtection,
    _In_ BOOLEAN Inherit,
    _In_ BOOLEAN CacheView)
{
    ULONG64 Size = *ViewSize;
    ULONG64 Start = *BaseAddress;
    ULONG64 SegmentSize;
    ULONG64 Pages;
    PMI_VAD Vad;
    PMI_VAD Placeholder = NULL;
    NTSTATUS Failure = STATUS_NO_MEMORY;
    LONG64 Charge;
    BOOLEAN Replace = (BOOLEAN)((AllocationType & MI_MEM_REPLACE_PLACEHOLDER) != 0);
    BOOLEAN PageGranular = (BOOLEAN)((AllocationType & MI_MEM_PAGE_GRANULAR) != 0);
    BOOLEAN CfgScp = (BOOLEAN)((AllocationType & MI_MEM_CFG_SCP) != 0);
    BOOLEAN TargetsInvalid = (BOOLEAN)((Protection & MI_PROT_CFG_NO_UPDATE) != 0);

    Protection &= ~MI_PROT_CFG_NO_UPDATE;
    if ((SectionOffset & ((Replace ? PAGE_SIZE : Space->Granularity) - 1)) ||
        (Start & (((Replace || PageGranular) ? PAGE_SIZE : Space->Granularity) - 1)) ||
        (Replace && (Start == 0 || (AllocationType & MI_MEM_LARGE_PAGES))))
        return STATUS_INVALID_PARAMETER;

    if (Protection != MI_PROT_NOACCESS && !MiProtApplyCache(&Protection, MI_PROT_CACHE(Segment->Protection)))
        return STATUS_INVALID_PAGE_PROTECTION;

    if ((Protection & ~MI_PROT_MASK) ||
        (Protection != MI_PROT_NOACCESS &&
         !MI_PROT_IS_ACCESSIBLE(Protection)))
        return STATUS_INVALID_PAGE_PROTECTION;

    if (!MiViewProtectionAllowed(Segment, MaximumProtection, Protection))
        return STATUS_SECTION_PROTECTION;

    SegmentSize = MiSegmentSize(Segment);
    if (SectionOffset >= SegmentSize)
        return STATUS_INVALID_VIEW_SIZE;

    if (Size == 0)
        Size = SegmentSize - SectionOffset;

    if (!(AllocationType & MI_MEM_RESERVE) && Size > MI_PAGE_ALIGN_UP(SegmentSize) - SectionOffset)
        return STATUS_INVALID_VIEW_SIZE;

    if (CfgScp && (Segment->BuildCfgPage == NULL || Segment->Kind != MiSegmentImage || SectionOffset ||
                   Size != SegmentSize || Size > ~0ULL - 2 * PAGE_SIZE || Space->IsSystem || CacheView ||
                   (AllocationType & (MI_MEM_LARGE_PAGES | MI_MEM_NO_EXECUTE_IMAGE))))
        return STATUS_INVALID_PARAMETER;

    if (AllocationType & MI_MEM_LARGE_PAGES)
    {
        if (Segment->LargeFrames == NULL)
            return STATUS_INVALID_PARAMETER;
        if (LowestAddress != 0)
            return STATUS_NOT_SUPPORTED;
        return MiMapLargeSection(Space, Segment, BaseAddress, SectionOffset, ViewSize,
                                 Protection | (TargetsInvalid ? MI_PROT_CFG_NO_UPDATE : 0),
                                 AllocationType, HighestAddress, MaximumProtection, Inherit);
    }

    Vad = MiVadAllocateAndLock(Space);
    if (Vad == NULL)
    {
        MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
        return STATUS_NO_MEMORY;
    }

    MiAdjustSegmentCount(&Segment->MappedViews, 1);
    MiSegmentReference(Segment);

    Size = MI_PAGE_ALIGN_UP(Size);
    if (CfgScp)
        Size += PAGE_SIZE;
    Pages = Size >> PAGE_SHIFT;

    if (Start == 0)
    {
        ULONG64 Vpn;
        BOOLEAN Found = MiSpaceFindEmptyRange(Space, Pages, Space->Granularity >> PAGE_SHIFT,
                                              LowestAddress >> PAGE_SHIFT, HighestAddress >> PAGE_SHIFT,
                                              (BOOLEAN)((AllocationType & MI_MEM_TOP_DOWN) != 0), &Vpn);

        if (!Found)
        {
            MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
            goto Fail;
        }

        Start = Vpn << PAGE_SHIFT;
    }
    else if (Replace)
    {
        Placeholder = MiVadLocate(Space, Start);
        if (Placeholder == NULL || !Placeholder->Placeholder || Placeholder->StaleView || MI_VAD_START(Placeholder) != Start ||
            MI_VAD_END(Placeholder) != Start + Size || Start + Size - 1 > HighestAddress)
        {
            MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
            MI_FREE(Vad);
            MiAdjustSegmentCount(&Segment->MappedViews, -1);
            MiSegmentDereference(Segment);
            return STATUS_CONFLICTING_ADDRESSES;
        }
        MiAssertPlaceholderVad(Placeholder);
        MiVadRemove(&Space->VadRoot, &Placeholder->Node);
    }
    else if (Start < Space->LowestVa || Start < LowestAddress || Start + Size - 1 > Space->HighestVa ||
             Start + Size < Start || Start + Size - 1 > HighestAddress ||
             MiVadFindOverlap(&Space->VadRoot, Start >> PAGE_SHIFT, (Start + Size - 1) >> PAGE_SHIFT) != NULL)
    {
        MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
        MI_FREE(Vad);
        MiAdjustSegmentCount(&Segment->MappedViews, -1);
        MiSegmentDereference(Segment);
        return STATUS_CONFLICTING_ADDRESSES;
    }

    Vad->Node.StartingVpn = Start >> PAGE_SHIFT;
    Vad->Node.EndingVpn = ((Start + Size) >> PAGE_SHIFT) - 1;
    Vad->Protection = Protection;
    Vad->MaximumProtection = (UCHAR)(MaximumProtection & MI_PROT_ACCESS_MASK);
    Vad->Type = (Segment->Kind == MiSegmentImage) ? MiVadImage : MiVadMapped;
    Vad->NoExecuteImage = (BOOLEAN)(Vad->Type == MiVadImage && (AllocationType & MI_MEM_NO_EXECUTE_IMAGE));
    Vad->CfgScp = CfgScp;
    Vad->CopyOnWrite = (BOOLEAN)MI_PROT_IS_COPY(Protection);
    Vad->Inherit = Inherit;
    Vad->CacheView = CacheView;
    Vad->WritableUser = (BOOLEAN)(!Space->IsSystem && !CacheView && MI_PROT_IS_WRITABLE(Protection));
    Vad->Segment = Segment;
    Vad->SegmentPageOffset = SectionOffset >> PAGE_SHIFT;
    Vad->FromPlaceholder = (BOOLEAN)(Placeholder != NULL);

    Charge = MiViewDefaultCharge(Vad, Start, Start + Size);
    if (!MiChargeCommit(Space, Charge))
    {
        if (Placeholder != NULL)
            MiVadInsert(&Space->VadRoot, &Placeholder->Node);
        MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
        Failure = STATUS_COMMITMENT_LIMIT;
        goto Fail;
    }
    Vad->CommitCharge = Charge;

    if (!MiVadInsert(&Space->VadRoot, &Vad->Node))
    {
        MiReturnCommit(Space, Charge);
        if (Placeholder != NULL)
            MiVadInsert(&Space->VadRoot, &Placeholder->Node);
        MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
        goto Fail;
    }

    if (!CacheView)
        MiAdjustTruncationViews(Segment, 1);
    if (MiViewWritesFile(Vad))
        MiAdjustSegmentCount(&Segment->WritableViews, 1);
    if (Vad->WritableUser)
        MiAdjustSegmentCount(&Segment->WritableUserViews, 1);

    if (Vad->NoExecuteImage || CfgScp || Space->CfgBitmap)
    {
        NTSTATUS Status = STATUS_SUCCESS;
        if (Vad->Type == MiVadImage && !TargetsInvalid)
            Status = MiCfgInitializeImageLocked(Space, Vad);
        else
        {
            MiCfgFillRangeLocked(Space, Start, Start + Size, 0);
            if (Vad->Type == MiVadMapped && MI_PROT_IS_EXECUTE(Protection))
            {
                Status = MiCfgPrepareRangeLocked(Space, Start, Start + Size);
                if (NT_SUCCESS(Status) && !TargetsInvalid)
                    MiCfgFillRangeLocked(Space, Start, Start + Size, 0xff);
            }
        }
        if (NT_SUCCESS(Status) && CfgScp)
            Status = MiInstallCfgPageLocked(Space, Vad);
        if (NT_SUCCESS(Status) && Vad->NoExecuteImage)
            Status = MiSetMappedViewProtection(Space, Vad, Start, Start + Size, MI_PROT_READONLY);

        if (!NT_SUCCESS(Status))
        {
            PMI_SEGMENT Detached = MiDetachMappedView(Space, Vad, FALSE, FALSE);

            MI_ASSERT(Detached == Segment);
            if (Placeholder != NULL)
                MiVadInsert(&Space->VadRoot, &Placeholder->Node);
            MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
            MI_FREE(Vad);
            MiSegmentDereference(Detached);
            return Status;
        }
    }
    MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);

    if (Placeholder != NULL)
        MI_FREE(Placeholder);

    *BaseAddress = Start;
    *ViewSize = Size;
    return STATUS_SUCCESS;

Fail:
    MI_FREE(Vad);
    MiAdjustSegmentCount(&Segment->MappedViews, -1);
    MiSegmentDereference(Segment);
    return Failure;
}

NTSTATUS
MiMapViewEx(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _Inout_ PMI_SEGMENT Segment,
    _Inout_ PULONG64 BaseAddress,
    _In_ ULONG64 SectionOffset,
    _Inout_ PULONG64 ViewSize,
    _In_ ULONG Protection,
    _In_ ULONG AllocationType,
    _In_ ULONG64 HighestAddress,
    _In_ ULONG MaximumProtection,
    _In_ BOOLEAN Inherit)
{
    return MiMapViewInternal(Space, Segment, BaseAddress, SectionOffset, ViewSize,
                             Protection, AllocationType, 0, HighestAddress, MaximumProtection, Inherit, FALSE);
}

NTSTATUS
MiMapViewBounded(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _Inout_ PMI_SEGMENT Segment,
    _Inout_ PULONG64 BaseAddress,
    _In_ ULONG64 SectionOffset,
    _Inout_ PULONG64 ViewSize,
    _In_ ULONG Protection,
    _In_ ULONG AllocationType,
    _In_ ULONG64 LowestAddress,
    _In_ ULONG64 HighestAddress,
    _In_ ULONG MaximumProtection,
    _In_ BOOLEAN Inherit)
{
    return MiMapViewInternal(Space, Segment, BaseAddress, SectionOffset, ViewSize,
                             Protection, AllocationType, LowestAddress, HighestAddress, MaximumProtection, Inherit,
                             FALSE);
}

NTSTATUS
MiMapCacheView(
    _Inout_ PMI_SEGMENT Segment,
    _Inout_ PULONG64 BaseAddress,
    _In_ ULONG64 SectionOffset,
    _Inout_ PULONG64 ViewSize)
{
    return MiMapViewInternal(&Segment->System->SystemSpace, Segment, BaseAddress, SectionOffset, ViewSize,
                             MI_PROT_READWRITE, MI_MEM_RESERVE, 0, ~0ULL, 0, FALSE, TRUE);
}

static
VOID
MiFreeVadList(
    _In_opt_ PMI_VAD Vad)
{
    while (Vad != NULL)
    {
        PMI_VAD Next = (PMI_VAD)Vad->Node.Left;

        MI_FREE(Vad);
        Vad = Next;
    }
}

static
VOID
MiAssertStaleViews(
    _In_ PMI_SYSTEM System)
{
#if DBG || defined(MM_HOST_TEST)
    ULONG i;

    MI_ASSERT(System->StaleViewCount <= MI_STALE_VIEW_LIMIT);
    for (i = 0; i < MI_STALE_VIEW_LIMIT; i++)
    {
        PMI_VAD Vad = System->StaleViews[i];

        MI_ASSERT((i < System->StaleViewCount) == (Vad != NULL));
        if (Vad == NULL)
            continue;
        MI_ASSERT(Vad->StaleView);
        MiAssertPlaceholderVad(Vad);
        MI_ASSERT(MiVadFind(&System->SystemSpace.VadRoot, Vad->Node.StartingVpn) == &Vad->Node);
    }
#else
    UNREFERENCED_PARAMETER(System);
#endif
}

VOID
MiFlushStaleViewsLocked(
    _Inout_ PMI_ADDRESS_SPACE Space)
{
    PMI_SYSTEM System = Space->System;
    MI_TLB_BATCH Batch;
    BOOLEAN Owner;
    ULONG i;

    MI_ASSERT(Space == &System->SystemSpace);
    MiAssertStaleViews(System);
    if (System->StaleViewCount == 0)
        return;

    Owner = MiTlbBatchBegin(Space, &Batch);
    MI_ASSERT(Owner);
    Space->TlbBatch->Invalidate = MI_TLB_INVALIDATE_ALL;
    for (i = 0; i < System->StaleViewCount; i++)
    {
        PMI_VAD Vad = System->StaleViews[i];
        ULONG64 Va = MI_VAD_START(Vad);
        ULONG64 End = MI_VAD_END(Vad);

        MiVadRemove(&Space->VadRoot, &Vad->Node);
        while (Va < End)
        {
            MiPtPruneEmpty(Space, Va);
            Va = MiPtNextTableBoundary(Space, Va);
        }
        System->StaleViews[i] = NULL;
        if (!MiVadCacheFree(Space, Vad))
        {
            Vad->Node.Left = (PMI_VAD_NODE)System->StaleVadSpares;
            System->StaleVadSpares = Vad;
        }
    }
    System->StaleViewCount = 0;
    if (Owner)
        MiTlbBatchEnd(Space, Owner);
    else
        MiArchTlbInvalidateAll(TRUE);
    MiAssertStaleViews(System);
}

VOID
MiFlushStaleViews(
    _Inout_ PMI_ADDRESS_SPACE Space)
{
    PMI_VAD Spares;

    MI_ASSERT(Space == &Space->System->SystemSpace);
    MI_RW_ACQUIRE_EXCLUSIVE(&Space->Lock);
    MiFlushStaleViewsLocked(Space);
    Spares = Space->System->StaleVadSpares;
    Space->System->StaleVadSpares = NULL;
    MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
    MiFreeVadList(Spares);
}

static
VOID
MiRetainStaleView(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _Inout_ PMI_VAD Vad,
    _In_ ULONG64 StartingVpn,
    _In_ ULONG64 EndingVpn)
{
    PMI_SYSTEM System = Space->System;

    MI_ASSERT(Space == &System->SystemSpace);
    MI_ASSERT(Space->TlbBatch == NULL);
    MiAssertStaleViews(System);
    MI_ASSERT(System->StaleViewCount < MI_STALE_VIEW_LIMIT);
    RtlZeroMemory(Vad, sizeof(*Vad));
    Vad->Node.StartingVpn = StartingVpn;
    Vad->Node.EndingVpn = EndingVpn;
    Vad->Protection = MI_PROT_NOACCESS;
    Vad->Type = MiVadPrivate;
    Vad->Placeholder = TRUE;
    Vad->StaleView = TRUE;
    MiAssertPlaceholderVad(Vad);
    if (!MiVadInsert(&Space->VadRoot, &Vad->Node))
    {
        MI_ASSERT(FALSE);
        MiArchTlbInvalidateAll(TRUE);
        Vad->Node.Left = (PMI_VAD_NODE)System->StaleVadSpares;
        System->StaleVadSpares = Vad;
        return;
    }
    System->StaleViews[System->StaleViewCount++] = Vad;
    if (System->StaleViewCount == MI_STALE_VIEW_LIMIT)
        MiFlushStaleViewsLocked(Space);
    MiAssertStaleViews(System);
}

NTSTATUS
MiUnmapViewEx(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 BaseAddress,
    _In_ BOOLEAN PreservePlaceholder)
{
    PMI_SEGMENT Segment;
    PMI_VAD Vad;
    PMI_VAD Spares = NULL;
    ULONG64 StartingVpn;
    ULONG64 EndingVpn;
    BOOLEAN Stale;

    MI_RW_ACQUIRE_EXCLUSIVE(&Space->Lock);

    Vad = MiVadLocate(Space, BaseAddress);
    if (PreservePlaceholder && Vad != NULL && (!Vad->FromPlaceholder || Vad->Type == MiVadPrivate))
    {
        MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
        return (Vad->Type == MiVadPrivate) ? STATUS_NOT_MAPPED_VIEW : STATUS_CONFLICTING_ADDRESSES;
    }
    if (Vad != NULL && Vad->Type == MiVadLarge && Vad->Segment != NULL)
    {
        if (!NT_SUCCESS(MiLockRangeRemove(Space, MI_VAD_START(Vad), MI_VAD_END(Vad))))
        {
            MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        Segment = MiReleaseLargePagesLocked(Space, Vad);
        MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
        MiSegmentDereference(Segment);
        return STATUS_SUCCESS;
    }
    if (Vad == NULL || Vad->Type == MiVadPrivate || MI_VAD_IS_DIRECT(Vad))
    {
        MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
        return STATUS_NOT_MAPPED_VIEW;
    }

    if (!NT_SUCCESS(MiLockRangeRemove(Space, MI_VAD_START(Vad), MI_VAD_END(Vad))))
    {
        MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    StartingVpn = Vad->Node.StartingVpn;
    EndingVpn = Vad->Node.EndingVpn;
    Stale = (BOOLEAN)(!PreservePlaceholder && Space == &Space->System->SystemSpace && Vad->CacheView);
    Segment = MiDetachMappedView(Space, Vad, TRUE, Stale);
    if (PreservePlaceholder)
    {
        RtlZeroMemory(Vad, sizeof(*Vad));
        Vad->Node.StartingVpn = StartingVpn;
        Vad->Node.EndingVpn = EndingVpn;
        Vad->Protection = MI_PROT_NOACCESS;
        Vad->Type = MiVadPrivate;
        Vad->Placeholder = TRUE;
        MiAssertPlaceholderVad(Vad);
        MiVadInsert(&Space->VadRoot, &Vad->Node);
        Vad = NULL;
    }
    else if (Stale)
    {
        MiRetainStaleView(Space, Vad, StartingVpn, EndingVpn);
        Vad = NULL;
    }
    else if (MiVadCacheFree(Space, Vad))
    {
        Vad = NULL;
    }
    if (Space == &Space->System->SystemSpace)
    {
        Spares = Space->System->StaleVadSpares;
        Space->System->StaleVadSpares = NULL;
    }
    MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);

    if (Vad != NULL)
        MI_FREE(Vad);
    MiFreeVadList(Spares);
    MiSegmentDereference(Segment);
    return STATUS_SUCCESS;
}

NTSTATUS
MiUnmapView(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 BaseAddress)
{
    return MiUnmapViewEx(Space, BaseAddress, FALSE);
}

#define MI_SET_MODIFIED_BATCH 64

static
VOID
MiSetRangeModifiedFlush(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 FlushStart,
    _In_ ULONG64 FlushLast,
    _In_reads_(Count) const ULONG *Frames,
    _In_ ULONG Count)
{
    ULONG i;

    MI_ASSERT(Count != 0);
    MI_ASSERT(Count <= MI_SET_MODIFIED_BATCH);
    MI_ASSERT(FlushStart <= FlushLast);
    MI_ASSERT(((FlushLast - FlushStart) & (PAGE_SIZE - 1)) == 0);
    MiTlbInvalidateSpace(Space, FlushStart, ((FlushLast - FlushStart) >> PAGE_SHIFT) + 1);
    for (i = 0; i < Count; i++)
        MiPfnSetModified(&Space->System->Pfn, Frames[i]);
}

static
VOID
MiSetRangeModifiedLocked(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 BaseAddress,
    _In_ ULONG64 Length,
    _In_ BOOLEAN CleanPages)
{
    PMI_SYSTEM System = Space->System;
    ULONG64 End = MI_PAGE_ALIGN_UP(BaseAddress + Length);
    ULONG64 Va = MI_PAGE_ALIGN_DOWN(BaseAddress);
    ULONG64 FlushStart = 0;
    ULONG64 FlushLast = 0;
    ULONG Frames[MI_SET_MODIFIED_BATCH];
    ULONG Count = 0;

    while (Va < End)
    {
        PMI_PTE Slot = MiPtLookup(Space, Va, NULL);
        MI_PTE Pte;

        if (Slot == NULL)
        {
            ULONG64 Next = MiPtNextTableBoundary(Space, Va);

            Va = (Next < End) ? Next : End;
            continue;
        }

        Pte = MiArchPteRead(Slot);
        if (MiArchPteIsValid(Pte) && !MiArchPteIsDirty(Pte))
        {
            if (CleanPages)
                MiPfnSetModified(&System->Pfn, (ULONG)MiArchPteFrame(Pte));
        }
        else if (MiArchPteIsValid(Pte))
        {
            MiArchPteWrite(Slot, MiArchPteSetDirty(Pte, FALSE));
            if (Count == 0)
                FlushStart = Va;
            MI_ASSERT(Count == 0 || Va > FlushLast);
            FlushLast = Va;
            Frames[Count++] = (ULONG)MiArchPteFrame(Pte);
            if (Count == MI_SET_MODIFIED_BATCH)
            {
                MiSetRangeModifiedFlush(Space, FlushStart, FlushLast, Frames, Count);
                Count = 0;
            }
        }

        Va += PAGE_SIZE;
    }

    if (Count != 0)
        MiSetRangeModifiedFlush(Space, FlushStart, FlushLast, Frames, Count);
}

VOID
MiCollectRangeModifiedLocked(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 BaseAddress,
    _In_ ULONG64 Length)
{
    MiSetRangeModifiedLocked(Space, BaseAddress, Length, FALSE);
}

NTSTATUS
MiSetRangeModified(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 BaseAddress,
    _In_ ULONG64 Length)
{
    MI_RW_ACQUIRE_EXCLUSIVE(&Space->Lock);
    MiSetRangeModifiedLocked(Space, BaseAddress, Length, TRUE);
    MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
    return STATUS_SUCCESS;
}

NTSTATUS
MiFlushVirtualMemory(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _Inout_ PULONG64 BaseAddress,
    _Inout_ PULONG64 RegionSize,
    _In_ BOOLEAN AcquireFile)
{
    ULONG64 Start = MI_PAGE_ALIGN_DOWN(*BaseAddress);
    NTSTATUS Status = STATUS_SUCCESS;
    PMI_SEGMENT Segment;
    BOOLEAN Writable;
    ULONG64 Offset;
    ULONG64 End;
    PMI_VAD Vad;

    MI_RW_ACQUIRE_EXCLUSIVE(&Space->Lock);

    Vad = MiVadLocate(Space, Start);
    if (Vad == NULL || (Vad->Type != MiVadMapped && Vad->Type != MiVadImage &&
                        !(Vad->Type == MiVadLarge && Vad->Segment != NULL)))
    {
        MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);
        return STATUS_NOT_MAPPED_VIEW;
    }

    End = (*RegionSize == 0) ? MI_VAD_END(Vad) : MI_PAGE_ALIGN_UP(*BaseAddress + *RegionSize);
    if (End > MI_VAD_END(Vad))
        End = MI_VAD_END(Vad);

    Segment = Vad->Segment;
    Writable = (BOOLEAN)(Segment->Kind == MiSegmentDataFile && !Vad->CopyOnWrite);
    Offset = (Vad->SegmentPageOffset << PAGE_SHIFT) + (Start - MI_VAD_START(Vad));
    MiSegmentReference(Segment);
    MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);

    *BaseAddress = Start;
    *RegionSize = End - Start;

    if (Writable)
    {
        MI_RW_ACQUIRE_EXCLUSIVE(&Space->Lock);
        MiCollectRangeModifiedLocked(Space, Start, End - Start);
        MI_RW_RELEASE_EXCLUSIVE(&Space->Lock);

        /* The cache manager flushes its views with the file already held. */
        AcquireFile = (BOOLEAN)(AcquireFile && Segment->FileOps.AcquireForFlush != NULL);
        if (AcquireFile)
            Status = Segment->FileOps.AcquireForFlush(Segment->FileContext);

        if (NT_SUCCESS(Status))
        {
            Status = MiSegmentFlush(Segment, Offset, End - Start);

            if (AcquireFile)
                Segment->FileOps.ReleaseForFlush(Segment->FileContext);
        }
    }

    MiSegmentDereference(Segment);
    return Status;
}

NTSTATUS
MiSegmentExtend(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 NewSizeInBytes)
{
    ULONG64 NewPages = MI_PAGE_ALIGN_UP(NewSizeInBytes) >> PAGE_SHIFT;
    NTSTATUS Status = STATUS_SUCCESS;

    if (Segment->Kind == MiSegmentImage || Segment->LargeFrames != NULL)
        return STATUS_INVALID_PARAMETER;

    if (NewSizeInBytes > MI_MAXIMUM_SEGMENT_PAGES * PAGE_SIZE)
        return STATUS_SECTION_TOO_BIG;

    MI_MUTEX_ACQUIRE(&Segment->Lock);

    if (NewSizeInBytes > MiSegmentSize(Segment))
    {
        if (NewPages > MiSegmentPages(Segment))
        {
            LONG64 Extra = (LONG64)(NewPages - MiSegmentPages(Segment));

            if (Segment->Kind == MiSegmentPageFileBacked && !Segment->Reserved &&
                !MiSegmentChargeCommit(Segment, Extra))
            {
                Status = STATUS_COMMITMENT_LIMIT;
            }
            else
            {
                KIRQL OldIrql;

                MI_SPIN_ACQUIRE(&Segment->System->SegmentListLock, &OldIrql);
                Status = MiSegmentGrow(Segment, NewPages);
                MiSegmentLinkChunksLocked(Segment);
                MI_SPIN_RELEASE(&Segment->System->SegmentListLock, OldIrql);
            }
        }

        if (NT_SUCCESS(Status))
        {
            Segment->ReadGeneration++;
            MiSegmentFileChanged(Segment, (ULONG64)Segment->SizeInBytes >> PAGE_SHIFT, ~0ULL);
            MI_ATOMIC_WRITE64(&Segment->SizeInBytes, (LONG64)NewSizeInBytes);
        }
    }

    MI_MUTEX_RELEASE(&Segment->Lock);
    return Status;
}

static
NTSTATUS
MiSegmentWriteFrames(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG Bytes,
    _In_ const ULONG *Frames,
    _In_ ULONG PageCount)
{
    NTSTATUS Status;

    if (Bytes == 0 || (Segment->FileOps.Write == NULL && Segment->FileOps.WriteFrames == NULL))
        return STATUS_SUCCESS;

    if (Segment->FileOps.WriteFrames != NULL)
    {
        Status = Segment->FileOps.WriteFrames(Segment->FileContext, Offset, Bytes, Frames, PageCount);
    }
    else
    {
        PVOID Mapping;

        MI_ASSERT(PageCount == 1);
        Mapping = MiArchMapFrame(Frames[0]);
        Status = Segment->FileOps.Write(Segment->FileContext, Offset, Bytes, Mapping);
        MiArchUnmapFrame(Mapping);
    }

    if (NT_SUCCESS(Status))
    {
        MI_ATOMIC_ADD64(&Segment->PagesWritten, PageCount);
        MI_COUNT_EVENT(MmMappedPagesWriteCount, PageCount);
        MI_COUNT_EVENT(MmMappedWriteIoCount, 1);
    }

    return Status;
}

static
NTSTATUS
MiSegmentWritePage(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page,
    _In_ ULONG Frame,
    _In_ MI_PTE Original)
{
    ULONG64 Offset = MiSoftValue(Original) << MI_SECTOR_SHIFT;

    return MiSegmentWriteFrames(Segment, Offset, MiSegmentPageBytes(Segment, Page, Offset), &Frame, 1);
}

static
BOOLEAN
MiSegmentPageUnwritten(
    _In_ PMI_SYSTEM System,
    _In_ ULONG Frame)
{
    UCHAR Flags;
    KIRQL OldIrql;

    MI_ASSERT(MiPfnTracked(&System->Pfn, Frame));
    Flags = MI_PFN_FLAGS(&System->Pfn.Pfn[Frame]);
    if (Flags & MI_PFN_FLAG_LOCK)
    {
        OldIrql = MiPfnLock(&System->Pfn, Frame);
        Flags = MI_PFN_FLAGS(&System->Pfn.Pfn[Frame]);
        MiPfnUnlock(&System->Pfn, Frame, OldIrql);
    }

    return (BOOLEAN)((Flags & (MI_PFN_FLAG_MODIFIED | MI_PFN_FLAG_IN_FLIGHT)) != 0);
}

static
ULONG64
MiSegmentChunkEpoch(
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG64 Number,
    _In_ PMI_PTE Chunk)
{
    PMI_PFN_DATABASE Db = &Segment->System->Pfn;
    ULONG64 First = (ULONG64)(ULONG_PTR)Chunk;
    ULONG64 Last = First + MiSegmentChunkPages(Number) * sizeof(MI_PTE) - 1;
    ULONG64 Epoch = (ULONG64)MI_ATOMIC_READ64(MiPfnModifiedEpoch(Db, First)) + 1;

    MI_ASSERT((Last >> PAGE_SHIFT) - (First >> PAGE_SHIFT) <= 1);
    if ((First >> PAGE_SHIFT) != (Last >> PAGE_SHIFT))
        Epoch += (ULONG64)MI_ATOMIC_READ64(MiPfnModifiedEpoch(Db, Last));

    MI_ASSERT(Epoch != 0);
    return Epoch;
}

static
ULONG64
MiSegmentSkipClean(
    _In_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page,
    _In_ ULONG64 Last)
{
    while (Page < Last)
    {
        ULONG64 Number = MiSegmentChunkNumber(Page);
        ULONG64 First = MiSegmentChunkFirstPage(Number);
        ULONG64 Next = MiSegmentNextChunkPage(Page);
        ULONG64 End = (Next < Last) ? Next : Last;
        ULONG Index = (ULONG)(Number & (MI_SEGMENT_NODE_SLOTS - 1));
        PVOID volatile *Slot = MiSegmentChunkSlot(Segment, Number, FALSE, NULL);
        PMI_PTE Chunk = (Slot != NULL) ? MI_ATOMIC_READ_POINTER(Slot) : NULL;
        PMI_SEGMENT_NODE Node;
        BOOLEAN Whole;
        ULONG64 Epoch;
        PMI_PTE Proto;

        if (Chunk == NULL)
        {
            Page = MiSegmentSkipAbsent(Segment, Page);
            continue;
        }

        Node = CONTAINING_RECORD(Slot - Index, MI_SEGMENT_NODE, Slot);
        Epoch = MiSegmentChunkEpoch(Segment, Number, Chunk);
        MI_ASSERT(Node->CleanEpoch[Index] <= Epoch);
        if (Node->CleanEpoch[Index] == Epoch)
        {
            Page = End;
            continue;
        }

        Whole = (BOOLEAN)(Page == First && (End == Next || End == MiSegmentPages(Segment)));
        for (Proto = &Chunk[Page - First]; Page < End; Page++, Proto++)
        {
            MI_PTE Pte = MiArchPteRead(Proto);
            MI_SOFT_KIND Kind = MiSoftKind(Pte);

            if ((Kind == MiSoftResident || Kind == MiSoftTransition) &&
                MiSegmentPageUnwritten(Segment->System, (ULONG)MiSoftValue(Pte)))
            {
                return Page;
            }
        }

        if (Whole)
            Node->CleanEpoch[Index] = Epoch;
    }

    return Last;
}

NTSTATUS
MiSegmentFlush(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG64 Length)
{
    PMI_SYSTEM System = Segment->System;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG64 First = Offset >> PAGE_SHIFT;
    ULONG64 Last;
    ULONG64 Page;
    ULONG Limit = Segment->FileOps.WriteFrames != NULL ? MI_MAX_FILE_FLUSH_PAGES : 1;

    if (Segment->Kind != MiSegmentDataFile || Length == 0)
        return STATUS_SUCCESS;

    if (Offset + Length < Offset || Offset + Length > ~(ULONG64)(PAGE_SIZE - 1))
        return STATUS_INVALID_PARAMETER;

    MI_MUTEX_ACQUIRE(&Segment->FlushLock);
    MI_MUTEX_ACQUIRE(&Segment->Lock);

    Last = MI_PAGE_ALIGN_UP(Offset + Length) >> PAGE_SHIFT;
    if (Last > MiSegmentPages(Segment))
        Last = MiSegmentPages(Segment);

    for (Page = MiSegmentSkipClean(Segment, First, Last); Page < Last; Page = MiSegmentSkipClean(Segment, Page, Last))
    {
        ULONG Frames[MI_MAX_FILE_FLUSH_PAGES];
        ULONG Count = 0;
        ULONG Bytes = 0;
        ULONG64 RunPage = Page;
        ULONG64 RunOffset = 0;
        ULONG64 BridgeEnd = Page;
        NTSTATUS WriteStatus;
        ULONG i;

        while (Page < Last && Count < Limit)
        {
            PMI_PTE Proto = MiSegmentProtoPresent(Segment, Page);
            MI_PTE Pte;
            MI_SOFT_KIND Kind;
            ULONG64 FileOffset;
            ULONG PageBytes;
            ULONG Frame;

            if (Proto == NULL)
                break;

            Pte = MiArchPteRead(Proto);
            Kind = MiSoftKind(Pte);
            if (Kind != MiSoftResident && Kind != MiSoftTransition)
                break;

            if (!MiSegmentPageUnwritten(System, (ULONG)MiSoftValue(Pte)) && Page >= BridgeEnd)
            {
                ULONG64 Next;
                ULONG64 Bridge = RunPage + ((Limit < MI_MAX_FILE_WRITE_PAGES) ? Limit : MI_MAX_FILE_WRITE_PAGES);
                ULONG64 End = (Last < Bridge) ? Last : Bridge;

                if (Count == 0)
                    break;
                for (Next = Page + 1; Next < End; Next++)
                {
                    MI_PTE NextPte = MiSegmentProtoRead(Segment, Next);
                    MI_SOFT_KIND NextKind = MiSoftKind(NextPte);

                    if (NextKind != MiSoftResident && NextKind != MiSoftTransition)
                        break;
                    if (MiSegmentPageUnwritten(System, (ULONG)MiSoftValue(NextPte)))
                    {
                        BridgeEnd = Next;
                        break;
                    }
                }
                if (Page >= BridgeEnd)
                    break;
            }

            WriteStatus = MiSegmentAcquirePage(Segment, Page, Proto, TRUE, &Frame);
            if (!NT_SUCCESS(WriteStatus))
            {
                Status = WriteStatus;
                break;
            }

            /* The page writer does not wait for FlushLock, and marks a page that it could not write as modified again */
            FileOffset = MiSoftValue(MiSegmentSettledOriginalPte(System, Frame, Proto)) << MI_SECTOR_SHIFT;
            if (Count != 0 && FileOffset != RunOffset + Count * PAGE_SIZE)
            {
                MiSegmentReleasePage(Segment, Proto, Frame);
                break;
            }
            if (!MiPfnClearModified(&System->Pfn, Frame) && Count == 0)
            {
                MiSegmentReleasePage(Segment, Proto, Frame);
                break;
            }

            if (Count == 0)
                RunOffset = FileOffset;
            Frames[Count++] = Frame;
            PageBytes = MiSegmentPageBytes(Segment, Page, FileOffset);
            Bytes += PageBytes;
            Page++;
            if (PageBytes != PAGE_SIZE)
                break;
        }

        if (Count == 0)
        {
            Page++;
            continue;
        }

        MI_MUTEX_RELEASE(&Segment->Lock);
        WriteStatus = MiSegmentWriteFrames(Segment, RunOffset, Bytes, Frames, Count);
        MiSegmentFileChanged(Segment, RunPage, RunPage + Count);
        MI_MUTEX_ACQUIRE(&Segment->Lock);
        for (i = 0; i < Count; i++)
        {
            if (!NT_SUCCESS(WriteStatus))
                MiPfnSetModified(&System->Pfn, Frames[i]);
            MiSegmentReleasePage(Segment, MiSegmentProto(Segment, RunPage + i), Frames[i]);
        }
        if (!NT_SUCCESS(WriteStatus))
            Status = WriteStatus;
    }

    MI_MUTEX_RELEASE(&Segment->Lock);
    MI_MUTEX_RELEASE(&Segment->FlushLock);
    return Status;
}

static
BOOLEAN
MiSegmentPurgeInternal(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG64 Length,
    _In_ BOOLEAN PreserveModified,
    _Out_ PBOOLEAN Preserved)
{
    BOOLEAN Complete = TRUE;
    ULONG64 First = MI_PAGE_ALIGN_UP(Offset) >> PAGE_SHIFT;
    ULONG64 Last;
    ULONG64 Page;

    *Preserved = FALSE;
    MI_MUTEX_ACQUIRE(&Segment->Lock);
    Segment->ReadGeneration++;

    Last = (Length == 0) ? MiSegmentPages(Segment) : ((Offset + Length) >> PAGE_SHIFT);
    if (Last > MiSegmentPages(Segment))
        Last = MiSegmentPages(Segment);
    MiSegmentFileChanged(Segment, Offset >> PAGE_SHIFT,
                         (Length == 0) ? ~0ULL : (MI_PAGE_ALIGN_UP(Offset + Length) >> PAGE_SHIFT));

    for (Page = First; Page < Last; Page++)
    {
        PMI_PTE Proto = MiSegmentProtoPresent(Segment, Page);
        MI_PTE Pte;
        MI_SOFT_KIND Kind;

        if (Proto == NULL)
        {
            Page = MiSegmentSkipAbsent(Segment, Page) - 1;
            continue;
        }

        Pte = MiArchPteRead(Proto);
        Kind = MiSoftKind(Pte);

        if (Kind == MiSoftResident)
        {
            Complete = FALSE;
            continue;
        }

        if (Kind == MiSoftTransition)
        {
            BOOLEAN Discard = TRUE;

            if (PreserveModified)
            {
                ULONG Frame = (ULONG)MiSoftValue(Pte);
                UCHAR Flags;
                KIRQL PfnIrql;

                PfnIrql = MiPfnLock(&Segment->System->Pfn, Frame);
                Flags = MI_PFN_FLAGS(&Segment->System->Pfn.Pfn[Frame]);
                MiPfnUnlock(&Segment->System->Pfn, Frame, PfnIrql);
                if ((Flags & (MI_PFN_FLAG_MODIFIED | MI_PFN_FLAG_IN_FLIGHT)) != 0)
                    Discard = FALSE;
            }

            if (Discard)
                MiSegmentDiscardPage(Segment, Proto);
            else
                *Preserved = TRUE;
        }
    }

    MI_MUTEX_RELEASE(&Segment->Lock);
    return Complete;
}

BOOLEAN
MiSegmentPurge(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG64 Length)
{
    BOOLEAN Preserved;

    return MiSegmentPurgeInternal(Segment, Offset, Length, FALSE, &Preserved);
}

BOOLEAN
MiSegmentPurgeUnmodified(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG64 Length)
{
    BOOLEAN Preserved;
    BOOLEAN Complete = MiSegmentPurgeInternal(Segment, Offset, Length, TRUE, &Preserved);

    return (BOOLEAN)(Complete && !Preserved);
}

BOOLEAN
MiSegmentPurgeTruncation(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG64 Length)
{
    BOOLEAN Preserved;

    return MiSegmentPurgeInternal(Segment, Offset, Length, TRUE, &Preserved);
}

static
VOID
MiSegmentZeroPresentPage(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page,
    _Inout_ PMI_PTE Proto,
    _In_ ULONG Kept)
{
    MI_SOFT_KIND Kind = MiSoftKind(MiArchPteRead(Proto));
    PUCHAR Mapping;
    ULONG Frame;

    MI_ASSERT(Kept < PAGE_SIZE);
    if ((Kind != MiSoftResident && Kind != MiSoftTransition) ||
        MiSegmentAcquirePage(Segment, Page, Proto, FALSE, &Frame) != STATUS_SUCCESS)
    {
        return;
    }

    Mapping = MiPfnMapFrame(&Segment->System->Pfn, Frame);
    RtlZeroMemory(Mapping + Kept, PAGE_SIZE - Kept);
    MiPfnUnmapFrame(&Segment->System->Pfn, Mapping);
    MiSegmentReleasePage(Segment, Proto, Frame);
}

VOID
MiSegmentZeroPageTail(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset)
{
    ULONG64 Page = Offset >> PAGE_SHIFT;
    ULONG Kept = (ULONG)(Offset & (PAGE_SIZE - 1));
    PMI_PTE Proto;

    MI_ASSERT(Segment->Kind == MiSegmentDataFile);
    if (Kept == 0)
        return;

    MI_MUTEX_ACQUIRE(&Segment->Lock);
    Proto = (Page < MiSegmentPages(Segment)) ? MiSegmentProtoPresent(Segment, Page) : NULL;
    if (Proto != NULL)
        MiSegmentZeroPresentPage(Segment, Page, Proto, Kept);
    MI_MUTEX_RELEASE(&Segment->Lock);
}

/* Never waits for a writer: it may be suspended, or need a lock of the file that the caller holds.
 * Tells whether another view still has pages behind the cut, if they were to be discarded. */
BOOLEAN
MiSegmentCut(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ BOOLEAN Discard)
{
    BOOLEAN Complete = TRUE;
    ULONG64 Page;

    MI_ASSERT(Segment->Kind == MiSegmentDataFile);
    MI_ASSERT((Offset & (PAGE_SIZE - 1)) == 0);

    MI_MUTEX_ACQUIRE(&Segment->Lock);
    Segment->ReadGeneration++;
    MiSegmentFileChanged(Segment, Offset >> PAGE_SHIFT, ~0ULL);

    for (Page = Offset >> PAGE_SHIFT; Page < MiSegmentPages(Segment); Page++)
    {
        PMI_PTE Proto = MiSegmentProtoPresent(Segment, Page);

        if (Proto == NULL)
        {
            Page = MiSegmentSkipAbsent(Segment, Page) - 1;
            continue;
        }

        if (Discard)
        {
            if (MiSoftKind(MiArchPteRead(Proto)) == MiSoftResident)
                Complete = FALSE;
            else if (MiSegmentDiscardPageEx(Segment, Proto, FALSE))
                continue;
        }
        MiSegmentZeroPresentPage(Segment, Page, Proto, 0);
    }
    MI_MUTEX_RELEASE(&Segment->Lock);
    return Complete;
}

BOOLEAN
MiSegmentIsResident(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG64 Length)
{
    BOOLEAN Resident = TRUE;
    ULONG64 Pages = MiSegmentPages(Segment);
    ULONG64 Last;
    ULONG64 Page;

    if (Length == 0)
        return TRUE;
    if (Offset + Length < Offset || Offset + Length > ~(ULONG64)(PAGE_SIZE - 1))
        return FALSE;

    Last = MI_PAGE_ALIGN_UP(Offset + Length) >> PAGE_SHIFT;
    if (Last > Pages)
    {
        Last = Pages;
        Resident = FALSE;
    }

    for (Page = Offset >> PAGE_SHIFT; Page < Last && Resident; Page++)
    {
        MI_SOFT_KIND Kind = MiSoftKind(MiSegmentProtoRead(Segment, Page));

        Resident = (BOOLEAN)(Kind == MiSoftResident || Kind == MiSoftTransition);
    }

    return Resident;
}

typedef struct _MI_SEGMENT_READ
{
    LIST_ENTRY Link;
    PMI_SEGMENT Segment;
    PMI_PTE Proto;
    MI_PTE Original;
    ULONG64 Generation;
    PVOID Mapping;
    ULONG Frame;
    ULONG Bytes;
} MI_SEGMENT_READ, *PMI_SEGMENT_READ;

#if DBG || defined(MM_HOST_TEST)
static
VOID
MiAssertPendingReads(
    _In_ PMI_SEGMENT Segment)
{
    PLIST_ENTRY Link;
    ULONG Count = 0;

    MI_ASSERT(Segment->PendingReadCount <= MI_MAX_FILE_IO_PAGES);
    MI_ASSERT((Segment->PendingReadCount == 0) == IsListEmpty(&Segment->PendingReads));
    MI_ASSERT(Segment->PendingReads.Flink->Blink == &Segment->PendingReads);
    MI_ASSERT(Segment->PendingReads.Blink->Flink == &Segment->PendingReads);
    for (Link = Segment->PendingReads.Flink; Link != &Segment->PendingReads; Link = Link->Flink)
    {
        PMI_SEGMENT_READ Read = CONTAINING_RECORD(Link, MI_SEGMENT_READ, Link);
        PLIST_ENTRY OtherLink;

        Count++;
        MI_ASSERT(Count <= Segment->PendingReadCount);
        MI_ASSERT(Link->Flink->Blink == Link && Link->Blink->Flink == Link);
        MI_ASSERT(Read->Segment == Segment && Read->Proto != NULL && Read->Mapping != NULL);
        MI_ASSERT(MiSoftKind(Read->Original) == MiSoftSubsection);
        MI_ASSERT(MiPfnTracked(&Segment->System->Pfn, Read->Frame) && Read->Bytes <= PAGE_SIZE);
        for (OtherLink = Segment->PendingReads.Flink; OtherLink != Link; OtherLink = OtherLink->Flink)
        {
            PMI_SEGMENT_READ Other = CONTAINING_RECORD(OtherLink, MI_SEGMENT_READ, Link);

            MI_ASSERT(Other->Frame != Read->Frame);
            MI_ASSERT(Other->Proto != Read->Proto || Other->Generation != Read->Generation);
        }
    }
    MI_ASSERT(Count == Segment->PendingReadCount);
}
#else
#define MiAssertPendingReads(Segment) ((VOID)0)
#endif

VOID
MiSegmentDrainReads(
    _Inout_ PMI_SEGMENT Segment,
    _Inout_ PMI_ASYNC_DRAIN Drain)
{
    BOOLEAN Pending;

    MI_ASSERT(Drain->Complete != NULL);
    MI_MUTEX_ACQUIRE(&Segment->Lock);
    MiAssertPendingReads(Segment);
    MI_ASSERT(Segment->PendingReadCount != 0 || IsListEmpty(&Segment->ReadDrains));
    Pending = (BOOLEAN)(Segment->PendingReadCount != 0);
    if (Pending)
        InsertTailList(&Segment->ReadDrains, &Drain->Link);
    MI_MUTEX_RELEASE(&Segment->Lock);
    if (!Pending)
        Drain->Complete(Drain->Context);
}

static
VOID
MiSegmentReadComplete(
    _In_opt_ PVOID Context,
    _In_ NTSTATUS Status)
{
    PMI_SEGMENT_READ Read = Context;
    PMI_SEGMENT Segment = Read->Segment;
    PMI_SYSTEM System = Segment->System;
    PMI_SEGMENT Victim;
    LIST_ENTRY Drains;

    InitializeListHead(&Drains);

    if (NT_SUCCESS(Status) && Read->Bytes < PAGE_SIZE)
        RtlZeroMemory((PUCHAR)Read->Mapping + Read->Bytes, PAGE_SIZE - Read->Bytes);
    MiArchUnmapFrame(Read->Mapping);

    MI_MUTEX_ACQUIRE(&Segment->Lock);
    MiAssertPendingReads(Segment);
    MI_ASSERT(Segment->PendingReadCount != 0);
    MI_ASSERT(Read->Link.Flink->Blink == &Read->Link && Read->Link.Blink->Flink == &Read->Link);
    RemoveEntryList(&Read->Link);
    Segment->PendingReadCount--;
    MiAssertPendingReads(Segment);
    if (NT_SUCCESS(Status) && Segment->ReadGeneration == Read->Generation &&
        MiArchPteRead(Read->Proto) == Read->Original)
    {
        MiPfnInitializePage(&System->Pfn, Read->Frame, (ULONG64)(ULONG_PTR)Read->Proto, 0,
                             Read->Original, MI_PFN_FLAG_PROTOTYPE);
        MiArchPteWrite(Read->Proto, MiSoftMake(MiSoftResident, MiSoftProtection(Read->Original), Read->Frame));
        MiSegmentReleasePage(Segment, Read->Proto, Read->Frame);
        MI_ATOMIC_ADD64(&Segment->PagesRead, 1);
        MI_COUNT_EVENT(MmPageReadCount, 1);
        MI_COUNT_EVENT(MmPageReadIoCount, 1);
    }
    else
    {
        MiPfnShareDecrement(&System->Pfn, Read->Frame, TRUE);
    }
    if (Segment->PendingReadCount == 0)
    {
        while (!IsListEmpty(&Segment->ReadDrains))
        {
            PLIST_ENTRY Entry = Segment->ReadDrains.Flink;

            RemoveEntryList(Entry);
            InsertTailList(&Drains, Entry);
        }
    }
    MiSegmentRelease(Segment, FALSE, FALSE, &Victim);
    MI_MUTEX_RELEASE(&Segment->Lock);
    MI_FREE(Read);
    if (Victim != NULL)
        MiSegmentDelete(Victim, TRUE);
    while (!IsListEmpty(&Drains))
    {
        PMI_ASYNC_DRAIN Drain = CONTAINING_RECORD(Drains.Flink, MI_ASYNC_DRAIN, Link);

        RemoveEntryList(&Drain->Link);
        Drain->Complete(Drain->Context);
    }
}

NTSTATUS
MiSegmentPrefetch(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG64 Length)
{
    ULONG64 Page;
    ULONG64 Last;

    if (Length == 0)
        return STATUS_SUCCESS;
    if (Offset + Length < Offset || Offset + Length > ~(ULONG64)(PAGE_SIZE - 1))
        return STATUS_INVALID_PARAMETER;
    if (Segment->Kind != MiSegmentDataFile || Segment->FileOps.ReadAsync == NULL)
        return STATUS_NOT_SUPPORTED;

    Last = MI_PAGE_ALIGN_UP(Offset + Length) >> PAGE_SHIFT;
    for (Page = Offset >> PAGE_SHIFT; Page < Last; Page++)
    {
        PMI_SEGMENT_READ Read;
        PMI_PTE Proto;
        MI_PTE Original;
        PLIST_ENTRY Link;
        BOOLEAN Pending = FALSE;
        NTSTATUS Status;
        ULONG64 FileOffset;

        if (!MI_MUTEX_TRY_ACQUIRE(&Segment->Lock))
            return STATUS_CANT_WAIT;
        MiAssertPendingReads(Segment);
        MI_ASSERT(Segment->PendingReadCount != 0 || IsListEmpty(&Segment->ReadDrains));
        if (Page >= MiSegmentPages(Segment))
        {
            MI_MUTEX_RELEASE(&Segment->Lock);
            return STATUS_INVALID_PARAMETER;
        }
        Proto = MiSegmentProtoEnsure(Segment, Page);
        if (Proto == NULL)
        {
            MI_MUTEX_RELEASE(&Segment->Lock);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        Original = MiArchPteRead(Proto);
        for (Link = Segment->PendingReads.Flink; Link != &Segment->PendingReads; Link = Link->Flink)
        {
            Read = CONTAINING_RECORD(Link, MI_SEGMENT_READ, Link);
            if (Read->Proto == Proto && Read->Generation == Segment->ReadGeneration)
            {
                Pending = TRUE;
                break;
            }
        }
        if (Pending || MiSoftKind(Original) != MiSoftSubsection)
        {
            MI_MUTEX_RELEASE(&Segment->Lock);
            continue;
        }
        if (Segment->PendingReadCount >= MI_MAX_FILE_IO_PAGES)
        {
            MI_MUTEX_RELEASE(&Segment->Lock);
            return STATUS_CANT_WAIT;
        }
        Read = MI_ALLOCATE(sizeof(*Read));
        if (Read == NULL)
        {
            MI_MUTEX_RELEASE(&Segment->Lock);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        Read->Frame = MiPfnAllocatePage(&Segment->System->Pfn, 0);
        if (Read->Frame == MI_FRAME_INVALID)
        {
            MI_FREE(Read);
            MI_MUTEX_RELEASE(&Segment->Lock);
            return STATUS_NO_MEMORY;
        }
        FileOffset = MiSoftValue(Original) << MI_SECTOR_SHIFT;
        Read->Segment = Segment;
        Read->Proto = Proto;
        Read->Original = Original;
        Read->Generation = Segment->ReadGeneration;
        Read->Mapping = MiArchMapFrame(Read->Frame);
        Read->Bytes = MiSegmentReadBytes(Segment, Page, FileOffset);
        MI_ASSERT(Read->Bytes <= PAGE_SIZE);
        MiSegmentReference(Segment);
        InsertTailList(&Segment->PendingReads, &Read->Link);
        Segment->PendingReadCount++;
        MiAssertPendingReads(Segment);
        MI_MUTEX_RELEASE(&Segment->Lock);

        Status = Segment->FileOps.ReadAsync(Segment->FileContext, FileOffset, Read->Frame, Read->Mapping,
                                             MiSegmentReadComplete, Read);
        if (!NT_SUCCESS(Status))
        {
            MiSegmentReadComplete(Read, Status);
            return Status;
        }
    }
    return STATUS_SUCCESS;
}

NTSTATUS
MiSegmentMakeResident(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG64 Length)
{
    return MiSegmentMakeResidentBeyond(Segment, Offset, Length, ~0ULL);
}

/* Segment->Lock is held. Only complete, contiguous file pages participate.
 * A failed speculative read must not make the demanded page fail: leave all
 * prototypes untouched and let the caller retry that page on its own.
 * The lock of a data file is free during the read: 0 can also mean that another thread brought the page in. */
static
ULONG
MiSegmentReadClusterEx(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page,
    _In_ ULONG64 Last,
    _In_ ULONG64 ValidDataLength,
    _In_ ULONG MaxPages,
    _Out_writes_(MaxPages) PULONG Frames,
    _Out_writes_(MaxPages) PMI_PTE Originals)
{
    UCHAR Before[MI_FIXUP_EDGE_BYTES], After[MI_FIXUP_EDGE_BYTES];
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Count = 0, i;
    ULONG64 Offset;

    MI_ASSERT(MaxPages >= MI_MAX_FILE_IO_PAGES && MaxPages <= MI_MAX_FILE_PREFETCH_PAGES);
    if (Segment->FileOps.ReadPages == NULL)
        return 0;
    Originals[0] = MiSegmentProtoRead(Segment, Page);
    if (MiSoftKind(Originals[0]) != MiSoftSubsection)
        return 0;
    Offset = MiSoftValue(Originals[0]) << MI_SECTOR_SHIFT;
    /* The image header uses the single-page normalization callback. */
    if (Segment->Kind == MiSegmentImage && Offset == 0)
        return 0;

    while (Count < MaxPages && Page + Count < Last)
    {
        PMI_PTE Slot = MiSegmentProtoEnsure(Segment, Page + Count);
        MI_PTE Pte;
        ULONG64 FileOffset = Offset + Count * PAGE_SIZE;
        ULONG Frame;

        if (Slot == NULL)
            break;
        Pte = MiArchPteRead(Slot);
        if (MiSoftKind(Pte) != MiSoftSubsection ||
            (MiSoftValue(Pte) << MI_SECTOR_SHIFT) != FileOffset ||
            MiSegmentPageBytes(Segment, Page + Count, FileOffset) != PAGE_SIZE ||
            FileOffset >= ValidDataLength || ValidDataLength - FileOffset < PAGE_SIZE ||
            MiSegmentIsCached(Segment, FileOffset, PAGE_SIZE))
            break;

        Frame = MiPfnAllocatePage(&Segment->System->Pfn, 0);
        if (Frame == MI_FRAME_INVALID)
            break;
        Frames[Count] = Frame;
        Originals[Count++] = Pte;
    }

    if (Count > 1)
    {
        ULONG Transferred = 0;

        if (Segment->Fixups != NULL)
            Status = MiSegmentReadFixupEdges(Segment, Page, Count, Frames[0], Before, After);
        if (NT_SUCCESS(Status))
        {
            MI_FILE_READ Read;

            if (Segment->Kind == MiSegmentDataFile)
                MiSegmentBeginFileRead(Segment, &Read, Page, Count);
            Status = Segment->FileOps.ReadPages(Segment->FileContext, Offset, Frames, Count, &Transferred);
            if (Segment->Kind == MiSegmentDataFile && !MiSegmentEndFileRead(Segment, &Read))
                Status = STATUS_RETRY;
        }
        if (NT_SUCCESS(Status))
        {
            MI_ASSERT(Transferred <= Count * PAGE_SIZE);
            for (i = Transferred / PAGE_SIZE; i < Count; i++)
            {
                ULONG Valid = (Transferred > i * PAGE_SIZE) ? Transferred - i * PAGE_SIZE : 0;
                PVOID Mapping = MiArchMapFrame(Frames[i]);

                MI_ASSERT(Valid < PAGE_SIZE);
                RtlZeroMemory((PUCHAR)Mapping + Valid, PAGE_SIZE - Valid);
                MiArchUnmapFrame(Mapping);
            }
            if (Segment->Fixups != NULL)
                MiSegmentFixFrames(Segment, Page, Frames, Count, Before, After);
        }
        if (NT_SUCCESS(Status))
        {
            for (i = 0; i < Count; i++)
            {
                PMI_PTE Proto = MiSegmentProto(Segment, Page + i);

                if (MiArchPteRead(Proto) != Originals[i])
                {
                    MI_ASSERT(Segment->Kind == MiSegmentDataFile);
                    MiPfnShareDecrement(&Segment->System->Pfn, Frames[i], TRUE);
                    continue;
                }
                MiPfnInitializePage(&Segment->System->Pfn, Frames[i], (ULONG64)(ULONG_PTR)Proto,
                                    0, Originals[i], MI_PFN_FLAG_PROTOTYPE);
                MiArchPteWrite(Proto, MiSoftMake(MiSoftResident, MiSoftProtection(Originals[i]), Frames[i]));
                MiSegmentReleasePage(Segment, Proto, Frames[i]);
            }
            MI_ATOMIC_ADD64(&Segment->PagesRead, Count);
            MI_COUNT_EVENT(MmPageReadCount, Count);
            MI_COUNT_EVENT(MmPageReadIoCount, 1);
            return Count;
        }
    }

    for (i = 0; i < Count; i++)
        MiPfnShareDecrement(&Segment->System->Pfn, Frames[i], TRUE);
    return 0;
}

static
ULONG
MiSegmentReadCluster(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page,
    _In_ ULONG64 Last,
    _In_ ULONG64 ValidDataLength)
{
    ULONG Frames[MI_MAX_FILE_IO_PAGES];
    MI_PTE Originals[MI_MAX_FILE_IO_PAGES];

    return MiSegmentReadClusterEx(Segment, Page, Last, ValidDataLength, MI_MAX_FILE_IO_PAGES, Frames, Originals);
}

NTSTATUS
MiSegmentFaultInEx(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page,
    _In_ ULONG ReadAhead,
    _Out_opt_ PBOOLEAN InPage,
    _Inout_opt_ PMI_FAULT_TRACE Trace)
{
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Read = FALSE;
    ULONG Frame;

    MiSegmentLockForRead(Segment);
    if (Page >= MiSegmentPages(Segment))
    {
        Status = STATUS_ACCESS_VIOLATION;
    }
    else if (MiSegmentProtoEnsure(Segment, Page) == NULL)
    {
        Status = STATUS_NO_MEMORY;
    }
    else
    {
        PMI_PTE Proto = MiSegmentProto(Segment, Page);
        ULONG64 Last = MiSegmentPages(Segment);
        MI_PTE Original;
        MI_SOFT_KIND Kind;

        if (Last - Page > (ULONG64)ReadAhead + 1)
            Last = Page + ReadAhead + 1;
        do
        {
            ULONG Pages;

            Original = MiArchPteRead(Proto);
            Kind = MiSoftKind(Original);
            if (Kind == MiSoftResident || Kind == MiSoftTransition)
            {
                Status = STATUS_SUCCESS;
                break;
            }
            Pages = MiSegmentReadCluster(Segment, Page, Last, ~0ULL);
            if (Pages != 0)
            {
                Status = STATUS_SUCCESS;
                Read = TRUE;
            }
            else if (MiArchPteRead(Proto) != Original)
            {
                Status = STATUS_RETRY;
            }
            else
            {
                Status = MiSegmentMaterialize(Segment, Page, Proto, ~0ULL, ~0ULL, &Frame);
                if (NT_SUCCESS(Status))
                {
                    Read = (BOOLEAN)(Kind == MiSoftSubsection || Kind == MiSoftPageFile);
                    MiSegmentReleasePage(Segment, Proto, Frame);
                }
            }
            if (Trace && NT_SUCCESS(Status))
            {
                Trace->Kind = Kind;
                if (Read)
                {
                    MI_ASSERT(Kind == MiSoftSubsection || Kind == MiSoftPageFile);
                    Trace->Bytes = Pages ? Pages * PAGE_SIZE : PAGE_SIZE;
                    if (Kind == MiSoftSubsection)
                    {
                        Trace->Offset = MiSoftValue(Original) << MI_SECTOR_SHIFT;
                        Trace->File = MiKmSegmentFile(Segment);
                    }
                    else
                    {
                        Trace->Offset = MiSoftValue(Original) << PAGE_SHIFT;
                        Trace->File = MiKmPagingFile(MiSystemGetPageFile(Segment->System));
                    }
                }
            }
        } while (Status == STATUS_RETRY);
    }
    MiSegmentUnlockAfterRead(Segment);
    MI_ASSERT(NT_SUCCESS(Status) || !Read);
    if (InPage != NULL)
        *InPage = Read;
    return Status;
}

NTSTATUS
MiSegmentFaultIn(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Page,
    _In_ ULONG ReadAhead,
    _Out_opt_ PBOOLEAN InPage)
{
    return MiSegmentFaultInEx(Segment, Page, ReadAhead, InPage, NULL);
}

static
NTSTATUS
MiSegmentMakeResidentClustered(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG64 Length,
    _In_ ULONG64 ValidDataLength,
    _In_ ULONG MaxPages,
    _Inout_updates_(MaxPages) PULONG Frames,
    _Inout_updates_(MaxPages) PMI_PTE Originals)
{
    ULONG64 ZeroFrom = (ValidDataLength <= ~0ULL - PAGE_SIZE) ? MI_PAGE_ALIGN_UP(ValidDataLength) : ~0ULL;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG64 Last;
    ULONG64 Page;

    MiSegmentLockForRead(Segment);

    Last = MI_PAGE_ALIGN_UP(Offset + Length) >> PAGE_SHIFT;
    if (Last > MiSegmentPages(Segment))
        Last = MiSegmentPages(Segment);

    for (Page = Offset >> PAGE_SHIFT; Page < Last && NT_SUCCESS(Status);)
    {
        PMI_PTE Proto = MiSegmentProtoEnsure(Segment, Page);
        MI_PTE Pte;
        MI_SOFT_KIND Kind;
        ULONG Frame;
        ULONG Cluster;

        if (Proto == NULL)
        {
            Status = STATUS_NO_MEMORY;
            break;
        }

        Pte = MiArchPteRead(Proto);
        Kind = MiSoftKind(Pte);
        if (Kind == MiSoftResident || Kind == MiSoftTransition || Pte == 0)
        {
            Page++;
            continue;
        }

        Cluster = MiSegmentReadClusterEx(Segment, Page, Last, ValidDataLength, MaxPages, Frames, Originals);
        if (Cluster != 0)
        {
            Page += Cluster;
            continue;
        }
        if (MiArchPteRead(Proto) != Pte)
            continue;

        Status = MiSegmentMaterialize(Segment, Page, Proto, ZeroFrom, ~0ULL, &Frame);
        if (Status == STATUS_RETRY)
        {
            Status = STATUS_SUCCESS;
            continue;
        }
        if (NT_SUCCESS(Status))
            MiSegmentReleasePage(Segment, Proto, Frame);
        Page++;
    }

    MiSegmentUnlockAfterRead(Segment);
    return Status;
}

NTSTATUS
MiSegmentMakeResidentBeyond(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG64 Length,
    _In_ ULONG64 ValidDataLength)
{
    ULONG Frames[MI_MAX_FILE_IO_PAGES];
    MI_PTE Originals[MI_MAX_FILE_IO_PAGES];

    return MiSegmentMakeResidentClustered(Segment, Offset, Length, ValidDataLength, MI_MAX_FILE_IO_PAGES, Frames,
                                          Originals);
}

NTSTATUS
MiSegmentZeroAbsent(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG64 Length)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG64 Page = Offset >> PAGE_SHIFT;
    ULONG64 Last;

    MI_ASSERT(Segment->Kind == MiSegmentDataFile);
    MI_ASSERT(Offset + Length >= Offset);
    MI_MUTEX_ACQUIRE(&Segment->Lock);

    Last = MI_PAGE_ALIGN_UP(Offset + Length) >> PAGE_SHIFT;
    if (Last > MiSegmentPages(Segment))
        Last = MiSegmentPages(Segment);

    while (Page < Last && NT_SUCCESS(Status))
    {
        PMI_PTE Proto = MiSegmentProtoEnsure(Segment, Page);
        MI_SOFT_KIND Kind;
        ULONG Frame;

        if (Proto == NULL)
        {
            Status = STATUS_NO_MEMORY;
            break;
        }

        Kind = MiSoftKind(MiArchPteRead(Proto));
        if (Kind == MiSoftResident || Kind == MiSoftTransition)
        {
            Page++;
            continue;
        }

        Status = MiSegmentMaterialize(Segment, Page, Proto, Offset, Offset + Length, &Frame);
        if (Status == STATUS_RETRY)
        {
            Status = STATUS_SUCCESS;
            continue;
        }
        if (NT_SUCCESS(Status))
        {
            MiPfnSetModified(&Segment->System->Pfn, Frame);
            MiSegmentReleasePage(Segment, Proto, Frame);
        }
        Page++;
    }

    MI_MUTEX_RELEASE(&Segment->Lock);
    return Status;
}

static
NTSTATUS
MiSegmentPrefetchResident(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG64 Length)
{
    PULONG Frames = MI_ALLOCATE(MI_MAX_FILE_PREFETCH_PAGES * (sizeof(ULONG) + sizeof(MI_PTE)));
    NTSTATUS Status;

    if (Frames == NULL)
        return MiSegmentMakeResidentBeyond(Segment, Offset, Length, ~0ULL);

    Status = MiSegmentMakeResidentClustered(Segment, Offset, Length, ~0ULL, MI_MAX_FILE_PREFETCH_PAGES, Frames,
                                            (PMI_PTE)(Frames + MI_MAX_FILE_PREFETCH_PAGES));
    MI_FREE(Frames);
    return Status;
}

#define MI_PREFETCH_CHUNK (1ULL << 20)

static
PMI_VAD
MiPrefetchFirstVad(
    _In_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 Va,
    _In_ ULONG64 End)
{
    PMI_VAD_NODE Node = MiVadFindOverlap(&Space->VadRoot, Va >> PAGE_SHIFT, (End - 1) >> PAGE_SHIFT);

    while (Node != NULL && Node->StartingVpn > (Va >> PAGE_SHIFT))
    {
        PMI_VAD_NODE Lower = MiVadFindOverlap(&Space->VadRoot, Va >> PAGE_SHIFT, Node->StartingVpn - 1);

        if (Lower == NULL)
            break;
        MI_ASSERT(Lower->StartingVpn < Node->StartingVpn);
        Node = Lower;
    }

    return (Node != NULL) ? CONTAINING_RECORD(Node, MI_VAD, Node) : NULL;
}

NTSTATUS
MiPrefetchVirtualRange(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ ULONG64 Base,
    _In_ ULONG64 Size)
{
    ULONG64 Va;
    ULONG64 End;

    if (Size == 0 || Base > ~(ULONG64)0 - Size || Base + Size > ~(ULONG64)0 - (PAGE_SIZE - 1))
        return STATUS_INVALID_PARAMETER;

    Va = Base & ~((ULONG64)PAGE_SIZE - 1);
    End = MI_PAGE_ALIGN_UP(Base + Size);
    MI_ASSERT(Va < End);

    while (Va < End)
    {
        PMI_SEGMENT Segment = NULL;
        ULONG64 Offset = 0;
        ULONG64 Stop;
        PMI_VAD Vad;
        NTSTATUS Status;

        MI_RW_ACQUIRE_SHARED(&Space->Lock);
        Vad = MiPrefetchFirstVad(Space, Va, End);
        if (Vad == NULL)
        {
            MI_RW_RELEASE_SHARED(&Space->Lock);
            break;
        }

        if (MI_VAD_START(Vad) > Va)
            Va = MI_VAD_START(Vad);
        MI_ASSERT(MI_VAD_START(Vad) <= Va && Va < MI_VAD_END(Vad) && Va < End);
        Stop = (MI_VAD_END(Vad) < End) ? MI_VAD_END(Vad) : End;

        /* TODO: prefetch image and page-file-backed ranges, which are skipped here */
        if (Vad->Type == MiVadMapped && Vad->Segment != NULL && Vad->Segment->Kind == MiSegmentDataFile)
        {
            if (Stop - Va > MI_PREFETCH_CHUNK)
                Stop = Va + MI_PREFETCH_CHUNK;
            Segment = Vad->Segment;
            MiSegmentReference(Segment);
            Offset = (Vad->SegmentPageOffset << PAGE_SHIFT) + (Va - MI_VAD_START(Vad));
        }
        MI_RW_RELEASE_SHARED(&Space->Lock);

        if (Segment != NULL)
        {
            Status = MiSegmentPrefetchResident(Segment, Offset, Stop - Va);
            MiSegmentDereference(Segment);
            if (!NT_SUCCESS(Status))
                return Status;
        }

        MI_ASSERT(Stop > Va);
        Va = Stop;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
MiSegmentMarkDirty(
    _Inout_ PMI_SEGMENT Segment,
    _In_ ULONG64 Offset,
    _In_ ULONG64 Length)
{
    PMI_SYSTEM System = Segment->System;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG64 Last;
    ULONG64 Page;

    MI_MUTEX_ACQUIRE(&Segment->Lock);

    Last = MI_PAGE_ALIGN_UP(Offset + Length) >> PAGE_SHIFT;
    if (Last > MiSegmentPages(Segment))
        Last = MiSegmentPages(Segment);

    for (Page = Offset >> PAGE_SHIFT; Page < Last && NT_SUCCESS(Status);)
    {
        PMI_PTE Slots[MI_MAX_FILE_IO_PAGES];
        ULONG Count = (Last - Page > MI_MAX_FILE_IO_PAGES) ? MI_MAX_FILE_IO_PAGES : (ULONG)(Last - Page);
        ULONG Done;
        ULONG i;

        for (i = 0; i < Count; i++)
        {
            Slots[i] = MiSegmentProtoEnsure(Segment, Page + i);
            if (Slots[i] == NULL)
            {
                Status = STATUS_NO_MEMORY;
                Count = i;
                break;
            }
        }
        if (Count == 0)
            break;
        Done = MiPfnMarkMappedPagesModified(&System->Pfn, Slots, Count);
        for (i = 0; i < Count; i++)
        {
            ULONG Frame;

            if ((Done & (1UL << i)) != 0 || MiArchPteRead(Slots[i]) == 0)
                continue;
            Status = MiSegmentAcquirePage(Segment, Page + i, Slots[i], TRUE, &Frame);
            if (!NT_SUCCESS(Status))
                break;
            MiPfnSetModified(&System->Pfn, Frame);
            MiSegmentReleasePage(Segment, Slots[i], Frame);
        }
        Page += Count;
    }

    MI_MUTEX_RELEASE(&Segment->Lock);
    return Status;
}

NTSTATUS
MiWritePrototypePage(
    _Inout_ PMI_SYSTEM System,
    _In_ ULONG Frame)
{
    PMI_PFN Entry = &System->Pfn.Pfn[Frame];
    NTSTATUS Status = STATUS_UNEXPECTED_IO_ERROR;
    PMI_SEGMENT Segment;
    ULONG64 Page;

    Segment = MiSegmentFromPrototype(System, Entry->PteAddress, &Page);
    if (Segment != NULL)
    {
        PVOID ModWriteToken = NULL;
        KIRQL OldIrql;

        /* A busy file keeps the page modified for a later pass. */
        if (Segment->FileOps.AcquireForModWrite != NULL)
        {
            ULONG64 EndingOffset = (MiSoftValue(Entry->OriginalPte) << MI_SECTOR_SHIFT) + PAGE_SIZE;

            Status = Segment->FileOps.AcquireForModWrite(Segment->FileContext, EndingOffset, &ModWriteToken);
        }
        else
        {
            Status = STATUS_SUCCESS;
        }

        if (NT_SUCCESS(Status))
        {
            if (MI_MUTEX_TRY_ACQUIRE(&Segment->FlushLock))
            {
                Status = MiSegmentWritePage(Segment, Page, Frame, Entry->OriginalPte);
                MiSegmentFileChanged(Segment, Page, Page + 1);
                MiPfnWriteComplete(&System->Pfn, Frame, Entry->OriginalPte, (BOOLEAN)NT_SUCCESS(Status));
                MI_MUTEX_RELEASE(&Segment->FlushLock);
            }
            else
            {
                Status = STATUS_CANT_WAIT;
                MiPfnWriteComplete(&System->Pfn, Frame, Entry->OriginalPte, FALSE);
            }

            if (Segment->FileOps.ReleaseForModWrite != NULL)
                Segment->FileOps.ReleaseForModWrite(Segment->FileContext, ModWriteToken);
        }
        else
        {
            MiPfnWriteComplete(&System->Pfn, Frame, Entry->OriginalPte, FALSE);
        }

        MI_SPIN_ACQUIRE(&System->SegmentListLock, &OldIrql);
        Segment->ActiveWriters--;
        MI_SPIN_RELEASE(&System->SegmentListLock, OldIrql);
        return Status;
    }

    MiPfnWriteComplete(&System->Pfn, Frame, Entry->OriginalPte, FALSE);
    return Status;
}

VOID
MiImageWindowInitialize(
    _Out_ PMI_IMAGE_WINDOW Window,
    _In_ ULONG64 Lowest,
    _In_ ULONG64 Highest)
{
    MI_MUTEX_INIT(&Window->Lock);
    Window->Lowest = Lowest;
    Window->Highest = Highest;
    Window->SlotCount = (Highest >= Lowest) ? (Highest - Lowest + 1) / MI_ALLOCATION_GRANULARITY : 0;
    Window->Bits = NULL;
}

VOID
MiImageWindowUninitialize(
    _Inout_ PMI_IMAGE_WINDOW Window)
{
    if (Window->Bits != NULL)
        MI_FREE(Window->Bits);
    Window->Bits = NULL;
}

static
BOOLEAN
MiImageWindowFindRun(
    _In_ PMI_IMAGE_WINDOW Window,
    _In_ ULONG64 Start,
    _In_ ULONG64 End,
    _In_ ULONG64 Needed,
    _Out_ PULONG64 Index)
{
    ULONG64 Slot = Start;
    ULONG64 Run = 0;

    while (Slot < End)
    {
        if (Run == 0 && (Slot & 63) == 0 && Window->Bits[Slot / 64] == ~0ULL)
        {
            Slot += 64;
            continue;
        }

        if (Window->Bits[Slot / 64] & (1ULL << (Slot & 63)))
        {
            Run = 0;
        }
        else if (++Run == Needed)
        {
            *Index = Slot + 1 - Needed;
            return TRUE;
        }
        Slot++;
    }

    return FALSE;
}

static
BOOLEAN
MiImageWindowFindRunDown(
    _In_ PMI_IMAGE_WINDOW Window,
    _In_ ULONG64 End,
    _In_ ULONG64 Needed,
    _Out_ PULONG64 Index)
{
    ULONG64 Slot = End;
    ULONG64 Run = 0;

    while (Slot > 0)
    {
        Slot--;
        if (Run == 0 && (Slot & 63) == 63 && Window->Bits[Slot / 64] == ~0ULL)
        {
            Slot -= 63;
            continue;
        }

        if (Window->Bits[Slot / 64] & (1ULL << (Slot & 63)))
        {
            Run = 0;
        }
        else if (++Run == Needed)
        {
            *Index = Slot;
            return TRUE;
        }
    }

    return FALSE;
}

static
BOOLEAN
MiImageWindowEnsureBits(
    _Inout_ PMI_IMAGE_WINDOW Window)
{
    ULONG64 Words = (Window->SlotCount + 63) / 64;

    if (Window->Bits != NULL)
        return TRUE;

    Window->Bits = MI_ALLOCATE((SIZE_T)(Words * sizeof(ULONG64)));
    if (Window->Bits == NULL)
        return FALSE;
    RtlZeroMemory(Window->Bits, (SIZE_T)(Words * sizeof(ULONG64)));
    if (Window->SlotCount & 63)
        Window->Bits[Words - 1] = ~0ULL << (Window->SlotCount & 63);
    return TRUE;
}

BOOLEAN
MiImageWindowReserve(
    _Inout_ PMI_IMAGE_WINDOW Window,
    _In_ ULONG64 Size,
    _In_ ULONG64 HintSlot,
    _Out_ PULONG64 Base)
{
    ULONG64 Needed = (Size + MI_ALLOCATION_GRANULARITY - 1) / MI_ALLOCATION_GRANULARITY;
    ULONG64 Index, Slot;
    BOOLEAN Found;

    if (Needed == 0 || Needed > Window->SlotCount || Window->SlotCount > MI_IMAGE_WINDOW_MAXIMUM_SLOTS)
        return FALSE;

    HintSlot %= Window->SlotCount;

    MI_MUTEX_ACQUIRE(&Window->Lock);

    if (!MiImageWindowEnsureBits(Window))
    {
        MI_MUTEX_RELEASE(&Window->Lock);
        return FALSE;
    }

    Found = MiImageWindowFindRun(Window, HintSlot, Window->SlotCount, Needed, &Index);
    if (!Found)
        Found = MiImageWindowFindRun(Window, 0,
                                     (HintSlot + Needed - 1 < Window->SlotCount) ? HintSlot + Needed - 1
                                                                                 : Window->SlotCount,
                                     Needed, &Index);

    if (Found)
    {
        for (Slot = Index; Slot < Index + Needed; Slot++)
            Window->Bits[Slot / 64] |= 1ULL << (Slot & 63);
        *Base = Window->Lowest + Index * MI_ALLOCATION_GRANULARITY;
    }

    MI_MUTEX_RELEASE(&Window->Lock);
    return Found;
}

BOOLEAN
MiImageWindowReserveTopDown(
    _Inout_ PMI_IMAGE_WINDOW Window,
    _In_ ULONG64 Size,
    _In_ ULONG64 TopSlot,
    _Out_ PULONG64 Base)
{
    ULONG64 Needed = (Size + MI_ALLOCATION_GRANULARITY - 1) / MI_ALLOCATION_GRANULARITY;
    ULONG64 Index, Slot;
    BOOLEAN Found = FALSE;

    if (Needed == 0 || Needed > Window->SlotCount || Window->SlotCount > MI_IMAGE_WINDOW_MAXIMUM_SLOTS)
        return FALSE;

    if (TopSlot > Window->SlotCount)
        TopSlot = Window->SlotCount;

    MI_MUTEX_ACQUIRE(&Window->Lock);

    if (MiImageWindowEnsureBits(Window))
    {
        Found = MiImageWindowFindRunDown(Window, TopSlot, Needed, &Index);
        if (!Found && TopSlot < Window->SlotCount)
            Found = MiImageWindowFindRunDown(Window, Window->SlotCount, Needed, &Index);

        if (Found)
        {
            for (Slot = Index; Slot < Index + Needed; Slot++)
                Window->Bits[Slot / 64] |= 1ULL << (Slot & 63);
            *Base = Window->Lowest + Index * MI_ALLOCATION_GRANULARITY;
        }
    }

    MI_MUTEX_RELEASE(&Window->Lock);
    return Found;
}

VOID
MiImageWindowRelease(
    _Inout_ PMI_IMAGE_WINDOW Window,
    _In_ ULONG64 Base,
    _In_ ULONG64 Size)
{
    ULONG64 Needed = (Size + MI_ALLOCATION_GRANULARITY - 1) / MI_ALLOCATION_GRANULARITY;
    ULONG64 First, Slot;

    if (Base < Window->Lowest)
        return;

    First = (Base - Window->Lowest) / MI_ALLOCATION_GRANULARITY;

    MI_MUTEX_ACQUIRE(&Window->Lock);
    if (Window->Bits != NULL && First < Window->SlotCount && Needed <= Window->SlotCount - First)
    {
        for (Slot = First; Slot < First + Needed; Slot++)
            Window->Bits[Slot / 64] &= ~(1ULL << (Slot & 63));
    }
    MI_MUTEX_RELEASE(&Window->Lock);
}
