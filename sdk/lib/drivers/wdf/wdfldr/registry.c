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

static
NTSTATUS
OpenKey(
    _In_opt_ HANDLE RootKey,
    _In_ PUNICODE_STRING Name,
    _In_ ACCESS_MASK Access,
    _Out_ PHANDLE Key)
{
    OBJECT_ATTRIBUTES attributes;
    NTSTATUS status;

    InitializeObjectAttributes(&attributes, Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, RootKey, NULL);

    status = ZwOpenKey(Key, Access, &attributes);
    if (!NT_SUCCESS(status))
    {
        *Key = NULL;
        __DBGPRINT(("ERROR: ZwOpenKey(%wZ) failed with status 0x%x\n", Name, status));
    }

    return status;
}

static
NTSTATUS
OpenVersionKey(
    _In_ PWDF_BIND_INFO BindInfo,
    _Out_ PHANDLE Key)
{
    DECLARE_UNICODE_STRING_SIZE(name, 260);
    HANDLE versionsKey;
    NTSTATUS status;

    status = RtlUnicodeStringPrintf(&name, KMDF_PATH L"\\%s\\Versions", BindInfo->Component);
    if (!NT_SUCCESS(status))
        return status;

    status = OpenKey(NULL, &name, KEY_QUERY_VALUE, &versionsKey);
    if (!NT_SUCCESS(status))
        return status;

    status = RtlIntegerToUnicodeString(BindInfo->Version.Major, 10, &name);
    if (NT_SUCCESS(status))
        status = OpenKey(versionsKey, &name, KEY_READ, Key);

    ZwClose(versionsKey);
    return status;
}

static
NTSTATUS
AllocateServicePath(
    _In_ SIZE_T NameSize,
    _Out_ PUNICODE_STRING ServicePath)
{
    SIZE_T size = NameSize + sizeof(SERVICES_PATH);

    RtlZeroMemory(ServicePath, sizeof(*ServicePath));

    if (size > UNICODE_STRING_MAX_BYTES)
        return STATUS_INVALID_PARAMETER;

    ServicePath->Buffer = ExAllocatePoolZero(PagedPool, size, WDFLDR_TAG);
    if (ServicePath->Buffer == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    ServicePath->MaximumLength = (USHORT)size;
    return STATUS_SUCCESS;
}

static
VOID
FreeServicePath(
    _Inout_ PUNICODE_STRING ServicePath)
{
    ExFreePoolWithTag(ServicePath->Buffer, WDFLDR_TAG);
    RtlZeroMemory(ServicePath, sizeof(*ServicePath));
}

NTSTATUS
BuildServicePath(
    _In_ PKEY_VALUE_PARTIAL_INFORMATION KeyValueInformation,
    _In_ PUNICODE_STRING ServicePath)
{
    UNICODE_STRING name;
    NTSTATUS status;

    if (KeyValueInformation->Type != REG_SZ && KeyValueInformation->Type != REG_EXPAND_SZ)
        return STATUS_OBJECT_TYPE_MISMATCH;

    if (KeyValueInformation->DataLength == 0 || KeyValueInformation->DataLength > MAXUSHORT)
        return STATUS_INVALID_PARAMETER;

    name.Buffer = (PWCH)KeyValueInformation->Data;
    name.Length = (USHORT)KeyValueInformation->DataLength;
    name.MaximumLength = name.Length;

    if (name.Length >= sizeof(WCHAR) && name.Buffer[name.Length / sizeof(WCHAR) - 1] == UNICODE_NULL)
        name.Length -= sizeof(WCHAR);

    status = AllocateServicePath(name.Length, ServicePath);
    if (!NT_SUCCESS(status))
        return status;

    status = RtlUnicodeStringPrintf(ServicePath, SERVICES_PATH L"%wZ", &name);
    if (!NT_SUCCESS(status))
        FreeServicePath(ServicePath);

    return status;
}

static
NTSTATUS
ReadServicePath(
    _In_ HANDLE VersionKey,
    _Out_ PUNICODE_STRING ServicePath)
{
    UNICODE_STRING valueName = RTL_CONSTANT_STRING(L"Service");
    PKEY_VALUE_PARTIAL_INFORMATION service;
    NTSTATUS status;

    status = FxLdrQueryData(VersionKey, &valueName, WDFLDR_TAG, &service);
    if (!NT_SUCCESS(status))
        return status;

    status = BuildServicePath(service, ServicePath);
    ExFreePoolWithTag(service, WDFLDR_TAG);
    return status;
}

static
NTSTATUS
BuildDefaultServicePath(
    _In_ PWDF_BIND_INFO BindInfo,
    _Out_ PUNICODE_STRING ServicePath)
{
    NTSTATUS status;

    status = AllocateServicePath(sizeof(L"Wdf01000"), ServicePath);
    if (!NT_SUCCESS(status))
        return status;

    status = RtlUnicodeStringPrintf(ServicePath, SERVICES_PATH L"Wdf%02d000", BindInfo->Version.Major);
    if (!NT_SUCCESS(status))
        FreeServicePath(ServicePath);

    return status;
}

NTSTATUS
GetVersionServicePath(
    _In_ PWDF_BIND_INFO BindInfo,
    _Out_ PUNICODE_STRING ServicePath)
{
    HANDLE versionKey;
    NTSTATUS status;

    status = OpenVersionKey(BindInfo, &versionKey);
    if (NT_SUCCESS(status))
    {
        status = ReadServicePath(versionKey, ServicePath);
        ZwClose(versionKey);
    }

    if (!NT_SUCCESS(status))
    {
        __DBGPRINT(("No service registered, status 0x%x, using the default name\n", status));
        status = BuildDefaultServicePath(BindInfo, ServicePath);
    }

    return status;
}

static
NTSTATUS
OpenNumberKey(
    _In_ HANDLE RootKey,
    _In_ ULONG Number,
    _Out_ PHANDLE Key)
{
    DECLARE_UNICODE_STRING_SIZE(name, MAX_ULONG_DIGITS + 1);
    NTSTATUS status;

    status = RtlIntegerToUnicodeString(Number, 10, &name);
    if (!NT_SUCCESS(status))
        return status;

    return OpenKey(RootKey, &name, KEY_QUERY_VALUE, Key);
}

static
NTSTATUS
OpenClassVersionsKey(
    _In_ PCWSTR ClassName,
    _Out_ PHANDLE Key)
{
    DECLARE_CONST_UNICODE_STRING(kmdfPath, KMDF_PATH);
    DECLARE_UNICODE_STRING_SIZE(name, 260);
    HANDLE kmdfKey;
    NTSTATUS status;

    status = RtlUnicodeStringPrintf(&name, L"%s\\Versions", ClassName);
    if (!NT_SUCCESS(status))
        return status;

    status = OpenKey(NULL, (PUNICODE_STRING)&kmdfPath, KEY_QUERY_VALUE, &kmdfKey);
    if (!NT_SUCCESS(status))
        return status;

    status = OpenKey(kmdfKey, &name, KEY_QUERY_VALUE, Key);
    ZwClose(kmdfKey);
    return status;
}

static
NTSTATUS
OpenClassVersionKey(
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo,
    _In_ PWDF_BIND_INFO BindInfo,
    _Out_ PHANDLE Key)
{
    HANDLE versionsKey, classVersionKey;
    NTSTATUS status;

    status = OpenClassVersionsKey(ClassBindInfo->ClassName, &versionsKey);
    if (!NT_SUCCESS(status))
        return status;

    status = OpenNumberKey(versionsKey, ClassBindInfo->Version.Major, &classVersionKey);
    ZwClose(versionsKey);
    if (!NT_SUCCESS(status))
        return status;

    status = OpenNumberKey(classVersionKey, BindInfo->Version.Major, Key);
    ZwClose(classVersionKey);
    return status;
}

static
NTSTATUS
BuildDefaultClassServicePath(
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo,
    _In_ PWDF_BIND_INFO BindInfo,
    _Out_ PUNICODE_STRING ServicePath)
{
    SIZE_T nameLength = wcslen(ClassBindInfo->ClassName) + MAX_ULONG_DIGITS + MAX_ULONG_DIGITS;
    NTSTATUS status;

    status = AllocateServicePath(nameLength * sizeof(WCHAR), ServicePath);
    if (!NT_SUCCESS(status))
        return status;

    status = RtlUnicodeStringPrintf(ServicePath,
                                    SERVICES_PATH L"%s%02u%02u",
                                    ClassBindInfo->ClassName,
                                    ClassBindInfo->Version.Major,
                                    BindInfo->Version.Major);
    if (!NT_SUCCESS(status))
        FreeServicePath(ServicePath);

    return status;
}

NTSTATUS
GetClassServicePath(
    _In_ PWDF_CLASS_BIND_INFO ClassBindInfo,
    _In_ PWDF_BIND_INFO BindInfo,
    _Out_ PUNICODE_STRING ServicePath)
{
    HANDLE versionKey;
    NTSTATUS status;

    status = OpenClassVersionKey(ClassBindInfo, BindInfo, &versionKey);
    if (NT_SUCCESS(status))
    {
        status = ReadServicePath(versionKey, ServicePath);
        ZwClose(versionKey);
    }

    if (!NT_SUCCESS(status))
    {
        __DBGPRINT(("No class service registered, status 0x%x, using the default name\n", status));
        status = BuildDefaultClassServicePath(ClassBindInfo, BindInfo, ServicePath);
    }

    return status;
}

BOOLEAN
ServiceCheckBootStart(
    _In_ PUNICODE_STRING Service)
{
    UNICODE_STRING valueName = RTL_CONSTANT_STRING(L"Start");
    HANDLE serviceKey;
    ULONG start;
    NTSTATUS status;

    status = OpenKey(NULL, Service, KEY_QUERY_VALUE, &serviceKey);
    if (!NT_SUCCESS(status))
        return FALSE;

    status = FxLdrQueryUlong(serviceKey, &valueName, &start);
    ZwClose(serviceKey);

    return NT_SUCCESS(status) && start == SERVICE_BOOT_START;
}

NTSTATUS
FxLdrQueryUlong(
    _In_ HANDLE KeyHandle,
    _In_ PUNICODE_STRING ValueName,
    _Out_ PULONG Value)
{
    KEY_VALUE_PARTIAL_INFORMATION information = { 0 };
    ULONG length;
    NTSTATUS status;

    C_ASSERT(sizeof(information) >= FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG));

    status = ZwQueryValueKey(KeyHandle,
                             ValueName,
                             KeyValuePartialInformation,
                             &information,
                             sizeof(information),
                             &length);
    if (!NT_SUCCESS(status))
    {
        __DBGPRINT(("ERROR: ZwQueryValueKey(%wZ) failed with status 0x%x\n", ValueName, status));
        return status;
    }

    if (information.Type != REG_DWORD || information.DataLength != sizeof(*Value))
        return STATUS_INVALID_BUFFER_SIZE;

    RtlCopyMemory(Value, information.Data, sizeof(*Value));
    return STATUS_SUCCESS;
}

NTSTATUS
FxLdrQueryData(
    _In_ HANDLE KeyHandle,
    _In_ PUNICODE_STRING ValueName,
    _In_ ULONG Tag,
    _Out_ PKEY_VALUE_PARTIAL_INFORMATION* KeyValPartialInfo)
{
    PKEY_VALUE_PARTIAL_INFORMATION information;
    ULONG length;
    NTSTATUS status;

    *KeyValPartialInfo = NULL;

    do
    {
        status = ZwQueryValueKey(KeyHandle, ValueName, KeyValuePartialInformation, NULL, 0, &length);
        if (status != STATUS_BUFFER_TOO_SMALL)
            break;

        status = RtlULongAdd(length, FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data), &length);
        if (!NT_SUCCESS(status))
            break;

        information = ExAllocatePoolZero(PagedPool, length, Tag);
        if (information == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;

        status = ZwQueryValueKey(KeyHandle, ValueName, KeyValuePartialInformation, information, length, &length);
        if (NT_SUCCESS(status))
        {
            *KeyValPartialInfo = information;
            return status;
        }

        ExFreePoolWithTag(information, Tag);
    } while (status == STATUS_BUFFER_TOO_SMALL);

    __DBGPRINT(("ERROR: The value %wZ cannot be read, status 0x%x\n", ValueName, status));
    return status;
}
