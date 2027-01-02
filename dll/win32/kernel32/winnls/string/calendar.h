/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Dates in the calendars of a locale
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#pragma once

typedef struct _caldatetime
{
    CALID CalId;
    UINT Era;
    UINT Year;
    UINT Month;
    UINT Day;
    UINT DayOfWeek;
    UINT Hour;
    UINT Minute;
    UINT Second;
    ULONG Tick;
} CALDATETIME, *LPCALDATETIME;

#define CAL_FIRST_YEAR      1601
#define CAL_HEBREW_FIRST_YEAR 5343
#define CAL_LAST_YEAR       9999
#define CAL_RD_FIRST_DAY    584389
#define NLS_THAI_YEAR_OFFSET 543
#define CAL_TICKS_PER_MS    10000
#define CAL_TICKS_PER_SEC   10000000
#define CAL_MAX_STRING      80

/* FIXME: the documented ERROR_DATE_OUT_OF_RANGE has no published value; out-of-range dates report ERROR_INVALID_PARAMETER */
#define CAL_ERROR_DATE_OUT_OF_RANGE ERROR_INVALID_PARAMETER

typedef struct _CAL_ERA_RANGE
{
    LONG FirstDay;
    ULONG FirstYear;
} CAL_ERA_RANGE;

typedef struct _CAL_CONTEXT
{
    CALID CalId;
    LONG HijriAdjustment;
} CAL_CONTEXT;

/* Days count from January 1, 1601 */
BOOL CAL_IsLeapYear(ULONG Year);
ULONG CAL_DaysInMonth(ULONG Year, ULONG Month);
LONG CAL_DaysFromDate(ULONG Year, ULONG Month, ULONG Day);
VOID CAL_DateFromDays(LONG Days, PULONG Year, PULONG Month, PULONG Day);
UINT CAL_DayOfWeek(LONG Days);
BOOL CAL_IsGregorianFamily(CALID CalId);
BOOL CAL_HasOwnMonths(CALID CalId);
VOID CAL_InitContext(CAL_CONTEXT *Context, CALID CalId);
BOOL CAL_HebrewIsLeapYear(LONG Year);
VOID CAL_OwnDayRange(const CAL_CONTEXT *Context, ULONG MinimumYear, PLONG MinDays, PLONG MaxDays);
ULONG CAL_OwnMonthsInYear(const CAL_CONTEXT *Context, LONG Year);
ULONG CAL_OwnMonthLength(const CAL_CONTEXT *Context, LONG Year, ULONG Month);
BOOL CAL_OwnIsLeapYear(const CAL_CONTEXT *Context, LONG Year);
LONG CAL_OwnDateToDays(const CAL_CONTEXT *Context, LONG Year, ULONG Month, ULONG Day);
VOID CAL_OwnYearRange(const CAL_CONTEXT *Context, ULONG MinimumYear, PLONG MinYear, PLONG MaxYear);
LONGLONG CAL_OwnMonthIndex(const CAL_CONTEXT *Context, LONG Year, ULONG Month);
VOID CAL_OwnFromMonthIndex(const CAL_CONTEXT *Context, LONGLONG Index, PLONG Year, PULONG Month);
ULONG CAL_GetEras(CALID CalId, ULONG MinimumYear, CAL_ERA_RANGE *Eras, ULONG MaxEras);
BOOL CAL_GregorianYearFromCalendar(CALID CalId, UINT Era, UINT Year, ULONG MinimumYear, PULONG GregorianYear);
BOOL CAL_ToDays(const CALDATETIME *CalDateTime, ULONG MinimumYear, PLONG Days);
BOOL CAL_ToDaysAllowDayZero(const CALDATETIME *CalDateTime, PLONG Days);
BOOL CAL_ValidateWeekday(const CALDATETIME *CalDateTime, LONG Days);
BOOL CAL_FromDays(CALID CalId, ULONG MinimumYear, LONG Days, LPCALDATETIME CalDateTime);
