/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     UDFS clears the verify bit of a device only by an atomic update
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/udfs/udfsp.h"
#include <hostatomic.h>
#include "drivers/filesystems/udfs/volume.c"
#include <hostrt.h>

#define SEQUENCE_SECTOR 32
#define SECTORS (UDF_ANCHOR_SECTOR + 1)

static DEVICE_OBJECT Device;

static UDFS_VCB Vcb;

static UCHAR Disc[SECTORS][UDF_SECTOR_SIZE];

PUDFS_VCB UdfsDeviceVcb(PDEVICE_OBJECT DeviceObject)
{
    return &Vcb;
}

NTSTATUS UdfsReadSectors(PDEVICE_OBJECT DeviceObject, ULONGLONG Offset, PVOID Buffer, ULONG Length, BOOLEAN OverrideVerify)
{
    HOST_CHECK(DeviceObject == &Device && OverrideVerify);
    HOST_CHECK(Offset <= sizeof(Disc) && Length <= sizeof(Disc) - Offset);
    RtlCopyMemory(Buffer, (PUCHAR)Disc + Offset, Length);
    return STATUS_SUCCESS;
}

static VOID Seal(ULONG Sector, USHORT Identifier, USHORT Length)
{
    PUDF_TAG Tag = (PUDF_TAG)Disc[Sector];
    ULONG Index;

    Tag->Identifier = Identifier;
    Tag->Version = 2;
    Tag->CrcLength = Length - sizeof(*Tag);
    Tag->Crc = UdfsCrc(Disc[Sector] + sizeof(*Tag), Tag->CrcLength);
    Tag->Location = Sector;
    for (Index = 0; Index < sizeof(*Tag); Index++)
    {
        if (Index != FIELD_OFFSET(UDF_TAG, Checksum))
            Tag->Checksum += Disc[Sector][Index];
    }
}

static VOID MakeDisc(VOID)
{
    PUDF_ANCHOR Anchor = (PUDF_ANCHOR)Disc[UDF_ANCHOR_SECTOR];

    Anchor->MainSequence.Location = SEQUENCE_SECTOR;
    Anchor->MainSequence.Length = 4 * UDF_SECTOR_SIZE;
    Seal(UDF_ANCHOR_SECTOR, UDF_TAG_AVDP, sizeof(*Anchor));
    Seal(SEQUENCE_SECTOR, UDF_TAG_PVD, sizeof(UDF_PRIMARY_VOLUME_DESCRIPTOR));
    Seal(SEQUENCE_SECTOR + 1, UDF_TAG_PD, sizeof(UDF_PARTITION_DESCRIPTOR));
    Seal(SEQUENCE_SECTOR + 2, UDF_TAG_LVD, FIELD_OFFSET(UDF_LOGICAL_VOLUME_DESCRIPTOR, PartitionMaps));
    Seal(SEQUENCE_SECTOR + 3, UDF_TAG_TD, 512);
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
    ULONG Index;

    MakeDisc();
    Vcb.SectorSize = UDF_SECTOR_SIZE;
    Vcb.Sectors = SECTORS;
    for (Index = 0; Index < 3; Index++)
        Vcb.DescriptorCrc = Vcb.DescriptorCrc * 31 + ((PUDF_TAG)Disc[SEQUENCE_SECTOR + Index])->Crc;

    IoSetNextIrpStackLocation(Irp);
    IoGetCurrentIrpStackLocation(Irp)->Parameters.VerifyVolume.Vpb = &Vpb;
    Vpb.RealDevice = &Device;
    Device.Flags = DO_DIRECT_IO | DO_VERIFY_VOLUME;
    HostAtomicWatch(&Device.Flags);
    HOST_CHECK(UdfsVerifyVolume(Irp) == STATUS_SUCCESS);
    Check("verifying a volume", DO_DIRECT_IO);
    return HOST_CHECK_DONE();
}
