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

WDFLDR_DIAGS WdfLdrDiags;
static int OpenKeys;
static ULONG ValueType;
static const VOID *ValueData;
static ULONG ValueLength;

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
    return STATUS_SUCCESS;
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
    Status = GetImageName(&Service, &Name);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Name.Length == sizeof(Expected) - sizeof(WCHAR) &&
                   !memcmp(Name.Buffer, Expected, Name.Length) && OpenKeys == 0,
                   "the image name of a service was not read, or its key was left open");
    ValueData = NULL;
    Status = GetImageName(&Service, &Name);
    HOST_CHECK_MSG(!NT_SUCCESS(Status) && OpenKeys == 0, "the service key stayed open when it had no ImagePath");
    OpenKeys = 0;
    ValueType = REG_DWORD;
    ValueData = &Number;
    ValueLength = sizeof(Number);
    Status = GetImageName(&Service, &Name);
    HOST_CHECK_MSG(Status == STATUS_OBJECT_TYPE_MISMATCH && OpenKeys == 0,
                   "an ImagePath that is not a string was taken as a name");
    return HOST_CHECK_DONE();
}
