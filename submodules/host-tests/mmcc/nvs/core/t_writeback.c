/*
 * PROJECT:     ReactOS host-native tests
 * FILE:        submodules/host-tests/mmcc/nvs/core/t_writeback.c
 * PURPOSE:     Memory writeback host-native regression tests
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "mmharness.h"

typedef struct _WRITEBACK_FILE
{
    TEST_FILE File;
    TEST_WORLD *World;
    ULONG Calls;
    ULONG64 Offset[64];
    ULONG Length[64];
    ULONG Pages[64];
    BOOLEAN Redirty;
    BOOLEAN Noncontiguous;
    PMI_SEGMENT Segment;
    ULONG64 ExtendOnWrite;
} WRITEBACK_FILE;

static
NTSTATUS
WriteFrames(PVOID Context, ULONG64 Offset, ULONG Length, const ULONG *Frames, ULONG PageCount)
{
    WRITEBACK_FILE *File = Context;
    ULONG Call = File->Calls++;
    ULONG i;

    CHECK(MiHostIrql == 0);
    CHECK(Call < RTL_NUMBER_OF(File->Offset));
    CHECK(PageCount > 0 && PageCount <= MI_MAX_FILE_FLUSH_PAGES);
    CHECK(Length > (PageCount - 1) * PAGE_SIZE && Length <= PageCount * PAGE_SIZE);
    CHECK(Offset + Length <= File->File.Size);
    if (File->ExtendOnWrite != 0)
    {
        BOOLEAN Unlocked = MI_MUTEX_TRY_ACQUIRE(&File->Segment->Lock);

        CHECK(Unlocked);
        if (Unlocked)
        {
            MI_MUTEX_RELEASE(&File->Segment->Lock);
            CHECK(NT_SUCCESS(MiSegmentExtend(File->Segment, File->ExtendOnWrite)));
        }
        File->ExtendOnWrite = 0;
    }
    File->Offset[Call] = Offset;
    File->Length[Call] = Length;
    File->Pages[Call] = PageCount;
    for (i = 0; i < PageCount; i++)
    {
        PMI_PFN Pfn = &File->World->PfnArray[Frames[i]];
        ULONG Bytes = Length - i * PAGE_SIZE;
        PVOID Mapping;

        CHECK(Pfn->ShareCount > 0);
        CHECK((Pfn->Flags & MI_PFN_FLAG_PROTOTYPE) != 0);
        CHECK((MiSoftValue(Pfn->OriginalPte) << MI_SECTOR_SHIFT) == Offset + i * PAGE_SIZE);
        if (i != 0 && Frames[i] != Frames[i - 1] + 1)
            File->Noncontiguous = TRUE;
        if (Bytes > PAGE_SIZE)
            Bytes = PAGE_SIZE;
        if (!File->File.FailWrites)
        {
            Mapping = MiArchMapFrame(Frames[i]);
            MachineCopyFromRam(&File->World->Machine, File->File.Data + Offset + i * PAGE_SIZE, Mapping, Bytes);
            MiArchUnmapFrame(Mapping);
        }
    }
    if (File->Redirty)
    {
        MiPfnSetModified(&File->World->System.Pfn, Frames[0]);
        File->Redirty = FALSE;
    }
    return File->File.FailWrites ? STATUS_UNEXPECTED_IO_ERROR : STATUS_SUCCESS;
}

static
void
WritebackSizeReentry(void)
{
    TEST_WORLD World;
    WRITEBACK_FILE File = { .World = &World, .ExtendOnWrite = PAGE_SIZE };
    MI_FILE_OPS Ops = { .Read = TestFileOps.Read, .WriteFrames = WriteFrames };
    ULONG i;

    WorldCreate(&World, 256, 1, 10000);
    FileCreate(&File.File, PAGE_SIZE);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, 512, MI_PROT_READWRITE,
                                     &Ops, &File, NULL, 0, &File.Segment)));
    CHECK(NT_SUCCESS(MiSegmentMarkDirty(File.Segment, 0, 512)));
    memset(File.File.Data, 0xCC, PAGE_SIZE);
    CHECK(NT_SUCCESS(MiSegmentFlush(File.Segment, 0, 512)));
    CHECK(File.Calls == 1 && File.Length[0] == 512 && File.Pages[0] == 1);
    CHECK(File.Segment->SizeInBytes == PAGE_SIZE && File.Segment->PageCount == 1);
    for (i = 0; i < PAGE_SIZE; i++)
        CHECK(File.File.Data[i] == (i < 512 ? (UCHAR)i : 0xCC));
    CHECK(MiSegmentDereferenceAndClose(File.Segment));
    WorldExpectClean(&World, 256);
    FileDestroy(&File.File);
    WorldDestroy(&World);
}

static NTSTATUS
WritebackAttempt(PVOID Context, ULONG64 Offset, ULONG Length, PVOID Buffer)
{
    WRITEBACK_FILE *File = Context;

    File->Calls++;
    CHECK(MiHostSuspendBlocks == 1);
    return TestFileOps.Write(&File->File, Offset, Length, Buffer);
}

static void
WritebackFailureProgress(void)
{
    TEST_WORLD World;
    WRITEBACK_FILE File = { .World = &World };
    MI_FILE_OPS Ops = { .Read = TestFileOps.Read, .Write = WritebackAttempt };
    ULONG i;

    WorldCreate(&World, 256, 1, 10000);
    FileCreate(&File.File, PAGE_SIZE);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, PAGE_SIZE, MI_PROT_READWRITE,
                                     &Ops, &File, NULL, 0, &File.Segment)));
    CHECK(NT_SUCCESS(MiSegmentMarkDirty(File.Segment, 0, PAGE_SIZE)));
    memset(File.File.Data, 0xCC, PAGE_SIZE);
    File.File.FailWrites = TRUE;
    for (i = 0; i < 2; i++)
    {
        CHECK(MiWriteModifiedPages(&World.System, 256) == 0);
        CHECK(File.Calls == i + 1);
        CHECK(File.Segment->PagesWritten == 0);
        CHECK(MiPfnListCount(&World.System.Pfn, MiPageModified) == 1);
        CHECK(WorldCheck(&World) == 0);
    }
    File.File.FailWrites = FALSE;
    CHECK(MiWriteModifiedPages(&World.System, 256) == 1);
    CHECK(File.Calls == 3 && File.Segment->PagesWritten == 1);
    CHECK(MiHostSuspendBlocks == 0);
    CHECK(MiWriteModifiedPages(&World.System, 256) == 0);
    CHECK(MiPfnListCount(&World.System.Pfn, MiPageModified) == 0);
    for (i = 0; i < PAGE_SIZE; i++)
        CHECK(File.File.Data[i] == (UCHAR)i);
    CHECK(MiSegmentDereferenceAndClose(File.Segment));
    WorldExpectClean(&World, 256);
    FileDestroy(&File.File);
    WorldDestroy(&World);
}

static void
WritebackPastUnwritablePages(void)
{
    TEST_WORLD World;
    WRITEBACK_FILE File = { .World = &World };
    MI_FILE_OPS Ops = { .Read = TestFileOps.Read, .Write = WritebackAttempt };
    PMI_SEGMENT Anonymous;
    PMI_PFN_DATABASE Db = &World.System.Pfn;
    ULONG Held[4 << MI_PFN_LIST_SHARD_SHIFT];
    ULONG Shard, Frame, i, HeldCount = 0, Kept = 0;
    BOOLEAN FileFirst = FALSE;

    WorldCreate(&World, RTL_NUMBER_OF(Held), 1, 100000);
    CHECK(World.System.PageFile == NULL);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentPageFileBacked, 64 * PAGE_SIZE, MI_PROT_READWRITE,
                                     NULL, NULL, NULL, 0, &Anonymous)));
    CHECK(NT_SUCCESS(MiSegmentMarkDirty(Anonymous, 0, 64 * PAGE_SIZE)));
    while ((Frame = MiPfnAllocatePage(Db, MI_ALLOCATE_NO_RECLAIM)) != MI_FRAME_INVALID)
        Held[HeldCount++] = Frame;
    for (i = 0; i < HeldCount; i++)
    {
        if ((Held[i] >> MI_PFN_LIST_SHARD_SHIFT) == 0)
            Held[Kept++] = Held[i];
        else
            MiPfnShareDecrement(Db, Held[i], TRUE);
    }
    FileCreate(&File.File, PAGE_SIZE);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, PAGE_SIZE, MI_PROT_READWRITE,
                                     &Ops, &File, NULL, 0, &File.Segment)));
    CHECK(NT_SUCCESS(MiSegmentMarkDirty(File.Segment, 0, PAGE_SIZE)));
    memset(File.File.Data, 0xCC, PAGE_SIZE);
    CHECK(MiPfnListCount(Db, MiPageModified) == 65);

    for (Shard = 0; Shard < RTL_NUMBER_OF(Db->Shard); Shard++)
    {
        if (Db->Shard[Shard].List[MiPageModified].Count == 0)
            continue;
        for (Frame = Db->Shard[Shard].List[MiPageModified].Head; Frame != MI_FRAME_INVALID; Frame = Db->Pfn[Frame].Flink)
        {
            if (MiSoftKind(Db->Pfn[Frame].OriginalPte) == MiSoftSubsection)
                FileFirst = TRUE;
        }
        break;
    }
    CHECK(!FileFirst);

    while (MiWriteModifiedPages(&World.System, 256) != 0)
        ;
    CHECK(File.Segment->PagesWritten == 1);
    CHECK(MiPfnListCount(Db, MiPageModified) == 64);
    for (i = 0; i < PAGE_SIZE; i++)
        CHECK(File.File.Data[i] == (UCHAR)i);
    while (Kept != 0)
        MiPfnShareDecrement(Db, Held[--Kept], TRUE);
    CHECK(WorldCheck(&World) == 0);
    CHECK(MiSegmentDereferenceAndClose(File.Segment));
    CHECK(MiSegmentDereferenceAndClose(Anonymous));
    WorldExpectClean(&World, RTL_NUMBER_OF(Held));
    FileDestroy(&File.File);
    WorldDestroy(&World);
}

typedef struct _WRITEBACK_REDIRTY
{
    TEST_FILE File;
    TEST_WORLD *World;
    PMI_ADDRESS_SPACE Space;
    ULONG64 Base;
    ULONG64 Value;
    volatile LONG Copied;
    volatile LONG Written;
} WRITEBACK_REDIRTY;

static NTSTATUS
WritebackWhileMapped(PVOID Context, ULONG64 Offset, ULONG Length, PVOID Buffer)
{
    WRITEBACK_REDIRTY *State = Context;
    NTSTATUS Status = TestFileOps.Write(&State->File, Offset, Length, Buffer);

    /* Keep the first I/O outstanding after its data has reached the file.
     * A real emulated CPU must be able to fault, write and trim this page. */
    if (MI_ATOMIC_READ32(&State->Copied) == 0)
    {
        MI_ATOMIC_ADD32(&State->Copied, 1);
        while (MI_ATOMIC_READ32(&State->Written) == 0)
            sched_yield();
    }
    return Status;
}

static void *
WritebackRedirtyWorker(PVOID Context)
{
    WRITEBACK_REDIRTY *State = Context;

    MiHostCpu = MachineCpu = 1;
    while (MI_ATOMIC_READ32(&State->Copied) == 0)
        sched_yield();
    CHECK(NT_SUCCESS(UserWrite64(State->World, 1, State->Base, State->Value)));
    CHECK(MiTrimAddressSpace(State->Space, 1, TRUE) == 1);
    MI_ATOMIC_ADD32(&State->Written, 1);
    return NULL;
}

static void
WritebackConcurrentRedirty(BOOLEAN ModifiedWriter)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    WRITEBACK_REDIRTY State = { .World = &World, .Space = &Space, .Value = 0xAABBCCDDEEFF0011ULL };
    MI_FILE_OPS Ops = { .Read = TestFileOps.Read, .Write = WritebackWhileMapped };
    PMI_SEGMENT Segment;
    ULONG64 Size = PAGE_SIZE;
    ULONG64 Initial = 0x1122334455667788ULL, Stored;
    NTSTATUS Status;
    pthread_t Worker;

    WorldCreate(&World, 256, 2, 10000);
    FileCreate(&State.File, PAGE_SIZE);
    CHECK(NT_SUCCESS(MiAddressSpaceCreate(&World.System, &Space)));
    WorldAttach(&World, 0, &Space);
    WorldAttach(&World, 1, &Space);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, PAGE_SIZE, MI_PROT_READWRITE,
                                     &Ops, &State, NULL, 0, &Segment)));
    CHECK(NT_SUCCESS(MiMapView(&Space, Segment, &State.Base, 0, &Size, MI_PROT_READWRITE, 0)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, State.Base, Initial)));
    CHECK(MiTrimAddressSpace(&Space, 1, TRUE) == 1);
    MI_ASSERT(pthread_create(&Worker, NULL, WritebackRedirtyWorker, &State) == 0);
    if (ModifiedWriter)
        CHECK(MiWriteModifiedPages(&World.System, 1) == 1);
    else
        CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, PAGE_SIZE)));
    MI_ASSERT(pthread_join(Worker, NULL) == 0);
    memcpy(&Stored, State.File.Data, sizeof(Stored));
    CHECK(Stored == Initial);
    CHECK(MiPfnListCount(&World.System.Pfn, MiPageModified) == 1);
    CHECK(MiWriteModifiedPages(&World.System, 1) == 1);
    CHECK(State.File.Writes == 2);
    memcpy(&Stored, State.File.Data, sizeof(Stored));
    CHECK(Stored == State.Value);
    CHECK(UserRead64(&World, 0, State.Base, &Status) == State.Value);
    CHECK(NT_SUCCESS(Status));
    CHECK(NT_SUCCESS(MiUnmapView(&Space, State.Base)));
    WorldAttach(&World, 0, NULL);
    WorldAttach(&World, 1, NULL);
    MiAddressSpaceDestroy(&Space);
    CHECK(MiSegmentDereferenceAndClose(Segment));
    WorldExpectClean(&World, 256);
    FileDestroy(&State.File);
    WorldDestroy(&World);
}

typedef struct _PAGEFILE_REDIRTY
{
    TEST_WORLD *World;
    PMI_ADDRESS_SPACE Space;
    ULONG64 Base;
    ULONG64 Value;
    volatile LONG Copied;
    volatile LONG Written;
} PAGEFILE_REDIRTY;

/* The first write's data is in the page file; a CPU faults the page back, writes and trims it before the write completes */
static void
PagefileWhileMapped(PVOID Context)
{
    PAGEFILE_REDIRTY *State = Context;

    CHECK(MiHostSuspendBlocks == 1);
    if (MI_ATOMIC_READ32(&State->Copied) != 0)
        return;
    MI_ATOMIC_ADD32(&State->Copied, 1);
    while (MI_ATOMIC_READ32(&State->Written) == 0)
        sched_yield();
}

static void *
PagefileRedirtyWorker(PVOID Context)
{
    PAGEFILE_REDIRTY *State = Context;

    MiHostCpu = MachineCpu = 1;
    while (MI_ATOMIC_READ32(&State->Copied) == 0)
        sched_yield();
    CHECK(NT_SUCCESS(UserWrite64(State->World, 1, State->Base, State->Value)));
    CHECK(MiTrimAddressSpace(State->Space, 1, TRUE) == 1);
    MI_ATOMIC_ADD32(&State->Written, 1);
    return NULL;
}

static void
PagefileConcurrentRedirty(void)
{
    TEST_WORLD World;
    MI_ADDRESS_SPACE Space;
    PAGEFILE_REDIRTY State = { .World = &World, .Space = &Space, .Value = 0xAABBCCDDEEFF0011ULL };
    ULONG64 Size = PAGE_SIZE, Initial = 0x1122334455667788ULL, Stored;
    ULONG Frame;
    MI_PTE Pte;
    NTSTATUS Status;
    pthread_t Worker;

    WorldCreate(&World, 256, 2, 10000);
    WorldAttachPageFile(&World, 64);
    CHECK(NT_SUCCESS(MiAddressSpaceCreate(&World.System, &Space)));
    WorldAttach(&World, 0, &Space);
    WorldAttach(&World, 1, &Space);
    CHECK(NT_SUCCESS(MiAllocateVirtualMemory(&Space, &State.Base, &Size, MI_MEM_RESERVE | MI_MEM_COMMIT,
                                             MI_PROT_READWRITE)));
    CHECK(NT_SUCCESS(UserWrite64(&World, 0, State.Base, Initial)));
    CHECK(MiTrimAddressSpace(&Space, 1, TRUE) == 1);
    World.Paging.AfterWrite = PagefileWhileMapped;
    World.Paging.AfterWriteContext = &State;
    MI_ASSERT(pthread_create(&Worker, NULL, PagefileRedirtyWorker, &State) == 0);
    CHECK(MiWriteModifiedPages(&World.System, 1) == 1);
    MI_ASSERT(pthread_join(Worker, NULL) == 0);
    World.Paging.AfterWrite = NULL;

    /* Written to while its first write was outstanding, the page is modified again, not clean */
    CHECK(MiPfnListCount(&World.System.Pfn, MiPageModified) == 1);
    CHECK(MiWriteModifiedPages(&World.System, 1) == 1);
    CHECK(World.Paging.WriteCalls == 2);
    Pte = MiArchPteRead(MiPtLookup(&Space, State.Base, NULL));
    CHECK(MiSoftKind(Pte) == MiSoftTransition);
    Frame = (ULONG)MiSoftValue(Pte);
    CHECK(MiSoftKind(World.System.Pfn.Pfn[Frame].OriginalPte) == MiSoftPageFile);
    memcpy(&Stored, World.Paging.Store + MiSoftValue(World.System.Pfn.Pfn[Frame].OriginalPte) * PAGE_SIZE,
           sizeof(Stored));
    CHECK(Stored == State.Value);
    CHECK(UserRead64(&World, 0, State.Base, &Status) == State.Value);
    CHECK(NT_SUCCESS(Status));

    Size = 0;
    CHECK(NT_SUCCESS(MiFreeVirtualMemory(&Space, &State.Base, &Size, MI_MEM_RELEASE)));
    WorldAttach(&World, 0, NULL);
    WorldAttach(&World, 1, NULL);
    MiAddressSpaceDestroy(&Space);
    CHECK(WorldCheck(&World) == 0);
    WorldExpectClean(&World, 256);
    WorldDestroy(&World);
}

typedef struct _PAGEFILE_PUBLICATION_TEST
{
    TEST_WORLD *World;
    volatile LONG Started;
    volatile LONG Stop;
} PAGEFILE_PUBLICATION_TEST;

static BOOLEAN
PagefilePublicationExpand(PMI_SYSTEM System, LONG64 Pages, LONG64 Limit, BOOLEAN Wait)
{
    UNREFERENCED_PARAMETER(System);
    UNREFERENCED_PARAMETER(Pages);
    UNREFERENCED_PARAMETER(Limit);
    UNREFERENCED_PARAMETER(Wait);
    return FALSE;
}

static void *
PagefilePublicationReader(void *Context)
{
    PAGEFILE_PUBLICATION_TEST *Test = Context;

    MiHostCpu = 1;
    __atomic_store_n(&Test->Started, 1, __ATOMIC_RELEASE);
    while (!__atomic_load_n(&Test->Stop, __ATOMIC_ACQUIRE))
    {
        MiWriteModifiedPages(&Test->World->System, 0);
        if (MiChargeSystemCommit(&Test->World->System, 1, FALSE))
            MI_ATOMIC_ADD64(&Test->World->System.CommittedPages, -1);
    }
    return NULL;
}

static void
PagefilePublication(void)
{
    TEST_WORLD World;
    PAGEFILE_PUBLICATION_TEST Test = {0};
    pthread_t Reader;

    WorldCreate(&World, 128, 2, 1000);
    Test.World = &World;
    MI_ASSERT(pthread_create(&Reader, NULL, PagefilePublicationReader, &Test) == 0);
    while (!__atomic_load_n(&Test.Started, __ATOMIC_ACQUIRE))
        sched_yield();
    WorldAttachPageFile(&World, 128);
    MI_ATOMIC_WRITE_POINTER(&World.System.ExpandCommit, PagefilePublicationExpand);
    __atomic_store_n(&Test.Stop, 1, __ATOMIC_RELEASE);
    MI_ASSERT(pthread_join(Reader, NULL) == 0);
    CHECK(World.System.PageFile == &World.Paging.PageFile);
    CHECK(MiWriteModifiedPages(&World.System, 0) == 0);
    WorldExpectClean(&World, 128);
    WorldDestroy(&World);
}

void
TestWriteback(void)
{
    TEST_WORLD World;
    WRITEBACK_FILE File = { .World = &World };
    MI_FILE_OPS Ops = { .Read = TestFileOps.Read, .Write = TestFileOps.Write, .WriteFrames = WriteFrames };
    PMI_SEGMENT Segment;
    ULONG Pages = MI_MAX_FILE_FLUSH_PAGES + 3;
    ULONG64 Size = (Pages - 1) * PAGE_SIZE + 317;
    ULONG64 i;
    ULONG Calls;

    PagefilePublication();
    PagefileConcurrentRedirty();
    WritebackSizeReentry();
    WritebackFailureProgress();
    WritebackPastUnwritablePages();
    WritebackConcurrentRedirty(FALSE);
    WritebackConcurrentRedirty(TRUE);
    WorldCreate(&World, 1024, 1, 100000);
    FileCreate(&File.File, Size);
    CHECK(NT_SUCCESS(MiSegmentCreate(&World.System, MiSegmentDataFile, Size, MI_PROT_READWRITE,
                                     &Ops, &File, NULL, 0, &Segment)));
    for (i = 0; i < Pages; i++)
        CHECK(NT_SUCCESS(MiSegmentMarkDirty(Segment, ((i * 2) % Pages) * PAGE_SIZE, 1)));
    memset(File.File.Data, 0xCC, Size);
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, Size)));
    CHECK(File.Calls == 2);
    CHECK(File.Offset[0] == 0 && File.Pages[0] == MI_MAX_FILE_FLUSH_PAGES);
    CHECK(File.Length[0] == MI_MAX_FILE_FLUSH_PAGES * PAGE_SIZE);
    CHECK(File.Offset[1] == MI_MAX_FILE_FLUSH_PAGES * PAGE_SIZE && File.Pages[1] == 3);
    CHECK(File.Length[1] == 2 * PAGE_SIZE + 317);
    CHECK(File.Noncontiguous);
    CHECK(Segment->PagesWritten == Pages);
    for (i = 0; i < Size; i++)
        CHECK(File.File.Data[i] == (UCHAR)((i >> PAGE_SHIFT) * 31 + i));
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, Size)));
    CHECK(File.Calls == 2);

    Calls = File.Calls;
    CHECK(NT_SUCCESS(MiSegmentMarkDirty(Segment, PAGE_SIZE, 1)));
    CHECK(NT_SUCCESS(MiSegmentMarkDirty(Segment, 3 * PAGE_SIZE, 1)));
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, PAGE_SIZE + 7, 3 * PAGE_SIZE - 14)));
    CHECK(File.Calls == Calls + 1);
    CHECK(File.Offset[Calls] == PAGE_SIZE && File.Length[Calls] == 3 * PAGE_SIZE);
    for (i = PAGE_SIZE; i < 4 * PAGE_SIZE; i++)
        CHECK(File.File.Data[i] == (UCHAR)((i >> PAGE_SHIFT) * 31 + i));

    Calls = File.Calls;
    CHECK(MiSegmentPurge(Segment, 2 * PAGE_SIZE, PAGE_SIZE));
    CHECK(NT_SUCCESS(MiSegmentMarkDirty(Segment, PAGE_SIZE, 1)));
    CHECK(NT_SUCCESS(MiSegmentMarkDirty(Segment, 3 * PAGE_SIZE, 1)));
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, PAGE_SIZE, 3 * PAGE_SIZE)));
    CHECK(File.Calls == Calls + 2);
    CHECK(File.Length[Calls] == PAGE_SIZE && File.Length[Calls + 1] == PAGE_SIZE);
    CHECK(!MiSegmentIsResident(Segment, 2 * PAGE_SIZE, PAGE_SIZE));

    Calls = File.Calls;
    CHECK(NT_SUCCESS(MiSegmentMarkDirty(Segment, 5 * PAGE_SIZE, 4 * PAGE_SIZE)));
    File.File.FailWrites = TRUE;
    CHECK(MiSegmentFlush(Segment, 5 * PAGE_SIZE, 4 * PAGE_SIZE) == STATUS_UNEXPECTED_IO_ERROR);
    CHECK(File.Calls == Calls + 1 && File.Pages[Calls] == 4);
    CHECK(WorldCheck(&World) == 0);
    File.File.FailWrites = FALSE;
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 5 * PAGE_SIZE, 4 * PAGE_SIZE)));
    CHECK(File.Calls == Calls + 2 && File.Pages[Calls + 1] == 4);
    CHECK(File.Offset[Calls + 1] == 5 * PAGE_SIZE);

    Calls = File.Calls;
    CHECK(NT_SUCCESS(MiSegmentMarkDirty(Segment, 0, 2 * PAGE_SIZE)));
    File.Redirty = TRUE;
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, 2 * PAGE_SIZE)));
    CHECK(File.Calls == Calls + 1 && File.Pages[Calls] == 2);
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 0, 2 * PAGE_SIZE)));
    CHECK(File.Calls == Calls + 2 && File.Pages[Calls + 1] == 1);
    CHECK(File.Offset[Calls + 1] == 0);

    Calls = File.Calls;
    File.Redirty = FALSE;
    CHECK(NT_SUCCESS(MiSegmentMarkDirty(Segment, 16 * PAGE_SIZE, 1)));
    CHECK(NT_SUCCESS(MiSegmentMarkDirty(Segment, (16 + MI_MAX_FILE_WRITE_PAGES - 1) * PAGE_SIZE, 1)));
    CHECK(NT_SUCCESS(MiSegmentMarkDirty(Segment, (16 + MI_MAX_FILE_WRITE_PAGES + 40) * PAGE_SIZE, 1)));
    CHECK(NT_SUCCESS(MiSegmentFlush(Segment, 16 * PAGE_SIZE, (MI_MAX_FILE_WRITE_PAGES + 41) * PAGE_SIZE)));
    CHECK(File.Calls == Calls + 2);
    CHECK(File.Offset[Calls] == 16 * PAGE_SIZE && File.Pages[Calls] == MI_MAX_FILE_WRITE_PAGES);
    CHECK(File.Offset[Calls + 1] == (16 + MI_MAX_FILE_WRITE_PAGES + 40) * PAGE_SIZE && File.Pages[Calls + 1] == 1);

    Calls = File.Calls;
    CHECK(NT_SUCCESS(MiSegmentMarkDirty(Segment, PAGE_SIZE, 2 * PAGE_SIZE)));
    Segment->FileOps.Write = NULL;
    CHECK(MiSegmentDereferenceAndClose(Segment));
    CHECK(File.Calls == Calls + 1 && File.Pages[Calls] == 2);
    WorldExpectClean(&World, 1024);
    FileDestroy(&File.File);
    WorldDestroy(&World);
}
