/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     A disk changes the verify bit of its device only by atomic updates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <hostatomic.h>
#include "drivers/storage/class/disk/disk.c"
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
    static IRP Irp;

    Irp.RequestorMode = KernelMode;
    Device.Flags = DO_DIRECT_IO;
    HostAtomicWatch(&Device.Flags);
    HOST_CHECK(DiskIoctlSetVerify(&Device, &Irp) == STATUS_SUCCESS);
    Check("asking for a verify", DO_DIRECT_IO | DO_VERIFY_VOLUME);
    HOST_CHECK(DiskIoctlClearVerify(&Device, &Irp) == STATUS_SUCCESS);
    Check("ending a verify", DO_DIRECT_IO);
    return HOST_CHECK_DONE();
}
