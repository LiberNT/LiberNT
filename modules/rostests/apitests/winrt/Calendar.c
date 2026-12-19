/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the calendar systems and time zones of Windows.Globalization.Calendar
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "winrt_apitest.h"

#define WIDL_using_Windows_Globalization
#include <windows.globalization.h>

#define TICKS_PER_DAY 864000000000LL

static const DateTime LeapDay = { 133536855091234567LL };

static ICalendar *CreateCalendar(ICalendarFactory2 *Factory, const WCHAR *System, const WCHAR *Clock, const WCHAR *Zone)
{
    HSTRING SystemString = CreateHString(System), ClockString = CreateHString(Clock), ZoneString = CreateHString(Zone);
    IIterable_HSTRING *Languages = CreateStringList(L"en-US");
    ICalendar *Calendar = NULL;
    HRESULT hr;

    hr = ICalendarFactory2_CreateCalendarWithTimeZone(Factory, Languages, SystemString, ClockString, ZoneString, &Calendar);
    ok(hr == S_OK, "%ls %ls: got 0x%08lx\n", System, Zone, hr);
    IIterable_HSTRING_Release(Languages);
    WindowsDeleteString(SystemString);
    WindowsDeleteString(ClockString);
    WindowsDeleteString(ZoneString);
    return Calendar;
}

static DateTime DateFromDays(INT64 Days)
{
    DateTime Time = { Days * TICKS_PER_DAY };

    return Time;
}

#define ok_date(Calendar, Era, Year, Month, Day) ok_date_(__LINE__, Calendar, Era, Year, Month, Day)

static void ok_date_(int Line, ICalendar *Calendar, INT32 Era, INT32 Year, INT32 Month, INT32 Day)
{
    INT32 Values[4] = {0};

    ICalendar_get_Era(Calendar, &Values[0]);
    ICalendar_get_Year(Calendar, &Values[1]);
    ICalendar_get_Month(Calendar, &Values[2]);
    ICalendar_get_Day(Calendar, &Values[3]);
    ok_(__FILE__, Line)(Values[0] == Era && Values[1] == Year && Values[2] == Month && Values[3] == Day,
                        "got %d %d-%d-%d, expected %d %d-%d-%d\n", Values[0], Values[1], Values[2], Values[3],
                        Era, Year, Month, Day);
}

static void CheckSystems(ICalendarFactory2 *Factory)
{
    static const struct
    {
        const WCHAR *System;
        INT32 Era, Year, Month, Day, FirstYear, LastYear, Months, Days;
        INT64 Minimum, Maximum;
    } Systems[] =
    {
        { L"GregorianCalendar", 1, 2024, 2, 29, 1, 9999, 12, 29, -504911232000000000LL, 2650467743999999999LL },
        { L"JapaneseCalendar", 5, 6, 2, 29, 1, 7981, 12, 29, 84256416000000000LL, 2650467743999999999LL },
        { L"TaiwanCalendar", 1, 113, 2, 29, 1, 8088, 12, 29, 98140896000000000LL, 2650467743999999999LL },
        { L"KoreanCalendar", 1, 4357, 2, 29, 2334, 12332, 12, 29, -504911232000000000LL, 2650467743999999999LL },
        { L"ThaiCalendar", 1, 2567, 2, 29, 543, 10542, 12, 29, -504911232000000000LL, 2650467743999999999LL },
        { L"JulianCalendar", 1, 2024, 2, 16, 1, 9999, 12, 29, -504911232000000000LL, 2650467743999999999LL },
        { L"HebrewCalendar", 1, 5784, 6, 20, 5343, 5999, 13, 30, -5680800000000000LL, 201567743999999999LL },
        { L"HijriCalendar", 1, 1445, 8, 20, 1, 9666, 12, 29, -308772000000000000LL, 2650467743999999999LL },
        { L"UmAlQuraCalendar", 1, 1445, 8, 19, 1318, 1500, 12, 29, 94457664000000000LL, 150488063999999999LL },
        { L"PersianCalendar", 1, 1402, 12, 10, 1, 9378, 12, 29, -308873952000000000LL, 2650467743999999999LL },
        { L"ChineseLunarCalendar", 79, 41, 1, 20, 1, 60, 12, 29, 94712544000000000LL, 157808735999999999LL },
    };
    ICalendar *Calendar;
    DayOfWeek Weekday;
    DateTime Time;
    INT32 Value;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Systems); i++)
    {
        winetest_push_context("%ls", Systems[i].System);
        Calendar = CreateCalendar(Factory, Systems[i].System, L"24HourClock", L"Etc/UTC");
        if (Calendar)
        {
            hr = ICalendar_SetDateTime(Calendar, LeapDay);
            ok(hr == S_OK, "got 0x%08lx\n", hr);
            ok_date(Calendar, Systems[i].Era, Systems[i].Year, Systems[i].Month, Systems[i].Day);
            ICalendar_get_FirstYearInThisEra(Calendar, &Value);
            ok(Value == Systems[i].FirstYear, "got %d\n", Value);
            ICalendar_get_LastYearInThisEra(Calendar, &Value);
            ok(Value == Systems[i].LastYear, "got %d\n", Value);
            ICalendar_get_NumberOfMonthsInThisYear(Calendar, &Value);
            ok(Value == Systems[i].Months, "got %d\n", Value);
            ICalendar_get_NumberOfDaysInThisMonth(Calendar, &Value);
            ok(Value == Systems[i].Days, "got %d\n", Value);
            ICalendar_get_DayOfWeek(Calendar, &Weekday);
            ok(Weekday == DayOfWeek_Thursday, "got %u\n", Weekday);
            ICalendar_GetDateTime(Calendar, &Time);
            ok(Time.UniversalTime == LeapDay.UniversalTime, "got %I64d\n", Time.UniversalTime);
            hr = ICalendar_put_Month(Calendar, 0);
            ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
            hr = ICalendar_put_Day(Calendar, 32);
            ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
            ICalendar_SetToMin(Calendar);
            ICalendar_GetDateTime(Calendar, &Time);
            ok(Time.UniversalTime == Systems[i].Minimum, "got %I64d\n", Time.UniversalTime);
            ICalendar_SetToMax(Calendar);
            ICalendar_GetDateTime(Calendar, &Time);
            ok(Time.UniversalTime == Systems[i].Maximum, "got %I64d\n", Time.UniversalTime);
            ICalendar_Release(Calendar);
        }
        winetest_pop_context();
    }
}

static void CheckArithmetic(ICalendarFactory2 *Factory)
{
    /* This many periods of 24 hours do not fit in 32 bits */
    static const INT32 Amounts[] = { 178956970, -178956970, 0x7fffffff, (INT32)0x80000000 };
    ICalendar *Calendar, *Copy;
    INT32 Order;
    HRESULT hr;
    UINT32 i;

    Calendar = CreateCalendar(Factory, L"GregorianCalendar", L"24HourClock", L"Etc/UTC");
    if (!Calendar)
        return;
    ICalendar_SetDateTime(Calendar, LeapDay);
    hr = ICalendar_AddMonths(Calendar, 12);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    ok_date(Calendar, 1, 2025, 2, 28);
    ICalendar_AddMonths(Calendar, 1);
    ok_date(Calendar, 1, 2025, 3, 28);
    ICalendar_AddDays(Calendar, -28);
    ok_date(Calendar, 1, 2025, 2, 28);
    ICalendar_AddWeeks(Calendar, 1);
    ok_date(Calendar, 1, 2025, 3, 7);
    hr = ICalendar_AddYears(Calendar, 100000);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
    ok_date(Calendar, 1, 2025, 3, 7);
    for (i = 0; i < ARRAYSIZE(Amounts); i++)
    {
        winetest_push_context("%d", Amounts[i]);
        hr = ICalendar_AddPeriods(Calendar, Amounts[i]);
        ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
        hr = ICalendar_AddHours(Calendar, Amounts[i]);
        ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
        ICalendar_get_Hour(Calendar, &Order);
        ok(Order == 13, "got %d\n", Order);
        ok_date(Calendar, 1, 2025, 3, 7);
        winetest_pop_context();
    }
    hr = ICalendar_Clone(Calendar, &Copy);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    ICalendar_AddDays(Copy, 1);
    hr = ICalendar_Compare(Calendar, Copy, &Order);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    ok(Order == -1, "got %d\n", Order);
    ICalendar_Release(Copy);
    ICalendar_Release(Calendar);

    Calendar = CreateCalendar(Factory, L"HebrewCalendar", L"24HourClock", L"Etc/UTC");
    if (Calendar)
    {
        ICalendar_SetDateTime(Calendar, LeapDay);
        ICalendar_AddMonths(Calendar, 2);
        ok_date(Calendar, 1, 5784, 8, 20);
        ICalendar_AddYears(Calendar, 1);
        ok_date(Calendar, 1, 5785, 8, 20);
        ICalendar_Release(Calendar);
    }

    /* The year 2483 had no January to March: the Thai new year moved from April to January. */
    Calendar = CreateCalendar(Factory, L"ThaiCalendar", L"24HourClock", L"Etc/UTC");
    if (Calendar)
    {
        ICalendar_SetDateTime(Calendar, DateFromDays(123906));
        ok_date(Calendar, 1, 2482, 3, 31);
        ICalendar_AddMonths(Calendar, 1);
        ok_date(Calendar, 1, 2483, 4, 30);
        hr = ICalendar_put_Month(Calendar, 1);
        ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
        ICalendar_get_NumberOfMonthsInThisYear(Calendar, &Order);
        ok(Order == 9, "got %d\n", Order);
        ICalendar_AddMonths(Calendar, 9);
        ok_date(Calendar, 1, 2484, 1, 30);
        ICalendar_Release(Calendar);
    }

    Calendar = CreateCalendar(Factory, L"JapaneseCalendar", L"24HourClock", L"Etc/UTC");
    if (Calendar)
    {
        ICalendar_SetDateTime(Calendar, DateFromDays(152790));
        ok_date(Calendar, 4, 31, 4, 30);
        ICalendar_AddDays(Calendar, 1);
        ok_date(Calendar, 5, 1, 5, 1);
        ICalendar_Release(Calendar);
    }
}

static void CheckTimeZone(ICalendarFactory2 *Factory)
{
    ITimeZoneOnCalendar *Zone;
    ICalendar *Calendar;
    boolean Daylight;
    DateTime Time;
    HSTRING Text;
    INT32 Hour;
    HRESULT hr;

    Calendar = CreateCalendar(Factory, L"GregorianCalendar", L"24HourClock", L"America/New_York");
    if (!Calendar)
        return;
    Time.UniversalTime = 133545258000000000LL;
    ICalendar_SetDateTime(Calendar, Time);
    ICalendar_get_Hour(Calendar, &Hour);
    ok(Hour == 1, "got %d\n", Hour);
    hr = ICalendar_put_Hour(Calendar, 2);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
    ICalendar_AddHours(Calendar, 1);
    ICalendar_get_Hour(Calendar, &Hour);
    ok(Hour == 3, "got %d\n", Hour);
    ICalendar_get_IsDaylightSavingTime(Calendar, &Daylight);
    ok(Daylight == TRUE, "got %u\n", Daylight);
    ICalendar_get_NumberOfHoursInThisPeriod(Calendar, &Hour);
    ok(Hour == 23, "got %d\n", Hour);
    hr = ICalendar_QueryInterface(Calendar, &IID_ITimeZoneOnCalendar, (void **)&Zone);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    ITimeZoneOnCalendar_GetTimeZone(Zone, &Text);
    ok_hstring(Text, L"America/New_York");
    Text = CreateHString(L"bogus");
    hr = ITimeZoneOnCalendar_ChangeTimeZone(Zone, Text);
    ok(FAILED(hr), "got 0x%08lx\n", hr);
    WindowsDeleteString(Text);
    ITimeZoneOnCalendar_Release(Zone);
    ICalendar_Release(Calendar);
}

static void CheckStrings(ICalendarFactory2 *Factory)
{
    ICalendar *Calendar;
    HSTRING Text;

    Calendar = CreateCalendar(Factory, L"GregorianCalendar", L"12HourClock", L"Etc/UTC");
    if (!Calendar)
        return;
    ICalendar_SetDateTime(Calendar, LeapDay);
    ICalendar_MonthAsFullString(Calendar, &Text);
    ok_hstring(Text, L"February");
    ICalendar_MonthAsString(Calendar, 3, &Text);
    ok_hstring(Text, L"Feb");
    ICalendar_MonthAsPaddedNumericString(Calendar, 2, &Text);
    ok_hstring(Text, L"02");
    ICalendar_DayOfWeekAsFullSoloString(Calendar, &Text);
    ok_hstring(Text, L"Thursday");
    ICalendar_YearAsTruncatedString(Calendar, 2, &Text);
    ok_hstring(Text, L"24");
    ICalendar_YearAsPaddedString(Calendar, 6, &Text);
    ok_hstring(Text, L"002024");
    ICalendar_HourAsPaddedString(Calendar, 2, &Text);
    ok_hstring(Text, L"01");
    ICalendar_PeriodAsFullString(Calendar, &Text);
    ok_hstring(Text, L"PM");
    ICalendar_PeriodAsString(Calendar, 1, &Text);
    ok_hstring(Text, L"P");
    ICalendar_NanosecondAsString(Calendar, &Text);
    ok_hstring(Text, L"123456700");
    ICalendar_Release(Calendar);
}

START_TEST(Calendar)
{
    ICalendarFactory2 *Factory;
    HRESULT hr;

    RoInitialize(RO_INIT_SINGLETHREADED);
    hr = GetFactory(L"Windows.Globalization.Calendar", &IID_ICalendarFactory2, (void **)&Factory);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        CheckSystems(Factory);
        CheckArithmetic(Factory);
        CheckTimeZone(Factory);
        CheckStrings(Factory);
        ICalendarFactory2_Release(Factory);
    }
    RoUninitialize();
}
