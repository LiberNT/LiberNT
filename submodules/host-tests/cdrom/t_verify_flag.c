/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Unlocking a CD-ROM drive sets the verify bit of its device only by an atomic update
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <hostatomic.h>
#include "drivers/storage/class/cdrom/common.c"
#include <hostrt.h>

static DEVICE_OBJECT Device;
static ULONG Notifications;

void StorDebugPrint(int DebugPrintLevel, DEBUG_FLAGS DebugPrintFlags, PCCHAR DebugMessage, ...)
{
}

NTSTATUS NTAPI IoReportTargetDeviceChangeAsynchronous(PDEVICE_OBJECT PhysicalDeviceObject, PVOID NotificationStructure,
                                                      PDEVICE_CHANGE_COMPLETE_CALLBACK Callback, PVOID Context)
{
    Notifications++;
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
    HOST_CHECK(Extension.DeviceAdditionalData.ExclusiveOwner == NULL);
    HOST_CHECK(Notifications == 1);
    return HOST_CHECK_DONE();
}
