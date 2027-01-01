/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     ext4 clears the verify bit of a device only by an atomic update and rejects a different volume UUID
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ext4/ext4p.h"
#include <hostatomic.h>
#include "drivers/filesystems/ext4/volume.c"
#include <hostrt.h>

static DEVICE_OBJECT Device;
static EXT4_VCB Vcb;
static USHORT DiskMagic = EXT4_SUPERBLOCK_MAGIC_VALUE;
static const UCHAR MountedUuid[16] = { 0x10, 0x21, 0x32, 0x43, 0x54, 0x65, 0x76, 0x87,
                                       0x98, 0xA9, 0xBA, 0xCB, 0xDC, 0xED, 0xFE, 0x0F };
static const UCHAR OtherUuid[16] = { 0xFF, 0xEE, 0xDD, 0xCC, 0xBB, 0xAA, 0x99, 0x88,
                                     0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11, 0x00 };
static UCHAR DiskUuid[16];

int E4StatFs(E4_VOLUME *Volume, E4_STATFS *Stat)
{
    HOST_CHECK(Volume == &Vcb.Core);
    RtlZeroMemory(Stat, sizeof(*Stat));
    RtlCopyMemory(Stat->Uuid, MountedUuid, sizeof(Stat->Uuid));
    return 0;
}

PEXT4_VCB Ext4DeviceVcb(PDEVICE_OBJECT DeviceObject)
{
    return &Vcb;
}

NTSTATUS Ext4ReadDevice(PDEVICE_OBJECT DeviceObject, ULONGLONG Offset, PVOID Buffer, ULONG Length, BOOLEAN OverrideVerify)
{
    HOST_CHECK(DeviceObject == &Device && Offset == 0 && Length >= 2048 && OverrideVerify);
    RtlZeroMemory(Buffer, Length);
    *(PUSHORT)((PUCHAR)Buffer + 1024 + 0x38) = DiskMagic;
    RtlCopyMemory((PUCHAR)Buffer + 1024 + 0x68, DiskUuid, sizeof(DiskUuid));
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
    IoSetNextIrpStackLocation(Irp);
    IoGetCurrentIrpStackLocation(Irp)->Parameters.VerifyVolume.Vpb = &Vpb;
    Vpb.RealDevice = &Device;
    Vcb.DeviceSectorSize = 512;

    Ext4SetVolumeLabel(&Vcb, &Vpb);
    HOST_CHECK(RtlCompareMemory(Vcb.Uuid, MountedUuid, sizeof(Vcb.Uuid)) == sizeof(Vcb.Uuid));
    RtlCopyMemory(DiskUuid, MountedUuid, sizeof(DiskUuid));

    Device.Flags = DO_DIRECT_IO | DO_VERIFY_VOLUME;
    HostAtomicWatch(&Device.Flags);
    HostPoolFailAfter = 0;
    HOST_CHECK(Ext4VerifyVolume(Irp) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(!Vcb.Dismounted);
    HOST_CHECK(Device.Flags == (DO_DIRECT_IO | DO_VERIFY_VOLUME));

    HostAtomicWatch(&Device.Flags);
    HOST_CHECK(Ext4VerifyVolume(Irp) == STATUS_SUCCESS);
    HOST_CHECK(!Vcb.Dismounted);
    Check("verifying the same volume", DO_DIRECT_IO);

    DiskUuid[15] ^= 0x01;
    Device.Flags = DO_DIRECT_IO | DO_VERIFY_VOLUME;
    HostAtomicWatch(&Device.Flags);
    HOST_CHECK(Ext4VerifyVolume(Irp) == STATUS_WRONG_VOLUME);
    HOST_CHECK(Vcb.Dismounted);
    HOST_CHECK(Device.Flags == (DO_DIRECT_IO | DO_VERIFY_VOLUME));

    Vcb.Dismounted = FALSE;
    RtlCopyMemory(DiskUuid, OtherUuid, sizeof(DiskUuid));
    Device.Flags = DO_DIRECT_IO | DO_VERIFY_VOLUME;
    HostAtomicWatch(&Device.Flags);
    HOST_CHECK(Ext4VerifyVolume(Irp) == STATUS_WRONG_VOLUME);
    HOST_CHECK(Vcb.Dismounted);
    HOST_CHECK(Device.Flags == (DO_DIRECT_IO | DO_VERIFY_VOLUME));

    Vcb.Dismounted = FALSE;
    DiskMagic = 0x1234;
    HOST_CHECK(Ext4VerifyVolume(Irp) == STATUS_WRONG_VOLUME);
    HOST_CHECK(Vcb.Dismounted);
    return HOST_CHECK_DONE();
}
