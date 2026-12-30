/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     A parallel port takes its number and counts itself in one atomic update
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/parallel/parport/parport.h"
#include <hostatomic.h>
#include "drivers/parallel/parport/fdo.c"
#include <hostrt.h>

static DEVICE_OBJECT Fdo;
static FDO_DEVICE_EXTENSION Extension;

static CONFIGURATION_INFORMATION Configuration;

PCONFIGURATION_INFORMATION NTAPI IoGetConfigurationInformation(VOID)
{
    return &Configuration;
}

NTSTATUS NTAPI IoCreateDevice(PDRIVER_OBJECT DriverObject, ULONG DeviceExtensionSize, PUNICODE_STRING DeviceName,
                              DEVICE_TYPE DeviceType, ULONG DeviceCharacteristics, BOOLEAN Exclusive,
                              PDEVICE_OBJECT *DeviceObject)
{
    Fdo.DeviceExtension = &Extension;
    *DeviceObject = &Fdo;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoAttachDeviceToDeviceStackSafe(PDEVICE_OBJECT SourceDevice, PDEVICE_OBJECT TargetDevice,
                                               PDEVICE_OBJECT *AttachedToDeviceObject)
{
    *AttachedToDeviceObject = TargetDevice;
    return STATUS_SUCCESS;
}

int main(void)
{
    static DRIVER_OBJECT Driver;
    static DEVICE_OBJECT Pdo;

    Configuration.ParallelCount = 2;
    HostAtomicWatch(&Configuration.ParallelCount);
    HOST_CHECK(NT_SUCCESS(AddDeviceInternal(&Driver, &Pdo, NULL, NULL)));
    HOST_CHECK_MSG(Extension.PortNumber == 2, "the third port took number %u", (unsigned)Extension.PortNumber);
    HOST_CHECK_MSG(Configuration.ParallelCount == 3, "adding a port left the count at %u, not 3",
                   (unsigned)Configuration.ParallelCount);
    HOST_CHECK_MSG(HostAtomicOnly(), "adding a port wrote the whole count, over the change of another driver");
    return HOST_CHECK_DONE();
}
