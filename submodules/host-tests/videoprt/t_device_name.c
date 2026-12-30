/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The video port's device and link names have room for every device number
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>

static int Overruns;

int CheckedSwprintf(wchar_t *Buffer, size_t Size, const wchar_t *Format, ...);

/* Each formatted name is checked against the size of the array it is written to */
#define _swprintf(Buffer, ...) CheckedSwprintf(Buffer, __builtin_object_size(Buffer, 1), __VA_ARGS__)
#include "subsystems/win/win32k/drivers/videoprt/videoprt.c"
#undef _swprintf
#include <hostrt.h>

static ULONG Registered = (ULONG)-1;
static WCHAR Created[64], Linked[64], Deleted[64];

int CheckedSwprintf(wchar_t *Buffer, size_t Size, const wchar_t *Format, ...)
{
    WCHAR Text[256];
    va_list Arguments;
    int Length;

    va_start(Arguments, Format);
    Length = _vsnwprintf(Text, RTL_NUMBER_OF(Text) - 1, Format, Arguments);
    va_end(Arguments);
    Text[RTL_NUMBER_OF(Text) - 1] = 0;
    if ((Length + 1) * sizeof(WCHAR) > Size)
    {
        Overruns++;
        Length = Size / sizeof(WCHAR) - 1;
        Text[Length] = 0;
    }
    memcpy(Buffer, Text, (Length + 1) * sizeof(WCHAR));
    return Length;
}

static VOID Keep(PWCHAR Copy, PCWSTR Name)
{
    wcsncpy(Copy, Name, 63);
}

NTSTATUS NTAPI RtlWriteRegistryValue(ULONG RelativeTo, PCWSTR Path, PCWSTR ValueName, ULONG ValueType, PVOID ValueData,
                                     ULONG ValueLength)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlDeleteRegistryValue(ULONG RelativeTo, PCWSTR Path, PCWSTR ValueName)
{
    if (ValueName[0] == L'\\')
        Keep(Deleted, ValueName);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoCreateSymbolicLink(PUNICODE_STRING SymbolicLinkName, PUNICODE_STRING DeviceName)
{
    Keep(Linked, SymbolicLinkName->Buffer);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoDeleteSymbolicLink(PUNICODE_STRING SymbolicLinkName)
{
    Keep(Linked, SymbolicLinkName->Buffer);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlQueryRegistryValues(ULONG RelativeTo, PCWSTR Path, PRTL_QUERY_REGISTRY_TABLE QueryTable, PVOID Context,
                                      PVOID Environment)
{
    *(PULONG)QueryTable[0].EntryContext = Registered;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoCreateDevice(PDRIVER_OBJECT DriverObject, ULONG DeviceExtensionSize, PUNICODE_STRING DeviceName,
                              DEVICE_TYPE DeviceType, ULONG DeviceCharacteristics, BOOLEAN Exclusive,
                              PDEVICE_OBJECT *DeviceObject)
{
    Keep(Created, DeviceName->Buffer);
    return STATUS_INSUFFICIENT_RESOURCES;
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

NTSTATUS NTAPI ZwDeleteValueKey(HANDLE KeyHandle, PUNICODE_STRING ValueName)
{
    if (ValueName->Buffer[0] == L'\\')
        Keep(Deleted, ValueName->Buffer);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwOpenKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes)
{
    *KeyHandle = (HANDLE)1;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    return STATUS_SUCCESS;
}

static BOOLEAN Same(PCWSTR Wide, const char *Text)
{
    size_t i;

    for (i = 0; Text[i] && Wide[i] == (WCHAR)Text[i]; i++)
        ;
    return !Text[i] && !Wide[i];
}

int main(void)
{
    static const ULONG Numbers[] = { 0, 9, 999999, 4294967293u, 4294967294u };
    static VIDEO_PORT_DEVICE_EXTENSION Extension;
    static VIDEO_PORT_DRIVER_EXTENSION Driver;
    static DRIVER_OBJECT DriverObject;
    PDEVICE_OBJECT Device;
    char Name[64];
    size_t i;

    for (i = 0; i < RTL_NUMBER_OF(Numbers); i++)
    {
        ULONG Number = Numbers[i];

        RtlZeroMemory(&Extension, sizeof(Extension));
        Extension.DeviceNumber = Number;
        RtlInitUnicodeString(&Extension.RegistryPath, L"\\Registry\\Machine\\System\\Video");
        Overruns = 0;
        HOST_CHECK_MSG(IntVideoPortAddDeviceMapLink(&Extension) == STATUS_SUCCESS, "device %u: the map link was not added", Number);
        snprintf(Name, sizeof(Name), "\\??\\DISPLAY%u", Number + 1);
        HOST_CHECK_MSG(Same(Linked, Name), "device %u: the link does not have the whole name", Number);
        HOST_CHECK_MSG(VideoPortMaxObjectNumber == Number, "device %u: the highest number was not kept", Number);
        IntVideoPortRemoveDeviceMapLink(&Extension);
        snprintf(Name, sizeof(Name), "\\Device\\Video%u", Number);
        HOST_CHECK_MSG(Same(Deleted, Name), "device %u: the value of the whole device name was not deleted", Number);
        Registered = Number - 1;
        VideoPortMaxObjectNumber = (ULONG)-1;
        Device = NULL;
        HOST_CHECK(IntVideoPortCreateAdapterDeviceObject(&DriverObject, &Driver, NULL, 0, 0, &Device) ==
                   STATUS_INSUFFICIENT_RESOURCES);
        HOST_CHECK_MSG(Same(Created, Name), "device %u: the device object does not have the whole name", Number);
        HOST_CHECK_MSG(!Overruns, "device %u: %d names were written past their buffer", Number, Overruns);
    }
    return HOST_CHECK_DONE();
}
