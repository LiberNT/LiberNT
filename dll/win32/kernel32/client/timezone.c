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
#define MILLISECOND 10000LL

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

DWORD
BaseTimeZoneId(
    _In_ const TIME_ZONE_INFORMATION *Zone)
{
    LARGE_INTEGER Now;

    NtQuerySystemTime(&Now);
    return BasepZoneIdAt(Zone, Now.QuadPart, FALSE);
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

static BOOL
BasepZoneBiasAt(
    _In_ const TIME_ZONE_INFORMATION *Zone,
    _In_ LONGLONG Time,
    _In_ BOOLEAN IsLocal,
    _Out_ LONG *Bias)
{
    DWORD ZoneId = BasepZoneIdAt(Zone, Time, IsLocal);

    if (ZoneId == TIME_ZONE_ID_INVALID)
        return FALSE;

    *Bias = Zone->Bias;
    if (ZoneId == TIME_ZONE_ID_STANDARD)
        *Bias += Zone->StandardBias;
    else if (ZoneId == TIME_ZONE_ID_DAYLIGHT)
        *Bias += Zone->DaylightBias;
    return TRUE;
}

static BOOL
BasepIsTransition(
    _In_ const TIME_ZONE_INFORMATION *Zone,
    _In_ const SYSTEMTIME *Date)
{
    LARGE_INTEGER Time;
    LONGLONG Transition;

    if (!Zone->StandardDate.wMonth || !Zone->DaylightDate.wMonth ||
        !SystemTimeToFileTime(Date, (PFILETIME)&Time))
    {
        return FALSE;
    }

    if (BasepTransitionTime(&Zone->StandardDate, Date->wYear, &Transition) &&
        Transition == Time.QuadPart)
    {
        return TRUE;
    }

    return BasepTransitionTime(&Zone->DaylightDate, Date->wYear, &Transition) &&
           Transition == Time.QuadPart;
}

static BOOL
BasepAnnualBias(
    _In_ const DYNAMIC_TIME_ZONE_INFORMATION *Zone,
    _In_ const SYSTEMTIME *Input,
    _In_ LONGLONG Time,
    _In_ BOOLEAN IsLocal,
    _Out_ LONG *Bias)
{
    SYSTEMTIME First = { 0, 1, 0, 1 };
    SYSTEMTIME Last;
    LARGE_INTEGER FirstTime, PreviousTime;
    TIME_ZONE_INFORMATION Previous, Current;
    LONGLONG Boundary, Offset, Earliest, Latest;
    LONGLONG PreviousStandard, PreviousDaylight, CurrentStandard, CurrentDaylight;
    LONGLONG Skipped = 0, Opening;
    LONG PreviousBias, CurrentBias;
    BOOL ClosingTransition, Success;
    DWORD LastError;

    if (!Zone->TimeZoneKeyName[0] || Zone->DynamicDaylightTimeDisabled)
        return FALSE;

    if (Input->wMonth == 12 && Input->wDay == 31)
        First.wYear = Input->wYear + 1;
    else if (Input->wMonth == 1 && Input->wDay <= (IsLocal ? 2 : 1))
        First.wYear = Input->wYear;
    else
        return FALSE;

    if (First.wYear <= 1601)
        return FALSE;

    LastError = GetLastError();
    Success = BaseGetTimeZoneInformationForYear(First.wYear - 1, Zone, &Previous, TRUE) &&
              BaseGetTimeZoneInformationForYear(First.wYear, Zone, &Current, TRUE) &&
              SystemTimeToFileTime(&First, (PFILETIME)&FirstTime) &&
              FileTimeToSystemTime((PFILETIME)&FirstTime, &First);
    if (!Success)
    {
        SetLastError(LastError);
        return FALSE;
    }

    Boundary = FirstTime.QuadPart;
    Last = (SYSTEMTIME){ First.wYear - 1, 12, (First.wDayOfWeek + 6) % 7, 31, 23, 59, 59, 999 };
    ClosingTransition = BasepIsTransition(&Previous, &Last);
    if (ClosingTransition)
        Boundary -= MILLISECOND;

    PreviousTime.QuadPart = Boundary - MILLISECOND;
    Success = BasepZoneBiasAt(&Previous, PreviousTime.QuadPart, TRUE, &PreviousBias) &&
              BasepZoneBiasAt(&Current, FirstTime.QuadPart, TRUE, &CurrentBias);
    SetLastError(LastError);
    if (!Success || (PreviousBias == CurrentBias && !ClosingTransition && !BasepIsTransition(&Current, &First)))
        return FALSE;

    Offset = Time - Boundary;
    if (IsLocal)
    {
        if (Previous.Bias != Current.Bias)
            Skipped = max(0, (LONGLONG)PreviousBias - CurrentBias) * MINUTE;
        Opening = Current.DaylightDate.wMonth ?
                  max(0, (LONGLONG)Current.StandardBias - Current.DaylightBias) * MINUTE : 0;
        if (Offset < 0 || Offset > max(Opening, Skipped))
            return FALSE;

        *Bias = Offset < Skipped ? PreviousBias : CurrentBias;
        return TRUE;
    }

    PreviousStandard = Previous.Bias;
    PreviousDaylight = Previous.Bias;
    if (Previous.DaylightDate.wMonth)
    {
        PreviousStandard += Previous.StandardBias;
        PreviousDaylight += Previous.DaylightBias;
    }
    CurrentStandard = Current.Bias;
    CurrentDaylight = Current.Bias;
    if (Current.DaylightDate.wMonth)
    {
        CurrentStandard += Current.StandardBias;
        CurrentDaylight += Current.DaylightBias;
    }

    Earliest = min(min(PreviousStandard, PreviousDaylight), min(CurrentStandard, CurrentDaylight));
    Latest = max(max(PreviousStandard, PreviousDaylight), max(CurrentStandard, CurrentDaylight));
    if (Offset < Earliest * MINUTE || Offset > Latest * MINUTE)
        return FALSE;

    *Bias = Offset < (LONGLONG)PreviousBias * MINUTE ? PreviousBias : CurrentBias;
    return TRUE;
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
    DYNAMIC_TIME_ZONE_INFORMATION Dynamic = { 0 };

    if (!lpTimeZoneInformation)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    C_ASSERT(FIELD_OFFSET(DYNAMIC_TIME_ZONE_INFORMATION, TimeZoneKeyName) == sizeof(TIME_ZONE_INFORMATION));
    RtlCopyMemory(&Dynamic, lpTimeZoneInformation, sizeof(*lpTimeZoneInformation));
    Dynamic.DynamicDaylightTimeDisabled = TRUE;
    return SetDynamicTimeZoneInformation(&Dynamic);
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
    _Out_ PTIME_ZONE_INFORMATION Zone,
    _In_ BOOLEAN ExplicitZone)
{
    DWORD LastError = GetLastError();

    if (!ExplicitZone && Dynamic->DynamicDaylightTimeDisabled)
    {
        RtlCopyMemory(Zone, Dynamic, sizeof(*Zone));
    }
    else if (!BaseGetTimeZoneInformationForYear(Year, Dynamic, Zone, TRUE))
    {
        if (ExplicitZone)
            return FALSE;

        RtlCopyMemory(Zone, Dynamic, sizeof(*Zone));
    }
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
    LONG Bias;
    USHORT Year;
    ULONG Pass;
    BOOLEAN ExplicitZone = lpTimeZoneInformation != NULL;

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

    if (BasepAnnualBias(lpTimeZoneInformation, lpUniversalTime, Time.QuadPart, FALSE, &Bias))
    {
        if (!lpLocalTime)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
        Time.QuadPart -= (LONGLONG)Bias * MINUTE;
        return FileTimeToSystemTime((PFILETIME)&Time, lpLocalTime);
    }

    /* The rules are the ones of the local year, which can be next to the universal one */
    Year = lpUniversalTime->wYear;
    for (Pass = 0; Pass < 2; Pass++)
    {
        if (!BasepTimeZoneOfYear(lpTimeZoneInformation, Year, &Zone, ExplicitZone))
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
    LONG Bias;
    DWORD ZoneId;
    BOOLEAN ExplicitZone = lpTimeZoneInformation != NULL;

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
    if (!BasepAnnualBias(lpTimeZoneInformation, lpLocalTime, Time.QuadPart, TRUE, &Bias))
    {
        if (!BasepTimeZoneOfYear(lpTimeZoneInformation, lpLocalTime->wYear, &Zone, ExplicitZone))
            return FALSE;

        /* Probing under the daylight bias makes a repeated local time daylight and a skipped one standard */
        ZoneId = BasepZoneIdAt(&Zone, Time.QuadPart + (Zone.Bias + Zone.DaylightBias) * MINUTE, FALSE);
        if (ZoneId == TIME_ZONE_ID_INVALID)
            return FALSE;

        Bias = Zone.Bias;
        if (ZoneId == TIME_ZONE_ID_DAYLIGHT)
            Bias += Zone.DaylightBias;
        else if (ZoneId == TIME_ZONE_ID_STANDARD)
            Bias += Zone.StandardBias;
    }

    if (!lpUniversalTime)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Time.QuadPart += (LONGLONG)Bias * MINUTE;
    return FileTimeToSystemTime((PFILETIME)&Time, lpUniversalTime);
}
