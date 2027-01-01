/*
 * PROJECT:     ReactOS WdfLdr driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WdfLdr driver - registry functions
 * COPYRIGHT:   Copyright 2019 Max Korostil <mrmks04@yandex.ru>
 *              Copyright 2021 Victor Perevertkin <victor.perevertkin@reactos.org>
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wdfloader.h"

#define SERVICES_PATH L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\"
#define KMDF_PATH L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Wdf\\Kmdf"
#define MAX_ULONG_DIGITS 10

NTSTATUS
RegistryOpenKey(
    _In_opt_ HANDLE RootKey,
    _In_ PCUNICODE_STRING Name,
    _In_ ACCESS_MASK Access,
    _Out_ PHANDLE Key)
{
    OBJECT_ATTRIBUTES Attributes;
    NTSTATUS Status;

    InitializeObjectAttributes(&Attributes, (PUNICODE_STRING)Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, RootKey,
                               NULL);

    Status = ZwOpenKey(Key, Access, &Attributes);
    if (!NT_SUCCESS(Status))
        LoaderError("The key %wZ does not open, status 0x%x\n", Name, Status);

    return Status;
}

NTSTATUS
RegistryReadNumber(
    _In_ HANDLE Key,
    _In_ PUNICODE_STRING Name,
    _Out_ PULONG Number)
{
    KEY_VALUE_PARTIAL_INFORMATION Value = { 0 };
    ULONG Length;
    NTSTATUS Status;

    C_ASSERT(RTL_SIZEOF_THROUGH_FIELD(KEY_VALUE_PARTIAL_INFORMATION, DataLength) + sizeof(ULONG) <= sizeof(Value));

    Status = ZwQueryValueKey(Key, Name, KeyValuePartialInformation, &Value, sizeof(Value), &Length);
    if (NT_SUCCESS(Status) && (Value.Type != REG_DWORD || Value.DataLength != sizeof(*Number)))
        Status = STATUS_INVALID_BUFFER_SIZE;

    if (NT_SUCCESS(Status))
        RtlCopyMemory(Number, Value.Data, sizeof(*Number));
    else
        LoaderError("The value %wZ is no number, status 0x%x\n", Name, Status);

    return Status;
}

/* The value can grow between the two queries */
NTSTATUS
RegistryReadValue(
    _In_ HANDLE Key,
    _In_ PUNICODE_STRING Name,
    _Outptr_ PKEY_VALUE_PARTIAL_INFORMATION *Value)
{
    ULONG Length;
    NTSTATUS Status;

    for (;;)
    {
        *Value = NULL;

        Status = ZwQueryValueKey(Key, Name, KeyValuePartialInformation, NULL, 0, &Length);
        if (Status != STATUS_BUFFER_TOO_SMALL)
            break;

        *Value = ExAllocatePoolZero(PagedPool, Length, LOADER_TAG);
        if (!*Value)
            return STATUS_INSUFFICIENT_RESOURCES;

        Status = ZwQueryValueKey(Key, Name, KeyValuePartialInformation, *Value, Length, &Length);
        if (NT_SUCCESS(Status))
            return Status;

        ExFreePoolWithTag(*Value, LOADER_TAG);
        if (Status != STATUS_BUFFER_TOO_SMALL)
            break;
    }

    ASSERT(!NT_SUCCESS(Status));
    *Value = NULL;
    LoaderError("The value %wZ is not read, status 0x%x\n", Name, Status);
    return Status;
}

NTSTATUS
RegistryGetText(
    _In_ PKEY_VALUE_PARTIAL_INFORMATION Value,
    _Out_ PUNICODE_STRING Text)
{
    USHORT Characters;

    if (Value->Type != REG_SZ && Value->Type != REG_EXPAND_SZ)
        return STATUS_OBJECT_TYPE_MISMATCH;

    if (Value->DataLength == 0 || Value->DataLength > MAXUSHORT)
        return STATUS_INVALID_PARAMETER;

    Text->Buffer = (PWCH)Value->Data;
    Text->Length = Text->MaximumLength = (USHORT)Value->DataLength;

    Characters = Text->Length / sizeof(WCHAR);
    if (Characters && Text->Buffer[Characters - 1] == UNICODE_NULL)
        Text->Length -= sizeof(WCHAR);

    return STATUS_SUCCESS;
}

/* Writes the path of a service into a string of its own. NameSize is what the name takes at most, in bytes */
static
NTSTATUS
ServicePrintPath(
    _In_ SIZE_T NameSize,
    _Out_ PUNICODE_STRING Service,
    _In_ PCWSTR Format,
    ...)
{
    SIZE_T Size = NameSize + sizeof(SERVICES_PATH);
    va_list Arguments;
    NTSTATUS Status;

    RtlZeroMemory(Service, sizeof(*Service));

    if (Size > UNICODE_STRING_MAX_BYTES)
        return STATUS_INVALID_PARAMETER;

    Service->Buffer = ExAllocatePoolZero(PagedPool, Size, LOADER_TAG);
    if (!Service->Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;

    va_start(Arguments, Format);
    Status = RtlStringCbVPrintfW(Service->Buffer, Size, Format, Arguments);
    va_end(Arguments);

    if (NT_SUCCESS(Status))
    {
        RtlInitUnicodeString(Service, Service->Buffer);
    }
    else
    {
        ExFreePoolWithTag(Service->Buffer, LOADER_TAG);
        Service->Buffer = NULL;
    }

    return Status;
}

NTSTATUS
ServiceFromValue(
    _In_ PKEY_VALUE_PARTIAL_INFORMATION Value,
    _Out_ PUNICODE_STRING Service)
{
    UNICODE_STRING Name;
    NTSTATUS Status;

    Status = RegistryGetText(Value, &Name);
    if (!NT_SUCCESS(Status))
        return Status;

    return ServicePrintPath(Name.Length, Service, SERVICES_PATH L"%wZ", &Name);
}

/* Closes the key */
static
NTSTATUS
ServiceFromVersionKey(
    _In_ HANDLE VersionKey,
    _Out_ PUNICODE_STRING Service)
{
    UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"Service");
    PKEY_VALUE_PARTIAL_INFORMATION Value;
    NTSTATUS Status;

    Status = RegistryReadValue(VersionKey, &ValueName, &Value);
    ZwClose(VersionKey);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ServiceFromValue(Value, Service);
    ExFreePoolWithTag(Value, LOADER_TAG);
    return Status;
}

/* Opens the key with the number as its name, and closes the root key */
static
NTSTATUS
RegistryOpenVersion(
    _In_ HANDLE RootKey,
    _In_ ULONG Number,
    _In_ ACCESS_MASK Access,
    _Out_ PHANDLE Key)
{
    DECLARE_UNICODE_STRING_SIZE(Name, MAX_ULONG_DIGITS + 1);
    NTSTATUS Status;

    Status = RtlIntegerToUnicodeString(Number, 10, &Name);
    if (NT_SUCCESS(Status))
        Status = RegistryOpenKey(RootKey, &Name, Access, Key);

    ZwClose(RootKey);
    return Status;
}

static
NTSTATUS
OpenLibraryVersion(
    _In_ PWDF_BIND_INFO BindInfo,
    _Out_ PHANDLE Key)
{
    DECLARE_UNICODE_STRING_SIZE(Path, 260);
    NTSTATUS Status;

    Status = RtlUnicodeStringPrintf(&Path, KMDF_PATH L"\\%s\\Versions", BindInfo->Component);
    if (NT_SUCCESS(Status))
        Status = RegistryOpenKey(NULL, &Path, KEY_QUERY_VALUE, Key);
    if (NT_SUCCESS(Status))
        Status = RegistryOpenVersion(*Key, BindInfo->Version.Major, KEY_READ, Key);

    return Status;
}

/* A class library has a key for each of its versions, and there one for each version of the framework */
static
NTSTATUS
OpenClassVersion(
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo,
    _In_ PWDF_BIND_INFO BindInfo,
    _Out_ PHANDLE Key)
{
    static const UNICODE_STRING KmdfPath = RTL_CONSTANT_STRING(KMDF_PATH);
    DECLARE_UNICODE_STRING_SIZE(Name, 260);
    HANDLE KmdfKey;
    NTSTATUS Status;

    Status = RtlUnicodeStringPrintf(&Name, L"%s\\Versions", ClassBindInfo->ClassName);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = RegistryOpenKey(NULL, &KmdfPath, KEY_QUERY_VALUE, &KmdfKey);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = RegistryOpenKey(KmdfKey, &Name, KEY_QUERY_VALUE, Key);
    ZwClose(KmdfKey);

    if (NT_SUCCESS(Status))
        Status = RegistryOpenVersion(*Key, ClassBindInfo->Version.Major, KEY_QUERY_VALUE, Key);
    if (NT_SUCCESS(Status))
        Status = RegistryOpenVersion(*Key, BindInfo->Version.Major, KEY_QUERY_VALUE, Key);

    return Status;
}

NTSTATUS
ServiceOfLibrary(
    _In_ PWDF_BIND_INFO BindInfo,
    _Out_ PUNICODE_STRING Service)
{
    HANDLE Key;
    NTSTATUS Status;

    Status = OpenLibraryVersion(BindInfo, &Key);
    if (NT_SUCCESS(Status))
        Status = ServiceFromVersionKey(Key, Service);
    if (NT_SUCCESS(Status))
        return Status;

    LoaderDetail("No service is registered for the framework library, status 0x%x\n", Status);
    return ServicePrintPath(sizeof(L"Wdf01000"), Service, SERVICES_PATH L"Wdf%02d000", BindInfo->Version.Major);
}

NTSTATUS
ServiceOfClass(
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo,
    _In_ PWDF_BIND_INFO BindInfo,
    _Out_ PUNICODE_STRING Service)
{
    SIZE_T NameSize;
    HANDLE Key;
    NTSTATUS Status;

    Status = OpenClassVersion(ClassBindInfo, BindInfo, &Key);
    if (NT_SUCCESS(Status))
        Status = ServiceFromVersionKey(Key, Service);
    if (NT_SUCCESS(Status))
        return Status;

    LoaderDetail("No service is registered for the class library %S, status 0x%x\n", ClassBindInfo->ClassName, Status);

    NameSize = (wcslen(ClassBindInfo->ClassName) + MAX_ULONG_DIGITS + MAX_ULONG_DIGITS) * sizeof(WCHAR);
    return ServicePrintPath(NameSize, Service, SERVICES_PATH L"%s%02u%02u", ClassBindInfo->ClassName,
                            ClassBindInfo->Version.Major, BindInfo->Version.Major);
}

BOOLEAN
ServiceIsBootStart(
    _In_ PCUNICODE_STRING Service)
{
    UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"Start");
    ULONG Start = SERVICE_DISABLED;
    HANDLE Key;

    if (!NT_SUCCESS(RegistryOpenKey(NULL, Service, KEY_QUERY_VALUE, &Key)))
        return FALSE;

    RegistryReadNumber(Key, &ValueName, &Start);
    ZwClose(Key);

    return Start == SERVICE_BOOT_START;
}
