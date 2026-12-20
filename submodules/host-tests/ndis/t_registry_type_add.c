/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that NDIS refuses an Export value that is not a string
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/ndis/ndis/miniport.c"
#include <hostrt.h>
#include "ndisregistry.h"

ULONG DebugTraceLevel;
static PVOID Miniport;
static ULONG Created;
static UNICODE_STRING CreatedName;

PVOID NTAPI IoGetDriverObjectExtension(PDRIVER_OBJECT DriverObject, PVOID ClientIdentificationAddress)
{
    (void)DriverObject;
    HOST_CHECK(ClientIdentificationAddress == (PVOID)'NMID');
    return &Miniport;
}

/* The name the device would be created with is what the Export value handed on; the creation goes no further */
NTSTATUS NTAPI IoCreateDevice(PDRIVER_OBJECT DriverObject, ULONG DeviceExtensionSize, PUNICODE_STRING DeviceName, DEVICE_TYPE DeviceType,
                              ULONG DeviceCharacteristics, BOOLEAN Exclusive, PDEVICE_OBJECT *DeviceObject)
{
    (void)DriverObject; (void)DeviceExtensionSize; (void)DeviceType; (void)DeviceCharacteristics; (void)Exclusive;
    Created++;
    CreatedName = *DeviceName;
    *DeviceObject = NULL;
    return STATUS_INSUFFICIENT_RESOURCES;
}

int main(void)
{
    NTSTATUS Status;

    StoreDword();
    Status = NdisIAddDevice(NULL, NULL);
    HOST_CHECK_MSG(!NT_SUCCESS(Status), "an adapter was added although its Export value is a REG_DWORD");
    HOST_CHECK_MSG(Created == 0 || (CreatedName.Length == 0 && CreatedName.MaximumLength == 0 && CreatedName.Buffer == NULL),
                   "a device name made of the REG_DWORD's bytes was handed on");
    return HOST_CHECK_DONE();
}
