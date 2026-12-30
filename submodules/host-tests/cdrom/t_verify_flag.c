/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Unlocking a CD-ROM drive sets the verify bit of its device only by an atomic update
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <wdf.h>
#include "drivers/storage/class/cdrom/cdrom.h"
#include <hostatomic.h>
#include <hostrt.h>

static DEVICE_OBJECT Device;

void StorDebugPrint(int DebugPrintLevel, DEBUG_FLAGS DebugPrintFlags, PCCHAR DebugMessage, ...)
{
}

VOID DeviceSendNotification(PCDROM_DEVICE_EXTENSION DeviceExtension, const GUID *Guid, ULONG ExtraDataSize,
                            PVOID ExtraData)
{
}

#include "cdrom_unlock_code.h"

static VOID Check(PCSTR Change, ULONG Expected)
{
    HOST_CHECK_MSG(Device.Flags == Expected, "%s left the device flags at 0x%X, not 0x%X", Change,
                   (unsigned)Device.Flags, (unsigned)Expected);
    HOST_CHECK_MSG(HostAtomicOnly(), "%s wrote the whole flags word, over the change of another component", Change);
    HostAtomicWatch(&Device.Flags);
}

int main(void)
{
    static CDROM_DEVICE_EXTENSION Extension;
    static VPB Vpb;
    WDFFILEOBJECT Owner = (WDFFILEOBJECT)&Vpb;

    Vpb.Flags = VPB_MOUNTED;
    Device.Vpb = &Vpb;
    Device.Flags = DO_DIRECT_IO;
    Extension.DeviceObject = &Device;
    Extension.DeviceAdditionalData.ExclusiveOwner = Owner;
    HostAtomicWatch(&Device.Flags);
    HOST_CHECK(DeviceUnlockExclusive(&Extension, Owner, TRUE) == STATUS_SUCCESS);
    Check("unlocking a drive", DO_DIRECT_IO | DO_VERIFY_VOLUME);
    return HOST_CHECK_DONE();
}
