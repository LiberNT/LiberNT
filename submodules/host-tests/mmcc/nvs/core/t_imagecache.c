/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Image pages taken from the cached pages of their file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mmharness.h"

#define CACHE_FIRST     1
#define CACHE_PAGES     48
#define CACHE_IMAGE     ((CACHE_FIRST + CACHE_PAGES) * PAGE_SIZE)
#define CACHE_TAIL      0x600
#define CACHE_RAW_BYTES ((CACHE_PAGES - 2) * PAGE_SIZE + CACHE_TAIL)
#define CACHE_FRAMES    512
#define CACHE_AHEAD     15
#define CACHE_ROUND(x)  (((ULONG64)(x) + PAGE_SIZE - 1) & ~((ULONG64)PAGE_SIZE - 1))

typedef struct _CACHE_WORLD
{
    TEST_FILE File;
    ULONG Clusters;
    ULONG ClusterPages;
    ULONG Lookups;
    ULONG Closed;
    ULONG Wakeups;
    BOOLEAN CloseInRead;
    TEST_WORLD World;
    PMI_SEGMENT Data;
    PMI_SEGMENT Image;
    ULONG64 Raw;
} CACHE_WORLD;

static CACHE_WORLD Cw;

static NTSTATUS
CacheReadPages(PVOID Context, ULONG64 Offset, const ULONG *Frames, ULONG Count, PULONG Transferred)
{
    ULONG i;

    CHECK(Context == &Cw.File);
    CHECK(Offset + (ULONG64)Count * PAGE_SIZE <= Cw.File.Size);
    for (i = 0; i < Count; i++)
    {
        PVOID Mapping = MiArchMapFrame(Frames[i]);

        memcpy(Mapping, Cw.File.Data + Offset + i * PAGE_SIZE, PAGE_SIZE);
        MiArchUnmapFrame(Mapping);
    }
    Cw.Clusters++;
    Cw.ClusterPages += Count;
    *Transferred = Count * PAGE_SIZE;
    return STATUS_SUCCESS;
}

static PMI_SEGMENT
CacheReferenceData(PVOID Context)
{
    PMI_SEGMENT Data;

    CHECK(Context == &Cw.File);
    CHECK(Cw.Image == NULL || !MI_ATOMIC_READ32(&Cw.Image->Lock.Held));
    Cw.Lookups++;
    if (Cw.Data == NULL || !MiSegmentTryReference(Cw.Data))
        return NULL;
    Data = Cw.Data;
    if (Cw.CloseInRead)
    {
        MiSegmentCloseWhenUnused(Data);
        MiSegmentDereference(Data);
        Cw.Data = NULL;
    }
    return Data;
}

static VOID
CacheRelease(PVOID Context)
{
    CHECK(Context == &Cw.File);
    Cw.Closed++;
}

static VOID
CacheExceeded(PMI_SYSTEM System)
{
    CHECK(System == &Cw.World.System);
    Cw.Wakeups++;
}

static void
CacheStart(ULONG64 Raw)
{
    MI_SEGMENT_LAYOUT Layout[] =
    {
        { 0, 1, 0, 0x400, MI_PROT_READONLY },
        { CACHE_FIRST, CACHE_PAGES, Raw, CACHE_RAW_BYTES, MI_PROT_READONLY },
    };
    MI_FILE_OPS DataOps = TestFileOps;
    MI_FILE_OPS ImageOps = TestFileOps;
    ULONG64 Size = Raw + CACHE_PAGES * PAGE_SIZE;

    memset(&Cw, 0, sizeof(Cw));
    Cw.Raw = Raw;
    DataOps.Release = CacheRelease;
    ImageOps.ReadPages = CacheReadPages;
    ImageOps.ReferenceData = CacheReferenceData;
    WorldCreate(&Cw.World, CACHE_FRAMES, 1, 100000);
    FileCreate(&Cw.File, CACHE_ROUND(Size));
    CHECK(NT_SUCCESS(MiSegmentCreate(&Cw.World.System, MiSegmentDataFile, Size, MI_PROT_EXECUTE_READWRITE,
                                     &DataOps, &Cw.File, NULL, 0, &Cw.Data)));
    CHECK(NT_SUCCESS(MiSegmentCreate(&Cw.World.System, MiSegmentImage, CACHE_IMAGE, MI_PROT_READONLY, &ImageOps,
                                     &Cw.File, Layout, RTL_NUMBER_OF(Layout), &Cw.Image)));
}

static void
CacheFinish(void)
{
    MiSegmentDereference(Cw.Image);
    if (Cw.Data != NULL)
        MiSegmentDereference(Cw.Data);
    WorldExpectClean(&Cw.World, CACHE_FRAMES);
    FileDestroy(&Cw.File);
    WorldDestroy(&Cw.World);
}

static void
CacheLoad(ULONG64 Page, ULONG Count)
{
    ULONG64 First = (Cw.Raw + Page * PAGE_SIZE) & ~((ULONG64)PAGE_SIZE - 1);
    ULONG64 End = CACHE_ROUND(Cw.Raw + (Page + Count) * PAGE_SIZE);

    CHECK(NT_SUCCESS(MiSegmentMakeResident(Cw.Data, First, End - First)));
}

static void
CacheForget(void)
{
    Cw.File.Reads = 0;
    Cw.Clusters = 0;
    Cw.ClusterPages = 0;
    Cw.Lookups = 0;
}

static BOOLEAN
CacheHas(ULONG64 Page)
{
    return MiSegmentIsResident(Cw.Image, (CACHE_FIRST + Page) * PAGE_SIZE, PAGE_SIZE);
}

static void
CacheExpect(ULONG64 Page)
{
    static UCHAR Buffer[PAGE_SIZE], Expected[PAGE_SIZE];
    ULONG64 Done = Page * PAGE_SIZE;

    memset(Expected, 0, sizeof(Expected));
    if (Done < CACHE_RAW_BYTES)
        memcpy(Expected, Cw.File.Data + Cw.Raw + Done,
               CACHE_RAW_BYTES - Done < PAGE_SIZE ? CACHE_RAW_BYTES - Done : PAGE_SIZE);
    CHECK(NT_SUCCESS(MiReadImageSegment(Cw.Image, (CACHE_FIRST + Page) * PAGE_SIZE, Buffer, PAGE_SIZE)));
    CHECK(memcmp(Buffer, Expected, PAGE_SIZE) == 0);
}

static void
CacheFault(ULONG64 Page)
{
    BOOLEAN InPage = FALSE;
    MI_FAULT_TRACE Trace = {0};

    CHECK(NT_SUCCESS(MiSegmentFaultInEx(Cw.Image, CACHE_FIRST + Page, CACHE_AHEAD, &InPage, &Trace)));
    CHECK(InPage);
    CHECK(Trace.Kind == MiSoftSubsection);
    CHECK(Trace.File == &Cw.File);
    CHECK(Trace.Offset == Cw.Raw + Page * PAGE_SIZE);
    CHECK(Trace.Bytes >= PAGE_SIZE && Trace.Bytes <= (CACHE_AHEAD + 1) * PAGE_SIZE);
    CHECK(Cw.Data == NULL || MI_ATOMIC_READ32(&Cw.Data->ReferenceCount) == 1);
    CHECK(CacheHas(Page));
}

static void
CacheHits(ULONG64 Raw)
{
    ULONG64 Page;

    CacheStart(Raw);
    CacheLoad(0, CACHE_PAGES);
    CacheForget();

    for (Page = 0; Page < CACHE_PAGES - 2; Page += 9)
    {
        CacheFault(Page);
        CHECK(!CacheHas(Page + 1));
        CacheExpect(Page);
    }
    CHECK(Cw.File.Reads == 0 && Cw.Clusters == 0);

    CacheFault(CACHE_PAGES - 2);
    CacheExpect(CACHE_PAGES - 2);
    CHECK(Cw.File.Reads == 0 && Cw.Clusters == 0);

    for (Page = 0; Page < CACHE_PAGES - 2; Page++)
        CacheExpect(Page);
    CHECK(Cw.File.Reads == 0 && Cw.Clusters == 0);
    CacheFinish();
}

static void
CacheMisses(ULONG64 Raw)
{
    ULONG Straddles = (Raw & (PAGE_SIZE - 1)) != 0;

    CacheStart(Raw);
    CacheLoad(20, 1);
    CacheForget();

    CacheFault(20);
    CHECK(Cw.File.Reads == 0 && Cw.Clusters == 0);
    CacheExpect(20);

    CacheFault(19 - Straddles);
    CHECK(Cw.File.Reads + Cw.ClusterPages == 1 + Straddles);
    CacheExpect(19 - Straddles);
    CacheExpect(19);

    CacheForget();
    CacheFault(21);
    CHECK(Cw.Clusters == 1 && Cw.ClusterPages == CACHE_AHEAD + 1);
    CacheExpect(21);
    CacheExpect(21 + CACHE_AHEAD);

    CacheForget();
    CacheLoad(8, 1);
    CacheForget();
    CacheFault(4);
    CHECK(Cw.Clusters == 1 && Cw.ClusterPages == 4);
    CHECK(CacheHas(7) && !CacheHas(8));
    CacheForget();
    CacheFault(8);
    CHECK(Cw.File.Reads == 0 && Cw.Clusters == 0);
    CacheExpect(8);
    CacheFinish();
}

static void
CacheHeader(void)
{
    UCHAR Buffer[0x400];

    CacheStart(PAGE_SIZE);
    CHECK(NT_SUCCESS(MiSegmentMakeResident(Cw.Data, 0, PAGE_SIZE)));
    CacheForget();
    CHECK(NT_SUCCESS(MiReadImageSegment(Cw.Image, 0, Buffer, sizeof(Buffer))));
    CHECK(Cw.File.Reads == 1);
    CHECK(memcmp(Buffer, Cw.File.Data, sizeof(Buffer)) == 0);
    CacheFinish();
}

static void
CacheShortData(void)
{
    ULONG64 Size = PAGE_SIZE + 10 * PAGE_SIZE + 0x200;
    MI_FILE_OPS Ops = TestFileOps;

    CacheStart(PAGE_SIZE);
    MiSegmentDereference(Cw.Data);
    CHECK(NT_SUCCESS(MiSegmentCreate(&Cw.World.System, MiSegmentDataFile, Size, MI_PROT_EXECUTE_READWRITE, &Ops,
                                     &Cw.File, NULL, 0, &Cw.Data)));
    CHECK(NT_SUCCESS(MiSegmentMakeResident(Cw.Data, 0, Size)));
    CacheForget();
    CacheFault(9);
    CHECK(Cw.File.Reads == 0 && Cw.Clusters == 0);
    CacheExpect(9);
    CacheFault(10);
    CHECK(Cw.Clusters == 1);
    CacheExpect(10);
    CacheFinish();
}

static void
CacheAbsent(void)
{
    CacheStart(PAGE_SIZE);
    MiSegmentDereference(Cw.Data);
    Cw.Data = NULL;
    CacheForget();
    CacheFault(3);
    CHECK(Cw.Lookups == 1);
    CHECK(Cw.Clusters == 1 && Cw.ClusterPages == CACHE_AHEAD + 1);
    CacheExpect(3);
    CacheFinish();
}

static void
CacheNewest(void)
{
    static UCHAR Buffer[PAGE_SIZE], Cached[PAGE_SIZE];

    CacheStart(PAGE_SIZE);
    CacheLoad(5, 1);
    memcpy(Cached, Cw.File.Data + Cw.Raw + 5 * PAGE_SIZE, PAGE_SIZE);
    memset(Cw.File.Data + Cw.Raw + 5 * PAGE_SIZE, 0x5A, PAGE_SIZE);
    CacheForget();
    CacheFault(2);
    CHECK(Cw.ClusterPages == 3 && !CacheHas(5));
    CacheFault(5);
    CHECK(NT_SUCCESS(MiReadImageSegment(Cw.Image, (CACHE_FIRST + 5) * PAGE_SIZE, Buffer, PAGE_SIZE)));
    CHECK(memcmp(Buffer, Cached, PAGE_SIZE) == 0);
    CacheFinish();
}

static void
CacheNoMemory(void)
{
    ULONG Held[CACHE_FRAMES], Count = 0, Frame;

    CacheStart(PAGE_SIZE);
    CacheLoad(7, 1);
    CacheForget();
    Cw.File.FailReads = TRUE;
    CacheFault(7);
    CacheExpect(7);
    CHECK(MiSegmentFaultIn(Cw.Image, CACHE_FIRST + CACHE_PAGES - 2, 0, NULL) == STATUS_IN_PAGE_ERROR);
    CHECK(MI_ATOMIC_READ32(&Cw.Data->ReferenceCount) == 1);
    while (Count < CACHE_FRAMES &&
           (Frame = MiPfnAllocatePage(&Cw.World.System.Pfn, TEST_ANY_FRAME)) != MI_FRAME_INVALID)
        Held[Count++] = Frame;
    CHECK(MiSegmentFaultIn(Cw.Image, CACHE_FIRST + 30, 0, NULL) == STATUS_NO_MEMORY);
    CHECK(MI_ATOMIC_READ32(&Cw.Data->ReferenceCount) == 1);
    while (Count != 0)
        MiPfnShareDecrement(&Cw.World.System.Pfn, Held[--Count], TRUE);
    Cw.File.FailReads = FALSE;
    CacheFinish();
}

static void
CacheLastReference(BOOLEAN Cached)
{
    BOOLEAN InPage = FALSE;

    CacheStart(PAGE_SIZE);
    Cw.World.System.UnusedSegmentLimit = 4;
    Cw.World.System.UnusedSegmentsExceeded = CacheExceeded;
    if (Cached)
        CacheLoad(3, 1);
    Cw.CloseInRead = TRUE;
    CHECK(NT_SUCCESS(MiSegmentFaultIn(Cw.Image, CACHE_FIRST + 3, 0, &InPage)));
    CHECK(InPage && CacheHas(3));
    CHECK(Cw.Data == NULL);
    CHECK(Cw.Closed == 0);
    CHECK(Cw.Wakeups == 1);
    CHECK(MiSegmentTrimUnused(&Cw.World.System) == 1);
    CHECK(Cw.Closed == 1);
    CHECK(Cw.World.System.UnusedSegmentCount == 0);
    Cw.World.System.UnusedSegmentLimit = 0;
    Cw.World.System.UnusedSegmentsExceeded = NULL;
    CacheExpect(3);
    CacheFinish();
}

void
TestImageCache(void)
{
    CacheHits(PAGE_SIZE);
    CacheHits(0x600);
    CacheMisses(PAGE_SIZE);
    CacheMisses(0x600);
    CacheHeader();
    CacheShortData();
    CacheAbsent();
    CacheNewest();
    CacheNoMemory();
    CacheLastReference(FALSE);
    CacheLastReference(TRUE);
}
