/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Dynamic time zone information
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "k32_api.h"
#include <ndk/cmfuncs.h>
#include <ntstrsafe.h>
#include <winreg.h>

typedef struct _K32_REG_TZI_FORMAT
{
    LONG Bias;
    LONG StandardBias;
    LONG DaylightBias;
    SYSTEMTIME StandardDate;
    SYSTEMTIME DaylightDate;
} K32_REG_TZI_FORMAT, *PK32_REG_TZI_FORMAT;

static
NTSTATUS
K32QueryValue(
    _In_ HANDLE Key,
    _In_ PCWSTR Name,
    _In_ ULONG Type,
    _Out_writes_bytes_(Size) PVOID Buffer,
    _In_ ULONG Size)
{
    UCHAR ValueBuffer[FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + 512];
    PKEY_VALUE_PARTIAL_INFORMATION Information = (PKEY_VALUE_PARTIAL_INFORMATION)ValueBuffer;
    UNICODE_STRING ValueName;
    ULONG ResultLength;
    NTSTATUS Status;

    RtlInitUnicodeString(&ValueName, Name);
    Status = NtQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Information, sizeof(ValueBuffer), &ResultLength);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Type != REG_NONE && Information->Type != Type)
        return STATUS_OBJECT_TYPE_MISMATCH;
    if (Information->DataLength > Size)
        return STATUS_BUFFER_OVERFLOW;

    RtlZeroMemory(Buffer, Size);
    RtlCopyMemory(Buffer, Information->Data, Information->DataLength);
    return STATUS_SUCCESS;
}

static
NTSTATUS
K32OpenTimeZoneKey(
    _In_ PCWSTR KeyName,
    _Out_ PHANDLE Key)
{
    WCHAR KeyPath[512];
    UNICODE_STRING KeyPathString;
    OBJECT_ATTRIBUTES ObjectAttributes;
    NTSTATUS Status;

    Status = RtlStringCchPrintfW(KeyPath, RTL_NUMBER_OF(KeyPath), L"\\Registry\\Machine\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Time Zones\\%s", KeyName);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlInitUnicodeString(&KeyPathString, KeyPath);
    InitializeObjectAttributes(&ObjectAttributes, &KeyPathString, OBJ_CASE_INSENSITIVE, NULL, NULL);
    return NtOpenKey(Key, KEY_QUERY_VALUE, &ObjectAttributes);
}

static
VOID
K32QueryDynamicSettings(
    _Out_writes_z_(Length) LPWSTR KeyName,
    _In_ DWORD Length,
    _Out_ PBOOLEAN Disabled)
{
    UNICODE_STRING KeyPath = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Control\\TimeZoneInformation");
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE Key;
    ULONG Value = 0;

    KeyName[0] = UNICODE_NULL;
    *Disabled = FALSE;
    InitializeObjectAttributes(&ObjectAttributes, &KeyPath, OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(NtOpenKey(&Key, KEY_QUERY_VALUE, &ObjectAttributes)))
        return;

    (VOID)K32QueryValue(Key, L"TimeZoneKeyName", REG_SZ, KeyName, Length * sizeof(WCHAR));
    if (NT_SUCCESS(K32QueryValue(Key, L"DynamicDaylightTimeDisabled", REG_DWORD, &Value, sizeof(Value))))
        *Disabled = Value != 0;

    NtClose(Key);
}

DWORD
WINAPI
GetDynamicTimeZoneInformation(
    _Out_ PDYNAMIC_TIME_ZONE_INFORMATION pTimeZoneInformation)
{
    TIME_ZONE_INFORMATION TimeZoneInformation;
    DWORD Result;

    if (!pTimeZoneInformation)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return TIME_ZONE_ID_INVALID;
    }

    Result = GetTimeZoneInformation(&TimeZoneInformation);
    if (Result == TIME_ZONE_ID_INVALID)
        return Result;

    RtlZeroMemory(pTimeZoneInformation, sizeof(*pTimeZoneInformation));
    pTimeZoneInformation->Bias = TimeZoneInformation.Bias;
    RtlCopyMemory(pTimeZoneInformation->StandardName, TimeZoneInformation.StandardName, sizeof(TimeZoneInformation.StandardName));
    pTimeZoneInformation->StandardDate = TimeZoneInformation.StandardDate;
    pTimeZoneInformation->StandardBias = TimeZoneInformation.StandardBias;
    RtlCopyMemory(pTimeZoneInformation->DaylightName, TimeZoneInformation.DaylightName, sizeof(TimeZoneInformation.DaylightName));
    pTimeZoneInformation->DaylightDate = TimeZoneInformation.DaylightDate;
    pTimeZoneInformation->DaylightBias = TimeZoneInformation.DaylightBias;

    K32QueryDynamicSettings(pTimeZoneInformation->TimeZoneKeyName, RTL_NUMBER_OF(pTimeZoneInformation->TimeZoneKeyName), &pTimeZoneInformation->DynamicDaylightTimeDisabled);
    if (pTimeZoneInformation->TimeZoneKeyName[0] == UNICODE_NULL)
    {
        RtlCopyMemory(pTimeZoneInformation->TimeZoneKeyName, TimeZoneInformation.StandardName, sizeof(TimeZoneInformation.StandardName));
    }

    return Result;
}

/* The names of a zone come from its resource strings, or are the values themselves when their file is missing */
static
LONG
K32QueryZoneName(
    _In_ HANDLE Key,
    _In_ PCWSTR ValueName,
    _Out_writes_z_(Length) PWSTR Name,
    _In_ DWORD Length)
{
    WCHAR Value[MAX_PATH], SystemDirectory[MAX_PATH];
    PCWSTR BaseDirectory = NULL;
    DWORD Size = 0;
    NTSTATUS Status;
    LONG Error;

    Status = K32QueryValue(Key, ValueName, REG_NONE, Value, sizeof(Value) - sizeof(WCHAR));
    if (!NT_SUCCESS(Status))
        return RtlNtStatusToDosError(Status);
    Value[RTL_NUMBER_OF(Value) - 1] = UNICODE_NULL;

    if (Value[0] == L'@')
    {
        if (!wcschr(Value, L'\\') && GetSystemDirectoryW(SystemDirectory, RTL_NUMBER_OF(SystemDirectory)))
            BaseDirectory = SystemDirectory;
        Error = RegLoadMUIStringW(Key, ValueName, Name, Length * sizeof(WCHAR), &Size, 0, BaseDirectory);
        if (Error == ERROR_SUCCESS)
            return ERROR_SUCCESS;
        Name[0] = UNICODE_NULL;
        SetLastError(Error);
        if (Error == ERROR_RESOURCE_NAME_NOT_FOUND)
            return ERROR_SUCCESS;
    }
    return NT_SUCCESS(RtlStringCchCopyW(Name, Length, Value)) ? ERROR_SUCCESS : ERROR_MORE_DATA;
}

/* A year outside the range of the yearly rules has the rules of the nearest one in it */
static
BOOL
K32QueryRulesOfYear(
    _In_ HANDLE Key,
    _In_ USHORT Year,
    _Out_ PK32_REG_TZI_FORMAT Data)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"Dynamic DST");
    OBJECT_ATTRIBUTES ObjectAttributes;
    ULONG First, Last;
    WCHAR YearName[16];
    HANDLE DynamicKey;
    NTSTATUS Status;

    InitializeObjectAttributes(&ObjectAttributes, &Name, OBJ_CASE_INSENSITIVE, Key, NULL);
    if (!NT_SUCCESS(NtOpenKey(&DynamicKey, KEY_QUERY_VALUE, &ObjectAttributes)))
        return FALSE;

    Status = K32QueryValue(DynamicKey, L"FirstEntry", REG_DWORD, &First, sizeof(First));
    if (NT_SUCCESS(Status))
        Status = K32QueryValue(DynamicKey, L"LastEntry", REG_DWORD, &Last, sizeof(Last));
    if (NT_SUCCESS(Status))
        Status = RtlStringCchPrintfW(YearName, RTL_NUMBER_OF(YearName), L"%lu", Year > Last ? Last : max(Year, First));
    if (NT_SUCCESS(Status))
        Status = K32QueryValue(DynamicKey, YearName, REG_NONE, Data, sizeof(*Data));
    NtClose(DynamicKey);
    return NT_SUCCESS(Status);
}

BOOL
WINAPI
GetTimeZoneInformationForYear(
    _In_ USHORT wYear,
    _In_opt_ PDYNAMIC_TIME_ZONE_INFORMATION pdtzi,
    _Out_ LPTIME_ZONE_INFORMATION ptzi)
{
    DYNAMIC_TIME_ZONE_INFORMATION Current;
    TIME_ZONE_INFORMATION Zone;
    K32_REG_TZI_FORMAT Data;
    NTSTATUS Status;
    HANDLE Key;
    LONG Error;

    if (!ptzi)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!pdtzi)
    {
        if (GetDynamicTimeZoneInformation(&Current) == TIME_ZONE_ID_INVALID)
            return FALSE;
        pdtzi = &Current;
    }
    if (!pdtzi->TimeZoneKeyName[0] ||
        wcsnlen(pdtzi->TimeZoneKeyName, RTL_NUMBER_OF(pdtzi->TimeZoneKeyName)) == RTL_NUMBER_OF(pdtzi->TimeZoneKeyName))
    {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return FALSE;
    }

    Status = K32OpenTimeZoneKey(pdtzi->TimeZoneKeyName, &Key);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    RtlZeroMemory(&Zone, sizeof(Zone));
    Error = K32QueryZoneName(Key, L"MUI_Std", Zone.StandardName, RTL_NUMBER_OF(Zone.StandardName));
    if (Error == ERROR_SUCCESS)
        Error = K32QueryZoneName(Key, L"MUI_Dlt", Zone.DaylightName, RTL_NUMBER_OF(Zone.DaylightName));
    if (Error == ERROR_SUCCESS && (pdtzi->DynamicDaylightTimeDisabled || !K32QueryRulesOfYear(Key, wYear, &Data)))
    {
        Status = K32QueryValue(Key, L"TZI", REG_NONE, &Data, sizeof(Data));
        if (!NT_SUCCESS(Status))
            Error = RtlNtStatusToDosError(Status);
    }
    NtClose(Key);
    if (Error != ERROR_SUCCESS)
    {
        SetLastError(Error);
        return FALSE;
    }

    Zone.Bias = Data.Bias;
    Zone.StandardBias = Data.StandardBias;
    Zone.DaylightBias = Data.DaylightBias;
    Zone.StandardDate = Data.StandardDate;
    Zone.DaylightDate = Data.DaylightDate;
    *ptzi = Zone;
    return TRUE;
}

DWORD
WINAPI
GetDynamicTimeZoneInformationEffectiveYears(
    _In_ CONST DYNAMIC_TIME_ZONE_INFORMATION *lpTimeZoneInformation,
    _Out_ LPDWORD FirstYear,
    _Out_ LPDWORD LastYear)
{
    UNICODE_STRING DynamicName = RTL_CONSTANT_STRING(L"Dynamic DST");
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE Key;
    HANDLE DynamicKey;
    DWORD First;
    DWORD Last;
    NTSTATUS Status;

    if (!lpTimeZoneInformation || !FirstYear || !LastYear)
        return ERROR_INVALID_PARAMETER;

    Status = K32OpenTimeZoneKey(lpTimeZoneInformation->TimeZoneKeyName, &Key);
    if (!NT_SUCCESS(Status))
        return ERROR_FILE_NOT_FOUND;

    InitializeObjectAttributes(&ObjectAttributes, &DynamicName, OBJ_CASE_INSENSITIVE, Key, NULL);
    Status = NtOpenKey(&DynamicKey, KEY_QUERY_VALUE, &ObjectAttributes);
    NtClose(Key);
    if (!NT_SUCCESS(Status))
        return ERROR_FILE_NOT_FOUND;

    Status = K32QueryValue(DynamicKey, L"FirstEntry", REG_DWORD, &First, sizeof(First));
    if (NT_SUCCESS(Status))
        Status = K32QueryValue(DynamicKey, L"LastEntry", REG_DWORD, &Last, sizeof(Last));
    NtClose(DynamicKey);
    if (!NT_SUCCESS(Status))
        return ERROR_FILE_NOT_FOUND;

    *FirstYear = First;
    *LastYear = Last;
    return ERROR_SUCCESS;
}

BOOL
WINAPI
SetDynamicTimeZoneInformation(
    _In_ CONST DYNAMIC_TIME_ZONE_INFORMATION *lpTimeZoneInformation)
{
    TIME_ZONE_INFORMATION TimeZoneInformation;
    HANDLE Key;
    NTSTATUS Status;
    ULONG Disabled;
    SIZE_T KeyNameLength;

    if (!lpTimeZoneInformation)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (!lpTimeZoneInformation->TimeZoneKeyName[0])
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Status = K32OpenTimeZoneKey(lpTimeZoneInformation->TimeZoneKeyName, &Key);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    NtClose(Key);

    RtlZeroMemory(&TimeZoneInformation, sizeof(TimeZoneInformation));
    TimeZoneInformation.Bias = lpTimeZoneInformation->Bias;
    RtlCopyMemory(TimeZoneInformation.StandardName, lpTimeZoneInformation->StandardName, sizeof(TimeZoneInformation.StandardName));
    TimeZoneInformation.StandardDate = lpTimeZoneInformation->StandardDate;
    TimeZoneInformation.StandardBias = lpTimeZoneInformation->StandardBias;
    RtlCopyMemory(TimeZoneInformation.DaylightName, lpTimeZoneInformation->DaylightName, sizeof(TimeZoneInformation.DaylightName));
    TimeZoneInformation.DaylightDate = lpTimeZoneInformation->DaylightDate;
    TimeZoneInformation.DaylightBias = lpTimeZoneInformation->DaylightBias;

    if (!SetTimeZoneInformation(&TimeZoneInformation))
        return FALSE;

    KeyNameLength = (wcslen(lpTimeZoneInformation->TimeZoneKeyName) + 1) * sizeof(WCHAR);
    Status = RtlWriteRegistryValue(RTL_REGISTRY_CONTROL, L"TimeZoneInformation", L"TimeZoneKeyName", REG_SZ, (PVOID)lpTimeZoneInformation->TimeZoneKeyName, (ULONG)KeyNameLength);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    Disabled = lpTimeZoneInformation->DynamicDaylightTimeDisabled != FALSE;
    Status = RtlWriteRegistryValue(RTL_REGISTRY_CONTROL, L"TimeZoneInformation", L"DynamicDaylightTimeDisabled", REG_DWORD, &Disabled, sizeof(Disabled));
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    return TRUE;
}
