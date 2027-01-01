/*
 * PROJECT:     ReactOS host-native tests
 * FILE:        submodules/host-tests/mmcc/cc/host/t_engine.c
 * PURPOSE:     Cache engine host-native regression tests
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "ccharness.h"

#define MB (1024 * 1024)

static
void
ReadCheck(PCC_MAP Map, ULONG64 Offset, ULONG Length, const UCHAR *Expected)
{
    PUCHAR Buffer = malloc(Length);
    MOVE_CONTEXT Move = { Buffer, Offset };
    ULONG64 Moved = 0;
    ULONG i;
    int Bad = 0;

    if (Buffer == NULL)
    {
        CHECK(Buffer != NULL);
        return;
    }

    CHECK(CcCopyRange(Map, Offset, Length, FALSE, MoveToBuffer, &Move, &Moved) == STATUS_SUCCESS);
    CHECK(Moved == Length);
    for (i = 0; i < Length; i++)
    {
        UCHAR Want = Expected ? Expected[i] : FilePattern(Offset + i);

        if (Buffer[i] != Want)
            Bad++;
    }
    CHECK(Bad == 0);
    free(Buffer);
}

void
TestViews(void)
{
    static CC_VIEW_RANGE Held[CC_MIN_VIEWS + 1];
    TEST_FILE File;
    CC_CACHE Cache;
    CC_MAP Map;
    CC_VIEW_RANGE Range;
    PCC_BCB Bcb;
    BOOLEAN Created;
    ULONG64 Oldest, Newest;
    ULONG64 Generation;
    LONG64 Writes;
    ULONG Flushed;
    ULONG Count;
    ULONG i;

    FileCreate(&File, 64 * MB);
    CHECK(CcCacheInitialize(&Cache, 1, 1000) == STATUS_SUCCESS);
    CHECK(Cache.ViewCount == CC_MIN_VIEWS);
    CcMapInitialize(&Map, &Cache, &File.Ops, &File, File.Size, File.Size, File.Size);

    CHECK(CcViewAcquire(&Map, 5 * MB + 123, 1000, &Range) == STATUS_SUCCESS);
    CHECK(Range.Length == 1000 && Range.FileOffset == 5 * MB + 123);
    CHECK(Range.Address == File.Pages + 5 * MB + 123);
    CHECK(CcViewMakeResident(&Map, &Range, FALSE) == STATUS_SUCCESS);
    CHECK(*(PUCHAR)Range.Address == FilePattern(5 * MB + 123));
    CcViewRelease(&Range);
    CHECK(Cache.ViewMisses == 1 && Cache.ViewHits == 0);

    CHECK(CcViewAcquire(&Map, 5 * MB, 600000, &Range) == STATUS_SUCCESS);
    CHECK(Range.Length == CC_VIEW_SIZE);
    CcViewRelease(&Range);
    CHECK(Cache.ViewHits == 1 && File.MappedViews == 1);

    CHECK(CcViewAcquire(&Map, File.Size, 1, &Range) == STATUS_END_OF_FILE);

    for (i = 0; i < 256; i++)
        ReadCheck(&Map, (ULONG64)i * CC_VIEW_SIZE + 17, 5000, NULL);
    CHECK(File.MappedViews == (LONG)Cache.ViewCount);
    CHECK(Cache.ViewReclaims >= 256 - CC_MIN_VIEWS);
    CHECK(CcCacheCheck(&Cache) == 0);

    for (i = 0; i < CC_MIN_VIEWS; i++)
        CHECK(CcViewAcquire(&Map, (ULONG64)i * CC_VIEW_SIZE, 1, &Held[i]) == STATUS_SUCCESS);
    CHECK(CcViewAcquire(&Map, (ULONG64)200 * CC_VIEW_SIZE, 1, &Held[CC_MIN_VIEWS]) == STATUS_INSUFFICIENT_RESOURCES);
    CHECK(CcBcbAcquire(&Map, 64, 32, TRUE, FALSE, &Bcb, &Created) == STATUS_SUCCESS && Created);
    CHECK(Bcb->View == Held[0].View);
    CHECK(CcBcbMakeResident(Bcb, FALSE) == STATUS_SUCCESS);
    CcBcbPin(Bcb);
    CHECK(CcBcbSetDirty(Bcb, 5) == STATUS_SUCCESS);
    CcBcbUnpin(Bcb);
    CcBcbDereference(Bcb);
    CHECK(!CcMapDetachViews(&Map, 0, (ULONG64)-1));
    CHECK(!CcMapUninitialize(&Map));
    CHECK(CcDirtyQuery(&Map, 0, PAGE_SIZE));
    CHECK(Map.DirtyPages == 1 && Cache.TotalDirtyPages == 1 && Map.OnDirtyList);
    CHECK(CcBcbDirtyLsns(&Map, &Oldest, &Newest, &Count) && Count == 1 && Oldest == 5 && Newest == 5);
    for (i = 0; i < CC_MIN_VIEWS; i++)
        CcViewRelease(&Held[i]);

    Map.ReclaimsInProgress = 1;
    CHECK(!CcMapUninitialize(&Map));
    Map.ReclaimsInProgress = 0;
    CHECK(CcDirtyQuery(&Map, 0, PAGE_SIZE));
    CHECK(Map.DirtyPages == 1 && Cache.TotalDirtyPages == 1 && Map.OnDirtyList);
    CHECK(CcBcbDirtyLsns(&Map, &Oldest, &Newest, &Count) && Count == 1 && Oldest == 5 && Newest == 5);

    Writes = File.DiskWrites;
    Generation = CcBcbBeginFlush(&Map);
    CHECK(CcDirtyFlush(&Map, 0, (ULONG64)-1, ~0u, &Flushed) == STATUS_SUCCESS);
    CHECK(Flushed == 1 && File.DiskWrites == Writes + 1 && Map.DirtyPages == 0 && Cache.TotalDirtyPages == 0);
    CHECK(!CcBcbCompleteFlush(&Map, 0, (ULONG64)-1, Generation));
    CHECK(IsListEmpty(&Map.BcbList) && !CcBcbDirtyLsns(&Map, &Oldest, &Newest, &Count) && Count == 0);

    CHECK(CcCacheTrim(&Cache, 10) == 10);
    CHECK(File.MappedViews == (LONG)Cache.ViewCount - 10);
    CHECK(CcMapDetachViews(&Map, 0, 4 * CC_VIEW_SIZE));
    CHECK(CcMapUninitialize(&Map));
    CHECK(File.MappedViews == 0);
    CHECK(CcCacheCheck(&Cache) == 0);
    CHECK(File.Errors == 0);

    CcCacheUninitialize(&Cache);
    FileDestroy(&File);
}

void
TestViewAddressLimit(void)
{
    TEST_FILE File;
    CC_CACHE Cache;
    CC_MAP Map;
    ULONG i;

    FileCreate(&File, 64 * MB);
    File.MapLimit = 8;
    CHECK(CcCacheInitialize(&Cache, 1, 1000) == STATUS_SUCCESS);
    CHECK(Cache.ViewCount > (ULONG)File.MapLimit);
    CcMapInitialize(&Map, &Cache, &File.Ops, &File, File.Size, File.Size, File.Size);

    for (i = 0; i < 32; i++)
        ReadCheck(&Map, (ULONG64)i * CC_VIEW_SIZE + 17, 5000, NULL);
    CHECK(File.MapFailures > 0);
    CHECK(File.MappedViews <= File.MapLimit);
    CHECK(CcCacheCheck(&Cache) == 0);

    for (i = 0; i < 32; i++)
        ReadCheck(&Map, (ULONG64)(31 - i) * CC_VIEW_SIZE + 4093, 9000, NULL);
    CHECK(File.MappedViews <= File.MapLimit);
    CHECK(CcCacheCheck(&Cache) == 0);

    CHECK(CcMapDetachViews(&Map, 0, (ULONG64)-1));
    CHECK(CcMapUninitialize(&Map));
    CHECK(File.MappedViews == 0);
    CHECK(File.Errors == 0);

    CcCacheUninitialize(&Cache);
    FileDestroy(&File);
}

static
void
TestDirtyMarkAllocationFailure(void)
{
    ULONG64 Boundary = (ULONG64)CC_LEAF_SLOTS << CC_VIEW_SHIFT;
    ULONG64 First = Boundary - PAGE_SIZE;
    TEST_FILE File;
    CC_CACHE Cache;
    CC_MAP Map;
    CC_VIEW_RANGE Range;
    PCC_BCB Bcb;
    BOOLEAN Created;
    ULONG64 Oldest, Newest;
    ULONG DirtyBcbs;
    ULONG64 Generation;
    ULONG Flushed;

    FileCreate(&File, 2 * Boundary);
    CHECK(CcCacheInitialize(&Cache, 64, 10000) == STATUS_SUCCESS);
    CHECK(File.Ops.MakeResident(&File, First, 2 * PAGE_SIZE, File.Size) == STATUS_SUCCESS);

    CcMapInitialize(&Map, &Cache, &File.Ops, &File, File.Size, File.Size, File.Size);
    CHECK(CcViewAcquire(&Map, First, PAGE_SIZE, &Range) == STATUS_SUCCESS);
    CcHostFailAllocationSize = sizeof(CC_LEAF);
    CHECK(CcDirtyMark(&Map, First, 2 * PAGE_SIZE) == STATUS_INSUFFICIENT_RESOURCES);
    CHECK(CcHostFailAllocationSize == 0);
    CHECK(Map.DirtyPages == 0 && Cache.TotalDirtyPages == 0 && !Map.OnDirtyList);
    CHECK(!CcDirtyQuery(&Map, 0, (ULONG64)-1));
    CHECK(!File.Dirty[First >> PAGE_SHIFT] && !File.Dirty[Boundary >> PAGE_SHIFT]);

    CHECK(CcDirtyMark(&Map, First, 2 * PAGE_SIZE) == STATUS_SUCCESS);
    CHECK(Map.DirtyPages == 2 && File.Dirty[First >> PAGE_SHIFT] && File.Dirty[Boundary >> PAGE_SHIFT]);
    CHECK(CcDirtyFlush(&Map, 0, (ULONG64)-1, ~0u, &Flushed) == STATUS_SUCCESS);
    CHECK(Flushed == 2 && Map.DirtyPages == 0 && File.DiskWrites == 2);
    CcViewRelease(&Range);
    CHECK(CcMapUninitialize(&Map));

    CcMapInitialize(&Map, &Cache, &File.Ops, &File, File.Size, File.Size, File.Size);
    CHECK(CcBcbAcquire(&Map, First, 2 * PAGE_SIZE, TRUE, FALSE, &Bcb, &Created) == STATUS_SUCCESS && Created);
    CHECK(Bcb->OwnBase != NULL && Bcb->View == NULL && Map.LeafCount == 0);
    CcHostFailAllocationSize = sizeof(CC_LEAF);
    CHECK(CcBcbSetDirty(Bcb, 7) == STATUS_INSUFFICIENT_RESOURCES);
    CHECK(CcHostFailAllocationSize == 0);
    CHECK(Bcb->Dirty && Bcb->OldestLsn == 7 && Bcb->NewestLsn == 7);
    CHECK(CcBcbDirtyLsns(&Map, &Oldest, &Newest, &DirtyBcbs) && DirtyBcbs == 1 && Oldest == 7 && Newest == 7);
    CHECK(Map.DirtyPages == 0 && Cache.TotalDirtyPages == 0 && !Map.OnDirtyList);
    CHECK(!File.Dirty[First >> PAGE_SHIFT] && !File.Dirty[Boundary >> PAGE_SHIFT]);

    CHECK(CcBcbSetDirty(Bcb, 7) == STATUS_SUCCESS);
    CHECK(Bcb->Dirty && Bcb->OldestLsn == 7 && Bcb->NewestLsn == 7 && Map.DirtyPages == 2);
    CcBcbDereference(Bcb);
    Generation = CcBcbBeginFlush(&Map);
    CHECK(CcDirtyFlush(&Map, 0, (ULONG64)-1, ~0u, &Flushed) == STATUS_SUCCESS);
    CHECK(Flushed == 2 && File.DiskWrites == 4);
    CHECK(!CcBcbCompleteFlush(&Map, 0, (ULONG64)-1, Generation));
    CHECK(IsListEmpty(&Map.BcbList) && Map.DirtyPages == 0 && Cache.TotalDirtyPages == 0);
    CHECK(CcMapUninitialize(&Map));

    CHECK(File.MappedViews == 0 && File.Errors == 0);
    CcCacheUninitialize(&Cache);
    FileDestroy(&File);
}

void
TestDirty(void)
{
    TEST_FILE File;
    CC_CACHE Cache;
    CC_MAP Map;
    CC_MAP Other;
    PUCHAR Data = malloc(3 * MB);
    MOVE_CONTEXT Move = { Data, MB - 100 };
    ULONG Flushed;
    ULONG i;

    if (Data == NULL)
    {
        CHECK(Data != NULL);
        return;
    }

    for (i = 0; i < 3 * MB; i++)
        Data[i] = (UCHAR)(i * 7 + 1);

    FileCreate(&File, 16 * MB);
    CHECK(CcCacheInitialize(&Cache, 128, 600) == STATUS_SUCCESS);
    CcMapInitialize(&Map, &Cache, &File.Ops, &File, File.Size, File.Size, File.Size);
    CcMapInitialize(&Other, &Cache, &File.Ops, &File, File.Size, File.Size, File.Size);

    Cache.TotalDirtyPages = (LONG64)MAXULONG + 1;
    CHECK(CcDirtyLazyTarget(&Cache) == MAXULONG);
    Cache.TotalDirtyPages = 0;
    CHECK(CcDirtyLazyTarget(&Cache) == 0);
    CHECK(CcDirtyNextMap(&Cache) == NULL);
    CHECK(CcCopyRange(&Map, MB - 100, 2 * MB, TRUE, MoveFromBuffer, &Move, NULL) == STATUS_SUCCESS);
    CHECK(Map.DirtyPages == (LONG64)((((ULONG64)3 * MB - 101) >> PAGE_SHIFT) - (((ULONG64)MB - 100) >> PAGE_SHIFT) + 1));
    CHECK(Cache.TotalDirtyPages == Map.DirtyPages);
    CHECK(CcDirtyNextMap(&Cache) == &Map);
    CHECK(CcDirtyQuery(&Map, MB, 10) && !CcDirtyQuery(&Map, 8 * MB, MB));

    {
        LONG64 Before = Map.DirtyPages;

        CHECK(CcCopyRange(&Map, MB - 100, 2 * MB, TRUE, MoveFromBuffer, &Move, NULL) == STATUS_SUCCESS);
        CHECK(Map.DirtyPages == Before);
    }

    CHECK(memcmp(File.Pages + MB - 100, Data, 2 * MB) == 0);
    CHECK(File.Disk[MB] == FilePattern(MB));

    CHECK(!CcDirtyCanWrite(&Cache, &Map, (ULONG)(Cache.DirtyPageThreshold - Map.DirtyPages + 1) * PAGE_SIZE));
    CHECK(CcDirtyCanWrite(&Cache, &Map, PAGE_SIZE));
    Map.DirtyPageThreshold = Map.DirtyPages;
    CHECK(!CcDirtyCanWrite(&Cache, &Map, PAGE_SIZE));
    CHECK(CcDirtyCanWrite(&Cache, &Other, PAGE_SIZE));
    Map.DirtyPageThreshold = 0;
    CHECK(CcDirtyLazyTarget(&Cache) == (ULONG)Map.DirtyPages);

    {
        LONG64 Before = Map.DirtyPages;

        ULONG Part = (ULONG)(Before / 3);

        CHECK(CcDirtyFlush(&Map, 0, (ULONG64)-1, Part, &Flushed) == STATUS_SUCCESS);
        CHECK(Flushed == Part && Map.DirtyPages == Before - Part);

        File.FlushFailuresLeft = 1;
        Before = Map.DirtyPages;
        CHECK(CcDirtyFlush(&Map, 0, (ULONG64)-1, 1000000, &Flushed) == STATUS_UNEXPECTED_IO_ERROR);
        CHECK(Map.DirtyPages == Before - Flushed && Map.DirtyPages > 0);
        CHECK(CcDirtyFlush(&Map, 0, (ULONG64)-1, 1000000, &Flushed) == STATUS_SUCCESS);
    }

    CHECK(Map.DirtyPages == 0 && Cache.TotalDirtyPages == 0);
    CHECK(CcDirtyNextMap(&Cache) == NULL);
    CHECK(memcmp(File.Disk + MB - 100, Data, 2 * MB) == 0);
    CHECK(File.Disk[MB - 101] == FilePattern(MB - 101));

    {
        LONG64 Calls;

        Move.BaseOffset = 8 * MB;
        CHECK(CcCopyRange(&Map, 8 * MB, MB + CC_VIEW_SIZE, TRUE, MoveFromBuffer, &Move, NULL) == STATUS_SUCCESS);
        Calls = Cache.FlushCalls;
        CHECK(CcDirtyFlush(&Map, 0, (ULONG64)-1, ~0u, &Flushed) == STATUS_SUCCESS);
        CHECK(Flushed == (MB + CC_VIEW_SIZE) >> PAGE_SHIFT && Cache.FlushCalls == Calls + 2);
        CHECK(Map.DirtyPages == 0 && memcmp(File.Disk + 8 * MB, Data, MB + CC_VIEW_SIZE) == 0);

        CHECK(CcCopyRange(&Map, 8 * MB + CC_VIEW_SIZE - PAGE_SIZE, 2 * PAGE_SIZE, TRUE, MoveFromBuffer, &Move, NULL) ==
              STATUS_SUCCESS);
        CHECK(CcCopyRange(&Map, 8 * MB + 2 * CC_VIEW_SIZE + PAGE_SIZE, PAGE_SIZE, TRUE, MoveFromBuffer, &Move, NULL) ==
              STATUS_SUCCESS);
        Calls = Cache.FlushCalls;
        CHECK(CcDirtyFlush(&Map, 0, (ULONG64)-1, ~0u, &Flushed) == STATUS_SUCCESS);
        CHECK(Flushed == 3 && Cache.FlushCalls == Calls + 2 && Map.DirtyPages == 0);

        CHECK(CcCopyRange(&Map, 8 * MB, MB, TRUE, MoveFromBuffer, &Move, NULL) == STATUS_SUCCESS);
        File.FlushFailuresLeft = 1;
        CHECK(CcDirtyFlush(&Map, 0, (ULONG64)-1, ~0u, &Flushed) == STATUS_UNEXPECTED_IO_ERROR);
        CHECK(Flushed == 0 && Map.DirtyPages == (LONG64)(MB >> PAGE_SHIFT));
        CHECK(CcDirtyFlush(&Map, 0, (ULONG64)-1, ~0u, &Flushed) == STATUS_SUCCESS);
        CHECK(Flushed == (MB >> PAGE_SHIFT) && Map.DirtyPages == 0);
    }

    Move.BaseOffset = 4 * MB;
    CHECK(CcCopyRange(&Map, 4 * MB, MB, TRUE, MoveFromBuffer, &Move, NULL) == STATUS_SUCCESS);
    CcDirtyDiscard(&Map, 4 * MB + 10, (ULONG64)-1);
    CHECK(Map.DirtyPages == 1);
    CcDirtyDiscard(&Map, 4 * MB, (ULONG64)-1);
    CHECK(Map.DirtyPages == 0 && Cache.TotalDirtyPages == 0);

    CHECK(CcMapUninitialize(&Map) && CcMapUninitialize(&Other));
    CHECK(File.MappedViews == 0 && File.Errors == 0);
    CcCacheUninitialize(&Cache);
    FileDestroy(&File);
    free(Data);

    TestDirtyMarkAllocationFailure();
}

static
void
TestBcbKindOrder(void)
{
    TEST_FILE File;
    CC_CACHE Cache;
    CC_MAP Map;
    PCC_BCB Pinned[4], Mapped, Inner, Again;
    PLIST_ENTRY Entry;
    BOOLEAN Created, SeenPinned = FALSE;
    ULONG Index;

    FileCreate(&File, 8 * MB);
    CHECK(CcCacheInitialize(&Cache, 64, 10000) == STATUS_SUCCESS);
    CcMapInitialize(&Map, &Cache, &File.Ops, &File, File.Size, File.Size, File.Size);

    for (Index = 0; Index < 4; Index++)
    {
        CHECK(CcBcbAcquire(&Map, Index * PAGE_SIZE + 64, 32, TRUE, FALSE, &Pinned[Index], &Created) == STATUS_SUCCESS &&
              Created);
        CHECK(CcBcbMakeResident(Pinned[Index], FALSE) == STATUS_SUCCESS);
        CcBcbPin(Pinned[Index]);
        CHECK(CcBcbSetDirty(Pinned[Index], 0) == STATUS_SUCCESS);
        CcBcbUnpin(Pinned[Index]);
        CcBcbDereference(Pinned[Index]);
    }

    CHECK(CcBcbAcquire(&Map, 64, 32, FALSE, FALSE, &Mapped, &Created) == STATUS_SUCCESS && Created);
    CHECK(Mapped != Pinned[0] && !Mapped->Pinned && Map.BcbList.Flink == &Mapped->Link);
    CHECK(CcBcbAcquire(&Map, 80, 8, FALSE, FALSE, &Inner, &Created) == STATUS_SUCCESS && !Created && Inner == Mapped);
    CHECK(CcBcbAcquire(&Map, 3 * PAGE_SIZE + 64, 32, TRUE, TRUE, &Again, &Created) == STATUS_SUCCESS &&
          Again == Pinned[3]);

    for (Entry = Map.BcbList.Flink; Entry != &Map.BcbList; Entry = Entry->Flink)
    {
        PCC_BCB Bcb = CONTAINING_RECORD(Entry, CC_BCB, Link);

        CHECK(!SeenPinned || Bcb->Pinned);
        SeenPinned |= Bcb->Pinned;
    }

    CcBcbDereference(Again);
    CcBcbDereference(Inner);
    CcBcbDereference(Mapped);
    CHECK(CcDirtyFlush(&Map, 0, (ULONG64)-1, 100, NULL) == STATUS_SUCCESS);
    CHECK(!CcBcbCompleteFlush(&Map, 0, (ULONG64)-1, CcBcbBeginFlush(&Map)));
    CHECK(IsListEmpty(&Map.BcbList));

    CHECK(CcMapUninitialize(&Map));
    CHECK(File.MappedViews == 0 && File.Errors == 0);
    CcCacheUninitialize(&Cache);
    FileDestroy(&File);
}

static
PCC_BCB
PinDirty(PCC_MAP Map, ULONG64 FileOffset, ULONG Length, BOOLEAN ExpectCreated)
{
    PCC_BCB Bcb;
    BOOLEAN Created;

    CHECK(CcBcbAcquire(Map, FileOffset, Length, TRUE, FALSE, &Bcb, &Created) == STATUS_SUCCESS &&
          Created == ExpectCreated);
    CHECK(CcBcbMakeResident(Bcb, FALSE) == STATUS_SUCCESS);
    CcBcbPin(Bcb);
    CHECK(CcBcbSetDirty(Bcb, 0) == STATUS_SUCCESS);
    CcBcbUnpin(Bcb);
    CcBcbDereference(Bcb);
    return Bcb;
}

static
void
TestBcbPinnedExactRange(void)
{
    TEST_FILE File;
    CC_CACHE Cache;
    CC_MAP Map;
    PCC_BCB Many[512], Small, Large, Found;
    BOOLEAN Created;
    ULONG Index;

    FileCreate(&File, 8 * MB);
    CHECK(CcCacheInitialize(&Cache, 64, 10000) == STATUS_SUCCESS);
    CcMapInitialize(&Map, &Cache, &File.Ops, &File, File.Size, File.Size, File.Size);

    for (Index = 0; Index < 512; Index++)
        Many[Index] = PinDirty(&Map, Index * 64 + (Index % 3) * 8, 32 + (Index % 2) * 16, TRUE);
    for (Index = 512; Index > 0; Index--)
        CHECK(PinDirty(&Map, (Index - 1) * 64 + ((Index - 1) % 3) * 8, 32 + ((Index - 1) % 2) * 16, FALSE) ==
              Many[Index - 1]);

    Small = PinDirty(&Map, 0x40000, 64, TRUE);
    CHECK(PinDirty(&Map, 0x40000, 32, FALSE) == Small);
    Large = PinDirty(&Map, 0x40000, 128, TRUE);
    CHECK(Large != Small);
    CHECK(PinDirty(&Map, 0x40000, 64, FALSE) == Small);
    CHECK(PinDirty(&Map, 0x40000, 128, FALSE) == Large);
    CHECK(PinDirty(&Map, 0x40010, 16, FALSE) == Small);
    CHECK(PinDirty(&Map, 0x40040, 32, FALSE) == Large);
    CHECK(CcBcbAcquire(&Map, 0x40000, 64, TRUE, TRUE, &Found, &Created) == STATUS_SUCCESS && !Created &&
          Found == Small);
    CcBcbDereference(Found);
    CHECK(CcBcbAcquire(&Map, 0x50000, 64, TRUE, TRUE, &Found, &Created) == STATUS_CANT_WAIT);

    CHECK(CcDirtyFlush(&Map, 0, (ULONG64)-1, 100, NULL) == STATUS_SUCCESS);
    CHECK(!CcBcbCompleteFlush(&Map, 0, (ULONG64)-1, CcBcbBeginFlush(&Map)));
    CHECK(IsListEmpty(&Map.BcbList));
    for (Index = 0; Index < CC_PINNED_BCB_HASH_SIZE; Index++)
        CHECK(Map.PinnedBcbHash[Index] == NULL);

    Found = PinDirty(&Map, 64 + 8, 48, TRUE);
    CHECK(CcDirtyFlush(&Map, 0, (ULONG64)-1, 100, NULL) == STATUS_SUCCESS);
    CHECK(!CcBcbCompleteFlush(&Map, 0, (ULONG64)-1, CcBcbBeginFlush(&Map)));
    CHECK(IsListEmpty(&Map.BcbList));

    CHECK(CcMapUninitialize(&Map));
    CHECK(File.MappedViews == 0 && File.Errors == 0);
    CcCacheUninitialize(&Cache);
    FileDestroy(&File);
}

typedef struct _FLUSH_LOG
{
    TEST_FILE *File;
    volatile LONG Count;
    ULONG64 Lsn[8];
    LONG64 WritesBefore[8];
} FLUSH_LOG;

static
VOID
RecordFlushLog(PVOID Context, ULONG64 Lsn)
{
    FLUSH_LOG *Log = Context;
    LONG Index = __sync_fetch_and_add(&Log->Count, 1);

    if (Index < 8)
    {
        Log->Lsn[Index] = Lsn;
        Log->WritesBefore[Index] = __atomic_load_n(&Log->File->DiskWrites, __ATOMIC_SEQ_CST);
    }
}

typedef struct _FLUSH_THREAD
{
    PCC_MAP Map;
    FLUSH_LOG *Log;
    ULONG64 Offset;
    ULONG64 Length;
    NTSTATUS Status;
    ULONG Flushed;
    volatile LONG Done;
} FLUSH_THREAD;

static
void *
FlushThread(void *Context)
{
    FLUSH_THREAD *Flush = Context;

    Flush->Status = CcMapFlush(Flush->Map, Flush->Offset, Flush->Length != 0 ? Flush->Length : (ULONG64)-1, ~0u,
                               RecordFlushLog, Flush->Log, &Flush->Flushed);
    __atomic_store_n(&Flush->Done, 1, __ATOMIC_RELEASE);
    return NULL;
}

typedef struct _DIRTY_REPORT
{
    PCC_MAP Map;
    BOOLEAN FlushInCallback;
    ULONG Count;
    ULONG64 Offset[8];
    ULONG Length[8];
    ULONG64 Oldest[8];
    ULONG64 Newest[8];
} DIRTY_REPORT;

static
VOID
CollectDirtyBcb(PVOID Context, ULONG64 FileOffset, ULONG Length, ULONG64 OldestLsn, ULONG64 NewestLsn)
{
    DIRTY_REPORT *Report = Context;

    CHECK(Report->Map->BcbLock.Held == 0);
    if (Report->Count < 8)
    {
        Report->Offset[Report->Count] = FileOffset;
        Report->Length[Report->Count] = Length;
        Report->Oldest[Report->Count] = OldestLsn;
        Report->Newest[Report->Count] = NewestLsn;
    }
    Report->Count++;

    if (Report->FlushInCallback)
    {
        ULONG64 Generation = CcBcbBeginFlush(Report->Map);

        Report->FlushInCallback = FALSE;
        CHECK(CcDirtyFlush(Report->Map, 0, (ULONG64)-1, ~0u, NULL) == STATUS_SUCCESS);
        CHECK(!CcBcbCompleteFlush(Report->Map, 0, (ULONG64)-1, Generation));
    }
}

static
void
DirtyBcb(PCC_MAP Map, ULONG64 Offset, ULONG Length, ULONG64 Lsn)
{
    PCC_BCB Bcb;
    BOOLEAN Created;

    CHECK(CcBcbAcquire(Map, Offset, Length, TRUE, FALSE, &Bcb, &Created) == STATUS_SUCCESS && Created);
    CHECK(CcBcbMakeResident(Bcb, FALSE) == STATUS_SUCCESS);
    CcBcbPin(Bcb);
    CHECK(CcBcbSetDirty(Bcb, Lsn) == STATUS_SUCCESS);
    CcBcbUnpin(Bcb);
    CcBcbDereference(Bcb);
}

static
void
TestDirtyEnumerate(void)
{
    static const ULONG64 Lsn[3] = { 100, 200, 150 };
    static const ULONG64 Offset[3] = { 64, PAGE_SIZE + 64, 3 * PAGE_SIZE - 16 };
    static const ULONG64 PageOffset[3] = { 0, PAGE_SIZE, 2 * PAGE_SIZE };
    static const ULONG PageLength[3] = { PAGE_SIZE, PAGE_SIZE, 2 * PAGE_SIZE };
    TEST_FILE File;
    CC_CACHE Cache;
    CC_MAP Map;
    DIRTY_REPORT Report = { 0 };
    ULONG i;

    FileCreate(&File, 8 * MB);
    CHECK(CcCacheInitialize(&Cache, 64, 10000) == STATUS_SUCCESS);
    CcMapInitialize(&Map, &Cache, &File.Ops, &File, File.Size, File.Size, File.Size);

    for (i = 0; i < 3; i++)
        DirtyBcb(&Map, Offset[i], 32, Lsn[i]);
    CHECK(File.Ops.MakeResident(&File, CC_VIEW_SIZE + PAGE_SIZE, PAGE_SIZE, File.Size) == STATUS_SUCCESS);
    CHECK(CcDirtyMark(&Map, CC_VIEW_SIZE + PAGE_SIZE, PAGE_SIZE) == STATUS_SUCCESS);

    Report.Map = &Map;
    CHECK(CcBcbEnumerateDirty(&Map, CollectDirtyBcb, &Report) == 100);
    CHECK(Report.Count == 3);
    for (i = 0; i < 3 && i < Report.Count; i++)
    {
        CHECK(Report.Offset[i] == PageOffset[i] && Report.Length[i] == PageLength[i]);
        CHECK(Report.Oldest[i] == Lsn[i] && Report.Newest[i] == Lsn[i]);
    }

    Report.Count = 0;
    Report.FlushInCallback = TRUE;
    CHECK(CcBcbEnumerateDirty(&Map, CollectDirtyBcb, &Report) == 100 && Report.Count == 1);
    CHECK(IsListEmpty(&Map.BcbList) && Map.DirtyPages == 0);
    Report.Count = 0;
    CHECK(CcBcbEnumerateDirty(&Map, CollectDirtyBcb, &Report) == 0 && Report.Count == 0);

    CHECK(CcMapUninitialize(&Map));
    CHECK(File.MappedViews == 0 && File.Errors == 0);
    CcCacheUninitialize(&Cache);
    FileDestroy(&File);
}

static
void
TestBcbCompleteFlushDuringFlush(void)
{
    TEST_FILE File;
    CC_CACHE Cache;
    CC_MAP Map;
    PCC_BCB Bcb;
    BOOLEAN Created;
    FLUSH_THREAD First = { 0 }, Second = { 0 }, Third = { 0 };
    FLUSH_LOG Log = { 0 };
    pthread_t FirstThread, SecondThread;
    DIRTY_REPORT Report = { 0 };
    ULONG64 Oldest, Newest;
    ULONG Count;
    int Error;

    FileCreate(&File, 8 * MB);
    CHECK(CcCacheInitialize(&Cache, 64, 10000) == STATUS_SUCCESS);
    CcMapInitialize(&Map, &Cache, &File.Ops, &File, File.Size, File.Size, File.Size);

    CHECK(CcBcbAcquire(&Map, 3 * PAGE_SIZE + 64, 32, TRUE, FALSE, &Bcb, &Created) == STATUS_SUCCESS && Created);
    CHECK(CcBcbMakeResident(Bcb, FALSE) == STATUS_SUCCESS);
    CcBcbPin(Bcb);
    CHECK(CcBcbSetDirty(Bcb, 9) == STATUS_SUCCESS);
    CcBcbUnpin(Bcb);
    CcBcbDereference(Bcb);

    File.PauseNextFlush = 1;
    File.FlushFailuresLeft = 1;
    Log.File = &File;
    First.Map = &Map;
    First.Log = &Log;
    Second.Map = &Map;
    Second.Log = &Log;
    Third.Map = &Map;
    Third.Log = &Log;
    Error = pthread_create(&FirstThread, NULL, FlushThread, &First);
    CHECK(Error == 0);
    if (Error != 0)
        goto Release;
    while (!__atomic_load_n(&File.FlushPaused, __ATOMIC_ACQUIRE))
        sched_yield();

    Error = pthread_create(&SecondThread, NULL, FlushThread, &Second);
    CHECK(Error == 0);
    if (Error != 0)
    {
        __atomic_store_n(&File.FlushResume, 1, __ATOMIC_RELEASE);
        CHECK(pthread_join(FirstThread, NULL) == 0);
        goto Release;
    }
    while (__atomic_load_n(&Map.FlushResource.Waiters, __ATOMIC_ACQUIRE) == 0 &&
           !__atomic_load_n(&Second.Done, __ATOMIC_ACQUIRE))
        sched_yield();
    CHECK(!__atomic_load_n(&Second.Done, __ATOMIC_ACQUIRE));

    CHECK(CcBcbDirtyLsns(&Map, &Oldest, &Newest, &Count) && Count == 1 && Oldest == 9 && Newest == 9);
    CHECK(Map.DirtyPages == 0);
    Report.Map = &Map;
    CHECK(CcBcbEnumerateDirty(&Map, CollectDirtyBcb, &Report) == 9 && Report.Count == 1);
    CHECK(Report.Offset[0] == 3 * PAGE_SIZE && Report.Length[0] == PAGE_SIZE);
    CHECK(Report.Oldest[0] == 9 && Report.Newest[0] == 9);

    __atomic_store_n(&File.FlushResume, 1, __ATOMIC_RELEASE);
    CHECK(pthread_join(FirstThread, NULL) == 0);
    CHECK(pthread_join(SecondThread, NULL) == 0);
    CHECK(First.Status == STATUS_UNEXPECTED_IO_ERROR);
    CHECK(Second.Status == STATUS_SUCCESS && Second.Flushed == 1);
    CHECK(IsListEmpty(&Map.BcbList) && !CcBcbDirtyLsns(&Map, &Oldest, &Newest, &Count));
    CHECK(Map.DirtyPages == 0 && File.DiskWrites == 1);
    CHECK(Log.Count == 1 && Log.Lsn[0] == 9 && Log.WritesBefore[0] == 0);

    CHECK(CcBcbAcquire(&Map, 3 * PAGE_SIZE + 64, 32, TRUE, FALSE, &Bcb, &Created) == STATUS_SUCCESS && Created);
    CcBcbPin(Bcb);
    CHECK(CcBcbSetDirty(Bcb, 11) == STATUS_SUCCESS);
    CcBcbUnpin(Bcb);
    CcBcbDereference(Bcb);
    File.FlushFailuresLeft = 1;
    FlushThread(&Third);
    CHECK(Third.Status == STATUS_UNEXPECTED_IO_ERROR && Third.Flushed == 0 && Map.DirtyPages == 1);
    CHECK(Log.Count == 2 && Log.Lsn[1] == 11 && Log.WritesBefore[1] == 1);
    CHECK(CcBcbDirtyLsns(&Map, &Oldest, &Newest, &Count) && Count == 1 && Oldest == 0 && Newest == 0);
    Report.Count = 0;
    CHECK(CcBcbEnumerateDirty(&Map, CollectDirtyBcb, &Report) == 0 && Report.Count == 1);
    CHECK(Report.Offset[0] == 3 * PAGE_SIZE && Report.Length[0] == PAGE_SIZE);
    CHECK(Report.Oldest[0] == 0 && Report.Newest[0] == 0);

Release:
    File.PauseNextFlush = 0;
    File.FlushFailuresLeft = 0;
    CHECK(CcMapUninitialize(&Map));
    CHECK(IsListEmpty(&Map.BcbList) && Map.DirtyPages == 0 && Cache.TotalDirtyPages == 0);
    CHECK(File.MappedViews == 0 && File.Errors == 0);
    CcCacheUninitialize(&Cache);
    FileDestroy(&File);
}

static
void
TestFlushLogOrder(void)
{
    TEST_FILE File;
    CC_CACHE Cache;
    CC_MAP Map;
    FLUSH_LOG Log = { 0 };
    FLUSH_THREAD First = { 0 }, Second = { 0 };
    pthread_t FirstThread, SecondThread;
    LONG64 Writes;
    LONG i;
    int Error;

    FileCreate(&File, 8 * MB);
    CHECK(CcCacheInitialize(&Cache, 64, 10000) == STATUS_SUCCESS);
    CcMapInitialize(&Map, &Cache, &File.Ops, &File, File.Size, File.Size, File.Size);
    DirtyBcb(&Map, 64, 32, 100);

    Log.File = &File;
    First.Map = &Map;
    First.Log = &Log;
    Second.Map = &Map;
    Second.Log = &Log;
    Writes = File.DiskWrites;
    File.PauseNextFlush = 1;
    Error = pthread_create(&FirstThread, NULL, FlushThread, &First);
    CHECK(Error == 0);
    if (Error != 0)
        goto Release;
    while (!__atomic_load_n(&File.FlushPaused, __ATOMIC_ACQUIRE))
        sched_yield();

    Error = pthread_create(&SecondThread, NULL, FlushThread, &Second);
    CHECK(Error == 0);
    if (Error != 0)
    {
        __atomic_store_n(&File.FlushResume, 1, __ATOMIC_RELEASE);
        CHECK(pthread_join(FirstThread, NULL) == 0);
        goto Release;
    }
    while (__atomic_load_n(&Map.FlushResource.Waiters, __ATOMIC_ACQUIRE) == 0)
        sched_yield();

    DirtyBcb(&Map, PAGE_SIZE + 64, 32, 200);
    __atomic_store_n(&File.FlushResume, 1, __ATOMIC_RELEASE);
    CHECK(pthread_join(FirstThread, NULL) == 0);
    CHECK(pthread_join(SecondThread, NULL) == 0);

    CHECK(First.Status == STATUS_SUCCESS && First.Flushed == 1);
    CHECK(Second.Status == STATUS_SUCCESS && Second.Flushed == 1);
    CHECK(File.DiskWrites == Writes + 2);
    for (i = 0; i < Log.Count && i < 8; i++)
    {
        if (Log.Lsn[i] >= 200)
            break;
    }
    CHECK(i < Log.Count && i < 8 && Log.WritesBefore[i] == Writes + 1);
    CHECK(IsListEmpty(&Map.BcbList) && Map.DirtyPages == 0);

Release:
    File.PauseNextFlush = 0;
    CHECK(CcMapUninitialize(&Map));
    CHECK(File.MappedViews == 0 && File.Errors == 0);
    CcCacheUninitialize(&Cache);
    FileDestroy(&File);
}

typedef struct _REDIRTY_THREAD
{
    PCC_BCB Bcb;
    NTSTATUS Status;
    volatile LONG Done;
} REDIRTY_THREAD;

static
void *
RedirtyThread(void *Context)
{
    REDIRTY_THREAD *Writer = Context;

    CcBcbPin(Writer->Bcb);
    *(PUCHAR)Writer->Bcb->BaseAddress = 0x22;
    Writer->Status = CcBcbSetDirty(Writer->Bcb, 200);
    CcBcbUnpin(Writer->Bcb);
    __atomic_store_n(&Writer->Done, 1, __ATOMIC_RELEASE);
    return NULL;
}

static
void
TestFlushSamePage(void)
{
    TEST_FILE File;
    CC_CACHE Cache;
    CC_MAP Map;
    FLUSH_LOG Log = { 0 };
    FLUSH_THREAD Flush = { 0 };
    REDIRTY_THREAD Writer = { 0 };
    pthread_t FlushWorker, WriterThread;
    BOOLEAN Created;
    int Error;

    FileCreate(&File, 8 * MB);
    CHECK(CcCacheInitialize(&Cache, 64, 10000) == STATUS_SUCCESS);
    CcMapInitialize(&Map, &Cache, &File.Ops, &File, File.Size, File.Size, File.Size);
    CHECK(CcBcbAcquire(&Map, 64, 32, TRUE, FALSE, &Writer.Bcb, &Created) == STATUS_SUCCESS && Created);
    CHECK(CcBcbMakeResident(Writer.Bcb, FALSE) == STATUS_SUCCESS);
    CcBcbPin(Writer.Bcb);
    *(PUCHAR)Writer.Bcb->BaseAddress = 0x11;
    CHECK(CcBcbSetDirty(Writer.Bcb, 100) == STATUS_SUCCESS);
    CcBcbUnpin(Writer.Bcb);
    Log.File = &File;
    Flush.Map = &Map;
    Flush.Log = &Log;
    File.PauseNextFlush = 1;
    Error = pthread_create(&FlushWorker, NULL, FlushThread, &Flush);
    CHECK(Error == 0);
    if (Error != 0)
        goto Release;
    while (!__atomic_load_n(&File.FlushPaused, __ATOMIC_ACQUIRE))
        sched_yield();
    CHECK(Log.Count == 1 && Log.Lsn[0] == 100 && Log.WritesBefore[0] == 0);
    CHECK(!CcBcbTryPin(Writer.Bcb));
    CHECK(Writer.Bcb->PinCount == 0);
    Error = pthread_create(&WriterThread, NULL, RedirtyThread, &Writer);
    CHECK(Error == 0);
    if (Error == 0)
    {
        while (!__atomic_load_n(&Writer.Done, __ATOMIC_ACQUIRE) &&
               !__atomic_load_n(&Map.FlushResource.Waiters, __ATOMIC_ACQUIRE))
            sched_yield();
    }
    __atomic_store_n(&File.FlushResume, 1, __ATOMIC_RELEASE);
    CHECK(pthread_join(FlushWorker, NULL) == 0);
    if (Error != 0)
        goto Release;
    CHECK(pthread_join(WriterThread, NULL) == 0);
    CHECK(Flush.Status == STATUS_SUCCESS && Flush.Flushed == 1 && Writer.Status == STATUS_SUCCESS);
    CHECK(File.DiskWrites == 1 && File.Disk[64] == 0x11 && Log.Count == 1);
    CHECK(Map.DirtyPages == 1 && File.Pages[64] == 0x22);
    CHECK(Writer.Bcb->NewestLsn == 200);
    FlushThread(&Flush);
    CHECK(Flush.Status == STATUS_SUCCESS && Flush.Flushed == 1);
    CHECK(Log.Count == 2 && Log.Lsn[1] == 200 && Log.WritesBefore[1] == 1);
    CHECK(File.DiskWrites == 2 && File.Disk[64] == 0x22 && Map.DirtyPages == 0);

Release:
    File.PauseNextFlush = 0;
    CcBcbDereference(Writer.Bcb);
    CHECK(CcMapUninitialize(&Map));
    CHECK(File.MappedViews == 0 && File.Errors == 0);
    CcCacheUninitialize(&Cache);
    FileDestroy(&File);
}

typedef struct _PIN_ON_LOG
{
    FLUSH_LOG Log;
    PCC_BCB Bcb;
} PIN_ON_LOG;

static
VOID
PinOnLog(PVOID Context, ULONG64 Lsn)
{
    PIN_ON_LOG *Pin = Context;

    RecordFlushLog(&Pin->Log, Lsn);
    if (Pin->Log.Count == 1)
    {
        CHECK(CcBcbPin(Pin->Bcb));
        *(PUCHAR)Pin->Bcb->BaseAddress = 0x77;
        Pin->Log.File->MarkDirtyFailuresLeft = 1;
        CHECK(CcBcbSetDirty(Pin->Bcb, 650) == STATUS_NO_MEMORY);
        CcBcbUnpin(Pin->Bcb);
    }
}

static
void
TestFlushAroundPin(void)
{
    TEST_FILE File;
    CC_CACHE Cache;
    CC_MAP Map;
    FLUSH_LOG Log = { 0 };
    PCC_BCB Held;
    PIN_ON_LOG Pin = { 0 };
    BOOLEAN Created;
    ULONG Flushed;

    FileCreate(&File, 8 * MB);
    CHECK(CcCacheInitialize(&Cache, 64, 10000) == STATUS_SUCCESS);
    CcMapInitialize(&Map, &Cache, &File.Ops, &File, File.Size, File.Size, File.Size);
    Log.File = &File;
    DirtyBcb(&Map, 64, 32, 100);
    DirtyBcb(&Map, PAGE_SIZE + 64, 32, 300);
    DirtyBcb(&Map, 2 * PAGE_SIZE + 64, 32, 200);
    CHECK(CcBcbAcquire(&Map, PAGE_SIZE + 64, 32, TRUE, TRUE, &Held, &Created) == STATUS_SUCCESS);
    CHECK(CcBcbPin(Held));
    *(PUCHAR)Held->BaseAddress = 0x42;
    CHECK(CcMapFlush(&Map, 0, (ULONG64)-1, 2, RecordFlushLog, &Log, &Flushed) == STATUS_CANT_WAIT);
    CHECK(Flushed == 2 && File.DiskWrites == 2 && Map.DirtyPages == 1 && Cache.TotalDirtyPages == 1);
    CHECK(!File.Dirty[0] && File.Dirty[1] && !File.Dirty[2]);
    CHECK(File.Disk[PAGE_SIZE + 64] == FilePattern(PAGE_SIZE + 64));
    CHECK(Log.Count == 2 && Log.Lsn[0] == 100 && Log.Lsn[1] == 200);
    CHECK(Held->Dirty && Held->NewestLsn == 300);
    CcBcbUnpin(Held);
    CcBcbDereference(Held);
    CHECK(CcMapFlush(&Map, 0, (ULONG64)-1, ~0u, RecordFlushLog, &Log, &Flushed) == STATUS_SUCCESS);
    CHECK(Flushed == 1 && File.DiskWrites == 3 && File.Disk[PAGE_SIZE + 64] == 0x42);
    CHECK(Log.Count == 3 && Log.Lsn[2] == 300 && Log.WritesBefore[2] == 2);
    CHECK(IsListEmpty(&Map.BcbList) && !Map.OnDirtyList && Cache.TotalDirtyPages == 0);
    Pin.Log.File = &File;
    DirtyBcb(&Map, 64, 32, 400);
    DirtyBcb(&Map, PAGE_SIZE + 64, 32, 500);
    DirtyBcb(&Map, 2 * PAGE_SIZE + 64, 32, 600);
    CHECK(CcBcbAcquire(&Map, PAGE_SIZE + 64, 32, TRUE, TRUE, &Pin.Bcb, &Created) == STATUS_SUCCESS);
    CHECK(CcMapFlush(&Map, 0, (ULONG64)-1, ~0u, PinOnLog, &Pin, &Flushed) == STATUS_SUCCESS);
    CHECK(Flushed == 3 && File.DiskWrites == 6 && Map.DirtyPages == 0 && Cache.TotalDirtyPages == 0);
    CHECK(File.Disk[PAGE_SIZE + 64] == 0x77);
    CHECK(Pin.Log.Count == 2 && Pin.Log.Lsn[0] == 600 && Pin.Log.Lsn[1] == 650 && Pin.Log.WritesBefore[1] == 3);
    CHECK(Pin.Bcb->PinCount == 0 && Pin.Bcb->Dirty && Pin.Bcb->NewestLsn == 650);
    CHECK(CcBcbPin(Pin.Bcb));
    CHECK(CcBcbSetDirty(Pin.Bcb, 650) == STATUS_SUCCESS);
    CcBcbUnpin(Pin.Bcb);
    CcBcbDereference(Pin.Bcb);
    CHECK(CcMapFlush(&Map, 0, (ULONG64)-1, ~0u, RecordFlushLog, &Log, &Flushed) == STATUS_SUCCESS);
    CHECK(Flushed == 1 && File.DiskWrites == 7 && Log.Count == 4 && Log.Lsn[3] == 650);
    CHECK(IsListEmpty(&Map.BcbList) && !Map.OnDirtyList);

    DirtyBcb(&Map, CC_VIEW_SIZE - 2 * PAGE_SIZE, 32, 700);
    DirtyBcb(&Map, CC_VIEW_SIZE - 16, 32, 900);
    DirtyBcb(&Map, CC_VIEW_SIZE + PAGE_SIZE, 32, 800);
    CHECK(CcBcbAcquire(&Map, CC_VIEW_SIZE - 16, 32, TRUE, TRUE, &Held, &Created) == STATUS_SUCCESS);
    CHECK(CcBcbPin(Held));
    File.FlushFailuresLeft = 1;
    CHECK(CcMapFlush(&Map, 0, (ULONG64)-1, 1000, RecordFlushLog, &Log, &Flushed) == STATUS_UNEXPECTED_IO_ERROR);
    CHECK(Flushed == 1 && File.DiskWrites == 8 && Map.DirtyPages == 3 && Cache.TotalDirtyPages == 3);
    CHECK(CcDirtyQuery(&Map, CC_VIEW_SIZE - 2 * PAGE_SIZE, 32));
    CHECK(CcDirtyQuery(&Map, CC_VIEW_SIZE - 16, 16) && CcDirtyQuery(&Map, CC_VIEW_SIZE, 16));
    CHECK(!CcDirtyQuery(&Map, CC_VIEW_SIZE + PAGE_SIZE, 32));
    CHECK(Held->OldestLsn == 900 && Held->NewestLsn == 900);
    CcBcbUnpin(Held);
    CcBcbDereference(Held);
    CHECK(CcMapFlush(&Map, 0, (ULONG64)-1, ~0u, RecordFlushLog, &Log, &Flushed) == STATUS_SUCCESS);
    CHECK(Flushed == 3 && File.DiskWrites == 11 && Map.DirtyPages == 0 && Cache.TotalDirtyPages == 0);
    CHECK(IsListEmpty(&Map.BcbList) && !Map.OnDirtyList);
    CHECK(CcMapUninitialize(&Map));
    CHECK(File.MappedViews == 0 && File.Errors == 0);
    CcCacheUninitialize(&Cache);
    FileDestroy(&File);
}

static
void
TestFlushWaitsForPin(void)
{
    TEST_FILE File;
    CC_CACHE Cache;
    CC_MAP Map;
    FLUSH_LOG Log = { 0 };
    FLUSH_THREAD Flush = { 0 };
    MOVE_CONTEXT Move;
    UCHAR Byte = 0x5A;
    PCC_BCB Held;
    BOOLEAN Created;
    pthread_t Worker;
    double Deadline;
    int Error;

    FileCreate(&File, 8 * MB);
    CHECK(CcCacheInitialize(&Cache, 64, 10000) == STATUS_SUCCESS);
    CcMapInitialize(&Map, &Cache, &File.Ops, &File, File.Size, File.Size, File.Size);
    Log.File = &File;
    DirtyBcb(&Map, PAGE_SIZE + 64, 32, 1000);
    CHECK(CcBcbAcquire(&Map, 64, 32, TRUE, FALSE, &Held, &Created) == STATUS_SUCCESS && Created);
    CHECK(CcBcbMakeResident(Held, FALSE) == STATUS_SUCCESS);
    CHECK(CcBcbPin(Held));
    *(PUCHAR)Held->BaseAddress = 0x42;
    CHECK(CcBcbSetDirty(Held, 900) == STATUS_SUCCESS);

    Flush.Map = &Map;
    Flush.Log = &Log;
    Error = pthread_create(&Worker, NULL, FlushThread, &Flush);
    CHECK(Error == 0);
    if (Error == 0)
    {
        Deadline = NowSeconds() + 0.2;
        while (NowSeconds() < Deadline && !__atomic_load_n(&Flush.Done, __ATOMIC_ACQUIRE))
            sched_yield();
        CHECK(!__atomic_load_n(&Flush.Done, __ATOMIC_ACQUIRE));
        CHECK(Log.Count == 0 && File.DiskWrites == 0 && Held->Dirty);
        CHECK(CC_ATOMIC_READ32(&Map.FlushWaiters) == 1);

        Move.Buffer = &Byte;
        Move.BaseOffset = 2 * PAGE_SIZE;
        CHECK(CcCopyRange(&Map, 2 * PAGE_SIZE, 1, TRUE, MoveFromBuffer, &Move, NULL) == STATUS_SUCCESS);
    }
    CcBcbUnpin(Held);
    if (Error == 0)
    {
        pthread_join(Worker, NULL);
        CHECK(Flush.Status == STATUS_SUCCESS && Flush.Flushed == 3);
        CHECK(Log.Count == 1 && Log.Lsn[0] == 1000 && Log.WritesBefore[0] == 0);
        CHECK(File.DiskWrites == 3 && File.Disk[64] == 0x42 && File.Disk[2 * PAGE_SIZE] == 0x5A && !Held->Dirty);
        CHECK(Map.DirtyPages == 0 && Map.FlushWaiters == 0);
    }
    CcBcbDereference(Held);
    CHECK(IsListEmpty(&Map.BcbList));
    CHECK(CcMapUninitialize(&Map));
    CHECK(File.MappedViews == 0 && File.Errors == 0);
    CcCacheUninitialize(&Cache);
    FileDestroy(&File);
}

static
void
TestFlushBesideWaitingFlush(void)
{
    TEST_FILE File;
    CC_CACHE Cache;
    CC_MAP Map;
    FLUSH_LOG Log = { 0 };
    FLUSH_THREAD Flush = { 0 };
    FLUSH_THREAD Other = { 0 };
    PCC_BCB Held;
    BOOLEAN Created;
    BOOLEAN OtherDone = FALSE;
    pthread_t Worker;
    pthread_t OtherWorker;
    double Deadline;
    int Error;
    int OtherError = -1;

    FileCreate(&File, 8 * MB);
    CHECK(CcCacheInitialize(&Cache, 64, 10000) == STATUS_SUCCESS);
    CcMapInitialize(&Map, &Cache, &File.Ops, &File, File.Size, File.Size, File.Size);
    Log.File = &File;
    DirtyBcb(&Map, PAGE_SIZE + 64, 32, 1000);
    CHECK(CcBcbAcquire(&Map, 64, 32, TRUE, FALSE, &Held, &Created) == STATUS_SUCCESS && Created);
    CHECK(CcBcbMakeResident(Held, FALSE) == STATUS_SUCCESS);
    CHECK(CcBcbPin(Held));
    *(PUCHAR)Held->BaseAddress = 0x42;
    CHECK(CcBcbSetDirty(Held, 900) == STATUS_SUCCESS);

    Flush.Map = &Map;
    Flush.Log = &Log;
    Error = pthread_create(&Worker, NULL, FlushThread, &Flush);
    CHECK(Error == 0);
    if (Error == 0)
    {
        Deadline = NowSeconds() + 0.2;
        while (NowSeconds() < Deadline && !__atomic_load_n(&Flush.Done, __ATOMIC_ACQUIRE))
            sched_yield();
        CHECK(!__atomic_load_n(&Flush.Done, __ATOMIC_ACQUIRE) && Log.Count == 0 && File.DiskWrites == 0);

        DirtyBcb(&Map, 3 * PAGE_SIZE + 64, 32, 1300);
        Other.Map = &Map;
        Other.Log = &Log;
        Other.Offset = 3 * PAGE_SIZE;
        Other.Length = PAGE_SIZE;
        OtherError = pthread_create(&OtherWorker, NULL, FlushThread, &Other);
        CHECK(OtherError == 0);
        Deadline = NowSeconds() + 2.0;
        while (OtherError == 0 && NowSeconds() < Deadline && !__atomic_load_n(&Other.Done, __ATOMIC_ACQUIRE))
            sched_yield();
        OtherDone = (OtherError == 0 && __atomic_load_n(&Other.Done, __ATOMIC_ACQUIRE));
        CHECK(OtherDone);
        CHECK(!__atomic_load_n(&Flush.Done, __ATOMIC_ACQUIRE));
        if (OtherDone)
        {
            CHECK(Other.Status == STATUS_SUCCESS && Other.Flushed == 1);
            CHECK(Log.Count == 1 && Log.Lsn[0] == 1300 && Log.WritesBefore[0] == 0 && File.DiskWrites == 1);
            CHECK(Held->Dirty && CcDirtyQuery(&Map, 0, 2 * PAGE_SIZE));
        }
    }
    CcBcbUnpin(Held);
    if (OtherError == 0)
        pthread_join(OtherWorker, NULL);
    if (Error == 0)
    {
        pthread_join(Worker, NULL);
        CHECK(Flush.Status == STATUS_SUCCESS && Flush.Flushed == 2);
        CHECK(Log.Count == 2 && Log.Lsn[1] == 1000 && Log.WritesBefore[1] == 1);
        CHECK(File.DiskWrites == 3 && File.Disk[64] == 0x42 && !Held->Dirty);
    }
    CcBcbDereference(Held);
    CHECK(Map.DirtyPages == 0 && IsListEmpty(&Map.BcbList));
    CHECK(CcMapUninitialize(&Map));
    CHECK(File.MappedViews == 0 && File.Errors == 0);
    CcCacheUninitialize(&Cache);
    FileDestroy(&File);
}

typedef struct _PIN_IN_FLUSH
{
    PCC_BCB Bcb;
    LONG Calls;
    BOOLEAN Pinned;
} PIN_IN_FLUSH;

static
void
PinInFlush(void *Context)
{
    PIN_IN_FLUSH *Pin = Context;

    if (Pin->Calls++ == 0)
    {
        Pin->Pinned = CcBcbPin(Pin->Bcb);
        if (Pin->Pinned)
            CcBcbUnpin(Pin->Bcb);
    }
}

static
void
TestPinInOwnWrite(void)
{
    TEST_FILE File;
    CC_CACHE Cache;
    CC_MAP Map;
    FLUSH_LOG Log = { 0 };
    PIN_IN_FLUSH Pin = { 0 };
    BOOLEAN Created;
    ULONG Flushed;

    FileCreate(&File, 8 * MB);
    CHECK(CcCacheInitialize(&Cache, 64, 10000) == STATUS_SUCCESS);
    CcMapInitialize(&Map, &Cache, &File.Ops, &File, File.Size, File.Size, File.Size);
    Log.File = &File;
    DirtyBcb(&Map, 64, 32, 1100);
    CHECK(CcBcbAcquire(&Map, 64, 32, TRUE, TRUE, &Pin.Bcb, &Created) == STATUS_SUCCESS && !Created);
    File.FlushHook = PinInFlush;
    File.FlushHookContext = &Pin;
    CHECK(CcMapFlush(&Map, 0, (ULONG64)-1, ~0u, RecordFlushLog, &Log, &Flushed) == STATUS_SUCCESS);
    CHECK(Pin.Calls == 1 && Pin.Pinned && Pin.Bcb->PinCount == 0);
    CHECK(Flushed == 1 && File.DiskWrites == 1 && Log.Count == 1 && Log.Lsn[0] == 1100);
    CHECK(Map.WriteEnd == 0 && !Pin.Bcb->Dirty);
    File.FlushHook = NULL;
    CcBcbDereference(Pin.Bcb);
    CHECK(IsListEmpty(&Map.BcbList) && Map.DirtyPages == 0);
    CHECK(CcMapUninitialize(&Map));
    CHECK(File.MappedViews == 0 && File.Errors == 0);
    CcCacheUninitialize(&Cache);
    FileDestroy(&File);
}

static
void
TestSetDirtyMarkFailure(void)
{
    TEST_FILE File;
    CC_CACHE Cache;
    CC_MAP Map;
    FLUSH_LOG Log = { 0 };
    DIRTY_REPORT Report = { 0 };
    PCC_BCB Bcb;
    BOOLEAN Created;
    ULONG64 Oldest, Newest;
    ULONG Count;
    ULONG Flushed;
    LONG64 Writes;

    FileCreate(&File, 8 * MB);
    CHECK(CcCacheInitialize(&Cache, 64, 10000) == STATUS_SUCCESS);
    CcMapInitialize(&Map, &Cache, &File.Ops, &File, File.Size, File.Size, File.Size);
    Log.File = &File;

    CHECK(CcBcbAcquire(&Map, 2 * PAGE_SIZE + 64, 32, TRUE, FALSE, &Bcb, &Created) == STATUS_SUCCESS && Created);
    CHECK(CcBcbMakeResident(Bcb, FALSE) == STATUS_SUCCESS);
    CcBcbPin(Bcb);
    File.MarkDirtyFailuresLeft = 1;
    CHECK(CcBcbSetDirty(Bcb, 300) == STATUS_NO_MEMORY);
    CcBcbUnpin(Bcb);
    CcBcbDereference(Bcb);

    CHECK(Map.DirtyPages == 0);
    CHECK(CcBcbDirtyLsns(&Map, &Oldest, &Newest, &Count) && Count == 1 && Oldest == 300 && Newest == 300);
    Writes = File.DiskWrites;
    CHECK(CcMapFlush(&Map, 0, (ULONG64)-1, ~0u, RecordFlushLog, &Log, &Flushed) == STATUS_SUCCESS && Flushed == 0);
    CHECK(CcBcbDirtyLsns(&Map, &Oldest, &Newest, &Count) && Count == 1 && Oldest == 300 && Newest == 300);
    Report.Map = &Map;
    CHECK(CcBcbEnumerateDirty(&Map, CollectDirtyBcb, &Report) == 300 && Report.Count == 1);
    CHECK(Report.Offset[0] == 2 * PAGE_SIZE && Report.Length[0] == PAGE_SIZE);

    CHECK(CcBcbAcquire(&Map, 2 * PAGE_SIZE + 64, 32, TRUE, FALSE, &Bcb, &Created) == STATUS_SUCCESS);
    CcBcbPin(Bcb);
    CHECK(CcBcbSetDirty(Bcb, 310) == STATUS_SUCCESS);
    CcBcbUnpin(Bcb);
    CcBcbDereference(Bcb);
    CHECK(Map.DirtyPages == 1);
    CHECK(CcMapFlush(&Map, 0, (ULONG64)-1, ~0u, RecordFlushLog, &Log, &Flushed) == STATUS_SUCCESS && Flushed == 1);
    CHECK(Log.Count == 1 && Log.Lsn[0] == 310 && Log.WritesBefore[0] == Writes);
    CHECK(File.DiskWrites == Writes + 1);
    CHECK(IsListEmpty(&Map.BcbList) && Map.DirtyPages == 0);

    CHECK(CcBcbAcquire(&Map, 64, 32, TRUE, FALSE, &Bcb, &Created) == STATUS_SUCCESS && Created);
    CHECK(CcBcbMakeResident(Bcb, FALSE) == STATUS_SUCCESS);
    CHECK(CcBcbPin(Bcb));
    CHECK(CcBcbSetDirty(Bcb, 400) == STATUS_SUCCESS);
    *(PUCHAR)Bcb->BaseAddress = 0x55;
    File.MarkDirtyFailuresLeft = 1;
    CHECK(CcBcbSetDirty(Bcb, 410) == STATUS_NO_MEMORY);
    CcBcbUnpin(Bcb);
    CcBcbDereference(Bcb);
    CHECK(Map.DirtyPages == 1 && Cache.TotalDirtyPages == 1);
    CHECK(CcBcbDirtyLsns(&Map, &Oldest, &Newest, &Count) && Count == 1 && Oldest == 400 && Newest == 410);
    CHECK(CcMapFlush(&Map, 0, (ULONG64)-1, ~0u, RecordFlushLog, &Log, &Flushed) == STATUS_SUCCESS);
    CHECK(Flushed == 1 && File.Disk[64] == 0x55 && File.DiskWrites == Writes + 2);
    CHECK(Log.Count == 2 && Log.Lsn[1] == 410 && Log.WritesBefore[1] == Writes + 1);
    CHECK(IsListEmpty(&Map.BcbList) && !CcBcbDirtyLsns(&Map, &Oldest, &Newest, &Count));
    CHECK(Map.DirtyPages == 0 && Cache.TotalDirtyPages == 0 && !Map.OnDirtyList);

    CHECK(CcBcbAcquire(&Map, CC_VIEW_SIZE - 16, 32, TRUE, FALSE, &Bcb, &Created) == STATUS_SUCCESS && Created);
    CHECK(CcBcbMakeResident(Bcb, FALSE) == STATUS_SUCCESS);
    CHECK(CcDirtyMark(&Map, CC_VIEW_SIZE - 16, 16) == STATUS_SUCCESS);
    CHECK(CcBcbPin(Bcb));
    File.MarkDirtyFailuresLeft = 1;
    CHECK(CcBcbSetDirty(Bcb, 500) == STATUS_NO_MEMORY);
    CcBcbUnpin(Bcb);
    CHECK(CcMapFlush(&Map, 0, (ULONG64)-1, ~0u, RecordFlushLog, &Log, &Flushed) == STATUS_SUCCESS);
    CHECK(Flushed == 1 && Map.DirtyPages == 0 && Bcb->Dirty && Bcb->NewestLsn == 500);
    CHECK(CcBcbPin(Bcb));
    CHECK(CcBcbSetDirty(Bcb, 510) == STATUS_SUCCESS);
    CcBcbUnpin(Bcb);
    CcBcbDereference(Bcb);
    CHECK(CcMapFlush(&Map, 0, (ULONG64)-1, ~0u, RecordFlushLog, &Log, &Flushed) == STATUS_SUCCESS);
    CHECK(Flushed == 2 && IsListEmpty(&Map.BcbList) && Map.DirtyPages == 0 && Cache.TotalDirtyPages == 0);

    CHECK(CcMapUninitialize(&Map));
    CHECK(File.MappedViews == 0 && File.Errors == 0);
    CcCacheUninitialize(&Cache);
    FileDestroy(&File);
}

void
TestBcb(void)
{
    TEST_FILE File;
    CC_CACHE Cache;
    CC_MAP Map;
    PCC_BCB First, Second, Spanning, Pinned;
    BOOLEAN Created;
    ULONG64 Oldest, Newest;
    ULONG Count;
    ULONG64 Generation;

    FileCreate(&File, 8 * MB);
    CHECK(CcCacheInitialize(&Cache, 64, 10000) == STATUS_SUCCESS);
    CcMapInitialize(&Map, &Cache, &File.Ops, &File, File.Size, File.Size, File.Size);

    CHECK(CcBcbAcquire(&Map, 4096, 512, FALSE, TRUE, &First, &Created) == STATUS_CANT_WAIT);
    CHECK(CcBcbAcquire(&Map, 4096, 512, FALSE, FALSE, &First, &Created) == STATUS_SUCCESS && Created);
    CHECK(CcBcbMakeResident(First, FALSE) == STATUS_SUCCESS);
    CHECK(*(PUCHAR)CcBcbAddress(First, 4100) == FilePattern(4100));
    CHECK(CcBcbAcquire(&Map, 4200, 100, FALSE, FALSE, &Second, &Created) == STATUS_SUCCESS && !Created);
    CHECK(Second == First && First->ReferenceCount == 2);
    CcBcbDereference(Second);
    CHECK(CcBcbAcquire(&Map, 4200, 100, TRUE, FALSE, &Pinned, &Created) == STATUS_SUCCESS && Created);
    CHECK(Pinned != First);
    CcBcbPin(Pinned);
    CHECK(CcBcbAcquire(&Map, 4200, 100, TRUE, FALSE, &Second, &Created) == STATUS_SUCCESS && !Created);
    CHECK(Second == Pinned && Pinned->ReferenceCount == 2);
    CcBcbPin(Second);
    CHECK(Pinned->PinCount == 2);
    CcBcbUnpin(Second);
    CcBcbDereference(Second);
    CHECK(Pinned->PinCount == 1 && Pinned->ReferenceCount == 1);
    CHECK(CcBcbAcquire(&Map, 4200, 100, FALSE, TRUE, &Second, &Created) == STATUS_SUCCESS && !Created);
    CHECK(Second == First && First->ReferenceCount == 2);

    CHECK(CcBcbAcquire(&Map, CC_VIEW_SIZE - 3000, 9000, FALSE, FALSE, &Spanning, &Created) == STATUS_SUCCESS);
    CHECK(Created && Spanning->OwnBase != NULL && Spanning->View == NULL);
    CHECK(CcBcbMakeResident(Spanning, FALSE) == STATUS_SUCCESS);
    CHECK(*(PUCHAR)CcBcbAddress(Spanning, CC_VIEW_SIZE + 5) == FilePattern(CC_VIEW_SIZE + 5));
    CHECK(CcBcbAddress(Spanning, CC_VIEW_SIZE - 3000) == File.Pages + CC_VIEW_SIZE - 3000);

    CHECK(CcBcbRangeBusy(&Map, 0, 8192));
    CHECK(!CcBcbRangeBusy(&Map, MB, 2 * MB));
    CHECK(!CcMapUninitialize(&Map));

    Generation = CcBcbBeginFlush(&Map);
    CHECK(CcBcbSetDirty(Pinned, 50) == STATUS_SUCCESS);
    CHECK(CcBcbSetDirty(Pinned, 40) == STATUS_SUCCESS);
    CHECK(CcBcbDirtyLsns(&Map, &Oldest, &Newest, &Count) && Oldest == 40 && Newest == 50 && Count == 1);
    CHECK(Map.DirtyPages == 1);

    CHECK(CcBcbCompleteFlush(&Map, 0, (ULONG64)-1, Generation));
    CHECK(CcBcbCompleteFlush(&Map, 0, (ULONG64)-1, CcBcbBeginFlush(&Map)));
    CHECK(Pinned->Dirty && Pinned->PinCount == 1);
    CcBcbUnpin(Pinned);
    CcBcbDereference(Pinned);
    CHECK(CcBcbRangeBusy(&Map, 0, 8192));
    CcBcbDereference(First);
    CcBcbDereference(Second);
    CcBcbDereference(Spanning);
    CHECK(!CcBcbRangeBusy(&Map, 0, 8 * MB));

    CHECK(CcBcbAcquire(&Map, 4200, 100, TRUE, TRUE, &Second, &Created) == STATUS_SUCCESS && Second == Pinned);
    CcBcbDereference(Second);
    CHECK(CcDirtyFlush(&Map, 0, (ULONG64)-1, 100, NULL) == STATUS_SUCCESS);
    CHECK(!CcBcbCompleteFlush(&Map, 0, (ULONG64)-1, CcBcbBeginFlush(&Map)));
    CHECK(CcBcbAcquire(&Map, 4200, 100, TRUE, TRUE, &Second, &Created) == STATUS_CANT_WAIT);
    CHECK(!CcBcbDirtyLsns(&Map, &Oldest, &Newest, &Count));

    CHECK(CcBcbAcquire(&Map, 3 * PAGE_SIZE + 64, 32, TRUE, FALSE, &First, &Created) == STATUS_SUCCESS && Created);
    CHECK(CcBcbAcquire(&Map, 9 * PAGE_SIZE + 64, 32, TRUE, FALSE, &Second, &Created) == STATUS_SUCCESS && Created);
    CHECK(CcBcbMakeResident(First, FALSE) == STATUS_SUCCESS && CcBcbMakeResident(Second, FALSE) == STATUS_SUCCESS);
    CcBcbPin(First);
    CcBcbPin(Second);
    CHECK(CcBcbSetDirty(First, 0) == STATUS_SUCCESS && CcBcbSetDirty(Second, 0) == STATUS_SUCCESS);
    CcBcbUnpin(First);
    CcBcbDereference(First);
    CcBcbUnpin(Second);
    CcBcbDereference(Second);
    Generation = CcBcbBeginFlush(&Map);
    CHECK(CcDirtyFlush(&Map, 9 * PAGE_SIZE, PAGE_SIZE, 1, &Count) == STATUS_SUCCESS && Count == 1);
    CcBcbRetireWritten(&Map, Generation);
    CHECK(CcBcbAcquire(&Map, 9 * PAGE_SIZE + 64, 32, TRUE, TRUE, &Second, &Created) == STATUS_CANT_WAIT);
    CHECK(CcBcbAcquire(&Map, 3 * PAGE_SIZE + 64, 32, TRUE, TRUE, &First, &Created) == STATUS_SUCCESS);
    CHECK(First->Dirty && Map.DirtyPages == 1);

    Generation = CcBcbBeginFlush(&Map);
    CcBcbPin(First);
    CHECK(CcBcbSetDirty(First, 0) == STATUS_SUCCESS);
    CcBcbUnpin(First);
    CcBcbDereference(First);
    CHECK(CcDirtyFlush(&Map, 0, (ULONG64)-1, 1, &Count) == STATUS_SUCCESS && Count == 1);
    CcBcbRetireWritten(&Map, Generation);
    CHECK(CcBcbAcquire(&Map, 3 * PAGE_SIZE + 64, 32, TRUE, TRUE, &First, &Created) == STATUS_SUCCESS);
    CHECK(First->Dirty && Map.DirtyPages == 0);
    CcBcbDereference(First);
    CcBcbRetireWritten(&Map, CcBcbBeginFlush(&Map));
    CHECK(CcBcbAcquire(&Map, 3 * PAGE_SIZE + 64, 32, TRUE, TRUE, &First, &Created) == STATUS_CANT_WAIT);
    CHECK(IsListEmpty(&Map.BcbList));

    CHECK(CcMapUninitialize(&Map));
    CHECK(File.MappedViews == 0 && File.Errors == 0);
    CcCacheUninitialize(&Cache);
    FileDestroy(&File);

    TestBcbKindOrder();
    TestBcbPinnedExactRange();
    TestBcbCompleteFlushDuringFlush();
    TestDirtyEnumerate();
    TestFlushLogOrder();
    TestFlushSamePage();
    TestFlushAroundPin();
    TestFlushWaitsForPin();
    TestFlushBesideWaitingFlush();
    TestPinInOwnWrite();
    TestSetDirtyMarkFailure();
}

void
TestReadAhead(void)
{
    CC_READ_AHEAD State;
    ULONG64 Offset;
    ULONG Length;
    ULONG64 Position = 0;
    ULONG Triggers = 0;
    ULONG64 Covered = 0;
    ULONG i;

    CcReadAheadInitialize(&State);
    for (i = 0; i < 200; i++)
    {
        if (CcReadAheadNote(&State, Position, 4096, 64 * MB, &Offset, &Length))
        {
            Triggers++;
            CHECK(Offset >= Position && Offset + Length <= 64 * MB && Length != 0);
            CHECK(Offset >= Covered);
            Covered = Offset + Length;
        }
        Position += 4096;
    }
    CHECK(Triggers >= 2 && Triggers < 60);
    CHECK(Covered >= Position);

    CcReadAheadInitialize(&State);
    Triggers = 0;
    for (i = 0; i < 200; i++)
    {
        ULONG64 Seed = i * 7919 + 13;

        if (CcReadAheadNote(&State, (Rng(&Seed) % 1000) * 65536, 4096, 64 * MB, &Offset, &Length))
            Triggers++;
    }
    CHECK(Triggers == 0);

    CcReadAheadInitialize(&State);
    Position = 64 * MB - 5 * 4096;
    for (i = 0; i < 5; i++)
    {
        if (CcReadAheadNote(&State, Position, 4096, 64 * MB, &Offset, &Length))
            CHECK(Offset + Length <= 64 * MB);
        Position += 4096;
    }

    State.Disabled = TRUE;
    CHECK(!CcReadAheadNote(&State, 0, 4096, 64 * MB, &Offset, &Length));

    CcReadAheadInitialize(&State);
    Position = 0;
    {
        ULONG MaxWindow = 0;
        ULONG EarlyWindow = 0;
        for (i = 0; i < 200; i++)
        {
            if (CcReadAheadNote(&State, Position, 64 * 1024, 64 * MB, &Offset, &Length))
            {
                ULONG64 Ahead = (Offset + Length) - (Position + 64 * 1024);
                if (EarlyWindow == 0)
                    EarlyWindow = (ULONG)Ahead;
                CHECK(Ahead <= CC_READ_AHEAD_MAX);
                if (Ahead > MaxWindow)
                    MaxWindow = (ULONG)Ahead;
            }
            Position += 64 * 1024;
        }
        CHECK(EarlyWindow > 0 && EarlyWindow < CC_READ_AHEAD_MAX);
        CHECK(MaxWindow == CC_READ_AHEAD_MAX);
        CHECK(!CcReadAheadNote(&State, 0, 64 * 1024, 64 * MB, &Offset, &Length));
    }

    CcReadAheadInitialize(&State);
    State.Granularity = 256 * 1024;
    Position = 0;
    {
        ULONG MaxWindow = 0;
        for (i = 0; i < 128; i++)
        {
            if (CcReadAheadNote(&State, Position, 256 * 1024, 64 * MB, &Offset, &Length))
            {
                ULONG64 Ahead = (Offset + Length) - (Position + 256 * 1024);
                CHECK(Ahead <= CC_READ_AHEAD_MAX);
                if (Ahead > MaxWindow)
                    MaxWindow = (ULONG)Ahead;
            }
            Position += 256 * 1024;
        }
        CHECK(MaxWindow == CC_READ_AHEAD_MAX);
    }
}
