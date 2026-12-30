/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     A request to an empty SD slot sets the verify bit of the device only by an atomic update
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/class/sffdisk/sffdisk.h"
#include <hostatomic.h>
#include "drivers/storage/class/sffdisk/readwrite.c"
#include <hostrt.h>

static DEVICE_OBJECT Device;

static VOID Check(PCSTR Change, ULONG Expected)
{
    HOST_CHECK_MSG(Device.Flags == Expected, "%s left the device flags at 0x%X, not 0x%X", Change,
                   (unsigned)Device.Flags, (unsigned)Expected);
    HOST_CHECK_MSG(HostAtomicOnly(), "%s wrote the whole flags word, over the change of another component", Change);
    HostAtomicWatch(&Device.Flags);
}

int main(void)
{
    static SFFDISK_DEVICE_EXTENSION Extension;
    PIRP Irp = HostAllocateIrp(1);

    IoInitializeRemoveLock(&Extension.RemoveLock, 'tseT', 0, 0);
    Extension.Present = TRUE;
    Device.DeviceExtension = &Extension;
    Device.Flags = DO_DIRECT_IO;
    HostAtomicWatch(&Device.Flags);
    IoSetNextIrpStackLocation(Irp);
    IoGetCurrentIrpStackLocation(Irp)->MajorFunction = IRP_MJ_READ;
    HOST_CHECK(SffdiskReadWrite(&Device, Irp) == STATUS_NO_MEDIA_IN_DEVICE);
    Check("reading from an empty slot", DO_DIRECT_IO | DO_VERIFY_VOLUME);
    return HOST_CHECK_DONE();
}
