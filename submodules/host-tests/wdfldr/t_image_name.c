/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The WDF loader reads a service's image name only from a string ImagePath and closes the service key
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sdk/lib/drivers/wdf/wdfldr/common.c"
#include "sdk/lib/drivers/wdf/wdfldr/registry.c"
#include <hostrt.h>
#include <stdlib.h>

ULONG LoaderMessages;
LOADER_STATE Loader;
static int OpenKeys;
static ULONG ValueType;
static const VOID *ValueData;
static ULONG ValueLength;
static WCHAR AfterValue;

NTSTATUS NTAPI ZwOpenKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes)
{
    OpenKeys++;
    *KeyHandle = (HANDLE)0x1234;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    OpenKeys--;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryValueKey(HANDLE KeyHandle, PUNICODE_STRING ValueName,
                               KEY_VALUE_INFORMATION_CLASS KeyValueInformationClass, PVOID KeyValueInformation,
                               ULONG Length, PULONG ResultLength)
{
    ULONG Needed = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + ValueLength;
    PKEY_VALUE_PARTIAL_INFORMATION Info = KeyValueInformation;

    if (!ValueData)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    *ResultLength = Needed;
    if (Length < Needed)
        return STATUS_BUFFER_TOO_SMALL;
    Info->Type = ValueType;
    Info->DataLength = ValueLength;
    memcpy(Info->Data, ValueData, ValueLength);
    if (Length >= Needed + sizeof(AfterValue))
        memcpy(Info->Data + ValueLength, &AfterValue, sizeof(AfterValue));
    return STATUS_SUCCESS;
}

static VOID CheckName(PCSTR What, PCWSTR Value, ULONG Length, PCWSTR Expected)
{
    static const WCHAR After[] = { UNICODE_NULL, L'X' };
    UNICODE_STRING Service = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Wdf01000");
    USHORT Size = Expected ? (USHORT)(wcslen(Expected) * sizeof(WCHAR)) : 0;
    NTSTATUS Status;
    ULONG i;

    ValueType = REG_EXPAND_SZ;
    ValueData = Value;
    ValueLength = Length;
    for (i = 0; i < RTL_NUMBER_OF(After); i++)
    {
        UNICODE_STRING Name = { 0 };
        ULONG Blocks = HostPoolAllocations - HostPoolFrees;

        AfterValue = After[i];
        Status = ServiceReadImageName(&Service, &Name);
        if (Expected)
        {
            HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s, %#x after the value: status %#x", What, After[i], (unsigned)Status);
            HOST_CHECK_MSG(Name.Length == Size && Name.Buffer && !memcmp(Name.Buffer, Expected, min(Size, Name.Length)),
                           "%s, %#x after the value: %u bytes instead of %u", What, After[i], Name.Length, Size);
            HOST_CHECK_MSG(Name.MaximumLength == Size + sizeof(WCHAR) && Name.Buffer &&
                           Name.Buffer[Name.Length / sizeof(WCHAR)] == UNICODE_NULL,
                           "%s, %#x after the value: the name is not terminated", What, After[i]);
        }
        else
        {
            HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "%s, %#x after the value: status %#x", What, After[i], (unsigned)Status);
        }
        if (NT_SUCCESS(Status))
            RtlFreeUnicodeString(&Name);
        HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Blocks && OpenKeys == 0,
                       "%s, %#x after the value: memory or the service key was left behind", What, After[i]);
    }
    AfterValue = UNICODE_NULL;
}

int main(void)
{
    static const WCHAR Path[] = L"\\SystemRoot\\system32\\drivers\\Wdf01000.sys";
    static const WCHAR Expected[] = L"Wdf01000.sys";
    static const ULONG Number = 0x00410042;
    UNICODE_STRING Service = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Wdf01000");
    UNICODE_STRING Name = { 0 };
    NTSTATUS Status;

    ValueType = REG_EXPAND_SZ;
    ValueData = Path;
    ValueLength = sizeof(Path);
    Status = ServiceReadImageName(&Service, &Name);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Name.Length == sizeof(Expected) - sizeof(WCHAR) &&
                   !memcmp(Name.Buffer, Expected, Name.Length) && OpenKeys == 0,
                   "the image name of a service was not read, or its key was left open");
    ValueData = NULL;
    Status = ServiceReadImageName(&Service, &Name);
    HOST_CHECK_MSG(!NT_SUCCESS(Status) && OpenKeys == 0, "the service key stayed open when it had no ImagePath");
    OpenKeys = 0;
    ValueType = REG_DWORD;
    ValueData = &Number;
    ValueLength = sizeof(Number);
    Status = ServiceReadImageName(&Service, &Name);
    HOST_CHECK_MSG(Status == STATUS_OBJECT_TYPE_MISMATCH && OpenKeys == 0,
                   "an ImagePath that is not a string was taken as a name");

    CheckName("terminated path", Path, sizeof(Path), Expected);
    CheckName("path without a terminator", Path, sizeof(Path) - sizeof(WCHAR), Expected);
    CheckName("name alone", Expected, sizeof(Expected), Expected);
    CheckName("name alone without a terminator", Expected, sizeof(Expected) - sizeof(WCHAR), Expected);
    CheckName("one character", L"a", 2 * sizeof(WCHAR), L"a");
    CheckName("one character without a terminator", L"a", sizeof(WCHAR), L"a");
    CheckName("one character after a backslash", L"\\a", 3 * sizeof(WCHAR), NULL);
    CheckName("nothing after the backslash", L"drivers\\", 9 * sizeof(WCHAR), NULL);
    CheckName("only a terminator", L"", sizeof(WCHAR), NULL);
    CheckName("no data", L"", 0, NULL);
    CheckName("one byte", L"a", 1, NULL);
    return HOST_CHECK_DONE();
}
