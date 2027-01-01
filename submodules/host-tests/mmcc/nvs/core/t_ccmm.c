/*
 * PROJECT:     ReactOS host-native tests
 * FILE:        submodules/host-tests/mmcc/nvs/core/t_ccmm.c
 * PURPOSE:     Cache and memory manager host-native integration tests
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include <unistd.h>
#include "mmharness.h"
#include <cc/include/ccengine.h>
#include <cc/api/ccnt.h>
#include <mm/include/miproc.h>

_Thread_local ULONG CcHostProcessor;
_Thread_local CC_HOST_EXCEPTION *CcHostException;
CC_CACHE CcNtCache;

typedef struct _CCMM_FILE
{
    TEST_WORLD *World;
    TEST_FILE File;
    PMI_SEGMENT Segment;
    CC_MAP Map;
    volatile LONG64 Views;
    volatile LONG Released;
    volatile LONG BlockWrites;
    volatile LONG WriteEntered;
    volatile LONG ReleaseWriter;
    volatile LONG CloseStarted;
    MI_READ_COMPLETION ReadCompletion[2];
    PVOID ReadContext[2];
    ULONG ReadCount;
    ULONG ClusterReads;
    ULONG ClusterPages;
    ULONG64 DataSize;
} CCMM_FILE;

typedef struct _CCMM_MOVE
{
    TEST_WORLD *World;
    ULONG Cpu;
    PUCHAR Buffer;
    ULONG64 BufferOffset;
    BOOLEAN ToCache;
} CCMM_MOVE;

static
NTSTATUS
CcmmMapView(PVOID Context, ULONG64 Offset, SIZE_T Length, PVOID *Base)
{
    CCMM_FILE *File = Context;
    ULONG64 Size = Length;
    ULONG64 Address = 0;
    NTSTATUS Status;

    Status = MiMapCacheView(File->Segment, &Address, Offset, &Size);
    if (NT_SUCCESS(Status))
    {
        *Base = (PVOID)(ULONG_PTR)Address;
        __sync_fetch_and_add(&File->Views, 1);
    }

    return Status;
}

static
VOID
CcmmUnmapView(PVOID Context, PVOID Base)
{
    CCMM_FILE *File = Context;

    CHECK(NT_SUCCESS(MiUnmapView(&File->World->System.SystemSpace, (ULONG64)(ULONG_PTR)Base)));
    __sync_fetch_and_add(&File->Views, -1);
}

static
BOOLEAN
CcmmIsResident(PVOID Context, ULONG64 Offset, ULONG Length)
{
    return MiSegmentIsResident(((CCMM_FILE *)Context)->Segment, Offset, Length);
}

static
NTSTATUS
CcmmMakeResident(PVOID Context, ULONG64 Offset, ULONG Length, ULONG64 ValidDataLength)
{
    return MiSegmentMakeResidentBeyond(((CCMM_FILE *)Context)->Segment, Offset, Length, ValidDataLength);
}

static
NTSTATUS
CcmmMarkDirty(PVOID Context, ULONG64 Offset, ULONG Length)
{
    return MiSegmentMarkDirty(((CCMM_FILE *)Context)->Segment, Offset, Length);
}

static
NTSTATUS
CcmmFlush(PVOID Context, ULONG64 Offset, ULONG Length)
{
    return MiSegmentFlush(((CCMM_FILE *)Context)->Segment, Offset, Length);
}

static
BOOLEAN
CcmmPurge(PVOID Context, ULONG64 Offset, ULONG64 Length)
{
    return MiSegmentPurge(((CCMM_FILE *)Context)->Segment, Offset, Length);
}

static
NTSTATUS
CcmmMakeViewResident(PVOID Context, PVOID Base, ULONG Length)
{
    CCMM_FILE *File = Context;
    ULONG64 Address = (ULONG64)(ULONG_PTR)Base;
    ULONG64 End = Address + Length;
    ULONG ReadAhead = MI_FAULT_READ_AHEAD();
    NTSTATUS Status = STATUS_SUCCESS;

    while (Address < End)
    {
        UCHAR Byte;

        MI_FAULT_READ_AHEAD() = (ULONG)(((End - 1) >> PAGE_SHIFT) - (Address >> PAGE_SHIFT));
        Status = MachineAccessMemory(&File->World->Machine, MiHostCpu, Address, &Byte, 1, MachineRead, FALSE);
        if (!NT_SUCCESS(Status))
            break;
        Address = (Address | (PAGE_SIZE - 1)) + 1;
    }
    MI_FAULT_READ_AHEAD() = ReadAhead;
    return Status;
}

static CC_BACKING_OPS CcmmOps =
{
    CcmmMapView, CcmmUnmapView, CcmmIsResident, CcmmMakeResident, CcmmMarkDirty, CcmmFlush, CcmmPurge, NULL, NULL,
    CcmmMakeViewResident
};

static
NTSTATUS
CcmmMove(PVOID Context, PVOID CacheAddress, ULONG64 FileOffset, ULONG Length)
{
    CCMM_MOVE *Move = Context;
    ULONG Attempt;
    NTSTATUS Status = STATUS_SUCCESS;

    for (Attempt = 0; Attempt < 100000; Attempt++)
    {
        Status = MachineAccessMemory(&Move->World->Machine, Move->Cpu, (ULONG64)(ULONG_PTR)CacheAddress,
                                     Move->Buffer + (FileOffset - Move->BufferOffset), Length,
                                     Move->ToCache ? MachineWrite : MachineRead, FALSE);
        if (Status != STATUS_NO_MEMORY)
            break;

        usleep(50);
    }

    return Status;
}

static volatile LONG64 CcmmMemoryWaits;

static
NTSTATUS
CcmmCopy(CCMM_FILE *File, ULONG64 Offset, ULONG Length, BOOLEAN ForWrite, CCMM_MOVE *Move)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Attempt;

    for (Attempt = 0; Attempt < 100000; Attempt++)
    {
        Status = CcCopyRange(&File->Map, Offset, Length, ForWrite, CcmmMove, Move, NULL);
        if (Status != STATUS_NO_MEMORY)
            break;

        __sync_fetch_and_add(&CcmmMemoryWaits, 1);
        usleep(50);
    }

    if (!NT_SUCCESS(Status) && getenv("MM_DEBUG"))
        fprintf(stderr, "copy status %x offset %llx length %x write %u\n", Status, Offset, Length, ForWrite);

    return Status;
}

static
NTSTATUS
CachedRead(CCMM_FILE *File, ULONG Cpu, ULONG64 Offset, PVOID Buffer, ULONG Length)
{
    CCMM_MOVE Move = { File->World, Cpu, Buffer, Offset, FALSE };

    return CcmmCopy(File, Offset, Length, FALSE, &Move);
}

static
NTSTATUS
CachedWrite(CCMM_FILE *File, ULONG Cpu, ULONG64 Offset, PVOID Buffer, ULONG Length)
{
    CCMM_MOVE Move = { File->World, Cpu, Buffer, Offset, TRUE };

    return CcmmCopy(File, Offset, Length, TRUE, &Move);
}

static PSECTION_OBJECT_POINTERS CcmmPointersFreedOnRelease;

static
void
CcmmFileRelease(PVOID Context)
{
    CCMM_FILE *File = CONTAINING_RECORD(Context, CCMM_FILE, File);

    MI_ATOMIC_ADD32(&File->Released, 1);
    if (CcmmPointersFreedOnRelease != NULL)
        memset(CcmmPointersFreedOnRelease, 0xC0, sizeof(*CcmmPointersFreedOnRelease));
}

static NTSTATUS
CcmmFileWrite(PVOID Context, ULONG64 Offset, ULONG Length, PVOID Buffer)
{
    CCMM_FILE *File = CONTAINING_RECORD(Context, CCMM_FILE, File);

    CHECK(MI_ATOMIC_READ32(&File->Released) == 0);
    if (MI_ATOMIC_READ32(&File->BlockWrites))
    {
        __atomic_store_n(&File->WriteEntered, 1, __ATOMIC_SEQ_CST);
        while (!MI_ATOMIC_READ32(&File->ReleaseWriter))
            sched_yield();
    }
    return TestFileOps.Write(Context, Offset, Length, Buffer);
}

static
void
CcmmFileCreate(CCMM_FILE *File, TEST_WORLD *World, PCC_CACHE Cache, ULONG64 Size)
{
    MI_FILE_OPS Ops = TestFileOps;

    memset(File, 0, sizeof(*File));
    File->World = World;
    FileCreate(&File->File, Size);
    Ops.Release = CcmmFileRelease;
    Ops.Write = CcmmFileWrite;
    CHECK(NT_SUCCESS(MiSegmentCreate(&World->System, MiSegmentDataFile, Size, MI_PROT_READWRITE, &Ops,
                                     &File->File, NULL, 0, &File->Segment)));
    CcMapInitialize(&File->Map, Cache, &CcmmOps, File, Size, Size, Size);
}

static
void
CcmmFileDestroy(CCMM_FILE *File)
{
    ULONG Flushed;

    CHECK(NT_SUCCESS(CcDirtyFlush(&File->Map, 0, File->File.Size, ~0u, &Flushed)));
    CHECK(CcMapUninitialize(&File->Map));
    CHECK(File->Views == 0);
    MiSegmentDereference(File->Segment);
    FileDestroy(&File->File);
}

static
NTSTATUS
CcmmRejectMove(PVOID Context, PVOID CacheAddress, ULONG64 FileOffset, ULONG Length)
{
    CCMM_FILE *File = Context;

    CHECK(MiSegmentIsResident(File->Segment, FileOffset, Length));
    return STATUS_UNEXPECTED_IO_ERROR;
}

static
void
CcmmExtendingCopy(void)
{
    TEST_WORLD World;
    CCMM_FILE File;
    CC_CACHE Cache;
    PUCHAR Data = malloc(PAGE_SIZE);
    PUCHAR Buffer = malloc(PAGE_SIZE);
    ULONG i;

    WorldCreate(&World, 256, 1, 100000);
    WorldAttach(&World, 0, NULL);
    CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 1024)));
    CcmmFileCreate(&File, &World, &Cache, 4 * PAGE_SIZE);
    File.Map.ValidDataLength = PAGE_SIZE + 17;
    memset(Data, 0x5A, PAGE_SIZE);
    CHECK(NT_SUCCESS(CachedWrite(&File, 0, 2 * PAGE_SIZE + 7, Data, PAGE_SIZE - 14)));
    CHECK(File.File.Reads == 0);
    CHECK(NT_SUCCESS(CachedRead(&File, 0, 2 * PAGE_SIZE, Buffer, PAGE_SIZE)));
    for (i = 0; i < PAGE_SIZE; i++)
        CHECK(Buffer[i] == (i < 7 || i >= PAGE_SIZE - 7 ? 0 : 0x5A));
    CHECK(NT_SUCCESS(CachedWrite(&File, 0, PAGE_SIZE + 31, Data, 1)));
    CHECK(File.File.Reads == 1);
    CHECK(NT_SUCCESS(CachedRead(&File, 0, PAGE_SIZE, Buffer, PAGE_SIZE)));
    CHECK(memcmp(Buffer, File.File.Data + PAGE_SIZE, 17) == 0);
    CHECK(Buffer[31] == 0x5A);
    CHECK(NT_SUCCESS(CcPrefetchRange(&File.Map, 3 * PAGE_SIZE, PAGE_SIZE)));
    CHECK(File.File.Reads == 2);
    CHECK(NT_SUCCESS(CachedRead(&File, 0, 3 * PAGE_SIZE, Buffer, PAGE_SIZE)));
    CHECK(memcmp(Buffer, File.File.Data + 3 * PAGE_SIZE, PAGE_SIZE) == 0);
    CHECK(NT_SUCCESS(CcDirtyFlush(&File.Map, 0, 4 * PAGE_SIZE, ~0u, NULL)));
    CcmmFileDestroy(&File);
    CcCacheUninitialize(&Cache);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
    free(Buffer);
    free(Data);
}

static
NTSTATUS
CcmmReadPages(PVOID Context, ULONG64 Offset, const ULONG *Frames, ULONG Count, PULONG Transferred)
{
    CCMM_FILE *File = CONTAINING_RECORD(Context, CCMM_FILE, File);
    ULONG64 End = File->DataSize != 0 ? File->DataSize : File->File.Size;
    ULONG Bytes = Count * PAGE_SIZE;
    ULONG i;

    if (Offset >= End)
        Bytes = 0;
    else if (End - Offset < Bytes)
        Bytes = (ULONG)(End - Offset);
    File->ClusterReads++;
    File->ClusterPages += Count;
    for (i = 0; i < Count; i++)
    {
        PVOID Buffer = MiArchMapFrame(Frames[i]);
        ULONG Done = Bytes > i * PAGE_SIZE ? Bytes - i * PAGE_SIZE : 0;

        if (Done > PAGE_SIZE)
            Done = PAGE_SIZE;
        memcpy(Buffer, File->File.Data + Offset + i * PAGE_SIZE, Done);
        memset((PUCHAR)Buffer + Done, 0xEE, PAGE_SIZE - Done);
        MiArchUnmapFrame(Buffer);
    }
    *Transferred = Bytes;
    return STATUS_SUCCESS;
}

/* A cached copy reads the pages it spans, not a fault cluster around them. */
static
void
CcmmCopyReadsSpannedPages(void)
{
    TEST_WORLD World;
    CCMM_FILE File;
    CC_CACHE Cache;
    PUCHAR Buffer = malloc(3 * PAGE_SIZE);

    WorldCreate(&World, 256, 1, 100000);
    WorldAttach(&World, 0, NULL);
    CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 1024)));
    CcmmFileCreate(&File, &World, &Cache, 32 * PAGE_SIZE);
    File.Segment->FileOps.ReadPages = CcmmReadPages;

    CHECK(NT_SUCCESS(CachedRead(&File, 0, 0, Buffer, 10)));
    CHECK(File.File.Reads == 1 && File.ClusterReads == 0);
    CHECK(memcmp(Buffer, File.File.Data, 10) == 0);
    CHECK(!MiSegmentIsResident(File.Segment, PAGE_SIZE, PAGE_SIZE));

    memset(Buffer, 0x3C, 10);
    CHECK(NT_SUCCESS(CachedWrite(&File, 0, 2 * PAGE_SIZE, Buffer, 10)));
    CHECK(File.File.Reads == 2 && File.ClusterReads == 0);
    CHECK(!MiSegmentIsResident(File.Segment, 3 * PAGE_SIZE, PAGE_SIZE));

    CHECK(NT_SUCCESS(CachedRead(&File, 0, 4 * PAGE_SIZE + 100, Buffer, 2 * PAGE_SIZE)));
    CHECK(File.File.Reads == 2 && File.ClusterReads == 1 && File.ClusterPages == 3);
    CHECK(memcmp(Buffer, File.File.Data + 4 * PAGE_SIZE + 100, 2 * PAGE_SIZE) == 0);
    CHECK(!MiSegmentIsResident(File.Segment, 7 * PAGE_SIZE, PAGE_SIZE));

    CcmmFileDestroy(&File);
    CcCacheUninitialize(&Cache);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
    free(Buffer);
}

/* A cluster reaching the end of the file is read once, and what lies past the end reads as zeros. */
static
void
CcmmCopyReadsTailCluster(void)
{
    TEST_WORLD World;
    CCMM_FILE File;
    CC_CACHE Cache;
    PUCHAR Buffer = malloc(2 * PAGE_SIZE);
    ULONG i;

    WorldCreate(&World, 256, 1, 100000);
    WorldAttach(&World, 0, NULL);
    CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 1024)));
    CcmmFileCreate(&File, &World, &Cache, 5 * PAGE_SIZE);
    File.Segment->FileOps.ReadPages = CcmmReadPages;
    File.DataSize = 3 * PAGE_SIZE + 1000;

    CHECK(NT_SUCCESS(CachedRead(&File, 0, 2 * PAGE_SIZE, Buffer, PAGE_SIZE + 1000)));
    CHECK(File.File.Reads == 0 && File.ClusterReads == 1 && File.ClusterPages == 2);
    CHECK(memcmp(Buffer, File.File.Data + 2 * PAGE_SIZE, PAGE_SIZE + 1000) == 0);

    CHECK(NT_SUCCESS(CachedRead(&File, 0, 3 * PAGE_SIZE, Buffer, PAGE_SIZE)));
    CHECK(File.File.Reads == 0 && File.ClusterReads == 1);
    CHECK(memcmp(Buffer, File.File.Data + 3 * PAGE_SIZE, 1000) == 0);
    for (i = 1000; i < PAGE_SIZE && Buffer[i] == 0; i++);
    CHECK(i == PAGE_SIZE);

    CcmmFileDestroy(&File);
    CcCacheUninitialize(&Cache);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
    free(Buffer);
}

static
void
CcmmFaultableCopy(void)
{
    TEST_WORLD World;
    CCMM_FILE File;
    CC_CACHE Cache;
    UCHAR Data[PAGE_SIZE + 19];
    PUCHAR Buffer = malloc(4 * PAGE_SIZE);
    PUCHAR Expected = malloc(4 * PAGE_SIZE);
    ULONG64 Offset = PAGE_SIZE - 7;
    BOOLEAN (*Resident)(PVOID, ULONG64, ULONG);
    NTSTATUS (*MakeResident)(PVOID, ULONG64, ULONG, ULONG64);

    WorldCreate(&World, 256, 1, 100000);
    World.Machine.StrictTlb = TRUE;
    WorldAttach(&World, 0, NULL);
    CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 1024)));
    CcmmFileCreate(&File, &World, &Cache, 4 * PAGE_SIZE);
    memcpy(Expected, File.File.Data, 4 * PAGE_SIZE);
    memset(Data, 0x5A, sizeof(Data));
    memcpy(Expected + Offset, Data, sizeof(Data));
    Resident = File.Map.Ops.IsResident;
    MakeResident = File.Map.Ops.MakeResident;
    File.Map.Ops.IsResident = NULL;
    File.Map.Ops.MakeResident = NULL;
    CHECK(CcCopyRange(&File.Map, Offset, sizeof(Data), TRUE, CcmmRejectMove, &File, NULL) ==
          STATUS_UNEXPECTED_IO_ERROR);
    CHECK(File.File.Reads == 3 && File.Map.DirtyPages == 0);
    CHECK(NT_SUCCESS(CachedWrite(&File, 0, Offset, Data, sizeof(Data))));
    CHECK(File.File.Reads == 3 && File.Map.DirtyPages == 3);
    CHECK(NT_SUCCESS(CcDirtyFlush(&File.Map, 0, 4 * PAGE_SIZE, ~0u, NULL)));
    CHECK(memcmp(File.File.Data, Expected, 4 * PAGE_SIZE) == 0);
    CHECK(NT_SUCCESS(CachedRead(&File, 0, 0, Buffer, 4 * PAGE_SIZE)));
    CHECK(memcmp(Buffer, Expected, 4 * PAGE_SIZE) == 0);
    CHECK(MiTrimAddressSpace(&World.System.SystemSpace, 64, TRUE) == 4);
    CHECK(NT_SUCCESS(CachedRead(&File, 0, 0, Buffer, 4 * PAGE_SIZE)));
    CHECK(memcmp(Buffer, Expected, 4 * PAGE_SIZE) == 0);
    File.Map.Ops.IsResident = Resident;
    File.Map.Ops.MakeResident = MakeResident;
    CHECK(CcMapUninitialize(&File.Map));
    CHECK(MiSegmentDereferenceAndClose(File.Segment));
    CHECK(File.Views == 0 && File.Released == 1);
    CcCacheUninitialize(&Cache);
    FileDestroy(&File.File);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
    free(Buffer);
    free(Expected);
}

static
void
CcmmBasic(void)
{
    static TEST_WORLD World;
    static CCMM_FILE File;
    CC_CACHE Cache;
    MI_ADDRESS_SPACE Process;
    const ULONG64 Size = 4 << 20;
    PUCHAR Buffer = malloc(Size);
    PUCHAR Shadow = malloc(Size);
    ULONG64 UserBase = 0;
    ULONG64 ViewSize = 0;
    ULONG64 Seed = 42;
    ULONG Flushed;
    ULONG i;

    WorldCreate(&World, 4096, 2, 1000000);
    World.Machine.StrictTlb = TRUE;
    WorldAttach(&World, 0, NULL);
    CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 100000)));
    CcmmFileCreate(&File, &World, &Cache, Size);
    memcpy(Shadow, File.File.Data, Size);

    CHECK(NT_SUCCESS(CachedRead(&File, 0, 0, Buffer, (ULONG)Size)));
    CHECK(memcmp(Buffer, Shadow, Size) == 0);
    CHECK(File.File.Reads == 1024);
    CHECK(NT_SUCCESS(CachedRead(&File, 0, 0x1234, Buffer, 0x80000)));
    CHECK(memcmp(Buffer, Shadow + 0x1234, 0x80000) == 0);
    CHECK(File.File.Reads == 1024);

    for (i = 0; i < 200; i++)
    {
        ULONG64 Offset = Rng(&Seed) % (Size - 0x5000);
        ULONG Length = (ULONG)(Rng(&Seed) % 0x5000) + 1;
        ULONG j;

        for (j = 0; j < Length; j++)
            Shadow[Offset + j] = (UCHAR)(Rng(&Seed) >> 11);

        CHECK(NT_SUCCESS(CachedWrite(&File, 0, Offset, Shadow + Offset, Length)));
    }

    CHECK(NT_SUCCESS(CachedRead(&File, 0, 0, Buffer, (ULONG)Size)));
    CHECK(memcmp(Buffer, Shadow, Size) == 0);
    CHECK(memcmp(File.File.Data, Shadow, Size) != 0);
    CHECK(CcDirtyQuery(&File.Map, 0, Size));

    CHECK(NT_SUCCESS(MiAddressSpaceCreate(&World.System, &Process)));
    WorldAttach(&World, 1, &Process);
    CHECK(NT_SUCCESS(MiMapView(&Process, File.Segment, &UserBase, 0, &ViewSize, MI_PROT_READWRITE, 0)));
    CHECK(NT_SUCCESS(UserRead(&World, 1, UserBase + 0x100000, Buffer, 0x20000)));
    CHECK(memcmp(Buffer, Shadow + 0x100000, 0x20000) == 0);
    Shadow[0x180000] ^= 0xFF;
    CHECK(NT_SUCCESS(UserWrite(&World, 1, UserBase + 0x180000, Shadow + 0x180000, 1)));
    CHECK(NT_SUCCESS(CachedRead(&File, 0, 0x180000, Buffer, 16)));
    CHECK(Buffer[0] == Shadow[0x180000]);
    CHECK(NT_SUCCESS(MiUnmapView(&Process, UserBase)));
    WorldAttach(&World, 1, NULL);
    MiAddressSpaceDestroy(&Process);

    CHECK(NT_SUCCESS(CcDirtyFlush(&File.Map, 0, Size, ~0u, &Flushed)));
    CHECK(Flushed != 0);
    CHECK(!CcDirtyQuery(&File.Map, 0, Size));
    while (MiWriteModifiedPages(&World.System, 4096) != 0)
        ;
    CHECK(NT_SUCCESS(MiSegmentFlush(File.Segment, 0, Size)));
    CHECK(memcmp(File.File.Data, Shadow, Size) == 0);

    File.File.Data[0x200000] ^= 0x55;
    Shadow[0x200000] ^= 0x55;
    CHECK(CcMapDetachViews(&File.Map, 0, (ULONG64)-1));
    CHECK(MiSegmentPurge(File.Segment, 0, 0));
    CHECK(NT_SUCCESS(CachedRead(&File, 0, 0x200000, Buffer, 16)));
    CHECK(Buffer[0] == Shadow[0x200000]);

    CHECK(CcCacheCheck(&Cache) == 0);
    CcmmFileDestroy(&File);
    CcCacheUninitialize(&Cache);
    MiFlushStaleViews(&World.System.SystemSpace);
    CHECK(MI_ATOMIC_READ64(&World.System.SystemSpace.PageTablePages) == World.WindowTables);
    MiPfnDrainCaches(&World.System.Pfn);
    CHECK(WorldCheck(&World) == 0);
    CHECK(MiPfnAvailablePages(&World.System.Pfn) == 4096 - WORLD_RESERVED_FRAMES - World.WindowPages);
    free(Buffer);
    free(Shadow);
    WorldDestroy(&World);
}

static
void
CcmmGrow(void)
{
    static TEST_WORLD World;
    static CCMM_FILE File;
    CC_CACHE Cache;
    const ULONG64 Backing = 1 << 20;
    const ULONG64 Grown = 0x31200;
    PUCHAR Buffer = malloc(Backing);
    ULONG Flushed;

    WorldCreate(&World, 1024, 1, 1000000);
    World.Machine.StrictTlb = TRUE;
    WorldAttach(&World, 0, NULL);
    CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 100000)));

    memset(&File, 0, sizeof(File));
    File.World = &World;
    FileCreate(&File.File, Backing);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, 0x5A, MI_PROT_READWRITE, &TestFileOps,
                                     &File.File, NULL, 0, &File.Segment)));
    CcMapInitialize(&File.Map, &Cache, &CcmmOps, &File, 0x5A, 0x5A, 0x5A);

    CHECK(NT_SUCCESS(CachedRead(&File, 0, 0, Buffer, 0x5A)));
    CHECK(memcmp(Buffer, File.File.Data, 0x5A) == 0);
    CHECK(File.Views == 1);

    CHECK(NT_SUCCESS(MiSegmentExtend(File.Segment, Grown)));
    CcMapSetSizes(&File.Map, Grown, Grown, Grown);

    CHECK(NT_SUCCESS(CachedRead(&File, 0, 0x4000, Buffer, (ULONG)(Grown - 0x4000))));
    CHECK(memcmp(Buffer, File.File.Data + 0x4000, Grown - 0x4000) == 0);
    CHECK(File.Views == 1);

    Buffer[0] = 0x77;
    CHECK(NT_SUCCESS(CachedWrite(&File, 0, 0x31000, Buffer, 1)));
    CHECK(NT_SUCCESS(CachedRead(&File, 0, 0x31000, Buffer + 1, 1)));
    CHECK(Buffer[1] == 0x77);

    CHECK(NT_SUCCESS(CcDirtyFlush(&File.Map, 0, Grown, ~0u, &Flushed)));
    CHECK(NT_SUCCESS(MiSegmentFlush(File.Segment, 0, Grown)));
    CHECK(File.File.Data[0x31000] == 0x77);

    CHECK(CcCacheCheck(&Cache) == 0);
    CcmmFileDestroy(&File);
    CcCacheUninitialize(&Cache);
    MiPfnDrainCaches(&World.System.Pfn);
    CHECK(WorldCheck(&World) == 0);
    free(Buffer);
    WorldDestroy(&World);
}

#if defined(TEST_LIGHT)
#define CCMM_THREADS     3
#define CCMM_ITERATIONS  300
#else
#define CCMM_THREADS     6
#define CCMM_ITERATIONS  4000
#endif
#define CCMM_FILES       3
#define CCMM_FILE_SIZE   (3 << 20)

typedef struct _CCMM_SHARED
{
    TEST_WORLD *World;
    CC_CACHE *Cache;
    CCMM_FILE Files[CCMM_FILES];
    PUCHAR Shadow[CCMM_FILES];
    volatile LONG Round;
    volatile LONG Stop;
} CCMM_SHARED;

typedef struct _CCMM_THREAD
{
    CCMM_SHARED *Shared;
    ULONG Index;
} CCMM_THREAD;

static
void *
CcmmWorker(void *Argument)
{
    CCMM_THREAD *Thread = Argument;
    CCMM_SHARED *Shared = Thread->Shared;
    ULONG64 Seed = 0xD1B54A32D192ED03ULL * (Thread->Index + 1);
    ULONG64 Stripe = CCMM_FILE_SIZE / CCMM_THREADS;
    PUCHAR Buffer = malloc(0x10000);
    ULONG i;

    MiHostCpu = Thread->Index;
    CcHostProcessor = Thread->Index;

    for (i = 0; i < CCMM_ITERATIONS; i++)
    {
        ULONG FileIndex = (ULONG)(Rng(&Seed) % CCMM_FILES);
        CCMM_FILE *File = &Shared->Files[FileIndex];
        PUCHAR Shadow = Shared->Shadow[FileIndex];
        ULONG Length = (ULONG)(Rng(&Seed) % 0x6000) + 1;
        ULONG64 Offset = Stripe * Thread->Index + Rng(&Seed) % (Stripe - Length);
        ULONG j;

        if (Rng(&Seed) & 1)
        {
            for (j = 0; j < Length; j++)
                Shadow[Offset + j] = (UCHAR)(Rng(&Seed) >> 13);

            CHECK(NT_SUCCESS(CachedWrite(File, Thread->Index, Offset, Shadow + Offset, Length)));
        }
        else
        {
            CHECK(NT_SUCCESS(CachedRead(File, Thread->Index, Offset, Buffer, Length)));
            CHECK(memcmp(Buffer, Shadow + Offset, Length) == 0);
        }
    }

    free(Buffer);
    return NULL;
}

static
void *
CcmmReclaimer(void *Argument)
{
    CCMM_SHARED *Shared = Argument;
    ULONG Round = 0;

    MiHostCpu = MACHINE_MAX_CPUS - 1;
    CcHostProcessor = MACHINE_MAX_CPUS - 1;

    while (!__atomic_load_n(&Shared->Stop, __ATOMIC_SEQ_CST))
    {
        PMI_SYSTEM System = &Shared->World->System;

        if (MiPfnAvailablePages(&System->Pfn) < 256)
            MiTrimAddressSpace(&System->SystemSpace, 128, (BOOLEAN)(Round & 1));

        MiWriteModifiedPages(System, 128);

        MI_ATOMIC_WRITE32(&Shared->Round, (LONG)++Round);
        sched_yield();
    }

    return NULL;
}

/* A flush waits for copies that wait for memory, so the thread that frees memory never flushes the cache. */
static
void *
CcmmLazyWriter(void *Argument)
{
    CCMM_SHARED *Shared = Argument;
    ULONG Pass = 0;

    MiHostCpu = MACHINE_MAX_CPUS - 2;
    CcHostProcessor = MACHINE_MAX_CPUS - 2;

    while (!__atomic_load_n(&Shared->Stop, __ATOMIC_SEQ_CST))
    {
        ULONG Flushed;

        if ((ULONG)MI_ATOMIC_READ32(&Shared->Round) >> 4 != Pass)
        {
            CcDirtyFlush(&Shared->Files[Pass % CCMM_FILES].Map, 0, CCMM_FILE_SIZE, 64, &Flushed);

            if ((Pass & 1) == 0)
                CcCacheTrim(Shared->Cache, 4);

            Pass++;
        }

        sched_yield();
    }

    return NULL;
}

static
void
CcmmSmp(void)
{
    static TEST_WORLD World;
    static CCMM_SHARED Shared;
    static CC_CACHE Cache;
    CCMM_THREAD Threads[CCMM_THREADS];
    pthread_t Workers[CCMM_THREADS];
    pthread_t Reclaimer;
    pthread_t LazyWriter;
    ULONG i;

    C_ASSERT(CCMM_THREADS <= MACHINE_MAX_CPUS - 2);
    memset(&Shared, 0, sizeof(Shared));
    WorldCreate(&World, 1536, MACHINE_MAX_CPUS, 1000000);
    World.Machine.StrictTlb = FALSE;
    CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 100000)));
    Shared.World = &World;
    Shared.Cache = &Cache;

    for (i = 0; i < CCMM_FILES; i++)
    {
        CcmmFileCreate(&Shared.Files[i], &World, &Cache, CCMM_FILE_SIZE);
        Shared.Shadow[i] = malloc(CCMM_FILE_SIZE);
        memcpy(Shared.Shadow[i], Shared.Files[i].File.Data, CCMM_FILE_SIZE);
    }

    pthread_create(&Reclaimer, NULL, CcmmReclaimer, &Shared);
    pthread_create(&LazyWriter, NULL, CcmmLazyWriter, &Shared);
    for (i = 0; i < CCMM_THREADS; i++)
    {
        Threads[i].Shared = &Shared;
        Threads[i].Index = i;
        pthread_create(&Workers[i], NULL, CcmmWorker, &Threads[i]);
    }

    for (i = 0; i < CCMM_THREADS; i++)
        pthread_join(Workers[i], NULL);

    __atomic_store_n(&Shared.Stop, 1, __ATOMIC_SEQ_CST);
    pthread_join(LazyWriter, NULL);
    pthread_join(Reclaimer, NULL);

    printf("  ccmm: faults %lld repurposed %lld file reads %lld writes %lld memory waits %lld\n",
           (LONG64)World.Machine.Faults, (LONG64)World.System.Pfn.Repurposed, (LONG64)Shared.Files[0].File.Reads,
           (LONG64)Shared.Files[0].File.Writes, (LONG64)CcmmMemoryWaits);

    MiHostCpu = 0;
    CHECK(CcCacheCheck(&Cache) == 0);

    for (i = 0; i < CCMM_FILES; i++)
    {
        PUCHAR Data;

        CHECK(NT_SUCCESS(CcDirtyFlush(&Shared.Files[i].Map, 0, CCMM_FILE_SIZE, ~0u, NULL)));
        CHECK(CcMapUninitialize(&Shared.Files[i].Map));
        MiSegmentDereference(Shared.Files[i].Segment);
        Data = Shared.Files[i].File.Data;
        CHECK(memcmp(Data, Shared.Shadow[i], CCMM_FILE_SIZE) == 0);
        FileDestroy(&Shared.Files[i].File);
        free(Shared.Shadow[i]);
    }

    CcCacheUninitialize(&Cache);
    CHECK(IsListEmpty(&World.System.SegmentList));
    MiFlushStaleViews(&World.System.SystemSpace);
    CHECK(MI_ATOMIC_READ64(&World.System.SystemSpace.PageTablePages) == World.WindowTables);
    MiPfnDrainCaches(&World.System.Pfn);
    CHECK(WorldCheck(&World) == 0);
    CHECK(MiPfnListCount(&World.System.Pfn, MiPageModified) == 0);
    CHECK(MiPfnAvailablePages(&World.System.Pfn) == 1536 - WORLD_RESERVED_FRAMES - World.WindowPages);
    WorldDestroy(&World);
}

static void *
CcmmCloseWorker(void *Context)
{
    PCC_NT_MAP NtMap = Context;
    CCMM_FILE *File = NtMap->FileObject->FsContext;

    WorldAttach(File->World, 1, NULL);
    __atomic_store_n(&File->CloseStarted, 1, __ATOMIC_SEQ_CST);
    CcNtDestroyMap(NtMap);
    return NULL;
}

static void *
CcmmWriteWorker(void *Context)
{
    CCMM_FILE *File = Context;

    WorldAttach(File->World, 2, NULL);
    CHECK(MiWriteModifiedPages(&File->World->System, 1) == 1);
    return NULL;
}

static
NTSTATUS
CcmmNtMakeViewResident(PVOID Context, PVOID Base, ULONG Length)
{
    PCC_NT_MAP NtMap = Context;

    return CcmmMakeViewResident(NtMap->FileObject->FsContext, Base, Length);
}

static void
CcmmNtClose(ULONG64 FileSize, BOOLEAN PendingWrite, BOOLEAN DirtyPinned)
{
    static TEST_WORLD World;
    CCMM_FILE File;
    CC_CACHE Cache;
    FILE_OBJECT Object = { .References = 1, .FsContext = &File };
    MI_CONTROL_AREA Control;
    KEVENT Event = { .Context = &File };
    PCC_NT_MAP NtMap = calloc(1, sizeof(*NtMap));
    CCMM_MOVE Move = { &World, 0, NULL, 0, TRUE };
    UCHAR Data[16] = { 1, 2, 3, 4 };
    UCHAR Tail[sizeof(Data)];

    WorldCreate(&World, 256, 3, 10000);
    World.System.UnusedSegmentLimit = 4;
    CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 1024)));
    CcmmFileCreate(&File, &World, &Cache, PAGE_SIZE * 3);
    memcpy(Tail, File.File.Data + PAGE_SIZE * 2, sizeof(Tail));
    CHECK(CcMapUninitialize(&File.Map));
    Control.Segment = File.Segment;
    NtMap->Control = &Control;
    NtMap->FileObject = &Object;
    NtMap->UninitializeEvent = &Event;
    CcMapInitialize(&NtMap->Map, &Cache, &CcNtBackingOps, NtMap, PAGE_SIZE * 3, PAGE_SIZE * 3, PAGE_SIZE * 3);
    NtMap->Map.Ops.MakeViewResident = CcmmNtMakeViewResident;
    Move.Buffer = Data;
    CHECK(NT_SUCCESS(CcCopyRange(&NtMap->Map, 0, sizeof(Data), TRUE, CcmmMove, &Move, NULL)));
    Move.BufferOffset = PAGE_SIZE * 2;
    CHECK(NT_SUCCESS(CcCopyRange(&NtMap->Map, PAGE_SIZE * 2, sizeof(Data), TRUE, CcmmMove, &Move, NULL)));
    if (DirtyPinned)
    {
        PCC_BCB Bcb;
        BOOLEAN Created;

        CHECK(NT_SUCCESS(CcBcbAcquire(&NtMap->Map, 0, sizeof(Data), TRUE, FALSE, &Bcb, &Created)));
        CHECK(NT_SUCCESS(CcBcbSetDirty(Bcb, 42)));
        CcBcbDereference(Bcb);
        CHECK(!IsListEmpty(&NtMap->Map.BcbList));
    }
    CcDirtyDiscard(&NtMap->Map, FileSize, (ULONG64)-1);
    CcMapSetSizes(&NtMap->Map, PAGE_SIZE * 3, FileSize, FileSize);
    if (PendingWrite)
    {
        pthread_t Writer, Closer;
        double Deadline = NowSeconds() + 2.0;

        CHECK(CcMapDetachViews(&NtMap->Map, 0, (ULONG64)-1));
        __atomic_store_n(&File.BlockWrites, 1, __ATOMIC_SEQ_CST);
        pthread_create(&Writer, NULL, CcmmWriteWorker, &File);
        while (!MI_ATOMIC_READ32(&File.WriteEntered) && NowSeconds() < Deadline)
            sched_yield();
        CHECK(MI_ATOMIC_READ32(&File.WriteEntered) == 1);
        pthread_create(&Closer, NULL, CcmmCloseWorker, NtMap);
        while (!MI_ATOMIC_READ32(&File.CloseStarted) && NowSeconds() < Deadline)
            sched_yield();
        CHECK(MI_ATOMIC_READ32(&File.CloseStarted) == 1);
        CHECK(MI_ATOMIC_READ32(&Event.State) == 0);
        CHECK(MI_ATOMIC_READ32(&File.Released) == 0);
        __atomic_store_n(&File.ReleaseWriter, 1, __ATOMIC_SEQ_CST);
        pthread_join(Writer, NULL);
        pthread_join(Closer, NULL);
        CHECK(File.File.Writes == 1);
    }
    else
    {
        CcNtDestroyMap(NtMap);
        CHECK((File.File.Writes == 0) == (FileSize == 0 && !DirtyPinned));
        CHECK(File.File.Writes == (FileSize == 0 ? (DirtyPinned ? 1 : 0) : FileSize > PAGE_SIZE * 2 ? 2 : 1));
        if (FileSize != 0 || DirtyPinned)
            CHECK(memcmp(File.File.Data, Data, sizeof(Data)) == 0);
        if (FileSize <= PAGE_SIZE * 2)
            CHECK(memcmp(File.File.Data + PAGE_SIZE * 2, Tail, sizeof(Tail)) == 0);
    }
    CHECK(Event.State == 1 && Object.References == 0);
    CHECK(File.Released == 1);
    CHECK(MiWriteModifiedPages(&World.System, 256) == 0);
    CHECK(World.System.UnusedSegmentCount == 0);
    MiSegmentPurgeUnused(&World.System, ~0u);
    CcCacheUninitialize(&Cache);
    FileDestroy(&File.File);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
}

static VOID
CcmmCloseDuringUnmap(PVOID Context, PVOID Base)
{
    PCC_NT_MAP NtMap = Context;
    CCMM_FILE *File = NtMap->FileObject->FsContext;

    CHECK(MiHostIrql == 0);
    if (!File->CloseStarted)
    {
        File->CloseStarted = TRUE;
        CHECK(NtMap->Map.ReclaimsInProgress == 1);
        CcNtDestroyMap(NtMap);
        CHECK(NtMap->Map.ReclaimsDraining);
        CHECK(NtMap->UninitializeEvent->State == 0);
        CHECK(NtMap->FileObject->References == 1);
        CHECK(File->Released == 0);
        CHECK(CcCacheTrim(NtMap->Map.Cache, 1) == 0);
    }
    CcNtBackingOps.UnmapView(Context, Base);
    CHECK(File->Released == 0);
}

static void
CcmmNtCloseReclaim(BOOLEAN Trim)
{
    TEST_WORLD World;
    CCMM_FILE File, Other;
    CC_CACHE Cache;
    FILE_OBJECT Object = { .References = 1, .FsContext = &File };
    MI_CONTROL_AREA Control;
    KEVENT Event = { .Context = &File };
    PCC_NT_MAP NtMap = calloc(1, sizeof(*NtMap));
    CC_VIEW_RANGE Range;
    ULONG i;

    WorldCreate(&World, 256, 1, 10000);
    WorldAttach(&World, 0, NULL);
    CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 1024)));
    CcmmFileCreate(&File, &World, &Cache, (ULONG64)Cache.ViewCount * CC_VIEW_SIZE);
    CcmmFileCreate(&Other, &World, &Cache, PAGE_SIZE);
    CHECK(CcMapUninitialize(&File.Map));
    Control.Segment = File.Segment;
    NtMap->Control = &Control;
    NtMap->FileObject = &Object;
    NtMap->UninitializeEvent = &Event;
    CcMapInitialize(&NtMap->Map, &Cache, &CcNtBackingOps, NtMap,
                    File.File.Size, File.File.Size, File.File.Size);
    NtMap->Map.Ops.UnmapView = CcmmCloseDuringUnmap;
    for (i = 0; i < Cache.ViewCount; i++)
    {
        CHECK(NT_SUCCESS(CcViewAcquire(&NtMap->Map, (ULONG64)i * CC_VIEW_SIZE, 1, &Range)));
        CcViewRelease(&Range);
    }
    CHECK(File.Segment->MappedViews == (LONG)Cache.ViewCount);
    if (Trim)
        CHECK(CcCacheTrim(&Cache, 1) == 1);
    else
    {
        CHECK(NT_SUCCESS(CcViewAcquire(&Other.Map, 0, 1, &Range)));
        CcViewRelease(&Range);
    }
    CHECK(File.CloseStarted && File.Released == 1);
    CHECK(Event.State == 1 && Object.References == 0);
    CcmmFileDestroy(&Other);
    CHECK(CcCacheCheck(&Cache) == 0);
    CcCacheUninitialize(&Cache);
    WorldExpectClean(&World, 256);
    FileDestroy(&File.File);
    WorldDestroy(&World);
}

static void
CcmmTruncation(void)
{
    TEST_WORLD World;
    CCMM_FILE File;
    CC_CACHE Cache;
    CC_NT_MAP NtMap = {0};
    FILE_OBJECT Object = { .FsContext = &File };
    MI_CONTROL_AREA Control;
    SECTION_OBJECT_POINTERS Pointers = { .DataSectionObject = &Control };
    LARGE_INTEGER Size = { .QuadPart = PAGE_SIZE };
    MI_ADDRESS_SPACE Process, Child;
    CC_VIEW_RANGE Range;
    UCHAR Data = 42;
    CCMM_MOVE Move = { &World, 0, &Data, 0, TRUE };
    ULONG64 Base = 0, ViewSize = PAGE_SIZE, Conflict;

    WorldCreate(&World, 256, 1, 10000);
    WorldAttach(&World, 0, NULL);
    CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 1024)));
    CcmmFileCreate(&File, &World, &Cache, 3 * PAGE_SIZE);
    CHECK(CcMapUninitialize(&File.Map));
    Control.Segment = File.Segment;
    NtMap.Control = &Control;
    NtMap.FileObject = &Object;
    CcMapInitialize(&NtMap.Map, &Cache, &CcNtBackingOps, &NtMap, File.File.Size, File.File.Size, File.File.Size);
    NtMap.Map.Ops.MakeViewResident = CcmmNtMakeViewResident;
    CHECK(NT_SUCCESS(CcCopyRange(&NtMap.Map, 0, 1, TRUE, CcmmMove, &Move, NULL)));
    Move.ToCache = FALSE;
    CHECK(NT_SUCCESS(CcCopyRange(&NtMap.Map, 0, 1, FALSE, CcmmMove, &Move, NULL)));
    CHECK(Data == 42);
    CHECK(NT_SUCCESS(CcViewAcquire(&NtMap.Map, 0, 1, &Range)));
    CHECK(File.Segment->MappedViews == 1 && File.Segment->TruncationViews == 0);
    CHECK(MmCanFileBeTruncated(&Pointers, &Size));
    CcViewRelease(&Range);
    CHECK(File.Segment->MappedViews == 1);
    CHECK(MmCanFileBeTruncated(&Pointers, &Size));
    CHECK(MmCanFileBeTruncated(&Pointers, NULL));
    CHECK(MiCanFileBeDeleted(&Pointers));

    ProcessCreate(&World, &Process);
    ProcessCreate(&World, &Child);
    CHECK(NT_SUCCESS(MiMapView(&Process, File.Segment, &Base, 0, &ViewSize, MI_PROT_READONLY, 0)));
    CHECK(File.Segment->TruncationViews == 1);
    CHECK(!MmCanFileBeTruncated(&Pointers, &Size));
    CHECK(!MmCanFileBeTruncated(&Pointers, NULL));
    CHECK(!MiCanFileBeDeleted(&Pointers));
    Size.QuadPart = File.File.Size;
    CHECK(MmCanFileBeTruncated(&Pointers, &Size));
    CHECK(!MiCanFileBeDeleted(&Pointers));
    Conflict = Base;
    CHECK(MiMapView(&Process, File.Segment, &Conflict, 0, &ViewSize, MI_PROT_READONLY, 0) == STATUS_CONFLICTING_ADDRESSES);
    CHECK(File.Segment->TruncationViews == 1);
    CHECK(NT_SUCCESS(MiCloneAddressSpace(&Process, &Child)));
    CHECK(File.Segment->TruncationViews == 2);
    CHECK(NT_SUCCESS(MiUnmapView(&Process, Base)));
    Size.QuadPart = PAGE_SIZE;
    CHECK(!MmCanFileBeTruncated(&Pointers, &Size));
    ProcessDestroy(&World, &Child);
    ProcessDestroy(&World, &Process);
    CHECK(File.Segment->TruncationViews == 0);
    CHECK(MmCanFileBeTruncated(&Pointers, &Size));
    WorldAttach(&World, 0, NULL);
    Base = 0;
    CHECK(NT_SUCCESS(MiMapView(&World.System.SystemSpace, File.Segment, &Base, 0, &ViewSize, MI_PROT_READONLY, 0)));
    CHECK(!MmCanFileBeTruncated(&Pointers, &Size));
    CHECK(NT_SUCCESS(MiUnmapView(&World.System.SystemSpace, Base)));
    CHECK(MmCanFileBeTruncated(&Pointers, &Size));
    Pointers.ImageSectionObject = &Control;
    CHECK(!MmCanFileBeTruncated(&Pointers, &Size));
    Pointers.ImageSectionObject = NULL;
    File.Segment->SectionObjects = 1;
    CHECK(!MmCanFileBeTruncated(&Pointers, &Size));
    CHECK(!MmCanFileBeTruncated(&Pointers, NULL));
    CHECK(!MiCanFileBeDeleted(&Pointers));
    Size.QuadPart = File.File.Size;
    CHECK(MmCanFileBeTruncated(&Pointers, &Size));
    Size.QuadPart = PAGE_SIZE;
    File.Segment->SectionObjects = 0;
    CHECK(MmCanFileBeTruncated(&Pointers, &Size));
    CHECK(MiCanFileBeDeleted(&Pointers));
    CHECK(NT_SUCCESS(CcDirtyFlush(&NtMap.Map, 0, File.File.Size, ~0u, NULL)));
    CHECK(CcMapUninitialize(&NtMap.Map));
    CHECK(File.Segment->MappedViews == 0 && File.Segment->TruncationViews == 0);
    CHECK(MiSegmentDereferenceAndClose(File.Segment));
    CcCacheUninitialize(&Cache);
    WorldExpectClean(&World, 256);
    FileDestroy(&File.File);
    WorldDestroy(&World);
}

static void
CcmmLockedTruncation(BOOLEAN Write, BOOLEAN Changed, BOOLEAN System)
{
    TEST_WORLD World;
    CCMM_FILE File;
    CC_CACHE Cache;
    MI_CONTROL_AREA Control;
    SECTION_OBJECT_POINTERS Pointers = { .DataSectionObject = &Control };
    LARGE_INTEGER Shorter = { .QuadPart = PAGE_SIZE }, Tail = { .QuadPart = 3 * PAGE_SIZE - 1 };
    LARGE_INTEGER Same = { .QuadPart = 3 * PAGE_SIZE }, Longer = { .QuadPart = 5 * PAGE_SIZE };
    MI_ADDRESS_SPACE Process;
    PMI_ADDRESS_SPACE Space;
    ULONG64 Base = 0, ViewSize = 3 * PAGE_SIZE;
    MI_FRAME_NUMBER First, Second, Failed[4];
    UCHAR Byte = 'M';

    WorldCreate(&World, 256, 1, 10000);
    WorldAttach(&World, 0, NULL);
    CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 1024)));
    CcmmFileCreate(&File, &World, &Cache, 3 * PAGE_SIZE);
    Control.Segment = File.Segment;
    ProcessCreate(&World, &Process);
    Space = System ? &World.System.SystemSpace : &Process;
    CHECK(NT_SUCCESS(MiMapView(Space, File.Segment, &Base, 0, &ViewSize, MI_PROT_READWRITE, 0)));
    WorldAttach(&World, 0, &Process);
    if (Changed && !System)
        CHECK(NT_SUCCESS(UserWrite(&World, 0, Base + 2 * PAGE_SIZE, &Byte, 1)));

    if (!System)
        CHECK(!NT_SUCCESS(MiLockPages(Space, Base, 4, TRUE, Write, Failed)));
    CHECK(NT_SUCCESS(MiLockPages(Space, Base + 2 * PAGE_SIZE, 1, !System, Write, &First)));
    CHECK(NT_SUCCESS(MiLockPages(Space, Base + 2 * PAGE_SIZE, 1, !System, Write, &Second)));
    CHECK(First == Second);
    CHECK(!MmCanFileBeTruncated(&Pointers, &Shorter));
    CHECK(NT_SUCCESS(MiUnmapView(Space, Base)));
    CHECK(File.Segment->TruncationViews == 0);

    CHECK(MmCanFileBeTruncated(&Pointers, &Same));
    CHECK(MmCanFileBeTruncated(&Pointers, &Longer));
    CHECK(MmCanFileBeTruncated(&Pointers, &Tail) == !Write);
    CHECK(MiCanFileBeDeleted(&Pointers) == !Write);
    MiUnlockFrames(&World.System, &First, 1, Write);
    CHECK(MmCanFileBeTruncated(&Pointers, &Tail) == !Write);
    CHECK(MmCanFileBeTruncated(&Pointers, &Shorter) == !Write);
    CHECK(MmCanFileBeTruncated(&Pointers, NULL) == !Write);
    CHECK(MiCanFileBeDeleted(&Pointers) == !Write);
    MiUnlockFrames(&World.System, &Second, 1, Write);
    CHECK(MiCanFileBeDeleted(&Pointers));
    CHECK(MmCanFileBeTruncated(&Pointers, &Shorter));

    WorldAttach(&World, 0, NULL);
    ProcessDestroy(&World, &Process);
    CcmmFileDestroy(&File);
    CHECK(CcCacheCheck(&Cache) == 0);
    CcCacheUninitialize(&Cache);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
}

static void
CcmmPurgeWhileWriteLocked(void)
{
    TEST_WORLD World;
    CCMM_FILE File;
    CC_CACHE Cache;
    MI_CONTROL_AREA Control;
    SECTION_OBJECT_POINTERS Pointers = { .DataSectionObject = &Control };
    LARGE_INTEGER Shorter = { .QuadPart = PAGE_SIZE };
    MI_ADDRESS_SPACE Process;
    ULONG64 Base = 0, ViewSize = 3 * PAGE_SIZE;
    MI_FRAME_NUMBER Old, New;

    WorldCreate(&World, 256, 1, 10000);
    WorldAttach(&World, 0, NULL);
    CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 1024)));
    CcmmFileCreate(&File, &World, &Cache, 3 * PAGE_SIZE);
    Control.Segment = File.Segment;
    ProcessCreate(&World, &Process);
    CHECK(NT_SUCCESS(MiMapView(&Process, File.Segment, &Base, 0, &ViewSize, MI_PROT_READWRITE, 0)));
    WorldAttach(&World, 0, &Process);
    CHECK(NT_SUCCESS(MiLockPages(&Process, Base, 1, TRUE, TRUE, &Old)));
    CHECK(NT_SUCCESS(MiUnmapView(&Process, Base)));

    /* the page leaves the file while it is locked: its lock no longer concerns the file */
    CHECK(MiSegmentPurge(File.Segment, 0, 0));
    CHECK(MmCanFileBeTruncated(&Pointers, &Shorter));

    Base = 0;
    CHECK(NT_SUCCESS(MiMapView(&Process, File.Segment, &Base, 0, &ViewSize, MI_PROT_READWRITE, 0)));
    CHECK(NT_SUCCESS(MiLockPages(&Process, Base, 1, TRUE, TRUE, &New)));
    CHECK(New != Old);
    CHECK(NT_SUCCESS(MiUnmapView(&Process, Base)));
    MiUnlockFrames(&World.System, &Old, 1, TRUE);
    CHECK(!MmCanFileBeTruncated(&Pointers, &Shorter));
    MiUnlockFrames(&World.System, &New, 1, TRUE);
    CHECK(MmCanFileBeTruncated(&Pointers, &Shorter));

    WorldAttach(&World, 0, NULL);
    ProcessDestroy(&World, &Process);
    CcmmFileDestroy(&File);
    CHECK(CcCacheCheck(&Cache) == 0);
    CcCacheUninitialize(&Cache);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
}

static NTSTATUS
CcmmReadAsync(PVOID Context, ULONG64 Offset, ULONG Frame, PVOID Buffer,
              MI_READ_COMPLETION Completion, PVOID CompletionContext)
{
    CCMM_FILE *File = CONTAINING_RECORD(Context, CCMM_FILE, File);
    ULONG Index = File->ReadCount++;

    CHECK(Index < RTL_NUMBER_OF(File->ReadCompletion));
    memcpy(Buffer, File->File.Data + Offset, PAGE_SIZE);
    File->ReadCompletion[Index] = Completion;
    File->ReadContext[Index] = CompletionContext;
    return STATUS_PENDING;
}

static void
CcmmNtCloseRead(NTSTATUS ReadStatus, BOOLEAN WithEvent, BOOLEAN Concurrent)
{
    TEST_WORLD World;
    CCMM_FILE File;
    CC_CACHE Cache;
    FILE_OBJECT Object = { .References = 1, .FsContext = &File };
    MI_CONTROL_AREA Control;
    KEVENT Event = { .Context = &File };
    PCC_NT_MAP NtMap = calloc(1, sizeof(*NtMap));
    pthread_t Closer;
    ULONG i;

    WorldCreate(&World, 256, 2, 10000);
    World.System.UnusedSegmentLimit = 4;
    CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 1024)));
    CcmmFileCreate(&File, &World, &Cache, 2 * PAGE_SIZE);
    CHECK(CcMapUninitialize(&File.Map));
    File.Segment->FileOps.ReadAsync = CcmmReadAsync;
    Control.Segment = File.Segment;
    NtMap->Control = &Control;
    NtMap->FileObject = &Object;
    NtMap->UninitializeEvent = WithEvent ? &Event : NULL;
    CcMapInitialize(&NtMap->Map, &Cache, &CcNtBackingOps, NtMap, 2 * PAGE_SIZE, 2 * PAGE_SIZE, 2 * PAGE_SIZE);
    CHECK(NT_SUCCESS(CcNtBackingOps.Prefetch(NtMap, 0, 2 * PAGE_SIZE)));
    CHECK(File.ReadCount == 2 && File.Segment->PendingReadCount == 2);
    if (Concurrent)
    {
        double Deadline = NowSeconds() + 2.0;

        CHECK(pthread_create(&Closer, NULL, CcmmCloseWorker, NtMap) == 0);
        while (!MI_ATOMIC_READ32(&File.CloseStarted) && NowSeconds() < Deadline)
            sched_yield();
        CHECK(MI_ATOMIC_READ32(&File.CloseStarted) == 1);
    }
    else
    {
        CcNtDestroyMap(NtMap);
        CHECK(Event.State == 0 && Object.References == 1 && File.Released == 0);
    }
    for (i = 0; i < File.ReadCount; i++)
    {
        File.ReadCompletion[i](File.ReadContext[i], ReadStatus);
        if (!Concurrent && i + 1 < File.ReadCount)
            CHECK(Event.State == 0 && Object.References == 1 && File.Released == 0);
    }
    if (Concurrent)
        CHECK(pthread_join(Closer, NULL) == 0);
    CHECK(Event.State == WithEvent && Object.References == 0);
    CHECK(File.Released == (WithEvent || !NT_SUCCESS(ReadStatus)));
    CHECK(World.System.UnusedSegmentCount == (!WithEvent && NT_SUCCESS(ReadStatus)));
    if (!WithEvent && File.Released == 0)
    {
        CHECK(MiSegmentTryReference(File.Segment));
        CHECK(World.System.UnusedSegmentCount == 0);
        CHECK(File.Segment->ReferenceCount == 1);
        CHECK(NT_SUCCESS(MiSegmentMakeResident(File.Segment, 0, PAGE_SIZE)));
        CHECK(MiSegmentDereferenceAndClose(File.Segment));
        CHECK(File.Released == 1);
    }
    MiSegmentPurgeUnused(&World.System, ~0u);
    CcCacheUninitialize(&Cache);
    FileDestroy(&File.File);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
}

static void
CcmmNtPinExtent(void)
{
    static const ULONG64 Offsets[] = {0, CC_VIEW_SIZE + PAGE_SIZE, 2 * CC_VIEW_SIZE + PAGE_SIZE};
    static TEST_WORLD World;
    CCMM_FILE File = { .World = &World };
    CC_CACHE Cache;
    FILE_OBJECT Object = { .References = 1, .FsContext = &File };
    MI_CONTROL_AREA Control;
    KEVENT Event = { .Context = &File };
    PCC_NT_MAP NtMap = calloc(1, sizeof(*NtMap));
    MI_FILE_OPS Ops = TestFileOps;
    UCHAR Data[4 * PAGE_SIZE];
    CCMM_MOVE Move = { &World, 0, Data, 0, TRUE };
    ULONG i;

    WorldCreate(&World, 512, 1, 10000);
    CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 1024)));
    FileCreate(&File.File, 3 * CC_VIEW_SIZE);
    Ops.Release = CcmmFileRelease;
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, 512, MI_PROT_READWRITE,
                                     &Ops, &File.File, NULL, 0, &File.Segment)));
    Control.Segment = File.Segment;
    NtMap->Control = &Control;
    NtMap->FileObject = &Object;
    NtMap->UninitializeEvent = &Event;
    NtMap->PinAccess = TRUE;
    CcMapInitialize(&NtMap->Map, &Cache, &CcNtBackingOps, NtMap, 512, 496, 496);
    memset(Data, 0xBD, sizeof(Data));

    for (i = 0; i < RTL_NUMBER_OF(Offsets); i++)
    {
        ULONG Length = i == 0 ? sizeof(Data) : PAGE_SIZE;
        PCC_BCB Bcb;
        BOOLEAN Created;
        NTSTATUS Status = CcBcbAcquire(&NtMap->Map, Offsets[i], Length, TRUE, FALSE, &Bcb, &Created);

        CHECK(NT_SUCCESS(Status));
        CHECK(NtMap->Map.FileSize == 496 && NtMap->Map.ValidDataLength == 496);
        CHECK(NtMap->Map.SectionSize >= Offsets[i] + Length);
        CHECK((ULONG64)File.Segment->SizeInBytes >= Offsets[i] + Length);
        if (!NT_SUCCESS(Status))
            continue;
        if ((ULONG64)File.Segment->SizeInBytes >= Offsets[i] + Length)
        {
            CHECK(NT_SUCCESS(CcBcbMakeResident(Bcb, FALSE)));
            Move.BufferOffset = Offsets[i];
            CHECK(NT_SUCCESS(CcmmMove(&Move, CcBcbAddress(Bcb, Offsets[i]), Offsets[i], Length)));
            CHECK(NT_SUCCESS(CcBcbSetDirty(Bcb, 0)));
        }
        CcBcbDereference(Bcb);
    }

    CcDirtyDiscard(&NtMap->Map, 0, (ULONG64)-1);
    CcMapSetSizes(&NtMap->Map, NtMap->Map.SectionSize, 0, 0);
    CcNtDestroyMap(NtMap);
    CHECK(File.File.Writes == 6);
    CHECK(memcmp(File.File.Data, Data, sizeof(Data)) == 0);
    for (i = 1; i < RTL_NUMBER_OF(Offsets); i++)
        CHECK(memcmp(File.File.Data + Offsets[i], Data, PAGE_SIZE) == 0);
    CHECK(Event.State == 1 && Object.References == 0 && File.Released == 1);
    CHECK(MiWriteModifiedPages(&World.System, 512) == 0);
    CcCacheUninitialize(&Cache);
    FileDestroy(&File.File);
    WorldExpectClean(&World, 512);
    WorldDestroy(&World);
}

static void
CcmmNtDirty(void)
{
    TEST_WORLD World;
    CCMM_FILE File;
    CC_CACHE Cache;
    MI_CONTROL_AREA Control;
    CC_NT_MAP NtMap = {0};
    CC_VIEW_RANGE Range;
    UCHAR Data[16 * PAGE_SIZE];
    CCMM_MOVE Move = { &World, 0, Data, 0, TRUE };
    ULONG64 Raises;
    LONG64 Invalidations;

    WorldCreate(&World, 512, 1, 10000);
    CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 1024)));
    CcmmFileCreate(&File, &World, &Cache, sizeof(Data));
    CHECK(CcMapUninitialize(&File.Map));
    Control.Segment = File.Segment;
    NtMap.Control = &Control;
    CcMapInitialize(&NtMap.Map, &Cache, &CcNtBackingOps, &NtMap, sizeof(Data), sizeof(Data), sizeof(Data));
    CHECK(NT_SUCCESS(CcViewAcquire(&NtMap.Map, 0, sizeof(Data), &Range)));
    memset(Data, 0x6C, sizeof(Data));
    CHECK(NT_SUCCESS(CcmmMove(&Move, Range.Address, 0, sizeof(Data))));
    Raises = MiHostIrqlRaises;
    Invalidations = World.Machine.TlbInvalidations;
    CHECK(NT_SUCCESS(CcDirtyMark(&NtMap.Map, 0, sizeof(Data))));
    CHECK(MiHostIrqlRaises <= Raises + 1);
    CHECK(World.Machine.TlbInvalidations == Invalidations);
    CHECK(NT_SUCCESS(CcDirtyFlush(&NtMap.Map, 0, sizeof(Data), ~0u, NULL)));
    CHECK(memcmp(File.File.Data, Data, sizeof(Data)) == 0);
    CHECK(File.File.Writes == 16);

    memset(Data, 0xA9, sizeof(Data));
    CHECK(NT_SUCCESS(CcmmMove(&Move, Range.Address, 0, sizeof(Data))));
    CHECK(NT_SUCCESS(CcDirtyMark(&NtMap.Map, 0, sizeof(Data))));
    CHECK(NT_SUCCESS(CcDirtyFlush(&NtMap.Map, 0, sizeof(Data), ~0u, NULL)));
    CHECK(memcmp(File.File.Data, Data, sizeof(Data)) == 0 && File.File.Writes == 32);
    CHECK(MiTrimAddressSpace(&World.System.SystemSpace, 32, TRUE) != 0);
    CHECK(NT_SUCCESS(CcDirtyMark(&NtMap.Map, 0, sizeof(Data))));
    CHECK(NT_SUCCESS(CcDirtyFlush(&NtMap.Map, 0, sizeof(Data), ~0u, NULL)));
    CHECK(memcmp(File.File.Data, Data, sizeof(Data)) == 0 && File.File.Writes == 48);
    CcViewRelease(&Range);
    CHECK(CcMapUninitialize(&NtMap.Map));
    CHECK(MiSegmentDereferenceAndClose(File.Segment));
    CcCacheUninitialize(&Cache);
    FileDestroy(&File.File);
    WorldExpectClean(&World, 512);
    WorldDestroy(&World);
}

typedef struct _CCMM_DIRTY_BENCH
{
    PCC_MAP Map;
    ULONG Cpu;
    volatile LONG *Ready;
    volatile LONG *Go;
    volatile LONG *Stop;
    ULONG64 Calls;
} CCMM_DIRTY_BENCH;

static void *
CcmmDirtyBenchWorker(void *Context)
{
    CCMM_DIRTY_BENCH *Thread = Context;

    MiHostCpu = Thread->Cpu;
    CcHostProcessor = Thread->Cpu;
    MI_ATOMIC_ADD32(Thread->Ready, 1);
    while (!MI_ATOMIC_READ32(Thread->Go))
        sched_yield();
    while (!MI_ATOMIC_READ32(Thread->Stop))
    {
        if (!NT_SUCCESS(CcDirtyMark(Thread->Map, 0, 16 * PAGE_SIZE)))
            abort();
        Thread->Calls++;
    }
    return NULL;
}

void
TestBenchCcDirty(void)
{
    ULONG Count;

    for (Count = 1; Count <= MACHINE_MAX_CPUS; Count *= 2)
    {
        TEST_WORLD World;
        CCMM_FILE Files[MACHINE_MAX_CPUS];
        MI_CONTROL_AREA Controls[MACHINE_MAX_CPUS];
        CC_NT_MAP Maps[MACHINE_MAX_CPUS] = {0};
        CC_VIEW_RANGE Ranges[MACHINE_MAX_CPUS];
        CCMM_DIRTY_BENCH Threads[MACHINE_MAX_CPUS] = {0};
        pthread_t Workers[MACHINE_MAX_CPUS];
        CC_CACHE Cache;
        UCHAR Data[16 * PAGE_SIZE];
        CCMM_MOVE Move = { &World, 0, Data, 0, TRUE };
        volatile LONG Ready = 0, Go = 0, Stop = 0;
        ULONG64 Calls = 0;
        double Start, Elapsed;
        ULONG i;

        WorldCreate(&World, 2048, Count, 100000);
        CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 100000)));
        memset(Data, 0xC3, sizeof(Data));
        for (i = 0; i < Count; i++)
        {
            CcmmFileCreate(&Files[i], &World, &Cache, sizeof(Data));
            CHECK(CcMapUninitialize(&Files[i].Map));
            Controls[i].Segment = Files[i].Segment;
            Maps[i].Control = &Controls[i];
            CcMapInitialize(&Maps[i].Map, &Cache, &CcNtBackingOps, &Maps[i], sizeof(Data), sizeof(Data), sizeof(Data));
            CHECK(NT_SUCCESS(CcViewAcquire(&Maps[i].Map, 0, sizeof(Data), &Ranges[i])));
            CHECK(NT_SUCCESS(CcmmMove(&Move, Ranges[i].Address, 0, sizeof(Data))));
            CHECK(NT_SUCCESS(CcDirtyMark(&Maps[i].Map, 0, sizeof(Data))));
            Threads[i].Map = &Maps[i].Map;
            Threads[i].Cpu = i;
            Threads[i].Ready = &Ready;
            Threads[i].Go = &Go;
            Threads[i].Stop = &Stop;
            CHECK(pthread_create(&Workers[i], NULL, CcmmDirtyBenchWorker, &Threads[i]) == 0);
        }
        while (MI_ATOMIC_READ32(&Ready) != (LONG)Count)
            sched_yield();
        Start = NowSeconds();
        MI_ATOMIC_ADD32(&Go, 1);
        while (NowSeconds() - Start < 0.6)
            sched_yield();
        MI_ATOMIC_ADD32(&Stop, 1);
        for (i = 0; i < Count; i++)
        {
            CHECK(pthread_join(Workers[i], NULL) == 0);
            Calls += Threads[i].Calls;
        }
        Elapsed = NowSeconds() - Start;
        printf("cc_dirty_64k threads=%u calls_per_sec=%.0f\n", Count, Calls / Elapsed);
        for (i = 0; i < Count; i++)
        {
            CHECK(NT_SUCCESS(CcDirtyFlush(&Maps[i].Map, 0, sizeof(Data), ~0u, NULL)));
            CcViewRelease(&Ranges[i]);
            CHECK(CcMapUninitialize(&Maps[i].Map));
            CHECK(MiSegmentDereferenceAndClose(Files[i].Segment));
            FileDestroy(&Files[i].File);
        }
        CcCacheUninitialize(&Cache);
        WorldExpectClean(&World, 2048);
        WorldDestroy(&World);
    }
}

LONG
KeSetEvent(KEVENT *Event, LONG Increment, BOOLEAN Wait)
{
    CCMM_FILE *File = Event->Context;

    CHECK(File->Released == 1);
    CHECK(File->Views == 0);
    CHECK(MiPfnListCount(&File->World->System.Pfn, MiPageModified) == 0);
    __atomic_store_n(&Event->State, 1, __ATOMIC_SEQ_CST);
    return 0;
}


_Noreturn VOID
ExRaiseStatus(NTSTATUS Status)
{
    if (CcHostException != NULL)
    {
        CcHostException->Status = Status;
        longjmp(CcHostException->Jump, 1);
    }
    fprintf(stderr, "unexpected Cc status %x\n", (ULONG)Status);
    abort();
}

static TEST_WORLD *Cc3ControlWorld;

NTSTATUS
MiCreateDataControlArea(PFILE_OBJECT FileObject, ULONG64 Size, PMI_CONTROL_AREA *ControlOut)
{
    PMI_CONTROL_AREA Control = MiReferenceDataControlArea(FileObject->SectionObjectPointer);
    NTSTATUS Status;

    if (Control != NULL)
    {
        Status = MiSegmentExtend(Control->Segment, Size);
        CHECK(NT_SUCCESS(Status));
        *ControlOut = Control;
        return Status;
    }

    Control = calloc(1, sizeof(*Control));
    if (Control == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Control->FileObject = FileObject;
    Status = MiSegmentCreate(&Cc3ControlWorld->System, MiSegmentDataFile, Size, MI_PROT_EXECUTE_READWRITE,
                             &TestFileOps, FileObject->FsContext, NULL, 0, &Control->Segment);
    if (!NT_SUCCESS(Status))
    {
        free(Control);
        return Status;
    }

    FileObject->SectionObjectPointer->DataSectionObject = Control;
    *ControlOut = Control;
    return STATUS_SUCCESS;
}

#define Cc3HostRaiseStatus 1

VOID
ObDereferenceObject(PVOID Object)
{
    PFILE_OBJECT File = Object;

    CHECK(File->References-- > 0);
}

VOID
MiDereferenceControlArea(PMI_CONTROL_AREA Control)
{
    MiSegmentDereference(Control->Segment);
}

static
BOOLEAN
CcmmPointersIntact(PSECTION_OBJECT_POINTERS Pointers)
{
    return (ULONG_PTR)Pointers->ImageSectionObject != (ULONG_PTR)0xC0C0C0C0C0C0C0C0ULL;
}

BOOLEAN
MmFlushImageSection(PSECTION_OBJECT_POINTERS Pointers, ULONG Type)
{
    CHECK(Type == MmFlushForWrite);
    CHECK(Pointers != CcmmPointersFreedOnRelease || CcmmPointersIntact(Pointers));
    return Pointers->ImageSectionObject == NULL;
}

PMI_CONTROL_AREA
MiReferenceDataControlArea(PSECTION_OBJECT_POINTERS Pointers)
{
    PMI_CONTROL_AREA Control = Pointers->DataSectionObject;

    return Control != NULL && MiSegmentTryReference(Control->Segment) ? Control : NULL;
}

static
void
CcmmCachedReopen(BOOLEAN Purge)
{
    TEST_WORLD World;
    CCMM_FILE File;
    CC_CACHE Cache;
    FILE_OBJECT Object = { .References = 1, .FsContext = &File };
    MI_CONTROL_AREA Control;
    PCC_NT_MAP NtMap = calloc(1, sizeof(*NtMap));
    SECTION_OBJECT_POINTERS Pointers = { .DataSectionObject = &Control, .SharedCacheMap = NtMap };
    UCHAR Data[PAGE_SIZE];
    CCMM_MOVE Move = { &World, 0, Data, 0, FALSE };
    ULONG Reads;

    WorldCreate(&World, 256, 1, 10000);
    World.System.UnusedSegmentLimit = 4;
    WorldAttach(&World, 0, NULL);
    CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 1024)));
    CcmmFileCreate(&File, &World, &Cache, sizeof(Data));
    CHECK(CcMapUninitialize(&File.Map));
    Control.Segment = File.Segment;
    NtMap->Control = &Control;
    NtMap->Pointers = &Pointers;
    NtMap->FileObject = &Object;
    NtMap->ReferenceCount = 1;
    CcNtLinkMap(NtMap);
    CcMapInitialize(&NtMap->Map, &Cache, &CcNtBackingOps, NtMap, sizeof(Data), sizeof(Data), sizeof(Data));
    NtMap->Map.Ops.MakeViewResident = CcmmNtMakeViewResident;
    NtMap->Map.OpenCount = 1;
    CHECK(NT_SUCCESS(CcCopyRange(&NtMap->Map, 0, sizeof(Data), FALSE, CcmmMove, &Move, NULL)));
    CHECK(memcmp(Data, File.File.Data, sizeof(Data)) == 0);
    Reads = File.File.Reads;
    NtMap->Map.OpenCount = 0;
    CcNtDereferenceMap(NtMap);
    CHECK(Pointers.SharedCacheMap == NtMap && Object.References == 1 && File.Released == 0);
    CHECK(File.Segment->MappedViews == 1 && NtMap->ReferenceCount == 0);
    CHECK(CcNtReferenceMap(&Pointers) == NtMap);
    NtMap->Map.OpenCount = 1;
    CcNtDereferenceMap(NtMap);
    CcNtExpireClosedMaps();
    CHECK(Pointers.SharedCacheMap == NtMap && File.Segment->MappedViews == 1);
    CHECK(NT_SUCCESS(CcCopyRange(&NtMap->Map, 0, sizeof(Data), FALSE, CcmmMove, &Move, NULL)));
    CHECK(memcmp(Data, File.File.Data, sizeof(Data)) == 0 && File.File.Reads == Reads);
    CHECK(CcNtReferenceMap(&Pointers) == NtMap);
    NtMap->Map.OpenCount = 0;
    CcNtDereferenceMap(NtMap);
    if (Purge)
        CHECK(CcPurgeCacheSection(&Pointers, NULL, 0, UNINITIALIZE_CACHE_MAPS));
    else
        CcNtExpireClosedMaps();
    CHECK(Pointers.SharedCacheMap == NULL && CcNtIsMapTableEmpty());
    CHECK(Object.References == 0 && File.Released == Purge);
    MiSegmentPurgeUnused(&World.System, ~0u);
    CHECK(File.Released == 1);
    CcCacheUninitialize(&Cache);
    WorldExpectClean(&World, 256);
    FileDestroy(&File.File);
    WorldDestroy(&World);
}

static
void
CcmmClosedWithoutFrames(void)
{
    TEST_WORLD World;
    CCMM_FILE File;
    CC_CACHE Cache;
    FILE_OBJECT Object = { .References = 1, .FsContext = &File };
    MI_CONTROL_AREA Control;
    PCC_NT_MAP NtMap = calloc(1, sizeof(*NtMap));
    SECTION_OBJECT_POINTERS Pointers = { .DataSectionObject = &Control, .SharedCacheMap = NtMap };

    WorldCreate(&World, 256, 1, 10000);
    World.System.UnusedSegmentLimit = 4;
    WorldAttach(&World, 0, NULL);
    CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 1024)));
    CcmmFileCreate(&File, &World, &Cache, PAGE_SIZE);
    CHECK(CcMapUninitialize(&File.Map));
    Control.Segment = File.Segment;
    NtMap->Control = &Control;
    NtMap->Pointers = &Pointers;
    NtMap->FileObject = &Object;
    NtMap->ReferenceCount = 1;
    CcNtLinkMap(NtMap);
    CcMapInitialize(&NtMap->Map, &Cache, &CcNtBackingOps, NtMap, PAGE_SIZE, PAGE_SIZE, PAGE_SIZE);
    NtMap->Map.Ops.MakeViewResident = CcmmNtMakeViewResident;
    CHECK(!MiSegmentHoldsFrames(File.Segment));
    CcNtDereferenceMap(NtMap);
    CHECK(Pointers.SharedCacheMap == NULL && CcNtIsMapTableEmpty());
    CHECK(Object.References == 0 && File.Released == 1);
    CHECK(World.System.UnusedSegmentCount == 0);
    CcCacheUninitialize(&Cache);
    WorldExpectClean(&World, 256);
    FileDestroy(&File.File);
    WorldDestroy(&World);
}

static
void
CcmmPurgeCached(ULONG Flags, BOOLEAN Partial)
{
    TEST_WORLD World;
    CCMM_FILE File;
    CC_CACHE Cache;
    FILE_OBJECT Object = { .References = 1, .FsContext = &File };
    MI_CONTROL_AREA Control;
    PCC_NT_MAP NtMap = calloc(1, sizeof(*NtMap));
    SECTION_OBJECT_POINTERS Pointers = { .DataSectionObject = &Control, .SharedCacheMap = NtMap };
    LARGE_INTEGER Offset = { .QuadPart = PAGE_SIZE };
    UCHAR Data[2 * PAGE_SIZE];
    CCMM_MOVE Move = { &World, 0, Data, 0, TRUE };
    ULONG64 Base = 0, Size = PAGE_SIZE;
    UCHAR Byte;
    BOOLEAN Close = (BOOLEAN)(Flags != 0 && !Partial);

    WorldCreate(&World, 256, 1, 10000);
    World.System.UnusedSegmentLimit = 4;
    WorldAttach(&World, 0, NULL);
    CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 1024)));
    CcmmFileCreate(&File, &World, &Cache, sizeof(Data));
    CHECK(CcMapUninitialize(&File.Map));
    Control.Segment = File.Segment;
    NtMap->Control = &Control;
    NtMap->FileObject = &Object;
    NtMap->ReferenceCount = 1;
    CcMapInitialize(&NtMap->Map, &Cache, &CcNtBackingOps, NtMap, sizeof(Data), sizeof(Data), sizeof(Data));
    NtMap->Map.Ops.MakeViewResident = CcmmNtMakeViewResident;
    CHECK(NT_SUCCESS(MiMapView(&World.System.SystemSpace, File.Segment, &Base, 0, &Size, MI_PROT_READONLY, 0)));
    CHECK(NT_SUCCESS(MachineAccessMemory(&World.Machine, 0, Base, &Byte, 1, MachineRead, FALSE)));
    CHECK(!CcPurgeCacheSection(&Pointers, NULL, 0, UNINITIALIZE_CACHE_MAPS));
    CHECK(!NtMap->PurgeOnClose);
    CHECK(NT_SUCCESS(MiUnmapView(&World.System.SystemSpace, Base)));
    memset(Data, 0xA7, sizeof(Data));
    CHECK(NT_SUCCESS(CcCopyRange(&NtMap->Map, 0, sizeof(Data), TRUE, CcmmMove, &Move, NULL)));
    CHECK(CcPurgeCacheSection(&Pointers, Partial ? &Offset : NULL, 0, Flags));
    CHECK(NtMap->PurgeOnClose == Close);
    CcNtDestroyMap(NtMap);
    CHECK(Object.References == 0 && File.Released == !Partial);
    CHECK(World.System.UnusedSegmentCount == Partial);
    CHECK(File.File.Writes == Partial);
    if (Partial)
        CHECK(memcmp(File.File.Data, Data, PAGE_SIZE) == 0);
    MiSegmentPurgeUnused(&World.System, ~0u);
    CHECK(File.Released == 1);
    CcCacheUninitialize(&Cache);
    WorldExpectClean(&World, 256);
    FileDestroy(&File.File);
    WorldDestroy(&World);
}

static
void
CcmmPurgePartialPage(void)
{
    TEST_WORLD World;
    CCMM_FILE File;
    CC_CACHE Cache;
    FILE_OBJECT Object = { .References = 1, .FsContext = &File };
    MI_CONTROL_AREA Control;
    PCC_NT_MAP NtMap = calloc(1, sizeof(*NtMap));
    SECTION_OBJECT_POINTERS Pointers = { .DataSectionObject = &Control, .SharedCacheMap = NtMap };
    LARGE_INTEGER Offset = { .QuadPart = PAGE_SIZE + 512 };
    UCHAR Data[2 * PAGE_SIZE];
    CCMM_MOVE Move = { &World, 0, Data, 0, FALSE };

    WorldCreate(&World, 256, 1, 10000);
    World.System.UnusedSegmentLimit = 4;
    WorldAttach(&World, 0, NULL);
    CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 1024)));
    CcmmFileCreate(&File, &World, &Cache, sizeof(Data));
    CHECK(CcMapUninitialize(&File.Map));
    Control.Segment = File.Segment;
    NtMap->Control = &Control;
    NtMap->FileObject = &Object;
    NtMap->ReferenceCount = 1;
    CcMapInitialize(&NtMap->Map, &Cache, &CcNtBackingOps, NtMap, sizeof(Data), sizeof(Data), sizeof(Data));
    NtMap->Map.Ops.MakeViewResident = CcmmNtMakeViewResident;

    CHECK(NT_SUCCESS(CcCopyRange(&NtMap->Map, 0, sizeof(Data), FALSE, CcmmMove, &Move, NULL)));
    CHECK(memcmp(Data, File.File.Data, sizeof(Data)) == 0);
    memset(File.File.Data + Offset.QuadPart, 0x5C, 512);
    CHECK(CcPurgeCacheSection(&Pointers, &Offset, 512, 0));
    memset(Data, 0, sizeof(Data));
    CHECK(NT_SUCCESS(CcCopyRange(&NtMap->Map, 0, sizeof(Data), FALSE, CcmmMove, &Move, NULL)));
    CHECK(memcmp(Data, File.File.Data, sizeof(Data)) == 0);
    CHECK(File.File.Writes == 0);

    CcNtDestroyMap(NtMap);
    CHECK(Object.References == 0);
    MiSegmentPurgeUnused(&World.System, ~0u);
    CHECK(File.Released == 1);
    CcCacheUninitialize(&Cache);
    WorldExpectClean(&World, 256);
    FileDestroy(&File.File);
    WorldDestroy(&World);
}

static
void
CcmmPurgeWithoutCache(void)
{
    TEST_WORLD World;
    CCMM_FILE File;
    CC_CACHE Cache;
    MI_CONTROL_AREA Control;
    SECTION_OBJECT_POINTERS Pointers = { .DataSectionObject = &Control };
    LARGE_INTEGER Offset = { .QuadPart = PAGE_SIZE };
    ULONG64 Base = 0, Size = PAGE_SIZE;
    UCHAR Byte;

    WorldCreate(&World, 256, 1, 10000);
    World.System.UnusedSegmentLimit = 4;
    WorldAttach(&World, 0, NULL);
    CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 1024)));
    CcmmFileCreate(&File, &World, &Cache, 3 * PAGE_SIZE);
    CHECK(CcMapUninitialize(&File.Map));
    Control.Segment = File.Segment;
    CHECK(NT_SUCCESS(MiMapView(&World.System.SystemSpace, File.Segment, &Base, 0, &Size, MI_PROT_READONLY, 0)));
    CHECK(NT_SUCCESS(MachineAccessMemory(&World.Machine, 0, Base, &Byte, 1, MachineRead, FALSE)));
    MiSegmentDereference(File.Segment);
    CHECK(!CcPurgeCacheSection(&Pointers, NULL, 0, 0));
    CHECK(File.Released == 0 && File.Segment->MappedViews == 1);
    CHECK(NT_SUCCESS(MachineAccessMemory(&World.Machine, 0, Base, &Byte, 1, MachineRead, FALSE)));
    CHECK(NT_SUCCESS(MiUnmapView(&World.System.SystemSpace, Base)));
    CHECK(World.System.UnusedSegmentCount == 1);
    CHECK(CcPurgeCacheSection(&Pointers, &Offset, PAGE_SIZE, 0));
    CHECK(File.Released == 0 && World.System.UnusedSegmentCount == 1);
    CcmmPointersFreedOnRelease = &Pointers;
    CHECK(CcPurgeCacheSection(&Pointers, NULL, 0, 0));
    CcmmPointersFreedOnRelease = NULL;
    CHECK(File.Released == 1 && World.System.UnusedSegmentCount == 0);
    if (File.Released == 0)
        CHECK(MiSegmentPurgeUnused(&World.System, 1) == 1);
    CcCacheUninitialize(&Cache);
    WorldExpectClean(&World, 256);
    FileDestroy(&File.File);
    WorldDestroy(&World);
}


typedef struct _CCMM_FILE_MAP_RACE_TEST
{
    TEST_WORLD World;
    TEST_FILE File;
    FILE_OBJECT Object;
    SECTION_OBJECT_POINTERS Pointers;
    PCC_NT_MAP NtMap;
    PCC_NT_MAP LookupMap;
    volatile LONG ArmHook;
    volatile LONG LookupAtRacePoint;
    volatile LONG ReleaseLookup;
    volatile LONG LookupDone;
    volatile LONG CloseDestroyed;
    volatile LONG LockedAtReference;
    volatile LONG UseAfterFreeWindow;
} CCMM_FILE_MAP_RACE_TEST;

static CCMM_FILE_MAP_RACE_TEST CcmmFileMapRace;

BOOLEAN
CcHostAtomicAdd32VetoHook(volatile LONG *Value, LONG Delta)
{
    CCMM_FILE_MAP_RACE_TEST *Race = &CcmmFileMapRace;

    if (!MI_ATOMIC_READ32(&Race->ArmHook) || Race->NtMap == NULL ||
        Value != &Race->NtMap->ReferenceCount || Delta != 1)
        return FALSE;

    MI_ATOMIC_WRITE32(&Race->LockedAtReference, CcNtMapBucket(&Race->Pointers)->Lock.Held);
    MI_ATOMIC_WRITE32(&Race->LookupAtRacePoint, 1);
    if (MI_ATOMIC_READ32(&Race->LockedAtReference))
        return FALSE;

    while (!MI_ATOMIC_READ32(&Race->ReleaseLookup))
        sched_yield();

    if (!MI_ATOMIC_READ32(&Race->CloseDestroyed))
        return FALSE;
    MI_ATOMIC_WRITE32(&Race->UseAfterFreeWindow, 1);
    return TRUE;
}

static
void *
CcmmFileMapLookupWorker(void *Argument)
{
    CCMM_FILE_MAP_RACE_TEST *Race = Argument;
    PCC_NT_MAP NtMap;

    MiHostCpu = 0;
    CcHostProcessor = 0;
    NtMap = CcNtReferenceFileMap(&Race->Object);
    Race->LookupMap = NtMap;
    if (NtMap != NULL && !MI_ATOMIC_READ32(&Race->UseAfterFreeWindow))
        CcNtDereferenceMap(NtMap);
    MI_ATOMIC_WRITE32(&Race->LookupDone, 1);
    return NULL;
}

static
void
CcmmFileMapLookupRacesUninitialize(void)
{
    CCMM_FILE_MAP_RACE_TEST *Race = &CcmmFileMapRace;
    CACHE_MANAGER_CALLBACKS Callbacks;
    CC_FILE_SIZES Sizes;
    pthread_t Lookup;

    memset(Race, 0, sizeof(*Race));
    memset(&Callbacks, 0, sizeof(Callbacks));
    WorldCreate(&Race->World, 256, 1, 10000);
    Race->World.System.UnusedSegmentLimit = 4;
    WorldAttach(&Race->World, 0, NULL);
    Cc3ControlWorld = &Race->World;
    FileCreate(&Race->File, 4ULL * PAGE_SIZE);
    CHECK(NT_SUCCESS(CcCacheInitialize(&CcNtCache, CC_MIN_VIEWS, 1024)));

    Race->Object.SectionObjectPointer = &Race->Pointers;
    Race->Object.References = 1;
    Race->Object.FsContext = &Race->File;
    Sizes.AllocationSize.QuadPart = 4LL * PAGE_SIZE;
    Sizes.FileSize.QuadPart = 4LL * PAGE_SIZE;
    Sizes.ValidDataLength.QuadPart = 4LL * PAGE_SIZE;
    CcInitializeCacheMap(&Race->Object, &Sizes, FALSE, &Callbacks, NULL);
    Race->NtMap = Race->Pointers.SharedCacheMap;
    CHECK(Race->NtMap != NULL);
    CHECK(Race->NtMap->ReferenceCount == 0);
    CHECK(Race->NtMap->Map.OpenCount == 1);
    CHECK(Race->Object.References == 2);

    MI_ATOMIC_WRITE32(&Race->ArmHook, 1);
    CHECK(pthread_create(&Lookup, NULL, CcmmFileMapLookupWorker, Race) == 0);
    while (!MI_ATOMIC_READ32(&Race->LookupAtRacePoint))
        sched_yield();
    MI_ATOMIC_WRITE32(&Race->ArmHook, 0);

    CHECK(CcUninitializeCacheMap(&Race->Object, NULL, NULL));
    {
        PCC_NT_MAP_BUCKET Bucket = CcNtMapBucket(&Race->Pointers);
        KIRQL OldIrql;

        CC_LOCK_ACQUIRE(&Bucket->Lock, &OldIrql);
        MI_ATOMIC_WRITE32(&Race->CloseDestroyed, Race->Pointers.SharedCacheMap == NULL);
        CC_LOCK_RELEASE(&Bucket->Lock, OldIrql);
    }
    MI_ATOMIC_WRITE32(&Race->ReleaseLookup, 1);
    CHECK(pthread_join(Lookup, NULL) == 0);
    CHECK(MI_ATOMIC_READ32(&Race->LookupDone) == 1);
    CHECK(MI_ATOMIC_READ32(&Race->UseAfterFreeWindow) == 0);
    CHECK(MI_ATOMIC_READ32(&Race->LockedAtReference) != 0);
    CHECK(Race->LookupMap == Race->NtMap);
    CHECK(Race->Pointers.SharedCacheMap == NULL);
    CHECK(Race->Object.References == 1);
    CHECK(CcNtIsMapTableEmpty());

    MiSegmentPurgeUnused(&Race->World.System, ~0u);
    CcCacheUninitialize(&CcNtCache);
    WorldExpectClean(&Race->World, 256);
    FileDestroy(&Race->File);
    WorldDestroy(&Race->World);
    Cc3ControlWorld = NULL;
}

typedef struct _CC3_TEST_FILE
{
    TEST_WORLD World;
    CCMM_FILE File;
    CC_CACHE Cache;
    FILE_OBJECT Object;
    MI_CONTROL_AREA Control;
    SECTION_OBJECT_POINTERS Pointers;
    PCC_NT_MAP NtMap;
} CC3_TEST_FILE;

static
void
Cc3TestFileCreate(CC3_TEST_FILE *Test, ULONG64 Size)
{
    memset(Test, 0, sizeof(*Test));
    WorldCreate(&Test->World, 256, 1, 10000);
    Test->World.System.UnusedSegmentLimit = 4;
    WorldAttach(&Test->World, 0, NULL);
    CHECK(NT_SUCCESS(CcCacheInitialize(&Test->Cache, CC_MIN_VIEWS, 1024)));
    CcmmFileCreate(&Test->File, &Test->World, &Test->Cache, Size);
    CHECK(CcMapUninitialize(&Test->File.Map));

    Test->NtMap = calloc(1, sizeof(*Test->NtMap));
    CHECK(Test->NtMap != NULL);
    Test->Control.Segment = Test->File.Segment;
    Test->Control.FileObject = &Test->Object;
    Test->Pointers.DataSectionObject = &Test->Control;
    Test->Pointers.SharedCacheMap = Test->NtMap;
    Test->Object.SectionObjectPointer = &Test->Pointers;
    Test->Object.PrivateCacheMap = Test;
    Test->Object.References = 1;
    Test->Object.FsContext = &Test->File;
    Test->NtMap->Control = &Test->Control;
    Test->NtMap->Pointers = &Test->Pointers;
    Test->NtMap->FileObject = &Test->Object;
    Test->NtMap->ReferenceCount = 1;
    Test->NtMap->AllocationSize.QuadPart = Size;
    CcMapInitialize(&Test->NtMap->Map, &Test->Cache, &CcNtBackingOps, Test->NtMap, Size, Size, Size);
    Test->NtMap->Map.Ops.MakeViewResident = CcmmNtMakeViewResident;
    Test->NtMap->Map.OpenCount = 1;
}

static
void
Cc3TestFileClose(CC3_TEST_FILE *Test)
{
    CcNtDestroyMap(Test->NtMap);
    CHECK(Test->Object.References == 0);
    MiSegmentPurgeUnused(&Test->World.System, ~0u);
    CHECK(Test->File.Released == 1);
}

static
void
Cc3TestFileDestroyCache(CC3_TEST_FILE *Test)
{
    CcCacheUninitialize(&Test->Cache);
    WorldExpectClean(&Test->World, 256);
    FileDestroy(&Test->File.File);
    WorldDestroy(&Test->World);
}

static
void
Cc3TestFileDestroy(CC3_TEST_FILE *Test)
{
    Cc3TestFileClose(Test);
    Cc3TestFileDestroyCache(Test);
}

static
void
Cc3SetFileSizes(CC3_TEST_FILE *Test, ULONG64 Size)
{
    CC_FILE_SIZES Sizes;

    Sizes.AllocationSize.QuadPart = Size;
    Sizes.FileSize.QuadPart = Size;
    Sizes.ValidDataLength.QuadPart = Size;
    CcSetFileSizes(&Test->Object, &Sizes);
}

static
NTSTATUS
Cc3SetFileSizesEx(CC3_TEST_FILE *Test, ULONG64 Size)
{
    CC_FILE_SIZES Sizes;

    Sizes.AllocationSize.QuadPart = Size;
    Sizes.FileSize.QuadPart = Size;
    Sizes.ValidDataLength.QuadPart = Size;
    return CcSetFileSizesEx(&Test->Object, &Sizes);
}

static
void
Cc3CopyPage(CC3_TEST_FILE *Test, ULONG64 Offset, UCHAR Fill, BOOLEAN ToCache)
{
    UCHAR Page[PAGE_SIZE];
    CCMM_MOVE Move = { &Test->World, 0, Page, Offset, ToCache };

    memset(Page, Fill, sizeof(Page));
    CHECK(NT_SUCCESS(CcCopyRange(&Test->NtMap->Map, Offset, PAGE_SIZE, ToCache, CcmmMove, &Move, NULL)));
}

/* Windows 11 clears the page behind the new end where it is, so a transfer that holds the page sees it */
static
void
Cc3CutInsidePage(ULONG64 Size, ULONG Kept)
{
    CC3_TEST_FILE Test;
    UCHAR Pages[3 * PAGE_SIZE] = { 0 };
    ULONG Wrong = 0, i;

    Cc3TestFileCreate(&Test, 3 * PAGE_SIZE);
    for (i = 0; i < 3; i++)
        Cc3CopyPage(&Test, i * PAGE_SIZE, 'A', TRUE);
    Cc3SetFileSizes(&Test, Size);
    MiSegmentCopyResident(Test.File.Segment, Pages, sizeof(Pages));
    for (i = 0; i < (Kept + PAGE_SIZE - 1) / PAGE_SIZE * PAGE_SIZE; i++)
        Wrong += Pages[i] != (i < Kept ? 'A' : 0);
    CHECK(Wrong == 0);
    Cc3TestFileDestroy(&Test);
}

static
void
Cc3ExpectBackingPage(CC3_TEST_FILE *Test, ULONG64 Offset, UCHAR Fill)
{
    BOOLEAN Match = TRUE;
    ULONG i;

    for (i = 0; i < PAGE_SIZE; i++)
        Match &= (BOOLEAN)(Test->File.File.Data[Offset + i] == Fill);
    CHECK(Match);
}

static
void
Cc3ExpectCachedPage(CC3_TEST_FILE *Test, ULONG64 Offset, UCHAR Fill)
{
    UCHAR Page[PAGE_SIZE];
    CCMM_MOVE Move = { &Test->World, 0, Page, Offset, FALSE };
    ULONG Wrong = 0, i;

    memset(Page, (UCHAR)~Fill, sizeof(Page));
    CHECK(NT_SUCCESS(CcCopyRange(&Test->NtMap->Map, Offset, PAGE_SIZE, FALSE, CcmmMove, &Move, NULL)));
    for (i = 0; i < PAGE_SIZE; i++)
        Wrong += Page[i] != Fill;
    CHECK(Wrong == 0);
}

typedef struct _CC3_PAGE_WRITE
{
    TEST_WORLD *World;
    ULONG Frame;
    ULONG Waits;
} CC3_PAGE_WRITE;

static
void
Cc3EndPageWrite(void *Context)
{
    CC3_PAGE_WRITE *Write = Context;

    Write->Waits++;
    MiHostPauseHook = NULL;
    MiPfnWriteComplete(&Write->World->System.Pfn, Write->Frame, Write->World->PfnArray[Write->Frame].OriginalPte, FALSE);
}

/* The writer may be suspended, or need a lock that the thread that cuts the file holds */
static
void
Cc3CutDuringPageWrite(BOOLEAN WriteSucceeds)
{
    CC3_PAGE_WRITE Write;
    CC3_TEST_FILE Test;
    ULONG64 Base = 0;
    ULONG64 Size = PAGE_SIZE;
    UCHAR Byte = 0xA6;

    Cc3TestFileCreate(&Test, 2 * MI_ALLOCATION_GRANULARITY);
    memset(Test.File.File.Data, 0, 2 * MI_ALLOCATION_GRANULARITY);
    CHECK(NT_SUCCESS(MiMapView(&Test.World.System.SystemSpace, Test.File.Segment, &Base, MI_ALLOCATION_GRANULARITY,
                               &Size, MI_PROT_READWRITE, 0)));
    CHECK(NT_SUCCESS(MachineAccessMemory(&Test.World.Machine, 0, Base + 8, &Byte, 1, MachineWrite, FALSE)));
    CHECK(NT_SUCCESS(MiUnmapView(&Test.World.System.SystemSpace, Base)));

    Write.World = &Test.World;
    Write.Waits = 0;
    Write.Frame = MiPfnTakeModified(&Test.World.System.Pfn, TRUE);
    MI_ASSERT(Write.Frame != MI_FRAME_INVALID);
    MiHostPauseHook = Cc3EndPageWrite;
    MiHostPauseHookContext = &Write;
    CHECK(Cc3SetFileSizesEx(&Test, MI_ALLOCATION_GRANULARITY) == STATUS_SUCCESS);
    MiHostPauseHook = NULL;
    CHECK(Write.Waits == 0);
    CHECK(Test.NtMap->Map.FileSize == MI_ALLOCATION_GRANULARITY);
    if (Write.Waits == 0)
        MiPfnWriteComplete(&Test.World.System.Pfn, Write.Frame, Test.World.PfnArray[Write.Frame].OriginalPte, WriteSucceeds);

    CHECK(Cc3SetFileSizesEx(&Test, 2 * MI_ALLOCATION_GRANULARITY) == STATUS_SUCCESS);
    Cc3ExpectCachedPage(&Test, MI_ALLOCATION_GRANULARITY, 0);
    CHECK(NT_SUCCESS(MiSegmentFlush(Test.File.Segment, MI_ALLOCATION_GRANULARITY, PAGE_SIZE)));
    Cc3ExpectBackingPage(&Test, MI_ALLOCATION_GRANULARITY, 0);
    Cc3TestFileDestroy(&Test);
}

/* Only the owner of a metadata stream decides about its pages: a cut leaves them alone */
static
void
Cc3CutWithDirtyPages(BOOLEAN PinAccess)
{
    CC3_TEST_FILE Test;
    IO_STATUS_BLOCK IoStatus;

    Cc3TestFileCreate(&Test, 4 * PAGE_SIZE);
    Test.NtMap->PinAccess = PinAccess;
    memset(Test.File.File.Data, 0, 4 * PAGE_SIZE);
    Cc3CopyPage(&Test, PAGE_SIZE, 0xA1, TRUE);
    Cc3CopyPage(&Test, 3 * PAGE_SIZE, 0xD3, TRUE);
    CHECK(Test.File.Segment->MappedViews == 1);

    CHECK(Cc3SetFileSizesEx(&Test, 2 * PAGE_SIZE) == STATUS_SUCCESS);
    CHECK(Test.NtMap->Map.FileSize == 2 * PAGE_SIZE);
    CHECK(Test.File.Segment->MappedViews == (PinAccess ? 1 : 0));
    CHECK(Test.NtMap->Map.DirtyPages == (PinAccess ? 2 : 1));
    CHECK(CcGetCachedDirtyPageCountForFile(&Test.Pointers) == (PinAccess ? 2 : 1));
    CHECK(MiSegmentIsResident(Test.File.Segment, PAGE_SIZE, PAGE_SIZE));
    CHECK(MiSegmentIsResident(Test.File.Segment, 3 * PAGE_SIZE, PAGE_SIZE) == PinAccess);

    CcFlushCache(&Test.Pointers, NULL, 0, &IoStatus);
    CHECK(IoStatus.Status == STATUS_SUCCESS);
    CHECK(Test.NtMap->Map.DirtyPages == 0);
    Cc3ExpectBackingPage(&Test, PAGE_SIZE, 0xA1);
    Cc3ExpectBackingPage(&Test, 3 * PAGE_SIZE, PinAccess ? 0xD3 : 0);
    Cc3TestFileDestroy(&Test);
}

typedef enum _CC3_CLOSE
{
    Cc3CloseExpired,
    Cc3CloseAfterRead,
    Cc3CloseSectionInUse
} CC3_CLOSE;

typedef struct _CC3_LOCKED_FILE
{
    CC3_TEST_FILE Test;
    volatile LONG Owner;
    volatile LONG Flushing;
    volatile LONG WriteEntered;
    volatile LONG Expired;
    ULONG UnlockedWrites;
    ULONG Deadlocks;
} CC3_LOCKED_FILE;

static
NTSTATUS
Cc3FileTryLock(PVOID Context, ULONG64 EndingOffset, PVOID *Token)
{
    CC3_LOCKED_FILE *Locked = CONTAINING_RECORD(Context, CC3_LOCKED_FILE, Test.File.File);

    UNREFERENCED_PARAMETER(EndingOffset);
    *Token = NULL;
    return MI_ATOMIC_CAS32(&Locked->Owner, (LONG)MiHostCpu + 1, 0) == 0 ? STATUS_SUCCESS : STATUS_CANT_WAIT;
}

static
VOID
Cc3FileUnlock(PVOID Context, PVOID Token)
{
    CC3_LOCKED_FILE *Locked = CONTAINING_RECORD(Context, CC3_LOCKED_FILE, Test.File.File);

    UNREFERENCED_PARAMETER(Token);
    CHECK(MI_ATOMIC_READ32(&Locked->Owner) == (LONG)MiHostCpu + 1);
    MI_ATOMIC_WRITE32(&Locked->Owner, 0);
}

/* The file system needs its lock for the write. Whoever has it may wait for the flush of this section,
 * unless the section is being deleted: nobody else can flush it then. */
static
NTSTATUS
Cc3LockedFileWrite(PVOID Context, ULONG64 Offset, ULONG Length, PVOID Buffer)
{
    CC3_LOCKED_FILE *Locked = CONTAINING_RECORD(Context, CC3_LOCKED_FILE, Test.File.File);

    if (Locked->Test.File.Segment->State != MI_SEGMENT_DELETING &&
        MI_ATOMIC_READ32(&Locked->Owner) != (LONG)MiHostCpu + 1)
    {
        Locked->UnlockedWrites++;
        MI_ATOMIC_WRITE32(&Locked->WriteEntered, 1);
        while (MI_ATOMIC_READ32(&Locked->Owner) != 0)
        {
            if (MI_ATOMIC_READ32(&Locked->Flushing))
            {
                Locked->Deadlocks++;
                return STATUS_UNEXPECTED_IO_ERROR;
            }
            sched_yield();
        }
    }
    return CcmmFileWrite(Context, Offset, Length, Buffer);
}

static
void
Cc3LockedFileCreate(CC3_LOCKED_FILE *Locked)
{
    CC3_TEST_FILE *Test = &Locked->Test;
    ULONG64 Base = 0;
    ULONG64 Size = PAGE_SIZE;
    UCHAR Page[PAGE_SIZE];

    memset(Locked, 0, sizeof(*Locked));
    Cc3TestFileCreate(Test, 3 * PAGE_SIZE);
    CcNtLinkMap(Test->NtMap);
    Test->File.Segment->FileOps.Write = Cc3LockedFileWrite;
    Test->File.Segment->FileOps.AcquireForModWrite = Cc3FileTryLock;
    Test->File.Segment->FileOps.ReleaseForModWrite = Cc3FileUnlock;

    memset(Page, 0xB7, sizeof(Page));
    CHECK(NT_SUCCESS(MiMapView(&Test->World.System.SystemSpace, Test->File.Segment, &Base, 0, &Size,
                               MI_PROT_READWRITE, 0)));
    CHECK(NT_SUCCESS(MachineAccessMemory(&Test->World.Machine, 0, Base, Page, sizeof(Page), MachineWrite, FALSE)));
    CHECK(NT_SUCCESS(MiUnmapView(&Test->World.System.SystemSpace, Base)));
    CHECK(MiPfnListCount(&Test->World.System.Pfn, MiPageModified) == 1);
    CHECK(Test->NtMap->Map.DirtyPages == 0);
}

static
void
Cc3LockedFileDestroy(CC3_LOCKED_FILE *Locked)
{
    CC3_TEST_FILE *Test = &Locked->Test;

    Cc3ExpectBackingPage(Test, 0, 0xB7);
    CHECK(MiPfnListCount(&Test->World.System.Pfn, MiPageModified) == 0);
    CHECK(Locked->UnlockedWrites == 0);
    CHECK(Locked->Deadlocks == 0);
    CHECK(Locked->Owner == 0);
    MiSegmentPurgeUnused(&Test->World.System, ~0u);
    CHECK(Test->File.Released == 1);
    Cc3TestFileDestroyCache(Test);
}

/* A page that a program changed in its own view stays for the page writer, which tries the lock of the file first */
static
void
Cc3CloseLeavesMappedPage(CC3_CLOSE Close)
{
    CC3_LOCKED_FILE Locked;
    CC3_TEST_FILE *Test = &Locked.Test;
    PMI_SEGMENT Segment;

    Cc3LockedFileCreate(&Locked);
    Segment = Test->File.Segment;
    Test->NtMap->Map.OpenCount = 0;
    switch (Close)
    {
        case Cc3CloseExpired:
            CcNtDereferenceMap(Test->NtMap);
            CHECK(Test->Pointers.SharedCacheMap == Test->NtMap && Test->Object.References == 1);
            CcNtExpireClosedMaps();
            break;

        case Cc3CloseAfterRead:
            Segment->FileOps.ReadAsync = CcmmReadAsync;
            CHECK(NT_SUCCESS(CcNtBackingOps.Prefetch(Test->NtMap, PAGE_SIZE, PAGE_SIZE)));
            CHECK(Test->File.ReadCount == 1 && Segment->PendingReadCount == 1);
            CcNtDereferenceMap(Test->NtMap);
            CcNtExpireClosedMaps();
            CHECK(Test->Object.References == 1 && Locked.UnlockedWrites == 0);
            Test->File.ReadCompletion[0](Test->File.ReadContext[0], STATUS_SUCCESS);
            break;

        case Cc3CloseSectionInUse:
            CHECK(MiSegmentTryReference(Segment));
            Test->NtMap->PurgeOnClose = TRUE;
            CcNtDereferenceMap(Test->NtMap);
            break;
    }
    CHECK(Test->Object.References == 0 && Test->Pointers.SharedCacheMap == NULL);
    CHECK(Locked.UnlockedWrites == 0 && Test->File.File.Writes == 0 && Test->File.Released == 0);

    Locked.Owner = 2;
    CHECK(MiWriteModifiedPages(&Test->World.System, 16) == 0);
    Locked.Owner = 0;
    CHECK(MiWriteModifiedPages(&Test->World.System, 16) == 1);
    CHECK(Test->File.File.Writes == 1);
    if (Close == Cc3CloseSectionInUse)
        MiSegmentDereference(Segment);
    Cc3LockedFileDestroy(&Locked);
}

static
void *
Cc3ExpireWorker(void *Context)
{
    CC3_LOCKED_FILE *Locked = Context;

    MiHostCpu = 1;
    CcHostProcessor = 1;
    CcNtExpireClosedMaps();
    MI_ATOMIC_WRITE32(&Locked->Expired, 1);
    return NULL;
}

/* An unbuffered write takes the lock of the file, then it flushes the section */
static
void
Cc3ExpireDuringUnbufferedWrite(void)
{
    static CC3_LOCKED_FILE Locked;
    CC3_TEST_FILE *Test = &Locked.Test;
    IO_STATUS_BLOCK IoStatus;
    pthread_t LazyWriter;

    Cc3LockedFileCreate(&Locked);
    Test->NtMap->Map.OpenCount = 0;
    CcNtDereferenceMap(Test->NtMap);
    Locked.Owner = (LONG)MiHostCpu + 1;
    CHECK(pthread_create(&LazyWriter, NULL, Cc3ExpireWorker, &Locked) == 0);
    while (!MI_ATOMIC_READ32(&Locked.WriteEntered) && !MI_ATOMIC_READ32(&Locked.Expired))
        sched_yield();

    MI_ATOMIC_WRITE32(&Locked.Flushing, 1);
    CcFlushCache(&Test->Pointers, NULL, 0, &IoStatus);
    MI_ATOMIC_WRITE32(&Locked.Flushing, 0);
    CHECK(IoStatus.Status == STATUS_SUCCESS);
    Cc3ExpectBackingPage(Test, 0, 0xB7);
    MI_ATOMIC_WRITE32(&Locked.Owner, 0);
    CHECK(pthread_join(LazyWriter, NULL) == 0);
    Cc3LockedFileDestroy(&Locked);
}

/* The event tells the owner of the file that nothing of it is left to write */
static
void
Cc3CloseWithEventWritesMappedPage(void)
{
    CC3_LOCKED_FILE Locked;
    CC3_TEST_FILE *Test = &Locked.Test;
    KEVENT Event = { .Context = &Test->File };

    Cc3LockedFileCreate(&Locked);
    Test->NtMap->Map.OpenCount = 0;
    Test->NtMap->UninitializeEvent = &Event;
    CcNtDereferenceMap(Test->NtMap);
    CHECK(Event.State == 1 && Test->Object.References == 0);
    CHECK(Test->File.File.Writes == 1);
    Cc3LockedFileDestroy(&Locked);
}

typedef struct _CC3_REOPENED_FILE
{
    CC3_TEST_FILE Test;
    FILE_OBJECT Handles[2];
    CACHE_MANAGER_CALLBACKS Callbacks;
} CC3_REOPENED_FILE;

static
PCC_NT_MAP
Cc3OpenCached(CC3_REOPENED_FILE *File, ULONG Handle, ULONG64 Size, BOOLEAN PinAccess)
{
    PFILE_OBJECT Object = &File->Handles[Handle];
    CC_FILE_SIZES Sizes;
    PCC_NT_MAP NtMap;

    Object->SectionObjectPointer = &File->Test.Pointers;
    Object->FsContext = &File->Test.File;
    Object->References = 1;
    Sizes.AllocationSize.QuadPart = Size;
    Sizes.FileSize.QuadPart = Size;
    Sizes.ValidDataLength.QuadPart = Size;
    CcInitializeCacheMap(Object, &Sizes, PinAccess, &File->Callbacks, NULL);
    NtMap = File->Test.Pointers.SharedCacheMap;
    CHECK(NtMap != NULL && NtMap->Map.OpenCount == 1);
    NtMap->Map.Ops.MakeViewResident = CcmmNtMakeViewResident;
    File->Test.NtMap = NtMap;
    return NtMap;
}

/* One file with four pages of 0x11 on the disk, opened through the real interface */
static
void
Cc3ReopenedFileCreate(CC3_REOPENED_FILE *File, ULONG64 Size, BOOLEAN PinAccess)
{
    CC3_TEST_FILE *Test = &File->Test;

    memset(File, 0, sizeof(*File));
    WorldCreate(&Test->World, 256, 1, 10000);
    Test->World.System.UnusedSegmentLimit = 4;
    WorldAttach(&Test->World, 0, NULL);
    CHECK(NT_SUCCESS(CcCacheInitialize(&CcNtCache, CC_MIN_VIEWS, 1024)));
    CcmmFileCreate(&Test->File, &Test->World, &CcNtCache, 4 * PAGE_SIZE);
    CHECK(CcMapUninitialize(&Test->File.Map));
    memset(Test->File.File.Data, 0x11, 4 * PAGE_SIZE);
    Test->Control.Segment = Test->File.Segment;
    Test->Pointers.DataSectionObject = &Test->Control;
    Cc3OpenCached(File, 0, Size, PinAccess);
    MiSegmentDereference(Test->File.Segment);
}

static
void
Cc3ReopenedFileDestroy(CC3_REOPENED_FILE *File)
{
    CC3_TEST_FILE *Test = &File->Test;
    IO_STATUS_BLOCK IoStatus;

    CcFlushCache(&Test->Pointers, NULL, 0, &IoStatus);
    CHECK(IoStatus.Status == STATUS_SUCCESS);
    CHECK(CcUninitializeCacheMap(&File->Handles[1], NULL, NULL));
    CcNtExpireClosedMaps();
    CHECK(CcNtIsMapTableEmpty());
    CHECK(File->Handles[0].References == 1 && File->Handles[1].References == 1);
    MiSegmentPurgeUnused(&Test->World.System, ~0u);
    CHECK(Test->File.Released == 1);
    CcCacheUninitialize(&CcNtCache);
    WorldExpectClean(&Test->World, 256);
    FileDestroy(&Test->File.File);
    WorldDestroy(&Test->World);
}

/* The end of a map waits for a read. The file is opened again, grows and is written before the read ends. */
static
void
Cc3OldMapEndsAfterNewWrite(BOOLEAN PinAccess)
{
    CC3_REOPENED_FILE File;
    CC3_TEST_FILE *Test = &File.Test;
    LARGE_INTEGER Zero = { .QuadPart = 0 };
    PMI_SEGMENT Segment;

    Cc3ReopenedFileCreate(&File, PAGE_SIZE, PinAccess);
    Segment = Test->File.Segment;
    Segment->FileOps.ReadAsync = CcmmReadAsync;
    CHECK(NT_SUCCESS(CcNtBackingOps.Prefetch(Test->NtMap, 0, PAGE_SIZE)));
    CHECK(Test->File.ReadCount == 1 && Segment->PendingReadCount == 1);
    CHECK(CcUninitializeCacheMap(&File.Handles[0], PinAccess ? &Zero : NULL, NULL));
    CcNtExpireClosedMaps();
    CHECK(Test->Pointers.SharedCacheMap == NULL && File.Handles[0].References == 2);

    Cc3OpenCached(&File, 1, 3 * PAGE_SIZE, PinAccess);
    Cc3CopyPage(Test, 2 * PAGE_SIZE, 0xE9, TRUE);
    CHECK(CcCacheReleaseIdle(&CcNtCache, 1) == 1);
    CHECK(Segment->MappedViews == 0);
    Test->File.ReadCompletion[0](Test->File.ReadContext[0], STATUS_SUCCESS);
    CHECK(File.Handles[0].References == 1 && Segment->PendingReadCount == 0);

    Cc3ExpectCachedPage(Test, 2 * PAGE_SIZE, 0xE9);
    Cc3ReopenedFileDestroy(&File);
}

/* The file system cuts the file with the last close, and the file grows again before or after the map has ended */
static
void
Cc3CloseWithCutThenGrow(BOOLEAN Expired)
{
    CC3_REOPENED_FILE File;
    CC3_TEST_FILE *Test = &File.Test;
    LARGE_INTEGER Cut = { .QuadPart = PAGE_SIZE + 512 };
    CC_FILE_SIZES Sizes;
    UCHAR Expected[4 * PAGE_SIZE], Data[4 * PAGE_SIZE];
    CCMM_MOVE Move = { &Test->World, 0, Data, 0, FALSE };
    ULONG i;

    Cc3ReopenedFileCreate(&File, 4 * PAGE_SIZE, FALSE);
    for (i = 0; i < 4; i++)
        Cc3CopyPage(Test, i * PAGE_SIZE, 0xD5, TRUE);
    CHECK(CcUninitializeCacheMap(&File.Handles[0], &Cut, NULL));
    CHECK(NT_SUCCESS(CcMapFlush(&Test->NtMap->Map, 0, (ULONG64)-1, ~0u, NULL, NULL, NULL)));
    Cc3ExpectBackingPage(Test, 0, 0xD5);
    Cc3ExpectBackingPage(Test, 2 * PAGE_SIZE, 0x11);
    Cc3ExpectBackingPage(Test, 3 * PAGE_SIZE, 0x11);
    CcNtDereferenceMap(CcNtReferenceMap(&Test->Pointers));
    if (Expired)
    {
        CcNtExpireClosedMaps();
        CHECK(Test->Pointers.SharedCacheMap == NULL);
    }

    memset(Test->File.File.Data + PAGE_SIZE + 512, 0, 3 * PAGE_SIZE - 512);
    Cc3OpenCached(&File, 1, 4 * PAGE_SIZE, FALSE);
    Sizes.AllocationSize.QuadPart = Sizes.FileSize.QuadPart = Sizes.ValidDataLength.QuadPart = 4 * PAGE_SIZE;
    CcSetFileSizes(&File.Handles[1], &Sizes);
    memset(Expected, 0, sizeof(Expected));
    memset(Expected, 0xD5, PAGE_SIZE + 512);
    CHECK(NT_SUCCESS(CcCopyRange(&Test->NtMap->Map, 0, sizeof(Data), FALSE, CcmmMove, &Move, NULL)));
    CHECK(memcmp(Data, Expected, PAGE_SIZE + 512) == 0);
    CHECK(memcmp(Data + PAGE_SIZE + 512, Expected + PAGE_SIZE + 512, PAGE_SIZE - 512) == 0);
    CHECK(memcmp(Data + 2 * PAGE_SIZE, Expected + 2 * PAGE_SIZE, 2 * PAGE_SIZE) == 0);
    Cc3ReopenedFileDestroy(&File);
}

/* The end of a map that was cut drops the changed pages behind the cut */
static
void
Cc3CloseCutFile(ULONG64 Size, BOOLEAN PinAccess)
{
    CC3_REOPENED_FILE File;
    CC3_TEST_FILE *Test = &File.Test;
    LARGE_INTEGER Cut = { .QuadPart = (LONG64)Size };

    Cc3ReopenedFileCreate(&File, 4 * PAGE_SIZE, PinAccess);
    Cc3CopyPage(Test, 2 * PAGE_SIZE, 0xD5, TRUE);
    CHECK(CcUninitializeCacheMap(&File.Handles[0], &Cut, NULL));
    CcNtExpireClosedMaps();
    CHECK(Test->Pointers.SharedCacheMap == NULL && File.Handles[0].References == 1);
    MiSegmentPurgeUnused(&Test->World.System, ~0u);
    CHECK(Test->File.Released == 1);
    Cc3ExpectBackingPage(Test, 2 * PAGE_SIZE, 0x11);
    CcCacheUninitialize(&CcNtCache);
    WorldExpectClean(&Test->World, 256);
    FileDestroy(&Test->File.File);
    WorldDestroy(&Test->World);
}

/* A file was filled through a view and is no longer cached. It is cut and grows again, its pages written to the disk before or not. */
static
void
Cc3CutWithoutMap(ULONG64 Kept, BOOLEAN Written)
{
    CC3_REOPENED_FILE File;
    CC3_TEST_FILE *Test = &File.Test;
    UCHAR Expected[4 * PAGE_SIZE] = {0}, Data[4 * PAGE_SIZE];
    CCMM_MOVE Move = { &Test->World, 0, Data, 0, FALSE };
    IO_STATUS_BLOCK IoStatus;
    CC_FILE_SIZES Sizes;
    MI_ADDRESS_SPACE Space;
    ULONG64 Base = 0, ViewSize = 0;

    Cc3ReopenedFileCreate(&File, 4 * PAGE_SIZE, FALSE);
    ProcessCreate(&Test->World, &Space);
    WorldAttach(&Test->World, 0, &Space);
    CHECK(NT_SUCCESS(MiMapView(&Space, Test->File.Segment, &Base, 0, &ViewSize, MI_PROT_READWRITE, 0)));
    memset(Data, 0xD5, sizeof(Data));
    CHECK(NT_SUCCESS(UserWrite(&Test->World, 0, Base, Data, sizeof(Data))));
    CHECK(NT_SUCCESS(MiUnmapView(&Space, Base)));
    WorldAttach(&Test->World, 0, NULL);
    ProcessDestroy(&Test->World, &Space);
    CHECK(CcUninitializeCacheMap(&File.Handles[0], NULL, NULL));
    CcNtExpireClosedMaps();
    CHECK(Test->Pointers.SharedCacheMap == NULL && MiSegmentTryReference(Test->File.Segment));
    if (Written)
    {
        CcFlushCache(&Test->Pointers, NULL, 0, &IoStatus);
        CHECK(IoStatus.Status == STATUS_SUCCESS);
        Cc3ExpectBackingPage(Test, 3 * PAGE_SIZE, 0xD5);
    }

    memset(Expected, 0xD5, Kept);
    memset(Test->File.File.Data + Kept, 0, 4 * PAGE_SIZE - Kept);
    File.Handles[1].SectionObjectPointer = &Test->Pointers;
    Sizes.AllocationSize.QuadPart = Sizes.FileSize.QuadPart = Sizes.ValidDataLength.QuadPart = Kept;
    CHECK(CcSetFileSizesEx(&File.Handles[1], &Sizes) == STATUS_SUCCESS);
    Sizes.AllocationSize.QuadPart = Sizes.FileSize.QuadPart = Sizes.ValidDataLength.QuadPart = 4 * PAGE_SIZE;
    CHECK(CcSetFileSizesEx(&File.Handles[1], &Sizes) == STATUS_SUCCESS);

    Cc3OpenCached(&File, 1, 4 * PAGE_SIZE, FALSE);
    MiSegmentDereference(Test->File.Segment);
    CHECK(NT_SUCCESS(CcCopyRange(&Test->NtMap->Map, 0, sizeof(Data), FALSE, CcmmMove, &Move, NULL)));
    CHECK(memcmp(Data, Expected, sizeof(Data)) == 0);
    Cc3ExpectCachedPage(Test, 3 * PAGE_SIZE, 0);
    CcFlushCache(&Test->Pointers, NULL, 0, &IoStatus);
    CHECK(IoStatus.Status == STATUS_SUCCESS);
    CHECK(memcmp(Test->File.File.Data, Expected, sizeof(Expected)) == 0);
    Cc3ReopenedFileDestroy(&File);
}

static
void
Cc3GrowthAfterCutShowsZeros(void)
{
    CC3_TEST_FILE Test;

    Cc3TestFileCreate(&Test, 4 * PAGE_SIZE);
    memset(Test.File.File.Data, 0, 4 * PAGE_SIZE);
    Cc3CopyPage(&Test, 2 * PAGE_SIZE, 0xD5, TRUE);
    Cc3CopyPage(&Test, 3 * PAGE_SIZE, 0xD5, TRUE);

    CHECK(Cc3SetFileSizesEx(&Test, 2 * PAGE_SIZE) == STATUS_SUCCESS);
    CHECK(Cc3SetFileSizesEx(&Test, 4 * PAGE_SIZE) == STATUS_SUCCESS);
    Cc3ExpectCachedPage(&Test, 2 * PAGE_SIZE, 0);
    Cc3ExpectCachedPage(&Test, 3 * PAGE_SIZE, 0);
    Cc3TestFileDestroy(&Test);
}

static
void
Cc3CloseAfterCutWithDirtyBcb(BOOLEAN PinAccess)
{
    CC3_TEST_FILE Test;
    UCHAR Page[PAGE_SIZE];
    CCMM_MOVE Move = { &Test.World, 0, Page, 3 * PAGE_SIZE, TRUE };
    PCC_BCB Bcb;
    BOOLEAN Created;

    Cc3TestFileCreate(&Test, 4 * PAGE_SIZE);
    Test.NtMap->PinAccess = PinAccess;
    memset(Test.File.File.Data, 0, 4 * PAGE_SIZE);
    Cc3CopyPage(&Test, PAGE_SIZE, 0xA2, TRUE);
    CHECK(NT_SUCCESS(CcBcbAcquire(&Test.NtMap->Map, 3 * PAGE_SIZE, PAGE_SIZE, TRUE, FALSE, &Bcb, &Created)));
    CHECK(Created);
    CHECK(NT_SUCCESS(CcBcbMakeResident(Bcb, FALSE)));
    memset(Page, 0xD4, sizeof(Page));
    CHECK(NT_SUCCESS(CcmmMove(&Move, CcBcbAddress(Bcb, 3 * PAGE_SIZE), 3 * PAGE_SIZE, PAGE_SIZE)));
    CHECK(NT_SUCCESS(CcBcbSetDirty(Bcb, 42)));
    CcBcbDereference(Bcb);

    CHECK(Cc3SetFileSizesEx(&Test, 2 * PAGE_SIZE) == STATUS_SUCCESS);
    Cc3TestFileClose(&Test);
    Cc3ExpectBackingPage(&Test, PAGE_SIZE, 0xA2);
    Cc3ExpectBackingPage(&Test, 3 * PAGE_SIZE, PinAccess ? 0xD4 : 0);
    Cc3TestFileDestroyCache(&Test);
}

static
void
Cc3SetFileSizesDetachesPartialView(void)
{
    CC3_TEST_FILE Test;
    UCHAR Page[PAGE_SIZE] = {0};
    CCMM_MOVE Move = { &Test.World, 0, Page, 3 * PAGE_SIZE, FALSE };

    Cc3TestFileCreate(&Test, 4 * PAGE_SIZE);
    CHECK(NT_SUCCESS(CcCopyRange(&Test.NtMap->Map, 3 * PAGE_SIZE, PAGE_SIZE, FALSE, CcmmMove, &Move, NULL)));
    CHECK(Test.File.Segment->MappedViews == 1);
    CHECK(MiSegmentIsResident(Test.File.Segment, 3 * PAGE_SIZE, PAGE_SIZE));

    CHECK(Cc3SetFileSizesEx(&Test, 2 * PAGE_SIZE) == STATUS_SUCCESS);
    CHECK(Test.File.Segment->MappedViews == 0);
    CHECK(!MiSegmentIsResident(Test.File.Segment, 3 * PAGE_SIZE, PAGE_SIZE));
    Cc3TestFileDestroy(&Test);
}

static
void
Cc3CutWithInactiveDirtyBcb(BOOLEAN PinAccess)
{
    CC3_TEST_FILE Test;
    UCHAR Page[PAGE_SIZE];
    CCMM_MOVE Move = { &Test.World, 0, Page, 2 * PAGE_SIZE, TRUE };
    IO_STATUS_BLOCK IoStatus;
    PCC_BCB Bcb;
    ULONG64 Oldest = 0;
    ULONG64 Newest = 0;
    ULONG DirtyBcbs = 0;
    BOOLEAN Created;

    Cc3TestFileCreate(&Test, 3 * PAGE_SIZE);
    Test.NtMap->PinAccess = PinAccess;
    memset(Test.File.File.Data, 0, 3 * PAGE_SIZE);
    CHECK(NT_SUCCESS(CcBcbAcquire(&Test.NtMap->Map, 2 * PAGE_SIZE, PAGE_SIZE, TRUE, FALSE, &Bcb, &Created)));
    CHECK(Created);
    CHECK(NT_SUCCESS(CcBcbMakeResident(Bcb, FALSE)));
    memset(Page, 0x5A, sizeof(Page));
    CHECK(NT_SUCCESS(CcmmMove(&Move, CcBcbAddress(Bcb, 2 * PAGE_SIZE), 2 * PAGE_SIZE, PAGE_SIZE)));
    CHECK(NT_SUCCESS(CcBcbSetDirty(Bcb, 42)));
    CcBcbDereference(Bcb);
    CHECK(!IsListEmpty(&Test.NtMap->Map.BcbList));
    CHECK(Test.File.Segment->MappedViews == 1);

    CHECK(Cc3SetFileSizesEx(&Test, 2 * PAGE_SIZE) == STATUS_SUCCESS);
    CHECK(Test.NtMap->Map.FileSize == 2 * PAGE_SIZE);
    CHECK(Test.File.Segment->MappedViews == (PinAccess ? 1 : 0));
    CHECK(MiSegmentIsResident(Test.File.Segment, 2 * PAGE_SIZE, PAGE_SIZE) == PinAccess);
    if (PinAccess)
    {
        CHECK(CcBcbDirtyLsns(&Test.NtMap->Map, &Oldest, &Newest, &DirtyBcbs));
        CHECK(DirtyBcbs == 1);
        CHECK(Oldest == 42);
        CHECK(Newest == 42);
    }
    CHECK(Test.File.File.Writes == 0);

    CcFlushCache(&Test.Pointers, NULL, 0, &IoStatus);
    CHECK(IoStatus.Status == STATUS_SUCCESS);
    CHECK(Test.File.File.Writes == (PinAccess ? 1 : 0));
    Cc3ExpectBackingPage(&Test, 2 * PAGE_SIZE, PinAccess ? 0x5A : 0);
    CHECK(IsListEmpty(&Test.NtMap->Map.BcbList));
    Cc3TestFileDestroy(&Test);
}

static
void
Cc3SetFileSizesLargeBoundary(void)
{
    CC3_TEST_FILE Test;
    PCC_BCB Bcb;
    BOOLEAN Created;
    ULONG64 Limit = 1ULL << 32;

    Cc3TestFileCreate(&Test, 4 * PAGE_SIZE);
    CHECK(Cc3SetFileSizesEx(&Test, Limit + 2 * PAGE_SIZE) == STATUS_SUCCESS);
    CHECK(NT_SUCCESS(CcBcbAcquire(&Test.NtMap->Map, 0, PAGE_SIZE, TRUE, FALSE, &Bcb, &Created)));
    CHECK(Created);
    CHECK(Cc3SetFileSizesEx(&Test, Limit + 1) == STATUS_SUCCESS);
    CHECK(Cc3SetFileSizesEx(&Test, Limit - 1) == STATUS_SUCCESS);
    CHECK(Test.NtMap->Map.FileSize == Limit - 1);
    CcBcbDereference(Bcb);
    Cc3TestFileDestroy(&Test);
}

/* A view that is in use keeps its pages, but not what is in them */
static
void
Cc3CutWithViewInUse(BOOLEAN ValidHead)
{
    CC3_TEST_FILE Test;
    IO_STATUS_BLOCK IoStatus;
    PCC_BCB Bcb;
    BOOLEAN Created;
    ULONG64 Offset = ValidHead ? PAGE_SIZE : 2 * PAGE_SIZE;

    Cc3TestFileCreate(&Test, 3 * PAGE_SIZE);
    memset(Test.File.File.Data, 0, 3 * PAGE_SIZE);
    Cc3CopyPage(&Test, PAGE_SIZE, 0xA6, TRUE);
    Cc3CopyPage(&Test, 2 * PAGE_SIZE, 0xD6, TRUE);
    CHECK(NT_SUCCESS(CcBcbAcquire(&Test.NtMap->Map, Offset, PAGE_SIZE, TRUE, FALSE, &Bcb, &Created)));
    CHECK(Created);
    CHECK(NT_SUCCESS(CcBcbMakeResident(Bcb, FALSE)));
    if (ValidHead)
    {
        CHECK(NT_SUCCESS(CcBcbSetDirty(Bcb, 42)));
        CcBcbDereference(Bcb);
    }
    else
    {
        CcBcbPin(Bcb);
    }

    CHECK(Cc3SetFileSizesEx(&Test, PAGE_SIZE + 100) == STATUS_SUCCESS);
    CHECK(Test.File.Segment->MappedViews == 1);
    CHECK(Test.NtMap->Map.FileSize == PAGE_SIZE + 100);
    CHECK(Test.NtMap->AllocationSize.QuadPart == PAGE_SIZE + 100);

    if (!ValidHead)
    {
        CcBcbUnpin(Bcb);
        CcBcbDereference(Bcb);
    }
    CcFlushCache(&Test.Pointers, NULL, 0, &IoStatus);
    CHECK(IoStatus.Status == STATUS_SUCCESS);
    Cc3ExpectBackingPage(&Test, 2 * PAGE_SIZE, 0);
    CHECK(Test.File.File.Data[PAGE_SIZE + 99] == 0xA6);
    CHECK(Test.File.File.Data[PAGE_SIZE + 100] == 0);
    CHECK(Cc3SetFileSizesEx(&Test, 3 * PAGE_SIZE) == STATUS_SUCCESS);
    Cc3ExpectCachedPage(&Test, 2 * PAGE_SIZE, 0);
    Cc3TestFileDestroy(&Test);
}

/* Pages of another view stay: the new size counts all the same, and only the Ex call tells */
static
void
Cc3CutWithOtherView(BOOLEAN UseEx)
{
    CC3_TEST_FILE Test;
    IO_STATUS_BLOCK IoStatus;
    ULONG64 Base = 0;
    ULONG64 ViewSize = 3 * PAGE_SIZE;
    UCHAR Byte = 0;
    volatile NTSTATUS Raised = STATUS_SUCCESS;

    Cc3TestFileCreate(&Test, 4 * PAGE_SIZE);
    memset(Test.File.File.Data, 0, 4 * PAGE_SIZE);
    Cc3CopyPage(&Test, 2 * PAGE_SIZE, 0x66, TRUE);
    Cc3CopyPage(&Test, 3 * PAGE_SIZE, 0x77, TRUE);
    CHECK(NT_SUCCESS(MiMapView(&Test.World.System.SystemSpace, Test.File.Segment, &Base, 0,
                               &ViewSize, MI_PROT_READONLY, 0)));
    CHECK(NT_SUCCESS(MachineAccessMemory(&Test.World.Machine, 0, Base + 2 * PAGE_SIZE, &Byte, 1, MachineRead, FALSE)));
    CHECK(Byte == 0x66);

    _SEH2_TRY
    {
        if (UseEx)
            CHECK(Cc3SetFileSizesEx(&Test, PAGE_SIZE) == STATUS_PURGE_FAILED);
        else
            Cc3SetFileSizes(&Test, PAGE_SIZE);
    }
    _SEH2_EXCEPT(1)
    {
        Raised = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    CHECK(Raised == STATUS_SUCCESS);
    CHECK(Test.NtMap->Map.FileSize == PAGE_SIZE);
    CHECK(Test.NtMap->Map.DirtyPages == 0);
    CHECK(MiSegmentIsResident(Test.File.Segment, 2 * PAGE_SIZE, PAGE_SIZE));
    CHECK(!MiSegmentIsResident(Test.File.Segment, 3 * PAGE_SIZE, PAGE_SIZE));

    CcFlushCache(&Test.Pointers, NULL, 0, &IoStatus);
    CHECK(IoStatus.Status == STATUS_SUCCESS);
    Cc3ExpectBackingPage(&Test, 2 * PAGE_SIZE, 0);
    Cc3ExpectBackingPage(&Test, 3 * PAGE_SIZE, 0);
    CHECK(Cc3SetFileSizesEx(&Test, 4 * PAGE_SIZE) == STATUS_SUCCESS);
    Cc3ExpectCachedPage(&Test, 2 * PAGE_SIZE, 0);
    Cc3ExpectCachedPage(&Test, 3 * PAGE_SIZE, 0);
    CHECK(NT_SUCCESS(MiUnmapView(&Test.World.System.SystemSpace, Base)));
    Cc3TestFileDestroy(&Test);
}

static
void
Cc3SetFileSizesExRaisesExtendFailure(void)
{
    CC3_TEST_FILE Test;
    CC_FILE_SIZES Sizes;
    volatile NTSTATUS Status = STATUS_SUCCESS;
    volatile NTSTATUS Raised = STATUS_SUCCESS;
    volatile BOOLEAN Completed = FALSE;

    Cc3TestFileCreate(&Test, PAGE_SIZE);
    Sizes.AllocationSize.QuadPart = 1LL << 62;
    Sizes.FileSize.QuadPart = 1LL << 62;
    Sizes.ValidDataLength.QuadPart = 1LL << 62;
    _SEH2_TRY
    {
        Status = CcSetFileSizesEx(&Test.Object, &Sizes);
        Completed = TRUE;
    }
    _SEH2_EXCEPT(1)
    {
        Raised = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    CHECK(!Completed);
    CHECK(Raised == STATUS_SECTION_TOO_BIG);
    CHECK(Status == STATUS_SUCCESS);
    Cc3TestFileDestroy(&Test);
}

_Thread_local CC_HOST_PRCB CcHostPrcb;
static TEST_WORLD *CcmmCopyWorld;

static
BOOLEAN
CcmmHostAccess(const VOID *Address, PVOID Buffer, SIZE_T Length, MACHINE_ACCESS Access)
{
    ULONG64 Va = (ULONG64)(ULONG_PTR)Address;
    NTSTATUS Status;

    if (Va < CcmmCopyWorld->System.SystemSpace.LowestVa || Va > CcmmCopyWorld->System.SystemSpace.HighestVa)
        return FALSE;
    Status = MachineAccessMemory(&CcmmCopyWorld->Machine, MiHostCpu, Va, Buffer, Length, Access, FALSE);
    if (!NT_SUCCESS(Status))
        ExRaiseStatus(Status);
    return TRUE;
}

VOID
CcmmHostCopy(PVOID To, const VOID *From, SIZE_T Length)
{
    if (!CcmmHostAccess(To, (PVOID)From, Length, MachineWrite) && !CcmmHostAccess(From, To, Length, MachineRead))
        memcpy(To, From, Length);
}

VOID
CcmmHostZero(PVOID To, SIZE_T Length)
{
    PVOID Zero = calloc(1, Length);

    if (!CcmmHostAccess(To, Zero, Length, MachineWrite))
        memset(To, 0, Length);
    free(Zero);
}

#define CC3_STALE 0xEE

typedef struct _CC3_VALID_FILE
{
    CC3_TEST_FILE Test;
    ULONG64 Valid;
    ULONG64 ViewBase;
    ULONG64 TouchDuringRead;
    BOOLEAN ReadsStale;
    PUCHAR Expected;
    PUCHAR Data;
} CC3_VALID_FILE;

static
VOID
Cc3ViewWrite(CC3_VALID_FILE *File, ULONG64 Offset, UCHAR Fill, ULONG64 Length)
{
    PUCHAR Bytes = malloc(Length);

    memset(Bytes, Fill, Length);
    CHECK(NT_SUCCESS(MachineAccessMemory(&File->Test.World.Machine, 0, File->ViewBase + Offset, Bytes, Length,
                                         MachineWrite, FALSE)));
    memset(File->Expected + Offset, Fill, Length);
    free(Bytes);
}

/* A file system that keeps a valid length: nothing behind it is read from the disk */
static
NTSTATUS
Cc3ValidRead(PVOID Context, ULONG64 Offset, ULONG Length, PVOID Buffer)
{
    CC3_VALID_FILE *File = CONTAINING_RECORD(Context, CC3_VALID_FILE, Test.File.File);
    PUCHAR Bytes = malloc(Length);
    ULONG64 Touch = File->TouchDuringRead;
    NTSTATUS Status = File->Test.File.File.FailReads ? STATUS_UNEXPECTED_IO_ERROR : STATUS_SUCCESS;
    ULONG i;

    if (Touch != 0)
    {
        File->TouchDuringRead = 0;
        Cc3ViewWrite(File, Touch, 'T', 1);
    }
    for (i = 0; i < Length; i++)
        Bytes[i] = (Offset + i < File->Valid || File->ReadsStale) ? File->Test.File.File.Data[Offset + i] : 0;
    MachineCopyToRam(MachineCurrent, Buffer, Bytes, Length);
    File->Test.File.File.Reads++;
    free(Bytes);
    return Status;
}

static
NTSTATUS
Cc3ValidWrite(PVOID Context, ULONG64 Offset, ULONG Length, PVOID Buffer)
{
    CC3_VALID_FILE *File = CONTAINING_RECORD(Context, CC3_VALID_FILE, Test.File.File);

    if (Offset > File->Valid)
        memset(File->Test.File.File.Data + File->Valid, 0, Offset - File->Valid);
    if (Offset + Length > File->Valid)
        File->Valid = Offset + Length;
    MachineCopyFromRam(MachineCurrent, File->Test.File.File.Data + Offset, Buffer, Length);
    return STATUS_SUCCESS;
}

/* The file has its size, but no byte of it has been written yet */
static
void
Cc3ValidFileCreate(CC3_VALID_FILE *File, ULONG64 Size)
{
    CC3_TEST_FILE *Test = &File->Test;
    ULONG64 ViewSize = Size;

    memset(File, 0, sizeof(*File));
    Cc3TestFileCreate(Test, Size);
    CcmmCopyWorld = &Test->World;
    Test->Object.Flags = FO_RANDOM_ACCESS;
    Test->File.Segment->FileOps.Read = Cc3ValidRead;
    Test->File.Segment->FileOps.Write = Cc3ValidWrite;
    Test->NtMap->Map.ValidDataLength = 0;
    memset(Test->File.File.Data, CC3_STALE, Size);
    File->Expected = calloc(1, Size);
    File->Data = malloc(Size);
    CHECK(NT_SUCCESS(MiMapView(&Test->World.System.SystemSpace, Test->File.Segment, &File->ViewBase, 0, &ViewSize,
                               MI_PROT_READWRITE, 0)));
}

static
void
Cc3ValidFileCloseView(CC3_VALID_FILE *File)
{
    if (File->ViewBase != 0)
        CHECK(NT_SUCCESS(MiUnmapView(&File->Test.World.System.SystemSpace, File->ViewBase)));
    File->ViewBase = 0;
}

static
void
Cc3ValidFileDestroy(CC3_VALID_FILE *File)
{
    Cc3ValidFileCloseView(File);
    Cc3TestFileDestroy(&File->Test);
    CcmmCopyWorld = NULL;
    free(File->Data);
    free(File->Expected);
}

/* What a file system does for a cached write: clear up to the write, copy, raise the valid length */
static
void
Cc3ValidFileWrite(CC3_VALID_FILE *File, ULONG64 Offset, UCHAR Fill, ULONG Length)
{
    LARGE_INTEGER Start = { .QuadPart = (LONGLONG)File->Valid };
    LARGE_INTEGER At = { .QuadPart = (LONGLONG)Offset };

    if (At.QuadPart > Start.QuadPart)
    {
        CHECK(!CcZeroData(&File->Test.Object, &Start, &At, FALSE));
        CHECK(CcZeroData(&File->Test.Object, &Start, &At, TRUE));
    }
    memset(File->Data, Fill, Length);
    CHECK(CcCopyWrite(&File->Test.Object, &At, Length, TRUE, File->Data));
    memset(File->Expected + Offset, Fill, Length);
    if (Offset + Length > File->Valid)
        File->Valid = Offset + Length;
}

static
ULONG
Cc3Differences(const UCHAR *Data, const UCHAR *Expected, ULONG64 Length)
{
    ULONG Wrong = 0;
    ULONG64 i;

    for (i = 0; i < Length; i++)
        Wrong += Data[i] != Expected[i];
    return Wrong;
}

static
void
Cc3ValidFileExpect(CC3_VALID_FILE *File)
{
    CC3_TEST_FILE *Test = &File->Test;
    ULONG64 Size = Test->File.File.Size;
    LARGE_INTEGER Start = { .QuadPart = 0 };
    IO_STATUS_BLOCK IoStatus;

    if (File->ViewBase != 0)
    {
        CHECK(NT_SUCCESS(MachineAccessMemory(&Test->World.Machine, 0, File->ViewBase, File->Data, Size,
                                             MachineRead, FALSE)));
        CHECK(Cc3Differences(File->Data, File->Expected, Size) == 0);
    }
    memset(File->Data, 0xCC, Size);
    CHECK(CcCopyRead(&Test->Object, &Start, (ULONG)Size, TRUE, File->Data, &IoStatus));
    CHECK(IoStatus.Information == Size);
    CHECK(Cc3Differences(File->Data, File->Expected, Size) == 0);
    CcFlushCache(&Test->Pointers, NULL, 0, &IoStatus);
    CHECK(IoStatus.Status == STATUS_SUCCESS);
    CHECK(Test->NtMap->Map.DirtyPages == 0);
    CHECK(Cc3Differences(Test->File.File.Data, File->Expected, File->Valid) == 0);
}

typedef struct _CC3_VIEW_THEN_WRITE
{
    ULONG Cached;
    ULONG ViewFrom, ViewTo;
    ULONG WriteAt;
} CC3_VIEW_THEN_WRITE;

/* What a program stored through a view is not cleared by a write behind it */
static
void
Cc3WriteBehindView(const CC3_VIEW_THEN_WRITE *Case, BOOLEAN ViewOpen)
{
    CC3_VALID_FILE File;
    LONG64 Reads;

    Cc3ValidFileCreate(&File, ROUND_TO_PAGES(max(Case->WriteAt + 1, Case->ViewTo)));
    if (Case->Cached != 0)
        Cc3ValidFileWrite(&File, 0, 'F', Case->Cached);
    Cc3ViewWrite(&File, Case->ViewFrom, 'D', Case->ViewTo - Case->ViewFrom);
    if (!ViewOpen)
        Cc3ValidFileCloseView(&File);
    Reads = File.Test.File.File.Reads;
    Cc3ValidFileWrite(&File, Case->WriteAt, 'W', 1);
    CHECK(File.Test.File.File.Reads == Reads);
    CHECK(File.Test.NtMap->ReferenceCount == 1);
    Cc3ValidFileExpect(&File);
    Cc3ValidFileDestroy(&File);
}

static
void
Cc3WritesBehindView(void)
{
    static const CC3_VIEW_THEN_WRITE Cases[] =
    {
        { 0, 0, 4 * PAGE_SIZE, 8 * PAGE_SIZE },
        { 0, 0, 4 * PAGE_SIZE, 2 * PAGE_SIZE + 0x345 },
        { 0, 0, 4 * PAGE_SIZE, 4 * PAGE_SIZE - 1 },
        { 100, 100, 4 * PAGE_SIZE, 8 * PAGE_SIZE },
        { 100, 500, 600, 3 * PAGE_SIZE },
        { 100, 500, 600, 700 },
        { 0, 3 * PAGE_SIZE, 3 * PAGE_SIZE + 0x800, 3 * PAGE_SIZE + 0x900 },
        { 0, 5 * PAGE_SIZE, 6 * PAGE_SIZE, 12 * PAGE_SIZE },
        { 0, CC_VIEW_SIZE - PAGE_SIZE, CC_VIEW_SIZE + PAGE_SIZE, CC_VIEW_SIZE + 3 * PAGE_SIZE + 5 },
    };
    ULONG i;

    for (i = 0; i < 2 * RTL_NUMBER_OF(Cases); i++)
        Cc3WriteBehindView(&Cases[i / 2], (BOOLEAN)(i & 1));
}

/* The page with the valid length has left the memory, and the disk holds old bytes behind that length */
static
void
Cc3ZeroPageOnDisk(ULONG64 End, BOOLEAN TouchedMeanwhile)
{
    CC3_VALID_FILE File;
    LARGE_INTEGER First = { .QuadPart = 0 };
    ULONG64 Size = (End / PAGE_SIZE + 1) * PAGE_SIZE;

    Cc3ValidFileCreate(&File, Size);
    Cc3ValidFileWrite(&File, 0, 'F', 100);
    CHECK(NT_SUCCESS(MiSegmentFlush(File.Test.File.Segment, 0, PAGE_SIZE)));
    CHECK(NT_SUCCESS(CcDirtyFlush(&File.Test.NtMap->Map, 0, PAGE_SIZE, ~0u, NULL)));
    CHECK(CcPurgeCacheSection(&File.Test.Pointers, &First, PAGE_SIZE, 0));
    CHECK(!MiSegmentIsResident(File.Test.File.Segment, 0, PAGE_SIZE));
    memset(File.Test.File.File.Data + 100, CC3_STALE, Size - 100);
    File.Valid = 100;
    File.Test.NtMap->Map.ValidDataLength = 100;
    File.ReadsStale = !TouchedMeanwhile;
    File.TouchDuringRead = TouchedMeanwhile ? 200 : 0;
    Cc3ValidFileWrite(&File, End, 'W', 1);
    CHECK(File.TouchDuringRead == 0);
    CHECK(File.Test.File.File.Reads == (TouchedMeanwhile ? 2 : 1));
    Cc3ValidFileExpect(&File);
    Cc3ValidFileDestroy(&File);
}

/* Nothing but the range is cleared where valid bytes surround it */
static
void
Cc3ZeroInsideValidData(void)
{
    CC3_VALID_FILE File;
    LARGE_INTEGER Start = { .QuadPart = 300 };
    LARGE_INTEGER End = { .QuadPart = 2 * PAGE_SIZE + 700 };

    Cc3ValidFileCreate(&File, 4 * PAGE_SIZE);
    File.Valid = File.Test.NtMap->Map.ValidDataLength = 4 * PAGE_SIZE;
    CHECK(CcZeroData(&File.Test.Object, &Start, &End, TRUE));
    CHECK(File.Test.NtMap->Map.DirtyPages == 3);
    memset(File.Expected, CC3_STALE, 4 * PAGE_SIZE);
    memset(File.Expected + 300, 0, 2 * PAGE_SIZE + 400);
    Cc3ValidFileExpect(&File);
    Cc3ValidFileDestroy(&File);
}

static NTSTATUS (*Cc3ZeroAbsent)(PVOID Context, ULONG64 Offset, ULONG Length);

/* Another thread needs memory and gets every page that is not changed */
static
NTSTATUS
Cc3ZeroThenPressure(PVOID Context, ULONG64 Offset, ULONG Length)
{
    PCC_NT_MAP NtMap = Context;
    NTSTATUS Status = Cc3ZeroAbsent(Context, Offset, Length);

    MiPfnPurgeStandby(&NtMap->Control->Segment->System->Pfn);
    return Status;
}

/* A page that was cleared is not read again, whatever the disk holds there */
static
void
Cc3ZeroUnderPressure(void)
{
    CC3_VALID_FILE File;
    LARGE_INTEGER Start = { .QuadPart = PAGE_SIZE };
    LARGE_INTEGER End = { .QuadPart = 3 * PAGE_SIZE };

    Cc3ValidFileCreate(&File, 4 * PAGE_SIZE);
    File.Valid = File.Test.NtMap->Map.ValidDataLength = 4 * PAGE_SIZE;
    Cc3ZeroAbsent = File.Test.NtMap->Map.Ops.ZeroAbsent;
    File.Test.NtMap->Map.Ops.ZeroAbsent = Cc3ZeroThenPressure;
    CHECK(CcZeroData(&File.Test.Object, &Start, &End, TRUE));
    CHECK(File.Test.File.File.Reads == 0);
    memset(File.Expected, CC3_STALE, 4 * PAGE_SIZE);
    memset(File.Expected + PAGE_SIZE, 0, 2 * PAGE_SIZE);
    Cc3ValidFileExpect(&File);
    Cc3ValidFileDestroy(&File);
}

static
void
Cc3ZeroReadFails(void)
{
    CC3_VALID_FILE File;
    LARGE_INTEGER Start = { .QuadPart = 100 };
    LARGE_INTEGER End = { .QuadPart = PAGE_SIZE };
    volatile NTSTATUS Raised = STATUS_SUCCESS;

    Cc3ValidFileCreate(&File, 2 * PAGE_SIZE);
    File.Valid = File.Test.NtMap->Map.ValidDataLength = 100;
    File.Test.File.File.FailReads = 1;
    _SEH2_TRY
    {
        CcZeroData(&File.Test.Object, &Start, &End, TRUE);
    }
    _SEH2_EXCEPT(1)
    {
        Raised = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    CHECK(Raised == STATUS_IN_PAGE_ERROR);
    CHECK(File.Test.NtMap->ReferenceCount == 1);
    CHECK(File.Test.NtMap->Map.DirtyPages == 0);
    CHECK(!MiSegmentIsResident(File.Test.File.Segment, 0, PAGE_SIZE));
    Cc3ValidFileDestroy(&File);
}

NTSTATUS
MiWaitForMemory(NTSTATUS Status, PULONG Attempts)
{
    return Status;
}

VOID
CcNtKickLazyWriter(VOID)
{
    abort();
}

VOID
KeDelayExecutionThread(ULONG Mode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    abort();
}

NTSTATUS
CcNtFlushMap(PCC_NT_MAP Map, ULONG64 Offset, ULONG64 Length, ULONG MaximumPages, PULONG PagesFlushed)
{
    ULONG64 End = (Length == (ULONG64)-1 || Offset + Length < Offset) ? (ULONG64)-1 : Offset + Length;
    ULONG64 Generation = CcBcbBeginFlush(&Map->Map);
    ULONG Flushed = 0;
    NTSTATUS Status = CcDirtyFlush(&Map->Map, Offset, Length, MaximumPages, &Flushed);

    if (NT_SUCCESS(Status) && MaximumPages == ~0u)
        CcBcbCompleteFlush(&Map->Map, Offset, End, Generation);
    else if (Flushed != 0)
        CcBcbRetireWritten(&Map->Map, Generation);
    if (PagesFlushed != NULL)
        *PagesFlushed = Flushed;
    return Status;
}

#define CCMM_VIEW_PAGES 6

typedef struct _CCMM_VIEWS
{
    TEST_WORLD World;
    CCMM_FILE File;
    MI_PROCESS_MANAGER Manager;
    MI_PROCESS Process[3];
    MI_CONTROL_AREA Control;
    SECTION_OBJECT_POINTERS Pointers;
    ULONG64 Base[3];
} CCMM_VIEWS;

static
void
CcmmViewsCreate(CCMM_VIEWS *Test, ULONG Protection)
{
    ULONG i;

    memset(Test, 0, sizeof(*Test));
    WorldCreate(&Test->World, 1024, 3, 100000);
    Test->World.Machine.StrictTlb = TRUE;
    CHECK(NT_SUCCESS(MiSystemPtesInitialize(&Test->World.System, 4096, 1)));
    CHECK(NT_SUCCESS(MiProcessManagerInitialize(&Test->World.System, &Test->Manager)));
    Test->File.World = &Test->World;
    FileCreate(&Test->File.File, CCMM_VIEW_PAGES * PAGE_SIZE);
    memset(Test->File.File.Data, 'a', CCMM_VIEW_PAGES * PAGE_SIZE);
    CHECK(NT_SUCCESS(MiSegmentCreate(&Test->World.System, MiSegmentDataFile, CCMM_VIEW_PAGES * PAGE_SIZE,
                                     MI_PROT_READWRITE, &TestFileOps, &Test->File.File, NULL, 0,
                                     &Test->File.Segment)));
    Test->Control.Segment = Test->File.Segment;
    Test->Pointers.DataSectionObject = &Test->Control;
    for (i = 0; i < RTL_NUMBER_OF(Test->Process); i++)
    {
        ULONG64 Size = 0;

        CHECK(NT_SUCCESS(MiProcessCreate(&Test->World.System, &Test->Manager, TRUE, &Test->Process[i])));
        WorldAttach(&Test->World, i, &Test->Process[i].Space);
        CHECK(NT_SUCCESS(MiMapView(&Test->Process[i].Space, Test->File.Segment, &Test->Base[i], 0, &Size,
                                   Protection, 0)));
    }
}

static
void
CcmmViewsDestroy(CCMM_VIEWS *Test)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Test->Process); i++)
    {
        WorldAttach(&Test->World, i, NULL);
        MiProcessDelete(&Test->Manager, &Test->Process[i]);
    }
    CHECK(MI_ATOMIC_READ32(&Test->File.Segment->TruncationViews) == 0);
    MiSegmentDereference(Test->File.Segment);
    CHECK(WorldCheck(&Test->World) == 0);
    MiProcessManagerUninitialize(&Test->World.System, &Test->Manager);
    MiSystemPtesUninitialize(&Test->World.System);
    FileDestroy(&Test->File.File);
    WorldDestroy(&Test->World);
}

static
UCHAR
CcmmViewByte(CCMM_VIEWS *Test, ULONG Process, ULONG64 Offset)
{
    UCHAR Byte = 0;

    CHECK(NT_SUCCESS(UserRead(&Test->World, Process, Test->Base[Process] + Offset, &Byte, 1)));
    return Byte;
}

static
void
CcmmViewSet(CCMM_VIEWS *Test, ULONG Process, ULONG64 Offset, UCHAR Byte)
{
    CHECK(NT_SUCCESS(UserWrite(&Test->World, Process, Test->Base[Process] + Offset, &Byte, 1)));
}

static
NTSTATUS
CcmmViewsFlush(CCMM_VIEWS *Test, ULONG64 Offset, ULONG Length)
{
    LARGE_INTEGER Start = { .QuadPart = (LONGLONG)Offset };
    IO_STATUS_BLOCK IoStatus = { 0 };

    CcFlushCache(&Test->Pointers, Length != 0 ? &Start : NULL, Length, &IoStatus);
    return IoStatus.Status;
}

static
BOOLEAN
CcmmViewsPurge(CCMM_VIEWS *Test, ULONG64 Offset, ULONG Length)
{
    LARGE_INTEGER Start = { .QuadPart = (LONGLONG)Offset };

    return CcPurgeCacheSection(&Test->Pointers, Length != 0 ? &Start : NULL, Length, 0);
}

static
void
CcmmViewsSeeUncachedWrite(void)
{
    static CCMM_VIEWS Test;
    PUCHAR Data;
    ULONG i;

    CcmmViewsCreate(&Test, MI_PROT_READWRITE);
    Data = Test.File.File.Data;
    for (i = 0; i < 2; i++)
    {
        CHECK(CcmmViewByte(&Test, i, PAGE_SIZE + 512) == 'a');
        CHECK(CcmmViewByte(&Test, i, 3 * PAGE_SIZE) == 'a');
    }
    CcmmViewSet(&Test, 0, PAGE_SIZE, 'X');
    CcmmViewSet(&Test, 0, 3 * PAGE_SIZE, 'X');

    CHECK(CcmmViewsFlush(&Test, PAGE_SIZE + 512, 512) == STATUS_SUCCESS);
    CHECK(Data[PAGE_SIZE] == 'X' && Data[3 * PAGE_SIZE] == 'a');
    CHECK(CcmmViewsPurge(&Test, PAGE_SIZE + 512, 512));
    CHECK(!MiSegmentIsResident(Test.File.Segment, PAGE_SIZE, PAGE_SIZE));
    CHECK(MiSegmentIsResident(Test.File.Segment, 3 * PAGE_SIZE, PAGE_SIZE));
    memset(Data + PAGE_SIZE + 512, 'B', 512);

    for (i = 0; i < 3; i++)
    {
        CHECK(CcmmViewByte(&Test, i, PAGE_SIZE) == 'X');
        CHECK(CcmmViewByte(&Test, i, PAGE_SIZE + 512) == 'B');
        CHECK(CcmmViewByte(&Test, i, PAGE_SIZE + 1023) == 'B');
        CHECK(CcmmViewByte(&Test, i, PAGE_SIZE + 1024) == 'a');
        CHECK(CcmmViewByte(&Test, i, 3 * PAGE_SIZE) == 'X');
    }

    CcmmViewSet(&Test, 1, PAGE_SIZE + 1, 'Y');
    CHECK(CcmmViewsFlush(&Test, 0, 0) == STATUS_SUCCESS);
    CHECK(Data[PAGE_SIZE] == 'X' && Data[PAGE_SIZE + 1] == 'Y' && Data[PAGE_SIZE + 512] == 'B');
    CHECK(Data[3 * PAGE_SIZE] == 'X');
    CcmmViewsDestroy(&Test);
}

static
void
CcmmViewsFlushEveryChange(void)
{
    static CCMM_VIEWS Test;
    ULONG64 Base, Size;
    LONG64 Writes;
    PUCHAR Data;

    CcmmViewsCreate(&Test, MI_PROT_READWRITE);
    Data = Test.File.File.Data;
    CcmmViewSet(&Test, 0, 10, 'X');
    CHECK(CcmmViewsFlush(&Test, 0, PAGE_SIZE) == STATUS_SUCCESS);
    CHECK(Data[10] == 'X');
    CcmmViewSet(&Test, 0, 11, 'Y');
    CHECK(CcmmViewsFlush(&Test, 0, PAGE_SIZE) == STATUS_SUCCESS);
    CHECK(Data[11] == 'Y');
    CcmmViewSet(&Test, 0, 12, 'Z');
    CcmmViewSet(&Test, 1, 13, 'W');
    CcmmViewSet(&Test, 0, 2 * PAGE_SIZE, 'V');
    CHECK(CcmmViewsFlush(&Test, 0, 0) == STATUS_SUCCESS);
    CHECK(Data[12] == 'Z' && Data[13] == 'W' && Data[2 * PAGE_SIZE] == 'V');
    CHECK(Test.File.File.Writes == 4);
    CHECK(CcmmViewsFlush(&Test, 0, 0) == STATUS_SUCCESS);
    CHECK(Test.File.File.Writes == 4);

    CcmmViewSet(&Test, 0, 14, 'U');
    Test.File.File.FailWrites = 1;
    CHECK(!NT_SUCCESS(CcmmViewsFlush(&Test, 0, PAGE_SIZE)));
    Test.File.File.FailWrites = 0;
    CHECK(Data[14] == 'a');
    CHECK(CcmmViewsFlush(&Test, 0, PAGE_SIZE) == STATUS_SUCCESS);
    CHECK(Data[14] == 'U');

    CHECK(CcmmViewByte(&Test, 2, 0) == 'a' && CcmmViewByte(&Test, 2, 3 * PAGE_SIZE) == 'a');
    Data[20] = 'N';
    Writes = Test.File.File.Writes;
    Base = Test.Base[2];
    Size = 0;
    CHECK(MiFlushVirtualMemory(&Test.Process[2].Space, &Base, &Size, FALSE) == STATUS_SUCCESS);
    CHECK(Test.File.File.Writes == Writes && Data[20] == 'N');
    CcmmViewSet(&Test, 2, 3 * PAGE_SIZE + 1, 'M');
    Base = Test.Base[2];
    Size = 0;
    CHECK(MiFlushVirtualMemory(&Test.Process[2].Space, &Base, &Size, FALSE) == STATUS_SUCCESS);
    CHECK(Test.File.File.Writes == Writes + 1 && Data[3 * PAGE_SIZE + 1] == 'M' && Data[20] == 'N');
    CcmmViewsDestroy(&Test);
}

static
void
CcmmViewsPurgeKeepsChanges(void)
{
    static CCMM_VIEWS Test;
    PUCHAR Data;

    CcmmViewsCreate(&Test, MI_PROT_READWRITE);
    Data = Test.File.File.Data;
    CHECK(CcmmViewByte(&Test, 1, PAGE_SIZE) == 'a');
    CcmmViewSet(&Test, 0, 5, 'X');
    CHECK(!CcmmViewsPurge(&Test, 0, 2 * PAGE_SIZE));
    CHECK(Data[5] == 'a');
    CHECK(MiSegmentIsResident(Test.File.Segment, 0, PAGE_SIZE));
    CHECK(!MiSegmentIsResident(Test.File.Segment, PAGE_SIZE, PAGE_SIZE));
    CHECK(CcmmViewByte(&Test, 0, 5) == 'X');
    CHECK(CcmmViewByte(&Test, 1, 5) == 'X');
    CHECK(CcmmViewsFlush(&Test, 0, PAGE_SIZE) == STATUS_SUCCESS);
    CHECK(Data[5] == 'X');
    CHECK(CcmmViewsPurge(&Test, 0, PAGE_SIZE));

    CHECK(CcmmViewByte(&Test, 0, 5) == 'X');
    memset(Data, 'c', CCMM_VIEW_PAGES * PAGE_SIZE);
    CHECK(!CcmmViewsPurge(&Test, 0, 0));
    CHECK(CcmmViewByte(&Test, 0, 5) == 'c');
    CHECK(Test.File.Segment->TruncationViews == 3);
    CcmmViewsDestroy(&Test);
}

static
void
CcmmViewsCopyOnWrite(void)
{
    static CCMM_VIEWS Test;
    PUCHAR Data;

    CcmmViewsCreate(&Test, MI_PROT_WRITECOPY);
    Data = Test.File.File.Data;
    CcmmViewSet(&Test, 0, 0, 'X');
    CHECK(CcmmViewByte(&Test, 0, PAGE_SIZE) == 'a');
    CHECK(CcmmViewsFlush(&Test, 0, 0) == STATUS_SUCCESS);
    CHECK(Test.File.File.Writes == 0);
    CHECK(CcmmViewsPurge(&Test, 0, 2 * PAGE_SIZE));
    memset(Data, 'B', 2 * PAGE_SIZE);
    CHECK(CcmmViewByte(&Test, 0, 0) == 'X');
    CHECK(CcmmViewByte(&Test, 0, 1) == 'a');
    CHECK(CcmmViewByte(&Test, 0, PAGE_SIZE) == 'B');
    CHECK(CcmmViewByte(&Test, 1, 0) == 'B');
    CcmmViewsDestroy(&Test);
}

static
void
CcmmViewsAtOffsets(void)
{
    static CCMM_VIEWS Test;
    ULONG64 Base = 0, Size = PAGE_SIZE, System = 0, Other = 0;
    PUCHAR Data;
    UCHAR Byte = 0;

    CcmmViewsCreate(&Test, MI_PROT_READWRITE);
    Data = Test.File.File.Data;
    Test.Process[0].Space.Granularity = PAGE_SIZE;
    Test.World.System.SystemSpace.Granularity = PAGE_SIZE;
    CHECK(NT_SUCCESS(MiMapView(&Test.Process[0].Space, Test.File.Segment, &Base, 4 * PAGE_SIZE, &Size,
                               MI_PROT_READWRITE, 0)));
    Size = 2 * PAGE_SIZE;
    CHECK(NT_SUCCESS(MiMapView(&Test.World.System.SystemSpace, Test.File.Segment, &System, 3 * PAGE_SIZE, &Size,
                               MI_PROT_READWRITE, 0)));
    Size = PAGE_SIZE;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Test.Process[0].Space, &Other, &Size, MI_MEM_RESERVE | MI_MEM_COMMIT,
                                             MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(&Test.World, 0, Other, 0x1234)));
    Byte = 'X';
    CHECK(NT_SUCCESS(UserWrite(&Test.World, 0, Base + 1, &Byte, 1)));
    Byte = 'S';
    WorldAttach(&Test.World, 0, NULL);
    CHECK(NT_SUCCESS(MachineAccessMemory(&Test.World.Machine, 0, System + PAGE_SIZE + 2, &Byte, 1, MachineWrite,
                                         FALSE)));
    WorldAttach(&Test.World, 0, &Test.Process[0].Space);
    CHECK(CcmmViewByte(&Test, 2, 5 * PAGE_SIZE) == 'a');
    CHECK(CcmmViewsFlush(&Test, 4 * PAGE_SIZE, PAGE_SIZE) == STATUS_SUCCESS);
    CHECK(Data[4 * PAGE_SIZE + 1] == 'X' && Data[4 * PAGE_SIZE + 2] == 'S');
    CHECK(CcmmViewsPurge(&Test, 4 * PAGE_SIZE, PAGE_SIZE));
    CHECK(MiSegmentIsResident(Test.File.Segment, 5 * PAGE_SIZE, PAGE_SIZE));
    Data[4 * PAGE_SIZE + 3] = 'N';
    CHECK(NT_SUCCESS(UserRead(&Test.World, 0, Base + 3, &Byte, 1)) && Byte == 'N');
    CHECK(CcmmViewByte(&Test, 1, 4 * PAGE_SIZE + 3) == 'N');
    Byte = 0;
    WorldAttach(&Test.World, 0, NULL);
    CHECK(NT_SUCCESS(MachineAccessMemory(&Test.World.Machine, 0, System + PAGE_SIZE + 3, &Byte, 1, MachineRead,
                                         FALSE)));
    WorldAttach(&Test.World, 0, &Test.Process[0].Space);
    CHECK(Byte == 'N');
    CHECK(UserRead64(&Test.World, 0, Other, NULL) == 0x1234);
    CHECK(NT_SUCCESS(MiUnmapView(&Test.World.System.SystemSpace, System)));
    CcmmViewsDestroy(&Test);
}

void
TestCcOnMm(void)
{
    ULONG i;

    CcNtInitializeMapTable();
    CcmmFileMapLookupRacesUninitialize();
    CcmmFaultableCopy();
    CcmmExtendingCopy();
    CcmmCopyReadsSpannedPages();
    CcmmCopyReadsTailCluster();
    CcmmTruncation();
    for (i = 0; i < 8; i++)
        CcmmLockedTruncation((BOOLEAN)(i & 1), (BOOLEAN)((i >> 1) & 1), (BOOLEAN)(i >> 2));
    CcmmPurgeWhileWriteLocked();
    Cc3CutInsidePage(PAGE_SIZE + 100, PAGE_SIZE + 100);
    Cc3CutInsidePage(1, 1);
    Cc3CutInsidePage(3 * PAGE_SIZE - 1, 3 * PAGE_SIZE - 1);
    Cc3CutInsidePage(2 * PAGE_SIZE, 2 * PAGE_SIZE);
    CcmmNtCloseReclaim(FALSE);
    CcmmNtCloseReclaim(TRUE);
    CcmmPurgeWithoutCache();
    CcmmViewsSeeUncachedWrite();
    CcmmViewsFlushEveryChange();
    CcmmViewsPurgeKeepsChanges();
    CcmmViewsCopyOnWrite();
    CcmmViewsAtOffsets();
    CcmmPurgePartialPage();
    CcmmPurgeCached(UNINITIALIZE_CACHE_MAPS, FALSE);
    CcmmPurgeCached(UNINITIALIZE_CACHE_MAPS, TRUE);
    CcmmPurgeCached(0, FALSE);
    CcmmCachedReopen(FALSE);
    CcmmCachedReopen(TRUE);
    CcmmClosedWithoutFrames();
    CcmmBasic();
    CcmmGrow();
    CcmmNtClose(0, FALSE, FALSE);
    CcmmNtClose(PAGE_SIZE, FALSE, FALSE);
    CcmmNtClose(PAGE_SIZE + 1, FALSE, FALSE);
    CcmmNtClose(PAGE_SIZE * 3, FALSE, FALSE);
    CcmmNtClose(0, TRUE, FALSE);
    CcmmNtClose(0, FALSE, TRUE);
    CcmmNtCloseRead(STATUS_SUCCESS, TRUE, FALSE);
    CcmmNtCloseRead(STATUS_UNEXPECTED_IO_ERROR, TRUE, FALSE);
    CcmmNtCloseRead(STATUS_SUCCESS, FALSE, FALSE);
    for (i = 0; i < 64; i++)
        CcmmNtCloseRead(i & 1 ? STATUS_SUCCESS : STATUS_UNEXPECTED_IO_ERROR, (BOOLEAN)((i & 2) != 0), TRUE);
    CcmmNtPinExtent();
    CcmmNtDirty();
    Cc3CutDuringPageWrite(FALSE);
    Cc3CutDuringPageWrite(TRUE);
    Cc3CutWithDirtyPages(FALSE);
    Cc3CutWithDirtyPages(TRUE);
    Cc3GrowthAfterCutShowsZeros();
    Cc3OldMapEndsAfterNewWrite(FALSE);
    Cc3OldMapEndsAfterNewWrite(TRUE);
    Cc3CloseWithCutThenGrow(FALSE);
    Cc3CloseWithCutThenGrow(TRUE);
    Cc3CloseCutFile(0, FALSE);
    Cc3CloseCutFile(0, TRUE);
    Cc3CloseCutFile(PAGE_SIZE, TRUE);
    Cc3CutWithoutMap(0, FALSE);
    Cc3CutWithoutMap(0, TRUE);
    Cc3CutWithoutMap(100, FALSE);
    Cc3CutWithoutMap(100, TRUE);
    Cc3CutWithoutMap(2 * PAGE_SIZE, FALSE);
    Cc3CutWithoutMap(2 * PAGE_SIZE + 512, TRUE);
    Cc3CloseLeavesMappedPage(Cc3CloseExpired);
    Cc3CloseLeavesMappedPage(Cc3CloseAfterRead);
    Cc3CloseLeavesMappedPage(Cc3CloseSectionInUse);
    Cc3ExpireDuringUnbufferedWrite();
    Cc3CloseWithEventWritesMappedPage();
    Cc3CloseAfterCutWithDirtyBcb(FALSE);
    Cc3CloseAfterCutWithDirtyBcb(TRUE);
    Cc3SetFileSizesDetachesPartialView();
    Cc3SetFileSizesLargeBoundary();
    Cc3CutWithInactiveDirtyBcb(FALSE);
    Cc3CutWithInactiveDirtyBcb(TRUE);
    Cc3CutWithViewInUse(FALSE);
    Cc3CutWithViewInUse(TRUE);
    Cc3CutWithOtherView(TRUE);
    Cc3CutWithOtherView(FALSE);
    Cc3SetFileSizesExRaisesExtendFailure();
    Cc3WritesBehindView();
    Cc3ZeroPageOnDisk(PAGE_SIZE - 1, FALSE);
    Cc3ZeroPageOnDisk(3 * PAGE_SIZE + 5, FALSE);
    Cc3ZeroPageOnDisk(PAGE_SIZE - 1, TRUE);
    Cc3ZeroInsideValidData();
    Cc3ZeroUnderPressure();
    Cc3ZeroReadFails();
    CcmmSmp();
}
