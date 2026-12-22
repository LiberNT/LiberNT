/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A disk with a write cache of its own under the metadata cache of the NTFS library
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "sdk/lib/fslib/ntfslib_new/env/km/km.cpp"
#include <hostrt.h>

#define DISK_BLOCKS (NTFS_CACHE_SETS + 1)

struct TEST_DISK
{
    DEVICE_OBJECT Device;
    NTSTATUS WriteStatus, FlushStatus;
    ULONG Writes, BlocksWritten, Flushes;
    VOID (*OnWrite)(TEST_DISK *Disk);
    UCHAR Volatile[DISK_BLOCKS], Persistent[DISK_BLOCKS];
};

extern "C" {

static ULONG References;

LONG_PTR FASTCALL ObfReferenceObject(PVOID Object)
{
    ++References;
    return ++((PDEVICE_OBJECT)Object)->ReferenceCount;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    HOST_CHECK(((PDEVICE_OBJECT)Object)->ReferenceCount > 0);
    return --((PDEVICE_OBJECT)Object)->ReferenceCount;
}

PIRP NTAPI IoBuildAsynchronousFsdRequest(ULONG Major, PDEVICE_OBJECT Device, PVOID Buffer, ULONG Length,
                                         PLARGE_INTEGER Offset, PIO_STATUS_BLOCK Iosb)
{
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);

    Stack->MajorFunction = (UCHAR)Major;
    Irp->UserBuffer = Buffer;
    Irp->UserIosb = Iosb;
    Stack->Parameters.Write.Length = Length;
    Stack->Parameters.Write.ByteOffset = *Offset;
    return Irp;
}

}

static NTSTATUS NTAPI DiskDispatch(PDEVICE_OBJECT Device, PIRP Irp)
{
    TEST_DISK *Disk = CONTAINING_RECORD(Device, TEST_DISK, Device);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Length = Stack->Parameters.Write.Length, Index;
    ULONGLONG Block = Stack->Parameters.Write.ByteOffset.QuadPart / NTFS_CACHE_BLOCK_SIZE;
    PUCHAR Buffer = (PUCHAR)Irp->UserBuffer;
    NTSTATUS Status = STATUS_SUCCESS;

    HOST_CHECK_MSG(KeGetCurrentIrql() == PASSIVE_LEVEL, "disk I/O with the lock of the cache held");
    HOST_CHECK(Length % NTFS_CACHE_BLOCK_SIZE == 0 && Block + Length / NTFS_CACHE_BLOCK_SIZE <= DISK_BLOCKS);
    switch (Stack->MajorFunction)
    {
        case IRP_MJ_READ:
            for (Index = 0; Index < Length; Index++)
                Buffer[Index] = Disk->Volatile[Block + Index / NTFS_CACHE_BLOCK_SIZE];
            break;
        case IRP_MJ_WRITE:
            HOST_CHECK(Device->ReferenceCount > 0);
            Disk->Writes++;
            Disk->BlocksWritten += Length / NTFS_CACHE_BLOCK_SIZE;
            if (Disk->OnWrite)
                Disk->OnWrite(Disk);
            Status = Disk->WriteStatus;
            for (Index = 0; NT_SUCCESS(Status) && Index < Length; Index += NTFS_CACHE_BLOCK_SIZE)
                Disk->Volatile[Block + Index / NTFS_CACHE_BLOCK_SIZE] = Buffer[Index];
            break;
        case IRP_MJ_FLUSH_BUFFERS:
            HOST_CHECK(Length == 0);
            Disk->Flushes++;
            Status = Disk->FlushStatus;
            if (NT_SUCCESS(Status))
                RtlCopyMemory(Disk->Persistent, Disk->Volatile, sizeof(Disk->Persistent));
            break;
        default:
            HostFail("major function %u", Stack->MajorFunction);
    }
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = NT_SUCCESS(Status) ? Length : 0;
    IoCompleteRequest(Irp, IO_DISK_INCREMENT);
    return Status;
}

static VOID MountDisk(TEST_DISK *Disk)
{
    static DRIVER_OBJECT Driver;

    Driver.MajorFunction[IRP_MJ_READ] = Driver.MajorFunction[IRP_MJ_WRITE] =
        Driver.MajorFunction[IRP_MJ_FLUSH_BUFFERS] = DiskDispatch;
    Disk->Device.DriverObject = &Driver;
    HOST_CHECK(NtfsDiskPrepareMountKm(&Disk->Device, 512) == STATUS_SUCCESS);
}

static NTSTATUS WriteBlock(TEST_DISK *Disk, ULONGLONG Block, UCHAR Value)
{
    static UCHAR Data[NTFS_CACHE_BLOCK_SIZE];

    RtlFillMemory(Data, sizeof(Data), Value);
    return NtfsWriteVolumeContext(&Disk->Device, 512, Block * sizeof(Data), sizeof(Data), Data);
}

static UCHAR ReadBlock(TEST_DISK *Disk, ULONGLONG Block)
{
    static UCHAR Data[NTFS_CACHE_BLOCK_SIZE];

    HOST_CHECK(NtfsReadVolumeContext(&Disk->Device, 512, Block * sizeof(Data), sizeof(Data), Data) == STATUS_SUCCESS);
    HOST_CHECK(Data[0] == Data[sizeof(Data) - 1]);
    return Data[0];
}

static BOOLEAN IsCached(TEST_DISK *Disk, ULONGLONG Block)
{
    return NtfsCacheProbe(&Disk->Device, Block) != NULL;
}
