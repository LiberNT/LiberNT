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

void* __cdecl operator new[](size_t Size, POOL_TYPE Pool, ULONG Tag) noexcept
{
    return new UCHAR[Size];
}

static NTSTATUS ReadBytes(PDEVICE_OBJECT D, ULONGLONG Offset, ULONG Length, PUCHAR Out)
{
    if (NtfsCacheMutex.Owner || Offset || (Length != NTFS_CACHE_BLOCK_SIZE && Length != 512))
        abort();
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
        Disk[0] = (UCHAR)(10 - ChangeDuringRead);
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
        Disk[0] = 1;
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
    return HOST_CHECK_DONE();
}
