/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Contract of the registry and resource helpers of ks.sys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "KsTest.h"

static
NTSTATUS
RegistryKey(
    _In_ PCWSTR Path,
    _Out_ PHANDLE Key)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Name;

    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    return ZwCreateKey(Key, KEY_ALL_ACCESS, &ObjectAttributes, 0, NULL, REG_OPTION_VOLATILE, NULL);
}

static
VOID
RegistryValue(
    _In_ HANDLE Key,
    _In_ PCWSTR Name,
    _In_ ULONG Type,
    _In_reads_bytes_(Length) PVOID Data,
    _In_ ULONG Length)
{
    UNICODE_STRING ValueName;

    RtlInitUnicodeString(&ValueName, Name);
    ok_eq_hex(ZwSetValueKey(Key, &ValueName, 0, Type, Data, Length), STATUS_SUCCESS);
}

START_TEST(KsRegistry)
{
    static const KSPIN_MEDIUM Medium = { { { { 0x8c2f6e4d, 0xa075, 0x414c, { 0xad, 0x93, 0x4f, 0x50, 0x61, 0x72, 0x83, 0x31 } }, 0x1A, 0x2B } } };
    UCHAR Buffer[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 16];
    PKEY_VALUE_PARTIAL_INFORMATION Value = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Name, ImageName, Link = RTL_CONSTANT_STRING(L"\\??\\KsRegistryTest");
    ULONG Type = 0, Number = 77, Length;
    ULONG_PTR ResourceId = 0;
    NTSTATUS Status;
    HANDLE Key;

    Status = RegistryKey(L"\\Registry\\Machine\\SOFTWARE\\KsRegistryTest", &Key);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    ok_eq_hex(KsGetImageNameAndResourceId(Key, &ImageName, &ResourceId, &Type), STATUS_OBJECT_NAME_NOT_FOUND);
    RegistryValue(Key, L"Image", REG_SZ, L"test.sys", sizeof(L"test.sys"));
    ok_eq_hex(KsGetImageNameAndResourceId(Key, &ImageName, &ResourceId, &Type), STATUS_OBJECT_NAME_NOT_FOUND);
    RegistryValue(Key, L"ResourceId", REG_DWORD, &Number, sizeof(Number));
    Status = KsGetImageNameAndResourceId(Key, &ImageName, &ResourceId, &Type);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_eq_ulong(Type, (ULONG)REG_DWORD);
        ok_eq_ulongptr(ResourceId, 77);
        ok_eq_wstr(ImageName.Buffer, L"\\SystemRoot\\system32\\drivers\\test.sys");
        RtlFreeUnicodeString(&ImageName);
    }
    RegistryValue(Key, L"ResourceId", REG_SZ, L"TEXT", sizeof(L"TEXT"));
    Status = KsGetImageNameAndResourceId(Key, &ImageName, &ResourceId, &Type);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_eq_ulong(Type, (ULONG)REG_SZ);
        ok_eq_wstr((PCWSTR)ResourceId, L"TEXT");
        RtlFreeUnicodeString(&ImageName);
        ExFreePool((PVOID)ResourceId);
    }
    ZwDeleteKey(Key);
    ZwClose(Key);

    ok_eq_hex(KsCacheMedium(&Link, (PKSPIN_MEDIUM)&Medium, 1), STATUS_SUCCESS);
    RtlInitUnicodeString(&Name, L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\MediumCache\\{8C2F6E4D-A075-414C-AD93-4F5061728331}-1A-2B");
    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenKey(&Key, KEY_ALL_ACCESS, &ObjectAttributes);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    RtlInitUnicodeString(&Name, L"\\\\?\\KsRegistryTest");
    Status = ZwQueryValueKey(Key, &Name, KeyValuePartialInformation, Value, sizeof(Buffer), &Length);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_eq_ulong(Value->Type, (ULONG)REG_DWORD);
        ok_eq_ulong(Value->DataLength, (ULONG)sizeof(ULONG));
        ok_eq_ulong(*(PULONG)Value->Data, 1UL);
    }
    ZwDeleteKey(Key);
    ZwClose(Key);
}
