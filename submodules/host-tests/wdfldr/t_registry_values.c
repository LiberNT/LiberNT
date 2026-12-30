/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The WDF loader reads service names and numbers from the registry exactly as they are stored
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sdk/lib/drivers/wdf/wdfldr/registry.c"
#include <hostrt.h>

#define SERVICES L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\"
#define VERSIONS L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Wdf\\Kmdf\\KmdfLibrary\\Versions"

WDFLDR_DIAGS WdfLdrDiags;
WDF_LDR_GLOBALS WdfLdrGlobals;
static UNICODE_STRING Name = RTL_CONSTANT_STRING(L"Service");
static ULONG OpenKeys, Queries, GrowingQueries;
static BOOLEAN NoVersions;
static ULONG ValueType, ValueLength;
static const VOID *ValueData;
static WCHAR AfterValue;

NTSTATUS NTAPI ZwOpenKey(PHANDLE KeyHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes)
{
    static UNICODE_STRING Versions = RTL_CONSTANT_STRING(VERSIONS), Major = RTL_CONSTANT_STRING(L"1");

    if (ObjectAttributes->RootDirectory)
        HOST_CHECK(RtlEqualUnicodeString(ObjectAttributes->ObjectName, &Major, FALSE));
    else if (!wcsncmp(ObjectAttributes->ObjectName->Buffer, VERSIONS, 60))
        HOST_CHECK(RtlEqualUnicodeString(ObjectAttributes->ObjectName, &Versions, FALSE));
    if (NoVersions)
        return STATUS_OBJECT_NAME_NOT_FOUND;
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
    PKEY_VALUE_PARTIAL_INFORMATION Info = KeyValueInformation;
    ULONG Needed = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + ValueLength;

    Queries++;
    *ResultLength = Needed;
    if (!ValueData)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    if (Length < Needed || (Length && GrowingQueries && GrowingQueries--))
        return STATUS_BUFFER_TOO_SMALL;
    Info->Type = ValueType;
    Info->DataLength = ValueLength;
    memcpy(Info->Data, ValueData, ValueLength);
    if (Length >= Needed + sizeof(AfterValue))
        memcpy(Info->Data + ValueLength, &AfterValue, sizeof(AfterValue));
    return STATUS_SUCCESS;
}

static VOID SetValue(ULONG Type, const VOID *Data, ULONG Length)
{
    ValueType = Type;
    ValueData = Data;
    ValueLength = Length;
}

static VOID CheckPath(PCSTR What, ULONG Type, PCWSTR Value, ULONG Length, NTSTATUS Expected, PCWSTR ExpectedPath)
{
    static const WCHAR After[] = { UNICODE_NULL, L'X' };
    ULONG Blocks = HostPoolAllocations - HostPoolFrees;
    ULONG i;

    SetValue(Type, Value, Length);
    for (i = 0; i < RTL_NUMBER_OF(After); i++)
    {
        PKEY_VALUE_PARTIAL_INFORMATION Info;
        UNICODE_STRING Path = { 0 }, Wanted;
        NTSTATUS Status;

        AfterValue = After[i];
        HOST_CHECK(FxLdrQueryData((HANDLE)1, &Name, WDFLDR_TAG, &Info) == STATUS_SUCCESS);
        Status = BuildServicePath(Info, &Path);
        HOST_CHECK_MSG(Status == Expected, "%s, %#x after the value: status %#x", What, After[i], (unsigned)Status);
        if (ExpectedPath)
        {
            RtlInitUnicodeString(&Wanted, ExpectedPath);
            HOST_CHECK_MSG(RtlEqualUnicodeString(&Path, &Wanted, FALSE), "%s, %#x after the value: a path of %u bytes instead of %u",
                           What, After[i], Path.Length, Wanted.Length);
        }
        else
        {
            HOST_CHECK_MSG(!Path.Buffer && !Path.Length, "%s: a path came back with the failure", What);
        }
        if (Path.Buffer)
            ExFreePoolWithTag(Path.Buffer, WDFLDR_TAG);
        ExFreePoolWithTag(Info, WDFLDR_TAG);
        HOST_CHECK(HostPoolAllocations - HostPoolFrees == Blocks);
    }
    AfterValue = UNICODE_NULL;
}

static VOID CheckVersion(PCSTR What, PCWSTR ExpectedPath)
{
    WDF_BIND_INFO Info = { sizeof(Info), L"KmdfLibrary", { 1, 33, 0 } };
    ULONG Blocks = HostPoolAllocations - HostPoolFrees;
    UNICODE_STRING Path = { 0 }, Wanted;

    RtlInitUnicodeString(&Wanted, ExpectedPath);
    HOST_CHECK(GetVersionServicePath(&Info, &Path) == STATUS_SUCCESS);
    HOST_CHECK_MSG(RtlEqualUnicodeString(&Path, &Wanted, FALSE), "%s: a path of %u bytes instead of %u", What, Path.Length, Wanted.Length);
    if (Path.Buffer)
        ExFreePoolWithTag(Path.Buffer, WDFLDR_TAG);
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Blocks && OpenKeys == 0, "%s: memory or a key was left behind", What);
}

static VOID CheckNumber(ULONG Type, ULONG Stored, ULONG Length, NTSTATUS Expected)
{
    ULONG Value = 0xA5A5A5A5;
    NTSTATUS Status;

    SetValue(Type, &Stored, Length);
    Status = FxLdrQueryUlong((HANDLE)1, &Name, &Value);
    HOST_CHECK_MSG(Status == Expected, "%#x, type %u, %u bytes: status %#x", Stored, Type, Length, (unsigned)Status);
    HOST_CHECK_MSG(Value == (NT_SUCCESS(Expected) ? Stored : 0xA5A5A5A5), "%#x, type %u, %u bytes: read as %#x", Stored, Type, Length, Value);
}

static VOID CheckBootStart(ULONG Start, BOOLEAN Expected)
{
    UNICODE_STRING Service = RTL_CONSTANT_STRING(SERVICES L"Wdf01000");

    SetValue(REG_DWORD, &Start, sizeof(Start));
    HOST_CHECK_MSG(ServiceCheckBootStart(&Service) == Expected, "start type %#x was taken for the wrong kind", Start);
    HOST_CHECK(OpenKeys == 0);
}

int main(void)
{
    static WCHAR Long[0x8000];
    PKEY_VALUE_PARTIAL_INFORMATION Info;
    ULONG i;

    CheckPath("terminated name", REG_SZ, L"Wdf01000", 9 * sizeof(WCHAR), STATUS_SUCCESS, SERVICES L"Wdf01000");
    CheckPath("name without a terminator", REG_SZ, L"Wdf01000", 8 * sizeof(WCHAR), STATUS_SUCCESS, SERVICES L"Wdf01000");
    CheckPath("expandable name", REG_EXPAND_SZ, L"Wdf01000", 9 * sizeof(WCHAR), STATUS_SUCCESS, SERVICES L"Wdf01000");
    CheckPath("one character", REG_SZ, L"a", sizeof(WCHAR), STATUS_SUCCESS, SERVICES L"a");
    CheckPath("only a terminator", REG_SZ, L"", sizeof(WCHAR), STATUS_SUCCESS, SERVICES);
    CheckPath("number", REG_DWORD, L"ab", sizeof(ULONG), STATUS_OBJECT_TYPE_MISMATCH, NULL);
    CheckPath("no data", REG_SZ, L"", 0, STATUS_INVALID_PARAMETER, NULL);
    for (i = 0; i < RTL_NUMBER_OF(Long); i++)
        Long[i] = L'a';
    CheckPath("name of 64 KB", REG_SZ, Long, sizeof(Long), STATUS_INVALID_PARAMETER, NULL);

    SetValue(REG_SZ, L"Wdf01000", 8 * sizeof(WCHAR));
    AfterValue = L'X';
    CheckVersion("registered service", SERVICES L"Wdf01000");
    AfterValue = UNICODE_NULL;
    SetValue(REG_SZ, L"Other", 6 * sizeof(WCHAR));
    CheckVersion("service of another name", SERVICES L"Other");
    SetValue(REG_DWORD, Long, sizeof(ULONG));
    CheckVersion("service that is a number", SERVICES L"Wdf01000");
    ValueData = NULL;
    CheckVersion("version without a service", SERVICES L"Wdf01000");
    NoVersions = TRUE;
    CheckVersion("no versions", SERVICES L"Wdf01000");
    NoVersions = FALSE;

    CheckNumber(REG_DWORD, 0, sizeof(ULONG), STATUS_SUCCESS);
    CheckNumber(REG_DWORD, 0xFF, sizeof(ULONG), STATUS_SUCCESS);
    CheckNumber(REG_DWORD, 0x100, sizeof(ULONG), STATUS_SUCCESS);
    CheckNumber(REG_DWORD, 0x12345678, sizeof(ULONG), STATUS_SUCCESS);
    CheckNumber(REG_DWORD, 1, sizeof(USHORT), STATUS_INVALID_BUFFER_SIZE);
    CheckNumber(REG_BINARY, 1, sizeof(ULONG), STATUS_INVALID_BUFFER_SIZE);
    CheckBootStart(0, TRUE);
    CheckBootStart(3, FALSE);
    CheckBootStart(0x100, FALSE);

    SetValue(REG_SZ, L"Wdf01000", 9 * sizeof(WCHAR));
    Queries = 0;
    GrowingQueries = 2;
    HOST_CHECK(FxLdrQueryData((HANDLE)1, &Name, WDFLDR_TAG, &Info) == STATUS_SUCCESS && Queries == 6);
    ExFreePoolWithTag(Info, WDFLDR_TAG);
    HostPoolFailAfter = 0;
    HOST_CHECK(FxLdrQueryData((HANDLE)1, &Name, WDFLDR_TAG, &Info) == STATUS_INSUFFICIENT_RESOURCES && !Info);
    HostPoolFailAfter = -1;
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
