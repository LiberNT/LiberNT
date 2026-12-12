/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for SystemTimeToTzSpecificLocalTimeEx and TzSpecificLocalTimeToSystemTimeEx
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "precomp.h"

static BOOL (WINAPI *pSystemTimeToTzSpecificLocalTimeEx)(const DYNAMIC_TIME_ZONE_INFORMATION *, const SYSTEMTIME *, LPSYSTEMTIME);
static BOOL (WINAPI *pTzSpecificLocalTimeToSystemTimeEx)(const DYNAMIC_TIME_ZONE_INFORMATION *, const SYSTEMTIME *, LPSYSTEMTIME);

static void SetRule(SYSTEMTIME *Rule, WORD Month, WORD DayOfWeek, WORD Week, WORD Hour)
{
    ZeroMemory(Rule, sizeof(*Rule));
    Rule->wMonth = Month;
    Rule->wDayOfWeek = DayOfWeek;
    Rule->wDay = Week;
    Rule->wHour = Hour;
}

static void InitEgypt(DYNAMIC_TIME_ZONE_INFORMATION *Info, BOOL DynamicDisabled)
{
    ZeroMemory(Info, sizeof(*Info));
    Info->Bias = -120;
    Info->DaylightBias = -60;
    SetRule(&Info->StandardDate, 10, 4, 5, 23);
    SetRule(&Info->DaylightDate, 4, 4, 5, 23);
    lstrcpyW(Info->TimeZoneKeyName, L"Egypt Standard Time");
    Info->DynamicDaylightTimeDisabled = (BOOLEAN)DynamicDisabled;
}

static void CheckLocalToUtc(const DYNAMIC_TIME_ZONE_INFORMATION *Info, WORD Year, WORD ExpectedHour)
{
    SYSTEMTIME Local = { Year, 7, 0, 1, 12, 0, 0, 0 };
    SYSTEMTIME Utc, Back;
    BOOL Ret;

    memset(&Utc, 0xcc, sizeof(Utc));
    Ret = pTzSpecificLocalTimeToSystemTimeEx(Info, &Local, &Utc);
    ok(Ret, "%u: TzSpecificLocalTimeToSystemTimeEx failed, error %lu\n", Year, GetLastError());
    ok(Utc.wYear == Year && Utc.wMonth == 7 && Utc.wDay == 1 && Utc.wHour == ExpectedHour && Utc.wMinute == 0,
       "%u: got %04u-%02u-%02u %02u:%02u, expected hour %u\n",
       Year, Utc.wYear, Utc.wMonth, Utc.wDay, Utc.wHour, Utc.wMinute, ExpectedHour);

    memset(&Back, 0xcc, sizeof(Back));
    Ret = pSystemTimeToTzSpecificLocalTimeEx(Info, &Utc, &Back);
    ok(Ret, "%u: SystemTimeToTzSpecificLocalTimeEx failed, error %lu\n", Year, GetLastError());
    ok(Back.wYear == Year && Back.wMonth == 7 && Back.wDay == 1 && Back.wHour == 12 && Back.wMinute == 0,
       "%u: round trip got %04u-%02u-%02u %02u:%02u\n", Year, Back.wYear, Back.wMonth, Back.wDay, Back.wHour, Back.wMinute);
}

static void TestDynamic(void)
{
    DYNAMIC_TIME_ZONE_INFORMATION Egypt;

    /* Dynamic DST years from Wine's GetTimeZoneInformationForYear test: no DST in 2013 and 2015, DST from May 15 to September 25 in 2014 */
    InitEgypt(&Egypt, FALSE);
    CheckLocalToUtc(&Egypt, 2013, 10);
    CheckLocalToUtc(&Egypt, 2014, 9);
    CheckLocalToUtc(&Egypt, 2015, 10);

    InitEgypt(&Egypt, TRUE);
    CheckLocalToUtc(&Egypt, 2013, 9);
    CheckLocalToUtc(&Egypt, 2015, 9);
}

static void TestNamedConversions(void)
{
    static const struct
    {
        LPCWSTR Key;
        BOOL Exists;
    } Cases[] =
    {
        { L"UTC", TRUE },
        { L"utc", TRUE },
        { L"", FALSE },
        { L"LiberNTLab Example Time", FALSE },
    };
    BOOL (WINAPI * const Convert[])(const DYNAMIC_TIME_ZONE_INFORMATION *, const SYSTEMTIME *, LPSYSTEMTIME) =
    {
        pSystemTimeToTzSpecificLocalTimeEx,
        pTzSpecificLocalTimeToSystemTimeEx,
    };
    const SYSTEMTIME Input = { 2024, 1, 1, 8, 12, 30, 0, 0 };
    DYNAMIC_TIME_ZONE_INFORMATION Info = { 0 };
    SYSTEMTIME Result, Sentinel;
    DWORD Error, ExpectedError;
    ULONG i, Direction;
    BOOLEAN Disabled;
    BOOL Ret;

    Info.Bias = 360;
    Info.DaylightBias = -45;
    SetRule(&Info.StandardDate, 10, 0, 5, 2);
    SetRule(&Info.DaylightDate, 4, 0, 1, 2);
    memset(&Sentinel, 0xcc, sizeof(Sentinel));

    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        lstrcpyW(Info.TimeZoneKeyName, Cases[i].Key);
        ExpectedError = Cases[i].Exists ? 0xdeadbeef : ERROR_FILE_NOT_FOUND;
        for (Disabled = FALSE; Disabled <= TRUE; Disabled++)
        {
            Info.DynamicDaylightTimeDisabled = Disabled;
            for (Direction = 0; Direction < ARRAY_SIZE(Convert); Direction++)
            {
                Result = Sentinel;
                SetLastError(0xdeadbeef);
                Ret = Convert[Direction](&Info, &Input, &Result);
                Error = GetLastError();
                ok(!!Ret == Cases[i].Exists, "Case %lu, disabled %u, direction %lu returned %d\n",
                   i, Disabled, Direction, Ret);
                ok(Error == ExpectedError, "Case %lu, disabled %u, direction %lu got error %lu, expected %lu\n",
                   i, Disabled, Direction, Error, ExpectedError);
                ok(!memcmp(&Result, Cases[i].Exists ? &Input : &Sentinel, sizeof(Result)),
                   "Case %lu, disabled %u, direction %lu got hour %u\n", i, Disabled, Direction, Result.wHour);
            }
        }
    }
}

typedef struct
{
    LPCWSTR Key;
    BOOL ToLocal;
    SYSTEMTIME Input;
    SYSTEMTIME Expected;
} TZ_CONVERSION_CASE;

static void CheckConversions(const TZ_CONVERSION_CASE *Cases, ULONG Count)
{
    DYNAMIC_TIME_ZONE_INFORMATION Info = { 0 };
    SYSTEMTIME Result;
    DWORD Error;
    BOOL Ret;
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        lstrcpyW(Info.TimeZoneKeyName, Cases[i].Key);
        memset(&Result, 0xcc, sizeof(Result));
        SetLastError(0xdeadbeef);
        if (Cases[i].ToLocal)
            Ret = pSystemTimeToTzSpecificLocalTimeEx(&Info, &Cases[i].Input, &Result);
        else
            Ret = pTzSpecificLocalTimeToSystemTimeEx(&Info, &Cases[i].Input, &Result);
        Error = GetLastError();
        ok(Ret, "Conversion %lu failed with error %lu\n", i, Error);
        ok(Error == 0xdeadbeef, "Conversion %lu changed last error to %lu\n", i, Error);
        ok(!memcmp(&Result, &Cases[i].Expected, sizeof(Result)),
           "Conversion %lu returned %04u-%02u-%02u %02u:%02u:%02u.%03u\n", i,
           Result.wYear, Result.wMonth, Result.wDay, Result.wHour, Result.wMinute,
           Result.wSecond, Result.wMilliseconds);
    }
}

static void TestSeasonalTransitions(void)
{
    static const TZ_CONVERSION_CASE Cases[] =
    {
        { L"Pacific Standard Time", TRUE,
          { 2024, 3, 0, 10, 9, 59, 0, 0 }, { 2024, 3, 0, 10, 1, 59, 0, 0 } },
        { L"Pacific Standard Time", TRUE,
          { 2024, 3, 0, 10, 10, 0, 0, 0 }, { 2024, 3, 0, 10, 3, 0, 0, 0 } },
        { L"Pacific Standard Time", TRUE,
          { 2024, 3, 0, 10, 10, 1, 0, 0 }, { 2024, 3, 0, 10, 3, 1, 0, 0 } },
        { L"Pacific Standard Time", FALSE,
          { 2024, 3, 0, 10, 1, 59, 0, 0 }, { 2024, 3, 0, 10, 9, 59, 0, 0 } },
        { L"Pacific Standard Time", FALSE,
          { 2024, 3, 0, 10, 2, 0, 0, 0 }, { 2024, 3, 0, 10, 10, 0, 0, 0 } },
        { L"Pacific Standard Time", FALSE,
          { 2024, 3, 0, 10, 2, 1, 0, 0 }, { 2024, 3, 0, 10, 10, 1, 0, 0 } },
        { L"Pacific Standard Time", TRUE,
          { 2024, 11, 0, 3, 8, 59, 0, 0 }, { 2024, 11, 0, 3, 1, 59, 0, 0 } },
        { L"Pacific Standard Time", TRUE,
          { 2024, 11, 0, 3, 9, 0, 0, 0 }, { 2024, 11, 0, 3, 1, 0, 0, 0 } },
        { L"Pacific Standard Time", TRUE,
          { 2024, 11, 0, 3, 9, 1, 0, 0 }, { 2024, 11, 0, 3, 1, 1, 0, 0 } },
        { L"Pacific Standard Time", FALSE,
          { 2024, 11, 0, 3, 0, 59, 0, 0 }, { 2024, 11, 0, 3, 7, 59, 0, 0 } },
        { L"Pacific Standard Time", FALSE,
          { 2024, 11, 0, 3, 1, 0, 0, 0 }, { 2024, 11, 0, 3, 8, 0, 0, 0 } },
        { L"Pacific Standard Time", FALSE,
          { 2024, 11, 0, 3, 1, 1, 0, 0 }, { 2024, 11, 0, 3, 8, 1, 0, 0 } },
        { L"Lord Howe Standard Time", TRUE,
          { 2024, 10, 6, 5, 15, 29, 0, 0 }, { 2024, 10, 0, 6, 1, 59, 0, 0 } },
        { L"Lord Howe Standard Time", TRUE,
          { 2024, 10, 6, 5, 15, 30, 0, 0 }, { 2024, 10, 0, 6, 2, 30, 0, 0 } },
        { L"Lord Howe Standard Time", TRUE,
          { 2024, 10, 6, 5, 15, 31, 0, 0 }, { 2024, 10, 0, 6, 2, 31, 0, 0 } },
        { L"Lord Howe Standard Time", FALSE,
          { 2024, 10, 0, 6, 1, 59, 0, 0 }, { 2024, 10, 6, 5, 15, 29, 0, 0 } },
        { L"Lord Howe Standard Time", FALSE,
          { 2024, 10, 0, 6, 2, 0, 0, 0 }, { 2024, 10, 6, 5, 15, 30, 0, 0 } },
        { L"Lord Howe Standard Time", FALSE,
          { 2024, 10, 0, 6, 2, 1, 0, 0 }, { 2024, 10, 6, 5, 15, 31, 0, 0 } },
        { L"Lord Howe Standard Time", TRUE,
          { 2024, 4, 6, 6, 14, 59, 0, 0 }, { 2024, 4, 0, 7, 1, 59, 0, 0 } },
        { L"Lord Howe Standard Time", TRUE,
          { 2024, 4, 6, 6, 15, 0, 0, 0 }, { 2024, 4, 0, 7, 1, 30, 0, 0 } },
        { L"Lord Howe Standard Time", TRUE,
          { 2024, 4, 6, 6, 15, 1, 0, 0 }, { 2024, 4, 0, 7, 1, 31, 0, 0 } },
        { L"Lord Howe Standard Time", FALSE,
          { 2024, 4, 0, 7, 1, 29, 0, 0 }, { 2024, 4, 6, 6, 14, 29, 0, 0 } },
        { L"Lord Howe Standard Time", FALSE,
          { 2024, 4, 0, 7, 1, 30, 0, 0 }, { 2024, 4, 6, 6, 14, 30, 0, 0 } },
        { L"Lord Howe Standard Time", FALSE,
          { 2024, 4, 0, 7, 1, 31, 0, 0 }, { 2024, 4, 6, 6, 14, 31, 0, 0 } },
        { L"Newfoundland Standard Time", TRUE,
          { 2006, 4, 0, 2, 3, 30, 0, 0 }, { 2006, 4, 0, 2, 0, 0, 0, 0 } },
        { L"Newfoundland Standard Time", TRUE,
          { 2006, 4, 0, 2, 3, 31, 0, 0 }, { 2006, 4, 0, 2, 1, 1, 0, 0 } },
        { L"Newfoundland Standard Time", TRUE,
          { 2006, 4, 0, 2, 3, 32, 0, 0 }, { 2006, 4, 0, 2, 1, 2, 0, 0 } },
        { L"Newfoundland Standard Time", FALSE,
          { 2006, 4, 0, 2, 0, 0, 0, 0 }, { 2006, 4, 0, 2, 3, 30, 0, 0 } },
        { L"Newfoundland Standard Time", FALSE,
          { 2006, 4, 0, 2, 0, 1, 0, 0 }, { 2006, 4, 0, 2, 3, 31, 0, 0 } },
        { L"Newfoundland Standard Time", FALSE,
          { 2006, 4, 0, 2, 0, 2, 0, 0 }, { 2006, 4, 0, 2, 3, 32, 0, 0 } },
        { L"Newfoundland Standard Time", TRUE,
          { 2006, 10, 0, 29, 2, 30, 0, 0 }, { 2006, 10, 0, 29, 0, 0, 0, 0 } },
        { L"Newfoundland Standard Time", TRUE,
          { 2006, 10, 0, 29, 2, 31, 0, 0 }, { 2006, 10, 6, 28, 23, 1, 0, 0 } },
        { L"Newfoundland Standard Time", TRUE,
          { 2006, 10, 0, 29, 2, 32, 0, 0 }, { 2006, 10, 6, 28, 23, 2, 0, 0 } },
        { L"Newfoundland Standard Time", FALSE,
          { 2006, 10, 6, 28, 23, 0, 0, 0 }, { 2006, 10, 0, 29, 1, 30, 0, 0 } },
        { L"Newfoundland Standard Time", FALSE,
          { 2006, 10, 6, 28, 23, 1, 0, 0 }, { 2006, 10, 0, 29, 1, 31, 0, 0 } },
        { L"Newfoundland Standard Time", FALSE,
          { 2006, 10, 6, 28, 23, 2, 0, 0 }, { 2006, 10, 0, 29, 1, 32, 0, 0 } },
    };

    CheckConversions(Cases, ARRAY_SIZE(Cases));
}

static void TestFractionalTransitions(void)
{
    static const TZ_CONVERSION_CASE Cases[] =
    {
        { L"Argentina Standard Time", TRUE,
          { 2009, 3, 0, 15, 1, 59, 59, 998 }, { 2009, 3, 6, 14, 23, 59, 59, 998 } },
        { L"Argentina Standard Time", TRUE,
          { 2009, 3, 0, 15, 1, 59, 59, 999 }, { 2009, 3, 6, 14, 22, 59, 59, 999 } },
        { L"Argentina Standard Time", FALSE,
          { 2009, 3, 6, 14, 23, 59, 59, 998 }, { 2009, 3, 0, 15, 1, 59, 59, 998 } },
        { L"Argentina Standard Time", FALSE,
          { 2009, 3, 6, 14, 23, 59, 59, 999 }, { 2009, 3, 0, 15, 2, 59, 59, 999 } },
        { L"Central Brazilian Standard Time", TRUE,
          { 2009, 10, 0, 18, 3, 59, 59, 998 }, { 2009, 10, 6, 17, 23, 59, 59, 998 } },
        { L"Central Brazilian Standard Time", TRUE,
          { 2009, 10, 0, 18, 3, 59, 59, 999 }, { 2009, 10, 0, 18, 0, 59, 59, 999 } },
        { L"Egypt Standard Time", FALSE,
          { 2007, 9, 4, 6, 23, 59, 59, 998 }, { 2007, 9, 4, 6, 20, 59, 59, 998 } },
        { L"Egypt Standard Time", FALSE,
          { 2007, 9, 4, 6, 23, 59, 59, 999 }, { 2007, 9, 4, 6, 21, 59, 59, 999 } },
    };

    CheckConversions(Cases, ARRAY_SIZE(Cases));
}

static void TestAnnualTransitions(void)
{
    static const TZ_CONVERSION_CASE Cases[] =
    {
        { L"Russian Standard Time", FALSE,
          { 2011, 1, 6, 1, 0, 0, 0, 0 }, { 2010, 12, 5, 31, 21, 0, 0, 0 } },
        { L"Russian Standard Time", FALSE,
          { 2011, 1, 6, 1, 0, 30, 0, 0 }, { 2010, 12, 5, 31, 21, 30, 0, 0 } },
        { L"Russian Standard Time", TRUE,
          { 2013, 12, 2, 31, 20, 0, 0, 0 }, { 2014, 1, 3, 1, 0, 0, 0, 0 } },
        { L"Russian Standard Time", FALSE,
          { 2014, 1, 3, 1, 0, 30, 0, 0 }, { 2013, 12, 2, 31, 20, 30, 0, 0 } },
        { L"Samoa Standard Time", TRUE,
          { 2012, 1, 0, 1, 0, 0, 0, 0 }, { 2011, 12, 6, 31, 14, 0, 0, 0 } },
        { L"Samoa Standard Time", TRUE,
          { 2012, 1, 0, 1, 9, 59, 0, 0 }, { 2011, 12, 6, 31, 23, 59, 0, 0 } },
        { L"Samoa Standard Time", FALSE,
          { 2012, 1, 0, 1, 0, 0, 0, 0 }, { 2012, 1, 0, 1, 10, 0, 0, 0 } },
        { L"Samoa Standard Time", FALSE,
          { 2012, 1, 0, 1, 14, 1, 0, 0 }, { 2012, 1, 1, 2, 0, 1, 0, 0 } },
        { L"Bangladesh Standard Time", TRUE,
          { 2009, 12, 4, 31, 16, 59, 59, 999 }, { 2009, 12, 4, 31, 22, 59, 59, 999 } },
        { L"Bangladesh Standard Time", FALSE,
          { 2009, 12, 4, 31, 23, 59, 59, 998 }, { 2009, 12, 4, 31, 16, 59, 59, 998 } },
        { L"Bangladesh Standard Time", FALSE,
          { 2009, 12, 4, 31, 23, 59, 59, 999 }, { 2009, 12, 4, 31, 17, 59, 59, 999 } },
        { L"Samoa Standard Time", TRUE,
          { 2012, 1, 0, 1, 9, 59, 59, 999 }, { 2011, 12, 6, 31, 23, 59, 59, 999 } },
        { L"Samoa Standard Time", TRUE,
          { 2012, 1, 0, 1, 10, 0, 0, 0 }, { 2012, 1, 1, 2, 0, 0, 0, 0 } },
        { L"Samoa Standard Time", FALSE,
          { 2012, 1, 0, 1, 23, 59, 59, 999 }, { 2012, 1, 1, 2, 9, 59, 59, 999 } },
        { L"Samoa Standard Time", FALSE,
          { 2012, 1, 1, 2, 0, 0, 0, 0 }, { 2012, 1, 0, 1, 10, 0, 0, 0 } },
        { L"Turks And Caicos Standard Time", TRUE,
          { 2018, 1, 1, 1, 4, 0, 0, 0 }, { 2017, 12, 0, 31, 23, 0, 0, 0 } },
        { L"Volgograd Standard Time", FALSE,
          { 2019, 12, 2, 31, 23, 59, 59, 999 }, { 2019, 12, 2, 31, 19, 59, 59, 999 } },
        { L"Volgograd Standard Time", FALSE,
          { 2020, 1, 3, 1, 0, 0, 0, 0 }, { 2019, 12, 2, 31, 19, 0, 0, 0 } },
        { L"Volgograd Standard Time", TRUE,
          { 2020, 12, 4, 31, 20, 0, 0, 0 }, { 2020, 12, 4, 31, 23, 0, 0, 0 } },
    };

    CheckConversions(Cases, ARRAY_SIZE(Cases));
}

static void TestSameMonthTransitions(void)
{
    static const TZ_CONVERSION_CASE Cases[] =
    {
        { L"Fiji Standard Time", TRUE,
          { 2021, 1, 6, 16, 13, 59, 0, 0 }, { 2021, 1, 0, 17, 2, 59, 0, 0 } },
        { L"Fiji Standard Time", TRUE,
          { 2021, 1, 6, 16, 14, 0, 0, 0 }, { 2021, 1, 0, 17, 2, 0, 0, 0 } },
        { L"Fiji Standard Time", TRUE,
          { 2021, 7, 4, 1, 0, 0, 0, 0 }, { 2021, 7, 4, 1, 12, 0, 0, 0 } },
        { L"Fiji Standard Time", FALSE,
          { 2021, 7, 4, 1, 12, 0, 0, 0 }, { 2021, 7, 4, 1, 0, 0, 0, 0 } },
        { L"Tonga Standard Time", TRUE,
          { 2017, 1, 6, 14, 12, 59, 0, 0 }, { 2017, 1, 0, 15, 2, 59, 0, 0 } },
        { L"Tonga Standard Time", TRUE,
          { 2017, 1, 6, 14, 13, 0, 0, 0 }, { 2017, 1, 0, 15, 2, 0, 0, 0 } },
        { L"Tonga Standard Time", TRUE,
          { 2017, 7, 6, 1, 0, 0, 0, 0 }, { 2017, 7, 6, 1, 13, 0, 0, 0 } },
        { L"Tonga Standard Time", FALSE,
          { 2017, 7, 6, 1, 12, 0, 0, 0 }, { 2017, 6, 5, 30, 23, 0, 0, 0 } },
    };

    CheckConversions(Cases, ARRAY_SIZE(Cases));
}

static void TestMissingYearRules(BOOL (WINAPI *GetYear)(USHORT, PDYNAMIC_TIME_ZONE_INFORMATION,
                                                      LPTIME_ZONE_INFORMATION))
{
    static const LPCWSTR Keys[] = { L"", L"LiberNTLab Example Time" };
    DYNAMIC_TIME_ZONE_INFORMATION Info = { 0 };
    TIME_ZONE_INFORMATION Result, Sentinel;
    DWORD Error;
    ULONG i;
    BOOLEAN Disabled;
    BOOL Ret;

    memset(&Sentinel, 0xcc, sizeof(Sentinel));
    for (i = 0; i < ARRAY_SIZE(Keys); i++)
    {
        lstrcpyW(Info.TimeZoneKeyName, Keys[i]);
        for (Disabled = FALSE; Disabled <= TRUE; Disabled++)
        {
            Info.DynamicDaylightTimeDisabled = Disabled;
            Result = Sentinel;
            SetLastError(0xdeadbeef);
            Ret = GetYear(2024, &Info, &Result);
            Error = GetLastError();
            ok(!Ret, "Missing zone %lu, disabled %u succeeded\n", i, Disabled);
            ok(Error == ERROR_FILE_NOT_FOUND, "Missing zone %lu, disabled %u got error %lu\n", i, Disabled, Error);
            ok(!memcmp(&Result, &Sentinel, sizeof(Result)),
               "Missing zone %lu, disabled %u changed the year rule\n", i, Disabled);
        }
    }
}

static void TestYearRuleLimits(BOOL (WINAPI *GetYear)(USHORT, PDYNAMIC_TIME_ZONE_INFORMATION,
                                                     LPTIME_ZONE_INFORMATION))
{
    static const struct
    {
        USHORT Year;
        WORD DaylightMonth;
        WORD StandardMonth;
    } Cases[] =
    {
        { 0,     4, 10 },
        { 64535, 3, 11 },
        { 64536, 3, 11 },
        { 64537, 4, 10 },
        { 65535, 4, 10 },
    };
    DYNAMIC_TIME_ZONE_INFORMATION Info = { 0 };
    TIME_ZONE_INFORMATION Rule;
    ULONG i;
    BOOL Ret;

    lstrcpyW(Info.TimeZoneKeyName, L"Pacific Standard Time");
    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        memset(&Rule, 0xcc, sizeof(Rule));
        Ret = GetYear(Cases[i].Year, &Info, &Rule);
        ok(Ret, "Year %u rule failed with error %lu\n", Cases[i].Year, GetLastError());
        ok(Rule.DaylightDate.wMonth == Cases[i].DaylightMonth,
           "Year %u got daylight month %u, expected %u\n",
           Cases[i].Year, Rule.DaylightDate.wMonth, Cases[i].DaylightMonth);
        ok(Rule.StandardDate.wMonth == Cases[i].StandardMonth,
           "Year %u got standard month %u, expected %u\n",
           Cases[i].Year, Rule.StandardDate.wMonth, Cases[i].StandardMonth);
    }
}

static void TestTimeZoneNames(BOOL (WINAPI *GetYear)(USHORT, PDYNAMIC_TIME_ZONE_INFORMATION,
                                                     LPTIME_ZONE_INFORMATION))
{
    static const LPCWSTR Keys[] =
    {
        L"US Mountain Standard Time", L"UTC-11", L"Russian Standard Time",
        L"Yakutsk Standard Time", L"Pacific Standard Time",
    };
    DWORD (WINAPI *EnumZone)(DWORD, PDYNAMIC_TIME_ZONE_INFORMATION);
    DYNAMIC_TIME_ZONE_INFORMATION Info, Zones[ARRAY_SIZE(Keys)] = { { 0 } };
    TIME_ZONE_INFORMATION Rule;
    HMODULE Advapi32 = LoadLibraryW(L"advapi32.dll");
    DWORD Index, Found = 0, i;
    BOOL Ret;

    EnumZone = Advapi32 ? (PVOID)GetProcAddress(Advapi32, "EnumDynamicTimeZoneInformation") : NULL;
    if (!EnumZone)
    {
        skip("EnumDynamicTimeZoneInformation is unavailable\n");
        if (Advapi32)
            FreeLibrary(Advapi32);
        return;
    }

    for (Index = 0; EnumZone(Index, &Info) == ERROR_SUCCESS; Index++)
    {
        for (i = 0; i < ARRAY_SIZE(Keys); i++)
        {
            if (!lstrcmpW(Info.TimeZoneKeyName, Keys[i]))
            {
                Zones[i] = Info;
                Found++;
                break;
            }
        }
        if (Found == ARRAY_SIZE(Keys))
            break;
    }

    ok(Zones[0].TimeZoneKeyName[0] != 0, "US Mountain time is missing\n");
    ok(Zones[1].TimeZoneKeyName[0] != 0, "UTC-11 is missing\n");
    ok(Zones[0].StandardName[0] && lstrcmpW(Zones[0].StandardName, Zones[1].StandardName),
       "US Mountain and UTC-11 standard names did not differ\n");
    ok(Zones[0].DaylightName[0] && lstrcmpW(Zones[0].DaylightName, Zones[1].DaylightName),
       "US Mountain and UTC-11 daylight names did not differ\n");
    for (i = 0; i < ARRAY_SIZE(Keys); i++)
    {
        memset(&Rule, 0, sizeof(Rule));
        Ret = GetYear(2024, &Zones[i], &Rule);
        ok(Ret, "Zone %lu year lookup failed with error %lu\n", i, GetLastError());
        ok(Rule.StandardName[0] && !lstrcmpW(Rule.StandardName, Zones[i].StandardName),
           "Zone %lu standard names differ\n", i);
        ok(Rule.DaylightName[0] && !lstrcmpW(Rule.DaylightName, Zones[i].DaylightName),
           "Zone %lu daylight names differ\n", i);
    }
    FreeLibrary(Advapi32);
}

static void TestCurrentYearBoundary(void)
{
    static const SYSTEMTIME Dates[] =
    {
        { 2011, 12, 0, 31, 23, 30, 0, 0 },
        { 2012, 1, 0, 1, 0, 0, 0, 0 },
        { 2012, 1, 0, 1, 10, 0, 0, 0 },
        { 2014, 1, 0, 1, 1, 30, 0, 0 },
    };
    BOOL (WINAPI * const Convert[])(const DYNAMIC_TIME_ZONE_INFORMATION *, const SYSTEMTIME *, LPSYSTEMTIME) =
    {
        pSystemTimeToTzSpecificLocalTimeEx,
        pTzSpecificLocalTimeToSystemTimeEx,
    };
    DYNAMIC_TIME_ZONE_INFORMATION Info;
    SYSTEMTIME Current, Explicit;
    ULONG i, Direction;
    BOOL Ret, ExplicitRet;

    if (GetDynamicTimeZoneInformation(&Info) == TIME_ZONE_ID_INVALID ||
        !Info.TimeZoneKeyName[0] || Info.DynamicDaylightTimeDisabled)
    {
        skip("The test requires a current dynamic time zone\n");
        return;
    }

    trace("Current time zone %s\n", wine_dbgstr_w(Info.TimeZoneKeyName));
    for (i = 0; i < ARRAY_SIZE(Dates); i++)
    {
        for (Direction = 0; Direction < ARRAY_SIZE(Convert); Direction++)
        {
            memset(&Current, 0xcc, sizeof(Current));
            memset(&Explicit, 0xcc, sizeof(Explicit));
            ExplicitRet = Convert[Direction](&Info, &Dates[i], &Explicit);
            Ret = Convert[Direction](NULL, &Dates[i], &Current);
            ok(Ret && ExplicitRet, "Boundary %lu, direction %lu returned %d and %d\n",
               i, Direction, Ret, ExplicitRet);
            ok(!memcmp(&Current, &Explicit, sizeof(Current)),
               "Boundary %lu, direction %lu got %02u:%02u, expected %02u:%02u\n",
               i, Direction, Current.wHour, Current.wMinute, Explicit.wHour, Explicit.wMinute);
        }
    }
}

static void TestRecordedOpeningDate(void)
{
    static const TZ_CONVERSION_CASE Cases[] =
    {
        { L"Central Brazilian Standard Time", TRUE,
          { 1900, 1, 1, 1, 2, 0, 0, 0 }, { 1899, 12, 0, 31, 23, 0, 0, 0 } },
        { L"Central Brazilian Standard Time", TRUE,
          { 1900, 1, 1, 1, 3, 0, 0, 0 }, { 1899, 12, 0, 31, 23, 0, 0, 0 } },
        { L"Central Brazilian Standard Time", FALSE,
          { 1900, 1, 1, 1, 0, 0, 0, 0 }, { 1900, 1, 1, 1, 4, 0, 0, 0 } },
        { L"Central Brazilian Standard Time", FALSE,
          { 1900, 1, 1, 1, 0, 0, 0, 1 }, { 1900, 1, 1, 1, 4, 0, 0, 1 } },
        { L"Central Brazilian Standard Time", FALSE,
          { 1900, 1, 2, 2, 0, 0, 0, 0 }, { 1900, 1, 2, 2, 4, 0, 0, 0 } },
        { L"Central Brazilian Standard Time", FALSE,
          { 1900, 1, 4, 4, 0, 0, 0, 0 }, { 1900, 1, 4, 4, 4, 0, 0, 0 } },
    };

    CheckConversions(Cases, ARRAY_SIZE(Cases));
}

static void TestParaguayStandardTime(void)
{
    static const TZ_CONVERSION_CASE Cases[] =
    {
        { L"Paraguay Standard Time", TRUE,
          { 2024, 7, 1, 1, 12, 0, 0, 0 }, { 2024, 7, 1, 1, 8, 0, 0, 0 } },
        { L"Paraguay Standard Time", FALSE,
          { 2024, 7, 1, 1, 12, 0, 0, 0 }, { 2024, 7, 1, 1, 16, 0, 0, 0 } },
        { L"Paraguay Standard Time", TRUE,
          { 2025, 7, 2, 1, 12, 0, 0, 0 }, { 2025, 7, 2, 1, 9, 0, 0, 0 } },
        { L"Paraguay Standard Time", FALSE,
          { 2025, 7, 2, 1, 12, 0, 0, 0 }, { 2025, 7, 2, 1, 15, 0, 0, 0 } },
        { L"Paraguay Standard Time", TRUE,
          { 2050, 7, 5, 1, 12, 0, 0, 0 }, { 2050, 7, 5, 1, 9, 0, 0, 0 } },
        { L"Paraguay Standard Time", FALSE,
          { 2050, 7, 5, 1, 12, 0, 0, 0 }, { 2050, 7, 5, 1, 15, 0, 0, 0 } },
    };

    CheckConversions(Cases, ARRAY_SIZE(Cases));
}

static void TestMoroccoStandardTime(void)
{
    static const TZ_CONVERSION_CASE Cases[] =
    {
        { L"Morocco Standard Time", TRUE,
          { 2025, 4, 0, 6, 12, 0, 0, 0 }, { 2025, 4, 0, 6, 13, 0, 0, 0 } },
        { L"Morocco Standard Time", TRUE,
          { 2026, 2, 0, 15, 4, 0, 0, 0 }, { 2026, 2, 0, 15, 4, 0, 0, 0 } },
        { L"Morocco Standard Time", TRUE,
          { 2026, 3, 0, 22, 4, 0, 0, 0 }, { 2026, 3, 0, 22, 5, 0, 0, 0 } },
        { L"Morocco Standard Time", TRUE,
          { 2026, 9, 0, 20, 0, 59, 59, 999 }, { 2026, 9, 0, 20, 1, 59, 59, 999 } },
        { L"Morocco Standard Time", TRUE,
          { 2026, 9, 0, 20, 1, 0, 0, 0 }, { 2026, 9, 0, 20, 1, 0, 0, 0 } },
        { L"Morocco Standard Time", FALSE,
          { 2026, 9, 0, 20, 1, 59, 59, 999 }, { 2026, 9, 0, 20, 0, 59, 59, 999 } },
        { L"Morocco Standard Time", FALSE,
          { 2026, 9, 0, 20, 2, 0, 0, 0 }, { 2026, 9, 0, 20, 2, 0, 0, 0 } },
        { L"Morocco Standard Time", TRUE,
          { 2026, 10, 4, 1, 12, 0, 0, 0 }, { 2026, 10, 4, 1, 12, 0, 0, 0 } },
        { L"Morocco Standard Time", TRUE,
          { 2027, 1, 5, 1, 0, 0, 0, 0 }, { 2027, 1, 5, 1, 0, 0, 0, 0 } },
        { L"Morocco Standard Time", FALSE,
          { 2027, 1, 5, 1, 0, 0, 0, 0 }, { 2027, 1, 5, 1, 0, 0, 0, 0 } },
        { L"Morocco Standard Time", TRUE,
          { 2027, 2, 0, 14, 12, 0, 0, 0 }, { 2027, 2, 0, 14, 12, 0, 0, 0 } },
        { L"Morocco Standard Time", TRUE,
          { 2027, 7, 4, 1, 12, 0, 0, 0 }, { 2027, 7, 4, 1, 12, 0, 0, 0 } },
        { L"Morocco Standard Time", TRUE,
          { 2050, 7, 5, 1, 12, 0, 0, 0 }, { 2050, 7, 5, 1, 12, 0, 0, 0 } },
        { L"Morocco Standard Time", FALSE,
          { 2050, 7, 5, 1, 12, 0, 0, 0 }, { 2050, 7, 5, 1, 12, 0, 0, 0 } },
    };

    CheckConversions(Cases, ARRAY_SIZE(Cases));
}

START_TEST(GetTimeZoneInformationForYear)
{
    static const struct
    {
        WORD Year;
        BOOLEAN DynamicDisabled;
        WORD DaylightMonth;
        WORD StandardMonth;
        WORD LocalHour;
    } Cases[] =
    {
        { 2005, FALSE, 4, 10, 4 },
        { 2006, FALSE, 4, 10, 4 },
        { 2007, FALSE, 3, 11, 5 },
        { 2050, FALSE, 3, 11, 5 },
        { 2005, TRUE,  3, 11, 5 },
    };
    BOOL (WINAPI *pGetTimeZoneInformationForYear)(USHORT, PDYNAMIC_TIME_ZONE_INFORMATION, LPTIME_ZONE_INFORMATION);
    DYNAMIC_TIME_ZONE_INFORMATION Info = { 0 };
    TIME_ZONE_INFORMATION Rule;
    SYSTEMTIME Utc, Local, Back;
    BOOL Ret;
    ULONG i;
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");

    pGetTimeZoneInformationForYear = (PVOID)GetProcAddress(Kernel32, "GetTimeZoneInformationForYear");
    pSystemTimeToTzSpecificLocalTimeEx = (PVOID)GetProcAddress(Kernel32, "SystemTimeToTzSpecificLocalTimeEx");
    pTzSpecificLocalTimeToSystemTimeEx = (PVOID)GetProcAddress(Kernel32, "TzSpecificLocalTimeToSystemTimeEx");
    if (!pGetTimeZoneInformationForYear || !pSystemTimeToTzSpecificLocalTimeEx || !pTzSpecificLocalTimeToSystemTimeEx)
    {
        skip("The time-zone rule or conversion APIs are unavailable\n");
        return;
    }

    lstrcpyW(Info.TimeZoneKeyName, L"Pacific Standard Time");
    Info.Bias = 480;
    Info.DaylightBias = -60;
    SetRule(&Info.StandardDate, 11, 0, 1, 2);
    SetRule(&Info.DaylightDate, 3, 0, 2, 2);

    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        Info.DynamicDaylightTimeDisabled = Cases[i].DynamicDisabled;
        memset(&Rule, 0xcc, sizeof(Rule));
        Ret = pGetTimeZoneInformationForYear(Cases[i].Year, &Info, &Rule);
        ok(Ret, "Case %lu: year rule failed, error %lu\n", i, GetLastError());
        ok(Rule.DaylightDate.wMonth == Cases[i].DaylightMonth && Rule.StandardDate.wMonth == Cases[i].StandardMonth,
           "Case %lu: got daylight/standard months %u/%u, expected %u/%u\n", i, Rule.DaylightDate.wMonth,
           Rule.StandardDate.wMonth, Cases[i].DaylightMonth, Cases[i].StandardMonth);

        Utc = (SYSTEMTIME){ Cases[i].Year, 3, 0, 20, 12, 30, 0, 0 };
        Local = (SYSTEMTIME){ Cases[i].Year, 3, 0, 20, Cases[i].LocalHour, 30, 0, 0 };
        memset(&Back, 0xcc, sizeof(Back));
        Ret = pSystemTimeToTzSpecificLocalTimeEx(&Info, &Utc, &Back);
        ok(Ret, "Case %lu: UTC conversion failed, error %lu\n", i, GetLastError());
        Back.wDayOfWeek = 0;
        ok(!memcmp(&Local, &Back, sizeof(Local)), "Case %lu: UTC conversion got hour %u, expected %u\n",
           i, Back.wHour, Local.wHour);
        memset(&Back, 0xcc, sizeof(Back));
        Ret = pTzSpecificLocalTimeToSystemTimeEx(&Info, &Local, &Back);
        ok(Ret, "Case %lu: local conversion failed, error %lu\n", i, GetLastError());
        Back.wDayOfWeek = 0;
        ok(!memcmp(&Utc, &Back, sizeof(Utc)), "Case %lu: local conversion got hour %u, expected %u\n",
           i, Back.wHour, Utc.wHour);
    }
    TestYearRuleLimits(pGetTimeZoneInformationForYear);
    TestTimeZoneNames(pGetTimeZoneInformationForYear);
    TestMissingYearRules(pGetTimeZoneInformationForYear);
    TestNamedConversions();
    TestFractionalTransitions();
    TestAnnualTransitions();
    TestSeasonalTransitions();
    TestSameMonthTransitions();
    TestCurrentYearBoundary();
    TestRecordedOpeningDate();
    TestParaguayStandardTime();
    TestMoroccoStandardTime();
}

static void TestCurrentZone(void)
{
    SYSTEMTIME Utc, LocalEx, Local, Back;
    BOOL Ret;

    GetSystemTime(&Utc);
    Utc.wMilliseconds = 0;

    memset(&LocalEx, 0xcc, sizeof(LocalEx));
    Ret = pSystemTimeToTzSpecificLocalTimeEx(NULL, &Utc, &LocalEx);
    ok(Ret, "SystemTimeToTzSpecificLocalTimeEx(NULL) failed, error %lu\n", GetLastError());
    Ret = SystemTimeToTzSpecificLocalTime(NULL, &Utc, &Local);
    ok(Ret, "SystemTimeToTzSpecificLocalTime(NULL) failed, error %lu\n", GetLastError());
    ok(memcmp(&LocalEx, &Local, sizeof(Local)) == 0, "Ex got %02u:%02u, non-Ex got %02u:%02u\n",
       LocalEx.wHour, LocalEx.wMinute, Local.wHour, Local.wMinute);

    memset(&Back, 0xcc, sizeof(Back));
    Ret = pTzSpecificLocalTimeToSystemTimeEx(NULL, &LocalEx, &Back);
    ok(Ret, "TzSpecificLocalTimeToSystemTimeEx(NULL) failed, error %lu\n", GetLastError());
    ok(memcmp(&Back, &Utc, sizeof(Utc)) == 0, "Round trip got %02u:%02u, expected %02u:%02u\n",
       Back.wHour, Back.wMinute, Utc.wHour, Utc.wMinute);
}

static void TestInvalid(void)
{
    SYSTEMTIME Valid = { 2004, 7, 0, 1, 12, 0, 0, 0 };
    SYSTEMTIME BadMonth = { 2004, 13, 0, 1, 12, 0, 0, 0 };
    DYNAMIC_TIME_ZONE_INFORMATION Zone = { 0 };
    SYSTEMTIME Result;
    BOOL Ret;

    lstrcpyW(Zone.TimeZoneKeyName, L"UTC");

    SetLastError(0xdeadbeef);
    Ret = pSystemTimeToTzSpecificLocalTimeEx(&Zone, NULL, &Result);
    ok(!Ret, "NULL universal time succeeded\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "Got error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Ret = pSystemTimeToTzSpecificLocalTimeEx(&Zone, &Valid, NULL);
    ok(!Ret, "NULL local time succeeded\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "Got error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Ret = pTzSpecificLocalTimeToSystemTimeEx(&Zone, NULL, &Result);
    ok(!Ret, "NULL local time succeeded\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "Got error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Ret = pTzSpecificLocalTimeToSystemTimeEx(&Zone, &Valid, NULL);
    ok(!Ret, "NULL universal time succeeded\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "Got error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Ret = pSystemTimeToTzSpecificLocalTimeEx(&Zone, &BadMonth, &Result);
    ok(!Ret, "Month 13 succeeded\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "Got error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Ret = pTzSpecificLocalTimeToSystemTimeEx(&Zone, &BadMonth, &Result);
    ok(!Ret, "Month 13 succeeded\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "Got error %lu\n", GetLastError());
}

START_TEST(TzSpecificLocalTimeEx)
{
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");

    pSystemTimeToTzSpecificLocalTimeEx = (PVOID)GetProcAddress(Kernel32, "SystemTimeToTzSpecificLocalTimeEx");
    pTzSpecificLocalTimeToSystemTimeEx = (PVOID)GetProcAddress(Kernel32, "TzSpecificLocalTimeToSystemTimeEx");
    if (!pSystemTimeToTzSpecificLocalTimeEx || !pTzSpecificLocalTimeToSystemTimeEx)
    {
        ok(FALSE, "SystemTimeToTzSpecificLocalTimeEx or TzSpecificLocalTimeToSystemTimeEx is not exported\n");
        return;
    }

    TestSeasonalTransitions();
    TestDynamic();
    TestCurrentZone();
    TestInvalid();
}
