/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     A virtual disk controller changes the number of SCSI ports only by an atomic update
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/vhdmp/vhdmp.h"
#include <hostatomic.h>
#include "drivers/storage/vhdmp/vhdmp.c"
#include <hostrt.h>

static CONFIGURATION_INFORMATION Configuration;

PCONFIGURATION_INFORMATION NTAPI IoGetConfigurationInformation(VOID)
{
    return &Configuration;
}

NTSTATUS NTAPI IoCreateDevice(PDRIVER_OBJECT DriverObject, ULONG DeviceExtensionSize, PUNICODE_STRING DeviceName,
                              DEVICE_TYPE DeviceType, ULONG DeviceCharacteristics, BOOLEAN Exclusive,
                              PDEVICE_OBJECT *DeviceObject)
{
    static DEVICE_OBJECT Fdo;
    static VHDMP_HBA Hba;

    Fdo.DeviceExtension = &Hba;
    *DeviceObject = &Fdo;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI WdmlibIoCreateDeviceSecure(PDRIVER_OBJECT DriverObject, ULONG DeviceExtensionSize,
                                          PUNICODE_STRING DeviceName, DEVICE_TYPE DeviceType,
                                          ULONG DeviceCharacteristics, BOOLEAN Exclusive,
                                          PCUNICODE_STRING DefaultSDDLString, LPCGUID DeviceClassGuid,
                                          PDEVICE_OBJECT *DeviceObject)
{
    return STATUS_OBJECT_NAME_COLLISION;
}

NTSTATUS NTAPI IoCreateSymbolicLink(PUNICODE_STRING SymbolicLinkName, PUNICODE_STRING DeviceName)
{
    return STATUS_SUCCESS;
}

PDEVICE_OBJECT NTAPI IoAttachDeviceToDeviceStack(PDEVICE_OBJECT SourceDevice, PDEVICE_OBJECT TargetDevice)
{
    return TargetDevice;
}

int main(void)
{
    static DRIVER_OBJECT Driver;
    static DEVICE_OBJECT Pdo;

    Configuration.ScsiPortCount = 3;
    HostAtomicWatch(&Configuration.ScsiPortCount);
    HOST_CHECK(NT_SUCCESS(VhdmpAddDevice(&Driver, &Pdo)));
    HOST_CHECK_MSG(Configuration.ScsiPortCount == 4, "adding a controller left the count at %u, not 4",
                   (unsigned)Configuration.ScsiPortCount);
    HOST_CHECK_MSG(HostAtomicOnly(), "adding a controller wrote the whole count, over the change of another driver");
    return HOST_CHECK_DONE();
}
