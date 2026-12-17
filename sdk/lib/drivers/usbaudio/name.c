/*
 * PROJECT:     LiberNT USB Audio Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Names of device interfaces
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include <initguid.h>
#include <devpkey.h>
#include <usbaudio/usbaudio.h>

#define MAXIMUM_NAME 128

static
VOID
NameInterface(
    _In_ PDEVICE_OBJECT PhysicalDevice,
    _In_ PCUNICODE_STRING Reference,
    _In_ const GUID *Category,
    _In_reads_bytes_(Size) PWSTR Name,
    _In_ ULONG Size)
{
    UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"FriendlyName"), Link;
    HANDLE Key;

    PAGED_CODE();
    if (!NT_SUCCESS(IoRegisterDeviceInterface(PhysicalDevice, Category, (PUNICODE_STRING)Reference, &Link)))
        return;
    if (NT_SUCCESS(IoOpenDeviceInterfaceRegistryKey(&Link, KEY_SET_VALUE, &Key)))
    {
        ZwSetValueKey(Key, &ValueName, 0, REG_SZ, Name, Size);
        ZwClose(Key);
    }
    RtlFreeUnicodeString(&Link);
}

VOID
UaNameInterfaces(
    _In_ PUA_DEVICE Device,
    _In_ PDEVICE_OBJECT PhysicalDevice,
    _In_ PCWSTR Reference,
    _In_reads_(Count) const GUID *Categories,
    _In_ ULONG Count)
{
    WCHAR Name[MAXIMUM_NAME];
    UNICODE_STRING ReferenceString;
    NTSTATUS Status;
    ULONG Size, i;

    PAGED_CODE();
    if (!NT_SUCCESS(UaReadString(Device, Device->Descriptor.iProduct, Name, RTL_NUMBER_OF(Name))) || Name[0] == UNICODE_NULL)
        return;
    Size = (ULONG)((wcslen(Name) + 1) * sizeof(WCHAR));

    /* Endpoints have the name of the device, and other programs that of the interface */
    Status = IoSetDevicePropertyData(PhysicalDevice, &DEVPKEY_Device_FriendlyName, LOCALE_NEUTRAL, PLUGPLAY_PROPERTY_PERSISTENT, DEVPROP_TYPE_STRING, Size, Name);
    if (!NT_SUCCESS(Status))
        DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, "usbaudio: the device keeps its old name (0x%08lx)\n", Status);
    RtlInitUnicodeString(&ReferenceString, Reference);
    for (i = 0; i < Count; i++)
        NameInterface(PhysicalDevice, &ReferenceString, &Categories[i], Name, Size);
}
