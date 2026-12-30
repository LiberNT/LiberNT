/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise NTFS range writeback with a recording disk
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "cachedisk.h"

static TEST_DISK A, B;
static bool FailLarge, FailAll;
static ULONG Redirty = MAXULONG;

extern "C" PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE Pool, SIZE_T Size, ULONG Tag)
{
    if (Tag == 'CftN' && (FailAll || (FailLarge && Size > NTFS_CACHE_BLOCK_SIZE)))
        return NULL;
    return malloc(Size);
}

static NTSTATUS NTAPI RecordWrite(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Length = Stack->Parameters.Write.Length;
    ULONGLONG Block = Stack->Parameters.Write.ByteOffset.QuadPart / NTFS_CACHE_BLOCK_SIZE;

    HOST_CHECK(Device == &A.Device && !NtfsCacheMutex.Owner);
    HOST_CHECK(Length && Length <= NTFS_CACHE_WRITEBACK_RUN * NTFS_CACHE_BLOCK_SIZE);
    for (ULONG i = 0; i < Length; i += NTFS_CACHE_BLOCK_SIZE, ++Block)
    {
        auto Slot = NtfsCacheProbe(Device, Block);
        HOST_CHECK(Slot && Slot->Dirty && !memcmp(Slot->Data, (PUCHAR)Irp->UserBuffer + i, NTFS_CACHE_BLOCK_SIZE));
        if (Redirty == Block)
        {
            HOST_CHECK(WriteBlock(&A, Block, Slot->Data[0] + 1) == STATUS_SUCCESS);
            Redirty = MAXULONG;
        }
    }
    return DiskDispatch(Device, Irp);
}

static void Prepare(ULONG Count, TEST_DISK *Second = &A)
{
    A.Device.DriverObject->MajorFunction[IRP_MJ_WRITE] = DiskDispatch;
    HOST_CHECK(NtfsDiskFlushKm() == STATUS_SUCCESS);
    A.Device.DriverObject->MajorFunction[IRP_MJ_WRITE] = RecordWrite;
    NtfsDiskReleaseKm(&A.Device);
    NtfsDiskReleaseKm(&B.Device);
    HOST_CHECK(!A.Device.ReferenceCount && !B.Device.ReferenceCount);
    for (ULONG i = 0; i < Count; ++i)
        HOST_CHECK(WriteBlock(i == 1 ? Second : &A, i, (UCHAR)i) == STATUS_SUCCESS);
    A.Writes = A.BlocksWritten = 0;
}

int main()
{
    const ULONG Block = NTFS_CACHE_BLOCK_SIZE;
    const ULONG Large = (NTFS_CACHE_SLOTS + 1) * Block;
    MountDisk(&A);
    MountDisk(&B);
    Prepare(128);
    HOST_CHECK(NT_SUCCESS(NtfsCacheFlushRange(&A.Device, 0, 128 * Block)));
    printf("contiguous calls=%u bytes=%u\n", A.Writes, A.BlocksWritten * Block);
    HOST_CHECK(A.Writes == 8 && A.BlocksWritten == 128 && !NtfsCacheDirtyCount);

    Prepare(128);
    A.WriteStatus = STATUS_DISK_FULL;
    HOST_CHECK(!NT_SUCCESS(NtfsCacheFlushRange(&A.Device, 0, Large)));
    printf("failed calls=%u bytes=%u\n", A.Writes, A.BlocksWritten * Block);
    HOST_CHECK(A.Writes == 1 && A.BlocksWritten == 16 && NtfsCacheDirtyCount == 128);
    A.WriteStatus = STATUS_SUCCESS;
    A.Writes = A.BlocksWritten = 0;
    HOST_CHECK(NT_SUCCESS(NtfsCacheFlushRange(&A.Device, 0, Large)));
    HOST_CHECK(A.Writes == 8 && A.BlocksWritten == 128 && !NtfsCacheDirtyCount);

    Prepare(4);
    Redirty = 1;
    HOST_CHECK(NT_SUCCESS(NtfsCacheFlushRange(&A.Device, Block + 1, Block)));
    HOST_CHECK(A.Writes == 1 && A.BlocksWritten == 2 && NtfsCacheDirtyCount == 3);
    HOST_CHECK(NtfsCacheProbe(&A.Device, 1)->Dirty && NtfsCacheProbe(&A.Device, 1)->Data[0] == 2);
    HOST_CHECK(!NtfsCacheProbe(&A.Device, 2)->Dirty && NtfsCacheProbe(&A.Device, 3)->Dirty);

    Prepare(4, &B);
    HOST_CHECK(NT_SUCCESS(NtfsCacheFlushRange(&A.Device, 0, 4 * Block)));
    HOST_CHECK(A.Writes == 2 && A.BlocksWritten == 3 && NtfsCacheProbe(&B.Device, 1)->Dirty);
    Prepare(4);
    HOST_CHECK(NT_SUCCESS(NtfsCacheWriteBackOne(&A.Device, 2)));
    A.Writes = A.BlocksWritten = 0;
    HOST_CHECK(NT_SUCCESS(NtfsCacheFlushRange(&A.Device, 0, 4 * Block)));
    HOST_CHECK(A.Writes == 2 && A.BlocksWritten == 3 && !NtfsCacheDirtyCount);

    Prepare(2);
    Redirty = 1;
    HOST_CHECK(NT_SUCCESS(NtfsCacheFlushRange(&A.Device, 0, 2 * Block)));
    HOST_CHECK(!NtfsCacheProbe(&A.Device, 0)->Dirty && NtfsCacheProbe(&A.Device, 1)->Dirty);
    HOST_CHECK(NtfsCacheDirtyCount == 1 && NtfsCacheProbe(&A.Device, 1)->Data[0] == 2);
    HOST_CHECK(NT_SUCCESS(NtfsCacheFlushRange(&A.Device, Block, Block)) && !NtfsCacheDirtyCount);

    Prepare(4);
    FailAll = true;
    HOST_CHECK(NtfsCacheFlushRange(&A.Device, 0, 4 * Block) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(!A.Writes && NtfsCacheDirtyCount == 4 && A.Device.ReferenceCount == 4 && !NtfsCacheMutex.Owner);
    FailAll = false;
    FailLarge = true;
    HOST_CHECK(NT_SUCCESS(NtfsCacheFlushRange(&A.Device, 0, 4 * Block)));
    HOST_CHECK(A.Writes == 4 && !NtfsCacheDirtyCount);
    HOST_CHECK(!NtfsCacheMutex.Owner && A.Device.ReferenceCount == 4 && !B.Device.ReferenceCount);
    NtfsDiskReleaseKm(&A.Device);
    HOST_CHECK(!A.Device.ReferenceCount);
    return HOST_CHECK_DONE();
}
