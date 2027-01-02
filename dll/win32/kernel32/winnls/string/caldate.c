/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Calendar date functions working on CALDATETIME
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include <k32.h>
#include "japanese.h"
#include "calendar.h"

#define NDEBUG
#include <debug.h>

typedef enum CALDATETIME_DATEUNIT
{
    EraUnit,
    YearUnit,
    MonthUnit,
    WeekUnit,
    DayUnit,
    HourUnit,
    MinuteUnit,
    SecondUnit,
    TickUnit
} CALDATETIME_DATEUNIT;

int WINAPI GetCalendarInfoEx(LPCWSTR lpLocaleName, CALID Calendar, LPCWSTR lpReserved, CALTYPE CalType,
                             LPWSTR lpCalData, int cchData, LPDWORD lpValue);

typedef struct _CAL_OUTPUT
{
    LPWSTR Buffer;
    int Size;
    int Length;
    BOOL Overflow;
} CAL_OUTPUT;

static BOOL CAL_ToSystemTime(const CALDATETIME *CalDateTime, LPSYSTEMTIME SystemTime)
{
    ULONG Year, Month, Day;
    LONG Days;

    if (!CAL_ToDays(CalDateTime, &Days))
        return FALSE;

    CAL_DateFromDays(Days, &Year, &Month, &Day);
    SystemTime->wYear = (WORD)Year;
    SystemTime->wMonth = (WORD)Month;
    SystemTime->wDayOfWeek = (WORD)CAL_DayOfWeek(Days);
    SystemTime->wDay = (WORD)Day;
    SystemTime->wHour = (WORD)CalDateTime->Hour;
    SystemTime->wMinute = (WORD)CalDateTime->Minute;
    SystemTime->wSecond = (WORD)CalDateTime->Second;
    SystemTime->wMilliseconds = (WORD)(CalDateTime->Tick / CAL_TICKS_PER_MS);
    return TRUE;
}

static BOOL CAL_OwnAdjust(LPCALDATETIME CalDateTime, LONG Days, CALDATETIME_DATEUNIT Unit, INT Amount, PLONG NewDays)
{
    CAL_CONTEXT Context;
    LONG MinDays, MaxDays, MinYear, MaxYear, Year;
    LONGLONG Index, Target;
    ULONG Month, Day;

    CAL_InitContext(&Context, CalDateTime->CalId);
    CAL_OwnDayRange(&Context, &MinDays, &MaxDays);
    CAL_OwnYearRange(&Context, &MinYear, &MaxYear);

    switch (Unit)
    {
    case YearUnit:
        Target = (LONGLONG)CalDateTime->Year + Amount;
        if (Target < MinYear || Target > MaxYear)
        {
            SetLastError(CAL_ERROR_DATE_OUT_OF_RANGE);
            return FALSE;
        }
        Year = (LONG)Target;
        Month = min(CalDateTime->Month, CAL_OwnMonthsInYear(&Context, Year));
        break;

    case MonthUnit:
        Index = CAL_OwnMonthIndex(&Context, (LONG)CalDateTime->Year, CalDateTime->Month) + Amount;
        if (Index < CAL_OwnMonthIndex(&Context, MinYear, 1) ||
            Index > CAL_OwnMonthIndex(&Context, MaxYear, CAL_OwnMonthsInYear(&Context, MaxYear)))
        {
            SetLastError(CAL_ERROR_DATE_OUT_OF_RANGE);
            return FALSE;
        }
        CAL_OwnFromMonthIndex(&Context, Index, &Year, &Month);
        break;

    case WeekUnit:
    case DayUnit:
        Target = (LONGLONG)Days + ((Unit == WeekUnit) ? (LONGLONG)Amount * 7 : Amount);
        if (Target < MinDays || Target > MaxDays)
        {
            SetLastError(CAL_ERROR_DATE_OUT_OF_RANGE);
            return FALSE;
        }
        *NewDays = (LONG)Target;
        return TRUE;

    default:
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Day = min(CalDateTime->Day, CAL_OwnMonthLength(&Context, Year, Month));
    *NewDays = CAL_OwnDateToDays(&Context, Year, Month, Day);
    if (*NewDays < MinDays || *NewDays > MaxDays)
    {
        SetLastError(CAL_ERROR_DATE_OUT_OF_RANGE);
        return FALSE;
    }
    return TRUE;
}

static VOID CAL_Append(CAL_OUTPUT *Output, LPCWSTR String, int Count)
{
    int i;

    for (i = 0; i < Count; i++)
    {
        if (Output->Size)
        {
            if (Output->Length >= Output->Size)
            {
                Output->Overflow = TRUE;
                return;
            }
            Output->Buffer[Output->Length] = String[i];
        }
        Output->Length++;
    }
}

static VOID CAL_AppendNumber(CAL_OUTPUT *Output, ULONG Value, ULONG MinDigits)
{
    WCHAR Digits[16];
    ULONG Count = 0;

    do
    {
        Digits[ARRAYSIZE(Digits) - 1 - Count++] = (WCHAR)(L'0' + Value % 10);
        Value /= 10;
    } while (Value || Count < MinDigits);

    CAL_Append(Output, &Digits[ARRAYSIZE(Digits) - Count], (int)Count);
}

static VOID CAL_AppendCalendarString(CAL_OUTPUT *Output, LPCWSTR Locale, CALID CalId, CALTYPE Type)
{
    WCHAR Name[CAL_MAX_STRING];

    if (GetCalendarInfoEx(Locale, CalId, NULL, Type, Name, ARRAYSIZE(Name), NULL))
        CAL_Append(Output, Name, (int)wcslen(Name));
}

static VOID CAL_AppendEra(CAL_OUTPUT *Output, LPCWSTR Locale, const CALDATETIME *CalDateTime)
{
    PCJAPANESE_ERA Table;
    DWORD Count = 0;

    if (CalDateTime->CalId != CAL_JAPAN)
    {
        CAL_AppendCalendarString(Output, Locale, CalDateTime->CalId, CAL_SERASTRING);
        return;
    }

    Table = JapaneseEra_GetTable(&Count);
    if (CalDateTime->Era >= 1 && CalDateTime->Era <= Count)
        CAL_Append(Output, Table[CalDateTime->Era - 1].szEraName, (int)wcslen(Table[CalDateTime->Era - 1].szEraName));
}

static VOID CAL_AppendYear(CAL_OUTPUT *Output, const CALDATETIME *CalDateTime, int Count)
{
    static const WCHAR Gannen[] = { 0x5143 };

    if (CalDateTime->CalId == CAL_JAPAN || CalDateTime->CalId == CAL_TAIWAN)
    {
        if (CalDateTime->CalId == CAL_JAPAN && CalDateTime->Year == 1 && JapaneseEra_IsFirstYearGannen())
            CAL_Append(Output, Gannen, ARRAYSIZE(Gannen));
        else
            CAL_AppendNumber(Output, CalDateTime->Year, (Count >= 2) ? 2 : 1);
        return;
    }

    if (Count >= 4)
        CAL_AppendNumber(Output, CalDateTime->Year, 4);
    else
        CAL_AppendNumber(Output, CalDateTime->Year % 100, (Count >= 2) ? 2 : 1);
}

static ULONG CAL_MonthNameIndex(const CALDATETIME *CalDateTime)
{
    if (CalDateTime->CalId == CAL_HEBREW && !CAL_HebrewIsLeapYear((LONG)CalDateTime->Year) && CalDateTime->Month >= 6)
        return CalDateTime->Month + 1;
    return CalDateTime->Month;
}

static int CAL_FormatDate(LPCWSTR Locale, DWORD Flags, BOOL CurrentCalendar, const CALDATETIME *CalDateTime,
                          LPCWSTR Format, LPWSTR Buffer, int Size)
{
    WCHAR Picture[CAL_MAX_STRING];
    CAL_OUTPUT Output = { Buffer, Size, 0, FALSE };
    DWORD Value;
    ULONG DayIndex;
    WCHAR Character;
    int Count;

    if (!GetCalendarInfoEx(Locale, CalDateTime->CalId, NULL, CAL_ICALINTVALUE | CAL_RETURN_NUMBER, NULL, 0, &Value))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }

    if (!Format)
    {
        if ((CurrentCalendar &&
             !GetLocaleInfoEx(Locale, ((Flags & DATE_LONGDATE) ? LOCALE_SLONGDATE :
                                       (Flags & DATE_YEARMONTH) ? LOCALE_SYEARMONTH : LOCALE_SSHORTDATE) |
                                      (Flags & LOCALE_NOUSEROVERRIDE),
                              Picture, ARRAYSIZE(Picture))) ||
            (!CurrentCalendar &&
             !GetCalendarInfoEx(Locale, CalDateTime->CalId, NULL,
                                (Flags & DATE_LONGDATE) ? CAL_SLONGDATE : (Flags & DATE_YEARMONTH) ? CAL_SYEARMONTH : CAL_SSHORTDATE,
                                Picture, ARRAYSIZE(Picture), NULL)))
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return 0;
        }
        Format = Picture;
    }

    /* FIXME: DATE_LTRREADING and DATE_RTLREADING are accepted but no reading-order marks are inserted */
    DayIndex = (CalDateTime->DayOfWeek + 6) % 7;
    while (*Format && !Output.Overflow)
    {
        Character = *Format;
        if (Character == L'\'')
        {
            for (Format++; *Format; Format++)
            {
                if (*Format == L'\'')
                {
                    if (Format[1] != L'\'')
                    {
                        Format++;
                        break;
                    }
                    Format++;
                }
                CAL_Append(&Output, Format, 1);
            }
            continue;
        }

        if (Character != L'd' && Character != L'M' && Character != L'y' && Character != L'g')
        {
            CAL_Append(&Output, Format++, 1);
            continue;
        }

        for (Count = 0; *Format == Character; Format++)
            Count++;

        switch (Character)
        {
        case L'd':
            if (Count >= 4)
                CAL_AppendCalendarString(&Output, Locale, CalDateTime->CalId, CAL_SDAYNAME1 + DayIndex);
            else if (Count == 3)
                CAL_AppendCalendarString(&Output, Locale, CalDateTime->CalId, CAL_SABBREVDAYNAME1 + DayIndex);
            else
                CAL_AppendNumber(&Output, CalDateTime->Day, (ULONG)Count);
            break;

        case L'M':
            if (Count >= 4)
                CAL_AppendCalendarString(&Output, Locale, CalDateTime->CalId, CAL_SMONTHNAME1 + CAL_MonthNameIndex(CalDateTime) - 1);
            else if (Count == 3)
                CAL_AppendCalendarString(&Output, Locale, CalDateTime->CalId, CAL_SABBREVMONTHNAME1 + CAL_MonthNameIndex(CalDateTime) - 1);
            else
                CAL_AppendNumber(&Output, CalDateTime->Month, (ULONG)Count);
            break;

        case L'y':
            CAL_AppendYear(&Output, CalDateTime, Count);
            break;

        default:
            CAL_AppendEra(&Output, Locale, CalDateTime);
            break;
        }
    }

    CAL_Append(&Output, L"", 1);
    if (Output.Overflow)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }
    return Output.Length;
}

BOOL
WINAPI
IsCalendarLeapYear(
    _In_ CALID calId,
    _In_ UINT year,
    _In_ UINT era)
{
    CAL_CONTEXT Context;
    ULONG GregorianYear;
    LONG MinYear, MaxYear;

    if (CAL_HasOwnMonths(calId))
    {
        CAL_InitContext(&Context, calId);
        CAL_OwnYearRange(&Context, &MinYear, &MaxYear);
        if (era != 1 || (LONGLONG)year < MinYear || (LONGLONG)year > MaxYear)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
        return CAL_OwnIsLeapYear(&Context, (LONG)year);
    }

    if (!CAL_GregorianYearFromCalendar(calId, era, year, &GregorianYear))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    return CAL_IsLeapYear(GregorianYear);
}

BOOL
WINAPI
UpdateCalendarDayOfWeek(
    _Inout_ LPCALDATETIME lpCalDateTime)
{
    LONG Days;

    if (!CAL_ToDays(lpCalDateTime, &Days))
        return FALSE;

    lpCalDateTime->DayOfWeek = CAL_DayOfWeek(Days);
    return TRUE;
}

BOOL
WINAPI
ConvertCalDateTimeToSystemTime(
    _In_ const LPCALDATETIME lpCalDateTime,
    _Out_ SYSTEMTIME *lpSysTime)
{
    SYSTEMTIME SystemTime;

    if (!lpSysTime)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (!CAL_ToSystemTime(lpCalDateTime, &SystemTime))
        return FALSE;

    *lpSysTime = SystemTime;
    return TRUE;
}

BOOL
WINAPI
ConvertSystemTimeToCalDateTime(
    _In_ const SYSTEMTIME *lpSysTime,
    _In_ CALID calId,
    _Out_ LPCALDATETIME lpCalDateTime)
{
    CALDATETIME CalDateTime;
    LONG Days;

    if (!lpSysTime || !lpCalDateTime ||
        lpSysTime->wYear < CAL_FIRST_YEAR || lpSysTime->wYear > CAL_LAST_YEAR ||
        lpSysTime->wMonth < 1 || lpSysTime->wMonth > 12 ||
        lpSysTime->wDay < 1 || lpSysTime->wDay > CAL_DaysInMonth(lpSysTime->wYear, lpSysTime->wMonth) ||
        lpSysTime->wHour > 23 || lpSysTime->wMinute > 59 || lpSysTime->wSecond > 59 ||
        lpSysTime->wMilliseconds > 999)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Days = CAL_DaysFromDate(lpSysTime->wYear, lpSysTime->wMonth, lpSysTime->wDay);
    if (!CAL_FromDays(calId, Days, &CalDateTime))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    CalDateTime.Hour = lpSysTime->wHour;
    CalDateTime.Minute = lpSysTime->wMinute;
    CalDateTime.Second = lpSysTime->wSecond;
    CalDateTime.Tick = (ULONG)lpSysTime->wMilliseconds * CAL_TICKS_PER_MS;
    *lpCalDateTime = CalDateTime;
    return TRUE;
}

BOOL
WINAPI
AdjustCalendarDate(
    _Inout_ LPCALDATETIME lpCalDateTime,
    _In_ CALDATETIME_DATEUNIT calUnit,
    _In_ INT amount)
{
    CALDATETIME Result;
    ULONG Year, Month, Day;
    LONGLONG NewDays, NewYear, Months;
    LONG Days, OwnDays;

    if (!CAL_ToDays(lpCalDateTime, &Days))
        return FALSE;

    if (CAL_HasOwnMonths(lpCalDateTime->CalId))
    {
        if (!CAL_OwnAdjust(lpCalDateTime, Days, calUnit, amount, &OwnDays))
            return FALSE;

        Result = *lpCalDateTime;
        if (!CAL_FromDays(lpCalDateTime->CalId, OwnDays, &Result))
            return FALSE;

        *lpCalDateTime = Result;
        return TRUE;
    }

    switch (calUnit)
    {
    case YearUnit:
    case MonthUnit:
        CAL_DateFromDays(Days, &Year, &Month, &Day);
        Months = (LONGLONG)Year * 12 + (Month - 1) + ((calUnit == YearUnit) ? (LONGLONG)amount * 12 : amount);
        NewYear = Months / 12;
        if (Months < 0 || NewYear < CAL_FIRST_YEAR || NewYear > CAL_LAST_YEAR)
        {
            SetLastError(CAL_ERROR_DATE_OUT_OF_RANGE);
            return FALSE;
        }
        Year = (ULONG)NewYear;
        Month = (ULONG)(Months % 12) + 1;
        Day = min(Day, CAL_DaysInMonth(Year, Month));
        NewDays = CAL_DaysFromDate(Year, Month, Day);
        break;

    case WeekUnit:
        NewDays = (LONGLONG)Days + (LONGLONG)amount * 7;
        break;

    case DayUnit:
        NewDays = (LONGLONG)Days + amount;
        break;

    default:
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (NewDays < 0 || NewDays > CAL_DaysFromDate(CAL_LAST_YEAR, 12, 31))
    {
        SetLastError(CAL_ERROR_DATE_OUT_OF_RANGE);
        return FALSE;
    }

    Result = *lpCalDateTime;
    if (!CAL_FromDays(lpCalDateTime->CalId, (LONG)NewDays, &Result))
        return FALSE;

    *lpCalDateTime = Result;
    return TRUE;
}

BOOL
WINAPI
GetCalendarSupportedDateRange(
    _In_ CALID Calendar,
    _Out_ LPCALDATETIME lpCalMinDateTime,
    _Out_ LPCALDATETIME lpCalMaxDateTime)
{
    CAL_ERA_RANGE Eras[16];
    CAL_CONTEXT Context;
    CALDATETIME MinDateTime, MaxDateTime;
    LONG MinDays, MaxDays;

    if (!lpCalMinDateTime || !lpCalMaxDateTime)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (CAL_HasOwnMonths(Calendar))
    {
        CAL_InitContext(&Context, Calendar);
        CAL_OwnDayRange(&Context, &MinDays, &MaxDays);
    }
    else if (CAL_GetEras(Calendar, Eras, ARRAYSIZE(Eras)))
    {
        MinDays = Eras[0].FirstDay;
        MaxDays = CAL_DaysFromDate(CAL_LAST_YEAR, 12, 31);
    }
    else
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (!CAL_FromDays(Calendar, MinDays, &MinDateTime) ||
        !CAL_FromDays(Calendar, MaxDays, &MaxDateTime))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    MinDateTime.Hour = 0;
    MinDateTime.Minute = 0;
    MinDateTime.Second = 0;
    MinDateTime.Tick = 0;
    MaxDateTime.Hour = 23;
    MaxDateTime.Minute = 59;
    MaxDateTime.Second = 59;
    MaxDateTime.Tick = CAL_TICKS_PER_SEC - 1;

    *lpCalMinDateTime = MinDateTime;
    *lpCalMaxDateTime = MaxDateTime;
    return TRUE;
}

BOOL
WINAPI
GetCalendarDateFormatEx(
    _In_opt_ LPCWSTR lpszLocale,
    _In_ DWORD dwFlags,
    _In_ const LPCALDATETIME lpCalDateTime,
    _In_opt_ LPCWSTR lpFormat,
    _Out_writes_opt_(cchDate) LPWSTR lpDateStr,
    _In_ int cchDate)
{
    static const DWORD FormatFlags = DATE_SHORTDATE | DATE_LONGDATE | DATE_YEARMONTH;
    static const DWORD ReadingFlags = DATE_LTRREADING | DATE_RTLREADING;
    CALDATETIME CalDateTime;
    SYSTEMTIME SystemTime;
    DWORD CalendarType;
    LONG Days;

    if (cchDate < 0)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (cchDate && !lpDateStr)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }

    if ((lpFormat && dwFlags) ||
        (dwFlags & ~(FormatFlags | ReadingFlags | LOCALE_NOUSEROVERRIDE)) ||
        ((dwFlags & FormatFlags) & ((dwFlags & FormatFlags) - 1)) ||
        (dwFlags & ReadingFlags) == ReadingFlags)
    {
        SetLastError(ERROR_INVALID_FLAGS);
        return FALSE;
    }

    if (!CAL_ToDays(lpCalDateTime, &Days))
        return FALSE;

    if (!GetLocaleInfoEx(lpszLocale, LOCALE_ICALENDARTYPE | LOCALE_RETURN_NUMBER | (dwFlags & LOCALE_NOUSEROVERRIDE),
                         (LPWSTR)&CalendarType, sizeof(CalendarType) / sizeof(WCHAR)))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (CalendarType == lpCalDateTime->CalId && CAL_IsGregorianFamily(CalendarType))
    {
        if (!CAL_ToSystemTime(lpCalDateTime, &SystemTime))
            return FALSE;
        return GetDateFormatEx(lpszLocale, dwFlags, &SystemTime, lpFormat, lpDateStr, cchDate, NULL);
    }

    CalDateTime = *lpCalDateTime;
    if (!CAL_FromDays(lpCalDateTime->CalId, Days, &CalDateTime))
        return FALSE;

    return CAL_FormatDate(lpszLocale, dwFlags, CalendarType == lpCalDateTime->CalId, &CalDateTime,
                          lpFormat, lpDateStr, cchDate);
}
