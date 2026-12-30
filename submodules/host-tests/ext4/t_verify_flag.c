/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     ext4 clears the verify bit of a device only by an atomic update
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/ext4/ext4p.h"
#include <hostatomic.h>
#include <hostrt.h>

static DEVICE_OBJECT Device;

static EXT4_VCB Vcb;

PEXT4_VCB Ext4DeviceVcb(PDEVICE_OBJECT DeviceObject)
{
    return &Vcb;
}

static NTSTATUS Ext4ProbeSuperblock(PDEVICE_OBJECT DeviceObject, ULONG SectorSize)
{
    return STATUS_SUCCESS;
}

#include "ext4_verify_code.h"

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
    Device.Flags = DO_DIRECT_IO | DO_VERIFY_VOLUME;
    HostAtomicWatch(&Device.Flags);
    HOST_CHECK(Ext4VerifyVolume(Irp) == STATUS_SUCCESS);
    Check("verifying a volume", DO_DIRECT_IO);
    return HOST_CHECK_DONE();
}
