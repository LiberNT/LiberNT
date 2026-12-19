/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the names NDIS builds for lightweight and intermediate adapters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/ndis/ndis/60adapter.c"
#include <hostrt.h>

static WCHAR CreatedBuffer[64];
static UNICODE_STRING Created;

/* The name the device is created with; another device already has it */
NTSTATUS NTAPI IoCreateDevice(PDRIVER_OBJECT DriverObject, ULONG DeviceExtensionSize, PUNICODE_STRING DeviceName, DEVICE_TYPE DeviceType,
                              ULONG DeviceCharacteristics, BOOLEAN Exclusive, PDEVICE_OBJECT *DeviceObject)
{
    (void)DriverObject; (void)DeviceExtensionSize; (void)DeviceType; (void)DeviceCharacteristics; (void)Exclusive; (void)DeviceObject;
    HOST_CHECK(DeviceName->MaximumLength <= sizeof(CreatedBuffer));
    Created.Length = DeviceName->Length;
    Created.MaximumLength = DeviceName->MaximumLength;
    Created.Buffer = CreatedBuffer;
    RtlCopyMemory(CreatedBuffer, DeviceName->Buffer, DeviceName->MaximumLength);
    return STATUS_OBJECT_NAME_COLLISION;
}

int main(void)
{
    static WCHAR Text[] = L"\\Device\\Im1XYZ";
    UNICODE_STRING Name = { 11 * sizeof(WCHAR), sizeof(Text), Text };
    PLOGICAL_ADAPTER Adapter;
    int Block = 0;
    NTSTATUS Status;

    Status = Ndis6CreateImInstance((PNDIS6_DRIVER_BLOCK)&Block, (PDRIVER_OBJECT)&Block, &Name, NULL, &Adapter);
    HOST_CHECK_MSG(Status == STATUS_OBJECT_NAME_COLLISION && Created.Length == Name.Length && RtlCompareMemory(Created.Buffer, Text, Name.Length) == Name.Length,
                   "the device was created with characters that follow the counted name");
    HOST_CHECK_MSG(Created.MaximumLength >= Created.Length + sizeof(WCHAR) && Created.Buffer[Created.Length / sizeof(WCHAR)] == 0,
                   "the device name is not terminated within its buffer");
    HOST_CHECK_MSG(HostPoolAllocations == 1 && HostPoolFrees == 1, "the copy of the name was not freed when the device could not be created: %u allocations, %u frees", HostPoolAllocations, HostPoolFrees);
    return HOST_CHECK_DONE();
}
