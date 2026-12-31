/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The time zone and conversions between local and universal time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

#define MINUTE 600000000LL
#define DAY (24 * 60 * MINUTE)

/* The conversions with yearly rules end before the last year of the file time, and to local time a day earlier */
#define LAST_YEAR 30827

/* Gives the local time at which a change happens in a year */
static BOOL
BasepTransitionTime(
    _In_ const SYSTEMTIME *Date,
    _In_ USHORT Year,
    _Out_ PLONGLONG Time)
{
    TIME_FIELDS Fields = { Year, Date->wMonth, 1, Date->wHour, Date->wMinute, Date->wSecond, Date->wMilliseconds, 0 };
    LARGE_INTEGER Local;
    ULONG Day;

    if (Date->wYear)
    {
        Fields.Year = Date->wYear;
        Fields.Day = Date->wDay;
        if (!RtlTimeFieldsToTime(&Fields, &Local))
            return FALSE;
        *Time = Local.QuadPart;
        return TRUE;
    }

    /* The day is the occurrence of a day of the week in the month, where 5 is the last one */
    if (!Date->wDay || Date->wDay > 5 || !RtlTimeFieldsToTime(&Fields, &Local))
        return FALSE;
    RtlTimeToTimeFields(&Local, &Fields);
    Day = 1 + (Date->wDayOfWeek + 7 - Fields.Weekday) % 7 + (Date->wDay - 1) * 7;
    Local.QuadPart += (Day - 1) * DAY;
    RtlTimeToTimeFields(&Local, &Fields);
    if (Fields.Month != (CSHORT)Date->wMonth)
        Local.QuadPart -= 7 * DAY;
    *Time = Local.QuadPart;
    return TRUE;
}

/* Tells which bias counts at a universal time, or at a local time that is compared as it stands */
static DWORD
BasepZoneIdAt(
    _In_ const TIME_ZONE_INFORMATION *Zone,
    _In_ LONGLONG Time,
    _In_ BOOLEAN IsLocal)
{
    LONGLONG Daylight, Standard;
    LARGE_INTEGER Local;
    TIME_FIELDS Fields;
    BOOL IsDaylight;

    if (!Zone->StandardDate.wMonth || !Zone->DaylightDate.wMonth)
        return TIME_ZONE_ID_UNKNOWN;

    Local.QuadPart = IsLocal ? Time : Time - (Zone->Bias + Zone->StandardBias) * MINUTE;
    if (Local.QuadPart < 0)
        Local.QuadPart = 0;
    RtlTimeToTimeFields(&Local, &Fields);
    if (!BasepTransitionTime(&Zone->DaylightDate, Fields.Year, &Daylight) ||
        !BasepTransitionTime(&Zone->StandardDate, Fields.Year, &Standard))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return TIME_ZONE_ID_INVALID;
    }

    /* A change is given in the local time that counts until then */
    if (!IsLocal)
    {
        Daylight += (Zone->Bias + Zone->StandardBias) * MINUTE;
        Standard += (Zone->Bias + Zone->DaylightBias) * MINUTE;
    }
    if (Daylight < Standard)
        IsDaylight = Time >= Daylight && Time < Standard;
    else
        IsDaylight = Time >= Daylight || Time < Standard;
    return IsDaylight ? TIME_ZONE_ID_DAYLIGHT : TIME_ZONE_ID_STANDARD;
}

static LONGLONG
BasepZoneBias(
    _In_ const TIME_ZONE_INFORMATION *Zone,
    _In_ DWORD ZoneId)
{
    LONG Bias = Zone->Bias;

    ASSERT(ZoneId != TIME_ZONE_ID_INVALID);
    if (ZoneId == TIME_ZONE_ID_STANDARD)
        Bias += Zone->StandardBias;
    else if (ZoneId == TIME_ZONE_ID_DAYLIGHT)
        Bias += Zone->DaylightBias;
    return Bias * MINUTE;
}

/* The kernel and the registry keep the dates as time fields, in another order than a system time */
static SYSTEMTIME
BasepDateFromFields(
    _In_ const TIME_FIELDS *Fields)
{
    SYSTEMTIME Date =
    {
        Fields->Year, Fields->Month, Fields->Weekday, Fields->Day, Fields->Hour, Fields->Minute, Fields->Second, Fields->Milliseconds
    };

    return Date;
}

static TIME_FIELDS
BasepFieldsFromDate(
    _In_ const SYSTEMTIME *Date)
{
    TIME_FIELDS Fields =
    {
        Date->wYear, Date->wMonth, Date->wDay, Date->wHour, Date->wMinute, Date->wSecond, Date->wMilliseconds, Date->wDayOfWeek
    };

    return Fields;
}

static BOOL
BasepQueryTimeZone(
    _Out_ PTIME_ZONE_INFORMATION Zone)
{
    RTL_TIME_ZONE_INFORMATION Information;
    NTSTATUS Status;

    C_ASSERT(sizeof(Information) == sizeof(*Zone));
    Status = NtQuerySystemInformation(SystemCurrentTimeZoneInformation, &Information, sizeof(Information), NULL);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    RtlCopyMemory(Zone, &Information, sizeof(*Zone));
    Zone->StandardDate = BasepDateFromFields(&Information.StandardDate);
    Zone->DaylightDate = BasepDateFromFields(&Information.DaylightDate);
    return TRUE;
}

DWORD
WINAPI
GetTimeZoneInformation(
    LPTIME_ZONE_INFORMATION lpTimeZoneInformation)
{
    LARGE_INTEGER Now;

    if (!BasepQueryTimeZone(lpTimeZoneInformation))
        return TIME_ZONE_ID_INVALID;
    NtQuerySystemTime(&Now);
    return BasepZoneIdAt(lpTimeZoneInformation, Now.QuadPart, FALSE);
}

BOOL
WINAPI
SetTimeZoneInformation(
    CONST TIME_ZONE_INFORMATION *lpTimeZoneInformation)
{
    RTL_TIME_ZONE_INFORMATION Information;
    NTSTATUS Status;

    /* The registry keeps the zone, and the kernel has to move the local time to it */
    RtlCopyMemory(&Information, lpTimeZoneInformation, sizeof(Information));
    Information.StandardDate = BasepFieldsFromDate(&lpTimeZoneInformation->StandardDate);
    Information.DaylightDate = BasepFieldsFromDate(&lpTimeZoneInformation->DaylightDate);
    Status = RtlSetTimeZoneInformation(&Information);
    if (NT_SUCCESS(Status))
        Status = NtSetSystemInformation(SystemCurrentTimeZoneInformation, &Information, sizeof(Information));
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    return TRUE;
}

BOOL
WINAPI
SystemTimeToTzSpecificLocalTime(
    CONST TIME_ZONE_INFORMATION *lpTimeZoneInformation,
    CONST SYSTEMTIME *lpUniversalTime,
    LPSYSTEMTIME lpLocalTime)
{
    TIME_ZONE_INFORMATION Current;
    LARGE_INTEGER Time;
    DWORD ZoneId;

    if (!lpTimeZoneInformation)
    {
        if (!BasepQueryTimeZone(&Current))
            return FALSE;
        lpTimeZoneInformation = &Current;
    }
    if (!SystemTimeToFileTime(lpUniversalTime, (PFILETIME)&Time))
        return FALSE;
    ZoneId = BasepZoneIdAt(lpTimeZoneInformation, Time.QuadPart, FALSE);
    if (ZoneId == TIME_ZONE_ID_INVALID)
        return FALSE;
    Time.QuadPart -= BasepZoneBias(lpTimeZoneInformation, ZoneId);
    return FileTimeToSystemTime((PFILETIME)&Time, lpLocalTime);
}

BOOL
WINAPI
TzSpecificLocalTimeToSystemTime(
    CONST TIME_ZONE_INFORMATION *lpTimeZoneInformation,
    CONST SYSTEMTIME *lpLocalTime,
    LPSYSTEMTIME lpUniversalTime)
{
    TIME_ZONE_INFORMATION Current;
    LARGE_INTEGER Time;
    DWORD ZoneId;

    if (!lpTimeZoneInformation)
    {
        if (!BasepQueryTimeZone(&Current))
            return FALSE;
        lpTimeZoneInformation = &Current;
    }
    if (!SystemTimeToFileTime(lpLocalTime, (PFILETIME)&Time))
        return FALSE;
    ZoneId = BasepZoneIdAt(lpTimeZoneInformation, Time.QuadPart, TRUE);
    if (ZoneId == TIME_ZONE_ID_INVALID)
        return FALSE;
    Time.QuadPart += BasepZoneBias(lpTimeZoneInformation, ZoneId);
    return FileTimeToSystemTime((PFILETIME)&Time, lpUniversalTime);
}

/* The registry has the rules of the zone. The ones that the caller gives do not count */
static BOOL
BasepTimeZoneOfYear(
    _In_ const DYNAMIC_TIME_ZONE_INFORMATION *Dynamic,
    _In_ USHORT Year,
    _Out_ PTIME_ZONE_INFORMATION Zone)
{
    DWORD LastError = GetLastError();

    if (!GetTimeZoneInformationForYear(Year, (PDYNAMIC_TIME_ZONE_INFORMATION)Dynamic, Zone))
        return FALSE;
    if (Year >= LAST_YEAR)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    SetLastError(LastError);

    /* Without changes in the year the standard bias still counts here */
    if (!Zone->StandardDate.wMonth || !Zone->DaylightDate.wMonth)
        Zone->Bias += Zone->StandardBias;
    return TRUE;
}

BOOL
WINAPI
SystemTimeToTzSpecificLocalTimeEx(
    CONST DYNAMIC_TIME_ZONE_INFORMATION *lpTimeZoneInformation,
    CONST SYSTEMTIME *lpUniversalTime,
    LPSYSTEMTIME lpLocalTime)
{
    DYNAMIC_TIME_ZONE_INFORMATION Current;
    TIME_ZONE_INFORMATION Zone;
    LARGE_INTEGER Time;
    SYSTEMTIME Local;
    USHORT Year;
    ULONG Pass;

    if (!lpUniversalTime)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!SystemTimeToFileTime(lpUniversalTime, (PFILETIME)&Time))
        return FALSE;
    if (!lpTimeZoneInformation)
    {
        if (GetDynamicTimeZoneInformation(&Current) == TIME_ZONE_ID_INVALID)
            return FALSE;
        lpTimeZoneInformation = &Current;
    }

    /* The rules are the ones of the local year, which can be next to the universal one */
    Year = lpUniversalTime->wYear;
    for (Pass = 0; Pass < 2; Pass++)
    {
        if (!BasepTimeZoneOfYear(lpTimeZoneInformation, Year, &Zone))
            return FALSE;
        if (lpUniversalTime->wYear == LAST_YEAR - 1 && lpUniversalTime->wMonth == 12 && lpUniversalTime->wDay == 31)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
        if (!SystemTimeToTzSpecificLocalTime(&Zone, lpUniversalTime, &Local))
            return FALSE;
        if (Local.wYear == Year)
            break;
        Year = Local.wYear;
    }
    if (!lpLocalTime)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    *lpLocalTime = Local;
    return TRUE;
}

BOOL
WINAPI
TzSpecificLocalTimeToSystemTimeEx(
    CONST DYNAMIC_TIME_ZONE_INFORMATION *lpTimeZoneInformation,
    CONST SYSTEMTIME *lpLocalTime,
    LPSYSTEMTIME lpUniversalTime)
{
    DYNAMIC_TIME_ZONE_INFORMATION Current;
    TIME_ZONE_INFORMATION Zone;
    LARGE_INTEGER Time;
    DWORD ZoneId;

    if (!lpLocalTime)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!SystemTimeToFileTime(lpLocalTime, (PFILETIME)&Time))
        return FALSE;
    if (!lpTimeZoneInformation)
    {
        if (GetDynamicTimeZoneInformation(&Current) == TIME_ZONE_ID_INVALID)
            return FALSE;
        lpTimeZoneInformation = &Current;
    }
    if (!BasepTimeZoneOfYear(lpTimeZoneInformation, lpLocalTime->wYear, &Zone))
        return FALSE;
    if (!lpUniversalTime)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    /* Probing under the daylight bias makes a repeated local time daylight and a skipped one standard */
    ZoneId = BasepZoneIdAt(&Zone, Time.QuadPart + (Zone.Bias + Zone.DaylightBias) * MINUTE, FALSE);
    if (ZoneId == TIME_ZONE_ID_INVALID)
        return FALSE;
    Time.QuadPart += BasepZoneBias(&Zone, ZoneId);
    return FileTimeToSystemTime((PFILETIME)&Time, lpUniversalTime);
}
