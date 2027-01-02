/*
 * PROJECT:     ReactOS host-native tests
 * FILE:        submodules/host-tests/mmcc/nvs/core/t_section.c
 * PURPOSE:     Memory section host-native regression tests
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "mmharness.h"
#include <time.h>
#include <mm/include/misys.h>

#define KB64 0x10000ULL

typedef struct _SECTION_ADMISSION
{
    MI_RWLOCK Lock;
    volatile LONG Acquired;
    volatile LONG Release;
} SECTION_ADMISSION;

static void *
SectionAdmissionWriter(void *Context)
{
    SECTION_ADMISSION *State = Context;

    MI_RW_ACQUIRE_EXCLUSIVE(&State->Lock);
    MI_ATOMIC_ADD32(&State->Acquired, 1);
    while (!MI_ATOMIC_READ32(&State->Release))
        sched_yield();
    MI_RW_RELEASE_EXCLUSIVE(&State->Lock);
    return NULL;
}

static void
SectionWriterAdmission(void)
{
    SECTION_ADMISSION State = {0};
    pthread_t Worker;

    MI_RW_INIT(&State.Lock);
    MI_RW_ACQUIRE_EXCLUSIVE(&State.Lock);
    CHECK(MI_ATOMIC_READ32(&State.Lock.WriterGate.Held) == 0);
    MI_RW_RELEASE_EXCLUSIVE(&State.Lock);
    MI_RW_ACQUIRE_SHARED(&State.Lock);
    MI_ASSERT(pthread_create(&Worker, NULL, SectionAdmissionWriter, &State) == 0);
    while (!MI_ATOMIC_READ32(&State.Lock.Writers))
        sched_yield();
    CHECK(MI_ATOMIC_READ32(&State.Acquired) == 0);
    MI_RW_RELEASE_SHARED(&State.Lock);
    while (!MI_ATOMIC_READ32(&State.Acquired))
        sched_yield();
    CHECK(MI_ATOMIC_READ32(&State.Lock.Held) == -1);
    CHECK(MI_ATOMIC_READ32(&State.Lock.WriterGate.Held) == 0);
    MI_ATOMIC_ADD32(&State.Release, 1);
    MI_ASSERT(pthread_join(Worker, NULL) == 0);
    CHECK(MI_ATOMIC_READ32(&State.Lock.Held) == 0);
    CHECK(MI_ATOMIC_READ32(&State.Lock.Writers) == 0);
}

static void
SectionVadCache(void)
{
    MI_ADDRESS_SPACE Space = {0};
    PMI_VAD Vads[MI_VAD_CACHE_SIZE + 8];
    MI_VAD Empty = {0};
    ULONG Index;

    MI_RW_INIT(&Space.Lock);
    for (Index = 0; Index < RTL_NUMBER_OF(Vads); Index++)
    {
        Vads[Index] = MiVadAllocateAndLock(&Space);
        MI_RW_RELEASE_EXCLUSIVE(&Space.Lock);
        CHECK(Vads[Index] != NULL);
        memset(Vads[Index], 0xA5, sizeof(*Vads[Index]));
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Vads); Index++)
    {
        BOOLEAN Cached;

        MI_RW_ACQUIRE_EXCLUSIVE(&Space.Lock);
        Cached = MiVadCacheFree(&Space, Vads[Index]);
        CHECK(Cached == (Index < MI_VAD_CACHE_SIZE));
        MI_RW_RELEASE_EXCLUSIVE(&Space.Lock);
        if (!Cached)
            MI_FREE(Vads[Index]);
    }
    CHECK(Space.FreeVadCount == MI_VAD_CACHE_SIZE);
    for (Index = 0; Index < MI_VAD_CACHE_SIZE; Index++)
    {
        PMI_VAD Vad = MiVadAllocateAndLock(&Space);

        CHECK(Vad == Vads[MI_VAD_CACHE_SIZE - 1 - Index]);
        CHECK(memcmp(Vad, &Empty, sizeof(*Vad)) == 0);
        MI_RW_RELEASE_EXCLUSIVE(&Space.Lock);
        MI_FREE(Vad);
    }
    CHECK(Space.FreeVads == NULL && Space.FreeVadCount == 0);
    Vads[0] = MiVadAllocateAndLock(&Space);
    CHECK(MiVadCacheFree(&Space, Vads[0]));
    MiVadFlushCache(&Space);
    CHECK(Space.FreeVads == NULL && Space.FreeVadCount == 0);
    MI_RW_RELEASE_EXCLUSIVE(&Space.Lock);
}

typedef struct _SECTION_CHURN
{
    TEST_WORLD *World;
    PMI_ADDRESS_SPACE Space;
    PMI_SEGMENT Segment;
    volatile LONG *Ready;
    volatile LONG *Go;
    ULONG Cpu;
} SECTION_CHURN;

static void *
SectionChurnWorker(void *Context)
{
    SECTION_CHURN *Thread = Context;
    ULONG Iteration;

    MiHostCpu = Thread->Cpu;
    MachineCpu = Thread->Cpu;
    MI_ATOMIC_ADD32(Thread->Ready, 1);
    while (!MI_ATOMIC_READ32(Thread->Go))
        sched_yield();
    for (Iteration = 0; Iteration < 512; Iteration++)
    {
        ULONG64 Base = 0, Size = KB64;
        ULONG64 Reserve = 0, ReserveSize = 1024 * 1024;
        NTSTATUS Status;

        CHECK(NT_SUCCESS(MiMapView(Thread->Space, Thread->Segment, &Base, 0, &Size, MI_PROT_READONLY, 0)));
        CHECK(NT_SUCCESS(MiAllocateVirtualMemory(Thread->Space, &Reserve, &ReserveSize,
                                                 MI_MEM_RESERVE, MI_PROT_NOACCESS)));
        UserRead64(Thread->World, Thread->Cpu, Base + (Iteration % 16) * PAGE_SIZE, &Status);
        CHECK(NT_SUCCESS(Status));
        CHECK(NT_SUCCESS(MiUnmapView(Thread->Space, Base)));
        ReserveSize = 0;
        CHECK(NT_SUCCESS(MiFreeVirtualMemory(Thread->Space, &Reserve, &ReserveSize, MI_MEM_RELEASE)));
    }
    CHECK(MiHostIrql == 0);
    return NULL;
}

static void
SectionConcurrentChurn(void)
{
    TEST_WORLD World;
    TEST_FILE File;
    MI_ADDRESS_SPACE Space;
    PMI_SEGMENT Segment;
    SECTION_CHURN Threads[4];
    pthread_t Workers[4];
    volatile LONG Ready = 0, Go = 0;
    ULONG Cpu;

    WorldCreate(&World, 256, 4, 100000);
    World.Machine.StrictTlb = TRUE;
    FileCreate(&File, KB64);
    CHECK(NT_SUCCESS(MiAddressSpaceCreate(&World.System, &Space)));
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, KB64, MI_PROT_READWRITE,
                                     &TestFileOps, &File, NULL, 0, &Segment)));
    for (Cpu = 0; Cpu < RTL_NUMBER_OF(Threads); Cpu++)
    {
        WorldAttach(&World, Cpu, &Space);
        Threads[Cpu] = (SECTION_CHURN){ &World, &Space, Segment, &Ready, &Go, Cpu };
        MI_ASSERT(pthread_create(&Workers[Cpu], NULL, SectionChurnWorker, &Threads[Cpu]) == 0);
    }
    while (MI_ATOMIC_READ32(&Ready) != RTL_NUMBER_OF(Threads))
        sched_yield();
    MI_ATOMIC_ADD32(&Go, 1);
    for (Cpu = 0; Cpu < RTL_NUMBER_OF(Threads); Cpu++)
    {
        MI_ASSERT(pthread_join(Workers[Cpu], NULL) == 0);
        WorldAttach(&World, Cpu, NULL);
    }
    CHECK(Space.VadRoot.Root == NULL && Segment->MappedViews == 0);
    CHECK(Space.FreeVadCount > 0 && Space.FreeVadCount <= MI_VAD_CACHE_SIZE);
    CHECK(Space.CommittedPages == 0 && Space.ResidentPages == 0);
    CHECK(MiPtCheck(&Space) == 0);
    MiAddressSpaceDestroy(&Space);
    CHECK(Space.FreeVadCount == 0 && Space.FreeVads == NULL);
    MiSegmentDereference(Segment);
    WorldExpectClean(&World, 256);
    FileDestroy(&File);
    WorldDestroy(&World);
}

static
NTSTATUS
Map(PMI_ADDRESS_SPACE Space, PMI_SEGMENT Segment, ULONG64 *Base, ULONG64 Offset, ULONG64 Size, ULONG Protection)
{
    ULONG64 ViewSize = Size;

    return MiMapView(Space, Segment, Base, Offset, &ViewSize, Protection, 0);
}

static
void
SpaceCreate(TEST_WORLD *World, ULONG Cpu, PMI_ADDRESS_SPACE Space)
{
    CHECK(NT_SUCCESS(MiAddressSpaceCreate(&World->System, Space)));
    WorldAttach(World, Cpu, Space);
}

static
void
SpaceDestroy(TEST_WORLD *World, ULONG Cpu, PMI_ADDRESS_SPACE Space)
{
    MiCleanAddressSpace(Space);
    CHECK(MI_ATOMIC_READ64(&Space->CommittedPages) == 0);
    CHECK(MI_ATOMIC_READ64(&Space->ResidentPages) == 0);
    CHECK(MI_ATOMIC_READ64(&Space->PageTablePages) == 0);
    WorldAttach(World, Cpu, NULL);
    MiAddressSpaceDestroy(Space);
}

static
void
SectionUnmapBatch(void)
{
    TEST_WORLD World;
    TEST_FILE File;
    MI_ADDRESS_SPACE Space;
    PMI_SEGMENT Segment;
    ULONG Iteration, Cpu, Page;
    NTSTATUS Status;

    WorldCreate(&World, 256, 4, 100000);
    World.Machine.StrictTlb = TRUE;
    FileCreate(&File, KB64);
    SpaceCreate(&World, 0, &Space);
    for (Cpu = 1; Cpu < 4; Cpu++)
        WorldAttach(&World, Cpu, &Space);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, KB64, MI_PROT_READWRITE,
                                     &TestFileOps, &File, NULL, 0, &Segment)));
    for (Iteration = 0; Iteration < 64; Iteration++)
    {
        ULONG64 Base = 0x40000000 + (ULONG64)Iteration * KB64;
        ULONG TableFrame, PreviousTable = 0;
        ULONG Pages = (Iteration & 1) ? 16 : 1;
        BOOLEAN Reuse = MiPtLookup(&Space, Base, &PreviousTable) != NULL;
        MACHINE_FAULT_ROUTINE Fault = World.Machine.Fault;
        LONG64 Invalidations;

        CHECK(NT_SUCCESS(Map(&Space, Segment, &Base, 0, KB64, MI_PROT_READONLY)));
        for (Page = 0; Page < Pages; Page++)
        {
            for (Cpu = 0; Cpu < 4; Cpu++)
            {
                CHECK(UserRead64(&World, Cpu, Base + (ULONG64)Page * PAGE_SIZE, &Status) ==
                      *(ULONG64 *)(File.Data + (ULONG64)Page * PAGE_SIZE));
                CHECK(NT_SUCCESS(Status));
            }
        }
        CHECK(MiPtLookup(&Space, Base, &TableFrame) != NULL);
        if (Reuse)
            CHECK(TableFrame == PreviousTable);
        Invalidations = World.Machine.TlbInvalidations;
        CHECK(NT_SUCCESS(MiUnmapView(&Space, Base)));
        CHECK(World.Machine.TlbInvalidations == Invalidations + 1);
        CHECK(MiPtLookup(&Space, Base, NULL) != NULL);
        CHECK(Space.ResidentPages == 0 && Space.PrivatePages == 0 && Segment->MappedViews == 0);
        CHECK(Space.PageTablePages >= World.System.Arch->PagingLevels - 1 &&
              Space.PageTablePages <= World.System.Arch->PagingLevels);
        World.Machine.Fault = NULL;
        for (Cpu = 0; Cpu < 4; Cpu++)
        {
            UserRead64(&World, Cpu, Base, &Status);
            CHECK(Status == STATUS_ACCESS_VIOLATION);
        }
        World.Machine.Fault = Fault;
        CHECK(MiPtCheck(&Space) == 0);
    }
    for (Cpu = 1; Cpu < 4; Cpu++)
        WorldAttach(&World, Cpu, NULL);
    SpaceDestroy(&World, 0, &Space);
    MiSegmentDereference(Segment);
    WorldExpectClean(&World, 256);
    FileDestroy(&File);
    WorldDestroy(&World);
}

static
void
SectionFullUnmapBatches(void)
{
    TEST_WORLD World;
    TEST_FILE File;
    MI_ADDRESS_SPACE Space;
    PMI_SEGMENT Segment;
    ULONG64 Base = 0x40000000;
    LONG64 Invalidations;
    ULONG Cpu, Page;
    NTSTATUS Status;
    MACHINE_FAULT_ROUTINE Fault;

    WorldCreate(&World, 256, 4, 100000);
    World.Machine.StrictTlb = TRUE;
    FileCreate(&File, 4 * KB64);
    SpaceCreate(&World, 0, &Space);
    for (Cpu = 1; Cpu < 4; Cpu++)
        WorldAttach(&World, Cpu, &Space);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, 4 * KB64, MI_PROT_READWRITE,
                                     &TestFileOps, &File, NULL, 0, &Segment)));
    CHECK(NT_SUCCESS(Map(&Space, Segment, &Base, 0, 4 * KB64, MI_PROT_READONLY)));
    for (Page = 0; Page < 64; Page++)
    {
        for (Cpu = 0; Cpu < 4; Cpu++)
        {
            CHECK(UserRead64(&World, Cpu, Base + (ULONG64)Page * PAGE_SIZE, &Status) ==
                  *(ULONG64 *)(File.Data + (ULONG64)Page * PAGE_SIZE));
            CHECK(NT_SUCCESS(Status));
        }
    }
    Invalidations = World.Machine.TlbInvalidations;
    CHECK(NT_SUCCESS(MiUnmapView(&Space, Base)));
    CHECK(World.Machine.TlbInvalidations == Invalidations + 2);
    CHECK(Space.ResidentPages == 0 && Space.PrivatePages == 0 && Segment->MappedViews == 0);
    Fault = World.Machine.Fault;
    World.Machine.Fault = NULL;
    for (Page = 0; Page < 64; Page++)
    {
        for (Cpu = 0; Cpu < 4; Cpu++)
        {
            UserRead64(&World, Cpu, Base + (ULONG64)Page * PAGE_SIZE, &Status);
            CHECK(Status == STATUS_ACCESS_VIOLATION);
        }
    }
    World.Machine.Fault = Fault;
    CHECK(MiPtCheck(&Space) == 0);
    for (Cpu = 1; Cpu < 4; Cpu++)
        WorldAttach(&World, Cpu, NULL);
    SpaceDestroy(&World, 0, &Space);
    MiSegmentDereference(Segment);
    WorldExpectClean(&World, 256);
    FileDestroy(&File);
    WorldDestroy(&World);
}

static
void
SectionSharedDataFile(void)
{
    TEST_WORLD World;
    TEST_FILE File;
    MI_ADDRESS_SPACE A, B;
    MI_MEMORY_INFORMATION Info;
    PMI_SEGMENT Segment;
    PMI_SEGMENT ReadOnly;
    ULONG64 BaseA = 0, BaseB = 0, Base = 0;
    ULONG64 FrameA, FrameB, Leaf;
    ULONG64 Size = 0x40000 + 100;
    ULONG64 ViewSize;
    NTSTATUS Status;
    UCHAR Byte;
    ULONG Old;
    ULONG i;

    WorldCreate(&World, 2048, 2, 100000);
    World.Machine.StrictTlb = TRUE;
    FileCreate(&File, 0x100000);
    SpaceCreate(&World, 0, &A);
    SpaceCreate(&World, 1, &B);

    CHECK(MiSegmentCreate(&World.System, MiSegmentDataFile, 0, MI_PROT_READWRITE, &TestFileOps, &File, NULL, 0,
                          &Segment) == STATUS_SECTION_TOO_BIG);
    CHECK(MiSegmentCreate(&World.System, MiSegmentDataFile, Size, MI_PROT_READWRITE, NULL, NULL, NULL, 0,
                          &Segment) == STATUS_INVALID_PARAMETER);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, Size, MI_PROT_READWRITE, &TestFileOps, &File,
                                     NULL, 0, &Segment)));
    CHECK(Segment->PageCount == 65);

    CHECK(Map(&A, Segment, &BaseA, 0x1000, 0, MI_PROT_READWRITE) == STATUS_INVALID_PARAMETER);
    CHECK(Map(&A, Segment, &BaseA, 0, 0x100000, MI_PROT_READWRITE) == STATUS_INVALID_VIEW_SIZE);
    CHECK(Map(&A, Segment, &BaseA, 0x100000, 0, MI_PROT_READWRITE) == STATUS_INVALID_VIEW_SIZE);
    CHECK(Map(&A, Segment, &BaseA, 0, 0, MI_PROT_NONE) == STATUS_INVALID_PAGE_PROTECTION);

    ViewSize = 0;
    CHECK(NT_SUCCESS(MiMapView(&A, Segment, &BaseA, 0, &ViewSize, MI_PROT_READWRITE, 0)));
    CHECK(ViewSize == 65 * 4096 && (BaseA & (KB64 - 1)) == 0);
    CHECK(NT_SUCCESS(Map(&B, Segment, &BaseB, 0, 0, MI_PROT_READONLY)));
    CHECK(Segment->MappedViews == 2);
    CHECK(Map(&B, Segment, &BaseB, 0, 0, MI_PROT_READONLY) == STATUS_CONFLICTING_ADDRESSES);

    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, BaseA + 0x2000, &Info)));
    CHECK(Info.State == MI_MEM_COMMIT && Info.Type == MI_MEM_MAPPED && Info.Protect == MI_PROT_READWRITE);
    CHECK(Info.AllocationBase == BaseA && Info.RegionSize == 63 * 4096);

    for (i = 0; i < 8; i++)
    {
        CHECK(NT_SUCCESS(UserRead(&World, 1, BaseB + i * 4096 + 5, &Byte, 1)));
        CHECK(Byte == File.Data[i * 4096 + 5]);
    }
    CHECK(File.Reads == 8);

    CHECK(NT_SUCCESS(UserRead(&World, 0, BaseA + 0x40000 + 99, &Byte, 1)) && Byte == File.Data[0x40000 + 99]);
    CHECK(NT_SUCCESS(UserRead(&World, 0, BaseA + 0x40000 + 100, &Byte, 1)) && Byte == 0);
    CHECK(UserRead(&World, 0, BaseA + 0x41000, &Byte, 1) == STATUS_ACCESS_VIOLATION);

    CHECK(NT_SUCCESS(UserWrite64(&World, 0, BaseA + 0x3000, 0xFEEDFACECAFEBEEFULL)));
    CHECK(UserRead64(&World, 1, BaseB + 0x3000, &Status) == 0xFEEDFACECAFEBEEFULL);
    CHECK(File.Reads == 9);
    CHECK(MachineProbe(&World.Machine, 0, BaseA + 0x3000, &FrameA, &Leaf));
    CHECK(MachineProbe(&World.Machine, 1, BaseB + 0x3000, &FrameB, &Leaf));
    CHECK(FrameA == FrameB);
    CHECK(World.PfnArray[FrameA].ShareCount == 2 && (World.PfnArray[FrameA].Flags & MI_PFN_FLAG_PROTOTYPE));
    CHECK(UserWrite64(&World, 1, BaseB + 0x3000, 1) == STATUS_ACCESS_VIOLATION);

    CHECK(File.Writes == 0);
    {
        ULONG64 FlushBase = BaseA + 0x3010;
        ULONG64 FlushSize = 0x20;
        ULONG64 CommitBase = BaseA + 0x1000;
        ULONG64 CommitSize = 0x2000;

        CHECK(MiAllocateVirtualMemory(&A, &CommitBase, &CommitSize, MI_MEM_COMMIT, MI_PROT_READWRITE) ==
              STATUS_ALREADY_COMMITTED);
        CHECK(NT_SUCCESS(MiFlushVirtualMemory(&A, &FlushBase, &FlushSize, TRUE)));
        CHECK(FlushBase == BaseA + 0x3000 && FlushSize == 0x1000);
        CHECK(File.Writes == 1 && *(ULONG64 *)(File.Data + 0x3000) == 0xFEEDFACECAFEBEEFULL);
        CHECK(NT_SUCCESS(UserWrite64(&World, 0, BaseA + 0x3000, 0xFEEDFACECAFEBEEFULL)));
        File.Writes = 0;
        FlushBase = 0x1000;
        CHECK(MiFlushVirtualMemory(&A, &FlushBase, &FlushSize, TRUE) == STATUS_NOT_MAPPED_VIEW);
    }
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, Size)));
    CHECK(File.Writes == 1);
    CHECK(*(ULONG64 *)(File.Data + 0x3000) == 0xFEEDFACECAFEBEEFULL);
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, Size)));
    CHECK(File.Writes == 1);

    CHECK(NT_SUCCESS(MiProtectVirtualMemory(&A, &(ULONG64){BaseA + 0x3000}, &(ULONG64){0x1000}, MI_PROT_READONLY,
                                            &Old)));
    CHECK(Old == MI_PROT_READWRITE);
    CHECK(UserWrite64(&World, 0, BaseA + 0x3000, 1) == STATUS_ACCESS_VIOLATION);
    CHECK(UserRead64(&World, 0, BaseA + 0x3000, &Status) == 0xFEEDFACECAFEBEEFULL);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, BaseA + 0x3000, &Info)));
    CHECK(Info.Protect == MI_PROT_READONLY && Info.RegionSize == 0x1000);
    CHECK(NT_SUCCESS(MiProtectVirtualMemory(&A, &(ULONG64){BaseA + 0x3000}, &(ULONG64){0x1000}, MI_PROT_READWRITE,
                                            &Old)));
    CHECK(Old == MI_PROT_READONLY);
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, BaseA + 0x3008, 0x77)));
    CHECK(MiProtectVirtualMemory(&B, &(ULONG64){BaseB}, &(ULONG64){0x1000}, MI_PROT_READWRITE | MI_PROT_GUARD,
                                 &Old) == STATUS_INVALID_PAGE_PROTECTION);
    CHECK(NT_SUCCESS(MiProtectVirtualMemory(&B, &(ULONG64){BaseB}, &(ULONG64){0x1000},
                                            MI_PROT_READONLY | MI_PROT_GUARD, &Old)));
    CHECK(UserRead(&World, 1, BaseB + 5, &Byte, 1) == STATUS_GUARD_PAGE_VIOLATION);
    CHECK(NT_SUCCESS(UserRead(&World, 1, BaseB + 5, &Byte, 1)) && Byte == File.Data[5]);

    CHECK(MiFreeVirtualMemory(&A, &(ULONG64){BaseA}, &(ULONG64){0}, MI_MEM_RELEASE) == STATUS_UNABLE_TO_DELETE_SECTION);
    CHECK(MiSegmentPurge(Segment, 0, 0) == FALSE);

    CHECK(MiTrimAddressSpace(&A, 1000, TRUE) != 0);
    CHECK(MI_ATOMIC_READ64(&A.ResidentPages) == 0);
    CHECK(World.PfnArray[FrameA].ShareCount == 1);
    CHECK(UserRead64(&World, 0, BaseA + 0x3008, &Status) == 0x77);
    CHECK(File.Reads == 9);

    CHECK(NT_SUCCESS(MiUnmapView(&A, BaseA + 0x5000)));
    CHECK(MiUnmapView(&A, BaseA) == STATUS_NOT_MAPPED_VIEW);
    CHECK(World.PfnArray[FrameA].State == MiPageActive);
    CHECK(NT_SUCCESS(MiUnmapView(&B, BaseB)));
    CHECK(Segment->MappedViews == 0);
    CHECK(World.PfnArray[FrameA].State == MiPageModified);
    CHECK(MiSegmentIsResident(Segment, 0, 0x8000));
    CHECK(!MiSegmentIsResident(Segment, 0, 0x10000));

    CHECK(MiWriteModifiedPages(&World.System, 100) == 1);
    CHECK(File.Writes == 2 && *(ULONG64 *)(File.Data + 0x3008) == 0x77);
    CHECK(World.PfnArray[FrameA].State == MiPageStandby);

    BaseA = 0;
    CHECK(NT_SUCCESS(Map(&A, Segment, &BaseA, 0, 0x10000, MI_PROT_READONLY)));
    CHECK(UserRead64(&World, 0, BaseA + 0x3008, &Status) == 0x77);
    CHECK(File.Reads == 9);
    CHECK(MI_ATOMIC_READ64(&A.PrototypeFaults) != 0);
    CHECK(NT_SUCCESS(MiUnmapView(&A, BaseA)));

    CHECK(MiSegmentPurge(Segment, 0, 0) == TRUE);
    CHECK(!MiSegmentIsResident(Segment, 0, 0x1000));
    CHECK(NT_SUCCESS(MiSegmentMakeResident(Segment, 0, 0x10000)));
    CHECK(File.Reads == 25);
    CHECK(MiSegmentIsResident(Segment, 0, 0x10000));
    BaseA = 0;
    CHECK(NT_SUCCESS(Map(&A, Segment, &BaseA, 0, 0x10000, MI_PROT_READWRITE)));
    for (i = 0; i < 16; i++)
        UserRead64(&World, 0, BaseA + i * 4096, &Status);
    CHECK(File.Reads == 25);

    CHECK(NT_SUCCESS(MiSegmentMarkDirty(Segment, 0x5000, 0x2000)));
    File.Writes = 0;
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0x5000, 0x1000)));
    CHECK(File.Writes == 1);
    File.FailWrites = 1;
    CHECK(!NT_SUCCESS(MiSegmentFlush(Segment, 0, Size)));
    File.FailWrites = 0;
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, Size)));
    CHECK(File.Writes == 2);

    CHECK(MiSegmentCreate(&World.System, MiSegmentDataFile, Size, MI_PROT_READONLY, &TestFileOps, &File, NULL, 0,
                          &ReadOnly) == STATUS_SUCCESS);
    CHECK(Map(&B, ReadOnly, &Base, 0, 0, MI_PROT_READWRITE) == STATUS_SECTION_PROTECTION);
    CHECK(NT_SUCCESS(Map(&B, ReadOnly, &Base, 0, 0, MI_PROT_READONLY)));
    CHECK(MiProtectVirtualMemory(&B, &(ULONG64){Base}, &(ULONG64){0x1000}, MI_PROT_READWRITE, &Old) ==
          STATUS_SECTION_PROTECTION);
    File.FailReads = 1;
    UserRead64(&World, 1, Base, &Status);
    CHECK(Status == STATUS_IN_PAGE_ERROR);
    File.FailReads = 0;
    UserRead64(&World, 1, Base, &Status);
    CHECK(NT_SUCCESS(Status));
    MiSegmentDereference(ReadOnly);

    {
        ULONG64 Limited = 0;
        ULONG64 LimitedSize = 0x10000;

        CHECK(MiMapViewEx(&B, Segment, &Limited, 0, &LimitedSize, MI_PROT_READWRITE, 0, ~0ULL, MI_PROT_READONLY, TRUE) ==
              STATUS_SECTION_PROTECTION);
        CHECK(NT_SUCCESS(MiMapViewEx(&B, Segment, &Limited, 0, &LimitedSize, MI_PROT_READONLY, 0, ~0ULL,
                                     MI_PROT_READONLY, TRUE)));
        CHECK(MiProtectVirtualMemory(&B, &(ULONG64){Limited}, &(ULONG64){0x1000}, MI_PROT_READWRITE, &Old) ==
              STATUS_SECTION_PROTECTION);
        CHECK(NT_SUCCESS(MiProtectVirtualMemory(&B, &(ULONG64){Limited}, &(ULONG64){0x1000}, MI_PROT_WRITECOPY,
                                                &Old)));
        CHECK(NT_SUCCESS(MiUnmapView(&B, Limited)));
    }

    CHECK(NT_SUCCESS(MiSegmentExtend(Segment, 0x80000)));
    CHECK(Segment->PageCount == 128);
    Base = 0;
    CHECK(NT_SUCCESS(Map(&B, Segment, &Base, 0x40000, 0x40000, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserRead(&World, 1, Base + 200, &Byte, 1)) && Byte == File.Data[0x40000 + 200]);
    CHECK(NT_SUCCESS(UserWrite64(&World, 1, Base + 0x20000, 0xABCDEF)));
    File.Writes = 0;

    MiSegmentDereference(Segment);
    SpaceDestroy(&World, 0, &A);
    SpaceDestroy(&World, 1, &B);
    CHECK(File.Writes == 1 && *(ULONG64 *)(File.Data + 0x60000) == 0xABCDEF);
    CHECK(IsListEmpty(&World.System.SegmentList));

    WorldExpectClean(&World, 2048);
    FileDestroy(&File);
    WorldDestroy(&World);
}

static
void
SectionPageFileBacked(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE A, B;
    PMI_SEGMENT Segment;
    PMI_SEGMENT Big;
    ULONG64 BaseA = 0, BaseB = 0;
    NTSTATUS Status;
    ULONG Frame;
    ULONG Held[512];
    ULONG HeldCount = 0;
    ULONG i;

    WorldCreate(&World, 512, 2, 1000);
    World.Machine.StrictTlb = TRUE;
    WorldAttachPageFile(&World, 1024);
    SpaceCreate(&World, 0, &A);
    SpaceCreate(&World, 1, &B);

    CHECK(MiSegmentCreate(&World.System, MiSegmentPageFileBacked, 2000 * 4096, MI_PROT_READWRITE, NULL, NULL, NULL,
                          0, &Big) == STATUS_COMMITMENT_LIMIT);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentPageFileBacked, 64 * 4096, MI_PROT_READWRITE, NULL,
                                     NULL, NULL, 0, &Segment)));
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 64);
    CHECK(MiSegmentExtend(Segment, 2000 * 4096) == STATUS_COMMITMENT_LIMIT);
    CHECK(NT_SUCCESS(MiSegmentExtend(Segment, 128 * 4096)));
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 128);

    CHECK(NT_SUCCESS(Map(&A, Segment, &BaseA, 0, 0, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(Map(&B, Segment, &BaseB, 0, 0, MI_PROT_READWRITE)));

    for (i = 0; i < 128; i++)
        CHECK(NT_SUCCESS(UserWrite64(&World, i & 1, ((i & 1) ? BaseB : BaseA) + i * 4096, 0x5EC70000 + i)));
    for (i = 0; i < 128; i++)
        CHECK(UserRead64(&World, !(i & 1), ((i & 1) ? BaseA : BaseB) + i * 4096, &Status) == 0x5EC70000 + i);

    CHECK(MiTrimAddressSpace(&A, 1000, TRUE) == 128);
    CHECK(MiPfnListCount(&World.System.Pfn, MiPageModified) == 0);
    CHECK(MiTrimAddressSpace(&B, 1000, TRUE) == 128);
    CHECK(MiPfnListCount(&World.System.Pfn, MiPageModified) == 128);
    CHECK(MiWriteModifiedPages(&World.System, 1000) == 128);
    CHECK(World.Paging.PageFile.SlotsInUse == 128);

    while ((Frame = MiPfnAllocatePage(&World.System.Pfn, TEST_ANY_FRAME)) != MI_FRAME_INVALID)
        Held[HeldCount++] = Frame;
    CHECK(MiPfnListCount(&World.System.Pfn, MiPageStandby) == 0);
    for (i = 0; i < HeldCount; i++)
        MiPfnShareDecrement(&World.System.Pfn, Held[i], TRUE);

    for (i = 0; i < 128; i++)
        CHECK(UserRead64(&World, 0, BaseA + i * 4096, &Status) == 0x5EC70000 + i);
    CHECK(MI_ATOMIC_READ64(&World.Paging.PageFile.PagesRead) == 128);

    CHECK(NT_SUCCESS(MiUnmapView(&A, BaseA)));
    CHECK(NT_SUCCESS(MiUnmapView(&B, BaseB)));
    MiSegmentDereference(Segment);
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 0);

    SpaceDestroy(&World, 0, &A);
    SpaceDestroy(&World, 1, &B);
    WorldExpectClean(&World, 512);
    WorldDestroy(&World);
}

static
void
SectionViewCommitCompatibility(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE A;
    MI_MEMORY_INFORMATION Info;
    PMI_SEGMENT Segment;
    ULONG64 Base = 0;
    ULONG64 Commit;
    ULONG64 CommitSize;
    ULONG64 Private;
    ULONG64 PrivateSize;
    ULONG Old;

    WorldCreate(&World, 512, 1, 1000);
    World.Machine.StrictTlb = TRUE;
    WorldAttachPageFile(&World, 1024);
    SpaceCreate(&World, 0, &A);

    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentPageFileBacked, 4 * 4096, MI_PROT_READWRITE, NULL,
                                     NULL, NULL, 0, &Segment)));
    CHECK(NT_SUCCESS(Map(&A, Segment, &Base, 0, 0, MI_PROT_READONLY)));

    CHECK(MiProtectVirtualMemory(&A, &(ULONG64){Base}, &(ULONG64){PAGE_SIZE}, MI_PROT_READWRITE, &Old) ==
          STATUS_INVALID_PAGE_PROTECTION);
    CHECK(MiProtectVirtualMemory(&A, &(ULONG64){Base}, &(ULONG64){PAGE_SIZE}, MI_PROT_EXECUTE_READ, &Old) ==
          STATUS_SECTION_PROTECTION);
    CHECK(NT_SUCCESS(MiProtectVirtualMemory(&A, &(ULONG64){Base}, &(ULONG64){PAGE_SIZE}, MI_PROT_WRITECOPY, &Old)));
    CHECK(NT_SUCCESS(MiProtectVirtualMemory(&A, &(ULONG64){Base}, &(ULONG64){PAGE_SIZE}, MI_PROT_NOACCESS, &Old)));

    Commit = Base + PAGE_SIZE;
    CommitSize = PAGE_SIZE;
    CHECK(MiAllocateVirtualMemory(&A, &Commit, &CommitSize, MI_MEM_COMMIT, MI_PROT_READWRITE) ==
          STATUS_INVALID_PAGE_PROTECTION);
    Commit = Base + PAGE_SIZE;
    CommitSize = PAGE_SIZE;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&A, &Commit, &CommitSize, MI_MEM_COMMIT, MI_PROT_NOACCESS)));
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, Base + PAGE_SIZE, &Info)));
    CHECK(Info.Protect == MI_PROT_NOACCESS);
    Commit = Base + PAGE_SIZE;
    CommitSize = PAGE_SIZE;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&A, &Commit, &CommitSize, MI_MEM_COMMIT, MI_PROT_READONLY)));
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, Base + PAGE_SIZE, &Info)));
    CHECK(Info.Protect == MI_PROT_READONLY);
    Commit = Base + PAGE_SIZE;
    CommitSize = PAGE_SIZE;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&A, &Commit, &CommitSize, MI_MEM_COMMIT, MI_PROT_WRITECOPY)));
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, Base + PAGE_SIZE, &Info)));
    CHECK(Info.Protect == MI_PROT_WRITECOPY);

    Private = 0;
    PrivateSize = PAGE_SIZE;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&A, &Private, &PrivateSize, MI_MEM_RESERVE, MI_PROT_READWRITE)));
    CHECK(MiAllocateVirtualMemory(&A, &Private, &PrivateSize, MI_MEM_COMMIT, MI_PROT_WRITECOPY) ==
          STATUS_INVALID_PAGE_PROTECTION);
    CHECK(MiAllocateVirtualMemory(&A, &(ULONG64){0}, &(ULONG64){PAGE_SIZE}, MI_MEM_RESERVE | MI_MEM_COMMIT,
                                  MI_PROT_WRITECOPY) == STATUS_INVALID_PAGE_PROTECTION);
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&A, &Private, &(ULONG64){0}, MI_MEM_RELEASE)));

    CHECK(NT_SUCCESS(MiUnmapView(&A, Base)));
    MiSegmentDereference(Segment);

    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentPageFileBacked, 4 * 4096, MI_PROT_EXECUTE_READWRITE, NULL,
                                     NULL, NULL, 0, &Segment)));
    Base = 0;
    CHECK(NT_SUCCESS(Map(&A, Segment, &Base, 0, 0, MI_PROT_EXECUTE_WRITECOPY)));
    {
        static const ULONG Allowed[] = { MI_PROT_READONLY, MI_PROT_WRITECOPY, MI_PROT_EXECUTE, MI_PROT_EXECUTE_READ,
                                         MI_PROT_EXECUTE_WRITECOPY };
        static const ULONG Walk[] = { MI_PROT_NOACCESS, MI_PROT_READONLY, MI_PROT_READWRITE, MI_PROT_WRITECOPY,
                                      MI_PROT_EXECUTE, MI_PROT_EXECUTE_READ, MI_PROT_EXECUTE_READWRITE,
                                      MI_PROT_EXECUTE_WRITECOPY };
        ULONG k;

        for (k = 0; k < sizeof(Walk) / sizeof(Walk[0]); k++)
            MiProtectVirtualMemory(&A, &(ULONG64){Base}, &(ULONG64){PAGE_SIZE}, Walk[k], &Old);

        for (k = 0; k < sizeof(Allowed) / sizeof(Allowed[0]); k++)
        {
            Commit = Base;
            CommitSize = PAGE_SIZE;
            CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&A, &Commit, &CommitSize, MI_MEM_COMMIT, Allowed[k])));
        }
        Commit = Base;
        CommitSize = PAGE_SIZE;
        CHECK(MiAllocateVirtualMemory(&A, &Commit, &CommitSize, MI_MEM_COMMIT, MI_PROT_READWRITE) ==
              STATUS_INVALID_PAGE_PROTECTION);
    }
    CHECK(NT_SUCCESS(MiUnmapView(&A, Base)));
    MiSegmentDereference(Segment);
    SpaceDestroy(&World, 0, &A);
    WorldExpectClean(&World, 512);
    WorldDestroy(&World);
}

static
void
SectionReservedPageFile(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE A;
    MI_MEMORY_INFORMATION Info;
    PMI_SEGMENT Segment;
    ULONG64 Base = 0;
    ULONG64 Limited = 0;
    ULONG64 LimitedSize = 16 * 4096;
    ULONG64 Commit;
    ULONG64 CommitSize;
    ULONG Old;
    NTSTATUS Status;

    WorldCreate(&World, 512, 1, 1000);
    World.Machine.StrictTlb = TRUE;
    WorldAttachPageFile(&World, 1024);
    SpaceCreate(&World, 0, &A);

    CHECK(NT_SUCCESS(MiSegmentCreateReserved(&World.System, 16 * 4096, MI_PROT_EXECUTE_READWRITE, NULL, NULL,
                                             &Segment)));
    CHECK(Segment->Reserved);
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 0);
    CHECK(NT_SUCCESS(Map(&A, Segment, &Base, 0, 0, MI_PROT_READWRITE)));

    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, Base, &Info)));
    CHECK(Info.State == MI_MEM_RESERVE && Info.RegionSize == 16 * 4096 && Info.Protect == 0);
    UserRead64(&World, 0, Base, &Status);
    CHECK(Status == STATUS_ACCESS_VIOLATION);

    CHECK(NT_SUCCESS(MiSegmentCommitPages(Segment, 2, 4)));
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 4);
    CHECK(NT_SUCCESS(MiSegmentCommitPages(Segment, 4, 4)));
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 6);
    CHECK(NT_SUCCESS(MiSegmentCommitPages(Segment, 14, 100)));
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 8);
    CHECK(NT_SUCCESS(MiSegmentCommitPages(Segment, 40, 1)));
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 8);

    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, Base + 2 * 4096, &Info)));
    CHECK(Info.State == MI_MEM_COMMIT && Info.RegionSize == 6 * 4096 && Info.Protect == MI_PROT_READWRITE);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, Base + 8 * 4096, &Info)));
    CHECK(Info.State == MI_MEM_RESERVE && Info.RegionSize == 6 * 4096);

    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 2 * 4096, 0x5EC0000000000002ULL)));
    CHECK(UserRead64(&World, 0, Base + 2 * 4096, &Status) == 0x5EC0000000000002ULL);
    CHECK(UserRead64(&World, 0, Base + 15 * 4096, &Status) == 0 && NT_SUCCESS(Status));
    UserRead64(&World, 0, Base + 8 * 4096, &Status);
    CHECK(Status == STATUS_ACCESS_VIOLATION);

    Commit = Base + 8 * 4096;
    CommitSize = 2 * 4096;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&A, &Commit, &CommitSize, MI_MEM_COMMIT, MI_PROT_READONLY)));
    CHECK(Commit == Base + 8 * 4096 && CommitSize == 2 * 4096);
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 10);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, Base + 8 * 4096, &Info)));
    CHECK(Info.State == MI_MEM_COMMIT && Info.RegionSize == 2 * 4096 && Info.Protect == MI_PROT_READONLY);
    CHECK(UserRead64(&World, 0, Base + 9 * 4096, &Status) == 0 && NT_SUCCESS(Status));
    CHECK(UserWrite64(&World, 0, Base + 9 * 4096, 1) == STATUS_ACCESS_VIOLATION);

    CHECK(NT_SUCCESS(MiMapViewEx(&A, Segment, &Limited, 0, &LimitedSize, MI_PROT_NOACCESS, 0, ~0ULL,
                                 MI_PROT_READWRITE, TRUE)));
    Commit = Limited + 12 * 4096;
    CommitSize = 4096;
    Old = 0;
    CHECK(MiProtectVirtualMemory(&A, &Commit, &CommitSize, MI_PROT_READWRITE, &Old) == STATUS_SECTION_PROTECTION);
    CHECK(Old == MI_PROT_NOACCESS);
    CHECK(MiAllocateVirtualMemory(&A, &Commit, &CommitSize, MI_MEM_COMMIT, MI_PROT_EXECUTE_READWRITE) ==
          STATUS_SECTION_PROTECTION);
    CHECK(MiAllocateVirtualMemory(&A, &Commit, &CommitSize, MI_MEM_COMMIT, MI_PROT_READONLY) ==
          STATUS_SECTION_PROTECTION);
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 10);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, Limited + 12 * 4096, &Info)));
    CHECK(Info.State == MI_MEM_RESERVE);
    Commit = Base + 13 * 4096;
    CommitSize = 4096;
    CHECK(MiAllocateVirtualMemory(&A, &Commit, &CommitSize, MI_MEM_COMMIT, MI_PROT_EXECUTE_READ) ==
          STATUS_SECTION_PROTECTION);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, Base + 13 * 4096, &Info)));
    CHECK(Info.State == MI_MEM_RESERVE);
    Commit = Limited + 12 * 4096;
    CommitSize = 4096;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&A, &Commit, &CommitSize, MI_MEM_COMMIT, MI_PROT_NOACCESS)));
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 11);
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 12 * 4096, 0x5EC000000000000CULL)));
    CHECK(UserRead64(&World, 0, Base + 12 * 4096, &Status) == 0x5EC000000000000CULL);
    Commit = Limited + 2 * 4096;
    CommitSize = 4096;
    CHECK(MiProtectVirtualMemory(&A, &Commit, &CommitSize, MI_PROT_EXECUTE_READWRITE, &Old) ==
          STATUS_SECTION_PROTECTION);
    CHECK(NT_SUCCESS(MiUnmapView(&A, Limited)));

    CHECK(NT_SUCCESS(MiSegmentExtend(Segment, 32 * 4096)));
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 11);
    CHECK(NT_SUCCESS(MiSegmentCommitPages(Segment, 30, 2)));
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 13);

    CHECK(NT_SUCCESS(MiUnmapView(&A, Base)));
    MiSegmentDereference(Segment);
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 0);

    SpaceDestroy(&World, 0, &A);
    WorldExpectClean(&World, 512);
    WorldDestroy(&World);
}

static
ULONG
SegmentChunks(
    _In_ PMI_SEGMENT Segment)
{
    PMI_CHUNK_INDEX Index;
    ULONG Count = 0;

    for (Index = Segment->ChunkIndex; Index != NULL; Index = Index->Next)
        Count++;
    return Count;
}

static
void
SectionReservedPageFileSparse(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE A;
    MI_MEMORY_INFORMATION Info;
    PMI_SEGMENT Segment;
    ULONG64 Size = 0x20000000000ULL;
    ULONG64 Base = 0;
    ULONG64 View = 0x10000000ULL;
    ULONG64 Far = 0x4000000ULL;
    NTSTATUS Status;

    WorldCreate(&World, 512, 1, 1000);
    World.Machine.StrictTlb = TRUE;
    WorldAttachPageFile(&World, 1024);
    SpaceCreate(&World, 0, &A);

    CHECK(NT_SUCCESS(MiSegmentCreateReserved(&World.System, Size, MI_PROT_READWRITE, NULL, NULL, &Segment)));
    CHECK(Segment->Reserved);
    CHECK(MI_ATOMIC_READ64(&Segment->PageCount) == (LONG64)(Size >> 12));
    CHECK(SegmentChunks(Segment) == 0);
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 0);

    CHECK(NT_SUCCESS(MiMapViewEx(&A, Segment, &Base, Far * 4096, &View, MI_PROT_READWRITE, 0, ~0ULL, 0, FALSE)));
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, Base, &Info)));
    CHECK(Info.State == MI_MEM_RESERVE);
    UserRead64(&World, 0, Base, &Status);
    CHECK(Status == STATUS_ACCESS_VIOLATION);
    CHECK(SegmentChunks(Segment) == 0);

    CHECK(NT_SUCCESS(MiSegmentCommitPages(Segment, Far + 3, 2)));
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 2);
    CHECK(SegmentChunks(Segment) == 1);
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 3 * 4096, 0x5EC0000000000003ULL)));
    CHECK(UserRead64(&World, 0, Base + 3 * 4096, &Status) == 0x5EC0000000000003ULL);
    CHECK(UserRead64(&World, 0, Base + 4 * 4096, &Status) == 0 && NT_SUCCESS(Status));
    UserRead64(&World, 0, Base + 5 * 4096, &Status);
    CHECK(Status == STATUS_ACCESS_VIOLATION);
    CHECK(SegmentChunks(Segment) == 1);

    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, Base + 3 * 4096, &Info)));
    CHECK(Info.State == MI_MEM_COMMIT && Info.RegionSize == 2 * 4096);

    CHECK(NT_SUCCESS(MiUnmapView(&A, Base)));
    MiSegmentDereference(Segment);
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 0);

    SpaceDestroy(&World, 0, &A);
    WorldExpectClean(&World, 512);
    WorldDestroy(&World);
}

static
void
SectionReservedPageFileHuge(void)
{
    static const ULONG64 Pages[] = { 1ULL << 31, 1ULL << 35, 1ULL << 39 };
    TEST_WORLD World;
    MI_ADDRESS_SPACE A;
    MI_MEMORY_INFORMATION Info;
    PMI_SEGMENT Segment;
    ULONG64 View = 0x10000000ULL;
    NTSTATUS Status;
    ULONG i;

    WorldCreate(&World, 512, 1, 1000);
    World.Machine.StrictTlb = TRUE;
    WorldAttachPageFile(&World, 1024);
    SpaceCreate(&World, 0, &A);

    for (i = 0; i < RTL_NUMBER_OF(Pages); i++)
    {
        ULONG64 Far = Pages[i] - 0x10000;
        ULONG64 Base = 0;

        View = 0x10000000ULL;
        Status = MiSegmentCreateReserved(&World.System, Pages[i] << PAGE_SHIFT, MI_PROT_READWRITE, NULL, NULL, &Segment);
        CHECK(NT_SUCCESS(Status));
        if (!NT_SUCCESS(Status))
            continue;
        CHECK(MI_ATOMIC_READ64(&Segment->PageCount) == (LONG64)Pages[i] && SegmentChunks(Segment) == 0);
        CHECK(!MiSegmentHoldsFrames(Segment));

        CHECK(MiSegmentCommitPages(Segment, 0, Pages[i]) == STATUS_COMMITMENT_LIMIT);
        CHECK(MiSegmentCommitPages(Segment, 5, 1001) == STATUS_COMMITMENT_LIMIT);
        CHECK(SegmentChunks(Segment) == 0 && MI_ATOMIC_READ64(&World.System.CommittedPages) == 0);

        CHECK(NT_SUCCESS(MiMapViewEx(&A, Segment, &Base, Far << PAGE_SHIFT, &View, MI_PROT_READWRITE, 0, ~0ULL, 0, FALSE)));
        CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, Base, &Info)));
        CHECK(Info.State == MI_MEM_RESERVE && Info.RegionSize == View);

        CHECK(NT_SUCCESS(MiSegmentCommitPages(Segment, Far + 0x2003, 2)));
        CHECK(NT_SUCCESS(MiSegmentCommitPages(Segment, Pages[i] - 1, 1)));
        CHECK(NT_SUCCESS(MiSegmentCommitPages(Segment, 0, 1)));
        CHECK(SegmentChunks(Segment) == 3 && MI_ATOMIC_READ64(&World.System.CommittedPages) == 4);
        CHECK(NT_SUCCESS(MiSegmentCommitPages(Segment, Far + 0x2000, 8)));
        CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 10);

        CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, Base, &Info)));
        CHECK(Info.State == MI_MEM_RESERVE && Info.RegionSize == 0x2000ULL << PAGE_SHIFT);
        CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, Base + (0x2000ULL << PAGE_SHIFT), &Info)));
        CHECK(Info.State == MI_MEM_COMMIT && Info.RegionSize == 8ULL << PAGE_SHIFT);
        CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, Base + (0x2008ULL << PAGE_SHIFT), &Info)));
        CHECK(Info.State == MI_MEM_RESERVE && Info.RegionSize == (0x10000ULL - 0x2009) << PAGE_SHIFT);
        CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, Base + (0xFFFFULL << PAGE_SHIFT), &Info)));
        CHECK(Info.State == MI_MEM_COMMIT && Info.RegionSize == PAGE_SIZE);

        CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + (0xFFFFULL << PAGE_SHIFT), 0x5EC0000000000003ULL)));
        CHECK(UserRead64(&World, 0, Base + (0xFFFFULL << PAGE_SHIFT), &Status) == 0x5EC0000000000003ULL);
        CHECK(MiSegmentHoldsFrames(Segment));
        CHECK(NT_SUCCESS(MiUnmapView(&A, Base)));
        MiSegmentDereference(Segment);
        CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 0);
    }

    SpaceDestroy(&World, 0, &A);
    WorldExpectClean(&World, 512);
    WorldDestroy(&World);
}

static
void
SectionReservedGrowsTree(void)
{
    TEST_WORLD World;
    PMI_SEGMENT Segment;
    ULONG64 Pages = 16;
    ULONG Commits = 0;
    ULONG64 Page;

    WorldCreate(&World, 512, 1, 1000);
    CHECK(NT_SUCCESS(MiSegmentCreateReserved(&World.System, Pages << PAGE_SHIFT, MI_PROT_READWRITE, NULL, NULL,
                                             &Segment)));
    for (; Pages <= 1ULL << 42; Pages <<= 1)
    {
        CHECK(NT_SUCCESS(MiSegmentExtend(Segment, Pages << PAGE_SHIFT)));
        CHECK(NT_SUCCESS(MiSegmentCommitPages(Segment, Pages - 1, 1)));
        CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == (LONG64)++Commits);
        for (Page = 16; Page <= Pages; Page <<= 1)
        {
            CHECK(NT_SUCCESS(MiSegmentCommitPages(Segment, Page - 1, 1)));
        }
        CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == (LONG64)Commits);
    }
    MiSegmentDereference(Segment);
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 0);
    WorldExpectClean(&World, 512);
    WorldDestroy(&World);
}

#ifdef MM_HOST_ALLOC_TEST
static
void
SectionReservedCommitAllocationFailure(void)
{
    TEST_WORLD World;
    PMI_SEGMENT Segment;
    ULONG Allocated;

    WorldCreate(&World, 512, 1, 3000);
    CHECK(NT_SUCCESS(MiSegmentCreateReserved(&World.System, 1ULL << 43, MI_PROT_READWRITE, NULL, NULL, &Segment)));
    CHECK(NT_SUCCESS(MiSegmentCommitPages(Segment, 16, 1)));
    MiHostFailAllocationSize = sizeof(MI_CHUNK_INDEX);
    CHECK(MiSegmentCommitPages(Segment, 16, 2048) == STATUS_INSUFFICIENT_RESOURCES);
    CHECK(MiHostFailAllocationSize == 0);
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 1 && Segment->CommitCharge == 1);
    MiHostFailAllocationSize = 32 * (sizeof(PVOID) + sizeof(ULONG64));
    CHECK(MiSegmentCommitPages(Segment, 1ULL << 30, 1) == STATUS_INSUFFICIENT_RESOURCES);
    CHECK(MiHostFailAllocationSize == 0);
    Allocated = SegmentChunks(Segment);
    CHECK(Allocated == 1 && MI_ATOMIC_READ64(&World.System.CommittedPages) == 1);
    CHECK(NT_SUCCESS(MiSegmentCommitPages(Segment, 16, 2048)));
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 2048);
    MiSegmentDereference(Segment);
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 0);
    WorldExpectClean(&World, 512);
    WorldDestroy(&World);
}
#endif

static
void
SectionCopyOnWrite(void)
{
    TEST_WORLD World;
    TEST_FILE File;
    MI_ADDRESS_SPACE A, B;
    MI_MEMORY_INFORMATION Info;
    PMI_SEGMENT Segment;
    ULONG64 BaseA = 0, BaseB = 0, BaseC = 0;
    ULONG64 Original;
    NTSTATUS Status;

    WorldCreate(&World, 1024, 2, 100000);
    World.Machine.StrictTlb = TRUE;
    WorldAttachPageFile(&World, 256);
    FileCreate(&File, 0x20000);
    SpaceCreate(&World, 0, &A);
    SpaceCreate(&World, 1, &B);

    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, 0x20000, MI_PROT_READONLY, &TestFileOps,
                                     &File, NULL, 0, &Segment)));
    CHECK(NT_SUCCESS(Map(&A, Segment, &BaseA, 0, 0, MI_PROT_WRITECOPY)));
    CHECK(NT_SUCCESS(Map(&B, Segment, &BaseB, 0, 0, MI_PROT_WRITECOPY)));

    Original = *(ULONG64 *)(File.Data + 0x4000);
    CHECK(UserRead64(&World, 0, BaseA + 0x4000, &Status) == Original);
    CHECK(UserRead64(&World, 1, BaseB + 0x4000, &Status) == Original);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, BaseA + 0x4000, &Info)));
    CHECK(Info.Protect == MI_PROT_WRITECOPY);

    CHECK(NT_SUCCESS(UserWrite64(&World, 0, BaseA + 0x4000, 0x1111)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, BaseA + 0x6000, 0x2222)));
    CHECK(MI_ATOMIC_READ64(&A.CopyOnWriteFaults) == 2);
    CHECK(MI_ATOMIC_READ64(&A.CommittedPages) == 0x20);
    CHECK(UserRead64(&World, 0, BaseA + 0x4000, &Status) == 0x1111);
    CHECK(UserRead64(&World, 0, BaseA + 0x4008, &Status) == *(ULONG64 *)(File.Data + 0x4008));
    CHECK(UserRead64(&World, 1, BaseB + 0x4000, &Status) == Original);
    CHECK(UserRead64(&World, 1, BaseB + 0x6000, &Status) == *(ULONG64 *)(File.Data + 0x6000));
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, BaseA + 0x4000, &Info)));
    CHECK(Info.Protect == MI_PROT_READWRITE && Info.RegionSize == 0x1000);

    CHECK(MiTrimAddressSpace(&A, 1000, TRUE) != 0);
    CHECK(MiWriteModifiedPages(&World.System, 1000) == 2);
    CHECK(File.Writes == 0);
    CHECK(UserRead64(&World, 0, BaseA + 0x4000, &Status) == 0x1111);
    CHECK(UserRead64(&World, 0, BaseA + 0x6000, &Status) == 0x2222);

    World.System.CommitLimit = MI_ATOMIC_READ64(&World.System.CommittedPages);
    CHECK(Map(&B, Segment, &BaseC, 0, 0, MI_PROT_WRITECOPY) == STATUS_COMMITMENT_LIMIT);
    CHECK(NT_SUCCESS(UserWrite64(&World, 1, BaseB + 0x8000, 1)));
    CHECK(MI_ATOMIC_READ64(&B.CommittedPages) == 0x20);
    World.System.CommitLimit = 100000;
    MiSegmentDereference(Segment);

    CHECK(NT_SUCCESS(MiUnmapView(&A, BaseA)));
    CHECK(MI_ATOMIC_READ64(&A.CommittedPages) == 0);
    SpaceDestroy(&World, 0, &A);
    SpaceDestroy(&World, 1, &B);
    CHECK(File.Writes == 0 && *(ULONG64 *)(File.Data + 0x4000) == Original);

    WorldExpectClean(&World, 1024);
    FileDestroy(&File);
    WorldDestroy(&World);
}

typedef struct _COW_OWNER
{
    LONG64 Used;
    KIRQL HighestIrql;
    BOOLEAN Refuse;
} COW_OWNER;

static
BOOLEAN
CowOwnerCharge(_In_ PVOID Owner, _In_ LONG64 Pages)
{
    COW_OWNER *Budget = Owner;

    if (MiHostIrql > Budget->HighestIrql)
        Budget->HighestIrql = MiHostIrql;
    if (Budget->Refuse)
        return FALSE;
    Budget->Used += Pages;
    return TRUE;
}

static
VOID
CowOwnerReturn(_In_ PVOID Owner, _In_ LONG64 Pages)
{
    COW_OWNER *Budget = Owner;

    if (MiHostIrql > Budget->HighestIrql)
        Budget->HighestIrql = MiHostIrql;
    Budget->Used -= Pages;
}

static
void
SectionCopyOnWriteOwnerCharge(void)
{
    TEST_WORLD World;
    TEST_FILE File;
    MI_ADDRESS_SPACE A;
    PMI_SEGMENT Segment;
    COW_OWNER Owner = { 0, 0, FALSE };
    ULONG64 BaseA = 0, BaseB = 0;
    NTSTATUS Status;

    WorldCreate(&World, 1024, 1, 100000);
    WorldAttachPageFile(&World, 256);
    FileCreate(&File, 0x10000);
    SpaceCreate(&World, 0, &A);
    World.System.ChargeOwnerCommit = CowOwnerCharge;
    World.System.ReturnOwnerCommit = CowOwnerReturn;
    A.CommitOwner = &Owner;

    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, 0x10000, MI_PROT_READONLY, &TestFileOps,
                                     &File, NULL, 0, &Segment)));
    CHECK(NT_SUCCESS(Map(&A, Segment, &BaseA, 0, 0, MI_PROT_WRITECOPY)));
    CHECK(Owner.Used == 16 && MI_ATOMIC_READ64(&A.CommittedPages) == 16);

    CHECK(UserRead64(&World, 0, BaseA + 0x2000, &Status) == *(ULONG64 *)(File.Data + 0x2000));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, BaseA + 0x2000, 0x5151)));
    CHECK(MI_ATOMIC_READ64(&A.CopyOnWriteFaults) == 1);
    CHECK(Owner.Used == 16 && MI_ATOMIC_READ64(&A.CommittedPages) == 16);
    CHECK(Owner.HighestIrql <= 1);

    Owner.Refuse = TRUE;
    CHECK(UserRead64(&World, 0, BaseA + 0x4000, &Status) == *(ULONG64 *)(File.Data + 0x4000));
    CHECK(Map(&A, Segment, &BaseB, 0, 0, MI_PROT_WRITECOPY) == STATUS_COMMITMENT_LIMIT);
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, BaseA + 0x4000, 0x5252)));
    CHECK(Owner.Used == 16 && MI_ATOMIC_READ64(&A.CommittedPages) == 16);
    CHECK(UserRead64(&World, 0, BaseA + 0x4000, &Status) == 0x5252);
    Owner.Refuse = FALSE;
    MiSegmentDereference(Segment);

    CHECK(NT_SUCCESS(MiUnmapView(&A, BaseA)));
    CHECK(Owner.Used == 0 && MI_ATOMIC_READ64(&A.CommittedPages) == 0);
    CHECK(Owner.HighestIrql <= 1);
    World.System.ChargeOwnerCommit = NULL;
    World.System.ReturnOwnerCommit = NULL;
    SpaceDestroy(&World, 0, &A);

    WorldExpectClean(&World, 1024);
    FileDestroy(&File);
    WorldDestroy(&World);
}

static
void
SectionSystemSpaceView(void)
{
    TEST_WORLD World;
    TEST_FILE File;
    PMI_ADDRESS_SPACE System;
    PMI_SEGMENT Segment;
    ULONG64 Base = 0;
    ULONG64 Value = 0;
    ULONG64 Leaf, Frame;

    WorldCreate(&World, 1024, 1, 100000);
    World.Machine.StrictTlb = TRUE;
    FileCreate(&File, 0x80000);
    System = &World.System.SystemSpace;
    WorldAttach(&World, 0, NULL);

    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, 0x80000, MI_PROT_READWRITE, &TestFileOps,
                                     &File, NULL, 0, &Segment)));
    CHECK(NT_SUCCESS(Map(System, Segment, &Base, 0x40000, 0x40000, MI_PROT_READWRITE)));
    CHECK(Base >= World.System.Arch->SystemAddressStart);

    CHECK(NT_SUCCESS(MachineAccessMemory(&World.Machine, 0, Base + 0x1000, &Value, 8, MachineRead, FALSE)));
    CHECK(Value == *(ULONG64 *)(File.Data + 0x41000));
    CHECK(MachineAccessMemory(&World.Machine, 0, Base + 0x1000, &Value, 8, MachineRead, TRUE) ==
          STATUS_ACCESS_VIOLATION);

    Value = 0x600DF00D;
    CHECK(NT_SUCCESS(MachineAccessMemory(&World.Machine, 0, Base + 0x2000, &Value, 8, MachineWrite, FALSE)));
    CHECK(MachineProbe(&World.Machine, 0, Base + 0x2000, &Frame, &Leaf) && MiArchPteIsDirty(Leaf));
    CHECK(NT_SUCCESS(MiSetRangeModified(System, Base + 0x2000, 0x1000)));
    CHECK(MachineProbe(&World.Machine, 0, Base + 0x2000, &Frame, &Leaf) && !MiArchPteIsDirty(Leaf));
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0x42000, 0x1000)));
    CHECK(File.Writes == 1 && *(ULONG64 *)(File.Data + 0x42000) == 0x600DF00D);

    Value = 0xBADC0DE;
    CHECK(NT_SUCCESS(MachineAccessMemory(&World.Machine, 0, Base + 0x2000, &Value, 8, MachineWrite, FALSE)));
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0x42000, 0x1000)));
    CHECK(File.Writes == 2 && *(ULONG64 *)(File.Data + 0x42000) == 0xBADC0DE);

    CHECK(NT_SUCCESS(MiUnmapView(System, Base)));
    MiSegmentDereference(Segment);
    CHECK(MI_ATOMIC_READ64(&System->PageTablePages) == World.WindowTables);

    MiPfnDrainCaches(&World.System.Pfn);
    CHECK(WorldCheck(&World) == 0);
    CHECK(MiPfnAvailablePages(&World.System.Pfn) == 1024 - WORLD_RESERVED_FRAMES - World.WindowPages);
    FileDestroy(&File);
    WorldDestroy(&World);
}

static
void
SectionSystemRangeModifiedBatch(void)
{
    TEST_WORLD World;
    TEST_FILE File;
    PMI_ADDRESS_SPACE System;
    PMI_SEGMENT Segment;
    ULONG64 Base = 0;
    ULONG64 Value;
    ULONG64 Leaf, Frame;
    LONG64 Invalidations;
    ULONG Page;

    WorldCreate(&World, 1024, 1, 100000);
    World.Machine.StrictTlb = TRUE;
    FileCreate(&File, 0x20000);
    System = &World.System.SystemSpace;
    WorldAttach(&World, 0, NULL);

    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, 0x20000, MI_PROT_READWRITE, &TestFileOps,
                                     &File, NULL, 0, &Segment)));
    CHECK(NT_SUCCESS(Map(System, Segment, &Base, 0, 0x10000, MI_PROT_READWRITE)));

    for (Page = 0; Page < 16; Page++)
    {
        Value = 0x5100 + Page;
        CHECK(NT_SUCCESS(MachineAccessMemory(&World.Machine, 0, Base + Page * 0x1000, &Value, 8, MachineWrite, FALSE)));
        CHECK(MachineProbe(&World.Machine, 0, Base + Page * 0x1000, &Frame, &Leaf) && MiArchPteIsDirty(Leaf));
    }

    Invalidations = World.Machine.TlbInvalidations;
    CHECK(NT_SUCCESS(MiSetRangeModified(System, Base, 0x10000)));
    CHECK(World.Machine.TlbInvalidations == Invalidations + 1);

    for (Page = 0; Page < 16; Page++)
    {
        CHECK(MachineProbe(&World.Machine, 0, Base + Page * 0x1000, &Frame, &Leaf) && !MiArchPteIsDirty(Leaf));
        Value = 0x6200 + Page;
        CHECK(NT_SUCCESS(MachineAccessMemory(&World.Machine, 0, Base + Page * 0x1000, &Value, 8, MachineWrite, FALSE)));
        CHECK(MachineProbe(&World.Machine, 0, Base + Page * 0x1000, &Frame, &Leaf) && MiArchPteIsDirty(Leaf));
    }

    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, 0x10000)));
    for (Page = 0; Page < 16; Page++)
        CHECK(*(ULONG64 *)(File.Data + Page * 0x1000) == 0x6200 + Page);

    Invalidations = World.Machine.TlbInvalidations;
    CHECK(NT_SUCCESS(MiSetRangeModified(System, Base + 0x3000, 0x1000)));
    CHECK(World.Machine.TlbInvalidations == Invalidations + 1);
    Invalidations = World.Machine.TlbInvalidations;
    CHECK(NT_SUCCESS(MiSetRangeModified(System, Base + 0x3000, 0x1000)));
    CHECK(World.Machine.TlbInvalidations == Invalidations);

    CHECK(NT_SUCCESS(MiUnmapView(System, Base)));
    MiSegmentDereference(Segment);
    MiPfnDrainCaches(&World.System.Pfn);
    CHECK(WorldCheck(&World) == 0);
    FileDestroy(&File);
    WorldDestroy(&World);
}

static TEST_WORLD *RangeModifiedWorld;
static PMI_SEGMENT RangeModifiedSegment;
static ULONG64 RangeModifiedVa;
static LONG RangeModifiedHits;

static
void
RangeModifiedRace(ULONG64 VirtualAddress, ULONG64 PageCount)
{
    ULONG64 Value = 0x9300;

    if (RangeModifiedVa < VirtualAddress || RangeModifiedVa >= VirtualAddress + PageCount * PAGE_SIZE ||
        RangeModifiedHits++ != 0)
        return;

    CHECK(NT_SUCCESS(MiSegmentFlush(RangeModifiedSegment, 0, 0x10000)));
    CHECK(NT_SUCCESS(MachineAccessMemory(&RangeModifiedWorld->Machine, 1, RangeModifiedVa, &Value, 8, MachineWrite,
                                         FALSE)));
}

static
void
SectionRangeModifiedStaleWriter(void)
{
    TEST_WORLD World;
    TEST_FILE File;
    PMI_ADDRESS_SPACE System;
    PMI_SEGMENT Segment;
    ULONG64 Base = 0;
    ULONG64 Size = 0x10000;
    ULONG64 Value;

    WorldCreate(&World, 1024, 2, 100000);
    World.Machine.StrictTlb = FALSE;
    FileCreate(&File, 0x10000);
    System = &World.System.SystemSpace;
    WorldAttach(&World, 0, NULL);
    WorldAttach(&World, 1, NULL);

    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, 0x10000, MI_PROT_READWRITE, &TestFileOps,
                                     &File, NULL, 0, &Segment)));
    CHECK(NT_SUCCESS(MiMapCacheView(Segment, &Base, 0, &Size)));
    Value = 0x9200;
    CHECK(NT_SUCCESS(MachineAccessMemory(&World.Machine, 1, Base + 0x3000, &Value, 8, MachineWrite, FALSE)));

    RangeModifiedWorld = &World;
    RangeModifiedSegment = Segment;
    RangeModifiedVa = Base + 0x3000;
    RangeModifiedHits = 0;
    MachineBeforeTlbInvalidate = RangeModifiedRace;
    CHECK(NT_SUCCESS(MiSetRangeModified(System, Base, 0x10000)));
    MachineBeforeTlbInvalidate = NULL;
    CHECK(RangeModifiedHits == 1);

    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, 0x10000)));
    CHECK(*(ULONG64 *)(File.Data + 0x3000) == 0x9300);

    CHECK(NT_SUCCESS(MiUnmapView(System, Base)));
    MiFlushStaleViews(System);
    MiSegmentDereference(Segment);
    MiPfnDrainCaches(&World.System.Pfn);
    CHECK(WorldCheck(&World) == 0);
    FileDestroy(&File);
    WorldDestroy(&World);
}

static
void
SectionCacheViewLazyUnmap(void)
{
    TEST_WORLD World;
    TEST_FILE File;
    PMI_ADDRESS_SPACE System;
    PMI_SEGMENT Segment;
    ULONG64 First = 0;
    ULONG64 Base;
    ULONG64 Size;
    ULONG64 Value;
    LONG64 Invalidations;
    LONG64 Tables;
    ULONG Page;
    ULONG i;

    WorldCreate(&World, 2048, 2, 100000);
    World.Machine.StrictTlb = TRUE;
    FileCreate(&File, 0x20000);
    System = &World.System.SystemSpace;
    WorldAttach(&World, 0, NULL);
    WorldAttach(&World, 1, NULL);

    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, 0x20000, MI_PROT_READWRITE, &TestFileOps,
                                     &File, NULL, 0, &Segment)));
    Tables = System->PageTablePages;
    Size = 0x10000;
    CHECK(NT_SUCCESS(MiMapCacheView(Segment, &First, 0, &Size)));
    for (Page = 0; Page < 16; Page++)
    {
        Value = 0x7100 + Page;
        CHECK(NT_SUCCESS(MachineAccessMemory(&World.Machine, 1, First + Page * 0x1000, &Value, 8, MachineWrite, FALSE)));
    }

    Invalidations = World.Machine.TlbInvalidations;
    CHECK(NT_SUCCESS(MiUnmapView(System, First)));
    CHECK(World.Machine.TlbInvalidations == Invalidations);
    CHECK(World.System.StaleViewCount == 1);
    CHECK(MiUnmapView(System, First) == STATUS_NOT_MAPPED_VIEW);
    Base = First;
    Size = 0;
    CHECK(MiFreeVirtualMemory(System, &Base, &Size, MI_MEM_RELEASE) == STATUS_MEMORY_NOT_ALLOCATED);
    Base = First;
    Size = 0x10000;
    CHECK(MiFreeVirtualMemory(System, &Base, &Size, MI_MEM_RELEASE | MI_MEM_PRESERVE_PLACEHOLDER) ==
          STATUS_MEMORY_NOT_ALLOCATED);
    Base = First;
    Size = 0x10000;
    CHECK(MiMapViewEx(System, Segment, &Base, 0, &Size, MI_PROT_READWRITE, MI_MEM_REPLACE_PLACEHOLDER, ~0ULL, 0,
                      FALSE) == STATUS_CONFLICTING_ADDRESSES);
    CHECK(World.System.StaleViewCount == 1);

    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, 0x10000)));
    for (Page = 0; Page < 16; Page++)
        CHECK(*(ULONG64 *)(File.Data + Page * 0x1000) == 0x7100 + Page);
    CHECK(MiSegmentPurge(Segment, 0, 0x10000));

    for (i = 1; i < MI_STALE_VIEW_LIMIT; i++)
    {
        Base = 0;
        Size = 0x10000;
        CHECK(NT_SUCCESS(MiMapCacheView(Segment, &Base, 0, &Size)));
        CHECK(Base != First);
        Value = 0;
        CHECK(NT_SUCCESS(MachineAccessMemory(&World.Machine, 1, Base + 0x2000, &Value, 8, MachineRead, FALSE)));
        CHECK(Value == 0x7102);
        Invalidations = World.Machine.TlbInvalidations;
        CHECK(NT_SUCCESS(MiUnmapView(System, Base)));
        CHECK(World.Machine.TlbInvalidations == Invalidations + ((i == MI_STALE_VIEW_LIMIT - 1) ? 1 : 0));
    }
    CHECK(World.System.StaleViewCount == 0);
    CHECK(System->PageTablePages == Tables);

    Base = 0;
    Size = 0x10000;
    CHECK(NT_SUCCESS(MiMapCacheView(Segment, &Base, 0, &Size)));
    CHECK(Base == First);
    for (Page = 0; Page < 16; Page++)
    {
        Value = 0;
        CHECK(NT_SUCCESS(MachineAccessMemory(&World.Machine, 1, Base + Page * 0x1000, &Value, 8, MachineRead, FALSE)));
        CHECK(Value == 0x7100 + Page);
    }
    CHECK(NT_SUCCESS(MiUnmapView(System, Base)));
    CHECK(World.System.StaleViewCount == 1);
    MiFlushStaleViews(System);
    CHECK(World.System.StaleViewCount == 0);
    CHECK(System->PageTablePages == Tables);

    MiSegmentDereference(Segment);
    MiPfnDrainCaches(&World.System.Pfn);
    CHECK(WorldCheck(&World) == 0);
    FileDestroy(&File);
    WorldDestroy(&World);
}

typedef struct _OWNED_FILE
{
    TEST_FILE File;
    volatile LONG Released;
    volatile LONG ReadsAfterRelease;
} OWNED_FILE;

static
NTSTATUS
OwnedRead(PVOID Context, ULONG64 Offset, ULONG Length, PVOID Buffer)
{
    OWNED_FILE *Owned = Context;

    if (Owned->Released != 0)
        __sync_fetch_and_add(&Owned->ReadsAfterRelease, 1);

    return TestFileOps.Read(&Owned->File, Offset, Length, Buffer);
}

static
NTSTATUS
OwnedWrite(PVOID Context, ULONG64 Offset, ULONG Length, PVOID Buffer)
{
    OWNED_FILE *Owned = Context;

    if (Owned->Released != 0)
        __sync_fetch_and_add(&Owned->ReadsAfterRelease, 1);

    return TestFileOps.Write(&Owned->File, Offset, Length, Buffer);
}

static
VOID
OwnedRelease(PVOID Context)
{
    OWNED_FILE *Owned = Context;

    __sync_fetch_and_add(&Owned->Released, 1);
}

static
void
SectionViewOutlivesOwner(void)
{
    static MI_FILE_OPS OwnedOps = { .Read = OwnedRead, .Write = OwnedWrite, .Release = OwnedRelease };
    TEST_WORLD World;
    MI_ADDRESS_SPACE A;
    OWNED_FILE Owned;
    PMI_SEGMENT Segment;
    PMI_SEGMENT Failed;
    ULONG64 Base = 0;
    NTSTATUS Status;
    ULONG i;

    memset(&Owned, 0, sizeof(Owned));
    WorldCreate(&World, 512, 1, 1000);
    SpaceCreate(&World, 0, &A);
    FileCreate(&Owned.File, 32 * 4096);

    CHECK(MiSegmentCreate(&World.System, MiSegmentImage, 32 * 4096, MI_PROT_READONLY, &OwnedOps, &Owned, NULL, 0,
                          &Failed) != STATUS_SUCCESS);
    CHECK(Owned.Released == 0);

    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, 32 * 4096, MI_PROT_READWRITE, &OwnedOps,
                                     &Owned, NULL, 0, &Segment)));
    CHECK(NT_SUCCESS(Map(&A, Segment, &Base, 0, 0, MI_PROT_READWRITE)));
    Owned.File.ProbeLock = &A.Lock;

    CHECK(MiSegmentTryReference(Segment));
    MiSegmentDereference(Segment);
    MiSegmentDereference(Segment);
    CHECK(Owned.Released == 0);

    for (i = 0; i < 32; i++)
        CHECK(UserRead64(&World, 0, Base + i * 4096, &Status) == *(ULONG64 *)(Owned.File.Data + i * 4096));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 0x3000, 0x0DDBA11)));
    CHECK(Owned.File.Reads == 32 && Owned.Released == 0);
    CHECK(Owned.File.IoUnderLock == 0);

    CHECK(NT_SUCCESS(MiUnmapView(&A, Base)));
    CHECK(Owned.Released == 1 && Owned.ReadsAfterRelease == 0);
    CHECK(*(ULONG64 *)(Owned.File.Data + 0x3000) == 0x0DDBA11);
    CHECK(IsListEmpty(&World.System.SegmentList));

    SpaceDestroy(&World, 0, &A);
    WorldExpectClean(&World, 512);
    FileDestroy(&Owned.File);
    WorldDestroy(&World);
}

static volatile LONG SectionUnusedExceededCalls;

static
VOID
SectionUnusedExceeded(PMI_SYSTEM System)
{
    UNREFERENCED_PARAMETER(System);
    __sync_fetch_and_add(&SectionUnusedExceededCalls, 1);
}

static
void
SectionFramelessReleaseDeferred(void)
{
    static MI_FILE_OPS OwnedOps = { .Read = OwnedRead, .Write = OwnedWrite, .Release = OwnedRelease };
    TEST_WORLD World;
    MI_ADDRESS_SPACE A;
    OWNED_FILE Owned[2];
    PMI_SEGMENT Segment[2];
    ULONG64 Base;
    ULONG i;

    memset(Owned, 0, sizeof(Owned));
    SectionUnusedExceededCalls = 0;
    WorldCreate(&World, 512, 1, 1000);
    World.System.UnusedSegmentLimit = 4;
    World.System.UnusedSegmentsExceeded = SectionUnusedExceeded;
    SpaceCreate(&World, 0, &A);

    for (i = 0; i < 2; i++)
    {
        FileCreate(&Owned[i].File, 8 * 4096);
        CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, 8 * 4096, MI_PROT_READWRITE, &OwnedOps,
                                         &Owned[i], NULL, 0, &Segment[i])));
    }

    Base = 0;
    CHECK(NT_SUCCESS(Map(&A, Segment[1], &Base, 0, 0, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 0x1000, 0x5AA5C33C)));
    CHECK(NT_SUCCESS(MiUnmapView(&A, Base)));
    MiSegmentDereference(Segment[1]);
    CHECK(Segment[1]->State == MI_SEGMENT_UNUSED && !Segment[1]->DeleteWhenIdle);
    CHECK(World.System.UnusedSegmentCount == 1 && SectionUnusedExceededCalls == 0);

    MiSegmentDereference(Segment[0]);
    CHECK(Owned[0].Released == 0);
    CHECK(Segment[0]->State == MI_SEGMENT_UNUSED && Segment[0]->DeleteWhenIdle);
    CHECK(World.System.UnusedSegmentCount == 2 && SectionUnusedExceededCalls == 1);

    CHECK(MiSegmentTryReference(Segment[0]));
    CHECK(Segment[0]->State == MI_SEGMENT_ACTIVE && !Segment[0]->DeleteWhenIdle);
    CHECK(World.System.UnusedSegmentCount == 1);
    MiSegmentDereference(Segment[0]);
    CHECK(Owned[0].Released == 0 && Segment[0]->DeleteWhenIdle && SectionUnusedExceededCalls == 2);

    CHECK(MiSegmentTrimUnused(&World.System) == 1);
    CHECK(Owned[0].Released == 1 && Owned[1].Released == 0);
    CHECK(World.System.UnusedSegmentCount == 1 && Segment[1]->State == MI_SEGMENT_UNUSED);
    CHECK(MiSegmentTrimUnused(&World.System) == 0);

    CHECK(MiSegmentPurgeUnused(&World.System, 0xffffffff) == 1);
    CHECK(Owned[1].Released == 1 && World.System.UnusedSegmentCount == 0);
    CHECK(*(ULONG64 *)(Owned[1].File.Data + 0x1000) == 0x5AA5C33C);
    CHECK(IsListEmpty(&World.System.SegmentList));

    SpaceDestroy(&World, 0, &A);
    WorldExpectClean(&World, 512);
    for (i = 0; i < 2; i++)
        FileDestroy(&Owned[i].File);
    WorldDestroy(&World);
}

static
void
SectionUnusedNeedsFrames(void)
{
    static MI_FILE_OPS OwnedOps = { .Read = OwnedRead, .Write = OwnedWrite, .Release = OwnedRelease };
    TEST_WORLD World;
    MI_ADDRESS_SPACE A;
    OWNED_FILE Owned[2];
    PMI_SEGMENT Segment[2];
    ULONG64 Base;
    ULONG i;

    memset(Owned, 0, sizeof(Owned));
    WorldCreate(&World, 512, 1, 1000);
    World.System.UnusedSegmentLimit = 4;
    SpaceCreate(&World, 0, &A);

    for (i = 0; i < 2; i++)
    {
        FileCreate(&Owned[i].File, 8 * 4096);
        CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, 8 * 4096, MI_PROT_READWRITE, &OwnedOps,
                                         &Owned[i], NULL, 0, &Segment[i])));
    }

    MiSegmentDereference(Segment[0]);
    CHECK(Owned[0].Released == 1 && World.System.UnusedSegmentCount == 0);

    Base = 0;
    CHECK(NT_SUCCESS(Map(&A, Segment[1], &Base, 0, 0, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 0x1000, 0x5AA5C33C)));
    CHECK(NT_SUCCESS(MiUnmapView(&A, Base)));
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment[1], 0, 8 * 4096)));
    CHECK(MiSegmentPurge(Segment[1], 0, 0));
    MiSegmentDereference(Segment[1]);
    CHECK(Owned[1].Released == 1 && World.System.UnusedSegmentCount == 0);
    CHECK(*(ULONG64 *)(Owned[1].File.Data + 0x1000) == 0x5AA5C33C);
    CHECK(IsListEmpty(&World.System.SegmentList));

    SpaceDestroy(&World, 0, &A);
    WorldExpectClean(&World, 512);
    for (i = 0; i < 2; i++)
        FileDestroy(&Owned[i].File);
    WorldDestroy(&World);
}

static
void
SectionUnusedCache(void)
{
    static MI_FILE_OPS OwnedOps = { .Read = OwnedRead, .Write = OwnedWrite, .Release = OwnedRelease };
    TEST_WORLD World;
    MI_ADDRESS_SPACE A;
    OWNED_FILE Owned[4];
    PMI_SEGMENT Segment[4];
    ULONG64 Base;
    NTSTATUS Status;
    ULONG i;

    memset(Owned, 0, sizeof(Owned));
    WorldCreate(&World, 512, 1, 1000);
    World.System.UnusedSegmentLimit = 2;
    SectionUnusedExceededCalls = 0;
    SpaceCreate(&World, 0, &A);

    for (i = 0; i < 4; i++)
    {
        FileCreate(&Owned[i].File, 8 * 4096);
        CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, 8 * 4096, MI_PROT_READWRITE, &OwnedOps,
                                         &Owned[i], NULL, 0, &Segment[i])));
    }

    MiSegmentDereference(Segment[3]);
    CHECK(Owned[3].Released == 1 && World.System.UnusedSegmentCount == 0);
    World.System.UnusedSegmentsExceeded = SectionUnusedExceeded;

    Base = 0;
    CHECK(NT_SUCCESS(Map(&A, Segment[0], &Base, 0, 0, MI_PROT_READWRITE)));
    CHECK(UserRead64(&World, 0, Base + 0x2000, &Status) == *(ULONG64 *)(Owned[0].File.Data + 0x2000));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 0x3000, 0xCAC4ED)));
    CHECK(Owned[0].File.Reads == 2);
    CHECK(NT_SUCCESS(MiUnmapView(&A, Base)));
    MiSegmentDereference(Segment[0]);

    CHECK(Owned[0].Released == 0);
    CHECK(World.System.UnusedSegmentCount == 1 && Segment[0]->State == MI_SEGMENT_UNUSED);

    CHECK(MiSegmentTryReference(Segment[0]));
    CHECK(World.System.UnusedSegmentCount == 0 && Segment[0]->State == MI_SEGMENT_ACTIVE);
    CHECK(MI_ATOMIC_READ64(&World.System.UnusedSegmentHits) == 1);

    Base = 0;
    CHECK(NT_SUCCESS(Map(&A, Segment[0], &Base, 0, 0, MI_PROT_READWRITE)));
    CHECK(UserRead64(&World, 0, Base + 0x2000, &Status) == *(ULONG64 *)(Owned[0].File.Data + 0x2000));
    CHECK(UserRead64(&World, 0, Base + 0x3000, &Status) == 0xCAC4ED);
    CHECK(Owned[0].File.Reads == 2);
    CHECK(NT_SUCCESS(MiUnmapView(&A, Base)));
    MiSegmentDereference(Segment[0]);
    CHECK(World.System.UnusedSegmentCount == 1);

    CHECK(NT_SUCCESS(MiSegmentMakeResident(Segment[1], 0, 0x1000)));
    CHECK(NT_SUCCESS(MiSegmentMakeResident(Segment[2], 0, 0x1000)));
    MiSegmentDereference(Segment[1]);
    CHECK(World.System.UnusedSegmentCount == 2 && Owned[0].Released == 0 && Owned[1].Released == 0);
    CHECK(SectionUnusedExceededCalls == 0);

    MiSegmentDereference(Segment[2]);
    CHECK(World.System.UnusedSegmentCount == 3 && SectionUnusedExceededCalls == 1);
    CHECK(Owned[0].Released == 0 && Owned[1].Released == 0 && Owned[2].Released == 0);

    CHECK(MiSegmentTrimUnused(&World.System) == 1);
    CHECK(World.System.UnusedSegmentCount == 2);
    CHECK(Owned[0].Released == 1 && Owned[1].Released == 0 && Owned[2].Released == 0);
    CHECK(MiSegmentTrimUnused(&World.System) == 0);
    CHECK(*(ULONG64 *)(Owned[0].File.Data + 0x3000) == 0xCAC4ED);

    CHECK(MiSegmentTryReference(Segment[1]));
    CHECK(MiSegmentDereferenceAndClose(Segment[1]));
    CHECK(Owned[1].Released == 1 && World.System.UnusedSegmentCount == 1);

    CHECK(MiSegmentTryReference(Segment[2]));
    MiSegmentReference(Segment[2]);
    CHECK(!MiSegmentDereferenceAndClose(Segment[2]));
    CHECK(Owned[2].Released == 0);
    MiSegmentDereference(Segment[2]);
    CHECK(World.System.UnusedSegmentCount == 1);

    CHECK(MiSegmentPurgeUnused(&World.System, ~0u) == 1);
    CHECK(Owned[2].Released == 1 && World.System.UnusedSegmentCount == 0);
    CHECK(IsListEmpty(&World.System.SegmentList));

    SpaceDestroy(&World, 0, &A);
    WorldExpectClean(&World, 512);
    for (i = 0; i < 4; i++)
        FileDestroy(&Owned[i].File);
    WorldDestroy(&World);
}

static
void
SectionUnusedRepurposed(void)
{
    static MI_FILE_OPS OwnedOps = { .Read = OwnedRead, .Write = OwnedWrite, .Release = OwnedRelease };
    enum { Files = 40, Pages = 2 };
    TEST_WORLD World;
    MI_ADDRESS_SPACE A;
    OWNED_FILE Owned[Files];
    PMI_SEGMENT Segment[Files];
    ULONG Taken[TEST_FRAMES(512)];
    ULONG64 Base = 0;
    NTSTATUS Status;
    ULONG Count = 0;
    ULONG Held;
    ULONG i;

    memset(Owned, 0, sizeof(Owned));
    WorldCreate(&World, TEST_FRAMES(512), 1, 1000);
    World.System.UnusedSegmentLimit = 65536;
    SpaceCreate(&World, 0, &A);

    for (i = 0; i < Files; i++)
    {
        FileCreate(&Owned[i].File, Pages * 4096);
        CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, Pages * 4096, MI_PROT_READWRITE, &OwnedOps,
                                         &Owned[i], NULL, 0, &Segment[i])));
    }

    CHECK(NT_SUCCESS(Map(&A, Segment[0], &Base, 0, 0, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 0x1000, 0xD1127)));
    CHECK(NT_SUCCESS(MiUnmapView(&A, Base)));
    MiSegmentDereference(Segment[0]);
    for (i = 1; i < Files; i++)
    {
        CHECK(NT_SUCCESS(MiSegmentMakeResident(Segment[i], 0, Pages * 4096)));
        MiSegmentDereference(Segment[i]);
    }

    CHECK(World.System.UnusedSegmentCount == Files);
    CHECK(MiSegmentTrimUnused(&World.System) == 0);

    while (MI_ATOMIC_READ64(&World.System.Pfn.Repurposed) < Files &&
           (Taken[Count] = MiPfnAllocatePage(&World.System.Pfn, TEST_ANY_FRAME)) != MI_FRAME_INVALID)
        Count++;
    CHECK(MI_ATOMIC_READ64(&World.System.Pfn.Repurposed) == Files);

    for (i = 0, Held = 0; i < Files; i++)
        Held += MiSegmentHoldsFrames(Segment[i]);
    CHECK(MiSegmentTrimUnused(&World.System) == Files - Held);
    CHECK(World.System.UnusedSegmentCount == Held);

    while ((Taken[Count] = MiPfnAllocatePage(&World.System.Pfn, TEST_ANY_FRAME)) != MI_FRAME_INVALID)
        Count++;
    CHECK(MiSegmentTrimUnused(&World.System) == Held - 1);
    CHECK(World.System.UnusedSegmentCount == 1 && Segment[0]->State == MI_SEGMENT_UNUSED);
    for (i = 0; i < Files; i++)
        CHECK(Owned[i].Released == (i != 0));

    while (Count != 0)
        MiPfnFreePage(&World.System.Pfn, Taken[--Count]);

    CHECK(MiSegmentTryReference(Segment[0]));
    CHECK(NT_SUCCESS(Map(&A, Segment[0], &Base, 0, 0, MI_PROT_READWRITE)));
    CHECK(UserRead64(&World, 0, Base + 0x1000, &Status) == 0xD1127);
    CHECK(NT_SUCCESS(MiUnmapView(&A, Base)));
    MiSegmentDereference(Segment[0]);
    CHECK(MiSegmentPurgeUnused(&World.System, ~0u) == 1);
    CHECK(*(ULONG64 *)(Owned[0].File.Data + 0x1000) == 0xD1127);
    CHECK(IsListEmpty(&World.System.SegmentList));

    SpaceDestroy(&World, 0, &A);
    WorldExpectClean(&World, TEST_FRAMES(512));
    for (i = 0; i < Files; i++)
        FileDestroy(&Owned[i].File);
    WorldDestroy(&World);
}

static
void
SectionUnusedLowMemory(void)
{
    static MI_FILE_OPS OwnedOps = { .Read = OwnedRead, .Write = OwnedWrite, .Release = OwnedRelease };
    enum { Files = 1500 };
    TEST_WORLD World;
    OWNED_FILE *Owned = calloc(Files, sizeof(*Owned));
    PMI_SEGMENT Segment;
    ULONG Trimmed;
    ULONG i;

    WorldCreate(&World, TEST_FRAMES(4096), 1, 8000);
    World.System.UnusedSegmentLimit = 65536;

    for (i = 0; i < Files; i++)
    {
        FileCreate(&Owned[i].File, 4096);
        CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, 4096, MI_PROT_READWRITE, &OwnedOps,
                                         &Owned[i], NULL, 0, &Segment)));
        CHECK(NT_SUCCESS(MiSegmentMakeResident(Segment, 0, 4096)));
        MiSegmentDereference(Segment);
    }

    World.System.LowMemoryPages = MiPfnAvailablePages(&World.System.Pfn);
    CHECK(MiSegmentTrimUnused(&World.System) == 0);
    CHECK(World.System.UnusedSegmentCount == Files);

    World.System.LowMemoryPages++;
    Trimmed = MiSegmentTrimUnused(&World.System);
    CHECK(Trimmed != 0 && Trimmed < Files);
    CHECK(World.System.UnusedSegmentCount == Files - Trimmed);
    for (i = 0; i < Files; i++)
        CHECK(Owned[i].Released == (i < Trimmed));

    World.System.LowMemoryPages = 0;
    CHECK(MiSegmentTrimUnused(&World.System) == 0);

    World.System.LowMemoryPages = ~0ULL;
    for (i = 0; i < Files && World.System.UnusedSegmentCount != 0; i++)
        CHECK(MiSegmentTrimUnused(&World.System) != 0);
    CHECK(World.System.UnusedSegmentCount == 0);
    CHECK(IsListEmpty(&World.System.SegmentList));

    WorldExpectClean(&World, TEST_FRAMES(4096));
    for (i = 0; i < Files; i++)
        FileDestroy(&Owned[i].File);
    WorldDestroy(&World);
    free(Owned);
}

static
void
SectionCloseWhenUnused(void)
{
    static MI_FILE_OPS OwnedOps = { .Read = OwnedRead, .Write = OwnedWrite, .Release = OwnedRelease };
    TEST_WORLD World;
    MI_ADDRESS_SPACE A;
    OWNED_FILE Owned[3];
    PMI_SEGMENT Segment[3];
    ULONG64 Base;
    NTSTATUS Status;
    ULONG i;

    memset(Owned, 0, sizeof(Owned));
    WorldCreate(&World, 512, 1, 1000);
    World.System.UnusedSegmentLimit = 8;
    SpaceCreate(&World, 0, &A);

    for (i = 0; i < 3; i++)
    {
        FileCreate(&Owned[i].File, 8 * 4096);
        CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, 8 * 4096, MI_PROT_READWRITE, &OwnedOps,
                                         &Owned[i], NULL, 0, &Segment[i])));
        CHECK(!Segment[i]->CloseWhenUnused);
    }

    Base = 0;
    CHECK(NT_SUCCESS(Map(&A, Segment[0], &Base, 0, 0, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 0x3000, 0xDE1A7ED)));
    MiSegmentDereference(Segment[0]);

    CHECK(MiSegmentTryReference(Segment[0]));
    MiSegmentCloseWhenUnused(Segment[0]);
    CHECK(Segment[0]->CloseWhenUnused);
    CHECK(!MiSegmentDereferenceAndClose(Segment[0]));
    CHECK(Owned[0].Released == 0 && Segment[0]->State == MI_SEGMENT_ACTIVE);
    CHECK(UserRead64(&World, 0, Base + 0x3000, &Status) == 0xDE1A7ED);

    CHECK(NT_SUCCESS(MiUnmapView(&A, Base)));
    CHECK(Owned[0].Released == 1 && Owned[0].ReadsAfterRelease == 0);
    CHECK(World.System.UnusedSegmentCount == 0);
    CHECK(*(ULONG64 *)(Owned[0].File.Data + 0x3000) == 0xDE1A7ED);

    Base = 0;
    CHECK(NT_SUCCESS(Map(&A, Segment[1], &Base, 0, 0, MI_PROT_READWRITE)));
    CHECK(UserRead64(&World, 0, Base + 0x2000, &Status) == *(ULONG64 *)(Owned[1].File.Data + 0x2000));
    MiSegmentDereference(Segment[1]);
    CHECK(NT_SUCCESS(MiUnmapView(&A, Base)));
    CHECK(Owned[1].Released == 0 && Segment[1]->State == MI_SEGMENT_UNUSED);
    CHECK(World.System.UnusedSegmentCount == 1);

    CHECK(MiSegmentTryReference(Segment[1]));
    MiSegmentCloseWhenUnused(Segment[1]);
    CHECK(MiSegmentDereferenceAndClose(Segment[1]));
    CHECK(Owned[1].Released == 1 && World.System.UnusedSegmentCount == 0);

    MiSegmentCloseWhenUnused(Segment[2]);
    MiSegmentDereference(Segment[2]);
    CHECK(Owned[2].Released == 1 && World.System.UnusedSegmentCount == 0);
    CHECK(IsListEmpty(&World.System.SegmentList));

    SpaceDestroy(&World, 0, &A);
    WorldExpectClean(&World, 512);
    for (i = 0; i < 3; i++)
        FileDestroy(&Owned[i].File);
    WorldDestroy(&World);
}

static
void
SectionViewProtection(void)
{
    TEST_WORLD World;
    TEST_FILE File;
    MI_ADDRESS_SPACE Space;
    MI_MEMORY_INFORMATION Info;
    PMI_SEGMENT Segment;
    ULONG64 Base = 0;
    ULONG64 Size = 2 * PAGE_SIZE;
    NTSTATUS Status;
    ULONG Old;

    WorldCreate(&World, 512, 1, 100000);
    World.Machine.StrictTlb = TRUE;
    FileCreate(&File, Size);
    SpaceCreate(&World, 0, &Space);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, Size, MI_PROT_EXECUTE_READWRITE,
                                     &TestFileOps, &File, NULL, 0, &Segment)));

    CHECK(MiMapViewEx(&Space, Segment, &Base, 0, &Size, MI_PROT_READONLY, 0, ~0ULL, MI_PROT_EXECUTE, TRUE) ==
          STATUS_SECTION_PROTECTION);
    CHECK(MiMapViewEx(&Space, Segment, &Base, 0, &Size, MI_PROT_WRITECOPY, 0, ~0ULL, MI_PROT_EXECUTE, TRUE) ==
          STATUS_SECTION_PROTECTION);
    CHECK(NT_SUCCESS(MiMapViewEx(&Space, Segment, &Base, 0, &Size, MI_PROT_EXECUTE, 0, ~0ULL, MI_PROT_EXECUTE, TRUE)));
    CHECK(NT_SUCCESS(MiUnmapView(&Space, Base)));

    Base = 0;
    CHECK(NT_SUCCESS(Map(&Space, Segment, &Base, 0, Size, MI_PROT_NOACCESS)));
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base, &Info)));
    CHECK(Info.Protect == MI_PROT_NOACCESS && Info.AllocationProtect == MI_PROT_NOACCESS);
    UserRead64(&World, 0, Base, &Status);
    CHECK(Status == STATUS_ACCESS_VIOLATION && File.Reads == 0);
    CHECK(UserWrite64(&World, 0, Base, 1) == STATUS_ACCESS_VIOLATION);
    CHECK(MiProtectVirtualMemory(&Space, &(ULONG64){Base}, &(ULONG64){Size}, MI_PROT_READWRITE, &Old) ==
          STATUS_INVALID_PAGE_PROTECTION);
    CHECK(NT_SUCCESS(MiUnmapView(&Space, Base)));

    Base = 0;
    CHECK(NT_SUCCESS(Map(&Space, Segment, &Base, 0, Size, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base, 0xC0FFEE)));
    CHECK(NT_SUCCESS(MiUnmapView(&Space, Base)));

    Base = 0;
    CHECK(NT_SUCCESS(Map(&Space, Segment, &Base, 0, Size, MI_PROT_READWRITE | MI_PROT_GUARD)));
    CHECK(UserWrite64(&World, 0, Base, 1) == STATUS_GUARD_PAGE_VIOLATION);
    CHECK(UserRead64(&World, 0, Base, &Status) == 0xC0FFEE && NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base, &Info)));
    CHECK(Info.Protect == MI_PROT_READWRITE);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base + PAGE_SIZE, &Info)));
    CHECK(Info.Protect == (MI_PROT_READWRITE | MI_PROT_GUARD));
    UserRead64(&World, 0, Base + PAGE_SIZE, &Status);
    CHECK(Status == STATUS_GUARD_PAGE_VIOLATION);
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + PAGE_SIZE, 0xFEED)));
    CHECK(NT_SUCCESS(MiProtectVirtualMemory(&Space, &Base, &Size, MI_PROT_READWRITE | MI_PROT_GUARD, &Old)));
    UserRead64(&World, 0, Base, &Status);
    CHECK(Status == STATUS_GUARD_PAGE_VIOLATION);
    CHECK(UserRead64(&World, 0, Base, &Status) == 0xC0FFEE && NT_SUCCESS(Status));
    CHECK(MiTrimAddressSpace(&Space, 2, TRUE) != 0);
    CHECK(UserRead64(&World, 0, Base, &Status) == 0xC0FFEE && NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(MiUnmapView(&Space, Base)));

    Base = 0;
    CHECK(NT_SUCCESS(Map(&Space, Segment, &Base, 0, Size, MI_PROT_WRITECOPY)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base, 0xC0FFEE42)));
    CHECK(NT_SUCCESS(MiProtectVirtualMemory(&Space, &Base, &(ULONG64){PAGE_SIZE},
                                            MI_PROT_WRITECOPY | MI_PROT_GUARD, &Old)));
    UserRead64(&World, 0, Base, &Status);
    CHECK(Status == STATUS_GUARD_PAGE_VIOLATION);
    CHECK(UserRead64(&World, 0, Base, &Status) == 0xC0FFEE42 && NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(MiUnmapView(&Space, Base)));

    MiSegmentDereference(Segment);
    SpaceDestroy(&World, 0, &Space);
    WorldExpectClean(&World, 512);
    FileDestroy(&File);
    WorldDestroy(&World);
}

typedef struct _CLUSTER_FILE
{
    TEST_FILE File;
    ULONG Calls, Count;
    ULONG64 Offset;
    BOOLEAN Fail;
} CLUSTER_FILE;

static NTSTATUS
ClusterRead(PVOID Context, ULONG64 Offset, const ULONG *Frames, ULONG Count, PULONG Transferred)
{
    CLUSTER_FILE *File = Context;
    ULONG i;

    *Transferred = 0;
    File->Calls++;
    File->Count = Count;
    File->Offset = Offset;
    CHECK(Count > 1 && Count <= MI_MAX_FILE_IO_PAGES);
    CHECK(Offset + Count * PAGE_SIZE <= File->File.Size);
    if (File->Fail)
        return STATUS_UNEXPECTED_IO_ERROR;
    for (i = 0; i < Count; i++)
    {
        PVOID Buffer = MiArchMapFrame(Frames[i]);
        memcpy(Buffer, File->File.Data + Offset + i * PAGE_SIZE, PAGE_SIZE);
        MiArchUnmapFrame(Buffer);
    }
    *Transferred = Count * PAGE_SIZE;
    return STATUS_SUCCESS;
}

static void
SectionClusterRead(void)
{
    TEST_WORLD World;
    CLUSTER_FILE File = {0};
    MI_FILE_OPS Ops = TestFileOps;
    MI_ADDRESS_SPACE Space;
    PMI_SEGMENT Segment;
    ULONG64 Base = 0;
    NTSTATUS Status;
    ULONG i;
    MI_SEGMENT_LAYOUT Layout[] =
    {
        {0, 1, 0, 1024, MI_PROT_READONLY},
        {1, 4, 1024, 3 * PAGE_SIZE + 37, MI_PROT_READONLY},
    };
    MI_SEGMENT_LAYOUT Overlap[] =
    {
        {0, 1, 0, PAGE_SIZE, MI_PROT_READONLY},
        {2, 2, 1024, PAGE_SIZE + 512, MI_PROT_READONLY},
    };

    WorldCreate(&World, 512, 1, 100000);
    FileCreate(&File.File, 20 * PAGE_SIZE + 37);
    SpaceCreate(&World, 0, &Space);
    Ops.ReadPages = ClusterRead;
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, File.File.Size,
                                     MI_PROT_READONLY, &Ops, &File, NULL, 0, &Segment)));
    CHECK(NT_SUCCESS(Map(&Space, Segment, &Base, 0, 0, MI_PROT_READONLY)));
    for (i = 2; i < 20; i++)
    {
        CHECK(UserRead64(&World, 0, Base + i * PAGE_SIZE, &Status) ==
              *(ULONG64 *)(File.File.Data + i * PAGE_SIZE));
        CHECK(NT_SUCCESS(Status));
    }
    CHECK(File.Calls == 2 && File.Count == 2 && File.Offset == 18 * PAGE_SIZE);
    CHECK(File.File.Reads == 0);
    CHECK(UserRead64(&World, 0, Base + 20 * PAGE_SIZE, &Status) ==
          *(ULONG64 *)(File.File.Data + 20 * PAGE_SIZE));
    CHECK(UserRead64(&World, 0, Base + 20 * PAGE_SIZE + 40, &Status) == 0);
    CHECK(File.File.Reads == 1 && File.Calls == 2);
    CHECK(NT_SUCCESS(MiUnmapView(&Space, Base)));
    MiSegmentDereference(Segment);

    /* Failed read-ahead must not poison a readable faulting page. */
    Base = 0; File.Fail = TRUE; File.Calls = 0;
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, File.File.Size,
                                     MI_PROT_READONLY, &Ops, &File, NULL, 0, &Segment)));
    CHECK(NT_SUCCESS(Map(&Space, Segment, &Base, 0, 0, MI_PROT_READONLY)));
    CHECK(UserRead64(&World, 0, Base, &Status) == *(ULONG64 *)File.File.Data);
    CHECK(NT_SUCCESS(Status) && File.Calls == 1);
    CHECK(!MiSegmentIsResident(Segment, PAGE_SIZE, PAGE_SIZE));
    CHECK(NT_SUCCESS(MiUnmapView(&Space, Base)));
    MiSegmentDereference(Segment);

    /* Cache reads may not bring backing bytes beyond valid data into memory. */
    Base = 0; File.Fail = FALSE; File.Calls = 0;
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, File.File.Size,
                                     MI_PROT_READONLY, &Ops, &File, NULL, 0, &Segment)));
    CHECK(NT_SUCCESS(Map(&Space, Segment, &Base, 0, 0, MI_PROT_READONLY)));
    CHECK(NT_SUCCESS(MiSegmentMakeResidentBeyond(Segment, 0, 4 * PAGE_SIZE, 2 * PAGE_SIZE)));
    CHECK(File.Calls == 1 && File.Count == 2);
    CHECK(UserRead64(&World, 0, Base + 2 * PAGE_SIZE, &Status) == 0);
    CHECK(UserRead64(&World, 0, Base + 3 * PAGE_SIZE, &Status) == 0);
    CHECK(NT_SUCCESS(MiUnmapView(&Space, Base)));
    MiSegmentDereference(Segment);

    /* Image raw offsets can be 512-byte aligned; stop before a partial tail. */
    Base = 0; File.Calls = 0;
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentImage, 5 * PAGE_SIZE,
                                     MI_PROT_READONLY, &Ops, &File, Layout, 2, &Segment)));
    CHECK(NT_SUCCESS(Map(&Space, Segment, &Base, 0, 0, MI_PROT_READONLY)));
    CHECK(UserRead64(&World, 0, Base + PAGE_SIZE, &Status) == *(ULONG64 *)(File.File.Data + 1024));
    CHECK(NT_SUCCESS(Status) && File.Calls == 1 && File.Count == 3 && File.Offset == 1024);
    CHECK(UserRead64(&World, 0, Base + 4 * PAGE_SIZE, &Status) ==
          *(ULONG64 *)(File.File.Data + 1024 + 3 * PAGE_SIZE));
    CHECK(UserRead64(&World, 0, Base + 4 * PAGE_SIZE + 40, &Status) == 0);
    CHECK(File.Calls == 1);
    CHECK(NT_SUCCESS(MiUnmapView(&Space, Base)));
    MiSegmentDereference(Segment);

    Base = 0;
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentImage, 4 * PAGE_SIZE,
                                     MI_PROT_READONLY, &Ops, &File, Overlap, 2, &Segment)));
    CHECK(NT_SUCCESS(Map(&Space, Segment, &Base, 0, 0, MI_PROT_READONLY)));
    CHECK(UserRead64(&World, 0, Base + 2 * PAGE_SIZE + 0xc00, &Status) == *(ULONG64 *)(File.File.Data + PAGE_SIZE));
    CHECK(NT_SUCCESS(Status));
    CHECK(UserRead64(&World, 0, Base + 3 * PAGE_SIZE - 8, &Status) ==
          *(ULONG64 *)(File.File.Data + 1024 + PAGE_SIZE - 8));
    CHECK(UserRead64(&World, 0, Base + 3 * PAGE_SIZE, &Status) ==
          *(ULONG64 *)(File.File.Data + 1024 + PAGE_SIZE));
    CHECK(UserRead64(&World, 0, Base + 3 * PAGE_SIZE + 512, &Status) == 0);
    CHECK(UserRead64(&World, 0, Base + 0x800, &Status) == *(ULONG64 *)(File.File.Data + 0x800));
    CHECK(NT_SUCCESS(MiUnmapView(&Space, Base)));
    MiSegmentDereference(Segment);

    SpaceDestroy(&World, 0, &Space);
    WorldExpectClean(&World, 512);
    FileDestroy(&File.File);
    WorldDestroy(&World);
}

static
void
SectionPlaceholderView(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE A;
    MI_MEMORY_INFORMATION Info;
    PMI_SEGMENT Segment;
    ULONG64 Place = 0;
    ULONG64 Base;
    ULONG64 Size;
    ULONG64 ViewSize;
    NTSTATUS Status;

    WorldCreate(&World, 256, 1, 1000);
    SpaceCreate(&World, 0, &A);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentPageFileBacked, 0x10000, MI_PROT_READWRITE, NULL,
                                     NULL, NULL, 0, &Segment)));

    Size = 0x20000;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&A, &Place, &Size, MI_MEM_RESERVE | MI_MEM_RESERVE_PLACEHOLDER,
                                             MI_PROT_NOACCESS)));
    Base = Place;
    Size = 0x10000;
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&A, &Base, &Size, MI_MEM_RELEASE | MI_MEM_PRESERVE_PLACEHOLDER)));

    Base = Place + PAGE_SIZE;
    ViewSize = 0x10000;
    CHECK(MiMapViewEx(&A, Segment, &Base, 0, &ViewSize, MI_PROT_READWRITE, MI_MEM_REPLACE_PLACEHOLDER, ~0ULL,
                      MI_PROT_READWRITE, FALSE) == STATUS_CONFLICTING_ADDRESSES);
    Base = Place;
    ViewSize = 0x10000;
    CHECK(MiMapViewEx(&A, Segment, &Base, 0, &ViewSize, MI_PROT_READWRITE, 0, ~0ULL, MI_PROT_READWRITE, FALSE) ==
          STATUS_CONFLICTING_ADDRESSES);
    CHECK(NT_SUCCESS(MiMapViewEx(&A, Segment, &Base, 0, &ViewSize, MI_PROT_READWRITE, MI_MEM_REPLACE_PLACEHOLDER,
                                 ~0ULL, MI_PROT_READWRITE, FALSE)));
    CHECK(Base == Place && ViewSize == 0x10000);
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Place + PAGE_SIZE, 0x5EC7)));
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, Place, &Info)));
    CHECK(Info.Type == MI_MEM_MAPPED && Info.RegionSize == 0x10000);

    CHECK(MiUnmapViewEx(&A, Place + 0x10000, TRUE) == STATUS_NOT_MAPPED_VIEW);
    CHECK(NT_SUCCESS(MiUnmapViewEx(&A, Place, TRUE)));
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, Place, &Info)));
    CHECK(Info.State == MI_MEM_RESERVE && Info.Type == MI_MEM_PRIVATE && Info.RegionSize == 0x10000 &&
          Info.AllocationProtect == MI_PROT_NOACCESS);

    Base = Place;
    ViewSize = 0x10000;
    CHECK(NT_SUCCESS(MiMapViewEx(&A, Segment, &Base, 0, &ViewSize, MI_PROT_READONLY, MI_MEM_REPLACE_PLACEHOLDER,
                                 ~0ULL, MI_PROT_READWRITE, FALSE)));
    CHECK(UserRead64(&World, 0, Place + PAGE_SIZE, &Status) == 0x5EC7 && NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(MiUnmapViewEx(&A, Place, TRUE)));

    Base = Place;
    Size = 0x20000;
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&A, &Base, &Size, MI_MEM_RELEASE | MI_MEM_COALESCE_PLACEHOLDERS)));

    Base = 0;
    ViewSize = 0x10000;
    CHECK(NT_SUCCESS(MiMapViewEx(&A, Segment, &Base, 0, &ViewSize, MI_PROT_READWRITE, 0, ~0ULL, MI_PROT_READWRITE,
                                 FALSE)));
    CHECK(MiUnmapViewEx(&A, Base, TRUE) == STATUS_CONFLICTING_ADDRESSES);
    CHECK(NT_SUCCESS(MiUnmapView(&A, Base)));

    Base = Place;
    Size = 0;
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&A, &Base, &Size, MI_MEM_RELEASE)));

    Base = Place + PAGE_SIZE;
    ViewSize = PAGE_SIZE;
    CHECK(MiMapViewEx(&A, Segment, &Base, 0, &ViewSize, MI_PROT_READWRITE, 0, ~0ULL, MI_PROT_READWRITE, FALSE) ==
          STATUS_INVALID_PARAMETER);
    CHECK(NT_SUCCESS(MiMapViewEx(&A, Segment, &Base, 0, &ViewSize, MI_PROT_READWRITE, MI_MEM_PAGE_GRANULAR, ~0ULL,
                                 MI_PROT_READWRITE, FALSE)));
    CHECK(Base == Place + PAGE_SIZE && ViewSize == PAGE_SIZE);
    CHECK(NT_SUCCESS(MiUnmapView(&A, Base)));
    MiSegmentDereference(Segment);
    SpaceDestroy(&World, 0, &A);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
}

static void
SectionSplitBootMapping(void)
{
    TEST_WORLD World;
    PMI_ADDRESS_SPACE Space;
    ULONG64 Base, Physical, Pages;
    ULONG ParentFrame, TableFrame, Index;
    PMI_PTE Slot, Leaf;
    MI_PTE Pte;

    WorldCreate(&World, 2048, 1, 1000);
    Space = &World.System.SystemSpace;
    Base = World.System.Arch->SystemAddressStart;
    Pages = World.System.Arch->Level[0].EntryCount;
    Slot = MiPtEnsureLevel(Space, Base, 1, &ParentFrame);
    CHECK(Slot != NULL);
    if (Slot == NULL)
        goto Done;
    Pte = MiArchPteMakeBlock(Pages, MI_PROT_READWRITE, MI_LEAF_GLOBAL | MI_LEAF_DIRTY);
    MiPtWrite(Space, Base, Slot, ParentFrame, Pte);
    CHECK(MiPtTranslate(Space, Base + PAGE_SIZE, &Physical, NULL));
    CHECK(Physical == (Pages + 1) * PAGE_SIZE);
    CHECK(NT_SUCCESS(MiPtSplitBootBlock(Space, Base, Slot, ParentFrame)));
    CHECK(!MiArchPteIsBlock(MiArchPteRead(Slot), 1));
    for (Index = 0; Index < Pages; Index++)
    {
        ULONG64 Address = Base + (ULONG64)Index * PAGE_SIZE;

        CHECK(MiPtTranslate(Space, Address, &Physical, &Pte));
        CHECK(Physical == (Pages + Index) * PAGE_SIZE);
        CHECK(MiArchPteIsHardwareWritable(Pte));
        CHECK(!MiArchPteIsUser(Pte));
    }
    Leaf = MiPtLookup(Space, Base + PAGE_SIZE, &TableFrame);
    CHECK(Leaf != NULL);
    Pte = MiArchPteRead(Leaf);
    MiArchPteWrite(Leaf, MiArchPteWithCache(Pte, MI_LEAF_NOCACHE));
    CHECK(MiPtTranslate(Space, Base + PAGE_SIZE, &Physical, &Pte));
    CHECK((MiArchPteLeafFlags(Pte) & MI_LEAF_CACHE_MASK) == MI_LEAF_NOCACHE);
    CHECK(MiPtTranslate(Space, Base + 2 * PAGE_SIZE, &Physical, &Pte));
    CHECK((MiArchPteLeafFlags(Pte) & MI_LEAF_CACHE_MASK) == 0);
    CHECK(World.Machine.BreakBeforeMakeViolations == 0);
    CHECK(MiPtCheck(Space) == 0);
    MI_ATOMIC_AND8(&World.System.Pfn.Pfn[TableFrame].Flags, (UCHAR)~MI_PFN_FLAG_PINNED);
    for (Index = 0; Index < Pages; Index++)
    {
        ULONG64 Address = Base + (ULONG64)Index * PAGE_SIZE;

        Leaf = MiPtLookup(Space, Address, &TableFrame);
        MiPtWrite(Space, Address, Leaf, TableFrame, 0);
    }
    MiPtPruneEmpty(Space, Base);
Done:
    WorldExpectClean(&World, 2048);
    WorldDestroy(&World);
}

static void
SectionUncachedLargePages(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    MI_MEMORY_INFORMATION Info;
    PMI_SEGMENT Segment;
    ULONG64 Base = 0, Size, ProtectBase, ProtectSize;
    ULONG Old, Index;
    NTSTATUS Status;

    WorldCreate(&World, 2048, 1, 10000);
    SpaceCreate(&World, 0, &Space);
    Size = World.System.Arch->LargePageSize;
    Status = MiSegmentCreateLarge(&World.System, Size, MI_PROT_READWRITE | MI_PROT_NOCACHE,
                                  NULL, NULL, &Segment);
    CHECK(NT_SUCCESS(Status));
    if (!NT_SUCCESS(Status))
        goto Done;
    Status = MiMapView(&Space, Segment, &Base, 0, &Size, MI_PROT_READWRITE, MI_MEM_LARGE_PAGES);
    CHECK(NT_SUCCESS(Status));
    if (NT_SUCCESS(Status))
    {
        CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base, 0xCAFE)));
        CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base, &Info)));
        CHECK(Info.Protect == (MI_PROT_READWRITE | MI_PROT_NOCACHE));
        ProtectBase = Base;
        ProtectSize = Size;
        CHECK(NT_SUCCESS(MiProtectVirtualMemory(&Space, &ProtectBase, &ProtectSize, MI_PROT_READONLY, &Old)));
        CHECK(Old == (MI_PROT_READWRITE | MI_PROT_NOCACHE));
        CHECK(UserRead64(&World, 0, Base, &Status) == 0xCAFE && NT_SUCCESS(Status));
        CHECK(UserWrite64(&World, 0, Base, 0) == STATUS_ACCESS_VIOLATION);
        CHECK(NT_SUCCESS(MiQueryVirtualMemory(&Space, Base, &Info)));
        CHECK(Info.Protect == (MI_PROT_READONLY | MI_PROT_NOCACHE));
        for (Index = 0; Index < Size >> PAGE_SHIFT; Index++)
        {
            ULONG Frame = Segment->LargeFrames[0] + Index;

            CHECK(World.System.Pfn.Pfn[Frame].CacheFlags == MI_LEAF_NOCACHE);
            CHECK(World.Machine.FrameCache[Frame] == (Frame < World.System.Pfn.DirectFrames ? MI_LEAF_NOCACHE : 0));
        }
        CHECK(NT_SUCCESS(MiUnmapView(&Space, Base)));
    }
    MiSegmentDereference(Segment);
    for (Index = 0; Index < World.System.Pfn.FrameCount; Index++)
        CHECK(World.Machine.FrameCache[Index] == 0);
Done:
    SpaceDestroy(&World, 0, &Space);
    WorldExpectClean(&World, 2048);
    WorldDestroy(&World);
}

static void
SectionUncachedPageFile(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE A, B;
    MI_MEMORY_INFORMATION Info;
    PMI_SEGMENT Segment;
    PMI_MDL Mdl;
    MI_PTE Leaf;
    ULONG64 BaseA = 0, BaseB = 0, BaseCopy = 0, Physical, SystemVa;
    ULONG64 Commit, Size;
    ULONG Frame, Old, Held[256], HeldCount = 0, Index;
    NTSTATUS Status;

    WorldCreate(&World, 256, 2, 1000);
    WorldAttachPageFile(&World, 64);
    CHECK(NT_SUCCESS(MiSystemPtesInitialize(&World.System, 1024, 2)));
    SpaceCreate(&World, 0, &A);
    SpaceCreate(&World, 1, &B);
    Status = MiSegmentCreate(&World.System, MiSegmentPageFileBacked, 2 * PAGE_SIZE,
                             MI_PROT_READWRITE | MI_PROT_NOCACHE, NULL, NULL, NULL, 0, &Segment);
    CHECK(NT_SUCCESS(Status));
    if (!NT_SUCCESS(Status))
        goto Done;
    CHECK(NT_SUCCESS(Map(&A, Segment, &BaseA, 0, 0, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(Map(&B, Segment, &BaseB, 0, 0, MI_PROT_READONLY)));
    if (BaseA == 0 || BaseB == 0)
        goto Release;

    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, BaseA, &Info)));
    CHECK(Info.AllocationProtect == (MI_PROT_READWRITE | MI_PROT_NOCACHE));
    CHECK(Info.Protect == (MI_PROT_READWRITE | MI_PROT_NOCACHE));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, BaseA, 0x5EC70CAC)));
    CHECK(UserRead64(&World, 1, BaseB, &Status) == 0x5EC70CAC && NT_SUCCESS(Status));
    CHECK(MiPtTranslate(&A, BaseA, &Physical, &Leaf));
    CHECK((MiArchPteLeafFlags(Leaf) & MI_LEAF_CACHE_MASK) == MI_LEAF_NOCACHE);
    Frame = (ULONG)(Physical >> PAGE_SHIFT);
    CHECK(World.System.Pfn.Pfn[Frame].CacheFlags == MI_LEAF_NOCACHE);
    CHECK(World.Machine.FrameCache[Frame] == (Frame < World.System.Pfn.DirectFrames ? MI_LEAF_NOCACHE : 0));
    CHECK(MiPtTranslate(&B, BaseB, &Physical, &Leaf));
    CHECK((MiArchPteLeafFlags(Leaf) & MI_LEAF_CACHE_MASK) == MI_LEAF_NOCACHE);
    CHECK((Physical >> PAGE_SHIFT) == Frame);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, BaseA, &Info)));
    CHECK(Info.Protect == (MI_PROT_READWRITE | MI_PROT_NOCACHE));

    Mdl = MiMdlAllocate(&A, BaseA, PAGE_SIZE);
    CHECK(Mdl != NULL);
    if (Mdl != NULL)
    {
        Status = MiProbeAndLockPages(Mdl, TRUE, FALSE);
        CHECK(NT_SUCCESS(Status));
        if (NT_SUCCESS(Status))
        {
            Status = MiMapLockedPages(Mdl, MiCacheFull, &SystemVa);
            CHECK(NT_SUCCESS(Status));
            if (NT_SUCCESS(Status))
            {
                CHECK(MiPtTranslate(&World.System.SystemSpace, SystemVa, &Physical, &Leaf));
                CHECK((MiArchPteLeafFlags(Leaf) & MI_LEAF_CACHE_MASK) == MI_LEAF_NOCACHE);
                CHECK((Physical >> PAGE_SHIFT) == Frame);
                MiUnmapLockedPages(Mdl);
            }
            MiUnlockPages(Mdl);
        }
        MiMdlFree(Mdl);
    }

    Commit = BaseA;
    Size = PAGE_SIZE;
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&A, &Commit, &Size, MI_MEM_COMMIT, MI_PROT_READONLY)));
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, BaseA, &Info)));
    CHECK(Info.AllocationProtect == (MI_PROT_READWRITE | MI_PROT_NOCACHE));
    CHECK(Info.Protect == (MI_PROT_READONLY | MI_PROT_NOCACHE));
    CHECK(UserRead64(&World, 0, BaseA, &Status) == 0x5EC70CAC && NT_SUCCESS(Status));
    CHECK(MiPtTranslate(&A, BaseA, &Physical, &Leaf));
    CHECK((MiArchPteLeafFlags(Leaf) & MI_LEAF_CACHE_MASK) == MI_LEAF_NOCACHE);
    CHECK(UserWrite64(&World, 0, BaseA, 1) == STATUS_ACCESS_VIOLATION);
    Commit = BaseA;
    Size = PAGE_SIZE;
    CHECK(NT_SUCCESS(MiProtectVirtualMemory(&A, &Commit, &Size, MI_PROT_READWRITE, &Old)));
    CHECK(Old == (MI_PROT_READONLY | MI_PROT_NOCACHE));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, BaseA, 0x5EC70CB0)));
    CHECK(UserRead64(&World, 1, BaseB, &Status) == 0x5EC70CB0 && NT_SUCCESS(Status));
    CHECK(MiPtTranslate(&A, BaseA, &Physical, &Leaf));
    CHECK((MiArchPteLeafFlags(Leaf) & MI_LEAF_CACHE_MASK) == MI_LEAF_NOCACHE);

    CHECK(NT_SUCCESS(Map(&A, Segment, &BaseCopy, 0, PAGE_SIZE, MI_PROT_WRITECOPY)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, BaseCopy, 0xC0F10001)));
    CHECK(UserRead64(&World, 1, BaseB, &Status) == 0x5EC70CB0 && NT_SUCCESS(Status));
    CHECK(MiPtTranslate(&A, BaseCopy, &Physical, &Leaf));
    CHECK((MiArchPteLeafFlags(Leaf) & MI_LEAF_CACHE_MASK) == MI_LEAF_NOCACHE);
    Frame = (ULONG)(Physical >> PAGE_SHIFT);
    CHECK(World.System.Pfn.Pfn[Frame].CacheFlags == MI_LEAF_NOCACHE);
    CHECK(World.Machine.FrameCache[Frame] == (Frame < World.System.Pfn.DirectFrames ? MI_LEAF_NOCACHE : 0));

    CHECK(MiTrimAddressSpace(&A, 256, TRUE) == 2);
    CHECK(MiTrimAddressSpace(&B, 256, TRUE) == 1);
    CHECK(MiWriteModifiedPages(&World.System, 256) == 2);
    while ((Frame = MiPfnAllocatePage(&World.System.Pfn, TEST_ANY_FRAME)) != MI_FRAME_INVALID)
    {
        Held[HeldCount++] = Frame;
        CHECK(World.Machine.FrameCache[Frame] == 0);
    }
    for (Index = 0; Index < HeldCount; Index++)
        MiPfnShareDecrement(&World.System.Pfn, Held[Index], TRUE);
    CHECK(UserRead64(&World, 0, BaseCopy, &Status) == 0xC0F10001 && NT_SUCCESS(Status));
    CHECK(MiPtTranslate(&A, BaseCopy, &Physical, &Leaf));
    CHECK((MiArchPteLeafFlags(Leaf) & MI_LEAF_CACHE_MASK) == MI_LEAF_NOCACHE);
    Frame = (ULONG)(Physical >> PAGE_SHIFT);
    CHECK(World.System.Pfn.Pfn[Frame].CacheFlags == MI_LEAF_NOCACHE);
    CHECK(World.Machine.FrameCache[Frame] == (Frame < World.System.Pfn.DirectFrames ? MI_LEAF_NOCACHE : 0));
    CHECK(UserRead64(&World, 1, BaseB, &Status) == 0x5EC70CB0 && NT_SUCCESS(Status));
    CHECK(MiPtTranslate(&B, BaseB, &Physical, &Leaf));
    CHECK((MiArchPteLeafFlags(Leaf) & MI_LEAF_CACHE_MASK) == MI_LEAF_NOCACHE);
    Frame = (ULONG)(Physical >> PAGE_SHIFT);
    CHECK(World.System.Pfn.Pfn[Frame].CacheFlags == MI_LEAF_NOCACHE);
    CHECK(World.Machine.FrameCache[Frame] == (Frame < World.System.Pfn.DirectFrames ? MI_LEAF_NOCACHE : 0));

Release:
    if (BaseCopy != 0)
        CHECK(NT_SUCCESS(MiUnmapView(&A, BaseCopy)));
    if (BaseA != 0)
        CHECK(NT_SUCCESS(MiUnmapView(&A, BaseA)));
    if (BaseB != 0)
        CHECK(NT_SUCCESS(MiUnmapView(&B, BaseB)));
    MiSegmentDereference(Segment);
    for (Index = 0; Index < World.System.Pfn.FrameCount; Index++)
        CHECK(World.Machine.FrameCache[Index] == 0);
Done:
    SpaceDestroy(&World, 0, &A);
    SpaceDestroy(&World, 1, &B);
    MiSystemPtesUninitialize(&World.System);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
}

static
void
SectionImageWindow(void)
{
    const ULONG64 G = MI_ALLOCATION_GRANULARITY;
    MI_IMAGE_WINDOW Window, Small;
    ULONG64 Lowest = 0x40000000ULL, Highest = 0x7FFEFFFFULL;
    ULONG64 A, B, C, D, E, Base[200], Size[200];
    ULONG Seed = 0x1234567;
    ULONG I, J;

    MiImageWindowInitialize(&Window, Lowest, Highest);
    CHECK(Window.SlotCount == 0x3FFF);

    CHECK(MiImageWindowReserve(&Window, 3 * G, 10, &A) && A == Lowest + 10 * G);
    CHECK(MiImageWindowReserve(&Window, G + 1, 11, &B) && B == Lowest + 13 * G);
    CHECK(MiImageWindowReserve(&Window, G, Window.SlotCount - 1, &C) && C == Lowest + (Window.SlotCount - 1) * G);
    CHECK(C + G - 1 <= Highest);
    CHECK(MiImageWindowReserve(&Window, 2 * G, Window.SlotCount - 1, &D) && D == Lowest);
    CHECK(MiImageWindowReserve(&Window, G, Window.SlotCount + 12, &E) && E == Lowest + 15 * G);

    MiImageWindowRelease(&Window, A, 3 * G);
    CHECK(MiImageWindowReserve(&Window, 3 * G, 10, &A) && A == Lowest + 10 * G);
    MiImageWindowRelease(&Window, E, G);
    CHECK(MiImageWindowReserve(&Window, 3 * G, 10, &E) && E == Lowest + 15 * G);
    CHECK(MiImageWindowReserve(&Window, 2 * G, 10, &E) && E == Lowest + 18 * G);

    CHECK(!MiImageWindowReserve(&Window, 0, 0, &E));
    CHECK(!MiImageWindowReserve(&Window, (Window.SlotCount + 1) * G, 0, &E));
    MiImageWindowUninitialize(&Window);

    MiImageWindowInitialize(&Small, Lowest, Lowest + 4 * G - 1);
    CHECK(MiImageWindowReserve(&Small, 4 * G, 3, &A) && A == Lowest);
    CHECK(!MiImageWindowReserve(&Small, G, 0, &B));
    MiImageWindowRelease(&Small, A + G, G);
    CHECK(MiImageWindowReserve(&Small, G, 3, &B) && B == Lowest + G);
    MiImageWindowUninitialize(&Small);

    MiImageWindowInitialize(&Small, 0, (MI_IMAGE_WINDOW_MAXIMUM_SLOTS + 1) * G - 1);
    CHECK(!MiImageWindowReserve(&Small, G, 0, &A));
    CHECK(Small.Bits == NULL);
    MiImageWindowUninitialize(&Small);

    MiImageWindowInitialize(&Window, Lowest, Highest);
    for (I = 0; I < RTL_NUMBER_OF(Base); I++)
    {
        Seed = Seed * 1103515245 + 12345;
        Size[I] = (Seed >> 8) % (24 * G) + 1;
        Seed = Seed * 1103515245 + 12345;
        CHECK(MiImageWindowReserve(&Window, Size[I], Seed >> 4, &Base[I]));
        CHECK(Base[I] >= Lowest && Base[I] + Size[I] - 1 <= Highest && (Base[I] & (G - 1)) == 0);
    }
    for (I = 0; I < RTL_NUMBER_OF(Base); I++)
        for (J = I + 1; J < RTL_NUMBER_OF(Base); J++)
            CHECK(Base[I] + Size[I] <= Base[J] || Base[J] + Size[J] <= Base[I]);
    for (I = 0; I < RTL_NUMBER_OF(Base); I += 2)
        MiImageWindowRelease(&Window, Base[I], Size[I]);
    for (I = 0; I < RTL_NUMBER_OF(Base); I += 2)
    {
        CHECK(MiImageWindowReserve(&Window, Size[I], I, &Base[I]));
        for (J = 1; J < RTL_NUMBER_OF(Base); J += 2)
            CHECK(Base[I] + Size[I] <= Base[J] || Base[J] + Size[J] <= Base[I]);
    }
    MiImageWindowUninitialize(&Window);
}

static
void
SectionImageWindowTopDown(void)
{
    const ULONG64 G = MI_ALLOCATION_GRANULARITY;
    MI_IMAGE_WINDOW Window, Small;
    ULONG64 Lowest = 0x50000000ULL, Highest = 0x77FFFFFFULL;
    ULONG64 Top, A, B, C, D, E;

    MiImageWindowInitialize(&Window, Lowest, Highest);
    CHECK(Window.SlotCount == 0x2800);
    Top = Window.SlotCount - 0xCC;

    CHECK(MiImageWindowReserveTopDown(&Window, 0x247000, Top, &A) && A == Lowest + (Top - 37) * G);
    CHECK(MiImageWindowReserveTopDown(&Window, 3 * G, Top, &B) && B == A - 3 * G);
    CHECK(MiImageWindowReserveTopDown(&Window, G + 1, Top, &C) && C == B - 2 * G);
    MiImageWindowRelease(&Window, B, 3 * G);
    CHECK(MiImageWindowReserveTopDown(&Window, 2 * G, Top, &D) && D == B + G);
    CHECK(MiImageWindowReserveTopDown(&Window, G, Top, &E) && E == B);
    CHECK(MiImageWindowReserveTopDown(&Window, G, Window.SlotCount + 5, &E) &&
          E == Lowest + (Window.SlotCount - 1) * G);
    CHECK(E + G - 1 == Highest);
    CHECK(!MiImageWindowReserveTopDown(&Window, 0, Top, &E));
    CHECK(!MiImageWindowReserveTopDown(&Window, (Window.SlotCount + 1) * G, Top, &E));
    MiImageWindowUninitialize(&Window);

    MiImageWindowInitialize(&Small, Lowest, Lowest + 4 * G - 1);
    CHECK(MiImageWindowReserveTopDown(&Small, 2 * G, 1, &A) && A == Lowest + 2 * G);
    CHECK(MiImageWindowReserveTopDown(&Small, G, 1, &B) && B == Lowest);
    CHECK(MiImageWindowReserveTopDown(&Small, G, 1, &C) && C == Lowest + G);
    CHECK(!MiImageWindowReserveTopDown(&Small, G, 4, &D));
    MiImageWindowUninitialize(&Small);

    MiImageWindowInitialize(&Small, Lowest, Lowest + 200 * G - 1);
    CHECK(MiImageWindowReserveTopDown(&Small, 128 * G, 192, &A) && A == Lowest + 64 * G);
    CHECK(MiImageWindowReserveTopDown(&Small, G, 192, &B) && B == Lowest + 63 * G);
    CHECK(MiImageWindowReserveTopDown(&Small, 8 * G, 200, &C) && C == Lowest + 192 * G);
    CHECK(MiImageWindowReserveTopDown(&Small, 63 * G, 200, &D) && D == Lowest);
    CHECK(!MiImageWindowReserveTopDown(&Small, G, 200, &E));
    MiImageWindowUninitialize(&Small);
}

static
void
SectionExecCleanFrames(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE A;
    MI_ADDRESS_SPACE B;
    PMI_SEGMENT Segment;
    LONG Clean[512 / 32] = {0};
    ULONG64 BaseA = 0;
    ULONG64 BaseB = 0;
    ULONG64 Writable = 0;
    LONG Step = MiArchDescribe()->RequiresExplicitIcacheSync ? 1 : 0;
    LONG Syncs;
    ULONG i;

    WorldCreate(&World, 512, 2, 100000);
    World.Machine.StrictTlb = TRUE;
    MiPfnDbSetExecClean(&World.System.Pfn, Clean);
    SpaceCreate(&World, 0, &A);
    SpaceCreate(&World, 1, &B);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentPageFileBacked, 4 * 4096, MI_PROT_EXECUTE_READWRITE, NULL,
                                     NULL, NULL, 0, &Segment)));
    CHECK(NT_SUCCESS(Map(&A, Segment, &BaseA, 0, 0, MI_PROT_EXECUTE_READ)));
    CHECK(NT_SUCCESS(Map(&B, Segment, &BaseB, 0, 0, MI_PROT_EXECUTE_READ)));

    Syncs = World.Machine.IcacheSyncs;
    CHECK(NT_SUCCESS(MachineTouch(&World.Machine, 0, BaseA, MachineExecute, TRUE)));
    CHECK(World.Machine.IcacheSyncs == Syncs + Step);
    CHECK(NT_SUCCESS(MachineTouch(&World.Machine, 1, BaseB, MachineExecute, TRUE)));
    CHECK(World.Machine.IcacheSyncs == Syncs + Step);

    CHECK(NT_SUCCESS(Map(&A, Segment, &Writable, 0, 0, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Writable, 0x1111)));
    CHECK(NT_SUCCESS(MiUnmapView(&B, BaseB)));
    BaseB = 0;
    CHECK(NT_SUCCESS(Map(&B, Segment, &BaseB, 0, 0, MI_PROT_EXECUTE_READ)));
    CHECK(NT_SUCCESS(MachineTouch(&World.Machine, 1, BaseB, MachineExecute, TRUE)));
    CHECK(World.Machine.IcacheSyncs == Syncs + 2 * Step);
    CHECK(UserRead64(&World, 1, BaseB, NULL) == 0x1111);

    CHECK(NT_SUCCESS(MiUnmapView(&A, Writable)));
    CHECK(NT_SUCCESS(MiUnmapView(&A, BaseA)));
    CHECK(NT_SUCCESS(MiUnmapView(&B, BaseB)));
    MiSegmentDereference(Segment);
    SpaceDestroy(&World, 1, &B);
    SpaceDestroy(&World, 0, &A);
    MiPfnDrainCaches(&World.System.Pfn);
    for (i = 0; i < RTL_NUMBER_OF(Clean); i++)
        CHECK(Clean[i] == 0);
    WorldExpectClean(&World, 512);
    MiPfnDbSetExecClean(&World.System.Pfn, NULL);
    WorldDestroy(&World);
}

static void
SectionSparseDataFile(void)
{
    TEST_WORLD World;
    TEST_FILE File;
    PMI_SEGMENT Segment;
    PMI_CHUNK_INDEX Index;
    ULONG64 Size = 1ULL << 40;
    ULONG64 Base = 0;
    ULONG64 ViewSize = 0x40000;
    ULONG Chunks = 0;
    UCHAR Byte;

    WorldCreate(&World, 512, 1, 100000);
    WorldAttach(&World, 0, &World.System.SystemSpace);
    FileCreate(&File, 0x100000);

    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, Size, MI_PROT_READWRITE, &TestFileOps, &File,
                                     NULL, 0, &Segment)));
    CHECK((ULONG64)Segment->PageCount == Size >> PAGE_SHIFT && Segment->ChunkIndex == NULL);
    CHECK(!MiSegmentIsResident(Segment, Size - PAGE_SIZE, PAGE_SIZE));
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, Size)) && File.Writes == 0);
    CHECK(MiSegmentPurge(Segment, 0, 0));
    CHECK(NT_SUCCESS(MiSegmentExtend(Segment, Size + PAGE_SIZE)));
    CHECK(Segment->ChunkIndex == NULL);

    CHECK(NT_SUCCESS(MiMapView(&World.System.SystemSpace, Segment, &Base, 0x80000, &ViewSize, MI_PROT_READWRITE, 0)));
    CHECK(NT_SUCCESS(MachineAccessMemory(&World.Machine, 0, Base + 0x1005, &Byte, 1, MachineRead, FALSE)));
    CHECK(Byte == File.Data[0x81005]);
    Byte ^= 0xFF;
    CHECK(NT_SUCCESS(MachineAccessMemory(&World.Machine, 0, Base + 0x1005, &Byte, 1, MachineWrite, FALSE)));
    CHECK(NT_SUCCESS(MiUnmapView(&World.System.SystemSpace, Base)));

    for (Index = Segment->ChunkIndex; Index != NULL; Index = Index->Next)
        Chunks++;
    CHECK(Chunks == 1);

    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, Size)));
    CHECK(File.Writes == 1 && File.Data[0x81005] == Byte);
    CHECK(MiSegmentPurge(Segment, 0, 0));
    CHECK(!MiSegmentIsResident(Segment, 0x81000, PAGE_SIZE));

    MiSegmentDereferenceAndClose(Segment);
    CHECK(IsListEmpty(&World.System.SegmentList) && WorldCheck(&World) == 0);
    WorldAttach(&World, 0, NULL);
    FileDestroy(&File);
    WorldDestroy(&World);
}

typedef struct _SECTION_PURGE_IN_FLIGHT
{
    PMI_SEGMENT Segment;
    volatile LONG Done;
} SECTION_PURGE_IN_FLIGHT;

static void *
SectionPurgeInFlightWorker(void *Context)
{
    SECTION_PURGE_IN_FLIGHT *State = Context;

    MiHostCpu = 0;
    MachineCpu = 0;
    MiSegmentPurge(State->Segment, 0, PAGE_SIZE);
    __atomic_store_n(&State->Done, 1, __ATOMIC_RELEASE);
    return NULL;
}

static
void
SectionPurgeWaitsForWriter(void)
{
    struct timespec Pause = { 0, 500000 };
    SECTION_PURGE_IN_FLIGHT State;
    MI_ADDRESS_SPACE Space;
    PMI_SEGMENT Segment;
    TEST_WORLD World;
    TEST_FILE File;
    pthread_t Worker;
    ULONG64 Base = 0x40000000;
    MI_PTE OriginalPte;
    ULONG Frame;
    ULONG Spin;

    WorldCreate(&World, 256, 1, 100000);
    FileCreate(&File, KB64);
    SpaceCreate(&World, 0, &Space);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, KB64, MI_PROT_READWRITE,
                                     &TestFileOps, &File, NULL, 0, &Segment)));
    CHECK(NT_SUCCESS(Map(&Space, Segment, &Base, 0, KB64, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 8, 0x5A5A5A5A)));
    CHECK(NT_SUCCESS(MiUnmapView(&Space, Base)));

    Frame = MiPfnTakeModified(&World.System.Pfn, TRUE);
    CHECK(Frame != MI_FRAME_INVALID);
    if (Frame != MI_FRAME_INVALID)
    {
        CHECK((World.PfnArray[Frame].Flags & MI_PFN_FLAG_IN_FLIGHT) != 0);
        OriginalPte = World.PfnArray[Frame].OriginalPte;
        State.Segment = Segment;
        State.Done = 0;
        MI_ASSERT(pthread_create(&Worker, NULL, SectionPurgeInFlightWorker, &State) == 0);
        for (Spin = 0; Spin < 200 && !__atomic_load_n(&State.Done, __ATOMIC_ACQUIRE); Spin++)
            nanosleep(&Pause, NULL);
        CHECK(!__atomic_load_n(&State.Done, __ATOMIC_ACQUIRE));
        MiPfnWriteComplete(&World.System.Pfn, Frame, OriginalPte, TRUE);
        MI_ASSERT(pthread_join(Worker, NULL) == 0);
        CHECK(__atomic_load_n(&State.Done, __ATOMIC_ACQUIRE));
        CHECK(!MiSegmentIsResident(Segment, 0, PAGE_SIZE));
    }

    SpaceDestroy(&World, 0, &Space);
    MiSegmentDereference(Segment);
    WorldExpectClean(&World, 256);
    FileDestroy(&File);
    WorldDestroy(&World);
}

typedef struct _SECTION_PROTO_WRITE
{
    PMI_SYSTEM System;
    ULONG Frame;
    NTSTATUS Status;
    volatile LONG Done;
} SECTION_PROTO_WRITE;

static void *
SectionProtoWriteWorker(void *Context)
{
    SECTION_PROTO_WRITE *State = Context;

    MiHostCpu = 0;
    MachineCpu = 0;
    State->Status = MiWritePrototypePage(State->System, State->Frame);
    __atomic_store_n(&State->Done, 1, __ATOMIC_RELEASE);
    return NULL;
}

static
void
SectionPurgeFlushWriterNoCycle(void)
{
    struct timespec Pause = { 0, 500000 };
    SECTION_PURGE_IN_FLIGHT Purge;
    SECTION_PROTO_WRITE Write;
    MI_ADDRESS_SPACE Space;
    PMI_SEGMENT Segment;
    TEST_WORLD World;
    TEST_FILE File;
    pthread_t Purger, Writer;
    ULONG64 Base = 0x40000000;
    ULONG Frame;
    ULONG Spin;

    WorldCreate(&World, 256, 1, 100000);
    FileCreate(&File, KB64);
    SpaceCreate(&World, 0, &Space);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, KB64, MI_PROT_READWRITE,
                                     &TestFileOps, &File, NULL, 0, &Segment)));
    CHECK(NT_SUCCESS(Map(&Space, Segment, &Base, 0, KB64, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + 8, 0x5A5A5A5A)));
    CHECK(NT_SUCCESS(MiUnmapView(&Space, Base)));

    Frame = MiPfnTakeModified(&World.System.Pfn, TRUE);
    CHECK(Frame != MI_FRAME_INVALID);
    if (Frame != MI_FRAME_INVALID)
    {
        MI_MUTEX_ACQUIRE(&Segment->FlushLock);
        Purge.Segment = Segment;
        Purge.Done = 0;
        MI_ASSERT(pthread_create(&Purger, NULL, SectionPurgeInFlightWorker, &Purge) == 0);
        for (Spin = 0; Spin < 100 && !__atomic_load_n(&Purge.Done, __ATOMIC_ACQUIRE); Spin++)
            nanosleep(&Pause, NULL);
        CHECK(!__atomic_load_n(&Purge.Done, __ATOMIC_ACQUIRE));

        Write.System = &World.System;
        Write.Frame = Frame;
        Write.Status = STATUS_SUCCESS;
        Write.Done = 0;
        MI_ASSERT(pthread_create(&Writer, NULL, SectionProtoWriteWorker, &Write) == 0);
        while (!__atomic_load_n(&Purge.Done, __ATOMIC_ACQUIRE) || !__atomic_load_n(&Write.Done, __ATOMIC_ACQUIRE))
            nanosleep(&Pause, NULL);
        CHECK(__atomic_load_n(&Write.Done, __ATOMIC_ACQUIRE));
        CHECK(__atomic_load_n(&Purge.Done, __ATOMIC_ACQUIRE));

        MI_MUTEX_RELEASE(&Segment->FlushLock);
        MI_ASSERT(pthread_join(Writer, NULL) == 0);
        MI_ASSERT(pthread_join(Purger, NULL) == 0);
        CHECK(Write.Status == STATUS_CANT_WAIT);
        CHECK(!MiSegmentIsResident(Segment, 0, PAGE_SIZE));
    }

    SpaceDestroy(&World, 0, &Space);
    MiSegmentDereference(Segment);
    WorldExpectClean(&World, 256);
    FileDestroy(&File);
    WorldDestroy(&World);
}

typedef struct _SECTION_FLUSH_IN_FLIGHT
{
    TEST_FILE File;
    PMI_SYSTEM System;
    ULONG Frame;
    ULONG Finished;
    BOOLEAN Busy;
    NTSTATUS Status;
} SECTION_FLUSH_IN_FLIGHT;

static
NTSTATUS
SectionFlushInFlightRead(PVOID Context, ULONG64 Offset, ULONG Length, PVOID Buffer)
{
    return TestFileOps.Read(&((SECTION_FLUSH_IN_FLIGHT *)Context)->File, Offset, Length, Buffer);
}

static
NTSTATUS
SectionFlushInFlightWrite(PVOID Context, ULONG64 Offset, ULONG Length, PVOID Buffer)
{
    return TestFileOps.Write(&((SECTION_FLUSH_IN_FLIGHT *)Context)->File, Offset, Length, Buffer);
}

static
NTSTATUS
SectionFlushInFlightAcquire(PVOID Context, ULONG64 EndingOffset, PVOID *Token)
{
    UNREFERENCED_PARAMETER(EndingOffset);
    *Token = NULL;
    return ((SECTION_FLUSH_IN_FLIGHT *)Context)->Busy ? STATUS_CANT_WAIT : STATUS_SUCCESS;
}

static
void
SectionFlushInFlightFinish(PVOID Context)
{
    SECTION_FLUSH_IN_FLIGHT *State = Context;

    if (State->Finished++ == 0)
        State->Status = MiWritePrototypePage(State->System, State->Frame);
}

static
void
SectionFlushWaitsForWriter(void)
{
    ULONG Pages, Busy;

    for (Pages = 1; Pages <= 3; Pages += 2)
    {
        for (Busy = 0; Busy < 2; Busy++)
        {
            MI_FILE_OPS Ops = { .Read = SectionFlushInFlightRead, .Write = SectionFlushInFlightWrite,
                                .AcquireForModWrite = SectionFlushInFlightAcquire };
            SECTION_FLUSH_IN_FLIGHT State = {0};
            MI_ADDRESS_SPACE Space;
            PMI_SEGMENT Segment;
            TEST_WORLD World;
            ULONG64 Base = 0;
            NTSTATUS Status;
            ULONG i;

            WorldCreate(&World, 256, 1, 100000);
            FileCreate(&State.File, KB64);
            SpaceCreate(&World, 0, &Space);
            State.System = &World.System;
            State.Busy = (BOOLEAN)Busy;
            CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, KB64, MI_PROT_READWRITE,
                                             &Ops, &State, NULL, 0, &Segment)));
            CHECK(NT_SUCCESS(Map(&Space, Segment, &Base, 0, KB64, MI_PROT_READWRITE)));
            for (i = 0; i < Pages; i++)
                CHECK(NT_SUCCESS(UserWrite64(&World, 0, Base + i * PAGE_SIZE, 0x1111 + i)));
            CHECK(NT_SUCCESS(MiUnmapView(&Space, Base)));

            State.Frame = MiPfnTakeModified(&World.System.Pfn, TRUE);
            CHECK(State.Frame != MI_FRAME_INVALID);
            MiHostPauseHook = SectionFlushInFlightFinish;
            MiHostPauseHookContext = &State;
            CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, KB64)));
            MiHostPauseHook = NULL;
            CHECK(State.Finished == 1);
            for (i = 0; i < Pages; i++)
                CHECK(*(ULONG64 *)(State.File.Data + i * PAGE_SIZE) == 0x1111 + i);
            if (State.Finished == 0)
                SectionFlushInFlightFinish(&State);
            CHECK(State.Status == STATUS_CANT_WAIT);

            for (i = 0; i < Pages; i++)
                *(ULONG64 *)(State.File.Data + i * PAGE_SIZE) = 0x2222 + i;
            CHECK(MiSegmentPurgeUnmodified(Segment, 0, KB64));
            Base = 0;
            CHECK(NT_SUCCESS(Map(&Space, Segment, &Base, 0, KB64, MI_PROT_READONLY)));
            for (i = 0; i < Pages; i++)
                CHECK(UserRead64(&World, 0, Base + i * PAGE_SIZE, &Status) == 0x2222 + i && NT_SUCCESS(Status));

            SpaceDestroy(&World, 0, &Space);
            MiSegmentDereference(Segment);
            for (i = 0; i < Pages; i++)
                CHECK(*(ULONG64 *)(State.File.Data + i * PAGE_SIZE) == 0x2222 + i);
            WorldExpectClean(&World, 256);
            FileDestroy(&State.File);
            WorldDestroy(&World);
        }
    }
}

#define SECTION_CLEAN_PAGES 64

typedef struct _SECTION_FLUSH_LOCKED
{
    PMI_PFN_DATABASE Pfn;
    ULONG Frame;
    ULONG Finished;
} SECTION_FLUSH_LOCKED;

static
void
SectionFlushLockedFinish(PVOID Context)
{
    SECTION_FLUSH_LOCKED *State = Context;

    if (State->Finished++ == 0)
    {
        MiPfnSetModified(State->Pfn, State->Frame);
        MiPfnUnlockAtDispatch(State->Pfn, State->Frame);
    }
}

static
void
SectionFlushCleanPages(void)
{
    const ULONG64 Size = SECTION_CLEAN_PAGES * PAGE_SIZE;
    SECTION_FLUSH_LOCKED State = {0};
    PMI_ADDRESS_SPACE System;
    PMI_SEGMENT Segment;
    TEST_WORLD World;
    TEST_FILE File;
    ULONG64 Base = 0;
    ULONG64 Value;
    ULONG64 Raises;
    ULONG Writes;
    ULONG64 Frame;
    ULONG64 Leaf;

    WorldCreate(&World, 1024, 1, 100000);
    FileCreate(&File, Size);
    System = &World.System.SystemSpace;
    WorldAttach(&World, 0, NULL);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, Size, MI_PROT_READWRITE,
                                     &TestFileOps, &File, NULL, 0, &Segment)));
    CHECK(NT_SUCCESS(Map(System, Segment, &Base, 0, Size, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(MiSegmentMarkDirty(Segment, 0, Size)));
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, Size)));
    CHECK(File.Writes != 0);

    Writes = File.Writes;
    Raises = MiHostIrqlRaises;
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, Size)));
    CHECK(MiHostIrqlRaises == Raises);
    CHECK(File.Writes == Writes);

    CHECK(NT_SUCCESS(MachineAccessMemory(&World.Machine, 0, Base + (SECTION_CLEAN_PAGES - 1) * PAGE_SIZE, &Value, 8,
                                         MachineRead, FALSE)));
    CHECK(MachineProbe(&World.Machine, 0, Base + (SECTION_CLEAN_PAGES - 1) * PAGE_SIZE, &Frame, &Leaf));
    State.Frame = (ULONG)Frame;
    State.Pfn = &World.System.Pfn;
    CHECK(NT_SUCCESS(MiSegmentMarkDirty(Segment, (SECTION_CLEAN_PAGES / 2) * PAGE_SIZE, PAGE_SIZE)));
    MiPfnLockAtDispatch(State.Pfn, State.Frame);
    MiHostPauseHook = SectionFlushLockedFinish;
    MiHostPauseHookContext = &State;
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, Size)));
    MiHostPauseHook = NULL;
    CHECK(State.Finished == 1);
    if (State.Finished == 0)
        SectionFlushLockedFinish(&State);
    CHECK(File.Writes == Writes + 2);
    CHECK(!(MI_PFN_FLAGS(&State.Pfn->Pfn[State.Frame]) & MI_PFN_FLAG_MODIFIED));

    CHECK(NT_SUCCESS(MiUnmapView(System, Base)));
    MiSegmentDereference(Segment);
    MiPfnDrainCaches(&World.System.Pfn);
    CHECK(WorldCheck(&World) == 0);
    CHECK(MiPfnAvailablePages(&World.System.Pfn) == 1024 - WORLD_RESERVED_FRAMES - World.WindowPages);
    FileDestroy(&File);
    WorldDestroy(&World);
}

typedef struct _SECTION_FLUSH_EARLIER
{
    PMI_PFN_DATABASE Pfn;
    ULONG Locked;
    ULONG Earlier;
    ULONG Finished;
} SECTION_FLUSH_EARLIER;

static
void
SectionFlushEarlierFinish(PVOID Context)
{
    SECTION_FLUSH_EARLIER *State = Context;

    if (State->Finished++ == 0)
    {
        MiPfnSetModified(State->Pfn, State->Earlier);
        MiPfnUnlockAtDispatch(State->Pfn, State->Locked);
    }
}

static
ULONG
SectionFlushFrame(TEST_WORLD *World, ULONG64 Va)
{
    ULONG64 Frame = 0;
    ULONG64 Leaf;
    ULONG64 Value;

    CHECK(NT_SUCCESS(MachineAccessMemory(&World->Machine, 0, Va, &Value, 8, MachineRead, FALSE)));
    CHECK(MachineProbe(&World->Machine, 0, Va, &Frame, &Leaf));
    return (ULONG)Frame;
}

static
void
SectionFlushSkipsCleanChunks(void)
{
    const ULONG64 Size = SECTION_CLEAN_PAGES * PAGE_SIZE;
    SECTION_FLUSH_EARLIER State = {0};
    PMI_PFN_DATABASE Pfn;
    PMI_ADDRESS_SPACE System;
    PMI_SEGMENT Segment;
    TEST_WORLD World;
    TEST_FILE File;
    ULONG64 Base = 0;
    ULONG Writes;
    ULONG Frame;

    WorldCreate(&World, 1024, 1, 100000);
    FileCreate(&File, Size);
    System = &World.System.SystemSpace;
    Pfn = &World.System.Pfn;
    WorldAttach(&World, 0, NULL);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, Size, MI_PROT_READWRITE,
                                     &TestFileOps, &File, NULL, 0, &Segment)));
    CHECK(NT_SUCCESS(Map(System, Segment, &Base, 0, Size, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(MiSegmentMarkDirty(Segment, 0, Size)));
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, Size)));
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, Size)));
    Frame = SectionFlushFrame(&World, Base + 40 * PAGE_SIZE);

    Writes = File.Writes;
    MI_ATOMIC_OR8(&Pfn->Pfn[Frame].Flags, MI_PFN_FLAG_MODIFIED);
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, Size)));
    CHECK(File.Writes == Writes);
    MiPfnSetModified(Pfn, Frame);
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, Size)));
    CHECK(File.Writes == Writes + 1);

    MiPfnSetModified(Pfn, Frame);
    File.FailWrites = 1;
    CHECK(!NT_SUCCESS(MiSegmentFlush(Segment, 0, Size)));
    CHECK(!NT_SUCCESS(MiSegmentFlush(Segment, 0, Size)));
    File.FailWrites = 0;
    Writes = File.Writes;
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, Size)));
    CHECK(File.Writes == Writes + 1);

    MiPfnSetModified(Pfn, Frame);
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, 20 * PAGE_SIZE)));
    CHECK(File.Writes == Writes + 1);
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 50 * PAGE_SIZE, Size - 50 * PAGE_SIZE)));
    CHECK(File.Writes == Writes + 1);
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, Size)));
    CHECK(File.Writes == Writes + 2);

    State.Pfn = Pfn;
    State.Earlier = Frame;
    State.Locked = SectionFlushFrame(&World, Base + 60 * PAGE_SIZE);
    MiPfnLockAtDispatch(Pfn, State.Locked);
    MiHostPauseHook = SectionFlushEarlierFinish;
    MiHostPauseHookContext = &State;
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, Size)));
    MiHostPauseHook = NULL;
    CHECK(State.Finished == 1);
    if (State.Finished == 0)
        SectionFlushEarlierFinish(&State);
    CHECK(File.Writes == Writes + 2);
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, Size)));
    CHECK(File.Writes == Writes + 3);
    CHECK(!(MI_PFN_FLAGS(&Pfn->Pfn[Frame]) & MI_PFN_FLAG_MODIFIED));

    CHECK(NT_SUCCESS(MiUnmapView(System, Base)));
    MiSegmentDereference(Segment);
    MiPfnDrainCaches(Pfn);
    CHECK(WorldCheck(&World) == 0);
    CHECK(MiPfnAvailablePages(Pfn) == 1024 - WORLD_RESERVED_FRAMES - World.WindowPages);
    FileDestroy(&File);
    WorldDestroy(&World);
}

static PMI_PTE SectionDirtySlot;

static void
SectionDirtyDuringPteUpdate(PMI_PTE Slot)
{
    if (Slot == SectionDirtySlot)
    {
        MI_PTE Pte = __atomic_load_n(Slot, __ATOMIC_SEQ_CST);

        MachineBeforePteUpdate = NULL;
        __atomic_store_n(Slot, MiArchPteSetDirty(Pte, TRUE), __ATOMIC_SEQ_CST);
    }
}

static void
SectionTrimConcurrentDirty(void)
{
    TEST_WORLD World;
    TEST_FILE File;
    MI_ADDRESS_SPACE Space;
    PMI_SEGMENT Segment;
    PMI_PTE Slot;
    ULONG64 Base = 0;
    ULONG Frame;
    NTSTATUS Status;

    WorldCreate(&World, 256, 1, 1024);
    FileCreate(&File, PAGE_SIZE);
    SpaceCreate(&World, 0, &Space);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, PAGE_SIZE, MI_PROT_READWRITE,
                                     &TestFileOps, &File, NULL, 0, &Segment)));
    CHECK(NT_SUCCESS(Map(&Space, Segment, &Base, 0, PAGE_SIZE, MI_PROT_READWRITE)));
    UserRead64(&World, 0, Base, &Status);
    CHECK(NT_SUCCESS(Status));
    Slot = MiPtLookup(&Space, Base, NULL);
    Frame = (ULONG)MiArchPteFrame(MiArchPteRead(Slot));
    CHECK(!(MI_PFN_FLAGS(&World.PfnArray[Frame]) & MI_PFN_FLAG_MODIFIED));
    SectionDirtySlot = Slot;
    MachineBeforePteUpdate = SectionDirtyDuringPteUpdate;
    CHECK(MiTrimAddressSpace(&Space, 1, TRUE) == 1);
    CHECK(MachineBeforePteUpdate == NULL);
    CHECK(MI_PFN_FLAGS(&World.PfnArray[Frame]) & MI_PFN_FLAG_MODIFIED);
    CHECK(MiWriteModifiedPages(&World.System, 1) == 1);
    SpaceDestroy(&World, 0, &Space);
    MiSegmentDereference(Segment);
    WorldExpectClean(&World, 256);
    FileDestroy(&File);
    WorldDestroy(&World);
}

static
void
SectionPrefetchVirtualRange(void)
{
    TEST_WORLD World;
    TEST_FILE File;
    MI_ADDRESS_SPACE A;
    PMI_SEGMENT Segment;
    ULONG64 Base = 0, Second = 0;
    ULONG64 Low, High;
    ULONG64 Size = 0x20000;
    NTSTATUS Status;
    ULONG Reads;
    ULONG i;

    WorldCreate(&World, 2048, 1, 100000);
    FileCreate(&File, 0x100000);
    SpaceCreate(&World, 0, &A);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, Size, MI_PROT_READONLY, &TestFileOps, &File,
                                     NULL, 0, &Segment)));
    CHECK(NT_SUCCESS(Map(&A, Segment, &Base, 0, Size, MI_PROT_READONLY)));
    CHECK(NT_SUCCESS(Map(&A, Segment, &Second, 0x10000, 0x8000, MI_PROT_READONLY)));
    CHECK(!MiSegmentIsResident(Segment, 0, 0x1000));

    CHECK(MiPrefetchVirtualRange(&A, Base, 0) == STATUS_INVALID_PARAMETER);
    CHECK(MiPrefetchVirtualRange(&A, ~0ULL - 0x10, 0x100) == STATUS_INVALID_PARAMETER);

    Reads = File.Reads;
    CHECK(NT_SUCCESS(MiPrefetchVirtualRange(&A, Base + 0x1800, 0x2000)));
    CHECK(File.Reads > Reads);
    CHECK(MiSegmentIsResident(Segment, 0x1000, 0x3000));
    CHECK(!MiSegmentIsResident(Segment, 0, 0x1000));
    CHECK(!MiSegmentIsResident(Segment, 0x4000, 0x1000));
    CHECK(MI_ATOMIC_READ64(&A.ResidentPages) == 0);

    CHECK(NT_SUCCESS(MiPrefetchVirtualRange(&A, Second, 0x8000)));
    CHECK(MiSegmentIsResident(Segment, 0x10000, 0x8000));
    CHECK(!MiSegmentIsResident(Segment, 0x18000, 0x1000));
    CHECK(MI_ATOMIC_READ64(&A.ResidentPages) == 0);

    Low = (Base < Second) ? Base : Second;
    High = (Base + Size > Second + 0x8000) ? Base + Size : Second + 0x8000;
    CHECK(NT_SUCCESS(MiPrefetchVirtualRange(&A, Low - 0x10000, High - Low + 0x20000)));
    CHECK(MiSegmentIsResident(Segment, 0, Size));
    CHECK(MI_ATOMIC_READ64(&A.ResidentPages) == 0);

    Reads = File.Reads;
    for (i = 0; i < Size / PAGE_SIZE; i++)
        UserRead64(&World, 0, Base + (ULONG64)i * PAGE_SIZE, &Status);
    CHECK(File.Reads == Reads);

    CHECK(NT_SUCCESS(MiUnmapView(&A, Second)));
    CHECK(NT_SUCCESS(MiUnmapView(&A, Base)));
    CHECK(NT_SUCCESS(MiPrefetchVirtualRange(&A, Base, Size)));
    MiSegmentDereference(Segment);
    SpaceDestroy(&World, 0, &A);
    WorldExpectClean(&World, 2048);
    FileDestroy(&File);
    WorldDestroy(&World);
}

typedef struct _PREFETCH_FILE
{
    TEST_FILE File;
    ULONG Calls, MaxCount;
} PREFETCH_FILE;

static NTSTATUS
PrefetchClusterRead(PVOID Context, ULONG64 Offset, const ULONG *Frames, ULONG Count, PULONG Transferred)
{
    PREFETCH_FILE *File = Context;
    ULONG i;

    File->Calls++;
    if (Count > File->MaxCount)
        File->MaxCount = Count;
    CHECK(Count > 1 && Count <= MI_MAX_FILE_PREFETCH_PAGES);
    CHECK(Offset + Count * PAGE_SIZE <= File->File.Size);
    for (i = 0; i < Count; i++)
    {
        PVOID Buffer = MiArchMapFrame(Frames[i]);
        memcpy(Buffer, File->File.Data + Offset + i * PAGE_SIZE, PAGE_SIZE);
        MiArchUnmapFrame(Buffer);
    }
    *Transferred = Count * PAGE_SIZE;
    return STATUS_SUCCESS;
}

static
void
SectionPrefetchClusters(void)
{
    TEST_WORLD World;
    PREFETCH_FILE File = {0};
    MI_FILE_OPS Ops = TestFileOps;
    MI_ADDRESS_SPACE Space;
    PMI_SEGMENT Segment;
    ULONG64 Base = 0;
    ULONG64 Size = 2 * MI_MAX_FILE_PREFETCH_PAGES * PAGE_SIZE;
    NTSTATUS Status;
    ULONG Bad = 0;
    ULONG i;

    WorldCreate(&World, 2048, 1, 100000);
    FileCreate(&File.File, Size);
    SpaceCreate(&World, 0, &Space);
    Ops.ReadPages = PrefetchClusterRead;
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, Size, MI_PROT_READONLY, &Ops, &File, NULL, 0,
                                     &Segment)));
    CHECK(NT_SUCCESS(Map(&Space, Segment, &Base, 0, 0, MI_PROT_READONLY)));

    CHECK(NT_SUCCESS(MiPrefetchVirtualRange(&Space, Base, Size)));
    CHECK(File.Calls == 2 && File.MaxCount == MI_MAX_FILE_PREFETCH_PAGES);
    CHECK(MiSegmentIsResident(Segment, 0, Size));
    CHECK(MI_ATOMIC_READ64(&Space.ResidentPages) == 0);
    for (i = 0; i < Size / PAGE_SIZE; i++)
        Bad += UserRead64(&World, 0, Base + (ULONG64)i * PAGE_SIZE, &Status) !=
               *(ULONG64 *)(File.File.Data + (ULONG64)i * PAGE_SIZE);
    CHECK(Bad == 0 && File.Calls == 2);

    CHECK(NT_SUCCESS(MiUnmapView(&Space, Base)));
    CHECK(MiSegmentPurge(Segment, 0, 0) == TRUE);
    File.Calls = 0;
    File.MaxCount = 0;
    CHECK(NT_SUCCESS(MiSegmentMakeResident(Segment, 0, Size)));
    CHECK(File.MaxCount == MI_MAX_FILE_IO_PAGES && File.Calls == Size / PAGE_SIZE / MI_MAX_FILE_IO_PAGES);

    MiSegmentDereference(Segment);
    SpaceDestroy(&World, 0, &Space);
    WorldExpectClean(&World, 2048);
    FileDestroy(&File.File);
    WorldDestroy(&World);
}

typedef struct _READ_RACE
{
    TEST_FILE File;
    TEST_WORLD *World;
    PMI_ADDRESS_SPACE Space;
    PMI_SEGMENT Segment;
    void (*During)(struct _READ_RACE *Race);
    ULONG Calls, UnderLock, Raced;
} READ_RACE;

/* the read has its data, and nobody but its caller knows that yet */
static void
ReadRaceStep(READ_RACE *Race)
{
    void (*During)(READ_RACE *Race) = Race->During;

    Race->Calls++;
    if (!MI_MUTEX_TRY_ACQUIRE(&Race->Segment->Lock))
    {
        Race->UnderLock++;
        return;
    }
    MI_MUTEX_RELEASE(&Race->Segment->Lock);
    if (During != NULL)
    {
        Race->During = NULL;
        Race->Raced++;
        During(Race);
    }
}

static NTSTATUS
ReadRaceRead(PVOID Context, ULONG64 Offset, ULONG Length, PVOID Buffer)
{
    READ_RACE *Race = Context;
    NTSTATUS Status = TestFileOps.Read(&Race->File, Offset, Length, Buffer);

    ReadRaceStep(Race);
    return Status;
}

static NTSTATUS
ReadRaceWrite(PVOID Context, ULONG64 Offset, ULONG Length, PVOID Buffer)
{
    READ_RACE *Race = Context;

    return TestFileOps.Write(&Race->File, Offset, Length, Buffer);
}

static NTSTATUS
ReadRaceReadPages(PVOID Context, ULONG64 Offset, const ULONG *Frames, ULONG Count, PULONG Transferred)
{
    READ_RACE *Race = Context;
    ULONG i;

    CHECK(Offset + Count * PAGE_SIZE <= Race->File.Size);
    for (i = 0; i < Count; i++)
    {
        PVOID Buffer = MiArchMapFrame(Frames[i]);
        memcpy(Buffer, Race->File.Data + Offset + i * PAGE_SIZE, PAGE_SIZE);
        MiArchUnmapFrame(Buffer);
    }
    *Transferred = Count * PAGE_SIZE;
    ReadRaceStep(Race);
    return STATUS_SUCCESS;
}

static void
ReadRacePurge(READ_RACE *Race)
{
    memset(Race->File.Data, 0x5A, 4 * PAGE_SIZE);
    CHECK(MiSegmentPurgeUnmodified(Race->Segment, 0, 4 * PAGE_SIZE));
}

static void
ReadRaceOtherReader(READ_RACE *Race)
{
    CHECK(NT_SUCCESS(MiSegmentMakeResident(Race->Segment, 0, PAGE_SIZE)));
    CHECK(MiSegmentIsResident(Race->Segment, 0, PAGE_SIZE));
}

/* a page comes in, changes, is written and is taken for other uses: its prototype looks as if nothing had happened */
static void
ReadRaceChange(READ_RACE *Race, BOOLEAN ModifiedWriter)
{
    PMI_PFN_DATABASE Pfn = &Race->World->System.Pfn;
    ULONG Taken[256], Count = 0;
    ULONG64 Base = 0;

    CHECK(NT_SUCCESS(Map(Race->Space, Race->Segment, &Base, 0, 0, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(Race->World, 0, Base, 0x1122334455667788ULL)));
    CHECK(NT_SUCCESS(MiUnmapView(Race->Space, Base)));
    CHECK(MiSegmentIsResident(Race->Segment, 0, PAGE_SIZE));
    if (ModifiedWriter)
        MiWriteModifiedPages(&Race->World->System, 16);
    else
        CHECK(NT_SUCCESS(MiSegmentFlush(Race->Segment, 0, PAGE_SIZE)));
    CHECK(*(ULONG64 *)Race->File.Data == 0x1122334455667788ULL);
    while (Count < RTL_NUMBER_OF(Taken) && (Taken[Count] = MiPfnAllocatePage(Pfn, 0)) != MI_FRAME_INVALID)
        Count++;
    CHECK(Count < RTL_NUMBER_OF(Taken));
    while (Count != 0)
        MiPfnShareDecrement(Pfn, Taken[--Count], TRUE);
    CHECK(!MiSegmentIsResident(Race->Segment, 0, PAGE_SIZE));
}

static void
ReadRaceFlush(READ_RACE *Race)
{
    ReadRaceChange(Race, FALSE);
}

static void
ReadRaceModifiedWriter(READ_RACE *Race)
{
    ReadRaceChange(Race, TRUE);
}

static void
ReadRaceExtend(READ_RACE *Race)
{
    CHECK(NT_SUCCESS(MiSegmentExtend(Race->Segment, 4 * PAGE_SIZE)));
}

static
void
SectionReadWithoutLock(void)
{
    static const struct
    {
        void (*During)(READ_RACE *Race);
        ULONG64 Size;
        ULONG Calls;
    } Cases[] =
    {
        { NULL, 4 * PAGE_SIZE, 1 },
        { ReadRacePurge, 4 * PAGE_SIZE, 2 },
        { ReadRaceOtherReader, 4 * PAGE_SIZE, 2 },
        { ReadRaceFlush, 4 * PAGE_SIZE, 3 },
        { ReadRaceModifiedWriter, 4 * PAGE_SIZE, 3 },
        { ReadRaceExtend, 0x100, 2 },
    };
    ULONG Case, Clustered;

    for (Case = 0; Case < RTL_NUMBER_OF(Cases); Case++)
    {
        for (Clustered = 0; Clustered < 2; Clustered++)
        {
            ULONG Pages = Clustered && Cases[Case].Size >= 4 * PAGE_SIZE ? 4 : 1;
            TEST_WORLD World;
            READ_RACE Race = {0};
            MI_FILE_OPS Ops = { .Read = ReadRaceRead, .Write = ReadRaceWrite };
            MI_ADDRESS_SPACE Space;
            ULONG64 Base = 0;
            NTSTATUS Status;
            ULONG Bad = 0, i;

            WorldCreate(&World, 128, 1, 100000);
            FileCreate(&Race.File, 4 * PAGE_SIZE);
            SpaceCreate(&World, 0, &Space);
            if (Clustered)
                Ops.ReadPages = ReadRaceReadPages;
            CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, Cases[Case].Size, MI_PROT_READWRITE,
                                             &Ops, &Race, NULL, 0, &Race.Segment)));
            Race.World = &World;
            Race.Space = &Space;
            Race.During = Cases[Case].During;

            CHECK(NT_SUCCESS(MiSegmentMakeResident(Race.Segment, 0, Pages * PAGE_SIZE)));
            CHECK(Race.UnderLock == 0);
            CHECK(Race.Raced == (Cases[Case].During != NULL));
            CHECK(Clustered || Race.Calls == Cases[Case].Calls);
            CHECK(IsListEmpty(&Race.Segment->Reads));
            CHECK(MiSegmentIsResident(Race.Segment, 0, Pages * PAGE_SIZE));
            CHECK(NT_SUCCESS(Map(&Space, Race.Segment, &Base, 0, 0, MI_PROT_READONLY)));
            for (i = 0; i < Pages * PAGE_SIZE; i += sizeof(ULONG64))
                Bad += UserRead64(&World, 0, Base + i, &Status) !=
                       (i < (ULONG64)Race.Segment->SizeInBytes ? *(ULONG64 *)(Race.File.Data + i) : 0);
            CHECK(Bad == 0);
            CHECK(NT_SUCCESS(MiUnmapView(&Space, Base)));

            /* the same through a page fault, and a read that fails leaves nothing behind */
            CHECK(MiSegmentPurge(Race.Segment, 0, 0));
            Base = 0;
            CHECK(NT_SUCCESS(Map(&Space, Race.Segment, &Base, 0, 0, MI_PROT_READONLY)));
            if (Cases[Case].During == ReadRacePurge || Cases[Case].During == ReadRaceOtherReader)
                Race.During = Cases[Case].During;
            CHECK(UserRead64(&World, 0, Base, &Status) == *(ULONG64 *)Race.File.Data && NT_SUCCESS(Status));
            CHECK(Race.UnderLock == 0 && Race.During == NULL);
            CHECK(NT_SUCCESS(MiUnmapView(&Space, Base)));
            CHECK(MiSegmentPurge(Race.Segment, 0, 0));
            MI_ATOMIC_ADD32(&Race.File.FailReads, 1);
            CHECK(Clustered || !NT_SUCCESS(MiSegmentMakeResident(Race.Segment, 0, PAGE_SIZE)));
            CHECK(IsListEmpty(&Race.Segment->Reads));

            MiSegmentDereference(Race.Segment);
            SpaceDestroy(&World, 0, &Space);
            WorldExpectClean(&World, 128);
            FileDestroy(&Race.File);
            WorldDestroy(&World);
        }
    }
}

static
void
SectionCacheViewPrefault(void)
{
    static const MI_FAULT_ACCESS Access[2] = { MiFaultRead, MiFaultWrite };
    TEST_WORLD World;
    TEST_FILE File;
    PMI_ADDRESS_SPACE System;
    PMI_SEGMENT Segment;
    ULONG64 Base[3] = { 0, 0, 0 };
    ULONG64 Value;
    ULONG64 Frame, Leaf, Expected;
    LONG64 Reads;
    ULONG i, v;

    WorldCreate(&World, 1024, 1, 100000);
    World.Machine.StrictTlb = TRUE;
    FileCreate(&File, 8 * PAGE_SIZE);
    System = &World.System.SystemSpace;
    WorldAttach(&World, 0, NULL);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, 8 * PAGE_SIZE, MI_PROT_READWRITE,
                                     &TestFileOps, &File, NULL, 0, &Segment)));
    for (v = 0; v < 3; v++)
        CHECK(NT_SUCCESS(Map(System, Segment, &Base[v], 0, 8 * PAGE_SIZE, MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(MiSegmentMarkDirty(Segment, 0, 4 * PAGE_SIZE)));
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, 4 * PAGE_SIZE)));
    for (i = 0; i < 4; i++)
    {
        CHECK(NT_SUCCESS(MachineAccessMemory(&World.Machine, 0, Base[0] + i * PAGE_SIZE, &Value, 8, MachineRead,
                                             FALSE)));
    }

    Reads = File.Reads;
    for (v = 0; v < 2; v++)
    {
        MiPrefaultCacheView(System, Base[v + 1] + 8, 16 * PAGE_SIZE, Access[v]);
        CHECK(File.Reads == Reads);
        for (i = 0; i < 8; i++)
        {
            BOOLEAN Mapped = MachineProbe(&World.Machine, 0, Base[v + 1] + i * PAGE_SIZE, &Frame, &Leaf);

            CHECK(Mapped == (i < 4));
            if (!Mapped)
                continue;
            CHECK(MiArchPteIsDirty(Leaf) == (Access[v] == MiFaultWrite));
            CHECK(MachineProbe(&World.Machine, 0, Base[0] + i * PAGE_SIZE, &Expected, &Leaf) && Frame == Expected);
        }
    }

    for (v = 0; v < 3; v++)
        CHECK(NT_SUCCESS(MiUnmapView(System, Base[v])));
    MiSegmentDereference(Segment);
    MiPfnDrainCaches(&World.System.Pfn);
    CHECK(WorldCheck(&World) == 0);
    CHECK(MiPfnAvailablePages(&World.System.Pfn) == 1024 - WORLD_RESERVED_FRAMES - World.WindowPages);
    FileDestroy(&File);
    WorldDestroy(&World);
}

void
TestSection(void)
{
    SectionPrefetchVirtualRange();
    SectionPrefetchClusters();
    SectionReadWithoutLock();
    SectionTrimConcurrentDirty();
    SectionWriterAdmission();
    SectionVadCache();
    SectionConcurrentChurn();
    SectionUnmapBatch();
    SectionPurgeWaitsForWriter();
    SectionPurgeFlushWriterNoCycle();
    SectionFlushWaitsForWriter();
    SectionFlushCleanPages();
    SectionFlushSkipsCleanChunks();
    SectionFullUnmapBatches();
    SectionSharedDataFile();
    SectionSparseDataFile();
    SectionPageFileBacked();
    SectionViewCommitCompatibility();
    SectionReservedPageFile();
    SectionReservedPageFileSparse();
    SectionReservedPageFileHuge();
    SectionReservedGrowsTree();
#ifdef MM_HOST_ALLOC_TEST
    SectionReservedCommitAllocationFailure();
#endif
    SectionCopyOnWrite();
    SectionCopyOnWriteOwnerCharge();
    SectionSystemSpaceView();
    SectionSystemRangeModifiedBatch();
    SectionCacheViewLazyUnmap();
    SectionRangeModifiedStaleWriter();
    SectionViewOutlivesOwner();
    SectionUnusedCache();
    SectionUnusedNeedsFrames();
    SectionUnusedRepurposed();
    SectionUnusedLowMemory();
    SectionCloseWhenUnused();
    SectionFramelessReleaseDeferred();
    SectionViewProtection();
    SectionClusterRead();
    SectionPlaceholderView();
    if (MiArchDescribe()->SupportsLargePages)
    {
        SectionSplitBootMapping();
        SectionUncachedLargePages();
    }
    SectionUncachedPageFile();
    SectionImageWindow();
    SectionImageWindowTopDown();
    SectionExecCleanFrames();
    SectionCacheViewPrefault();
}

static void
ImageRelocationRollback(void)
{
    MI_SEGMENT_LAYOUT Layout = { 0, 2, 0, 2 * PAGE_SIZE, MI_PROT_READONLY };
    TEST_WORLD World;
    TEST_FILE File;
    PMI_SEGMENT Image;
    PUCHAR Pages[2];
    UCHAR Original[16];
    ULONG Page;

    WorldCreate(&World, 256, 1, 100000);
    WorldAttachPageFile(&World, 32);
    FileCreate(&File, 2 * PAGE_SIZE);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentImage, 2 * PAGE_SIZE, MI_PROT_READONLY,
                                     &TestFileOps, &File, &Layout, 1, &Image)));
    CHECK(NT_SUCCESS(MiReadImageSegment(Image, 0, Original, sizeof(Original))));
    for (Page = 0; Page < RTL_NUMBER_OF(Pages); Page++)
    {
        Pages[Page] = malloc(PAGE_SIZE);
        CHECK(Pages[Page] != NULL);
        memcpy(Pages[Page], File.Data + Page * PAGE_SIZE, PAGE_SIZE);
        *(ULONG64 *)Pages[Page] = 0xABCDEF0123456789ULL;
    }
    File.FailReads = TRUE;
    CHECK(MiReplaceImagePages(Image, Pages, RTL_NUMBER_OF(Pages)) == STATUS_IN_PAGE_ERROR);
    CHECK(Image->CommitCharge == 2);
    CHECK(NT_SUCCESS(MiReadImageSegment(Image, 0, Original, sizeof(Original))));
    CHECK(*(ULONG64 *)Original == 0xABCDEF0123456789ULL);
    CHECK(MiWriteModifiedPages(&World.System, 32) == 1);
    CHECK(World.Paging.PageFile.SlotsInUse == 1);
    CHECK(File.Writes == 0);
    CHECK(MiSegmentDereferenceAndClose(Image));
    CHECK(World.Paging.PageFile.SlotsInUse == 0);
    CHECK(MI_ATOMIC_READ64(&World.System.CommittedPages) == 0);
    CHECK(IsListEmpty(&World.System.SegmentList));
    for (Page = 0; Page < RTL_NUMBER_OF(Pages); Page++)
        free(Pages[Page]);
    WorldExpectClean(&World, 256);
    FileDestroy(&File);
    WorldDestroy(&World);
}

static void
ImageRelocatedBacking(void)
{
    MI_SEGMENT_LAYOUT Layout[] =
    {
        { 0, 1, 0, PAGE_SIZE, MI_PROT_READONLY },
        { 1, 1, PAGE_SIZE, PAGE_SIZE, MI_PROT_EXECUTE_READ },
        { 2, 1, 0, 0, MI_PROT_READWRITE }
    };
    TEST_WORLD World;
    TEST_FILE File;
    MI_ADDRESS_SPACE A, B;
    PMI_SEGMENT Image;
    MI_MEMORY_INFORMATION Info;
    ULONG64 BaseA = 0, BaseB = 0;
    PUCHAR Pages[3];
    UCHAR Cross[16];
    ULONG Page, Frame, Held[1024], HeldCount = 0;
    NTSTATUS Status;

    WorldCreate(&World, 1024, 2, 100000);
    World.Machine.StrictTlb = TRUE;
    WorldAttachPageFile(&World, 256);
    FileCreate(&File, 2 * PAGE_SIZE);
    SpaceCreate(&World, 0, &A);
    SpaceCreate(&World, 1, &B);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentImage, 3 * PAGE_SIZE, MI_PROT_EXECUTE_READ,
                                     &TestFileOps, &File, Layout, RTL_NUMBER_OF(Layout), &Image)));
    CHECK(NT_SUCCESS(MiReadImageSegment(Image, PAGE_SIZE - 8, Cross, sizeof(Cross))));
    CHECK(memcmp(Cross, File.Data + PAGE_SIZE - 8, sizeof(Cross)) == 0);
    CHECK(MiReadImageSegment(Image, 3 * PAGE_SIZE - 8, Cross, sizeof(Cross)) == STATUS_INVALID_PARAMETER);
    CHECK(Image->CommitCharge == 0);
    for (Page = 0; Page < RTL_NUMBER_OF(Pages); Page++)
    {
        Pages[Page] = malloc(PAGE_SIZE);
        CHECK(Pages[Page] != NULL);
        CHECK(NT_SUCCESS(MiReadImageSegment(Image, (ULONG64)Page * PAGE_SIZE, Pages[Page], PAGE_SIZE)));
        *(ULONG64 *)(Pages[Page] + 32) = 0x1234567890000000ULL + Page;
    }
    World.System.CommitLimit = MI_ATOMIC_READ64(&World.System.CommittedPages);
    CHECK(MiReplaceImagePages(Image, Pages, RTL_NUMBER_OF(Pages)) == STATUS_COMMITMENT_LIMIT);
    CHECK(Image->CommitCharge == 0);
    CHECK(NT_SUCCESS(MiReadImageSegment(Image, 32, Cross, sizeof(Cross))));
    CHECK(memcmp(Cross, File.Data + 32, sizeof(Cross)) == 0);
    World.System.CommitLimit = 100000;
    CHECK(NT_SUCCESS(MiReplaceImagePages(Image, Pages, RTL_NUMBER_OF(Pages))));
    CHECK(Image->CommitCharge == RTL_NUMBER_OF(Pages));
    CHECK(NT_SUCCESS(Map(&A, Image, &BaseA, 0, 0, MI_PROT_READONLY)));
    CHECK(NT_SUCCESS(Map(&B, Image, &BaseB, 0, 0, MI_PROT_READONLY)));
    CHECK(MiReplaceImagePages(Image, Pages, RTL_NUMBER_OF(Pages)) == STATUS_CONFLICTING_ADDRESSES);
    CHECK(Image->CommitCharge == RTL_NUMBER_OF(Pages));
    for (Page = 0; Page < RTL_NUMBER_OF(Pages); Page++)
    {
        CHECK(UserRead64(&World, 0, BaseA + Page * PAGE_SIZE + 32, &Status) == 0x1234567890000000ULL + Page);
        CHECK(NT_SUCCESS(Status));
        CHECK(UserRead64(&World, 1, BaseB + Page * PAGE_SIZE + 32, &Status) == 0x1234567890000000ULL + Page);
        CHECK(NT_SUCCESS(Status));
        free(Pages[Page]);
    }
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, BaseA, &Info)) && Info.Protect == MI_PROT_READONLY);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, BaseA + PAGE_SIZE, &Info)) && Info.Protect == MI_PROT_EXECUTE_READ);
    CHECK(UserWrite64(&World, 0, BaseA + 32, 1) == STATUS_ACCESS_VIOLATION);
    CHECK(UserWrite64(&World, 0, BaseA + PAGE_SIZE + 32, 1) == STATUS_ACCESS_VIOLATION);
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, BaseA + 2 * PAGE_SIZE + 32, 0x1234)));
    CHECK(UserRead64(&World, 1, BaseB + 2 * PAGE_SIZE + 32, &Status) == 0x1234567890000002ULL);
    CHECK(MiTrimAddressSpace(&A, 1000, TRUE) != 0);
    CHECK(MiTrimAddressSpace(&B, 1000, TRUE) != 0);
    CHECK(MiWriteModifiedPages(&World.System, 1000) != 0);
    CHECK(File.Writes == 0);
    CHECK(World.Paging.PageFile.SlotsInUse == 4);
    while ((Frame = MiPfnAllocatePage(&World.System.Pfn, TEST_ANY_FRAME)) != MI_FRAME_INVALID)
        Held[HeldCount++] = Frame;
    CHECK(MiPfnListCount(&World.System.Pfn, MiPageStandby) == 0);
    for (Page = 0; Page < HeldCount; Page++)
        MiPfnShareDecrement(&World.System.Pfn, Held[Page], TRUE);
    for (Page = 0; Page < RTL_NUMBER_OF(Pages); Page++)
    {
        CHECK(UserRead64(&World, 1, BaseB + Page * PAGE_SIZE + 32, &Status) == 0x1234567890000000ULL + Page);
        CHECK(NT_SUCCESS(Status));
    }
    CHECK(UserRead64(&World, 0, BaseA + 2 * PAGE_SIZE + 32, &Status) == 0x1234);
    CHECK(MI_ATOMIC_READ64(&World.Paging.PageFile.PagesRead) == 4);
    MiSegmentDereference(Image);
    SpaceDestroy(&World, 0, &A);
    SpaceDestroy(&World, 1, &B);
    CHECK(IsListEmpty(&World.System.SegmentList));
    WorldExpectClean(&World, 1024);
    FileDestroy(&File);
    WorldDestroy(&World);
}

static void
RecordCfgBinding(PVOID Page, ULONG64 Bitmap, BOOLEAN ExportSuppression)
{
    UNREFERENCED_PARAMETER(ExportSuppression);
    *(PULONG64)Page = Bitmap;
}

static void
ImageCfgScp(void)
{
    MI_SEGMENT_LAYOUT Layout = { 0, 1, 0, PAGE_SIZE, MI_PROT_READONLY };
    TEST_WORLD World;
    TEST_FILE File;
    MI_ADDRESS_SPACE A, B;
    PMI_SEGMENT Image;
    MI_MEMORY_INFORMATION Info;
    ULONG64 BaseA = 0, BaseB = 0, Size = 0, Bitmap, Address;
    MI_WORKING_SET_EX_INFORMATION Ws;
    ULONG Old;
    NTSTATUS Status;

    WorldCreate(&World, 512, 2, 4096);
    WorldAttachPageFile(&World, 64);
    FileCreate(&File, PAGE_SIZE);
    SpaceCreate(&World, 0, &A);
    SpaceCreate(&World, 1, &B);
    MI_RW_ACQUIRE_EXCLUSIVE(&A.Lock);
    CHECK(NT_SUCCESS(MiCfgCreateBitmapLocked(&A, 0, 0x10000)));
    Bitmap = A.CfgBitmap->Node.StartingVpn << PAGE_SHIFT;
    MI_RW_RELEASE_EXCLUSIVE(&A.Lock);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentImage, PAGE_SIZE, MI_PROT_EXECUTE_READ,
                                     &TestFileOps, &File, &Layout, 1, &Image)));
    Image->BuildCfgPage = RecordCfgBinding;
    Image->CfgInstrumented = TRUE;
    CHECK(NT_SUCCESS(MiMapView(&A, Image, &BaseA, 0, &Size, MI_PROT_READONLY, MI_MEM_CFG_SCP)));
    CHECK(Size == 2 * PAGE_SIZE);
    Address = BaseA + PAGE_SIZE;
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, Address, &Info)));
    CHECK(Info.AllocationBase == BaseA && Info.Type == MI_MEM_IMAGE && Info.State == MI_MEM_COMMIT);
    CHECK(Info.BaseAddress == Address && Info.RegionSize == PAGE_SIZE && Info.Protect == MI_PROT_EXECUTE_READ);
    CHECK(UserRead64(&World, 0, Address, &Status) == Bitmap && NT_SUCCESS(Status));
    CHECK(UserWrite64(&World, 0, Address, 0) == STATUS_ACCESS_VIOLATION);
    Size = PAGE_SIZE;
    CHECK(MiProtectVirtualMemory(&A, &Address, &Size, MI_PROT_EXECUTE_READWRITE, &Old) == STATUS_SECTION_PROTECTION);
    CHECK(MiTrimRange(&A, Address, Address + PAGE_SIZE) == 1);
    MiWriteModifiedPages(&World.System, 512);
    CHECK(UserRead64(&World, 0, Address, &Status) == Bitmap && NT_SUCCESS(Status));
    Size = 0;
    CHECK(NT_SUCCESS(MiMapView(&B, Image, &BaseB, 0, &Size, MI_PROT_READONLY, MI_MEM_CFG_SCP)));
    CHECK(Size == 2 * PAGE_SIZE);
    CHECK(UserRead64(&World, 1, BaseB + PAGE_SIZE, &Status) == 0 && NT_SUCCESS(Status));
    CHECK(UserRead64(&World, 0, Address, &Status) == Bitmap && NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(MiUnmapView(&B, BaseB)));
    MI_RW_ACQUIRE_EXCLUSIVE(&B.Lock);
    CHECK(NT_SUCCESS(MiCfgCreateBitmapLocked(&B, Bitmap, 0x10000)));
    MI_RW_RELEASE_EXCLUSIVE(&B.Lock);
    Size = BaseB = 0;
    CHECK(NT_SUCCESS(MiMapView(&B, Image, &BaseB, 0, &Size, MI_PROT_READONLY, MI_MEM_CFG_SCP)));
    CHECK(UserRead64(&World, 1, BaseB + PAGE_SIZE, &Status) == Bitmap && NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(MiQueryWorkingSetEx(&A, Address, &Ws)) && Ws.Valid && Ws.Shared && Ws.ShareCount == 2);
    CHECK(NT_SUCCESS(MiUnmapView(&A, Address)));
    CHECK(NT_SUCCESS(MiQueryWorkingSetEx(&B, BaseB + PAGE_SIZE, &Ws)) && Ws.Valid && Ws.Shared && Ws.ShareCount == 1);
    CHECK(NT_SUCCESS(MiUnmapView(&B, BaseB)));
    Image->CfgInstrumented = FALSE;
    B.CfgExportSuppression = TRUE;
    Size = BaseA = BaseB = 0;
    CHECK(NT_SUCCESS(MiMapView(&A, Image, &BaseA, 0, &Size, MI_PROT_READONLY, MI_MEM_CFG_SCP)));
    Size = 0;
    CHECK(NT_SUCCESS(MiMapView(&B, Image, &BaseB, 0, &Size, MI_PROT_READONLY, MI_MEM_CFG_SCP)));
    CHECK(UserRead64(&World, 0, BaseA + PAGE_SIZE, &Status) == 0 && NT_SUCCESS(Status));
    CHECK(UserRead64(&World, 1, BaseB + PAGE_SIZE, &Status) == 0 && NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(MiQueryWorkingSetEx(&B, BaseB + PAGE_SIZE, &Ws)) && Ws.Valid && Ws.Shared && Ws.ShareCount == 2);
    CHECK(NT_SUCCESS(MiUnmapView(&A, BaseA)));
    CHECK(NT_SUCCESS(MiUnmapView(&B, BaseB)));
    Size = BaseB = 0;
    CHECK(NT_SUCCESS(MiMapView(&B, Image, &BaseB, 0, &Size, MI_PROT_READONLY, MI_MEM_NO_EXECUTE_IMAGE)));
    CHECK(Size == PAGE_SIZE);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&B, BaseB + PAGE_SIZE, &Info)) && Info.State == MI_MEM_FREE);
    CHECK(NT_SUCCESS(MiUnmapView(&B, BaseB)));
    MiSegmentDereference(Image);
    SpaceDestroy(&World, 0, &A);
    SpaceDestroy(&World, 1, &B);
    WorldExpectClean(&World, 512);
    FileDestroy(&File);
    WorldDestroy(&World);
}

void
TestImage(void)
{
    ImageRelocationRollback();
    ImageRelocatedBacking();
    ImageCfgScp();

    static MI_SEGMENT_LAYOUT Layout[] =
    {
        { 0, 1, 0, 0x400, MI_PROT_READONLY },
        { 1, 4, 0x400, 0x3A00, MI_PROT_EXECUTE_READ },
        { 5, 4, 0x3E00, 0x1234, MI_PROT_READWRITE },
        { 10, 2, 0x5200, 0x2000, MI_PROT_READONLY },
    };
    TEST_WORLD World;
    TEST_FILE File;
    MI_ADDRESS_SPACE A, B;
    MI_MEMORY_INFORMATION Info;
    PMI_SEGMENT Image;
    ULONG64 BaseA = 0, BaseB = 0;
    NTSTATUS Status;
    ULONG Old;

    WorldCreate(&World, 1024, 2, 100000);
    World.Machine.StrictTlb = TRUE;
    WorldAttachPageFile(&World, 256);
    FileCreate(&File, 9 * 4096);
    SpaceCreate(&World, 0, &A);
    SpaceCreate(&World, 1, &B);

    CHECK(MiSegmentCreate(&World.System, MiSegmentImage, 12 * 4096, MI_PROT_EXECUTE_READ, &TestFileOps, &File, NULL,
                          0, &Image) == STATUS_INVALID_PARAMETER);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentImage, 12 * 4096, MI_PROT_EXECUTE_READ, &TestFileOps,
                                     &File, Layout, 4, &Image)));
    CHECK(MiSegmentExtend(Image, 64 * 4096) == STATUS_INVALID_PARAMETER);
    CHECK(NT_SUCCESS(Map(&A, Image, &BaseA, 0, 0, MI_PROT_READONLY)));
    CHECK(NT_SUCCESS(Map(&B, Image, &BaseB, 0, 0, MI_PROT_READONLY)));
    MiSegmentDereference(Image);

    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, BaseA, &Info)));
    CHECK(Info.Type == MI_MEM_IMAGE && Info.Protect == MI_PROT_READONLY && Info.RegionSize == 0x1000);
    CHECK(Info.AllocationProtect == MI_PROT_EXECUTE_WRITECOPY);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, BaseA + 0x1000, &Info)));
    CHECK(Info.Protect == MI_PROT_EXECUTE_READ && Info.RegionSize == 0x4000);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, BaseA + 0x5000, &Info)));
    CHECK(Info.Protect == MI_PROT_WRITECOPY && Info.RegionSize == 0x4000);
    CHECK(NT_SUCCESS(MiQueryVirtualMemory(&A, BaseA + 0x9000, &Info)));
    CHECK(Info.Protect == MI_PROT_NOACCESS && Info.RegionSize == 0x1000);

    CHECK(NT_SUCCESS(MachineTouch(&World.Machine, 0, BaseA + 0x2000, MachineExecute, TRUE)));
    CHECK(MachineTouch(&World.Machine, 0, BaseA, MachineExecute, TRUE) == STATUS_ACCESS_VIOLATION);
    CHECK(UserWrite64(&World, 0, BaseA + 0x2000, 1) == STATUS_ACCESS_VIOLATION);
    CHECK(UserRead64(&World, 0, BaseA + 0x2010, &Status) == *(ULONG64 *)(File.Data + 0x1410));
    CHECK(UserRead64(&World, 0, BaseA + 0x3F8, &Status) == *(ULONG64 *)(File.Data + 0x3F8));
    CHECK(UserRead64(&World, 0, BaseA + 0x400, &Status) == 0 && NT_SUCCESS(Status));
    CHECK(UserRead64(&World, 0, BaseA + 0x49F8, &Status) == *(ULONG64 *)(File.Data + 0x400 + 0x39F8));
    CHECK(UserRead64(&World, 0, BaseA + 0x4A00, &Status) == 0 && NT_SUCCESS(Status));
    CHECK(UserRead64(&World, 1, BaseB + 0x6228, &Status) == *(ULONG64 *)(File.Data + 0x4E00 + 0x228));
    CHECK(UserRead64(&World, 1, BaseB + 0x6238, &Status) == 0 && NT_SUCCESS(Status));
    CHECK(UserRead64(&World, 0, BaseA + 0xA010, &Status) == *(ULONG64 *)(File.Data + 0x5210));
    UserRead64(&World, 0, BaseA + 0x9000, &Status);
    CHECK(Status == STATUS_ACCESS_VIOLATION);

    CHECK(UserRead64(&World, 0, BaseA + 0x7000, &Status) == 0 && NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, BaseA + 0x7000, 0xB55)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, BaseA + 0x5000, 0xDA7A)));
    CHECK(UserRead64(&World, 1, BaseB + 0x7000, &Status) == 0);
    CHECK(UserRead64(&World, 1, BaseB + 0x5000, &Status) == *(ULONG64 *)(File.Data + 0x3E00));
    CHECK(MI_ATOMIC_READ64(&A.CopyOnWriteFaults) == 2 && MI_ATOMIC_READ64(&A.CommittedPages) == 4);

    CHECK(NT_SUCCESS(MiProtectVirtualMemory(&A, &(ULONG64){BaseA + 0x1000}, &(ULONG64){0x1000},
                                            MI_PROT_EXECUTE_READWRITE, &Old)));
    CHECK(Old == MI_PROT_EXECUTE_READ);
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, BaseA + 0x1000, 0x9090909090909090ULL)));
    CHECK(NT_SUCCESS(MachineTouch(&World.Machine, 0, BaseA + 0x1000, MachineExecute, TRUE)));
    CHECK(UserRead64(&World, 1, BaseB + 0x1000, &Status) == *(ULONG64 *)(File.Data + 0x400));
    CHECK(NT_SUCCESS(MiProtectVirtualMemory(&A, &(ULONG64){BaseA + 0x1000}, &(ULONG64){0x1000},
                                            MI_PROT_EXECUTE_READ, &Old)));
    CHECK(Old == MI_PROT_EXECUTE_READWRITE);
    CHECK(UserWrite64(&World, 0, BaseA + 0x1000, 1) == STATUS_ACCESS_VIOLATION);
    CHECK(UserRead64(&World, 0, BaseA + 0x1000, &Status) == 0x9090909090909090ULL);

    CHECK(MiTrimAddressSpace(&A, 1000, TRUE) != 0);
    MiWriteModifiedPages(&World.System, 1000);
    CHECK(File.Writes == 0);
    CHECK(UserRead64(&World, 0, BaseA + 0x1000, &Status) == 0x9090909090909090ULL);
    CHECK(UserRead64(&World, 0, BaseA + 0x7000, &Status) == 0xB55);

    SpaceDestroy(&World, 0, &A);
    SpaceDestroy(&World, 1, &B);
    CHECK(IsListEmpty(&World.System.SegmentList));
    WorldExpectClean(&World, 1024);
    FileDestroy(&File);
    WorldDestroy(&World);
}
