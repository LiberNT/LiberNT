/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Dynamic time zone information
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "k32_api.h"
#include <ndk/cmfuncs.h>
#include <ndk/exfuncs.h>
#include <ntstrsafe.h>
#include <winreg.h>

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

DWORD
WINAPI
GetDynamicTimeZoneInformation(
    _Out_ PDYNAMIC_TIME_ZONE_INFORMATION pTimeZoneInformation)
{
    RTL_DYNAMIC_TIME_ZONE_INFORMATION Native;
    TIME_ZONE_INFORMATION Zone;
    NTSTATUS Status;

    if (!pTimeZoneInformation)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return TIME_ZONE_ID_INVALID;
    }

    Status = RtlQueryDynamicTimeZoneInformation(&Native);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return TIME_ZONE_ID_INVALID;
    }

    C_ASSERT(sizeof(Native) == sizeof(*pTimeZoneInformation));
    C_ASSERT(FIELD_OFFSET(RTL_DYNAMIC_TIME_ZONE_INFORMATION, TimeZoneKeyName) ==
             FIELD_OFFSET(DYNAMIC_TIME_ZONE_INFORMATION, TimeZoneKeyName));
    C_ASSERT(sizeof(Zone) == FIELD_OFFSET(DYNAMIC_TIME_ZONE_INFORMATION, TimeZoneKeyName));

    RtlCopyMemory(pTimeZoneInformation, &Native, sizeof(Native));
    pTimeZoneInformation->StandardDate = (SYSTEMTIME){
        Native.StandardDate.Year, Native.StandardDate.Month, Native.StandardDate.Weekday,
        Native.StandardDate.Day, Native.StandardDate.Hour, Native.StandardDate.Minute,
        Native.StandardDate.Second, Native.StandardDate.Milliseconds
    };
    pTimeZoneInformation->DaylightDate = (SYSTEMTIME){
        Native.DaylightDate.Year, Native.DaylightDate.Month, Native.DaylightDate.Weekday,
        Native.DaylightDate.Day, Native.DaylightDate.Hour, Native.DaylightDate.Minute,
        Native.DaylightDate.Second, Native.DaylightDate.Milliseconds
    };

    RtlCopyMemory(&Zone, pTimeZoneInformation, sizeof(Zone));
    return BaseTimeZoneId(&Zone);
}

static
NTSTATUS
K32QueryZoneName(
    _In_ HANDLE Key,
    _In_ PCWSTR MuiValue,
    _In_ PCWSTR PlainValue,
    _In_opt_ PCWSTR SystemDirectory,
    _Out_writes_bytes_(Size) PWSTR Name,
    _In_ ULONG Size)
{
    WCHAR Value[MAX_PATH];
    PCWSTR BaseDirectory;
    DWORD Required;
    NTSTATUS Status;

    Status = K32QueryValue(Key, MuiValue, REG_NONE, Value, sizeof(Value) - sizeof(WCHAR));
    if (NT_SUCCESS(Status))
    {
        Value[RTL_NUMBER_OF(Value) - 1] = UNICODE_NULL;
        BaseDirectory = wcschr(Value, L'\\') ? NULL : SystemDirectory;
        if (Value[0] == L'@' &&
            RegLoadMUIStringW((HKEY)Key, MuiValue, Name, Size, &Required, 0, BaseDirectory) == ERROR_SUCCESS)
        {
            return STATUS_SUCCESS;
        }
        if (Value[0] != L'@' &&
            NT_SUCCESS(RtlStringCchCopyW(Name, Size / sizeof(WCHAR), Value)))
        {
            return STATUS_SUCCESS;
        }
    }

    Status = K32QueryValue(Key, PlainValue, REG_SZ, Name, Size);
    if (NT_SUCCESS(Status))
        return STATUS_SUCCESS;

    Name[0] = UNICODE_NULL;
    return STATUS_OBJECT_NAME_NOT_FOUND;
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

static
NTSTATUS
K32QueryDynamicTimeZoneRule(
    _In_ HANDLE Key,
    _In_ USHORT Year,
    _Out_ PK32_REG_TZI_FORMAT Data,
    _Out_ PUSHORT RecordedYear)
{
    WCHAR YearName[16];
    UNICODE_STRING DynamicName = RTL_CONSTANT_STRING(L"Dynamic DST");
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE DynamicKey;
    DWORD First, Last, RuleYear = Year;
    NTSTATUS Status;

    InitializeObjectAttributes(&ObjectAttributes, &DynamicName, OBJ_CASE_INSENSITIVE, Key, NULL);
    Status = NtOpenKey(&DynamicKey, KEY_QUERY_VALUE, &ObjectAttributes);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = K32QueryDynamicYears(DynamicKey, &First, &Last);
    if (!NT_SUCCESS(Status))
    {
        NtClose(DynamicKey);
        return Status;
    }

    if (First && First <= Last && Last <= MAXUSHORT)
    {
        if (RuleYear > K32_MAX_TIME_ZONE_RULE_YEAR)
            RuleYear = First;
        else
            RuleYear = min(max(RuleYear, First), Last);
    }
    else
    {
        RuleYear = Year > Last ? Last : max((DWORD)Year, First);
    }

    Status = RtlStringCchPrintfW(YearName, RTL_NUMBER_OF(YearName), L"%lu", RuleYear);
    if (NT_SUCCESS(Status))
        Status = K32QueryValue(DynamicKey, YearName, REG_BINARY, Data, sizeof(*Data));
    NtClose(DynamicKey);

    *RecordedYear = RuleYear;
    return Status;
}

BOOL
BaseGetTimeZoneInformationForYear(
    _In_ USHORT wYear,
    _In_opt_ CONST DYNAMIC_TIME_ZONE_INFORMATION *pdtzi,
    _Out_ LPTIME_ZONE_INFORMATION ptzi,
    _In_ BOOL ForConversion)
{
    DYNAMIC_TIME_ZONE_INFORMATION Current;
    const DYNAMIC_TIME_ZONE_INFORMATION *Active = NULL;
    TIME_ZONE_INFORMATION Zone;
    K32_REG_TZI_FORMAT Data;
    USHORT RecordedYear;
    HANDLE Key;
    NTSTATUS Status;

    C_ASSERT(sizeof(*ptzi) == FIELD_OFFSET(DYNAMIC_TIME_ZONE_INFORMATION, TimeZoneKeyName));

    if (!ptzi)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (!pdtzi)
    {
        if (GetDynamicTimeZoneInformation(&Current) == TIME_ZONE_ID_INVALID)
            return FALSE;
        Active = pdtzi = &Current;
        if (Current.DynamicDaylightTimeDisabled)
        {
            RtlCopyMemory(ptzi, Active, sizeof(*ptzi));
            return TRUE;
        }
    }

    if ((!pdtzi->TimeZoneKeyName[0] && !Active) ||
        wcsnlen(pdtzi->TimeZoneKeyName, RTL_NUMBER_OF(pdtzi->TimeZoneKeyName)) == RTL_NUMBER_OF(pdtzi->TimeZoneKeyName))
    {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return FALSE;
    }

    Status = K32OpenTimeZoneKey(pdtzi->TimeZoneKeyName, &Key);
    if (!NT_SUCCESS(Status))
    {
        if (Active && (Status == STATUS_OBJECT_NAME_NOT_FOUND || Status == STATUS_OBJECT_PATH_NOT_FOUND))
        {
            RtlCopyMemory(ptzi, Active, sizeof(*ptzi));
            return TRUE;
        }

        BaseSetLastNTError(Status);
        return FALSE;
    }

    Status = STATUS_OBJECT_NAME_NOT_FOUND;
    if (!pdtzi->DynamicDaylightTimeDisabled)
    {
        Status = K32QueryDynamicTimeZoneRule(Key, wYear, &Data, &RecordedYear);
        if (NT_SUCCESS(Status) && ForConversion && wYear < RecordedYear)
            K32UseRecordedOpeningDate(&Data, RecordedYear, wYear);

        if (!Active && (!ForConversion || !NT_SUCCESS(Status)))
        {
            DWORD LastError = GetLastError();

            if (GetDynamicTimeZoneInformation(&Current) != TIME_ZONE_ID_INVALID &&
                (!Current.DynamicDaylightTimeDisabled || !NT_SUCCESS(Status)) &&
                !wcscmp(Current.TimeZoneKeyName, pdtzi->TimeZoneKeyName))
            {
                Active = &Current;
            }

            SetLastError(LastError);
        }
    }

    if (Active)
    {
        RtlCopyMemory(&Zone, Active, sizeof(Zone));
    }
    else
    {
        WCHAR Directory[MAX_PATH];
        DWORD LastError = GetLastError();
        UINT Length = GetSystemDirectoryW(Directory, ARRAYSIZE(Directory));
        PCWSTR SystemDirectory = Length && Length < ARRAYSIZE(Directory) ? Directory : NULL;
        NTSTATUS NameStatus;

        RtlZeroMemory(&Zone, sizeof(Zone));
        NameStatus = K32QueryZoneName(Key, L"MUI_Std", L"Std", SystemDirectory,
                                      Zone.StandardName, sizeof(Zone.StandardName));
        if (NT_SUCCESS(NameStatus))
        {
            NameStatus = K32QueryZoneName(Key, L"MUI_Dlt", L"Dlt", SystemDirectory,
                                          Zone.DaylightName, sizeof(Zone.DaylightName));
        }
        SetLastError(LastError);
        if (!NT_SUCCESS(NameStatus))
        {
            NtClose(Key);
            BaseSetLastNTError(NameStatus);
            return FALSE;
        }

        if (!NT_SUCCESS(Status))
            Status = K32QueryValue(Key, L"TZI", REG_BINARY, &Data, sizeof(Data));
    }

    NtClose(Key);
    if (!NT_SUCCESS(Status))
    {
        if (Active)
        {
            *ptzi = Zone;
            return TRUE;
        }

        BaseSetLastNTError(Status);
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
    if (!lpTimeZoneInformation->TimeZoneKeyName[0] ||
        wcsnlen(lpTimeZoneInformation->TimeZoneKeyName, RTL_NUMBER_OF(lpTimeZoneInformation->TimeZoneKeyName)) ==
            RTL_NUMBER_OF(lpTimeZoneInformation->TimeZoneKeyName))
    {
        return ERROR_FILE_NOT_FOUND;
    }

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
    RTL_DYNAMIC_TIME_ZONE_INFORMATION Native;
    NTSTATUS Status;

    if (!lpTimeZoneInformation)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    RtlCopyMemory(&Native, lpTimeZoneInformation, sizeof(Native));
    Native.StandardDate = (TIME_FIELDS){
        lpTimeZoneInformation->StandardDate.wYear, lpTimeZoneInformation->StandardDate.wMonth,
        lpTimeZoneInformation->StandardDate.wDay, lpTimeZoneInformation->StandardDate.wHour,
        lpTimeZoneInformation->StandardDate.wMinute, lpTimeZoneInformation->StandardDate.wSecond,
        lpTimeZoneInformation->StandardDate.wMilliseconds, lpTimeZoneInformation->StandardDate.wDayOfWeek
    };
    Native.DaylightDate = (TIME_FIELDS){
        lpTimeZoneInformation->DaylightDate.wYear, lpTimeZoneInformation->DaylightDate.wMonth,
        lpTimeZoneInformation->DaylightDate.wDay, lpTimeZoneInformation->DaylightDate.wHour,
        lpTimeZoneInformation->DaylightDate.wMinute, lpTimeZoneInformation->DaylightDate.wSecond,
        lpTimeZoneInformation->DaylightDate.wMilliseconds, lpTimeZoneInformation->DaylightDate.wDayOfWeek
    };

    Status = NtSetSystemInformation(SystemDynamicTimeZoneInformation, &Native, sizeof(Native));
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }

    return TRUE;
}
