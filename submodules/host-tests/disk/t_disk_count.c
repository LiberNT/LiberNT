/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     The number of disks of the system changes only by atomic updates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <hostatomic.h>
#include "drivers/storage/class/disk/pnp.c"
#include <hostrt.h>

static CONFIGURATION_INFORMATION Configuration;

PCONFIGURATION_INFORMATION NTAPI IoGetConfigurationInformation(VOID)
{
    return &Configuration;
}

void StorDebugPrint(int DebugPrintLevel, DEBUG_FLAGS DebugPrintFlags, PCCHAR DebugMessage, ...)
{
}

NTSTATUS NTAPI IoOpenDeviceRegistryKey(PDEVICE_OBJECT DeviceObject, ULONG DevInstKeyType, ACCESS_MASK DesiredAccess,
                                       PHANDLE DevInstRegKey)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI IoGetDevicePropertyData(PDEVICE_OBJECT Pdo, const DEVPROPKEY *PropertyKey, LCID Lcid, ULONG Flags,
                                       ULONG Size, PVOID Data, PULONG RequiredSize, PDEVPROPTYPE Type)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI DiskCreateFdo(PDRIVER_OBJECT DriverObject, PDEVICE_OBJECT PhysicalDeviceObject, PULONG DeviceCount,
                             BOOLEAN DasdAccessOnly)
{
    return STATUS_SUCCESS;
}

VOID NTAPI ClassDeleteSrbLookasideList(PCOMMON_DEVICE_EXTENSION CommonExtension)
{
}

NTSTATUS NTAPI IoWMIRegistrationControl(PDEVICE_OBJECT DeviceObject, ULONG Action)
{
    return STATUS_SUCCESS;
}

static VOID Check(PCSTR Change, ULONG Expected)
{
    HOST_CHECK_MSG(Configuration.DiskCount == Expected, "%s left the count at %u, not %u", Change,
                   (unsigned)Configuration.DiskCount, (unsigned)Expected);
    HOST_CHECK_MSG(HostAtomicOnly(), "%s wrote the whole count, over the change of another driver", Change);
    HostAtomicWatch(&Configuration.DiskCount);
}

int main(void)
{
    static DRIVER_OBJECT Driver;
    static DEVICE_OBJECT Pdo, Fdo;
    static FUNCTIONAL_DEVICE_EXTENSION Extension;
    static DISK_DATA DiskData;

    Configuration.DiskCount = 3;
    HostAtomicWatch(&Configuration.DiskCount);
    Fdo.DeviceExtension = &Extension;
    Extension.CommonExtension.DriverData = &DiskData;

    HOST_CHECK(NT_SUCCESS(DiskAddDevice(&Driver, &Pdo)));
    Check("adding a disk", 4);
    HOST_CHECK(NT_SUCCESS(DiskRemoveDevice(&Fdo, IRP_MN_REMOVE_DEVICE)));
    Check("removing a disk", 3);
    return HOST_CHECK_DONE();
}
