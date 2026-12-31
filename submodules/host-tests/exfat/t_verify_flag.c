/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     exFAT clears the verify bit of a device only by an atomic update
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/exfat/exfat.h"
#include <hostatomic.h>
#include "drivers/filesystems/exfat/fsctl.c"
#include <hostrt.h>

static DEVICE_OBJECT Device;
static EXFAT_GLOBAL_DATA Global;
PEXFAT_GLOBAL_DATA ExFatGlobalData = &Global;

NTSTATUS ExFatReadWriteDevice(PDEVICE_OBJECT DeviceObject, UCHAR MajorFunction, PVOID Buffer, ULONG Length,
                              PLARGE_INTEGER Offset, BOOLEAN OverrideVerify)
{
    PUCHAR BootSector = Buffer;

    RtlCopyMemory(&BootSector[EXFAT_NAME_OFFSET], "EXFAT   ", EXFAT_NAME_LENGTH);
    BootSector[EXFAT_BOOT_SIGNATURE_OFFSET] = 0x55;
    BootSector[EXFAT_BOOT_SIGNATURE_OFFSET + 1] = 0xAA;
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
    static DEVICE_OBJECT Volume;
    static EXFAT_VCB Vcb;

    Volume.DeviceExtension = &Vcb;
    Vcb.BytesPerSector = 512;
    Vcb.StorageDevice = &Device;
    Device.Flags = DO_DIRECT_IO | DO_VERIFY_VOLUME;
    HostAtomicWatch(&Device.Flags);
    HOST_CHECK(ExFatVerifyVolume(&Volume) == STATUS_SUCCESS);
    Check("verifying a volume", DO_DIRECT_IO);
    return HOST_CHECK_DONE();
}
