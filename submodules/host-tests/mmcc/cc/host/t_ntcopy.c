/*
 * PROJECT:     ReactOS host-native tests
 * FILE:        submodules/host-tests/mmcc/cc/host/t_ntcopy.c
 * PURPOSE:     NT cached copy host-native regression tests
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "ccharness.h"
#include <cc/api/ccnt.h>

static WORK_QUEUE_ITEM *PendingWork;
_Thread_local CC_HOST_PRCB CcHostPrcb;

VOID
ExQueueWorkItem(WORK_QUEUE_ITEM *Item, ULONG Queue)
{
    CC_ASSERT(Queue == CriticalWorkQueue && PendingWork == NULL);
    PendingWork = Item;
}

VOID
ObReferenceObject(PVOID Object)
{
    ((PFILE_OBJECT)Object)->References++;
}

VOID
ObDereferenceObject(PVOID Object)
{
    PFILE_OBJECT File = Object;
    CC_ASSERT(File->References > 0);
    File->References--;
}

typedef struct
{
    IO_STATUS_BLOCK IoStatus;
    ULONG Calls;
    ULONG Bytes;
    NTSTATUS ExpectedStatus;
    PFILE_OBJECT File;
} ASYNC_RESULT;

static BOOLEAN
ReadComplete(PVOID Context)
{
    ASYNC_RESULT *Result = Context;
    CHECK(Result->File->References == 2);
    CHECK(Result->IoStatus.Status == Result->ExpectedStatus);
    CHECK(Result->IoStatus.Information == Result->Bytes);
    Result->Calls++;
    return TRUE;
}

static NTSTATUS
FailPageRead(PVOID Context, ULONG64 Offset, ULONG Length, ULONG64 ValidDataLength)
{
    return STATUS_UNEXPECTED_IO_ERROR;
}

static void
RunQueuedRead(void)
{
    WORK_QUEUE_ITEM *Item = PendingWork;
    PendingWork = NULL;
    CHECK(Item != NULL);
    if (Item != NULL)
        Item->Routine(Item->Context);
}

static void
TestAsyncRead(PFILE_OBJECT File, TEST_FILE *Backing)
{
    UCHAR Buffer[32];
    ASYNC_RESULT Result = { .Bytes = sizeof(Buffer), .File = File };
    CC_ASYNC_READ_CONTEXT Context = { .CompletionRoutine = ReadComplete, .Context = &Result };
    LARGE_INTEGER Offset = { .QuadPart = 6 * PAGE_SIZE };
    PCC_NT_MAP Map = File->SectionObjectPointer->SharedCacheMap;

    CHECK(!CcAsyncCopyRead(File, &Offset, sizeof(Buffer), FALSE, Buffer, &Result.IoStatus, NULL, &Context));
    CHECK(Result.IoStatus.Status == STATUS_PENDING && Result.IoStatus.Information == 0);
    CHECK(!Result.Calls && File->References == 2);
    Offset.QuadPart = 0;
    RunQueuedRead();
    CHECK(Result.Calls == 1 && File->References == 1 && PendingWork == NULL);
    CHECK(memcmp(Buffer, Backing->Disk + 6 * PAGE_SIZE, sizeof(Buffer)) == 0);

    Offset.QuadPart = 6 * PAGE_SIZE;
    CHECK(CcAsyncCopyRead(File, &Offset, sizeof(Buffer), FALSE, Buffer, &Result.IoStatus, NULL, &Context));
    CHECK(Result.Calls == 1 && File->References == 1 && PendingWork == NULL);

    Offset.QuadPart = 7 * PAGE_SIZE;
    Result.Bytes = 0;
    Result.ExpectedStatus = STATUS_UNEXPECTED_IO_ERROR;
    Map->Map.Ops.MakeResident = FailPageRead;
    CHECK(!CcAsyncCopyRead(File, &Offset, sizeof(Buffer), FALSE, Buffer, &Result.IoStatus, NULL, &Context));
    CHECK(Result.IoStatus.Status == STATUS_PENDING && Result.Calls == 1);
    RunQueuedRead();
    CHECK(Result.Calls == 2 && File->References == 1 && PendingWork == NULL);
    Map->Map.Ops.MakeResident = Backing->Ops.MakeResident;
}

static NTSTATUS
NtCopyReadStatus(PFILE_OBJECT File, PLARGE_INTEGER Offset, ULONG Length, BOOLEAN Wait, PVOID Buffer,
                  PIO_STATUS_BLOCK IoStatus, PBOOLEAN Result)
{
    volatile NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        *Result = CcCopyRead(File, Offset, Length, Wait, Buffer, IoStatus);
    }
    _SEH2_EXCEPT(1)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

VOID
CcFlushCache(PSECTION_OBJECT_POINTERS Pointers, PLARGE_INTEGER Offset, ULONG Length, PIO_STATUS_BLOCK IoStatus)
{
    PCC_NT_MAP NtMap = Pointers->SharedCacheMap;
    NTSTATUS Status = CcDirtyFlush(&NtMap->Map, Offset ? (ULONG64)Offset->QuadPart : 0,
                                   Offset ? Length : (ULONG64)-1, ~0u, NULL);

    if (IoStatus != NULL)
    {
        IoStatus->Status = Status;
        IoStatus->Information = 0;
    }
}

static void
TestZeroDataBeyondValidLength(void)
{
    CC_NT_MAP Map = { 0 };
    TEST_FILE Backing;
    CC_CACHE Cache;
    SECTION_OBJECT_POINTERS Pointers = { .SharedCacheMap = &Map };
    FILE_OBJECT File = { .SectionObjectPointer = &Pointers, .References = 1 };
    const ULONG64 FileSize = 2 * CC_VIEW_SIZE;
    const ULONG64 Valid = 2 * PAGE_SIZE + 512;
    LARGE_INTEGER Start = { .QuadPart = PAGE_SIZE };
    LARGE_INTEGER End = { .QuadPart = CC_VIEW_SIZE + 4 * PAGE_SIZE };
    ULONG64 Expected = 0;
    ULONG64 i;

    CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 1024)));
    FileCreate(&Backing, FileSize);
    CcMapInitialize(&Map.Map, &Cache, &Backing.Ops, &Backing, FileSize, FileSize, Valid);
    Map.ReferenceCount = 1;

    CHECK(NT_SUCCESS(Backing.Ops.MakeResident(&Backing, 0, 8 * PAGE_SIZE, Valid)));
    CHECK(NT_SUCCESS(Backing.Ops.MakeResident(&Backing, CC_VIEW_SIZE, PAGE_SIZE, Valid)));
    Backing.Pages[Valid] = 0x51;
    Backing.Pages[5 * PAGE_SIZE + 7] = 0x52;
    Backing.Pages[CC_VIEW_SIZE + 9] = 0x53;
    Backing.Pages[PAGE_SIZE - 1] = 0x54;

    CHECK(CcZeroData(&File, &Start, &End, TRUE));

    CHECK(Backing.Pages[PAGE_SIZE - 1] == 0x54);
    CHECK(Backing.Pages[Valid] == 0x51);
    CHECK(Backing.Pages[5 * PAGE_SIZE + 7] == 0x52);
    CHECK(Backing.Pages[CC_VIEW_SIZE + 9] == 0x53);
    for (i = PAGE_SIZE; i < (ULONG64)End.QuadPart; i++)
    {
        if (i != Valid && i != 5 * PAGE_SIZE + 7 && i != CC_VIEW_SIZE + 9 && Backing.Pages[i] != 0)
            Expected++;
    }
    CHECK(Expected == 0);
    for (i = 1; i < CC_VIEW_PAGES + 4; i++)
        CHECK(Backing.Dirty[i] == 1);
    CHECK(Backing.Dirty[0] == 0 && Backing.Dirty[CC_VIEW_PAGES + 4] == 0);

    CHECK(NT_SUCCESS(CcDirtyFlush(&Map.Map, 0, FileSize, ~0u, NULL)));
    CHECK(Backing.Disk[Valid] == 0x51 && Backing.Disk[5 * PAGE_SIZE + 7] == 0x52);
    CHECK(Backing.Disk[CC_VIEW_SIZE + 9] == 0x53 && Backing.Disk[6 * PAGE_SIZE] == 0);

    CHECK(Map.ReferenceCount == 1);
    CHECK(CcMapUninitialize(&Map.Map));
    CcCacheUninitialize(&Cache);
    CHECK(Backing.MappedViews == 0 && Backing.Errors == 0);
    FileDestroy(&Backing);
}

void
TestNtCopy(void)
{
    CC_NT_MAP Map = { 0 };
    TEST_FILE Backing;
    CC_CACHE Cache;
    SECTION_OBJECT_POINTERS Pointers = { .SharedCacheMap = &Map };
    FILE_OBJECT File = { .SectionObjectPointer = &Pointers, .References = 1 };
    LARGE_INTEGER Offset = { .QuadPart = 0 };
    IO_STATUS_BLOCK IoStatus;
    UCHAR Buffer[10];
    BOOLEAN Result = 0xFF;
    LONG64 Writes;
    const ULONG64 FileSize = 2 * CC_VIEW_SIZE;

    TestZeroDataBeyondValidLength();

    CHECK(NT_SUCCESS(CcCacheInitialize(&Cache, CC_MIN_VIEWS, 1024)));
    FileCreate(&Backing, FileSize);
    CcMapInitialize(&Map.Map, &Cache, &Backing.Ops, &Backing, FileSize, FileSize, FileSize);
    Map.ReferenceCount = 1;

    CHECK(NtCopyReadStatus(&File, NULL, 0, FALSE, NULL, &IoStatus, &Result) == STATUS_ACCESS_VIOLATION);
    CHECK(Result == 0xFF && Map.ReferenceCount == 1 && Backing.DiskReads == 0);
    CHECK(NtCopyReadStatus(NULL, &Offset, 10, FALSE, Buffer, &IoStatus, &Result) == STATUS_ACCESS_VIOLATION);
    CHECK(Result == 0xFF && Map.ReferenceCount == 1 && Backing.DiskReads == 0);

    memset(&IoStatus, 0xAB, sizeof(IoStatus));
    CHECK(NtCopyReadStatus(&File, &Offset, 0, TRUE, NULL, &IoStatus, &Result) == STATUS_INVALID_USER_BUFFER);
    CHECK(Result == 0xFF && (ULONG)IoStatus.Status == 0xABABABAB);
    CHECK(NtCopyReadStatus(&File, &Offset, 10, TRUE, NULL, &IoStatus, &Result) == STATUS_INVALID_USER_BUFFER);
    CHECK(Result == 0xFF && (ULONG)IoStatus.Status == 0xABABABAB);
    CHECK(IoStatus.Information == (ULONG_PTR)0xABABABABABABABABULL);
    CHECK(Map.ReferenceCount == 1 && Backing.DiskReads == 0);

    CHECK(NtCopyReadStatus(&File, &Offset, 0, TRUE, Buffer, &IoStatus, &Result) == STATUS_SUCCESS);
    CHECK(Result && IoStatus.Status == STATUS_SUCCESS && IoStatus.Information == 0);
    CHECK(Map.ReferenceCount == 1 && Backing.DiskReads == 0);

    CcHostPrcb = (CC_HOST_PRCB){ 0 };
    CcFastReadWait = CcFastReadNoWait = 0;
    memset(&IoStatus, 0xAB, sizeof(IoStatus));
    CHECK(NtCopyReadStatus(&File, &Offset, 10, FALSE, Buffer, &IoStatus, &Result) == STATUS_SUCCESS);
    CHECK(!Result && (ULONG)IoStatus.Status == 0xABABABAB);
    CHECK(IoStatus.Information == (ULONG_PTR)0xABABABABABABABABULL);
    CHECK(Backing.PrefetchCalls == 0 && Backing.DiskReads == 0 && Backing.Resident[0] == 0);
    CHECK(Map.ReferenceCount == 1);
    CHECK(CcHostPrcb.CcCopyReadNoWait == 1 && CcHostPrcb.CcCopyReadNoWaitMiss == 1);
    CHECK(CcHostPrcb.CcCopyReadWait == 0 && CcFastReadNoWait == 0);

    Offset.QuadPart = PAGE_SIZE * 2;
    CHECK(NtCopyReadStatus(&File, &Offset, 10, TRUE, Buffer, &IoStatus, &Result) == STATUS_SUCCESS);
    CHECK(Result && IoStatus.Status == STATUS_SUCCESS && IoStatus.Information == 10);
    CHECK(Map.ReferenceCount == 1);
    CHECK(CcHostPrcb.CcCopyReadWait == 1 && CcFastReadWait == 0);
    CHECK(NtCopyReadStatus(&File, &Offset, 10, FALSE, Buffer, &IoStatus, &Result) == STATUS_SUCCESS);
    CHECK(Result && IoStatus.Status == STATUS_SUCCESS && IoStatus.Information == 10);
    CHECK(memcmp(Buffer, Backing.Disk + Offset.QuadPart, 10) == 0 && Map.ReferenceCount == 1);
    CHECK(CcHostPrcb.CcCopyReadNoWait == 2 && CcHostPrcb.CcCopyReadNoWaitMiss == 1);
    CHECK(CcHostPrcb.CcCopyReadWait == 1 && CcFastReadNoWait == 0 && CcFastReadWait == 0);
    Result = 0xFF;
    CHECK(NtCopyReadStatus(&File, &Offset, 10, TRUE, Buffer, NULL, &Result) == STATUS_ACCESS_VIOLATION);
    CHECK(Result == 0xFF && Map.ReferenceCount == 1);

    Offset.QuadPart = PAGE_SIZE * 3;
    memset(Buffer, 0xA5, sizeof(Buffer));
    CHECK(!CcCopyWrite(&File, &Offset, sizeof(Buffer), FALSE, Buffer));
    CHECK(Backing.PrefetchCalls == 0 && Backing.Resident[3] == 0 && Backing.Dirty[3] == 0);
    CHECK(CcCopyWrite(&File, &Offset, sizeof(Buffer), TRUE, Buffer));
    memset(Buffer, 0xF5, sizeof(Buffer));
    CHECK(CcCopyWrite(&File, &Offset, sizeof(Buffer), FALSE, Buffer));
    CHECK(Backing.PrefetchCalls == 0 && Backing.Dirty[3] == 1);
    CHECK(memcmp(Backing.Pages + Offset.QuadPart, Buffer, sizeof(Buffer)) == 0);

    Offset.QuadPart = PAGE_SIZE * 4;
    CHECK(CcCopyWrite(&File, &Offset, 0, FALSE, NULL));
    CHECK(Backing.PrefetchCalls == 0 && Backing.Resident[4] == 0);
    CHECK(Map.ReferenceCount == 1 && Map.Map.ValidDataLength == FileSize);
    CHECK(NT_SUCCESS(CcDirtyFlush(&Map.Map, 0, FileSize, ~0u, NULL)));

    File.Flags = FO_WRITE_THROUGH;
    Offset.QuadPart = PAGE_SIZE * 5;
    memset(Buffer, 0x5A, sizeof(Buffer));
    Writes = Backing.DiskWrites;
    CHECK(!CcCopyWrite(&File, &Offset, sizeof(Buffer), FALSE, Buffer));
    CHECK(Backing.PrefetchCalls == 0 && Backing.Dirty[5] == 0 && Backing.DiskWrites == Writes);
    CHECK(CcCopyWrite(&File, &Offset, sizeof(Buffer), TRUE, Buffer));
    CHECK(Backing.DiskWrites == Writes + 1 && Backing.Dirty[5] == 0);
    CHECK(memcmp(Backing.Disk + Offset.QuadPart, Buffer, sizeof(Buffer)) == 0);
    CHECK(CcCopyWrite(&File, &Offset, 0, FALSE, NULL));
    CHECK(Backing.DiskWrites == Writes + 1 && Map.ReferenceCount == 1);
    File.Flags = 0;

    TestAsyncRead(&File, &Backing);
    CHECK(CcMapUninitialize(&Map.Map));
    CcCacheUninitialize(&Cache);
    CHECK(Backing.MappedViews == 0 && Backing.Errors == 0);
    FileDestroy(&Backing);
}
