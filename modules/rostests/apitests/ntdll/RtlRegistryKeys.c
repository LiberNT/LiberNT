/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the registry helpers that take a root, a handle or an unnamed value
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winreg.h>

#define TEST_PATH L"\\Registry\\Machine\\Software\\LiberNTRegistryKeysTest"

static
BOOL
IsKeyOpen(HANDLE Key)
{
    UCHAR Buffer[512];
    ULONG Length;

    return NT_SUCCESS(NtQueryKey(Key, KeyNameInformation, Buffer, sizeof(Buffer), &Length));
}

static
NTSTATUS
CreateTestKey(PHANDLE Key, PULONG Disposition, HANDLE Root, PCWSTR Path)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;

    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, Root, NULL);
    return NtCreateKey(Key, KEY_ALL_ACCESS, &Attributes, 0, NULL, REG_OPTION_NON_VOLATILE, Disposition);
}

static
VOID
TestRoots(HANDLE Key)
{
    ULONG RelativeTo;
    ULONG Value = 5;
    HANDLE SubKey;

    for (RelativeTo = RTL_REGISTRY_SERVICES; RelativeTo < RTL_REGISTRY_MAXIMUM; RelativeTo++)
    {
        ok_ntstatus(RtlCheckRegistryKey(RelativeTo, L""), STATUS_SUCCESS);
        ok_ntstatus(RtlCheckRegistryKey(RelativeTo | RTL_REGISTRY_OPTIONAL, NULL), STATUS_SUCCESS);
        ok_ntstatus(RtlCheckRegistryKey(RelativeTo, L"LiberNTNoSuchKey"), STATUS_OBJECT_NAME_NOT_FOUND);
    }
    ok_ntstatus(RtlCheckRegistryKey(RTL_REGISTRY_MAXIMUM, L""), STATUS_INVALID_PARAMETER);
    ok_ntstatus(RtlCheckRegistryKey(0x100, L""), STATUS_INVALID_PARAMETER);
    ok_ntstatus(RtlCheckRegistryKey(RTL_REGISTRY_ABSOLUTE, L""), STATUS_OBJECT_PATH_SYNTAX_BAD);
    ok_ntstatus(RtlCheckRegistryKey(RTL_REGISTRY_ABSOLUTE, TEST_PATH), STATUS_SUCCESS);
    ok_ntstatus(RtlCreateRegistryKey(RTL_REGISTRY_ABSOLUTE, TEST_PATH L"\\a\\b"), STATUS_OBJECT_NAME_NOT_FOUND);
    ok_ntstatus(RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, TEST_PATH L"\\a\\b", L"v", REG_DWORD, &Value, sizeof(Value)),
                STATUS_OBJECT_NAME_NOT_FOUND);
    ok_ntstatus(RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, TEST_PATH L"\\a", L"v", REG_DWORD, &Value, sizeof(Value)),
                STATUS_SUCCESS);
    ok_ntstatus(RtlDeleteRegistryValue(RTL_REGISTRY_ABSOLUTE, TEST_PATH L"\\a", L"v"), STATUS_SUCCESS);
    ok_ntstatus(CreateTestKey(&SubKey, NULL, Key, L"a"), STATUS_SUCCESS);
    ok_ntstatus(NtDeleteKey(SubKey), STATUS_SUCCESS);
    NtClose(SubKey);
    ok_ntstatus(RtlCheckRegistryKey(RTL_REGISTRY_ABSOLUTE, NULL), STATUS_OBJECT_PATH_SYNTAX_BAD);
    ok_ntstatus(RtlDeleteRegistryValue(RTL_REGISTRY_ABSOLUTE, TEST_PATH, L"v"), STATUS_OBJECT_NAME_NOT_FOUND);

    ok_ntstatus(RtlCheckRegistryKey(RTL_REGISTRY_HANDLE, (PWSTR)Key), STATUS_SUCCESS);
    ok(IsKeyOpen(Key), "the check closed the caller's key\n");
    ok_ntstatus(RtlCreateRegistryKey(RTL_REGISTRY_HANDLE, (PWSTR)Key), STATUS_SUCCESS);
    ok(IsKeyOpen(Key), "the create closed the caller's key\n");
}

static
VOID
TestHandleValues(HANDLE Key)
{
    ULONG Value = 5;

    ok_ntstatus(RtlWriteRegistryValue(RTL_REGISTRY_HANDLE, (PCWSTR)Key, L"v", REG_DWORD, &Value, sizeof(Value)),
                STATUS_SUCCESS);
    ok(IsKeyOpen(Key), "the write closed the caller's key\n");
    ok_ntstatus(RtlDeleteRegistryValue(RTL_REGISTRY_HANDLE, (PCWSTR)Key, L"v"), STATUS_SUCCESS);
    ok_ntstatus(RtlDeleteRegistryValue(RTL_REGISTRY_HANDLE, (PCWSTR)Key, L"v"), STATUS_OBJECT_NAME_NOT_FOUND);
    ok(IsKeyOpen(Key), "the delete closed the caller's key\n");
}

static
VOID
TestUnnamedValue(HANDLE Key)
{
    UCHAR Data[8];
    ULONG Type, Length;

    Type = 9;
    Length = sizeof(Data);
    ok_ntstatus(RtlpNtQueryValueKey(Key, &Type, Data, &Length, 0), STATUS_SUCCESS);
    ok_long(Type, REG_NONE);
    ok_long(Length, 0);

    ok_ntstatus(RtlpNtSetValueKey(Key, REG_BINARY, "abcdef", 6), STATUS_SUCCESS);
    memset(Data, 0x90, sizeof(Data));
    Length = 5;
    ok_ntstatus(RtlpNtQueryValueKey(Key, &Type, Data, &Length, 0), STATUS_BUFFER_OVERFLOW);
    ok_long(Type, REG_BINARY);
    ok_long(Length, 6);
    ok_int(Data[0], 0x90);
    ok_ntstatus(RtlpNtQueryValueKey(Key, NULL, Data, &Length, 0), STATUS_SUCCESS);
    ok(memcmp(Data, "abcdef\x90\x90", 8) == 0, "wrong data\n");
    ok_ntstatus(RtlpNtQueryValueKey(Key, NULL, NULL, NULL, 0), STATUS_BUFFER_OVERFLOW);
}

static
VOID
TestSubKeyNames(HANDLE Key)
{
    WCHAR Buffer[16];
    UNICODE_STRING Name;
    HANDLE SubKey;

    ok_ntstatus(CreateTestKey(&SubKey, NULL, Key, L"SubKeyName"), STATUS_SUCCESS);

    memset(Buffer, 0x90, sizeof(Buffer));
    Name.Length = 7;
    Name.MaximumLength = 0;
    Name.Buffer = Buffer;
    ok_ntstatus(RtlpNtEnumerateSubKey(Key, &Name, 0, 0), STATUS_BUFFER_TOO_SMALL);
    ok_int(Name.Length, 7);
    Name.MaximumLength = 18;
    ok_ntstatus(RtlpNtEnumerateSubKey(Key, &Name, 0, 0), STATUS_BUFFER_OVERFLOW);
    ok_int(Name.Length, 20);
    ok_int(Buffer[0], 0x9090);
    Name.MaximumLength = 20;
    ok_ntstatus(RtlpNtEnumerateSubKey(Key, &Name, 0, 0), STATUS_SUCCESS);
    ok_int(Name.Length, 20);
    ok(memcmp(Buffer, L"SubKeyName", 20) == 0, "wrong name\n");
    ok_int(Buffer[10], 0x9090);
    ok_ntstatus(RtlpNtEnumerateSubKey(Key, &Name, 1, 0), STATUS_NO_MORE_ENTRIES);

    ok_ntstatus(RtlpNtMakeTemporaryKey(Key), STATUS_CANNOT_DELETE);
    ok_ntstatus(RtlpNtMakeTemporaryKey(SubKey), STATUS_SUCCESS);
    NtClose(SubKey);
}

static
VOID
TestAttributes(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(TEST_PATH);
    OBJECT_ATTRIBUTES Attributes;
    ULONG Disposition;
    HANDLE Key;

    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_PERMANENT | OBJ_EXCLUSIVE, NULL, NULL);
    ok_ntstatus(RtlpNtOpenKey(&Key, KEY_READ, &Attributes, 0), STATUS_SUCCESS);
    ok_hex(Attributes.Attributes, OBJ_CASE_INSENSITIVE);
    NtClose(Key);
    Attributes.Attributes |= OBJ_PERMANENT;
    ok_ntstatus(RtlpNtCreateKey(&Key, KEY_READ, &Attributes, 0, NULL, &Disposition), STATUS_SUCCESS);
    ok_hex(Attributes.Attributes, OBJ_CASE_INSENSITIVE);
    ok_long(Disposition, REG_OPENED_EXISTING_KEY);
    NtClose(Key);
}

static
VOID
TestSetupSystemIsNotPortable(VOID)
{
    ULONG Disposition = 0;
    BOOLEAN Portable = 0xCC;
    HANDLE Key;
    NTSTATUS Status;

    Status = CreateTestKey(&Key, &Disposition, NULL, L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\MiniNT");
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    ok_ntstatus(RtlCheckPortableOperatingSystem(&Portable), STATUS_SUCCESS);
    ok_int(Portable, FALSE);
    if (Disposition == REG_CREATED_NEW_KEY)
        NtDeleteKey(Key);
    NtClose(Key);
}

START_TEST(RtlRegistryKeys)
{
    HANDLE Key;

    if (CreateTestKey(&Key, NULL, NULL, TEST_PATH) != STATUS_SUCCESS)
    {
        skip("the test key cannot be created\n");
        return;
    }

    TestRoots(Key);
    NtClose(Key);
    ok_ntstatus(CreateTestKey(&Key, NULL, NULL, TEST_PATH), STATUS_SUCCESS);
    TestHandleValues(Key);
    TestUnnamedValue(Key);
    TestSubKeyNames(Key);
    TestAttributes();
    TestSetupSystemIsNotPortable();
    NtDeleteKey(Key);
    NtClose(Key);
}
