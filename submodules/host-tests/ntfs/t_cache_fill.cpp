/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Reject stale metadata blocks read across a direct write
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "cachedisk.h"
#include <initializer_list>

static DEVICE_OBJECT D, Other;
static int FailAllocation;
static UCHAR Disk[5 * NTFS_CACHE_BLOCK_SIZE];
static int ChangeDuringRead, DirectWrites, OtherWrites, FailRead, Nested;

extern "C" PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Pool, SIZE_T Size, ULONG Tag)
{
    return FailAllocation && Tag == 'CftN' ? NULL : malloc(Size);
}

static int Reads, WatchWrite, CleanWrite, FailWriteBack, WriteBacks;

extern "C" VOID NTAPI ExReleaseFastMutex(PFAST_MUTEX Mutex)
{
    KIRQL OldIrql = (KIRQL)Mutex->OldIrql;
    if (WatchWrite && Mutex == &NtfsCacheMutex && NtfsCacheSlots[0].Owner && !NtfsCacheSlots[0].Dirty)
    {
        ASSERT(NtfsCacheSlots[0].Data != NULL);
        if (NtfsCacheSlots[0].Data[1] != Disk[1])
            CleanWrite = 1;
    }
    ExReleaseFastMutexUnsafe(Mutex);
    KeLowerIrql(OldIrql);
}

void* __cdecl operator new[](size_t Size, POOL_TYPE Pool, ULONG Tag) noexcept
{
    return new UCHAR[Size];
}

static NTSTATUS ReadBytes(PDEVICE_OBJECT D, ULONGLONG Offset, ULONG Length, PUCHAR Out)
{
    if (NtfsCacheMutex.Owner || Offset || (Length != NTFS_CACHE_BLOCK_SIZE && Length != 512))
        abort();
    ++Reads;
    if (FailRead && Length == NTFS_CACHE_BLOCK_SIZE)
        return STATUS_INSUFFICIENT_RESOURCES;
    memcpy(Out, Disk, Length);
    if (Nested)
    {
        UCHAR Value = 6;
        Nested = 0;
        HOST_CHECK(NtfsWriteVolumeContext(D, 512, 0, 1, &Value) == STATUS_SUCCESS);
    }
    if (ChangeDuringRead)
    {
        ++Disk[0];
        NtfsCacheUpdateRange(D, 0, 1, Disk);
        --ChangeDuringRead;
    }
    else if (OtherWrites)
    {
        NtfsCacheUpdateRange(&Other, 0, 1, Disk);
        NtfsCacheUpdateRange(D, NTFS_CACHE_SETS * NTFS_CACHE_BLOCK_SIZE, 1, Disk);
        NtfsCacheDiscardOwner(&Other);
        --OtherWrites;
    }
    return STATUS_SUCCESS;
}
static NTSTATUS WriteBytes(PDEVICE_OBJECT Owner, ULONGLONG Offset, ULONG Length, PUCHAR Data)
{
    ASSERT(!NtfsCacheMutex.Owner && Length <= sizeof(Disk) && Offset <= sizeof(Disk) - Length);
    if (Owner == &Other)
    {
        ASSERT(!Offset && Other.ReferenceCount == 4);
        ++WriteBacks;
        if (FailWriteBack)
            return STATUS_INSUFFICIENT_RESOURCES;
        ++Disk[0];
        NtfsCacheUpdateRange(&D, 0, 1, Disk);
        return STATUS_SUCCESS;
    }
    ++DirectWrites;
    memcpy(Disk + Offset, Data, Length);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI Transfer(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONGLONG Offset = Stack->Parameters.Write.ByteOffset.QuadPart;
    ULONG Length = Stack->Parameters.Write.Length;
    PUCHAR Buffer = (PUCHAR)Irp->UserBuffer;
    NTSTATUS Status = Stack->MajorFunction == IRP_MJ_READ ? ReadBytes(Device, Offset, Length, Buffer)
                                                         : WriteBytes(Device, Offset, Length, Buffer);
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = NT_SUCCESS(Status) ? Length : 0;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return Status;
}

int main()
{
    static DRIVER_OBJECT Driver;
    Driver.MajorFunction[IRP_MJ_READ] = Driver.MajorFunction[IRP_MJ_WRITE] = Transfer;
    D.DriverObject = Other.DriverObject = &Driver;
    NtfsCacheInitialize();

    static UCHAR Data[NTFS_CACHE_BLOCK_SIZE];
    UCHAR Bytes[2] = {0}, Write = 5;
    for (int Writing = 0; Writing <= 1; ++Writing)
    {
        NtfsCacheSlots[0] = {NTFS_CACHE_EMPTY, Data, NULL, 0, FALSE};
        NtfsCacheSlots[1].Tag = NTFS_CACHE_EMPTY;
        D.ReferenceCount = NtfsCacheDirtyCount = 0;
        Disk[0] = Writing ? 7 : 8;
        Disk[1] = 2;
        ChangeDuringRead = Writing ? 2 : 1;
        NTSTATUS Status = Writing ? NtfsWriteVolumeContext(&D, 512, 1, 1, &Write)
                                  : NtfsReadVolumeContext(&D, 512, 0, 1, Bytes);
        HOST_CHECK(Status == STATUS_SUCCESS && !ChangeDuringRead && !NtfsCacheMutex.Owner);
        HOST_CHECK(!DirectWrites && NtfsCacheDirtyCount == (ULONG)Writing);
        HOST_CHECK(Writing || (!NtfsCacheProbe(&D, 0) && !D.ReferenceCount));
        HOST_CHECK(NtfsReadVolumeContext(&D, 512, 0, 2, Bytes) == STATUS_SUCCESS);
        HOST_CHECK(Bytes[0] == 9 && Bytes[1] == (Writing ? 5 : 2));
        HOST_CHECK(NtfsCacheProbe(&D, 0) == &NtfsCacheSlots[0] && D.ReferenceCount == 1);
        HOST_CHECK(!NtfsCacheMutex.Owner && NtfsCacheSlots[0].Dirty == Writing && NtfsCacheDirtyCount == (ULONG)Writing);
    }
    NtfsCacheSlots[0] = {NTFS_CACHE_EMPTY, Data, NULL, 0, FALSE};
    D.ReferenceCount = NtfsCacheDirtyCount = 0;
    OtherWrites = 4;
    Disk[0] = 9;
    DirectWrites = 0;
    HOST_CHECK(NtfsWriteVolumeContext(&D, 512, 1, 1, &Write) == STATUS_SUCCESS);
    HOST_CHECK(OtherWrites == 3 && !NtfsCacheMutex.Owner && !DirectWrites);
    HOST_CHECK(Data[0] == 9 && Data[1] == Write && NtfsCacheDirtyCount == 1);
    OtherWrites = 0;
    for (int Attempt = 0; Attempt < 3; ++Attempt)
    {
        NtfsCacheSlots[0] = {NTFS_CACHE_EMPTY, Data, NULL, 0, FALSE};
        D.ReferenceCount = NtfsCacheDirtyCount = DirectWrites = 0;
        FailAllocation = Attempt == 0;
        FailRead = Attempt == 1;
        Nested = Attempt == 2;
        HOST_CHECK(NtfsWriteVolumeContext(&D, 512, 1, 1, &Write) == STATUS_SUCCESS);
        HOST_CHECK(!NtfsCacheMutex.Owner && DirectWrites == (Attempt != 2));
        HOST_CHECK(NtfsCacheDirtyCount == (ULONG)(Attempt == 2) && D.ReferenceCount == (Attempt == 2));
        HOST_CHECK(Attempt == 2 ? Data[0] == 6 && Data[1] == Write : Disk[1] == Write);
        NtfsCacheUpdateRange(&Other, 0, 1, Disk);
    }
    for (ULONG Sector : {512u, 4096u})
    {
        NtfsCacheSlots[0] = {NTFS_CACHE_EMPTY, Data, NULL, 0, FALSE};
        D.ReferenceCount = NtfsCacheDirtyCount = DirectWrites = Reads = 0;
        Disk[0] = 1;
        Disk[1] = 2;
        ChangeDuringRead = 5;
        HOST_CHECK(NtfsWriteVolumeContext(&D, Sector, 1, 1, &Write) == STATUS_RETRY);
        HOST_CHECK(Reads == 4 && ChangeDuringRead == 1 && !DirectWrites);
        HOST_CHECK(!NtfsCacheMutex.Owner && !NtfsCacheProbe(&D, 0) && !NtfsCacheDirtyCount && !D.ReferenceCount);
        HOST_CHECK_MSG(Disk[0] == 1 + Reads, "expected neighboring byte %d, got %d", 1 + Reads, Disk[0]);
        HOST_CHECK(Disk[1] == 2);

        NtfsCacheSlots[0] = {NTFS_CACHE_EMPTY, Data, NULL, 0, FALSE};
        D.ReferenceCount = NtfsCacheDirtyCount = DirectWrites = Reads = 0;
        Disk[1] = 2;
        ChangeDuringRead = 3;
        WatchWrite = 1;
        HOST_CHECK(NtfsWriteVolumeContext(&D, Sector, 1, 1, &Write) == STATUS_SUCCESS);
        WatchWrite = 0;
        HOST_CHECK(!CleanWrite);
        CleanWrite = 0;
        HOST_CHECK(Reads == 4 && !ChangeDuringRead && !DirectWrites);
        HOST_CHECK(NtfsReadVolumeContext(&D, Sector, 0, 2, Bytes) == STATUS_SUCCESS);
        HOST_CHECK(Bytes[0] == Disk[0] && Bytes[1] == Write);
        HOST_CHECK(!NtfsCacheMutex.Owner && NtfsCacheDirtyCount == 1 && D.ReferenceCount == 1);
        NtfsCacheUpdateRange(&Other, 0, 1, Disk);
    }
    /* An allocation failure takes the sector read/modify/write path. */
    NtfsCacheSlots[0] = {NTFS_CACHE_EMPTY, Data, NULL, 0, FALSE};
    D.ReferenceCount = NtfsCacheDirtyCount = DirectWrites = Reads = 0;
    Disk[0] = 1;
    Disk[1] = 2;
    ChangeDuringRead = FailAllocation = 1;
    HOST_CHECK(NtfsWriteVolumeContext(&D, 512, 1, 1, &Write) == STATUS_RETRY);
    HOST_CHECK(!NtfsCacheMutex.Owner && !DirectWrites && Reads == 1 && !D.ReferenceCount);
    HOST_CHECK(Disk[0] == 2 && Disk[1] == 2);
    FailAllocation = 0;

    /* A victim writeback drops the mutex after the read, before installation. */
    static UCHAR Second[NTFS_CACHE_BLOCK_SIZE];
    for (int Fail = 0; Fail <= 1; ++Fail)
    {
        NtfsCacheSlots[0] = {0, Data, &Other, 0, TRUE};
        NtfsCacheSlots[1] = {NTFS_CACHE_SETS, Second, &Other, 0, TRUE};
        Other.ReferenceCount = NtfsCacheDirtyCount = 2;
        D.ReferenceCount = DirectWrites = Reads = WriteBacks = 0;
        FailWriteBack = Fail;
        Disk[0] = 1;
        Disk[1] = 2;
        HOST_CHECK(NtfsWriteVolumeContext(&D, 512, 1, 1, &Write) == STATUS_SUCCESS);
        HOST_CHECK(!NtfsCacheMutex.Owner && WriteBacks == 1 && DirectWrites == Fail && Reads == 2);
        HOST_CHECK(NtfsCacheDirtyCount == 2 && Other.ReferenceCount == 1 + Fail && D.ReferenceCount == 1 - Fail);
        HOST_CHECK(Fail ? Disk[1] == Write && NtfsCacheSlots[0].Owner == &Other
                        : Data[0] == 2 && Data[1] == Write && NtfsCacheSlots[0].Owner == &D);
    }

    NtfsCacheSlots[0] = {NTFS_CACHE_EMPTY, Data, NULL, 0, FALSE};
    NtfsCacheSlots[1] = {NTFS_CACHE_EMPTY, Second, NULL, 0, FALSE};
    Other.ReferenceCount = D.ReferenceCount = NtfsCacheDirtyCount = DirectWrites = Reads = 0;
    UCHAR Full[NTFS_CACHE_BLOCK_SIZE] = {4, 7};
    WatchWrite = 1;
    HOST_CHECK(NtfsWriteVolumeContext(&D, 512, 0, sizeof(Full), Full) == STATUS_SUCCESS);
    HOST_CHECK(!NtfsCacheMutex.Owner && !Reads && !DirectWrites && !CleanWrite);
    HOST_CHECK(D.ReferenceCount == 1 && NtfsCacheDirtyCount == 1 && !memcmp(Data, Full, sizeof(Full)));
    return HOST_CHECK_DONE();
}
