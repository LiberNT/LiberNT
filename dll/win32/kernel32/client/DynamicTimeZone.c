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

#ifndef REG_SZ
#define REG_SZ     1
#define REG_BINARY 3
#define REG_DWORD  4
#endif

#define K32_MAX_TIME_ZONE_RULE_YEAR 64536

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
    if (Information->Type != Type || Information->DataLength > Size)
        return STATUS_OBJECT_TYPE_MISMATCH;

    RtlZeroMemory(Buffer, Size);
    RtlCopyMemory(Buffer, Information->Data, Information->DataLength);
    return STATUS_SUCCESS;
}

static
NTSTATUS
K32QueryDynamicYears(
    _In_ HANDLE Key,
    _Out_ LPDWORD First,
    _Out_ LPDWORD Last)
{
    NTSTATUS Status;

    Status = K32QueryValue(Key, L"FirstEntry", REG_DWORD, First, sizeof(*First));
    if (NT_SUCCESS(Status))
        Status = K32QueryValue(Key, L"LastEntry", REG_DWORD, Last, sizeof(*Last));

    return Status;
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

    if (!KeyName[0])
        return STATUS_OBJECT_NAME_NOT_FOUND;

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

static
VOID
K32QueryTimeZoneName(
    HANDLE Key,
    PCWSTR MuiValue,
    PCWSTR Value,
    PCWSTR SystemDirectory,
    PWSTR Name,
    ULONG Size,
    PCWSTR Fallback)
{
    DWORD Required;

    if (SystemDirectory &&
        RegLoadMUIStringW((HKEY)Key, MuiValue, Name, Size, &Required, 0, SystemDirectory) == ERROR_SUCCESS)
        return;

    if (!NT_SUCCESS(K32QueryValue(Key, Value, REG_SZ, Name, Size)))
        RtlCopyMemory(Name, Fallback, Size);
}

static
VOID
K32UseRecordedOpeningDate(K32_REG_TZI_FORMAT *Data, USHORT RuleYear, USHORT Year)
{
    TIME_FIELDS First = { RuleYear, 1, 1 };
    LARGE_INTEGER Time;
    SYSTEMTIME *Dates[] = { &Data->StandardDate, &Data->DaylightDate };
    ULONG i;

    if (Data->StandardDate.wMonth != 1 && Data->DaylightDate.wMonth != 1)
        return;

    if (!RtlTimeFieldsToTime(&First, &Time))
        return;
    RtlTimeToTimeFields(&Time, &First);

    for (i = 0; i < ARRAYSIZE(Dates); i++)
    {
        SYSTEMTIME *Date = Dates[i];

        if (!Date->wYear && Date->wMonth == 1 && Date->wDay == 1 &&
            Date->wDayOfWeek == First.Weekday && !Date->wHour && !Date->wMinute &&
            !Date->wSecond && !Date->wMilliseconds)
        {
            Date->wYear = Year;
        }
    }
}

BOOL
BaseGetTimeZoneInformationForYear(
    _In_ USHORT wYear,
    _In_opt_ CONST DYNAMIC_TIME_ZONE_INFORMATION *pdtzi,
    _Out_ LPTIME_ZONE_INFORMATION ptzi,
    _In_ BOOL ForConversion)
{
    DYNAMIC_TIME_ZONE_INFORMATION DynamicTimeZoneInformation;
    K32_REG_TZI_FORMAT Data;
    WCHAR Year[16];
    HANDLE Key;
    HANDLE DynamicKey = NULL;
    UNICODE_STRING DynamicName = RTL_CONSTANT_STRING(L"Dynamic DST");
    OBJECT_ATTRIBUTES ObjectAttributes;
    NTSTATUS Status;

    if (!ptzi)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (!pdtzi)
    {
        if (GetDynamicTimeZoneInformation(&DynamicTimeZoneInformation) == TIME_ZONE_ID_INVALID)
            return FALSE;
        pdtzi = &DynamicTimeZoneInformation;
    }

    Status = K32OpenTimeZoneKey(pdtzi->TimeZoneKeyName, &Key);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    RtlZeroMemory(ptzi, sizeof(*ptzi));
    if (!ForConversion)
    {
        WCHAR Directory[MAX_PATH];
        DWORD LastError = GetLastError();
        UINT Length = GetSystemDirectoryW(Directory, ARRAYSIZE(Directory));
        PCWSTR SystemDirectory = Length && Length < ARRAYSIZE(Directory) ? Directory : NULL;

        K32QueryTimeZoneName(Key, L"MUI_Std", L"Std", SystemDirectory, ptzi->StandardName,
                             sizeof(ptzi->StandardName), pdtzi->StandardName);
        K32QueryTimeZoneName(Key, L"MUI_Dlt", L"Dlt", SystemDirectory, ptzi->DaylightName,
                             sizeof(ptzi->DaylightName), pdtzi->DaylightName);
        SetLastError(LastError);
    }

    Status = STATUS_OBJECT_NAME_NOT_FOUND;
    if (!pdtzi->DynamicDaylightTimeDisabled)
    {
        InitializeObjectAttributes(&ObjectAttributes, &DynamicName, OBJ_CASE_INSENSITIVE, Key, NULL);
        if (NT_SUCCESS(NtOpenKey(&DynamicKey, KEY_QUERY_VALUE, &ObjectAttributes)))
        {
            DWORD First, Last;
            DWORD RuleYear = wYear;

            if (NT_SUCCESS(K32QueryDynamicYears(DynamicKey, &First, &Last)) &&
                First && First <= Last && Last <= MAXUSHORT)
            {
                if (RuleYear > K32_MAX_TIME_ZONE_RULE_YEAR)
                    RuleYear = First;
                else
                    RuleYear = min(max(RuleYear, First), Last);
            }

            if (NT_SUCCESS(RtlStringCchPrintfW(Year, RTL_NUMBER_OF(Year), L"%lu", RuleYear)))
            {
                Status = K32QueryValue(DynamicKey, Year, REG_BINARY, &Data, sizeof(Data));
                if (NT_SUCCESS(Status) && ForConversion && wYear < RuleYear)
                    K32UseRecordedOpeningDate(&Data, RuleYear, wYear);
            }
            NtClose(DynamicKey);
        }
    }

    if (!NT_SUCCESS(Status))
        Status = K32QueryValue(Key, L"TZI", REG_BINARY, &Data, sizeof(Data));
    NtClose(Key);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    ptzi->Bias = Data.Bias;
    ptzi->StandardBias = Data.StandardBias;
    ptzi->DaylightBias = Data.DaylightBias;
    ptzi->StandardDate = Data.StandardDate;
    ptzi->DaylightDate = Data.DaylightDate;
    return TRUE;
}

BOOL
WINAPI
GetTimeZoneInformationForYear(
    _In_ USHORT wYear,
    _In_opt_ PDYNAMIC_TIME_ZONE_INFORMATION pdtzi,
    _Out_ LPTIME_ZONE_INFORMATION ptzi)
{
    return BaseGetTimeZoneInformationForYear(wYear, pdtzi, ptzi, FALSE);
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

    Status = K32QueryDynamicYears(DynamicKey, &First, &Last);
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
