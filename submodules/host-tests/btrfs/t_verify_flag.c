/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Btrfs clears the verify bit of a device only by an atomic update
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/btrfs/btrfsp.h"
#include <hostatomic.h>
#include "drivers/filesystems/btrfs/volume.c"
#include <hostrt.h>

static DEVICE_OBJECT Device;

static BTRFS_VCB Vcb;

PBTRFS_VCB BtrfsDeviceVcb(PDEVICE_OBJECT DeviceObject)
{
    return &Vcb;
}

NTSTATUS BtrfsReadDevice(PDEVICE_OBJECT DeviceObject, ULONGLONG Offset, PVOID Buffer, ULONG Length, BOOLEAN OverrideVerify)
{
    HOST_CHECK(DeviceObject == &Device && OverrideVerify);
    HOST_CHECK(Offset == BTRFS_SUPERBLOCK_OFFSET && Length == sizeof(Vcb.Super));
    RtlCopyMemory(Buffer, &Vcb.Super, Length);
    return STATUS_SUCCESS;
}

static VOID Check(PCSTR Change, ULONG Expected)
{
    HOST_CHECK_MSG(Device.Flags == Expected, "%s left the device flags at 0x%X, not 0x%X", Change,
                   (unsigned)Device.Flags, (unsigned)Expected);
    HOST_CHECK_MSG(HostAtomicOnly(), "%s wrote the whole flags word, over the change of another component", Change);
    HostAtomicWatch(&Device.Flags);
}

int main(void)
{
    static VPB Vpb;
    PIRP Irp = HostAllocateIrp(1);
    ULONG Crc;

    Vcb.Super.Magic = BTRFS_MAGIC;
    Vcb.Super.ByteNr = BTRFS_SUPERBLOCK_OFFSET;
    Vcb.Super.ChecksumType = BTRFS_CSUM_TYPE_CRC32;
    Crc = ~BtrfsCrc32c(~0U, Vcb.Super.FsId, BTRFS_SUPERBLOCK_SIZE - BTRFS_CSUM_SIZE);
    RtlCopyMemory(Vcb.Super.Checksum, &Crc, sizeof(Crc));

    IoSetNextIrpStackLocation(Irp);
    IoGetCurrentIrpStackLocation(Irp)->Parameters.VerifyVolume.Vpb = &Vpb;
    Vpb.RealDevice = &Device;
    Device.Flags = DO_DIRECT_IO | DO_VERIFY_VOLUME;
    HostAtomicWatch(&Device.Flags);
    HOST_CHECK(BtrfsVerifyVolume(Irp) == STATUS_SUCCESS);
    Check("verifying a volume", DO_DIRECT_IO);
    return HOST_CHECK_DONE();
}
