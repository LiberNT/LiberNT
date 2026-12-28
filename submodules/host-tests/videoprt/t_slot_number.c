/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The video port takes an adapter's slot number only from an address its PDO gives
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/drivers/videoprt/videoprt.c"
#include <hostrt.h>
#include <stdlib.h>

static BOOLEAN OnPci;

NTSTATUS NTAPI RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE QueryTable, PVOID Context,
                                      PVOID Environment)
{
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI IoCreateDevice(PDRIVER_OBJECT DriverObject, ULONG DeviceExtensionSize, PUNICODE_STRING DeviceName,
                              DEVICE_TYPE DeviceType, ULONG DeviceCharacteristics, BOOLEAN Exclusive,
                              PDEVICE_OBJECT *DeviceObject)
{
    *DeviceObject = calloc(1, sizeof(DEVICE_OBJECT));
    (*DeviceObject)->DeviceExtension = calloc(1, DeviceExtensionSize);
    return STATUS_SUCCESS;
}

NTSTATUS IntCreateRegistryPath(IN PCUNICODE_STRING DriverRegistryPath, IN ULONG DeviceNumber,
                               OUT PUNICODE_STRING DeviceRegistryPath)
{
    RtlInitUnicodeString(DeviceRegistryPath, L"\\Registry\\Machine\\Test");
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IntCreateNewRegistryPath(PVIDEO_PORT_DEVICE_EXTENSION DeviceExtension)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IntSetupDeviceSettingsKey(PVIDEO_PORT_DEVICE_EXTENSION DeviceExtension)
{
    return STATUS_SUCCESS;
}

VOID VpInitializeWmi(PVIDEO_PORT_DEVICE_EXTENSION DeviceExtension)
{
}

NTSTATUS NTAPI RtlWriteRegistryValue(ULONG RelativeTo, PCWSTR Path, PCWSTR ValueName, ULONG ValueType, PVOID ValueData,
                                     ULONG ValueLength)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwCreateKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                           ULONG TitleIndex, PUNICODE_STRING Class, ULONG CreateOptions, PULONG Disposition)
{
    *KeyHandle = (HANDLE)1;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwSetValueKey(HANDLE KeyHandle, PUNICODE_STRING ValueName, ULONG TitleIndex, ULONG Type, PVOID Data,
                             ULONG DataSize)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoCreateSymbolicLink(PUNICODE_STRING SymbolicLinkName, PUNICODE_STRING DeviceName)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    return STATUS_SUCCESS;
}

/* A PCI PDO answers both properties; a PDO on another bus has no address, and leaves the buffer undefined */
NTSTATUS NTAPI IoGetDeviceProperty(PDEVICE_OBJECT DeviceObject, DEVICE_REGISTRY_PROPERTY DeviceProperty,
                                   ULONG BufferLength, PVOID PropertyBuffer, PULONG ResultLength)
{
    if (DeviceProperty == DevicePropertyLegacyBusType)
    {
        *(PULONG)PropertyBuffer = OnPci ? PCIBus : Internal;
        return STATUS_SUCCESS;
    }
    if (DeviceProperty == DevicePropertyAddress)
    {
        *(PULONG)PropertyBuffer = OnPci ? (3 << 16) | 1 : 0x41414141;
        return OnPci ? STATUS_SUCCESS : STATUS_OBJECT_NAME_NOT_FOUND;
    }
    *(PULONG)PropertyBuffer = 0;
    return STATUS_SUCCESS;
}

static ULONG Run(BOOLEAN Pci)
{
    static DRIVER_OBJECT Driver;
    static VIDEO_PORT_DRIVER_EXTENSION DriverExtension;
    static DEVICE_OBJECT Pdo;
    PDEVICE_OBJECT Fdo = NULL;
    NTSTATUS Status;

    OnPci = Pci;
    Status = IntVideoPortCreateAdapterDeviceObject(&Driver, &DriverExtension, &Pdo, 0, 0, &Fdo);
    HOST_CHECK_MSG(NT_SUCCESS(Status) && Fdo, "the adapter device was not created: 0x%08x", Status);
    return Fdo ? ((PVIDEO_PORT_DEVICE_EXTENSION)Fdo->DeviceExtension)->SystemIoSlotNumber : (ULONG)-1;
}

int main(void)
{
    PCI_SLOT_NUMBER Expected;
    ULONG Slot;

    Expected.u.AsULONG = 0;
    Expected.u.bits.DeviceNumber = 3;
    Expected.u.bits.FunctionNumber = 1;
    Slot = Run(TRUE);
    HOST_CHECK_MSG(Slot == Expected.u.AsULONG, "the slot number of a PCI adapter was not taken from its address");
    Slot = Run(FALSE);
    HOST_CHECK_MSG(Slot == 0, "an adapter whose PDO has no address got slot number 0x%08x", Slot);
    return HOST_CHECK_DONE();
}
