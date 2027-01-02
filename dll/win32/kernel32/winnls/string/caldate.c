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


static VOID CAL_FormatHebrewNumber(WCHAR *Buffer, ULONG Value)
{
    static const WCHAR Ones[] = L"\x05d0\x05d1\x05d2\x05d3\x05d4\x05d5\x05d6\x05d7\x05d8";
    static const WCHAR Tens[] = L"\x05d9\x05db\x05dc\x05de\x05e0\x05e1\x05e2\x05e4\x05e6";
    static const WCHAR Hundreds[] = L"\x05e7\x05e8\x05e9\x05ea";
    WCHAR *End = Buffer;

    while (Value >= 400)
    {
        *End++ = Hundreds[3];
        Value -= 400;
    }
    if (Value >= 100)
    {
        *End++ = Hundreds[Value / 100 - 1];
        Value %= 100;
    }
    if (Value == 15 || Value == 16)
    {
        *End++ = Ones[8];
        *End++ = Ones[Value - 10];
    }
    else
    {
        if (Value >= 10)
        {
            *End++ = Tens[Value / 10 - 1];
            Value %= 10;
        }
        if (Value)
            *End++ = Ones[Value - 1];
    }

    if (End == Buffer)
        *End++ = L'0';
    else if (End == Buffer + 1)
        *End++ = L'\'';
    else
    {
        End[0] = End[-1];
        End[-1] = L'"';
        ++End;
    }
    *End = 0;
}

static BOOL CAL_ToSystemTime(const CALDATETIME *CalDateTime, LPSYSTEMTIME SystemTime)
{
    ULONG Year, Month, Day;
    LONG Days, DateDays;

    if (!CAL_ToDaysAllowDayZero(CalDateTime, &Days))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    DateDays = Days + !CalDateTime->Day;
    if (DateDays < 0)
    {
        SetLastError(CalDateTime->CalId != CAL_PERSIAN && CalDateTime->DayOfWeek == CAL_DayOfWeek(Days) ?
                     ERROR_NOT_OWNER : ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (CalDateTime->CalId == CAL_JAPAN && Days < CAL_DaysFromDate(1868, 9, 8))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    CAL_DateFromDays(DateDays, &Year, &Month, &Day);
    SystemTime->wYear = (WORD)Year;
    SystemTime->wMonth = (WORD)Month;
    SystemTime->wDayOfWeek = (WORD)CAL_DayOfWeek(Days);
    SystemTime->wDay = CalDateTime->Day ? (WORD)Day : 0;
    SystemTime->wHour = (WORD)CalDateTime->Hour;
    SystemTime->wMinute = (WORD)CalDateTime->Minute;
    SystemTime->wSecond = (WORD)CalDateTime->Second;
    SystemTime->wMilliseconds = (WORD)(CalDateTime->Tick / CAL_TICKS_PER_MS);
    return TRUE;
}

static BOOL CAL_OwnAdjust(LPCALDATETIME CalDateTime, LONG Days, CALDATETIME_DATEUNIT Unit, INT Amount, PLONG NewDays)
{
    CAL_CONTEXT Context;
    DWORD RangeError = CalDateTime->CalId == CAL_PERSIAN ? ERROR_INVALID_PARAMETER : ERROR_NOT_OWNER;
    LONG MinDays, MaxDays, MinYear, MaxYear, Year;
    LONGLONG Index, Target;
    ULONG Month, Day;

    CAL_InitContext(&Context, CalDateTime->CalId);
    CAL_OwnDayRange(&Context, 1, &MinDays, &MaxDays);
    CAL_OwnYearRange(&Context, 1, &MinYear, &MaxYear);

    switch (Unit)
    {
    case YearUnit:
        Target = (LONGLONG)CalDateTime->Year + Amount;
        if (Target < MinYear || Target > MaxYear)
        {
            SetLastError(RangeError);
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
            SetLastError(RangeError);
            return FALSE;
        }
        CAL_OwnFromMonthIndex(&Context, Index, &Year, &Month);
        break;

    case WeekUnit:
    case DayUnit:
        if (CalDateTime->CalId == CAL_HEBREW)
            MinDays = CAL_DaysFromDate(1583, 1, 1);
        Target = (LONGLONG)Days + ((Unit == WeekUnit) ? (LONGLONG)Amount * 7 : Amount);
        if (Target < MinDays || Target > MaxDays)
        {
            SetLastError(RangeError);
            return FALSE;
        }
        *NewDays = (LONG)Target;
        return TRUE;

    default:
        if (CalDateTime->CalId != CAL_PERSIAN &&
            (CalDateTime->CalId != CAL_HIJRI || CalDateTime->Month == 12))
            SetLastError(ERROR_SUCCESS);
        return FALSE;
    }

    Day = min(CalDateTime->Day, CAL_OwnMonthLength(&Context, Year, Month));
    *NewDays = CAL_OwnDateToDays(&Context, Year, Month, Day);
    if (*NewDays < MinDays || *NewDays > MaxDays)
    {
        SetLastError(RangeError);
        return FALSE;
    }
    return TRUE;
}

static VOID CAL_Append(CAL_OUTPUT *Output, LPCWSTR String, int Count)
{
    if (Count > Output->Size - Output->Length)
    {
        Output->Overflow = TRUE;
        return;
    }
    if (Output->Buffer)
        memcpy(Output->Buffer + Output->Length, String, Count * sizeof(WCHAR));
    Output->Length += Count;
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

static VOID CAL_AppendHebrewNumber(CAL_OUTPUT *Output, ULONG Value)
{
    WCHAR Number[16];

    CAL_FormatHebrewNumber(Number, Value);
    CAL_Append(Output, Number, (int)wcslen(Number));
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

static VOID CAL_AppendYear(CAL_OUTPUT *Output, const CALDATETIME *CalDateTime, int Count, LPCWSTR Suffix)
{
    static const WCHAR Gannen[] = { 0x5143 };

    if (CalDateTime->CalId == CAL_HEBREW)
    {
        CAL_AppendHebrewNumber(Output, CalDateTime->Year % 1000);
        return;
    }

    if (CalDateTime->CalId == CAL_JAPAN || CalDateTime->CalId == CAL_TAIWAN)
    {
        ULONG Year = CalDateTime->CalId == CAL_JAPAN && Count < 3 ? CalDateTime->Year % 100 : CalDateTime->Year;

        if (CalDateTime->CalId == CAL_JAPAN && CalDateTime->Year == 1 &&
            (*Suffix == 0x5e74 || (*Suffix == L'\'' && Suffix[1] == 0x5e74)) &&
            JapaneseEra_IsFirstYearGannen())
            CAL_Append(Output, Gannen, ARRAYSIZE(Gannen));
        else
            CAL_AppendNumber(Output, Year, (Count >= 2) ? 2 : 1);
        return;
    }

    if (Count >= 3)
        CAL_AppendNumber(Output, CalDateTime->Year, 2);
    else
        CAL_AppendNumber(Output, CalDateTime->Year % 100, (Count >= 2) ? 2 : 1);
}

static ULONG CAL_MonthNameIndex(const CALDATETIME *CalDateTime)
{
    if (CalDateTime->CalId == CAL_HEBREW && !CAL_HebrewIsLeapYear((LONG)CalDateTime->Year) && CalDateTime->Month > 6)
        return CalDateTime->Month + 1;
    return CalDateTime->Month;
}

static int CAL_FormatDate(LPCWSTR Locale, DWORD Flags, BOOL CurrentCalendar, const CALDATETIME *CalDateTime,
                          LPCWSTR Format, LPWSTR Buffer, int Size)
{
    WCHAR Picture[CAL_MAX_STRING];
    CAL_OUTPUT Output = { Buffer, Size, 0, FALSE };
    ULONG DayIndex;
    WCHAR Character, ReadingMark = 0;
    int Count;
    BOOL ExplicitPicture = Format != NULL;

    if (!Size)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }

    if (!Format)
    {
        DWORD Error = GetLastError();
        BOOL UseUserPicture = CurrentCalendar && !(Flags & LOCALE_NOUSEROVERRIDE) &&
                              LocaleNameToLCID(Locale, 0) == GetUserDefaultLCID();
        int Length;

        SetLastError(Error);
        if (UseUserPicture)
        {
            LCTYPE Type = (Flags & DATE_LONGDATE) ? LOCALE_SLONGDATE :
                          (Flags & DATE_YEARMONTH) ? LOCALE_SYEARMONTH : LOCALE_SSHORTDATE;

            Length = GetLocaleInfoEx(Locale, Type, Picture, ARRAYSIZE(Picture));
        }
        else
        {
            CALTYPE Type = (Flags & DATE_LONGDATE) ? CAL_SLONGDATE :
                           (Flags & DATE_YEARMONTH) ? CAL_SYEARMONTH : CAL_SSHORTDATE;

            if (Flags & LOCALE_NOUSEROVERRIDE)
                Type |= CAL_NOUSEROVERRIDE;
            Length = GetCalendarInfoEx(Locale, CalDateTime->CalId, NULL, Type, Picture, ARRAYSIZE(Picture), NULL);
        }

        if (!Length)
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return 0;
        }
        Format = Picture;
    }

    if (Flags & DATE_LTRREADING)
        ReadingMark = 0x200e;
    else if (Flags & DATE_RTLREADING)
        ReadingMark = 0x200f;

    DayIndex = (CalDateTime->DayOfWeek + 6) % 7;
    while (*Format && !Output.Overflow)
    {
        Character = *Format;
        if (Character == L'\'')
        {
            if (ReadingMark)
                CAL_Append(&Output, &ReadingMark, 1);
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
            if (ExplicitPicture || !ReadingMark || (Character != 0x200e && Character != 0x200f))
                CAL_Append(&Output, Format, 1);
            Format++;
            continue;
        }

        if (ReadingMark)
            CAL_Append(&Output, &ReadingMark, 1);
        for (Count = 0; *Format == Character; Format++)
            Count++;

        switch (Character)
        {
        case L'd':
            if (Count >= 4)
                CAL_AppendCalendarString(&Output, Locale, CalDateTime->CalId, CAL_SDAYNAME1 + DayIndex);
            else if (Count == 3)
                CAL_AppendCalendarString(&Output, Locale, CalDateTime->CalId, CAL_SABBREVDAYNAME1 + DayIndex);
            else if (CalDateTime->CalId == CAL_HEBREW)
                CAL_AppendHebrewNumber(&Output, CalDateTime->Day);
            else
                CAL_AppendNumber(&Output, CalDateTime->Day, (ULONG)Count);
            break;

        case L'M':
            if (Count >= 4)
                CAL_AppendCalendarString(&Output, Locale, CalDateTime->CalId, CAL_SMONTHNAME1 + CAL_MonthNameIndex(CalDateTime) - 1);
            else if (Count == 3)
                CAL_AppendCalendarString(&Output, Locale, CalDateTime->CalId, CAL_SABBREVMONTHNAME1 + CAL_MonthNameIndex(CalDateTime) - 1);
            else if (CalDateTime->CalId == CAL_HEBREW)
                CAL_AppendHebrewNumber(&Output, CalDateTime->Month);
            else
                CAL_AppendNumber(&Output, CalDateTime->Month, (ULONG)Count);
            break;

        case L'y':
            CAL_AppendYear(&Output, CalDateTime, Count, Format);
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
        CAL_OwnYearRange(&Context, CAL_FIRST_YEAR, &MinYear, &MaxYear);
        if (calId == CAL_HEBREW)
            MinYear = CAL_HEBREW_FIRST_YEAR;
        else if (calId == CAL_HIJRI || calId == CAL_PERSIAN)
            MinYear = 1;
        if (era != 1 || (LONGLONG)year < MinYear || (LONGLONG)year > MaxYear)
        {
            SetLastError(era == 1 && calId != CAL_PERSIAN ? ERROR_NOT_OWNER : ERROR_INVALID_PARAMETER);
            return FALSE;
        }
        if (calId != CAL_PERSIAN)
            SetLastError(ERROR_SUCCESS);
        return CAL_OwnIsLeapYear(&Context, (LONG)year);
    }

    if (!CAL_GregorianYearFromCalendar(calId, era, year, 1, &GregorianYear))
    {
        if (calId == CAL_JAPAN)
            SetLastError(ERROR_NOT_OWNER);
        return FALSE;
    }

    SetLastError(ERROR_SUCCESS);
    return CAL_IsLeapYear(GregorianYear);
}

BOOL
WINAPI
UpdateCalendarDayOfWeek(
    _Inout_ LPCALDATETIME lpCalDateTime)
{
    const CALDATETIME *Input = lpCalDateTime;
    CALDATETIME Date;
    LONG Days;

    if (!lpCalDateTime)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (lpCalDateTime->CalId == CAL_PERSIAN)
    {
        Date = *lpCalDateTime;
        Date.Hour = Date.Minute = Date.Second = Date.Tick = 0;
        Input = &Date;
    }

    if (!CAL_ToDaysAllowDayZero(Input, &Days))
        return FALSE;

    if (lpCalDateTime->CalId == CAL_JAPAN && Days < CAL_DaysFromDate(1868, 9, 8))
    {
        SetLastError(ERROR_NOT_OWNER);
        return FALSE;
    }

    lpCalDateTime->DayOfWeek = CAL_DayOfWeek(Days);
    if (lpCalDateTime->CalId != CAL_PERSIAN &&
        (lpCalDateTime->CalId != CAL_HIJRI || lpCalDateTime->Month == 12))
        SetLastError(ERROR_SUCCESS);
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

    if (lpCalDateTime->DayOfWeek != SystemTime.wDayOfWeek)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    *lpSysTime = SystemTime;
    if (lpCalDateTime->CalId != CAL_PERSIAN)
        SetLastError(ERROR_SUCCESS);
    return TRUE;
}

static BOOL CAL_FromSystemTime(const SYSTEMTIME *lpSysTime, CALID calId, LPCALDATETIME lpCalDateTime)
{
    CALDATETIME CalDateTime;
    LONG Days;
    BOOL Converted;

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
    Converted = CAL_FromDays(calId, CAL_FIRST_YEAR, Days, &CalDateTime);
    if (!Converted)
    {
        BOOL RestrictedRange = calId == CAL_JAPAN || calId == CAL_TAIWAN ||
                               calId == CAL_HEBREW || calId == CAL_UMALQURA;

        BOOL ValidWeekday = lpSysTime->wDayOfWeek == CAL_DayOfWeek(Days);

        if (!ValidWeekday || (calId != CAL_JAPAN && calId != CAL_TAIWAN))
        {
            if (RestrictedRange)
                lpCalDateTime->CalId = calId;
            SetLastError(RestrictedRange && ValidWeekday ? ERROR_NOT_OWNER : ERROR_INVALID_PARAMETER);
            return FALSE;
        }

        CalDateTime.CalId = calId;
        CalDateTime.Era = 1;
        CalDateTime.Year = lpSysTime->wYear;
        CalDateTime.Month = lpSysTime->wMonth;
        CalDateTime.Day = lpSysTime->wDay;
        CalDateTime.DayOfWeek = lpSysTime->wDayOfWeek;
    }

    if (calId == CAL_HIJRI)
        CalDateTime.DayOfWeek = lpSysTime->wDayOfWeek;
    else if (calId != CAL_PERSIAN && CalDateTime.DayOfWeek != lpSysTime->wDayOfWeek)
    {
        lpCalDateTime->CalId = calId;
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    CalDateTime.Hour = lpSysTime->wHour;
    CalDateTime.Minute = lpSysTime->wMinute;
    CalDateTime.Second = lpSysTime->wSecond;
    CalDateTime.Tick = (ULONG)lpSysTime->wMilliseconds * CAL_TICKS_PER_MS;
    *lpCalDateTime = CalDateTime;
    if (!Converted)
        SetLastError(ERROR_NOT_OWNER);
    return Converted;
}

BOOL
WINAPI
ConvertSystemTimeToCalDateTime(
    _In_ const SYSTEMTIME *lpSysTime,
    _In_ CALID calId,
    _Out_ LPCALDATETIME lpCalDateTime)
{
    if (!CAL_FromSystemTime(lpSysTime, calId, lpCalDateTime))
        return FALSE;

    if (calId != CAL_PERSIAN)
        SetLastError(ERROR_SUCCESS);
    return TRUE;
}

BOOL NLS_ConvertDateFields(SYSTEMTIME *Date, CALID Calendar, WORD *MonthName)
{
    CALDATETIME Converted;

    if (!CAL_FromSystemTime(Date, Calendar, &Converted))
        return FALSE;

    Date->wYear = Converted.Year;
    Date->wMonth = Converted.Month;
    Date->wDay = Converted.Day;
    *MonthName = (WORD)CAL_MonthNameIndex(&Converted);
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
    BOOL KeepZeroDay = FALSE;
    LONGLONG NewDays, NewYear, Months;
    LONG Days, OwnDays, FirstDay = 1 - CAL_RD_FIRST_DAY;

    if (!CAL_ToDaysAllowDayZero(lpCalDateTime, &Days))
        return FALSE;

    if (!CAL_ValidateWeekday(lpCalDateTime, Days))
        return FALSE;

    if (CAL_HasOwnMonths(lpCalDateTime->CalId))
    {
        if (!CAL_OwnAdjust(lpCalDateTime, Days, calUnit, amount, &OwnDays))
            return FALSE;

        Result = *lpCalDateTime;
        if (!CAL_FromDays(lpCalDateTime->CalId, 1, OwnDays, &Result))
            return FALSE;

        if (lpCalDateTime->CalId != CAL_PERSIAN &&
            (lpCalDateTime->CalId != CAL_HIJRI || lpCalDateTime->Month == 12 ||
             calUnit == DayUnit || calUnit == WeekUnit))
            SetLastError(ERROR_SUCCESS);

        *lpCalDateTime = Result;
        return TRUE;
    }

    if (lpCalDateTime->CalId == CAL_JAPAN)
    {
        FirstDay = CAL_DaysFromDate(1868, 9, 8);
        if (Days < FirstDay)
        {
            SetLastError(ERROR_NOT_OWNER);
            return FALSE;
        }
    }

    switch (calUnit)
    {
    case YearUnit:
    case MonthUnit:
        KeepZeroDay = !lpCalDateTime->Day;
        CAL_DateFromDays(Days + KeepZeroDay, &Year, &Month, &Day);
        Months = (LONGLONG)Year * 12 + (Month - 1) + ((calUnit == YearUnit) ? (LONGLONG)amount * 12 : amount);
        NewYear = Months / 12;
        if (NewYear < 1 || NewYear > CAL_LAST_YEAR)
        {
            SetLastError(ERROR_NOT_OWNER);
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
        SetLastError(ERROR_SUCCESS);
        return FALSE;
    }

    if (KeepZeroDay && (lpCalDateTime->CalId == CAL_JAPAN || lpCalDateTime->CalId == CAL_TAIWAN))
        --NewDays;
    if (NewDays < FirstDay || NewDays > CAL_DaysFromDate(CAL_LAST_YEAR, 12, 31))
    {
        if (lpCalDateTime->CalId == CAL_JAPAN &&
            NewDays >= CAL_DaysFromDate(1868, 1, 1) && NewDays < FirstDay)
        {
            if (!KeepZeroDay)
                CAL_DateFromDays((LONG)NewDays, &Year, &Month, &Day);
            else
                Day = 0;
            lpCalDateTime->Era = 1;
            lpCalDateTime->Year = Year - 1868 + 1;
            lpCalDateTime->Month = Month;
            lpCalDateTime->Day = Day;
            lpCalDateTime->DayOfWeek = CAL_DayOfWeek((LONG)NewDays);
        }
        SetLastError(ERROR_NOT_OWNER);
        return FALSE;
    }

    Result = *lpCalDateTime;
    if (!CAL_FromDays(lpCalDateTime->CalId, 1, (LONG)NewDays, &Result))
    {
        SetLastError(ERROR_NOT_OWNER);
        return FALSE;
    }

    if (KeepZeroDay)
    {
        if (lpCalDateTime->CalId == CAL_JAPAN || lpCalDateTime->CalId == CAL_TAIWAN)
        {
            if (Month == 1)
                Result.Year++;
            Result.Month = Month;
        }
        else
            Result.DayOfWeek = CAL_DayOfWeek((LONG)NewDays - 1);
        Result.Day = 0;
    }
    *lpCalDateTime = Result;
    SetLastError(ERROR_SUCCESS);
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
        CAL_OwnDayRange(&Context, 1, &MinDays, &MaxDays);
        if (Calendar == CAL_HEBREW)
            MinDays = CAL_DaysFromDate(1583, 1, 1);
    }
    else if (CAL_GetEras(Calendar, 1, Eras, ARRAYSIZE(Eras)))
    {
        MinDays = (Calendar == CAL_JAPAN) ? CAL_DaysFromDate(1868, 9, 8) : Eras[0].FirstDay;
        MaxDays = CAL_DaysFromDate(CAL_LAST_YEAR, 12, 31);
    }
    else
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (!CAL_FromDays(Calendar, 1, MinDays, &MinDateTime) ||
        !CAL_FromDays(Calendar, 1, MaxDays, &MaxDateTime))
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
    DWORD CalendarType, CalendarValue;
    LONG Days;
    BOOL Gregorian;
    WCHAR StackBuffer[CAL_MAX_STRING];
    LPWSTR Buffer = StackBuffer;
    int Length, Result;
    DWORD Error = GetLastError();

    if (cchDate < 0 || (cchDate && !lpDateStr))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (!CAL_ToDaysAllowDayZero(lpCalDateTime, &Days))
        return FALSE;

    if (!CAL_ValidateWeekday(lpCalDateTime, Days))
        return FALSE;

    if (lpCalDateTime->CalId == CAL_JAPAN && Days < CAL_DaysFromDate(1868, 9, 8))
    {
        SetLastError(ERROR_NOT_OWNER);
        return FALSE;
    }

    if (!GetLocaleInfoEx(lpszLocale, LOCALE_ICALENDARTYPE | LOCALE_RETURN_NUMBER | (dwFlags & LOCALE_NOUSEROVERRIDE),
                         (LPWSTR)&CalendarType, sizeof(CalendarType) / sizeof(WCHAR)))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Gregorian = Days >= 0 && lpCalDateTime->Day && CalendarType == lpCalDateTime->CalId &&
                CAL_IsGregorianFamily(CalendarType);
    if (!Gregorian &&
        !GetCalendarInfoEx(lpszLocale, lpCalDateTime->CalId, NULL, CAL_ICALINTVALUE | CAL_RETURN_NUMBER,
                           NULL, 0, &CalendarValue))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    dwFlags &= ~LOCALE_USE_CP_ACP;
    if ((lpFormat && (dwFlags & ~ReadingFlags)) ||
        (dwFlags & ~(FormatFlags | ReadingFlags | LOCALE_NOUSEROVERRIDE)) ||
        ((dwFlags & FormatFlags) & ((dwFlags & FormatFlags) - 1)) ||
        (dwFlags & ReadingFlags) == ReadingFlags)
    {
        SetLastError(ERROR_INVALID_FLAGS);
        return FALSE;
    }

    if (Gregorian)
    {
        if (!CAL_ToSystemTime(lpCalDateTime, &SystemTime))
            return FALSE;
        if (!cchDate)
        {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        Length = GetDateFormatEx(lpszLocale, dwFlags, &SystemTime, lpFormat, NULL, 0, NULL);
    }
    else
    {
        CalDateTime = *lpCalDateTime;
        if (lpCalDateTime->Day && lpCalDateTime->CalId != CAL_JAPAN &&
            !CAL_FromDays(lpCalDateTime->CalId, 1, Days, &CalDateTime))
            return FALSE;

        Length = CAL_FormatDate(lpszLocale, dwFlags, CalendarType == lpCalDateTime->CalId, &CalDateTime,
                                lpFormat, NULL, cchDate);
    }

    if (!Length)
        return FALSE;
    if (Length > cchDate)
    {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    if (Length > ARRAYSIZE(StackBuffer))
    {
        Buffer = HeapAlloc(GetProcessHeap(), 0, Length * sizeof(WCHAR));
        if (!Buffer)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
    }

    SetLastError(Error);
    if (Gregorian)
        Result = GetDateFormatEx(lpszLocale, dwFlags, &SystemTime, lpFormat, Buffer, Length, NULL);
    else
        Result = CAL_FormatDate(lpszLocale, dwFlags, CalendarType == lpCalDateTime->CalId, &CalDateTime,
                                lpFormat, Buffer, Length);

    Error = GetLastError();
    if (Result)
        memcpy(lpDateStr, Buffer, Result * sizeof(WCHAR));
    if (Buffer != StackBuffer)
        HeapFree(GetProcessHeap(), 0, Buffer);
    if (Result && lpCalDateTime->CalId != CAL_PERSIAN &&
        (lpCalDateTime->CalId != CAL_HIJRI || lpCalDateTime->Month == 12))
        Error = ERROR_SUCCESS;
    SetLastError(Error);
    return Result != 0;
}
