/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for the CALDATETIME calendar functions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "precomp.h"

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

static BOOL (WINAPI *pAdjustCalendarDate)(LPCALDATETIME, CALDATETIME_DATEUNIT, INT);
static BOOL (WINAPI *pConvertCalDateTimeToSystemTime)(const LPCALDATETIME, SYSTEMTIME *);
static BOOL (WINAPI *pConvertSystemTimeToCalDateTime)(const SYSTEMTIME *, CALID, LPCALDATETIME);
static int (WINAPI *pGetCalendarDateFormatEx)(LPCWSTR, DWORD, const LPCALDATETIME, LPCWSTR, LPWSTR, int);
static BOOL (WINAPI *pGetCalendarSupportedDateRange)(CALID, LPCALDATETIME, LPCALDATETIME);
static BOOL (WINAPI *pIsCalendarLeapYear)(CALID, UINT, UINT);
static BOOL (WINAPI *pUpdateCalendarDayOfWeek)(LPCALDATETIME);

static CALDATETIME MakeCal(CALID CalId, UINT Era, UINT Year, UINT Month, UINT Day)
{
    CALDATETIME Cal;

    ZeroMemory(&Cal, sizeof(Cal));
    Cal.CalId = CalId;
    Cal.Era = Era;
    Cal.Year = Year;
    Cal.Month = Month;
    Cal.Day = Day;
    Cal.DayOfWeek = 0xdeadbeef;
    return Cal;
}

#define ok_cal(Cal, ECalId, EEra, EYear, EMonth, EDay, EDow) \
    ok((Cal).CalId == (ECalId) && (Cal).Era == (EEra) && (Cal).Year == (EYear) && (Cal).Month == (EMonth) && \
       (Cal).Day == (EDay) && (Cal).DayOfWeek == (EDow), \
       "Got cal %lu era %u %u-%u-%u dow %u, expected cal %u era %u %u-%u-%u dow %u\n", \
       (Cal).CalId, (Cal).Era, (Cal).Year, (Cal).Month, (Cal).Day, (Cal).DayOfWeek, \
       (UINT)(ECalId), (UINT)(EEra), (UINT)(EYear), (UINT)(EMonth), (UINT)(EDay), (UINT)(EDow))

#define ok_error(Ret, Error) \
    do { ok(!(Ret), "Call succeeded\n"); ok(GetLastError() == (Error), "Got error %lu, expected %lu\n", GetLastError(), (DWORD)(Error)); } while (0)

#define ok_out_of_range(Ret) \
    do { ok(!(Ret), "Call succeeded\n"); ok(GetLastError() != 0xdeadbeef && GetLastError() != ERROR_SUCCESS, "No error set\n"); \
         trace("Out-of-range date error %lu\n", GetLastError()); } while (0)

static void TestIsCalendarLeapYear(void)
{
    static const struct
    {
        CALID Calendar;
        UINT Year;
    } Cases[] =
    {
        {CAL_GREGORIAN_US, 0},
        {CAL_GREGORIAN_ME_FRENCH, 10000},
        {CAL_GREGORIAN_ARABIC, 0},
        {CAL_GREGORIAN_XLIT_ENGLISH, 10000},
        {CAL_GREGORIAN_XLIT_FRENCH, 0},
        {CAL_TAIWAN, 8089},
        {CAL_KOREA, 12333},
        {CAL_THAI, 10543},
    };
    UINT i;
    BOOL Ret;

    ok(pIsCalendarLeapYear(CAL_GREGORIAN, 2000, 1) == TRUE, "2000 is a leap year\n");
    ok(pIsCalendarLeapYear(CAL_GREGORIAN, 2004, 1) == TRUE, "2004 is a leap year\n");
    ok(pIsCalendarLeapYear(CAL_GREGORIAN, 1900, 1) == FALSE, "1900 is not a leap year\n");
    ok(pIsCalendarLeapYear(CAL_GREGORIAN, 2001, 1) == FALSE, "2001 is not a leap year\n");
    ok(pIsCalendarLeapYear(CAL_GREGORIAN_US, 2400, 1) == TRUE, "2400 is a leap year\n");
    ok(pIsCalendarLeapYear(CAL_TAIWAN, 89, 1) == TRUE, "Taiwan 89 (2000) is a leap year\n");
    ok(pIsCalendarLeapYear(CAL_THAI, 2543, 1) == TRUE, "Thai 2543 (2000) is a leap year\n");
    ok(pIsCalendarLeapYear(CAL_KOREA, 4333, 1) == TRUE, "Korea 4333 (2000) is a leap year\n");
    ok(pIsCalendarLeapYear(CAL_JAPAN, 12, 4) == TRUE, "Heisei 12 (2000) is a leap year\n");
    ok(pIsCalendarLeapYear(CAL_JAPAN, 2, 5) == TRUE, "Reiwa 2 (2020) is a leap year\n");
    ok(pIsCalendarLeapYear(CAL_JAPAN, 3, 5) == FALSE, "Reiwa 3 (2021) is not a leap year\n");

    SetLastError(0xdeadbeef);
    Ret = pIsCalendarLeapYear(CAL_GREGORIAN, 2000, 0);
    ok_error(Ret, ERROR_INVALID_PARAMETER);
    SetLastError(0xdeadbeef);
    Ret = pIsCalendarLeapYear(CAL_GREGORIAN, 2000, 2);
    ok_error(Ret, ERROR_INVALID_PARAMETER);
    SetLastError(0xdeadbeef);
    Ret = pIsCalendarLeapYear(0, 2000, 1);
    ok_error(Ret, ERROR_INVALID_PARAMETER);
    SetLastError(0xdeadbeef);
    Ret = pIsCalendarLeapYear(CAL_GREGORIAN, 10000, 1);
    ok_error(Ret, ERROR_NOT_OWNER);

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        SetLastError(0xdeadbeef);
        Ret = pIsCalendarLeapYear(Cases[i].Calendar, Cases[i].Year, 1);
        ok_error(Ret, ERROR_NOT_OWNER);
    }
}

static void TestConvertSystemTimeToCalDateTime(void)
{
    SYSTEMTIME st = { 2008, 3, 5, 14, 13, 45, 30, 250 };
    CALDATETIME Cal;
    BOOL Ret;

    memset(&Cal, 0xcc, sizeof(Cal));
    Ret = pConvertSystemTimeToCalDateTime(&st, CAL_GREGORIAN, &Cal);
    ok(Ret, "ConvertSystemTimeToCalDateTime failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_GREGORIAN, 1, 2008, 3, 14, 5);
    ok(Cal.Hour == 13 && Cal.Minute == 45 && Cal.Second == 30, "Got %u:%u:%u\n", Cal.Hour, Cal.Minute, Cal.Second);
    ok(Cal.Tick == 2500000, "Got tick %lu\n", Cal.Tick);

    Ret = pConvertSystemTimeToCalDateTime(&st, CAL_TAIWAN, &Cal);
    ok(Ret, "CAL_TAIWAN failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_TAIWAN, 1, 97, 3, 14, 5);
    Ret = pConvertSystemTimeToCalDateTime(&st, CAL_THAI, &Cal);
    ok(Ret, "CAL_THAI failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_THAI, 1, 2551, 3, 14, 5);
    Ret = pConvertSystemTimeToCalDateTime(&st, CAL_KOREA, &Cal);
    ok(Ret, "CAL_KOREA failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_KOREA, 1, 4341, 3, 14, 5);

    st.wYear = 2019; st.wMonth = 4; st.wDay = 30; st.wDayOfWeek = 2;
    Ret = pConvertSystemTimeToCalDateTime(&st, CAL_JAPAN, &Cal);
    ok(Ret, "CAL_JAPAN failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_JAPAN, 4, 31, 4, 30, 2);
    st.wMonth = 5; st.wDay = 1; st.wDayOfWeek = 3;
    Ret = pConvertSystemTimeToCalDateTime(&st, CAL_JAPAN, &Cal);
    ok(Ret, "CAL_JAPAN failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_JAPAN, 5, 1, 5, 1, 3);

    st.wYear = 1601; st.wMonth = 1; st.wDay = 1; st.wDayOfWeek = 1; st.wMilliseconds = 0;
    Ret = pConvertSystemTimeToCalDateTime(&st, CAL_GREGORIAN, &Cal);
    ok(Ret, "1601-01-01 failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_GREGORIAN, 1, 1601, 1, 1, 1);

    SetLastError(0xdeadbeef);
    st.wYear = 1600; st.wMonth = 12; st.wDay = 31;
    Ret = pConvertSystemTimeToCalDateTime(&st, CAL_GREGORIAN, &Cal);
    ok_error(Ret, ERROR_INVALID_PARAMETER);

    SetLastError(0xdeadbeef);
    st.wYear = 1911;
    Ret = pConvertSystemTimeToCalDateTime(&st, CAL_TAIWAN, &Cal);
    ok_error(Ret, ERROR_INVALID_PARAMETER);

    SetLastError(0xdeadbeef);
    st.wYear = 2008; st.wMonth = 13;
    Ret = pConvertSystemTimeToCalDateTime(&st, CAL_GREGORIAN, &Cal);
    ok_error(Ret, ERROR_INVALID_PARAMETER);

    st.wMonth = 3;
    SetLastError(0xdeadbeef);
    Ret = pConvertSystemTimeToCalDateTime(&st, 0, &Cal);
    ok_error(Ret, ERROR_INVALID_PARAMETER);
    SetLastError(0xdeadbeef);
    Ret = pConvertSystemTimeToCalDateTime(NULL, CAL_GREGORIAN, &Cal);
    ok_error(Ret, ERROR_INVALID_PARAMETER);
    SetLastError(0xdeadbeef);
    Ret = pConvertSystemTimeToCalDateTime(&st, CAL_GREGORIAN, NULL);
    ok_error(Ret, ERROR_INVALID_PARAMETER);
}

static void TestConvertCalDateTimeToSystemTime(void)
{
    CALDATETIME Cal = MakeCal(CAL_GREGORIAN, 1, 2008, 3, 14);
    SYSTEMTIME st, Back;
    CALDATETIME Bad;
    BOOL Ret;

    Cal.DayOfWeek = 5;
    Cal.Hour = 13; Cal.Minute = 45; Cal.Second = 30; Cal.Tick = 2500000;
    memset(&st, 0xcc, sizeof(st));
    Ret = pConvertCalDateTimeToSystemTime(&Cal, &st);
    ok(Ret, "ConvertCalDateTimeToSystemTime failed, error %lu\n", GetLastError());
    ok(st.wYear == 2008 && st.wMonth == 3 && st.wDay == 14 && st.wDayOfWeek == 5 &&
       st.wHour == 13 && st.wMinute == 45 && st.wSecond == 30 && st.wMilliseconds == 250,
       "Got %u-%u-%u dow %u %u:%u:%u.%u\n", st.wYear, st.wMonth, st.wDay, st.wDayOfWeek,
       st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);

    Ret = pConvertSystemTimeToCalDateTime(&st, CAL_GREGORIAN, &Cal);
    ok(Ret, "ConvertSystemTimeToCalDateTime failed, error %lu\n", GetLastError());
    Ret = pConvertCalDateTimeToSystemTime(&Cal, &Back);
    ok(Ret && memcmp(&st, &Back, sizeof(st)) == 0, "Round trip changed the time\n");

    Cal = MakeCal(CAL_JAPAN, 5, 1, 5, 1);
    Cal.DayOfWeek = 3;
    Ret = pConvertCalDateTimeToSystemTime(&Cal, &st);
    ok(Ret, "CAL_JAPAN failed, error %lu\n", GetLastError());
    ok(st.wYear == 2019 && st.wMonth == 5 && st.wDay == 1 && st.wDayOfWeek == 3,
       "Got %u-%u-%u dow %u\n", st.wYear, st.wMonth, st.wDay, st.wDayOfWeek);

    Cal = MakeCal(CAL_TAIWAN, 1, 97, 3, 14);
    Cal.DayOfWeek = 5;
    Ret = pConvertCalDateTimeToSystemTime(&Cal, &st);
    ok(Ret && st.wYear == 2008, "CAL_TAIWAN got %u, error %lu\n", st.wYear, GetLastError());

    Bad = MakeCal(CAL_GREGORIAN, 1, 2008, 13, 1);
    SetLastError(0xdeadbeef);
    ok_error(pConvertCalDateTimeToSystemTime(&Bad, &st), ERROR_INVALID_PARAMETER);
    Bad = MakeCal(CAL_GREGORIAN, 1, 2007, 2, 29);
    SetLastError(0xdeadbeef);
    ok_error(pConvertCalDateTimeToSystemTime(&Bad, &st), ERROR_INVALID_PARAMETER);
    Bad = MakeCal(CAL_GREGORIAN, 1, 2008, 3, 14);
    Bad.Hour = 24;
    SetLastError(0xdeadbeef);
    ok_error(pConvertCalDateTimeToSystemTime(&Bad, &st), ERROR_INVALID_PARAMETER);
    Bad.Hour = 0;
    Bad.Tick = 10000000;
    SetLastError(0xdeadbeef);
    ok_error(pConvertCalDateTimeToSystemTime(&Bad, &st), ERROR_INVALID_PARAMETER);
    Bad = MakeCal(CAL_GREGORIAN, 2, 2008, 3, 14);
    SetLastError(0xdeadbeef);
    ok_error(pConvertCalDateTimeToSystemTime(&Bad, &st), ERROR_INVALID_PARAMETER);
    Bad = MakeCal(CAL_GREGORIAN, 1, 1600, 12, 31);
    SetLastError(0xdeadbeef);
    ok_out_of_range(pConvertCalDateTimeToSystemTime(&Bad, &st));
    SetLastError(0xdeadbeef);
    ok_error(pConvertCalDateTimeToSystemTime(NULL, &st), ERROR_INVALID_PARAMETER);
}

static void TestUpdateCalendarDayOfWeek(void)
{
    CALDATETIME Cal;
    BOOL Ret;

    Cal = MakeCal(CAL_GREGORIAN, 1, 2008, 3, 14);
    Cal.Hour = 7;
    Ret = pUpdateCalendarDayOfWeek(&Cal);
    ok(Ret, "UpdateCalendarDayOfWeek failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_GREGORIAN, 1, 2008, 3, 14, 5);
    ok(Cal.Hour == 7, "Hour changed to %u\n", Cal.Hour);

    Cal = MakeCal(CAL_GREGORIAN, 1, 1601, 1, 1);
    ok(pUpdateCalendarDayOfWeek(&Cal) && Cal.DayOfWeek == 1, "1601-01-01 got dow %u\n", Cal.DayOfWeek);
    Cal = MakeCal(CAL_GREGORIAN, 1, 9999, 12, 31);
    ok(pUpdateCalendarDayOfWeek(&Cal) && Cal.DayOfWeek == 5, "9999-12-31 got dow %u\n", Cal.DayOfWeek);
    Cal = MakeCal(CAL_JAPAN, 4, 31, 4, 30);
    ok(pUpdateCalendarDayOfWeek(&Cal) && Cal.DayOfWeek == 2, "Heisei 31-04-30 got dow %u\n", Cal.DayOfWeek);

    Cal = MakeCal(CAL_GREGORIAN, 1, 2008, 3, 32);
    SetLastError(0xdeadbeef);
    ok_error(pUpdateCalendarDayOfWeek(&Cal), ERROR_INVALID_PARAMETER);
    ok(Cal.DayOfWeek == 0xdeadbeef, "Failed call changed DayOfWeek to %u\n", Cal.DayOfWeek);
    Cal = MakeCal(CAL_GREGORIAN, 1, 10000, 1, 1);
    SetLastError(0xdeadbeef);
    ok_out_of_range(pUpdateCalendarDayOfWeek(&Cal));
    SetLastError(0xdeadbeef);
    ok_error(pUpdateCalendarDayOfWeek(NULL), ERROR_INVALID_PARAMETER);
}

static void TestAdjustCalendarDate(void)
{
    CALDATETIME Cal, Saved;
    BOOL Ret;

    Cal = MakeCal(CAL_GREGORIAN, 1, 2008, 2, 28);
    Cal.DayOfWeek = 4;
    Cal.Hour = 10; Cal.Minute = 20; Cal.Second = 30; Cal.Tick = 40;
    Ret = pAdjustCalendarDate(&Cal, DayUnit, 1);
    ok(Ret, "DayUnit failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_GREGORIAN, 1, 2008, 2, 29, 5);
    ok(Cal.Hour == 10 && Cal.Minute == 20 && Cal.Second == 30 && Cal.Tick == 40, "Time changed\n");

    Ret = pAdjustCalendarDate(&Cal, WeekUnit, -1);
    ok(Ret, "WeekUnit failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_GREGORIAN, 1, 2008, 2, 22, 5);

    Cal = MakeCal(CAL_GREGORIAN, 1, 2008, 1, 31);
    Cal.DayOfWeek = 4;
    Ret = pAdjustCalendarDate(&Cal, MonthUnit, 1);
    ok(Ret, "MonthUnit failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_GREGORIAN, 1, 2008, 2, 29, 5);

    Cal = MakeCal(CAL_GREGORIAN, 1, 2008, 3, 15);
    Cal.DayOfWeek = 6;
    Ret = pAdjustCalendarDate(&Cal, MonthUnit, -13);
    ok(Ret, "MonthUnit -13 failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_GREGORIAN, 1, 2007, 2, 15, 4);

    Cal = MakeCal(CAL_GREGORIAN, 1, 2008, 2, 29);
    Cal.DayOfWeek = 5;
    Ret = pAdjustCalendarDate(&Cal, YearUnit, 1);
    ok(Ret, "YearUnit failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_GREGORIAN, 1, 2009, 2, 28, 6);

    Cal = MakeCal(CAL_JAPAN, 4, 31, 4, 30);
    Cal.DayOfWeek = 2;
    Ret = pAdjustCalendarDate(&Cal, DayUnit, 1);
    ok(Ret, "CAL_JAPAN DayUnit failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_JAPAN, 5, 1, 5, 1, 3);

    Cal = MakeCal(CAL_GREGORIAN, 1, 9999, 12, 31);
    Saved = Cal;
    SetLastError(0xdeadbeef);
    ok_out_of_range(pAdjustCalendarDate(&Cal, DayUnit, 1));
    ok(memcmp(&Cal, &Saved, sizeof(Cal)) == 0, "Failed call changed the date\n");
    Cal = MakeCal(CAL_GREGORIAN, 1, 1601, 1, 1);
    SetLastError(0xdeadbeef);
    ok_out_of_range(pAdjustCalendarDate(&Cal, YearUnit, -1));

    Cal = MakeCal(CAL_GREGORIAN, 1, 2008, 3, 14);
    SetLastError(0xdeadbeef);
    ok_error(pAdjustCalendarDate(&Cal, HourUnit, 1), ERROR_INVALID_PARAMETER);
    SetLastError(0xdeadbeef);
    ok_error(pAdjustCalendarDate(&Cal, EraUnit, 1), ERROR_INVALID_PARAMETER);
    Cal = MakeCal(CAL_GREGORIAN, 1, 2008, 13, 14);
    SetLastError(0xdeadbeef);
    ok_error(pAdjustCalendarDate(&Cal, DayUnit, 1), ERROR_INVALID_PARAMETER);
    SetLastError(0xdeadbeef);
    ok_error(pAdjustCalendarDate(NULL, DayUnit, 1), ERROR_INVALID_PARAMETER);
}

static void TestGetCalendarSupportedDateRange(void)
{
    CALDATETIME Min, Max;
    BOOL Ret;

    memset(&Min, 0xcc, sizeof(Min));
    memset(&Max, 0xcc, sizeof(Max));
    Ret = pGetCalendarSupportedDateRange(CAL_GREGORIAN, &Min, &Max);
    ok(Ret, "GetCalendarSupportedDateRange failed, error %lu\n", GetLastError());
    ok_cal(Min, CAL_GREGORIAN, 1, 1, 1, 1, 1);
    ok(Min.Hour == 0 && Min.Minute == 0 && Min.Second == 0 && Min.Tick == 0, "Min time %u:%u:%u.%lu\n",
       Min.Hour, Min.Minute, Min.Second, Min.Tick);
    ok_cal(Max, CAL_GREGORIAN, 1, 9999, 12, 31, 5);
    ok(Max.Hour == 23 && Max.Minute == 59 && Max.Second == 59 && Max.Tick == 9999999, "Max time %u:%u:%u.%lu\n",
       Max.Hour, Max.Minute, Max.Second, Max.Tick);

    Ret = pGetCalendarSupportedDateRange(CAL_TAIWAN, &Min, &Max);
    ok(Ret, "CAL_TAIWAN failed, error %lu\n", GetLastError());
    ok_cal(Min, CAL_TAIWAN, 1, 1, 1, 1, 1);

    SetLastError(0xdeadbeef);
    ok_error(pGetCalendarSupportedDateRange(0, &Min, &Max), ERROR_INVALID_PARAMETER);
    SetLastError(0xdeadbeef);
    ok_error(pGetCalendarSupportedDateRange(CAL_GREGORIAN, NULL, &Max), ERROR_INVALID_PARAMETER);
    SetLastError(0xdeadbeef);
    ok_error(pGetCalendarSupportedDateRange(CAL_GREGORIAN, &Min, NULL), ERROR_INVALID_PARAMETER);
}

static void TestGetCalendarDateFormatEx(void)
{
    static const WCHAR Format[] = L"dddd, MMMM dd, yyyy";
    CALDATETIME Cal = MakeCal(CAL_GREGORIAN, 1, 2008, 3, 14);
    SYSTEMTIME st = { 2008, 3, 5, 14, 0, 0, 0, 0 };
    WCHAR Buffer[80], Expected[80];
    int Ret, ExpectedRet;

    Cal.DayOfWeek = st.wDayOfWeek;
    memset(Buffer, 0x55, sizeof(Buffer));
    Ret = pGetCalendarDateFormatEx(L"en-US", 0, &Cal, Format, Buffer, ARRAY_SIZE(Buffer));
    ok(Ret == TRUE, "Got %d, error %lu\n", Ret, GetLastError());
    ok(wcscmp(Buffer, L"Friday, March 14, 2008") == 0, "Got %S\n", Buffer);

    SetLastError(0xdeadbeef);
    Ret = pGetCalendarDateFormatEx(L"en-US", 0, &Cal, Format, NULL, 0);
    ok_error(Ret, ERROR_INSUFFICIENT_BUFFER);

    ExpectedRet = GetDateFormatEx(L"en-US", DATE_LONGDATE, &st, NULL, Expected, ARRAY_SIZE(Expected), NULL);
    ok(ExpectedRet > 0, "GetDateFormatEx failed, error %lu\n", GetLastError());
    memset(Buffer, 0x55, sizeof(Buffer));
    Ret = pGetCalendarDateFormatEx(L"en-US", DATE_LONGDATE, &Cal, NULL, Buffer, ARRAY_SIZE(Buffer));
    ok(Ret == TRUE && wcscmp(Buffer, Expected) == 0, "Got %d %S, expected %S\n", Ret, Buffer, Expected);

    SetLastError(0xdeadbeef);
    Ret = pGetCalendarDateFormatEx(L"en-US", 0, &Cal, Format, Buffer, 5);
    ok_error(Ret, ERROR_INSUFFICIENT_BUFFER);
    SetLastError(0xdeadbeef);
    Ret = pGetCalendarDateFormatEx(L"en-US", 0, &Cal, Format, NULL, 10);
    ok_error(Ret, ERROR_INVALID_PARAMETER);
    SetLastError(0xdeadbeef);
    Ret = pGetCalendarDateFormatEx(L"en-US", DATE_LONGDATE, &Cal, Format, Buffer, ARRAY_SIZE(Buffer));
    ok_error(Ret, ERROR_INVALID_FLAGS);
    SetLastError(0xdeadbeef);
    Ret = pGetCalendarDateFormatEx(L"en-US", DATE_SHORTDATE | DATE_LONGDATE, &Cal, NULL, Buffer, ARRAY_SIZE(Buffer));
    ok_error(Ret, ERROR_INVALID_FLAGS);
    SetLastError(0xdeadbeef);
    Ret = pGetCalendarDateFormatEx(L"en-US", DATE_LTRREADING | DATE_RTLREADING, &Cal, NULL, Buffer, ARRAY_SIZE(Buffer));
    ok_error(Ret, ERROR_INVALID_FLAGS);

    Cal.Day = 32;
    SetLastError(0xdeadbeef);
    Ret = pGetCalendarDateFormatEx(L"en-US", 0, &Cal, Format, Buffer, ARRAY_SIZE(Buffer));
    ok_error(Ret, ERROR_INVALID_PARAMETER);
    Cal = MakeCal(CAL_GREGORIAN, 1, 1600, 12, 31);
    SetLastError(0xdeadbeef);
    Ret = pGetCalendarDateFormatEx(L"en-US", 0, &Cal, Format, Buffer, ARRAY_SIZE(Buffer));
    ok_out_of_range(Ret);
    SetLastError(0xdeadbeef);
    Ret = pGetCalendarDateFormatEx(L"en-US", 0, NULL, Format, Buffer, ARRAY_SIZE(Buffer));
    ok_error(Ret, ERROR_INVALID_PARAMETER);
}

static void TestOwnCalendarLeapYears(void)
{
    static const struct
    {
        CALID Calendar;
        UINT Year, Era;
        DWORD Error;
    } Tests[] =
    {
        {CAL_HIJRI, 0, 1, ERROR_NOT_OWNER},
        {CAL_HIJRI, 9667, 1, ERROR_NOT_OWNER},
        {CAL_HEBREW, 5342, 1, ERROR_NOT_OWNER},
        {CAL_UMALQURA, 1, 1, ERROR_NOT_OWNER},
        {CAL_PERSIAN, 9379, 1, ERROR_INVALID_PARAMETER},
        {CAL_HIJRI, 1445, 6, ERROR_INVALID_PARAMETER},
    };
    UINT i;
    BOOL Ret;

    ok(pIsCalendarLeapYear(CAL_HIJRI, 1445, 1) == TRUE, "Hijri 1445 is a leap year\n");
    ok(pIsCalendarLeapYear(CAL_HIJRI, 1446, 1) == FALSE, "Hijri 1446 is not a leap year\n");
    ok(pIsCalendarLeapYear(CAL_HEBREW, 5784, 1) == TRUE, "Hebrew 5784 is a leap year\n");
    ok(pIsCalendarLeapYear(CAL_HEBREW, 5785, 1) == FALSE, "Hebrew 5785 is not a leap year\n");
    ok(pIsCalendarLeapYear(CAL_PERSIAN, 1403, 1) == TRUE, "Persian 1403 is a leap year\n");
    ok(pIsCalendarLeapYear(CAL_PERSIAN, 1402, 1) == FALSE, "Persian 1402 is not a leap year\n");
    ok(pIsCalendarLeapYear(CAL_PERSIAN, 1404, 1) == FALSE, "Persian 1404 is not a leap year\n");
    ok(pIsCalendarLeapYear(CAL_UMALQURA, 1447, 1) == TRUE, "UmAlQura 1447 is a leap year\n");
    ok(pIsCalendarLeapYear(CAL_UMALQURA, 1446, 1) == FALSE, "UmAlQura 1446 is not a leap year\n");

    SetLastError(0xdeadbeef);
    Ret = pIsCalendarLeapYear(CAL_HIJRI, 1445, 2);
    ok_error(Ret, ERROR_INVALID_PARAMETER);
    SetLastError(0xdeadbeef);
    Ret = pIsCalendarLeapYear(CAL_HEBREW, 5784, 0);
    ok_error(Ret, ERROR_INVALID_PARAMETER);
    SetLastError(0xdeadbeef);
    Ret = pIsCalendarLeapYear(CAL_HEBREW, 6000, 1);
    ok_error(Ret, ERROR_NOT_OWNER);
    SetLastError(0xdeadbeef);
    Ret = pIsCalendarLeapYear(CAL_UMALQURA, 1501, 1);
    ok_error(Ret, ERROR_NOT_OWNER);
    SetLastError(0xdeadbeef);
    Ret = pIsCalendarLeapYear(CAL_UMALQURA, 1317, 1);
    ok_error(Ret, ERROR_NOT_OWNER);

    for (i = 0; i < ARRAYSIZE(Tests); ++i)
    {
        SetLastError(0xdeadbeef);
        Ret = pIsCalendarLeapYear(Tests[i].Calendar, Tests[i].Year, Tests[i].Era);
        ok_error(Ret, Tests[i].Error);
    }
}

static void TestOwnCalendarConversions(void)
{
    static const struct
    {
        WORD Year, Month, Day;
        CALID CalId;
        UINT CalYear, CalMonth, CalDay, DayOfWeek;
    } Tests[] =
    {
        { 2001,  1,  1, CAL_HIJRI,    1421, 10,  6, 1 },
        { 9999, 12, 31, CAL_HIJRI,    9666,  4,  3, 5 },
        { 2001,  1,  1, CAL_HEBREW,   5761,  4,  6, 1 },
        { 2024, 10,  3, CAL_HEBREW,   5785,  1,  1, 4 },
        { 2024,  4, 23, CAL_HEBREW,   5784,  8, 15, 2 },
        { 2024,  3, 11, CAL_HEBREW,   5784,  7,  1, 1 },
        { 2025,  3, 14, CAL_HEBREW,   5785,  6, 14, 5 },
        { 2239,  9, 29, CAL_HEBREW,   5999, 13, 29, 0 },
        { 2002,  3, 21, CAL_PERSIAN,  1381,  1,  1, 4 },
        { 2024,  3, 20, CAL_PERSIAN,  1403,  1,  1, 3 },
        { 2025,  3, 20, CAL_PERSIAN,  1403, 12, 30, 4 },
        { 2025,  3, 21, CAL_PERSIAN,  1404,  1,  1, 5 },
        { 9999, 12, 31, CAL_PERSIAN,  9378, 10, 13, 5 },
        { 1900,  4, 30, CAL_UMALQURA, 1318,  1,  1, 1 },
        { 2024,  3, 11, CAL_UMALQURA, 1445,  9,  1, 1 },
        { 2024,  4, 10, CAL_UMALQURA, 1445, 10,  1, 3 },
        { 2024,  7,  7, CAL_UMALQURA, 1446,  1,  1, 0 },
        { 2077, 11, 16, CAL_UMALQURA, 1500, 12, 30, 2 },
    };
    static const struct
    {
        WORD Year, Month, Day, DayOfWeek;
        CALID CalId;
    } OutOfRange[] =
    {
        { 1867, 12, 31, 2, CAL_JAPAN },
        { 1911, 12, 31, 0, CAL_TAIWAN },
        { 2239,  9, 30, 1, CAL_HEBREW },
        { 1900,  4, 29, 0, CAL_UMALQURA },
        { 2077, 11, 17, 3, CAL_UMALQURA },
    };
    SYSTEMTIME st, Back;
    CALDATETIME Cal;
    ULONG i;
    BOOL Ret;

    for (i = 0; i < ARRAY_SIZE(Tests); i++)
    {
        ZeroMemory(&st, sizeof(st));
        st.wYear = Tests[i].Year;
        st.wMonth = Tests[i].Month;
        st.wDay = Tests[i].Day;
        st.wDayOfWeek = Tests[i].DayOfWeek;
        st.wHour = 6;
        memset(&Cal, 0xcc, sizeof(Cal));
        Ret = pConvertSystemTimeToCalDateTime(&st, Tests[i].CalId, &Cal);
        ok(Ret, "%lu: ConvertSystemTimeToCalDateTime failed, error %lu\n", i, GetLastError());
        ok_cal(Cal, Tests[i].CalId, 1, Tests[i].CalYear, Tests[i].CalMonth, Tests[i].CalDay, Tests[i].DayOfWeek);
        ok(Cal.Hour == 6 && Cal.Minute == 0 && Cal.Second == 0 && Cal.Tick == 0, "%lu: Got time %u:%u:%u.%lu\n",
           i, Cal.Hour, Cal.Minute, Cal.Second, Cal.Tick);

        Cal = MakeCal(Tests[i].CalId, 1, Tests[i].CalYear, Tests[i].CalMonth, Tests[i].CalDay);
        Cal.DayOfWeek = Tests[i].DayOfWeek;
        memset(&Back, 0xcc, sizeof(Back));
        Ret = pConvertCalDateTimeToSystemTime(&Cal, &Back);
        ok(Ret, "%lu: ConvertCalDateTimeToSystemTime failed, error %lu\n", i, GetLastError());
        ok(Back.wYear == Tests[i].Year && Back.wMonth == Tests[i].Month && Back.wDay == Tests[i].Day &&
           Back.wDayOfWeek == Tests[i].DayOfWeek && Back.wHour == 0,
           "%lu: Got %u-%u-%u dow %u hour %u\n", i, Back.wYear, Back.wMonth, Back.wDay, Back.wDayOfWeek, Back.wHour);

        Cal.DayOfWeek = 0xdeadbeef;
        Ret = pUpdateCalendarDayOfWeek(&Cal);
        ok(Ret && Cal.DayOfWeek == Tests[i].DayOfWeek, "%lu: UpdateCalendarDayOfWeek got %d dow %u\n", i, Ret, Cal.DayOfWeek);
    }

    for (i = 0; i < ARRAY_SIZE(OutOfRange); i++)
    {
        ZeroMemory(&st, sizeof(st));
        st.wYear = OutOfRange[i].Year;
        st.wMonth = OutOfRange[i].Month;
        st.wDay = OutOfRange[i].Day;
        st.wDayOfWeek = OutOfRange[i].DayOfWeek;
        SetLastError(0xdeadbeef);
        Ret = pConvertSystemTimeToCalDateTime(&st, OutOfRange[i].CalId, &Cal);
        ok_error(Ret, ERROR_NOT_OWNER);

        st.wDayOfWeek = (st.wDayOfWeek + 1) % 7;
        SetLastError(0xdeadbeef);
        Ret = pConvertSystemTimeToCalDateTime(&st, OutOfRange[i].CalId, &Cal);
        ok_error(Ret, ERROR_INVALID_PARAMETER);
    }

    Cal = MakeCal(CAL_HEBREW, 1, 5785, 13, 1);
    SetLastError(0xdeadbeef);
    ok_error(pConvertCalDateTimeToSystemTime(&Cal, &st), ERROR_INVALID_PARAMETER);
    Cal = MakeCal(CAL_HEBREW, 1, 5784, 13, 29);
    Cal.DayOfWeek = 3;
    ok(pConvertCalDateTimeToSystemTime(&Cal, &st) && st.wYear == 2024 && st.wMonth == 10 && st.wDay == 2,
       "Hebrew 5784-13-29 got %u-%u-%u\n", st.wYear, st.wMonth, st.wDay);
    Cal = MakeCal(CAL_HIJRI, 1, 1445, 12, 30);
    Cal.DayOfWeek = 6;
    ok(pConvertCalDateTimeToSystemTime(&Cal, &st) && st.wYear == 2024 && st.wMonth == 7 && st.wDay == 6,
       "Hijri 1445-12-30 got %u-%u-%u\n", st.wYear, st.wMonth, st.wDay);
    Cal = MakeCal(CAL_HIJRI, 1, 1446, 12, 30);
    SetLastError(0xdeadbeef);
    ok_error(pConvertCalDateTimeToSystemTime(&Cal, &st), ERROR_INVALID_PARAMETER);
    Cal = MakeCal(CAL_PERSIAN, 1, 1402, 12, 30);
    SetLastError(0xdeadbeef);
    ok_error(pConvertCalDateTimeToSystemTime(&Cal, &st), ERROR_INVALID_PARAMETER);
    Cal = MakeCal(CAL_PERSIAN, 1, 1403, 7, 31);
    SetLastError(0xdeadbeef);
    ok_error(pConvertCalDateTimeToSystemTime(&Cal, &st), ERROR_INVALID_PARAMETER);
    Cal = MakeCal(CAL_UMALQURA, 1, 1445, 9, 30);
    Cal.DayOfWeek = 2;
    ok(pConvertCalDateTimeToSystemTime(&Cal, &st) && st.wYear == 2024 && st.wMonth == 4 && st.wDay == 9,
       "UmAlQura 1445-09-30 got %u-%u-%u\n", st.wYear, st.wMonth, st.wDay);
    Cal = MakeCal(CAL_UMALQURA, 1, 1445, 10, 30);
    SetLastError(0xdeadbeef);
    ok_error(pConvertCalDateTimeToSystemTime(&Cal, &st), ERROR_INVALID_PARAMETER);
    Cal = MakeCal(CAL_HIJRI, 2, 1445, 1, 1);
    SetLastError(0xdeadbeef);
    ok_error(pConvertCalDateTimeToSystemTime(&Cal, &st), ERROR_INVALID_PARAMETER);
    Cal = MakeCal(CAL_PERSIAN, 0, 1403, 1, 1);
    SetLastError(0xdeadbeef);
    ok_error(pConvertCalDateTimeToSystemTime(&Cal, &st), ERROR_INVALID_PARAMETER);

    Cal = MakeCal(CAL_HEBREW, 1, 6000, 1, 1);
    SetLastError(0xdeadbeef);
    ok_out_of_range(pConvertCalDateTimeToSystemTime(&Cal, &st));
    Cal = MakeCal(CAL_HEBREW, 1, 5361, 4, 26);
    SetLastError(0xdeadbeef);
    ok_out_of_range(pConvertCalDateTimeToSystemTime(&Cal, &st));
    Cal = MakeCal(CAL_UMALQURA, 1, 1501, 1, 1);
    SetLastError(0xdeadbeef);
    ok_out_of_range(pConvertCalDateTimeToSystemTime(&Cal, &st));
    Cal = MakeCal(CAL_UMALQURA, 1, 1317, 12, 1);
    SetLastError(0xdeadbeef);
    ok_out_of_range(pConvertCalDateTimeToSystemTime(&Cal, &st));
}

static void TestOwnCalendarAdjust(void)
{
    CALDATETIME Cal, Saved;
    BOOL Ret;

    Cal = MakeCal(CAL_HEBREW, 1, 5784, 5, 30);
    Cal.DayOfWeek = 5;
    Cal.Hour = 9;
    Ret = pAdjustCalendarDate(&Cal, MonthUnit, 1);
    ok(Ret, "Hebrew MonthUnit failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_HEBREW, 1, 5784, 6, 30, 0);
    ok(Cal.Hour == 9, "Hour changed to %u\n", Cal.Hour);
    Ret = pAdjustCalendarDate(&Cal, MonthUnit, 1);
    ok(Ret, "Hebrew MonthUnit failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_HEBREW, 1, 5784, 7, 29, 1);

    Cal = MakeCal(CAL_HEBREW, 1, 5784, 13, 29);
    Cal.DayOfWeek = 3;
    Ret = pAdjustCalendarDate(&Cal, YearUnit, 1);
    ok(Ret, "Hebrew YearUnit failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_HEBREW, 1, 5785, 12, 29, 1);

    Cal = MakeCal(CAL_HEBREW, 1, 5784, 12, 1);
    Cal.DayOfWeek = 1;
    Ret = pAdjustCalendarDate(&Cal, MonthUnit, 2);
    ok(Ret, "Hebrew MonthUnit 2 failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_HEBREW, 1, 5785, 1, 1, 4);

    Cal = MakeCal(CAL_HIJRI, 1, 1445, 12, 30);
    Cal.DayOfWeek = 6;
    Ret = pAdjustCalendarDate(&Cal, YearUnit, 1);
    ok(Ret, "Hijri YearUnit failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_HIJRI, 1, 1446, 12, 29, 3);

    Cal = MakeCal(CAL_HIJRI, 1, 1445, 11, 15);
    Cal.DayOfWeek = 3;
    Ret = pAdjustCalendarDate(&Cal, MonthUnit, 2);
    ok(Ret, "Hijri MonthUnit failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_HIJRI, 1, 1446, 1, 15, 0);

    Cal = MakeCal(CAL_PERSIAN, 1, 1403, 12, 30);
    Cal.DayOfWeek = 4;
    Ret = pAdjustCalendarDate(&Cal, YearUnit, 1);
    ok(Ret, "Persian YearUnit failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_PERSIAN, 1, 1404, 12, 29, 5);

    Cal = MakeCal(CAL_UMALQURA, 1, 1445, 9, 1);
    Cal.DayOfWeek = 1;
    Ret = pAdjustCalendarDate(&Cal, DayUnit, 30);
    ok(Ret, "UmAlQura DayUnit failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_UMALQURA, 1, 1445, 10, 1, 3);

    Cal = MakeCal(CAL_UMALQURA, 1, 1500, 12, 30);
    Saved = Cal;
    SetLastError(0xdeadbeef);
    ok_out_of_range(pAdjustCalendarDate(&Cal, DayUnit, 1));
    ok(memcmp(&Cal, &Saved, sizeof(Cal)) == 0, "Failed call changed the date\n");
    Cal = MakeCal(CAL_HEBREW, 1, 5999, 13, 29);
    SetLastError(0xdeadbeef);
    ok_out_of_range(pAdjustCalendarDate(&Cal, WeekUnit, 1));
    Cal = MakeCal(CAL_UMALQURA, 1, 1318, 1, 1);
    SetLastError(0xdeadbeef);
    ok_out_of_range(pAdjustCalendarDate(&Cal, MonthUnit, -1));
    Cal = MakeCal(CAL_PERSIAN, 1, 1403, 1, 1);
    SetLastError(0xdeadbeef);
    ok_error(pAdjustCalendarDate(&Cal, EraUnit, 1), ERROR_INVALID_PARAMETER);
}

START_TEST(CalendarInfoOutput)
{
    static const CALTYPE Types[] = {CAL_ICALINTVALUE, CAL_ITWODIGITYEARMAX | CAL_NOUSEROVERRIDE};

    for (UINT Index = 0; Index < ARRAYSIZE(Types); ++Index)
    {
        static const WCHAR Sentinel = 0x5a5a;
        WCHAR Buffer[16] = {0};
        WCHAR *End;
        DWORD Number = 0, LegacyNumber = 0;
        UINT Parsed;
        int Size, Result;

        Result = GetCalendarInfoEx(L"en-US", CAL_GREGORIAN, NULL,
                                   Types[Index] | CAL_RETURN_NUMBER, NULL, 0, &Number);
        ok(Result == 2 && (Index != 0 || Number == CAL_GREGORIAN),
           "Type %#lx: numeric query returned %d and %lu\n", Types[Index], Result, Number);

        Result = GetCalendarInfoW(0x0409, CAL_GREGORIAN, Types[Index] | CAL_RETURN_NUMBER,
                                  NULL, 0, &LegacyNumber);
        ok(Result == 2 && LegacyNumber == Number,
           "Type %#lx: legacy numeric query returned %d and %lu, expected %lu\n",
           Types[Index], Result, LegacyNumber, Number);

        Size = GetCalendarInfoEx(L"en-US", CAL_GREGORIAN, NULL, Types[Index], NULL, 0, NULL);
        ok(Size > 1 && Size < ARRAYSIZE(Buffer), "Type %#lx: invalid size %d\n", Types[Index], Size);
        if (Size <= 1 || Size >= ARRAYSIZE(Buffer))
            continue;

        Buffer[Size] = Sentinel;
        Result = GetCalendarInfoEx(L"en-US", CAL_GREGORIAN, NULL, Types[Index], Buffer, Size, NULL);
        Parsed = wcstoul(Buffer, &End, 10);
        ok(Result == Size && End == Buffer + Size - 1 && !*End &&
           Buffer[Size] == Sentinel && Parsed == Number,
           "Type %#lx: text query returned %d and %lu, expected %d and %lu\n",
           Types[Index], Result, (ULONG)Parsed, Size, Number);
    }
}

START_TEST(LocalFileTimeConversion)
{
    static const LONGLONG Times[] = {0x01d0000000000010LL, 0x01d00000fffffff0LL};
    TIME_ZONE_INFORMATION Zone;
    DWORD ZoneId;
    LONGLONG Bias;

    ZoneId = GetTimeZoneInformation(&Zone);
    if (ZoneId == TIME_ZONE_ID_INVALID)
    {
        skip("Current time zone is unavailable\n");
        return;
    }

    Bias = Zone.Bias;
    if (ZoneId == TIME_ZONE_ID_STANDARD)
        Bias += Zone.StandardBias;
    else if (ZoneId == TIME_ZONE_ID_DAYLIGHT)
        Bias += Zone.DaylightBias;
    Bias *= 600000000LL;

    for (UINT Index = 0; Index < ARRAYSIZE(Times); ++Index)
    {
        ULARGE_INTEGER UtcTicks, LocalTicks;
        FILETIME Utc, Local, Result = {0};
        BOOL Success;

        UtcTicks.QuadPart = Times[Index];
        LocalTicks.QuadPart = Times[Index] - Bias;
        Utc.dwLowDateTime = UtcTicks.LowPart;
        Utc.dwHighDateTime = UtcTicks.HighPart;
        Local.dwLowDateTime = LocalTicks.LowPart;
        Local.dwHighDateTime = LocalTicks.HighPart;

        Success = FileTimeToLocalFileTime(&Utc, &Result);
        ok(Success && Result.dwLowDateTime == Local.dwLowDateTime &&
           Result.dwHighDateTime == Local.dwHighDateTime,
           "Case %u: UTC to local returned %d and %08lx%08lx, expected %08lx%08lx\n",
           Index, Success, Result.dwHighDateTime, Result.dwLowDateTime,
           Local.dwHighDateTime, Local.dwLowDateTime);

        Success = LocalFileTimeToFileTime(&Result, &Result);
        ok(Success && Result.dwLowDateTime == Utc.dwLowDateTime && Result.dwHighDateTime == Utc.dwHighDateTime,
           "Case %u: in-place round trip returned %d and %08lx%08lx\n",
           Index, Success, Result.dwHighDateTime, Result.dwLowDateTime);

        Result.dwLowDateTime = 0;
        Result.dwHighDateTime = 0;
        Success = LocalFileTimeToFileTime(&Local, &Result);
        ok(Success && Result.dwLowDateTime == Utc.dwLowDateTime &&
           Result.dwHighDateTime == Utc.dwHighDateTime,
           "Case %u: local to UTC returned %d and %08lx%08lx, expected %08lx%08lx\n",
           Index, Success, Result.dwHighDateTime, Result.dwLowDateTime,
           Utc.dwHighDateTime, Utc.dwLowDateTime);
    }
}

START_TEST(FileTimeOrdering)
{
    static const struct
    {
        FILETIME Earlier;
        FILETIME Later;
    } Cases[] =
    {
        {{0xffffffff, 0x7fffffff}, {0, 0x80000000}},
        {{0x7fffffff, 0x01d00000}, {0x80000000, 0x01d00000}},
        {{0xffffffff, 0x01d00000}, {0x00000000, 0x01d00001}},
        {{0x12345678, 0x01d00000}, {0x12345678, 0x01d00001}},
        {{0x00000001, 0x01cfffff}, {0x00000002, 0x01d00001}},
    };

    for (UINT i = 0; i < _countof(Cases); ++i)
    {
        FILETIME Copy = Cases[i].Earlier;
        LONG Order = CompareFileTime(&Cases[i].Earlier, &Cases[i].Later);
        ok(Order == -1, "Case %u: earlier vs later returned %ld\n", i, Order);
        Order = CompareFileTime(&Cases[i].Later, &Cases[i].Earlier);
        ok(Order == 1, "Case %u: later vs earlier returned %ld\n", i, Order);
        Order = CompareFileTime(&Cases[i].Earlier, &Copy);
        ok(Order == 0, "Case %u: equal times returned %ld\n", i, Order);
    }
}

static void TestOwnCalendarRanges(void)
{
    static const struct
    {
        CALID CalId;
        UINT MinYear, MinMonth, MinDay, MinDow;
        UINT MaxYear, MaxMonth, MaxDay, MaxDow;
    } Tests[] =
    {
        { CAL_HIJRI,       1,  1,  1, 4, 9666,  4,  3, 5 },
        { CAL_HEBREW,   5343,  4,  7, 6, 5999, 13, 29, 0 },
        { CAL_PERSIAN,     1,  1,  1, 5, 9378, 10, 13, 5 },
        { CAL_UMALQURA, 1318,  1,  1, 1, 1500, 12, 30, 2 },
    };
    CALDATETIME Min, Max;
    ULONG i;
    BOOL Ret;

    for (i = 0; i < ARRAY_SIZE(Tests); i++)
    {
        memset(&Min, 0xcc, sizeof(Min));
        memset(&Max, 0xcc, sizeof(Max));
        Ret = pGetCalendarSupportedDateRange(Tests[i].CalId, &Min, &Max);
        ok(Ret, "%lu: GetCalendarSupportedDateRange failed, error %lu\n", i, GetLastError());
        ok_cal(Min, Tests[i].CalId, 1, Tests[i].MinYear, Tests[i].MinMonth, Tests[i].MinDay, Tests[i].MinDow);
        ok_cal(Max, Tests[i].CalId, 1, Tests[i].MaxYear, Tests[i].MaxMonth, Tests[i].MaxDay, Tests[i].MaxDow);
        ok(Min.Hour == 0 && Min.Minute == 0 && Min.Second == 0 && Min.Tick == 0, "%lu: Min time %u:%u:%u.%lu\n",
           i, Min.Hour, Min.Minute, Min.Second, Min.Tick);
        ok(Max.Hour == 23 && Max.Minute == 59 && Max.Second == 59 && Max.Tick == 9999999, "%lu: Max time %u:%u:%u.%lu\n",
           i, Max.Hour, Max.Minute, Max.Second, Max.Tick);
    }
}

static void SetHijriAdjustment(HKEY Key, LPCWSTR Value)
{
    LONG Error = RegSetValueExW(Key, L"AddHijriDate", 0, REG_SZ, (const BYTE *)Value, (DWORD)((wcslen(Value) + 1) * sizeof(WCHAR)));
    ok(Error == ERROR_SUCCESS, "RegSetValueExW(%S) failed, error %ld\n", Value, Error);
}

static void TestHijriAdjustment(void)
{
    static const struct
    {
        LPCWSTR Value;
        UINT Day;
    } Tests[] =
    {
        { L"AddHijriDate+1", 7 },
        { L"AddHijriDate+2", 8 },
        { L"AddHijriDate", 5 },
        { L"AddHijriDate-1", 5 },
        { L"AddHijriDate-2", 4 },
        { L"addhijridate-2", 6 },
        { L"addhijridate", 6 },
        { L"ADDHIJRIDATE+1", 6 },
        { L"AddHijriDATE-1", 6 },
        { L"AddHijriDate+3", 6 },
        { L"AddHijriDate-3", 6 },
        { L"AddHijriDatex", 6 },
        { L"", 6 },
        { L"+1", 6 },
    };
    SYSTEMTIME st = { 2001, 1, 1, 1, 0, 0, 0, 0 };
    WCHAR Saved[64];
    DWORD SavedSize = sizeof(Saved), Type = REG_NONE;
    CALDATETIME Cal;
    BOOL HadValue;
    HKEY Key;
    LONG Error;
    ULONG i;
    BOOL Ret;

    Error = RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\International", 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key);
    ok(Error == ERROR_SUCCESS, "RegOpenKeyExW failed, error %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return;

    HadValue = (RegQueryValueExW(Key, L"AddHijriDate", NULL, &Type, (BYTE *)Saved, &SavedSize) == ERROR_SUCCESS);

    for (i = 0; i < ARRAY_SIZE(Tests); i++)
    {
        SetHijriAdjustment(Key, Tests[i].Value);
        Ret = pConvertSystemTimeToCalDateTime(&st, CAL_HIJRI, &Cal);
        ok(Ret, "%S: ConvertSystemTimeToCalDateTime failed, error %lu\n", Tests[i].Value, GetLastError());
        ok_cal(Cal, CAL_HIJRI, 1, 1421, 10, Tests[i].Day, 1);
    }

    SetHijriAdjustment(Key, L"AddHijriDate+1");
    Cal = MakeCal(CAL_HIJRI, 1, 1421, 10, 7);
    Cal.DayOfWeek = 1;
    Ret = pConvertCalDateTimeToSystemTime(&Cal, &st);
    ok(Ret && st.wYear == 2001 && st.wMonth == 1 && st.wDay == 1, "Adjusted Hijri got %u-%u-%u\n", st.wYear, st.wMonth, st.wDay);
    st.wYear = 2024; st.wMonth = 3; st.wDay = 11;
    Ret = pConvertSystemTimeToCalDateTime(&st, CAL_UMALQURA, &Cal);
    ok(Ret, "CAL_UMALQURA failed, error %lu\n", GetLastError());
    ok_cal(Cal, CAL_UMALQURA, 1, 1445, 9, 1, 1);

    if (HadValue)
        RegSetValueExW(Key, L"AddHijriDate", 0, Type, (const BYTE *)Saved, SavedSize);
    else
        RegDeleteValueW(Key, L"AddHijriDate");
    RegCloseKey(Key);
}

static int (WINAPI *pGetCalendarInfoEx)(LPCWSTR, CALID, LPCWSTR, CALTYPE, LPWSTR, int, LPDWORD);

static void GetCalString(LPCWSTR Locale, CALID CalId, CALTYPE Type, LPWSTR Buffer, int Size)
{
    Buffer[0] = UNICODE_NULL;
    ok(pGetCalendarInfoEx(Locale, CalId, NULL, Type, Buffer, Size, NULL) > 0,
       "GetCalendarInfoEx(%S, %lu, 0x%lx) failed, error %lu\n", Locale, CalId, Type, GetLastError());
}

static void ok_format(LPCWSTR Locale, DWORD Flags, CALDATETIME *Cal, LPCWSTR Format, LPCWSTR Expected)
{
    WCHAR Buffer[128];
    int Ret;

    memset(Buffer, 0x55, sizeof(Buffer));
    Ret = pGetCalendarDateFormatEx(Locale, Flags, Cal, Format, Buffer, ARRAY_SIZE(Buffer));
    ok(Ret == TRUE && wcscmp(Buffer, Expected) == 0,
       "%S %lu %S: got %d %S, expected %S\n", Locale, Cal->CalId, Format ? Format : L"(null)", Ret,
       Ret ? Buffer : L"", Expected);
}

static void TestOtherCalendarFormat(void)
{
    WCHAR Name[80], Name2[80], Expected[160], Picture[80], Buffer[160];
    CALDATETIME Cal;
    int Ret;

    if (!pGetCalendarInfoEx)
    {
        skip("GetCalendarInfoEx is not exported\n");
        return;
    }

    Cal = MakeCal(CAL_HIJRI, 1, 1421, 10, 6);
    Cal.DayOfWeek = 1;
    ok_format(L"ar-SA", 0, &Cal, L"yyyy/MM/dd", L"1421/10/06");
    Cal = MakeCal(CAL_UMALQURA, 1, 1445, 9, 1);
    Cal.DayOfWeek = 1;
    ok_format(L"ar-SA", 0, &Cal, L"d/M/yy y", L"1/9/45 45");
    GetCalString(L"ar-SA", CAL_UMALQURA, CAL_SMONTHNAME9, Name, ARRAY_SIZE(Name));
    StringCchPrintfW(Expected, ARRAY_SIZE(Expected), L"%s %s", Name, L"1445");
    ok_format(L"ar-SA", 0, &Cal, L"MMMM yyyy", Expected);

    Cal = MakeCal(CAL_HEBREW, 1, 5784, 8, 15);
    Cal.DayOfWeek = 2;
    GetCalString(L"he-IL", CAL_HEBREW, CAL_SMONTHNAME8, Name, ARRAY_SIZE(Name));
    StringCchPrintfW(Expected, ARRAY_SIZE(Expected), L"\x05d8\"\x05d5 %s \x05ea\x05e9\x05e4\"\x05d3 yyyy'", Name);
    ok_format(L"he-IL", 0, &Cal, L"d MMMM yyyy 'yyyy'''", Expected);
    Cal = MakeCal(CAL_HEBREW, 1, 5784, 6, 1);
    Cal.DayOfWeek = 6;
    GetCalString(L"he-IL", CAL_HEBREW, CAL_SMONTHNAME6, Name2, ARRAY_SIZE(Name2));
    ok_format(L"he-IL", 0, &Cal, L"MMMM", Name2);
    Cal = MakeCal(CAL_HEBREW, 1, 5784, 7, 1);
    Cal.DayOfWeek = 1;
    GetCalString(L"he-IL", CAL_HEBREW, CAL_SMONTHNAME7, Name, ARRAY_SIZE(Name));
    ok_format(L"he-IL", 0, &Cal, L"MMMM", Name);
    Cal = MakeCal(CAL_HEBREW, 1, 5785, 6, 14);
    Cal.DayOfWeek = 5;
    ok_format(L"he-IL", 0, &Cal, L"MMMM", Name2);
    GetCalString(L"he-IL", CAL_HEBREW, CAL_SABBREVMONTHNAME6, Name, ARRAY_SIZE(Name));
    ok_format(L"he-IL", 0, &Cal, L"MMM", Name);
    Cal = MakeCal(CAL_HEBREW, 1, 5785, 7, 1);
    Cal.DayOfWeek = 0;
    GetCalString(L"he-IL", CAL_HEBREW, CAL_SMONTHNAME8, Name, ARRAY_SIZE(Name));
    ok_format(L"he-IL", 0, &Cal, L"MMMM", Name);

    Cal = MakeCal(CAL_HEBREW, 1, 5785, 1, 1);
    Cal.DayOfWeek = 4;
    GetCalString(L"he-IL", CAL_HEBREW, CAL_SDAYNAME4, Name, ARRAY_SIZE(Name));
    GetCalString(L"he-IL", CAL_HEBREW, CAL_SABBREVDAYNAME4, Name2, ARRAY_SIZE(Name2));
    StringCchPrintfW(Expected, ARRAY_SIZE(Expected), L"%s|%s|\x05d0'|\x05d0'", Name, Name2);
    ok_format(L"he-IL", 0, &Cal, L"dddd|ddd|dd|M", Expected);
    GetCalString(L"he-IL", CAL_HEBREW, CAL_SERASTRING, Name, ARRAY_SIZE(Name));
    StringCchPrintfW(Expected, ARRAY_SIZE(Expected), L"%s \x05ea\x05e9\x05e4\"\x05d4", Name);
    ok_format(L"he-IL", 0, &Cal, L"gg yy", Expected);

    GetCalString(L"he-IL", CAL_HEBREW, CAL_SLONGDATE, Picture, ARRAY_SIZE(Picture));
    Ret = pGetCalendarDateFormatEx(L"he-IL", 0, &Cal, Picture, Expected, ARRAY_SIZE(Expected));
    ok(Ret > 0, "Explicit long date failed, error %lu\n", GetLastError());
    ok_format(L"he-IL", DATE_LONGDATE, &Cal, NULL, Expected);
    SetLastError(0xdeadbeef);
    Ret = pGetCalendarDateFormatEx(L"he-IL", DATE_LONGDATE, &Cal, NULL, NULL, 0);
    ok_error(Ret, ERROR_INSUFFICIENT_BUFFER);
    SetLastError(0xdeadbeef);
    Ret = pGetCalendarDateFormatEx(L"he-IL", DATE_LONGDATE, &Cal, NULL, Buffer, (int)wcslen(Expected));
    ok_error(Ret, ERROR_INSUFFICIENT_BUFFER);

    Cal = MakeCal(CAL_PERSIAN, 1, 1403, 1, 1);
    Cal.DayOfWeek = 3;
    ok_format(L"fa-IR", 0, &Cal, L"yyyy/MM/dd", L"1403/01/01");

    Cal = MakeCal(CAL_THAI, 1, 2551, 3, 14);
    Cal.DayOfWeek = 5;
    ok_format(L"th-TH", 0, &Cal, L"d/M/yyyy", L"14/3/2551");
    Ret = GetLocaleInfoEx(L"th-TH", LOCALE_SSHORTDATE, Picture, ARRAY_SIZE(Picture));
    ok(Ret > 0, "GetLocaleInfoEx failed, error %lu\n", GetLastError());
    Ret = pGetCalendarDateFormatEx(L"th-TH", 0, &Cal, Picture, Expected, ARRAY_SIZE(Expected));
    ok(Ret > 0, "Explicit short date failed, error %lu\n", GetLastError());
    ok_format(L"th-TH", DATE_SHORTDATE, &Cal, NULL, Expected);
    Cal = MakeCal(CAL_GREGORIAN, 1, 2008, 3, 14);
    Cal.DayOfWeek = 5;
    GetCalString(L"th-TH", CAL_GREGORIAN, CAL_SMONTHNAME3, Name, ARRAY_SIZE(Name));
    StringCchPrintfW(Expected, ARRAY_SIZE(Expected), L"%s 2008", Name);
    ok_format(L"th-TH", 0, &Cal, L"MMMM yyyy", Expected);

    Cal = MakeCal(CAL_JAPAN, 5, 2, 1, 1);
    Cal.DayOfWeek = 3;
    GetCalString(L"ja-JP", CAL_JAPAN, CAL_SERASTRING, Name, ARRAY_SIZE(Name));
    StringCchPrintfW(Expected, ARRAY_SIZE(Expected), L"%s 02 2 02", Name);
    ok_format(L"ja-JP", 0, &Cal, L"gg yy y yyyy", Expected);

    Cal = MakeCal(CAL_HIJRI, 1, 1421, 10, 6);
    SetLastError(0xdeadbeef);
    Ret = pGetCalendarDateFormatEx(L"en-US", 0, &Cal, L"yyyy", Buffer, ARRAY_SIZE(Buffer));
    ok_error(Ret, ERROR_INVALID_PARAMETER);
    Cal = MakeCal(CAL_TAIWAN, 1, 97, 3, 14);
    Cal.DayOfWeek = 5;
    SetLastError(0xdeadbeef);
    Ret = pGetCalendarDateFormatEx(L"ja-JP", 0, &Cal, L"yyyy", Buffer, ARRAY_SIZE(Buffer));
    ok_error(Ret, ERROR_INVALID_PARAMETER);
    Cal = MakeCal(CAL_HEBREW, 1, 5785, 13, 1);
    SetLastError(0xdeadbeef);
    Ret = pGetCalendarDateFormatEx(L"he-IL", 0, &Cal, L"yyyy", Buffer, ARRAY_SIZE(Buffer));
    ok_error(Ret, ERROR_INVALID_PARAMETER);
}

START_TEST(InvalidFatDateTime)
{
    static const struct
    {
        WORD Date;
        WORD Time;
    } Cases[] =
    {
        {(1 << 5), 0},
        {1, 0},
        {(13 << 5) | 1, 0},
        {(4 << 5) | 31, 0},
        {(120 << 9) | (2 << 5) | 29, 0},
        {(1 << 5) | 1, 24 << 11},
        {(1 << 5) | 1, 60 << 5},
        {(1 << 5) | 1, 30},
    };
    const FILETIME Sentinel = {0xdeadbeef, 0xbaadf00d};
    for (UINT i = 0; i < _countof(Cases); ++i)
    {
        FILETIME Output = Sentinel;
        SetLastError(0xdeadbeef);
        BOOL Success = DosDateTimeToFileTime(Cases[i].Date, Cases[i].Time, &Output);
        DWORD Error = GetLastError();
        ok(!Success, "Case %u: invalid FAT fields were accepted\n", i);
        ok(Error == ERROR_INVALID_PARAMETER, "Case %u: got error %lu\n", i, Error);
        ok(Output.dwLowDateTime == Sentinel.dwLowDateTime && Output.dwHighDateTime == Sentinel.dwHighDateTime,
           "Case %u: output changed to %08lx:%08lx\n", i, Output.dwHighDateTime, Output.dwLowDateTime);
    }
}

START_TEST(GregorianUtcConversion)
{
    static const struct
    {
        SYSTEMTIME Utc;
        FILETIME File;
    } Cases[] =
    {
        {{1601, 1, 1, 1, 0, 0, 0, 0}, {0x00000000, 0x00000000}},
        {{1970, 1, 4, 1, 0, 0, 0, 0}, {0xd53e8000, 0x019db1de}},
        {{2038, 1, 2, 19, 3, 14, 7, 0}, {0xd4a5e980, 0x01e9fd1e}},
        {{2038, 1, 2, 19, 3, 14, 8, 0}, {0xd53e8000, 0x01e9fd1e}},
        {{1900, 2, 3, 28, 23, 59, 59, 999}, {0xc43f58f0, 0x014f6598}},
        {{1900, 3, 4, 1, 0, 0, 0, 0}, {0xc43f8000, 0x014f6598}},
        {{2000, 2, 2, 29, 23, 59, 59, 999}, {0x163618f0, 0x01bf8311}},
        {{2000, 3, 3, 1, 0, 0, 0, 0}, {0x16364000, 0x01bf8311}},
    };
    static const SYSTEMTIME InvalidClock[] =
    {
        {30828, 1, 0, 1, 0, 0, 0, 0},
        {2000, 2, 0, 29, 24, 0, 0, 0},
        {2000, 2, 0, 29, 0, 60, 0, 0},
        {2000, 2, 0, 29, 0, 0, 60, 0},
        {2000, 2, 0, 29, 0, 0, 0, 1000},
    };
    const FILETIME SignBit = {0, 0x80000000};
    SYSTEMTIME Invalid = {1900, 2, 0, 29, 0, 0, 0, 0};
    SYSTEMTIME Input, Output;
    FILETIME File;
    UINT i;
    BOOL Ret;

    for (i = 0; i < ARRAY_SIZE(Cases); ++i)
    {
        Input = Cases[i].Utc;
        Input.wDayOfWeek = 0xffff;
        FillMemory(&File, sizeof(File), 0xa5);
        Ret = SystemTimeToFileTime(&Input, &File);
        ok(Ret, "case %u: SystemTimeToFileTime failed, error %lu\n", i, GetLastError());
        if (Ret)
            ok(File.dwHighDateTime == Cases[i].File.dwHighDateTime &&
               File.dwLowDateTime == Cases[i].File.dwLowDateTime,
               "case %u: got FILETIME %08lx%08lx, expected %08lx%08lx\n", i,
               File.dwHighDateTime, File.dwLowDateTime,
               Cases[i].File.dwHighDateTime, Cases[i].File.dwLowDateTime);

        FillMemory(&Output, sizeof(Output), 0xa5);
        Ret = FileTimeToSystemTime(&Cases[i].File, &Output);
        ok(Ret, "case %u: FileTimeToSystemTime failed, error %lu\n", i, GetLastError());
        if (Ret)
        {
            ok(Output.wYear == Cases[i].Utc.wYear && Output.wMonth == Cases[i].Utc.wMonth &&
               Output.wDay == Cases[i].Utc.wDay && Output.wHour == Cases[i].Utc.wHour &&
               Output.wMinute == Cases[i].Utc.wMinute && Output.wSecond == Cases[i].Utc.wSecond &&
               Output.wMilliseconds == Cases[i].Utc.wMilliseconds,
               "case %u: got %04u-%02u-%02uT%02u:%02u:%02u.%03uZ\n", i,
               (UINT)Output.wYear, (UINT)Output.wMonth, (UINT)Output.wDay, (UINT)Output.wHour,
               (UINT)Output.wMinute, (UINT)Output.wSecond, (UINT)Output.wMilliseconds);
            ok(Output.wDayOfWeek == Cases[i].Utc.wDayOfWeek,
               "case %u: got weekday %u, expected %u\n", i, (UINT)Output.wDayOfWeek, (UINT)Cases[i].Utc.wDayOfWeek);
        }
    }

    ok(!SystemTimeToFileTime(&Invalid, &File), "1900-02-29 was accepted\n");
    Invalid.wYear = 2023;
    ok(!SystemTimeToFileTime(&Invalid, &File), "2023-02-29 was accepted\n");
    for (i = 0; i < ARRAY_SIZE(InvalidClock); ++i)
    {
        FillMemory(&File, sizeof(File), 0xa5);
        SetLastError(0xdeadbeef);
        Ret = SystemTimeToFileTime(&InvalidClock[i], &File);
        ok(GetLastError() == ERROR_INVALID_PARAMETER, "case %u: error %lu\n", i, GetLastError());
        ok(File.dwLowDateTime == 0xa5a5a5a5 && File.dwHighDateTime == 0xa5a5a5a5,
           "case %u: modified FILETIME on failure\n", i);
        ok(!Ret, "case %u: an out-of-range clock field was accepted\n", i);
    }
    SetLastError(0xdeadbeef);
    Ret = SetSystemTime(&Invalid);
    ok(!Ret && GetLastError() == ERROR_INVALID_PARAMETER, "SetSystemTime returned %d, error %lu\n", Ret, GetLastError());
    SetLastError(0xdeadbeef);
    Ret = SetLocalTime(&Invalid);
    ok(!Ret && GetLastError() == ERROR_INVALID_PARAMETER, "SetLocalTime returned %d, error %lu\n", Ret, GetLastError());
    ok(!FileTimeToSystemTime(&SignBit, &Output), "FILETIME 0x8000000000000000 was accepted\n");
}

START_TEST(FileTimeSystemTimePrecision)
{
    static const struct
    {
        DWORD Ticks;
        WORD Second;
        WORD Millisecond;
    } Cases[] =
    {
        {       0, 0,   0},
        {       1, 0,   0},
        {    9999, 0,   0},
        {   10000, 0,   1},
        { 9999999, 0, 999},
        {10000000, 1,   0},
    };

    for (UINT i = 0; i < ARRAY_SIZE(Cases); ++i)
    {
        const FILETIME Input = {Cases[i].Ticks, 0};
        SYSTEMTIME Output;
        FILETIME Rounded;
        DWORD WholeMilliseconds = Cases[i].Ticks / 10000;
        BOOL Ret = FileTimeToSystemTime(&Input, &Output);
        ok(Ret, "case %u: FileTimeToSystemTime failed, error %lu\n", i, GetLastError());
        if (!Ret)
            continue;

        ok(Output.wYear == 1601 && Output.wMonth == 1 && Output.wDay == 1 && Output.wDayOfWeek == 1 &&
           Output.wHour == 0 && Output.wMinute == 0 && Output.wSecond == Cases[i].Second &&
           Output.wMilliseconds == Cases[i].Millisecond,
           "case %u: unexpected UTC output %u-%u-%u %u:%u:%u.%u (%u)\n", i,
           (UINT)Output.wYear, (UINT)Output.wMonth, (UINT)Output.wDay,
           (UINT)Output.wHour, (UINT)Output.wMinute, (UINT)Output.wSecond,
           (UINT)Output.wMilliseconds, (UINT)Output.wDayOfWeek);

        Ret = SystemTimeToFileTime(&Output, &Rounded);
        ok(Ret, "case %u: SystemTimeToFileTime failed, error %lu\n", i, GetLastError());
        if (Ret)
            ok(Rounded.dwHighDateTime == 0 && Rounded.dwLowDateTime == WholeMilliseconds * 10000,
               "case %u: round trip returned %08lx:%08lx\n", i, Rounded.dwHighDateTime, Rounded.dwLowDateTime);
    }
}

START_TEST(FatDateTimeConversion)
{
    static const struct
    {
        SYSTEMTIME Time;
        WORD Date;
        WORD PackedTime;
    } Cases[] =
    {
        {{1980,  1, 0,  1,  0,  0,  0, 0}, 0x0021, 0x0000},
        {{2000,  2, 0, 29, 12, 34, 56, 0}, 0x285d, 0x645c},
        {{2100,  3, 0,  1, 14,  0,  2, 0}, 0xf061, 0x7001},
        {{2107, 12, 0, 31, 23, 59, 58, 0}, 0xff9f, 0xbf7d},
    };
    static const SYSTEMTIME OutOfRange[] =
    {
        {1979, 12, 0, 31, 23, 59, 58, 0},
        {2108,  1, 0,  1,  0,  0,  0, 0},
    };

    for (UINT i = 0; i < _countof(Cases); ++i)
    {
        FILETIME Expected, Converted;
        WORD Date = 0, Time = 0;
        BOOL Valid = SystemTimeToFileTime(&Cases[i].Time, &Expected);
        ok(Valid, "Case %u: could not prepare a FILETIME\n", i);
        if (!Valid)
            continue;

        Valid = DosDateTimeToFileTime(Cases[i].Date, Cases[i].PackedTime, &Converted);
        ok(Valid, "Case %u: could not unpack the FAT timestamp\n", i);
        if (Valid)
            ok(CompareFileTime(&Expected, &Converted) == 0, "Case %u: unpacked the wrong time\n", i);

        Valid = FileTimeToDosDateTime(&Expected, &Date, &Time);
        ok(Valid, "Case %u: could not pack the FILETIME\n", i);
        if (Valid)
            ok(Date == Cases[i].Date && Time == Cases[i].PackedTime,
               "Case %u: packed timestamp %#x:%#x does not match %#x:%#x\n", i, Date, Time, Cases[i].Date, Cases[i].PackedTime);
    }

    for (UINT i = 0; i < _countof(OutOfRange); ++i)
    {
        FILETIME File;
        WORD Date, Time;
        BOOL Valid = SystemTimeToFileTime(&OutOfRange[i], &File);
        ok(Valid, "Boundary %u: could not prepare a FILETIME\n", i);
        if (Valid)
            ok(!FileTimeToDosDateTime(&File, &Date, &Time), "Boundary %u: accepted an out-of-range FAT timestamp\n", i);
    }
}

static void TestJapaneseCalendarFirstYearPictures(void)
{
    static const struct
    {
        LPCWSTR Picture;
        LPCWSTR Expected;
    } Cases[] =
    {
        {L"y", L"1"},
        {L"yy/MM/dd", L"01/05/01"},
        {L"yyyy", L"01"},
        {L"y\x5e74", L"\x5143\x5e74"},
        {L"yyyy'\x5e74'", L"\x5143\x5e74"},
        {L"y 'x'\x5e74", L"1 x\x5e74"},
    };
    CALDATETIME Cal = MakeCal(CAL_JAPAN, 5, 1, 5, 1);
    WCHAR Buffer[80];
    UINT Index;
    int Ret;

    Cal.DayOfWeek = 3;
    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        Ret = pGetCalendarDateFormatEx(L"ja-JP", 0, &Cal, Cases[Index].Picture, Buffer, ARRAYSIZE(Buffer));
        ok(Ret > 0 && !wcscmp(Buffer, Cases[Index].Expected),
           "Case %u: got %d %s, expected %s.\n", Index, Ret,
           wine_dbgstr_w(Ret > 0 ? Buffer : NULL), wine_dbgstr_w(Cases[Index].Expected));
    }

    Cal = MakeCal(CAL_JAPAN, 5, 2, 1, 1);
    Cal.DayOfWeek = 3;
    Ret = pGetCalendarDateFormatEx(L"ja-JP", 0, &Cal, L"yyyy/MM/dd", Buffer, ARRAYSIZE(Buffer));
    ok(Ret > 0 && !wcscmp(Buffer, L"02/01/01"), "Second year returned %d.\n", Ret);
}

static void TestHebrewCalendarNumerals(void)
{
    static const struct
    {
        CALDATETIME Date;
        LPCWSTR Picture;
        LPCWSTR Expected;
    } Cases[] =
    {
        {{CAL_HEBREW, 1, 5784, 8, 15, 2}, L"yyyy/MM/dd",
         L"\x05ea\x05e9\x05e4\"\x05d3/\x05d7'/\x05d8\"\x05d5"},
        {{CAL_HEBREW, 1, 5784, 8, 16, 3}, L"yyyy/MM/dd",
         L"\x05ea\x05e9\x05e4\"\x05d3/\x05d7'/\x05d8\"\x05d6"},
        {{CAL_HEBREW, 1, 5760, 6, 23, 2}, L"yyyy/MM/dd", L"\x05ea\x05e9\"\x05e1/\x05d5'/\x05db\"\x05d2"},
        {{CAL_HEBREW, 1, 5784, 13, 1, 3}, L"yyyy/MM/dd",
         L"\x05ea\x05e9\x05e4\"\x05d3/\x05d9\"\x05d2/\x05d0'"},
        {{CAL_HEBREW, 1, 5783, 12, 1, 5}, L"yyyy/MM/dd",
         L"\x05ea\x05e9\x05e4\"\x05d2/\x05d9\"\x05d1/\x05d0'"},
        {{CAL_HEBREW, 1, 5700, 12, 29, 1}, L"y yy yyy yyyy",
         L"\x05ea\"\x05e9 \x05ea\"\x05e9 \x05ea\"\x05e9 \x05ea\"\x05e9"},
        {{CAL_HEBREW, 1, 5999, 13, 29, 0}, L"yyyy/MM/dd",
         L"\x05ea\x05ea\x05e7\x05e6\"\x05d8/\x05d9\"\x05d2/\x05db\"\x05d8"},
        {{CAL_GREGORIAN, 1, 2024, 4, 23, 2}, L"yyyy/MM/dd", L"2024/04/23"},
    };
    WCHAR Buffer[80];
    UINT Index;
    int Ret;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        CALDATETIME Date = Cases[Index].Date;

        Ret = pGetCalendarDateFormatEx(L"he-IL", 0, &Date, Cases[Index].Picture, Buffer, ARRAYSIZE(Buffer));
        ok(Ret > 0 && !wcscmp(Buffer, Cases[Index].Expected),
           "Case %u: got %d %s, expected %s.\n", Index, Ret,
           wine_dbgstr_w(Ret > 0 ? Buffer : NULL), wine_dbgstr_w(Cases[Index].Expected));
    }
}

static void TestCalendarDefaultPictures(void)
{
    static const struct
    {
        CALDATETIME Date;
        LPCWSTR Locale;
        DWORD Flags;
        LPCWSTR Picture;
        LPCWSTR Expected;
    } Cases[] =
    {
        {{CAL_UMALQURA, 1, 1445, 9, 29, 1}, L"ar-SA", 0, NULL, L"29/09/45"},
        {{CAL_UMALQURA, 1, 1445, 9, 29, 1}, L"ar", DATE_SHORTDATE | LOCALE_NOUSEROVERRIDE, NULL, L"29/09/45"},
        {{CAL_UMALQURA, 1, 1445, 9, 29, 1}, L"ar-SA", DATE_LONGDATE, NULL, L"29/\x0631\x0645\x0636\x0627\x0646/1445"},
        {{CAL_THAI, 1, 2567, 4, 8, 1}, L"th-TH", DATE_LONGDATE, NULL, L"8 \x0e40\x0e21\x0e29\x0e32\x0e22\x0e19 2567"},
        {{CAL_UMALQURA, 1, 1445, 9, 29, 1}, L"ar-SA", 0, L"yyyy/MM/dd", L"1445/09/29"},
        {{CAL_THAI, 1, 2567, 4, 8, 1}, L"th-TH", DATE_SHORTDATE, NULL, L"8/4/2567"},
        {{CAL_GREGORIAN, 1, 2024, 4, 8, 1}, L"en-US", 0, L"yyyy/MM/dd", L"2024/04/08"},
    };
    WCHAR Buffer[80];
    UINT Index;
    int Ret;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        CALDATETIME Date = Cases[Index].Date;

        Ret = pGetCalendarDateFormatEx(Cases[Index].Locale, Cases[Index].Flags, &Date,
                                      Cases[Index].Picture, Buffer, ARRAYSIZE(Buffer));
        ok(Ret > 0 && !wcscmp(Buffer, Cases[Index].Expected),
           "Case %u: got %d %s, expected %s.\n", Index, Ret,
           wine_dbgstr_w(Ret > 0 ? Buffer : NULL), wine_dbgstr_w(Cases[Index].Expected));
    }
}

static void TestCalendarYearFieldWidth(void)
{
    static const struct
    {
        CALDATETIME Date;
        LPCWSTR Locale;
        LPCWSTR Picture;
        LPCWSTR Expected;
    } Cases[] =
    {
        {{CAL_GREGORIAN_US, 1, 1601, 1, 1, 1}, L"en-US", L"yyy", L"1601"},
        {{CAL_THAI, 1, 2567, 4, 8, 1}, L"th-TH", L"yyy/MM/dd", L"2567/04/08"},
        {{CAL_KOREA, 1, 4357, 4, 8, 1}, L"ko-KR", L"yyy", L"4357"},
        {{CAL_PERSIAN, 1, 1403, 1, 20, 1}, L"fa-IR", L"yyy", L"1403"},
        {{CAL_PERSIAN, 1, 979, 10, 11, 1}, L"fa-IR", L"y yy yyy yyyy", L"79 79 979 979"},
        {{CAL_UMALQURA, 1, 1445, 9, 29, 1}, L"ar-SA", L"yyy", L"1445"},
        {{CAL_JAPAN, 5, 6, 4, 8, 1}, L"ja-JP", L"yyy", L"06"},
    };
    WCHAR Buffer[80];
    UINT Index;
    int Ret;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        CALDATETIME Date = Cases[Index].Date;

        Ret = pGetCalendarDateFormatEx(Cases[Index].Locale, 0, &Date,
                                      Cases[Index].Picture, Buffer, ARRAYSIZE(Buffer));
        ok(Ret > 0 && !wcscmp(Buffer, Cases[Index].Expected),
           "Case %u: got %d %s, expected %s.\n", Index, Ret,
           wine_dbgstr_w(Ret > 0 ? Buffer : NULL), wine_dbgstr_w(Cases[Index].Expected));
    }
}

static void TestThaiCalendarWeekdayAbbreviations(void)
{
    static const WCHAR *const Expected[] =
    {
        L"\x0e08.", L"\x0e2d.", L"\x0e1e.", L"\x0e1e\x0e24.",
        L"\x0e28.", L"\x0e2a.", L"\x0e2d\x0e32.",
    };
    CALDATETIME Date = MakeCal(CAL_THAI, 1, 2567, 4, 8);
    WCHAR Buffer[80];
    UINT Index;
    int Ret;

    if (!pGetCalendarInfoEx)
    {
        skip("GetCalendarInfoEx is unavailable.\n");
        return;
    }

    for (Index = 0; Index < ARRAYSIZE(Expected); ++Index)
    {
        Ret = pGetCalendarInfoEx(L"th-TH", CAL_THAI, NULL, CAL_SABBREVDAYNAME1 + Index,
                                 Buffer, ARRAYSIZE(Buffer), NULL);
        ok(Ret > 0 && !wcscmp(Buffer, Expected[Index]),
           "Day %u: calendar info returned %d %s, expected %s.\n", Index, Ret,
           wine_dbgstr_w(Ret > 0 ? Buffer : NULL), wine_dbgstr_w(Expected[Index]));

        Date.Day = 8 + Index;
        Date.DayOfWeek = (Index + 1) % 7;
        Ret = pGetCalendarDateFormatEx(L"th-TH", 0, &Date, L"ddd", Buffer, ARRAYSIZE(Buffer));
        ok(Ret > 0 && !wcscmp(Buffer, Expected[Index]),
           "Day %u: formatting returned %d %s, expected %s.\n", Index, Ret,
           wine_dbgstr_w(Ret > 0 ? Buffer : NULL), wine_dbgstr_w(Expected[Index]));
    }

    Date.Day = 8;
    Date.DayOfWeek = 1;
    Ret = pGetCalendarDateFormatEx(L"th-TH", 0, &Date, L"dddd", Buffer, ARRAYSIZE(Buffer));
    ok(Ret > 0 && !wcscmp(Buffer, L"\x0e08\x0e31\x0e19\x0e17\x0e23\x0e4c"),
       "Full weekday returned %d %s.\n", Ret, wine_dbgstr_w(Ret > 0 ? Buffer : NULL));
}

static void TestCalendarWeekdayValidation(void)
{
    static const struct
    {
        LPCWSTR Locale;
        CALDATETIME Date;
        DWORD Error;
    } Cases[] =
    {
        {L"en-US", {CAL_GREGORIAN, 1, 2024, 4, 8, 1}, ERROR_INVALID_PARAMETER},
        {L"ar-SA", {CAL_HIJRI, 1, 1421, 10, 6, 1}, ERROR_INVALID_PARAMETER},
        {L"ar-SA", {CAL_UMALQURA, 1, 1445, 9, 1, 1}, ERROR_INVALID_PARAMETER},
        {L"he-IL", {CAL_HEBREW, 1, 5784, 8, 15, 2}, ERROR_INVALID_PARAMETER},
        {L"fa-IR", {CAL_PERSIAN, 1, 1403, 1, 1, 3}, ERROR_INVALID_PARAMETER},
        {L"th-TH", {CAL_THAI, 1, 2551, 3, 14, 5}, ERROR_NOT_OWNER},
        {L"th-TH", {CAL_GREGORIAN, 1, 2024, 4, 8, 1}, ERROR_INVALID_PARAMETER},
        {L"ja-JP", {CAL_JAPAN, 5, 2, 1, 1, 3}, ERROR_NOT_OWNER},
    };
    WCHAR Buffer[128];
    SYSTEMTIME Output, Untouched;
    CALDATETIME Original;
    UINT i, j, k;
    int Result;
    DWORD Error;

    for (i = 0; i < ARRAY_SIZE(Cases); ++i)
    {
        CALDATETIME Date = Cases[i].Date;

        for (j = 0; j < 2; ++j)
        {
            Date.DayOfWeek = j ? 7 : (Cases[i].Date.DayOfWeek + 1) % 7;

            Original = Date;
            memset(&Output, 0xcc, sizeof(Output));
            Untouched = Output;
            SetLastError(0xdeadbeef);
            Result = pConvertCalDateTimeToSystemTime(&Date, &Output);
            Error = GetLastError();
            ok(!Result && Error == ERROR_INVALID_PARAMETER && !memcmp(&Output, &Untouched, sizeof(Output)),
               "Calendar %lu, weekday %u: conversion got %d, error %lu.\n",
               Date.CalId, Date.DayOfWeek, Result, Error);

            SetLastError(0xdeadbeef);
            Result = pAdjustCalendarDate(&Date, DayUnit, 1);
            Error = GetLastError();
            ok(!Result && Error == Cases[i].Error && !memcmp(&Date, &Original, sizeof(Date)),
               "Calendar %lu, weekday %u: adjustment got %d, error %lu.\n",
               Original.CalId, Original.DayOfWeek, Result, Error);
            Date = Original;

            Result = pUpdateCalendarDayOfWeek(&Date);
            ok(Result && Date.DayOfWeek == Cases[i].Date.DayOfWeek,
               "Calendar %lu: weekday update got %d, weekday %u.\n", Date.CalId, Result, Date.DayOfWeek);
            Date = Original;

            for (k = 0; k < 2; ++k)
            {
                SetLastError(0xdeadbeef);
                Result = pGetCalendarDateFormatEx(Cases[i].Locale, k ? DATE_LONGDATE : 0, &Date,
                                                  k ? NULL : L"yyyy/MM/dd", Buffer, ARRAY_SIZE(Buffer));
                Error = GetLastError();
                ok(!Result && Error == Cases[i].Error, "Calendar %lu, weekday %u, format %u got %d, error %lu.\n",
                   Date.CalId, Date.DayOfWeek, k, Result, Error);
            }
        }
    }
}

static void TestSystemTimeCalendarWeekday(void)
{
    static const CALID Calendars[] = {
        CAL_GREGORIAN, CAL_GREGORIAN_US, CAL_JAPAN, CAL_TAIWAN, CAL_KOREA,
        CAL_HIJRI, CAL_THAI, CAL_HEBREW, CAL_PERSIAN, CAL_UMALQURA
    };
    static const WORD Weekdays[] = {2, 7, 0xffff};
    SYSTEMTIME Input = {2024, 4, 1, 8, 6, 0, 0, 0};
    CALDATETIME Result, Expected, Untouched;
    UINT i, j;
    BOOL Ret;
    DWORD Error;

    memset(&Untouched, 0xcc, sizeof(Untouched));
    for (i = 0; i < ARRAYSIZE(Calendars); ++i)
    {
        Input.wDayOfWeek = 1;
        Ret = pConvertSystemTimeToCalDateTime(&Input, Calendars[i], &Expected);
        ok(Ret && Expected.DayOfWeek == 1, "Calendar %lu could not convert Monday.\n", Calendars[i]);
        if (!Ret)
            continue;

        for (j = 0; j < ARRAYSIZE(Weekdays); ++j)
        {
            Input.wDayOfWeek = Weekdays[j];
            Result = Untouched;
            SetLastError(0xdeadbeef);
            Ret = pConvertSystemTimeToCalDateTime(&Input, Calendars[i], &Result);
            Error = GetLastError();

            if (Calendars[i] == CAL_HIJRI || Calendars[i] == CAL_PERSIAN)
            {
                Expected.DayOfWeek = Calendars[i] == CAL_HIJRI ? Weekdays[j] : 1;
                ok(Ret && !memcmp(&Result, &Expected, sizeof(Result)),
                   "Calendar %lu, weekday %u: got %d, weekday %u.\n",
                   Calendars[i], Weekdays[j], Ret, Result.DayOfWeek);
            }
            else
            {
                ok(!Ret && Error == ERROR_INVALID_PARAMETER,
                   "Calendar %lu, weekday %u: got %d, error %lu.\n", Calendars[i], Weekdays[j], Ret, Error);
            }
        }
    }
}

static void TestJapaneseCalendarFormatStart(void)
{
    static const CALDATETIME Before[] =
    {
        {CAL_JAPAN, 1, 1, 1, 1, 3},
        {CAL_JAPAN, 1, 1, 2, 29, 6},
        {CAL_JAPAN, 1, 1, 9, 7, 1},
    };
    static const WCHAR Picture[] = L"yyyy/MM/dd";
    static const WCHAR *const Expected[] = {L"01/09/08", L"01/09/09"};
    CALDATETIME Cal;
    WCHAR Buffer[32] = {0};
    UINT i, j;
    int Result;
    DWORD Error;

    for (i = 0; i < ARRAYSIZE(Before); ++i)
    {
        Cal = Before[i];
        for (j = 0; j < 2; ++j)
        {
            SetLastError(0xdeadbeef);
            Result = pGetCalendarDateFormatEx(L"ja-JP", 0, &Cal, Picture,
                                              j ? NULL : Buffer, j ? 0 : ARRAY_SIZE(Buffer));
            Error = GetLastError();
            ok(!Result && Error == ERROR_NOT_OWNER, "Day %u/%u, mode %u: got %d, error %lu.\n",
               Cal.Month, Cal.Day, j, Result, Error);
        }
    }

    Cal = MakeCal(CAL_JAPAN, 1, 1, 9, 8);
    for (i = 0; i < ARRAYSIZE(Expected); ++i)
    {
        Cal.Day = 8 + i;
        Cal.DayOfWeek = 2 + i;
        Result = pGetCalendarDateFormatEx(L"ja-JP", 0, &Cal, Picture, Buffer, ARRAY_SIZE(Buffer));
        ok(Result > 0 && !wcscmp(Buffer, Expected[i]), "Day %u: got %d, output %s.\n",
           Cal.Day, Result, wine_dbgstr_w(Result > 0 ? Buffer : NULL));
    }
}

static void TestEarlyCalendarLeapYears(void)
{
    static const struct
    {
        CALID Calendar;
        UINT Year;
        BOOL Leap;
    } Cases[] =
    {
        {CAL_GREGORIAN, 1, FALSE},
        {CAL_GREGORIAN, 4, TRUE},
        {CAL_GREGORIAN, 1600, TRUE},
        {CAL_GREGORIAN_US, 400, TRUE},
        {CAL_KOREA, 2337, TRUE},
        {CAL_KOREA, 3933, TRUE},
        {CAL_THAI, 544, FALSE},
        {CAL_THAI, 2143, TRUE},
        {CAL_HIJRI, 1, FALSE},
        {CAL_HIJRI, 2, TRUE},
        {CAL_HEBREW, 5343, FALSE},
        {CAL_HEBREW, 5344, FALSE},
        {CAL_PERSIAN, 978, TRUE},
    };
    UINT i;
    BOOL Result;
    DWORD Error;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        SetLastError(ERROR_SUCCESS);
        Result = pIsCalendarLeapYear(Cases[i].Calendar, Cases[i].Year, 1);
        Error = GetLastError();
        ok(Result == Cases[i].Leap && Error == ERROR_SUCCESS,
           "Calendar %lu, year %u: got %d, error %lu.\n", Cases[i].Calendar, Cases[i].Year, Result, Error);
    }
}

static void TestJapaneseEraLeapYears(void)
{
    static const struct
    {
        UINT Era, Year;
        BOOL Leap;
        DWORD Error;
    } Cases[] =
    {
        {1, 133, TRUE, ERROR_SUCCESS},
        {2, 89, TRUE, ERROR_SUCCESS},
        {3, 75, TRUE, ERROR_SUCCESS},
        {4, 40, TRUE, ERROR_SUCCESS},
        {5, 86, TRUE, ERROR_SUCCESS},
        {1, 8132, FALSE, ERROR_SUCCESS},
        {5, 7981, FALSE, ERROR_SUCCESS},
        {4, 8012, FALSE, ERROR_NOT_OWNER},
        {0, 1, FALSE, ERROR_NOT_OWNER},
        {6, 1, FALSE, ERROR_NOT_OWNER},
    };
    UINT i;
    BOOL Result;
    DWORD Error;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        SetLastError(ERROR_SUCCESS);
        Result = pIsCalendarLeapYear(CAL_JAPAN, Cases[i].Year, Cases[i].Era);
        Error = GetLastError();
        ok(Result == Cases[i].Leap && Error == Cases[i].Error,
           "Era %u, year %u: got %d, error %lu.\n", Cases[i].Era, Cases[i].Year, Result, Error);
    }
}

static void TestCalendarLeapYearLastError(void)
{
    static const struct
    {
        CALID Calendar;
        UINT Year;
        BOOL Leap;
        DWORD Error;
    } Cases[] =
    {
        {CAL_GREGORIAN, 1900, FALSE, ERROR_SUCCESS},
        {CAL_GREGORIAN, 2000, TRUE, ERROR_SUCCESS},
        {CAL_GREGORIAN_US, 2000, TRUE, ERROR_SUCCESS},
        {CAL_JAPAN, 1, TRUE, ERROR_SUCCESS},
        {CAL_TAIWAN, 1, TRUE, ERROR_SUCCESS},
        {CAL_KOREA, 4333, TRUE, ERROR_SUCCESS},
        {CAL_HIJRI, 1445, TRUE, ERROR_SUCCESS},
        {CAL_HIJRI, 1446, FALSE, ERROR_SUCCESS},
        {CAL_THAI, 2543, TRUE, ERROR_SUCCESS},
        {CAL_HEBREW, 5784, TRUE, ERROR_SUCCESS},
        {CAL_PERSIAN, 1402, FALSE, 0xdeadbeef},
        {CAL_PERSIAN, 1403, TRUE, 0xdeadbeef},
        {CAL_UMALQURA, 1446, FALSE, ERROR_SUCCESS},
        {CAL_UMALQURA, 1447, TRUE, ERROR_SUCCESS},
    };
    UINT i;
    BOOL Result;
    DWORD Error;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        SetLastError(0xdeadbeef);
        Result = pIsCalendarLeapYear(Cases[i].Calendar, Cases[i].Year, 1);
        Error = GetLastError();
        ok(Result == Cases[i].Leap && Error == Cases[i].Error,
           "Calendar %lu, year %u: got %d, error %lu.\n", Cases[i].Calendar, Cases[i].Year, Result, Error);
    }
}

static void TestCalendarDateSuccessErrors(void)
{
    static const SYSTEMTIME Time = {2024, 4, 1, 8, 12, 34, 56, 789};
    static const CALID Calendars[] =
    {
        CAL_GREGORIAN, CAL_GREGORIAN_US, CAL_JAPAN, CAL_HIJRI,
        CAL_HEBREW, CAL_PERSIAN, CAL_UMALQURA,
    };
    CALDATETIME Cal = {0}, Adjusted;
    SYSTEMTIME Back = {0};
    DWORD ExpectedError, ExpectedWeekdayError, Error;
    BOOL Ret;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Calendars); ++i)
    {
        ExpectedError = Calendars[i] == CAL_PERSIAN ? 0xdeadbeef : ERROR_SUCCESS;
        ExpectedWeekdayError = Calendars[i] == CAL_HIJRI ? 0xdeadbeef : ExpectedError;
        SetLastError(0xdeadbeef);
        Ret = pConvertSystemTimeToCalDateTime(&Time, Calendars[i], &Cal);
        Error = GetLastError();
        ok(Ret && Error == ExpectedError, "Calendar %lu: conversion returned %d, error %lu\n",
           Calendars[i], Ret, Error);
        if (!Ret)
            continue;

        SetLastError(0xdeadbeef);
        Ret = pConvertCalDateTimeToSystemTime(&Cal, &Back);
        Error = GetLastError();
        ok(Ret && Error == ExpectedError, "Calendar %lu: reverse conversion returned %d, error %lu\n",
           Calendars[i], Ret, Error);

        Adjusted = Cal;
        Adjusted.DayOfWeek = 0;
        SetLastError(0xdeadbeef);
        Ret = pUpdateCalendarDayOfWeek(&Adjusted);
        Error = GetLastError();
        ok(Ret && Error == ExpectedWeekdayError, "Calendar %lu: weekday update returned %d, error %lu\n",
           Calendars[i], Ret, Error);

        Adjusted = Cal;
        SetLastError(0xdeadbeef);
        Ret = pAdjustCalendarDate(&Adjusted, DayUnit, 1);
        Error = GetLastError();
        ok(Ret && Error == ExpectedError, "Calendar %lu: adjustment returned %d, error %lu\n",
           Calendars[i], Ret, Error);
    }
}

static void TestCalendarAdjustmentRangeErrors(void)
{
    static const struct
    {
        CALDATETIME Date;
        CALDATETIME_DATEUNIT Unit;
        INT Amount;
        DWORD Error;
    } Cases[] =
    {
        {{CAL_GREGORIAN, 1, 9999, 12, 31, 5}, YearUnit, 1, ERROR_NOT_OWNER},
        {{CAL_GREGORIAN, 1, 9999, 12, 31, 5}, WeekUnit, 1, ERROR_NOT_OWNER},
        {{CAL_THAI, 1, 10542, 12, 31, 5}, MonthUnit, 1, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 1, 1, 1, 1, 3}, YearUnit, 0, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 1, 1, 1, 1, 3}, DayUnit, 1, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 1, 1, 9, 8, 2}, MonthUnit, -1, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 1, 1, 9, 8, 2}, DayUnit, -1, ERROR_NOT_OWNER},
        {{CAL_TAIWAN, 1, 1, 1, 1, 1}, MonthUnit, -1, ERROR_NOT_OWNER},
        {{CAL_TAIWAN, 1, 1, 1, 1, 1}, DayUnit, -1, ERROR_NOT_OWNER},
        {{CAL_HEBREW, 1, 5999, 13, 29, 0}, WeekUnit, 1, ERROR_NOT_OWNER},
        {{CAL_UMALQURA, 1, 1318, 1, 1, 1}, MonthUnit, -1, ERROR_NOT_OWNER},
        {{CAL_UMALQURA, 1, 1500, 12, 30, 2}, YearUnit, 1, ERROR_NOT_OWNER},
        {{CAL_HIJRI, 1, 9666, 4, 3, 5}, YearUnit, 1, ERROR_NOT_OWNER},
        {{CAL_HIJRI, 1, 9666, 4, 3, 5}, DayUnit, 1, ERROR_NOT_OWNER},
        {{CAL_PERSIAN, 1, 9378, 10, 13, 5}, DayUnit, 1, ERROR_INVALID_PARAMETER},
    };
    UINT i;
    CALDATETIME Date;
    DWORD Error;
    BOOL Ret;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Date = Cases[i].Date;
        SetLastError(0xdeadbeef);
        Ret = pAdjustCalendarDate(&Date, Cases[i].Unit, Cases[i].Amount);
        Error = GetLastError();
        ok(!Ret && Error == Cases[i].Error, "Case %u: adjustment returned %d, error %lu, expected %lu\n",
           i, Ret, Error, Cases[i].Error);
    }
}

static void TestEarlyGregorianAdjustments(void)
{
    static const struct
    {
        CALDATETIME Date;
        CALDATETIME_DATEUNIT Unit;
        INT Amount;
        UINT Year, Month, Day, Weekday;
    } Cases[] =
    {
        {{CAL_GREGORIAN, 1, 1, 1, 1, 1}, DayUnit, 1, 1, 1, 2, 2},
        {{CAL_GREGORIAN, 1, 1, 1, 1, 1}, WeekUnit, -1, 0},
        {{CAL_GREGORIAN, 1, 100, 3, 1, 1}, DayUnit, -1, 100, 2, 28, 0},
        {{CAL_GREGORIAN, 1, 400, 2, 29, 2}, YearUnit, 1, 401, 2, 28, 3},
        {{CAL_GREGORIAN, 1, 1500, 3, 1, 4}, DayUnit, -1, 1500, 2, 28, 3},
        {{CAL_GREGORIAN, 1, 1600, 12, 31, 0}, DayUnit, 1, 1601, 1, 1, 1},
        {{CAL_GREGORIAN, 1, 1601, 1, 1, 1}, YearUnit, -1, 1600, 1, 1, 6},
        {{CAL_GREGORIAN_US, 1, 1601, 1, 1, 1}, DayUnit, -1, 1600, 12, 31, 0},
        {{CAL_GREGORIAN_ARABIC, 1, 1601, 1, 1, 1}, DayUnit, -1, 1600, 12, 31, 0},
        {{CAL_GREGORIAN_XLIT_FRENCH, 1, 1601, 1, 1, 1}, DayUnit, -1, 1600, 12, 31, 0},
        {{CAL_KOREA, 1, 2334, 1, 1, 1}, DayUnit, -1, 0},
        {{CAL_KOREA, 1, 3934, 1, 1, 1}, DayUnit, -1, 3933, 12, 31, 0},
        {{CAL_THAI, 1, 544, 1, 1, 1}, DayUnit, -1, 0},
        {{CAL_THAI, 1, 2144, 1, 1, 1}, DayUnit, -1, 2143, 12, 31, 0},
        {{CAL_GREGORIAN, 1, 1600, 2, 29, 2}, YearUnit, 1, 1601, 2, 28, 3},
        {{CAL_GREGORIAN, 1, 1700, 3, 1, 1}, DayUnit, -1, 1700, 2, 28, 0},
    };
    UINT i;
    CALDATETIME Date;
    DWORD Error;
    BOOL Ret;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Date = Cases[i].Date;
        Date.Hour = 4;
        Date.Tick = 440000;
        SetLastError(0xdeadbeef);
        Ret = pAdjustCalendarDate(&Date, Cases[i].Unit, Cases[i].Amount);
        Error = GetLastError();
        if (Cases[i].Year)
        {
            ok(Ret && Error == ERROR_SUCCESS && Date.Year == Cases[i].Year && Date.Month == Cases[i].Month &&
               Date.Day == Cases[i].Day && Date.DayOfWeek == Cases[i].Weekday && Date.CalId == Cases[i].Date.CalId &&
               Date.Era == 1 && Date.Hour == 4 && Date.Tick == 440000,
               "Case %u: adjustment returned %d, error %lu, date %u/%u/%u weekday %u\n",
               i, Ret, Error, Date.Year, Date.Month, Date.Day, Date.DayOfWeek);
        }
        else
            ok(!Ret && Error == ERROR_NOT_OWNER, "Case %u: adjustment returned %d, error %lu\n", i, Ret, Error);
    }
}

static void TestEarlyCalendarWeekdays(void)
{
    static const struct
    {
        CALDATETIME Date;
        DWORD Error;
    } Cases[] =
    {
        {{CAL_GREGORIAN, 1, 1, 1, 1, 1}, ERROR_SUCCESS},
        {{CAL_GREGORIAN, 1, 100, 3, 1, 1}, ERROR_SUCCESS},
        {{CAL_GREGORIAN, 1, 400, 2, 29, 2}, ERROR_SUCCESS},
        {{CAL_GREGORIAN, 1, 1600, 12, 31, 0}, ERROR_SUCCESS},
        {{CAL_KOREA, 1, 2334, 1, 1, 1}, ERROR_SUCCESS},
        {{CAL_THAI, 1, 544, 1, 1, 1}, ERROR_SUCCESS},
        {{CAL_JAPAN, 1, 1, 1, 1, 3}, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 1, 1, 9, 7, 1}, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 1, 1, 9, 8, 2}, ERROR_SUCCESS},
        {{CAL_TAIWAN, 1, 1, 1, 1, 1}, ERROR_SUCCESS},
        {{CAL_GREGORIAN, 1, 1700, 3, 1, 1}, ERROR_SUCCESS},
    };
    UINT i;
    CALDATETIME Date;
    DWORD Error;
    BOOL Ret;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Date = Cases[i].Date;
        Date.DayOfWeek = (Date.DayOfWeek + 1) % 7;
        SetLastError(0xdeadbeef);
        Ret = pUpdateCalendarDayOfWeek(&Date);
        Error = GetLastError();
        ok(Error == Cases[i].Error && Ret == (Cases[i].Error == ERROR_SUCCESS) &&
           (!Ret || Date.DayOfWeek == Cases[i].Date.DayOfWeek),
           "Case %u: update returned %d, error %lu, weekday %u\n", i, Ret, Error, Date.DayOfWeek);
    }
}

static void TestCalendarAdjustmentUnitErrors(void)
{
    static const struct
    {
        CALDATETIME Date;
        DWORD Error;
    } Cases[] =
    {
        {{CAL_GREGORIAN, 1, 2024, 4, 8, 1}, ERROR_SUCCESS},
        {{CAL_JAPAN, 4, 31, 4, 30, 2}, ERROR_SUCCESS},
        {{CAL_TAIWAN, 1, 113, 4, 8, 1}, ERROR_SUCCESS},
        {{CAL_KOREA, 1, 4357, 4, 8, 1}, ERROR_SUCCESS},
        {{CAL_HIJRI, 1, 1445, 9, 30, 1}, 0xdeadbeef},
        {{CAL_HEBREW, 1, 5784, 7, 29, 1}, ERROR_SUCCESS},
        {{CAL_PERSIAN, 1, 1403, 1, 20, 1}, 0xdeadbeef},
        {{CAL_UMALQURA, 1, 1445, 9, 29, 1}, ERROR_SUCCESS},
    };
    static const CALDATETIME_DATEUNIT Units[] = {EraUnit, HourUnit, MinuteUnit, SecondUnit, TickUnit};
    UINT i, j;
    CALDATETIME Date;
    DWORD Error;
    BOOL Ret;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        for (j = 0; j < ARRAYSIZE(Units); ++j)
        {
            Date = Cases[i].Date;
            SetLastError(0xdeadbeef);
            Ret = pAdjustCalendarDate(&Date, Units[j], 1);
            Error = GetLastError();
            ok(!Ret && Error == Cases[i].Error,
               "Calendar %lu, unit %d: adjustment returned %d, error %lu, expected %lu\n",
               Date.CalId, Units[j], Ret, Error, Cases[i].Error);
        }
    }
}

static void TestEarlyOwnCalendarAdjustments(void)
{
    static const struct
    {
        CALDATETIME Date;
        CALDATETIME_DATEUNIT Unit;
        INT Amount;
        UINT Year, Month, Day, Weekday;
        DWORD Error;
    } Cases[] =
    {
        {{CAL_HIJRI, 1, 1, 1, 1, 4}, DayUnit, 1, 1, 1, 2, 5, ERROR_SUCCESS},
        {{CAL_HIJRI, 1, 1, 1, 1, 4}, MonthUnit, 1, 1, 2, 1, 6, ERROR_SUCCESS},
        {{CAL_HIJRI, 1, 1, 1, 1, 4}, YearUnit, 1, 2, 1, 1, 1, ERROR_SUCCESS},
        {{CAL_HIJRI, 1, 1, 1, 1, 4}, DayUnit, -1, 0, 0, 0, 0, ERROR_NOT_OWNER},
        {{CAL_PERSIAN, 1, 1, 1, 1, 5}, DayUnit, 1, 1, 1, 2, 6, ERROR_SUCCESS},
        {{CAL_PERSIAN, 1, 1, 1, 1, 5}, MonthUnit, 1, 1, 2, 1, 1, ERROR_SUCCESS},
        {{CAL_PERSIAN, 1, 1, 1, 1, 5}, YearUnit, 1, 2, 1, 1, 6, ERROR_SUCCESS},
        {{CAL_PERSIAN, 1, 1, 1, 1, 5}, DayUnit, -1, 0, 0, 0, 0, ERROR_INVALID_PARAMETER},
        {{CAL_HIJRI, 1, 1009, 6, 26, 1}, DayUnit, -1, 1009, 6, 25, 0, ERROR_SUCCESS},
        {{CAL_PERSIAN, 1, 979, 10, 11, 1}, DayUnit, -1, 979, 10, 10, 0, ERROR_SUCCESS},
    };
    UINT i;
    CALDATETIME Date;
    DWORD Error;
    BOOL Ret;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Date = Cases[i].Date;
        SetLastError(ERROR_SUCCESS);
        Ret = pAdjustCalendarDate(&Date, Cases[i].Unit, Cases[i].Amount);
        Error = GetLastError();
        ok(Ret == (Cases[i].Error == ERROR_SUCCESS) && Error == Cases[i].Error &&
           (!Ret || (Date.Year == Cases[i].Year && Date.Month == Cases[i].Month &&
                     Date.Day == Cases[i].Day && Date.DayOfWeek == Cases[i].Weekday)),
           "Case %u: adjustment returned %d, error %lu, date %u/%u/%u weekday %u\n",
           i, Ret, Error, Date.Year, Date.Month, Date.Day, Date.DayOfWeek);
    }

    Date = MakeCal(CAL_HIJRI, 1, 1, 1, 1);
    Date.DayOfWeek = 0;
    SetLastError(0xdeadbeef);
    Ret = pUpdateCalendarDayOfWeek(&Date);
    Error = GetLastError();
    ok(Ret && Error == 0xdeadbeef && Date.DayOfWeek == 4,
       "Hijri weekday update returned %d, error %lu, weekday %u\n", Ret, Error, Date.DayOfWeek);

    Date = MakeCal(CAL_PERSIAN, 1, 1, 1, 1);
    Date.DayOfWeek = 0;
    SetLastError(0xdeadbeef);
    Ret = pUpdateCalendarDayOfWeek(&Date);
    Error = GetLastError();
    ok(Ret && Error == 0xdeadbeef && Date.DayOfWeek == 5,
       "Persian weekday update returned %d, error %lu, weekday %u\n", Ret, Error, Date.DayOfWeek);
}

static void TestCalendarReverseConversionRange(void)
{
    static const struct
    {
        CALDATETIME Date;
        DWORD Error;
    } Cases[] =
    {
        {{CAL_GREGORIAN, 1, 1, 1, 1, 1}, ERROR_NOT_OWNER},
        {{CAL_GREGORIAN, 1, 1600, 2, 29, 2}, ERROR_NOT_OWNER},
        {{CAL_GREGORIAN, 1, 1600, 2, 29, 3}, ERROR_INVALID_PARAMETER},
        {{CAL_KOREA, 1, 2334, 1, 1, 1}, ERROR_NOT_OWNER},
        {{CAL_THAI, 1, 544, 1, 1, 1}, ERROR_NOT_OWNER},
        {{CAL_HIJRI, 1, 1, 1, 1, 4}, ERROR_NOT_OWNER},
        {{CAL_HIJRI, 1, 1, 1, 1, 5}, ERROR_INVALID_PARAMETER},
        {{CAL_PERSIAN, 1, 1, 1, 1, 5}, ERROR_INVALID_PARAMETER},
        {{CAL_JAPAN, 1, 1, 1, 1, 3}, ERROR_INVALID_PARAMETER},
        {{CAL_JAPAN, 1, 1, 9, 7, 1}, ERROR_INVALID_PARAMETER},
    };
    UINT i;
    BOOL Ret;
    DWORD Error;
    SYSTEMTIME Time = {0};
    CALDATETIME Date;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Date = Cases[i].Date;
        SetLastError(0xdeadbeef);
        Ret = pConvertCalDateTimeToSystemTime(&Date, &Time);
        Error = GetLastError();
        ok(!Ret && Error == Cases[i].Error, "Case %u: conversion returned %d, error %lu, expected %lu\n",
           i, Ret, Error, Cases[i].Error);
    }

    Date = MakeCal(CAL_JAPAN, 1, 1, 9, 8);
    Date.DayOfWeek = 2;
    Ret = pConvertCalDateTimeToSystemTime(&Date, &Time);
    ok(Ret && Time.wYear == 1868 && Time.wMonth == 9 && Time.wDay == 8 && Time.wDayOfWeek == 2,
       "Conversion returned %d, date %u/%u/%u weekday %u\n",
       Ret, Time.wYear, Time.wMonth, Time.wDay, Time.wDayOfWeek);
}

static void TestEarlyHebrewCalendarDates(void)
{
    static const struct
    {
        UINT Year, Month, Day, Weekday;
        CALDATETIME_DATEUNIT Unit;
        INT Amount;
        UINT ResultYear, ResultMonth, ResultDay, ResultWeekday;
    } Cases[] =
    {
        {5342, 12, 1, 5, YearUnit, 1, 0},
        {5343, 1, 1, 1, YearUnit, 1, 5344, 1, 1, 6},
        {5343, 1, 1, 1, MonthUnit, 1, 5343, 2, 1, 3},
        {5343, 1, 1, 1, DayUnit, 0, 0},
        {5343, 4, 6, 5, DayUnit, 1, 5343, 4, 7, 6},
        {5343, 4, 7, 6, MonthUnit, -1, 5343, 3, 7, 4},
        {5343, 4, 7, 6, WeekUnit, -1, 0},
        {5343, 4, 7, 6, DayUnit, 1, 5343, 4, 8, 0},
    };
    CALDATETIME Date;
    SYSTEMTIME Time = {0};
    UINT i;
    DWORD Error;
    BOOL Ret;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Date = MakeCal(CAL_HEBREW, 1, Cases[i].Year, Cases[i].Month, Cases[i].Day);
        Date.DayOfWeek = Cases[i].Weekday;
        SetLastError(0xdeadbeef);
        Ret = pAdjustCalendarDate(&Date, Cases[i].Unit, Cases[i].Amount);
        Error = GetLastError();
        if (Cases[i].ResultYear)
            ok(Ret && Error == ERROR_SUCCESS && Date.Year == Cases[i].ResultYear &&
               Date.Month == Cases[i].ResultMonth && Date.Day == Cases[i].ResultDay &&
               Date.DayOfWeek == Cases[i].ResultWeekday,
               "Case %u: adjustment returned %d, error %lu, date %u/%u/%u weekday %u\n",
               i, Ret, Error, Date.Year, Date.Month, Date.Day, Date.DayOfWeek);
        else
            ok(!Ret && Error == ERROR_NOT_OWNER, "Case %u: adjustment returned %d, error %lu\n", i, Ret, Error);
    }

    Date = MakeCal(CAL_HEBREW, 1, 5342, 12, 1);
    Date.DayOfWeek = 5;
    SetLastError(0xdeadbeef);
    Ret = pUpdateCalendarDayOfWeek(&Date);
    Error = GetLastError();
    ok(!Ret && Error == ERROR_NOT_OWNER, "Weekday update returned %d, error %lu\n", Ret, Error);
    Ret = pConvertCalDateTimeToSystemTime(&Date, &Time);
    Error = GetLastError();
    ok(!Ret && Error == ERROR_INVALID_PARAMETER, "Conversion returned %d, error %lu\n", Ret, Error);

    Date = MakeCal(CAL_HEBREW, 1, 5343, 1, 1);
    Date.DayOfWeek = 0;
    SetLastError(0xdeadbeef);
    Ret = pUpdateCalendarDayOfWeek(&Date);
    Error = GetLastError();
    ok(Ret && Error == ERROR_SUCCESS && Date.DayOfWeek == 1,
       "Weekday update returned %d, error %lu, weekday %u\n", Ret, Error, Date.DayOfWeek);
    Date.DayOfWeek = 1;
    Ret = pConvertCalDateTimeToSystemTime(&Date, &Time);
    Error = GetLastError();
    ok(!Ret && Error == ERROR_NOT_OWNER, "Conversion returned %d, error %lu\n", Ret, Error);

    Date = MakeCal(CAL_HEBREW, 1, 5361, 4, 27);
    Date.DayOfWeek = 1;
    Ret = pConvertCalDateTimeToSystemTime(&Date, &Time);
    ok(Ret && Time.wYear == 1601 && Time.wMonth == 1 && Time.wDay == 1 && Time.wDayOfWeek == 1,
       "Conversion returned %d, date %u/%u/%u weekday %u\n",
       Ret, Time.wYear, Time.wMonth, Time.wDay, Time.wDayOfWeek);
}

static void TestExtendedJapaneseEraDates(void)
{
    static const struct
    {
        CALDATETIME CalendarDate;
        SYSTEMTIME Time;
    } Conversions[] =
    {
        {{CAL_JAPAN, 4, 32, 2, 29, 6}, {2020, 2, 6, 29}},
        {{CAL_JAPAN, 3, 75, 2, 29, 2}, {2000, 2, 2, 29}},
        {{CAL_JAPAN, 1, 133, 2, 29, 2}, {2000, 2, 2, 29}},
        {{CAL_JAPAN, 1, 8132, 12, 31, 5}, {9999, 12, 5, 31}},
    };
    static const struct
    {
        CALDATETIME CalendarDate;
        LPCWSTR Picture, Text;
    } Formats[] =
    {
        {{CAL_JAPAN, 4, 32, 2, 29, 6}, L"yyyy-MM-dd", L"32-02-29"},
        {{CAL_JAPAN, 4, 32, 2, 29, 6}, L"gg y/M/d", L"\x5e73\x6210 32/2/29"},
        {{CAL_JAPAN, 1, 133, 2, 29, 2}, L"yyyy-MM-dd", L"133-02-29"},
        {{CAL_JAPAN, 5, 7981, 12, 31, 5}, L"y|yy|yyyy", L"81|81|7981"},
        {{CAL_JAPAN, 4, 31, 5, 1, 3}, L"gg y/M/d", L"\x5e73\x6210 31/5/1"},
    };
    CALDATETIME Date;
    SYSTEMTIME Time = {0};
    WCHAR Buffer[64] = {0};
    BOOL Ret;
    int Length;
    UINT i;
    DWORD Error;

    for (i = 0; i < ARRAYSIZE(Conversions); ++i)
    {
        Date = Conversions[i].CalendarDate;
        Ret = pConvertCalDateTimeToSystemTime(&Date, &Time);
        ok(Ret && Time.wYear == Conversions[i].Time.wYear && Time.wMonth == Conversions[i].Time.wMonth &&
           Time.wDay == Conversions[i].Time.wDay && Time.wDayOfWeek == Conversions[i].Time.wDayOfWeek,
           "Conversion %u returned %d, date %u/%u/%u weekday %u\n",
           i, Ret, Time.wYear, Time.wMonth, Time.wDay, Time.wDayOfWeek);
    }

    Date = Conversions[0].CalendarDate;
    Date.DayOfWeek = 0;
    SetLastError(0xdeadbeef);
    Ret = pConvertCalDateTimeToSystemTime(&Date, &Time);
    Error = GetLastError();
    ok(!Ret && Error == ERROR_INVALID_PARAMETER, "Conversion returned %d, error %lu\n", Ret, Error);

    Ret = pUpdateCalendarDayOfWeek(&Date);
    ok(Ret && Date.Era == 4 && Date.Year == 32 && Date.DayOfWeek == 6,
       "Update returned %d, era %u year %u weekday %u\n", Ret, Date.Era, Date.Year, Date.DayOfWeek);
    Date = Conversions[0].CalendarDate;
    Ret = pAdjustCalendarDate(&Date, DayUnit, 0);
    ok(Ret && Date.Era == 5 && Date.Year == 2 && Date.Month == 2 && Date.Day == 29 && Date.DayOfWeek == 6,
       "Adjustment returned %d, era %u date %u/%u/%u weekday %u\n",
       Ret, Date.Era, Date.Year, Date.Month, Date.Day, Date.DayOfWeek);

    for (i = 0; i < ARRAYSIZE(Formats); ++i)
    {
        Date = Formats[i].CalendarDate;
        memset(Buffer, 0, sizeof(Buffer));
        Length = pGetCalendarDateFormatEx(L"ja-JP", 0, &Date, Formats[i].Picture, Buffer, ARRAYSIZE(Buffer));
        ok(Length && !wcscmp(Buffer, Formats[i].Text), "Format %u returned %d, text %s\n",
           i, Length, wine_dbgstr_w(Buffer));
    }
}

static void TestCalendarYearRangeStatus(void)
{
    static const struct
    {
        CALID Calendar;
        UINT Era, Year;
    } Cases[] =
    {
        {CAL_GREGORIAN, 1, 0},
        {CAL_GREGORIAN, 1, 10000},
        {CAL_GREGORIAN_XLIT_FRENCH, 1, 10000},
        {CAL_JAPAN, 5, 7982},
        {CAL_TAIWAN, 1, 0},
        {CAL_KOREA, 1, 2333},
        {CAL_THAI, 1, 10543},
        {CAL_HIJRI, 1, 0},
        {CAL_HEBREW, 1, 6000},
        {CAL_PERSIAN, 1, 9379},
        {CAL_UMALQURA, 1, 1317},
    };
    UINT i;
    CALDATETIME Input, Date;
    SYSTEMTIME Time = {0};
    DWORD Error, ExpectedError;
    BOOL Ret;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Input = MakeCal(Cases[i].Calendar, Cases[i].Era, Cases[i].Year, 1, 1);
        Input.DayOfWeek = 1;
        ExpectedError = Cases[i].Calendar == CAL_PERSIAN ? ERROR_INVALID_PARAMETER : ERROR_NOT_OWNER;
        Date = Input;
        SetLastError(0xdeadbeef);
        Ret = pUpdateCalendarDayOfWeek(&Date);
        Error = GetLastError();
        ok(!Ret && Error == ExpectedError, "Case %u: weekday update returned %d, error %lu, expected %lu\n",
           i, Ret, Error, ExpectedError);

        Date = Input;
        SetLastError(0xdeadbeef);
        Ret = pAdjustCalendarDate(&Date, DayUnit, 0);
        Error = GetLastError();
        ok(!Ret && Error == ExpectedError, "Case %u: adjustment returned %d, error %lu, expected %lu\n",
           i, Ret, Error, ExpectedError);

        SetLastError(0xdeadbeef);
        Ret = pConvertCalDateTimeToSystemTime(&Input, &Time);
        Error = GetLastError();
        ok(!Ret && Error == ERROR_INVALID_PARAMETER, "Case %u: conversion returned %d, error %lu\n", i, Ret, Error);
    }
}

static void TestCalendarSupportedRangeLowerBounds(void)
{
    static const struct
    {
        CALID Calendar;
        UINT Year, Month, Day, DayOfWeek;
        DWORD LastError;
    } Cases[] =
    {
        {CAL_GREGORIAN,                1, 1, 1, 1, 0xdeadbeef},
        {CAL_GREGORIAN_US,             1, 1, 1, 1, 0xdeadbeef},
        {CAL_JAPAN,                    1, 9, 8, 2, 0xdeadbeef},
        {CAL_TAIWAN,                   1, 1, 1, 1, 0xdeadbeef},
        {CAL_KOREA,                 2334, 1, 1, 1, 0xdeadbeef},
        {CAL_HIJRI,                    1, 1, 1, 4, 0xdeadbeef},
        {CAL_THAI,                   544, 1, 1, 1, 0xdeadbeef},
        {CAL_HEBREW,                5343, 4, 7, 6, 0xdeadbeef},
        {CAL_GREGORIAN_ME_FRENCH,      1, 1, 1, 1, 0xdeadbeef},
        {CAL_GREGORIAN_ARABIC,         1, 1, 1, 1, 0xdeadbeef},
        {CAL_GREGORIAN_XLIT_ENGLISH,   1, 1, 1, 1, 0xdeadbeef},
        {CAL_GREGORIAN_XLIT_FRENCH,    1, 1, 1, 1, 0xdeadbeef},
        {CAL_PERSIAN,                  1, 1, 1, 5, 0xdeadbeef},
        {CAL_UMALQURA,              1318, 1, 1, 1, 0xdeadbeef},
    };
    CALDATETIME Min, Max;
    DWORD Error;
    BOOL Ret;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        memset(&Min, 0xcc, sizeof(Min));
        memset(&Max, 0xcc, sizeof(Max));
        SetLastError(0xdeadbeef);
        Ret = pGetCalendarSupportedDateRange(Cases[i].Calendar, &Min, &Max);
        Error = GetLastError();
        ok(Ret && Error == Cases[i].LastError, "Calendar %lu returned %d, error %lu\n",
           Cases[i].Calendar, Ret, Error);
        ok_cal(Min, Cases[i].Calendar, 1, Cases[i].Year, Cases[i].Month, Cases[i].Day, Cases[i].DayOfWeek);
    }
}

static void TestCalendarFormatZeroCapacity(void)
{
    static const struct
    {
        LPCWSTR Locale;
        CALDATETIME Date;
    } Cases[] =
    {
        {L"en-US", {CAL_GREGORIAN, 1, 2008, 3, 14, 5}},
        {L"ja-JP", {CAL_JAPAN, 5, 6, 4, 8, 1}},
        {L"ar-SA", {CAL_HIJRI, 1, 1421, 10, 6, 1}},
        {L"he-IL", {CAL_HEBREW, 1, 5784, 8, 15, 2}},
    };
    WCHAR Buffer[32];
    int Ret;
    UINT i;
    DWORD Error;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        CALDATETIME Date = Cases[i].Date;

        SetLastError(0xdeadbeef);
        Ret = pGetCalendarDateFormatEx(Cases[i].Locale, 0, &Date, L"yyyy/MM/dd", NULL, 0);
        ok_error(Ret, ERROR_INSUFFICIENT_BUFFER);

        Buffer[0] = 0x5555;
        SetLastError(0xdeadbeef);
        Ret = pGetCalendarDateFormatEx(Cases[i].Locale, 0, &Date, L"yyyy/MM/dd", Buffer, 0);
        Error = GetLastError();
        ok(!Ret && Error == ERROR_INSUFFICIENT_BUFFER && Buffer[0] == 0x5555,
           "Case %u returned %d, error %lu, buffer starts at %#x\n", i, Ret, Error, Buffer[0]);

        SetLastError(0xdeadbeef);
        Ret = pGetCalendarDateFormatEx(Cases[i].Locale, 0, &Date, L"yyyy/MM/dd", Buffer, -1);
        ok_error(Ret, ERROR_INVALID_PARAMETER);
    }
}

static void TestCalendarFormatSuccessResult(void)
{
    static const struct
    {
        LPCWSTR Locale;
        CALDATETIME Date;
        DWORD Error;
    } Cases[] =
    {
        {L"en-US", {CAL_GREGORIAN, 1, 2008, 3, 14, 5}, ERROR_SUCCESS},
        {L"en-US", {CAL_GREGORIAN_US, 1, 2008, 3, 14, 5}, ERROR_SUCCESS},
        {L"ja-JP", {CAL_JAPAN, 5, 6, 4, 8, 1}, ERROR_SUCCESS},
        {L"ar-SA", {CAL_HIJRI, 1, 1421, 10, 6, 1}, 0xdeadbeef},
        {L"ar-SA", {CAL_UMALQURA, 1, 1445, 9, 1, 1}, ERROR_SUCCESS},
        {L"he-IL", {CAL_HEBREW, 1, 5784, 8, 15, 2}, ERROR_SUCCESS},
        {L"fa-IR", {CAL_PERSIAN, 1, 1403, 1, 1, 3}, 0xdeadbeef},
        {L"th-TH", {CAL_THAI, 1, 2551, 3, 14, 5}, ERROR_SUCCESS},
    };
    WCHAR Buffer[64] = {0};
    int Ret;
    UINT i;
    DWORD Error;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        CALDATETIME Date = Cases[i].Date;

        SetLastError(0xdeadbeef);
        Ret = pGetCalendarDateFormatEx(Cases[i].Locale, 0, &Date, L"yyyy/MM/dd", Buffer, ARRAYSIZE(Buffer));
        Error = GetLastError();
        ok(Ret == TRUE && Error == Cases[i].Error, "Case %u returned %d, error %lu\n", i, Ret, Error);
    }
}

static void TestCalendarFormatNullBuffer(void)
{
    static const struct
    {
        LPCWSTR Locale;
        CALDATETIME Date;
    } Cases[] =
    {
        {L"en-US", {CAL_GREGORIAN, 1, 2008, 3, 14, 5}},
        {L"ja-JP", {CAL_JAPAN, 5, 6, 4, 8, 1}},
        {L"ar-SA", {CAL_HIJRI, 1, 1421, 10, 6, 1}},
        {L"he-IL", {CAL_HEBREW, 1, 5784, 8, 15, 2}},
    };
    int Ret;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        CALDATETIME Date = Cases[i].Date;

        SetLastError(0xdeadbeef);
        Ret = pGetCalendarDateFormatEx(Cases[i].Locale, 0, &Date, L"yyyy/MM/dd", NULL, 64);
        ok_error(Ret, ERROR_INVALID_PARAMETER);

        SetLastError(0xdeadbeef);
        Ret = pGetCalendarDateFormatEx(Cases[i].Locale, 0, &Date, L"yyyy/MM/dd", NULL, 0);
        ok_error(Ret, ERROR_INSUFFICIENT_BUFFER);
    }
}

static void TestCalendarFormatShortBuffer(void)
{
    static const struct
    {
        LPCWSTR Locale;
        CALDATETIME Date;
    } Cases[] =
    {
        {L"en-US", {CAL_GREGORIAN, 1, 2008, 3, 14, 5}},
        {L"ar-SA", {CAL_HIJRI, 1, 1421, 10, 6, 1}},
        {L"ja-JP", {CAL_JAPAN, 5, 6, 4, 8, 1}},
        {L"he-IL", {CAL_HEBREW, 1, 5784, 8, 15, 2}},
    };
    static const WCHAR LongText[] =
        L"123456789012345678901234567890123456789012345678901234567890"
        L"123456789012345678901234567890123456789012345678901234567890";
    WCHAR Buffer[160], Initial[160], Picture[160];
    int Ret;
    UINT i;
    DWORD Error;

    memset(Initial, 0x55, sizeof(Initial));
    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        CALDATETIME Date = Cases[i].Date;

        memcpy(Buffer, Initial, sizeof(Buffer));
        SetLastError(0xdeadbeef);
        Ret = pGetCalendarDateFormatEx(Cases[i].Locale, 0, &Date, L"yyyy/MM/dd", Buffer, 2);
        Error = GetLastError();
        ok(!Ret && Error == ERROR_INSUFFICIENT_BUFFER && !memcmp(Buffer, Initial, sizeof(Buffer)),
           "Case %u returned %d, error %lu, buffer starts at %#x\n", i, Ret, Error, Buffer[0]);
    }

    StringCchPrintfW(Picture, ARRAYSIZE(Picture), L"'%s'", LongText);
    for (i = 0; i < 2; ++i)
    {
        CALDATETIME Date = Cases[i].Date;

        memcpy(Buffer, Initial, sizeof(Buffer));
        SetLastError(0xdeadbeef);
        Ret = pGetCalendarDateFormatEx(Cases[i].Locale, 0, &Date, Picture, Buffer, ARRAYSIZE(LongText) - 1);
        Error = GetLastError();
        ok(!Ret && Error == ERROR_INSUFFICIENT_BUFFER && !memcmp(Buffer, Initial, sizeof(Buffer)),
           "Case %u returned %d, error %lu, buffer starts at %#x\n", i, Ret, Error, Buffer[0]);

        Ret = pGetCalendarDateFormatEx(Cases[i].Locale, 0, &Date, Picture, Buffer, ARRAYSIZE(LongText));
        ok(Ret == TRUE && !wcscmp(Buffer, LongText) && Buffer[ARRAYSIZE(LongText)] == 0x5555,
           "Case %u returned %d on an exact fit\n", i, Ret);
    }
}

static void TestCalendarFormatValidationOrder(void)
{
    static const struct
    {
        LPCWSTR Locale;
        CALDATETIME Date;
        DWORD DateError;
    } Cases[] =
    {
        {L"en-US", {CAL_GREGORIAN, 1, 2008, 3, 14, 5}, ERROR_INVALID_PARAMETER},
        {L"ja-JP", {CAL_JAPAN, 5, 6, 4, 8, 1}, ERROR_NOT_OWNER},
    };
    static const DWORD Flags[] = {DATE_SHORTDATE | DATE_LONGDATE, DATE_LTRREADING | DATE_RTLREADING};
    WCHAR Buffer[64];
    DWORD Error, Expected;
    int Ret;
    UINT i, j, k;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    for (j = 0; j < ARRAYSIZE(Flags); ++j)
    for (k = 0; k < 2; ++k)
    {
        CALDATETIME Date = Cases[i].Date;

        if (k)
            Date.DayOfWeek = 7;
        Expected = k ? Cases[i].DateError : ERROR_INVALID_FLAGS;
        SetLastError(0xdeadbeef);
        Ret = pGetCalendarDateFormatEx(Cases[i].Locale, Flags[j], &Date, NULL, Buffer, ARRAYSIZE(Buffer));
        Error = GetLastError();
        ok(!Ret && Error == Expected, "Case %u, flags %lu, weekday %u returned %d, error %lu\n",
           i, Flags[j], Date.DayOfWeek, Ret, Error);
    }
}

static void TestCalendarFormatLocaleValidationOrder(void)
{
    static const struct
    {
        LPCWSTR Locale;
        CALDATETIME Date;
        DWORD Error;
    } Cases[] =
    {
        {L"en-US", {CAL_GREGORIAN, 1, 2008, 3, 14, 5}, ERROR_INVALID_FLAGS},
        {L"zh-TW", {CAL_TAIWAN, 1, 113, 4, 8, 1}, ERROR_INVALID_PARAMETER},
        {L"en-US", {CAL_JAPAN, 5, 6, 4, 8, 1}, ERROR_INVALID_PARAMETER},
        {L"en-US", {CAL_THAI, 1, 2567, 4, 8, 1}, ERROR_INVALID_PARAMETER},
        {L"en-US", {CAL_HIJRI, 1, 1421, 10, 6, 1}, ERROR_INVALID_PARAMETER},
        {L"x_@", {CAL_GREGORIAN, 1, 2008, 3, 14, 5}, ERROR_INVALID_PARAMETER},
    };
    static const DWORD Flags[] = {DATE_USE_ALT_CALENDAR, DATE_SHORTDATE | DATE_LONGDATE};
    WCHAR Buffer[64];
    DWORD Error;
    UINT i, j;
    int Ret;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    for (j = 0; j < ARRAYSIZE(Flags); ++j)
    {
        CALDATETIME Date = Cases[i].Date;

        SetLastError(0xdeadbeef);
        Ret = pGetCalendarDateFormatEx(Cases[i].Locale, Flags[j], &Date, NULL, Buffer, ARRAYSIZE(Buffer));
        Error = GetLastError();
        ok(!Ret && Error == Cases[i].Error, "Case %u, flags %#lx returned %d, error %lu\n",
           i, Flags[j], Ret, Error);
    }
}

static void TestCalendarFormatAcpFlag(void)
{
    static const struct
    {
        LPCWSTR Locale;
        CALDATETIME Date;
    } Cases[] =
    {
        {L"en-US", {CAL_GREGORIAN, 1, 2008, 3, 14, 5}},
        {L"ja-JP", {CAL_JAPAN, 5, 6, 4, 8, 1}},
        {L"ar-SA", {CAL_HIJRI, 1, 1421, 10, 6, 1}},
        {L"he-IL", {CAL_HEBREW, 1, 5784, 8, 15, 2}},
    };
    static const struct
    {
        DWORD Flags;
        LPCWSTR Picture;
    } Modes[] =
    {
        {0, L"yyyy/MM/dd"},
        {DATE_LONGDATE | DATE_RTLREADING, NULL},
    };
    WCHAR Reference[64] = {0}, Buffer[64] = {0};
    int Plain, Ret;
    DWORD PlainError, Error;
    UINT i, j;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    for (j = 0; j < ARRAYSIZE(Modes); ++j)
    {
        CALDATETIME Date = Cases[i].Date;

        SetLastError(0xdeadbeef);
        Plain = pGetCalendarDateFormatEx(Cases[i].Locale, Modes[j].Flags, &Date, Modes[j].Picture,
                                        Reference, ARRAYSIZE(Reference));
        PlainError = GetLastError();
        SetLastError(0xdeadbeef);
        Ret = pGetCalendarDateFormatEx(Cases[i].Locale, Modes[j].Flags | LOCALE_USE_CP_ACP, &Date,
                                      Modes[j].Picture, Buffer, ARRAYSIZE(Buffer));
        Error = GetLastError();
        ok(Plain == TRUE && Ret == Plain && Error == PlainError && !wcscmp(Buffer, Reference),
           "Case %u, mode %u returned %d/%d and errors %lu/%lu\n", i, j, Plain, Ret, PlainError, Error);
    }
}

static void TestCalendarFormatEarlyDates(void)
{
    static const struct
    {
        LPCWSTR Locale;
        CALDATETIME Date;
        LPCWSTR Text;
        DWORD Error;
    } Cases[] =
    {
        {L"en-US", {CAL_GREGORIAN, 1, 1, 1, 1, 1}, L"01/01/01", ERROR_SUCCESS},
        {L"en-US", {CAL_GREGORIAN_US, 1, 1582, 1, 1, 5}, L"1582/01/01", ERROR_SUCCESS},
        {L"ko-KR", {CAL_KOREA, 1, 2334, 1, 1, 1}, L"2334/01/01", ERROR_SUCCESS},
        {L"th-TH", {CAL_THAI, 1, 544, 1, 1, 1}, L"544/01/01", ERROR_SUCCESS},
        {L"ar-SA", {CAL_HIJRI, 1, 1, 1, 1, 4}, L"01/01/01", 0xdeadbeef},
        {L"fa-IR", {CAL_PERSIAN, 1, 1, 1, 1, 5}, L"01/01/01", 0xdeadbeef},
        {L"he-IL", {CAL_HEBREW, 1, 5343, 4, 6, 5}, L"\x05e9\x05de\"\x05d2/\x05d3'/\x05d5'", ERROR_SUCCESS},
        {L"en-US", {CAL_GREGORIAN, 1, 1601, 1, 1, 1}, L"1601/01/01", ERROR_SUCCESS},
    };
    static const WCHAR Picture[] = L"yyyy/MM/dd";
    WCHAR Buffer[64] = {0};
    CALDATETIME Date;
    DWORD Error;
    UINT i;
    int Ret;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Date = Cases[i].Date;
        SetLastError(0xdeadbeef);
        Ret = pGetCalendarDateFormatEx(Cases[i].Locale, 0, &Date, Picture, Buffer, ARRAYSIZE(Buffer));
        Error = GetLastError();
        ok(Ret == TRUE && Error == Cases[i].Error && !wcscmp(Buffer, Cases[i].Text),
           "Case %u returned %d, error %lu, text %s\n", i, Ret, Error, wine_dbgstr_w(Buffer));
    }

    Date = Cases[0].Date;
    SetLastError(0xdeadbeef);
    Ret = pGetCalendarDateFormatEx(L"en-US", 0, &Date, Picture, NULL, 0);
    Error = GetLastError();
    ok(!Ret && Error == ERROR_INSUFFICIENT_BUFFER, "Early size query returned %d, error %lu\n", Ret, Error);
    SetLastError(0xdeadbeef);
    Ret = pGetCalendarDateFormatEx(L"en-US", 0, &Date, Picture, Buffer, 1);
    Error = GetLastError();
    ok(!Ret && Error == ERROR_INSUFFICIENT_BUFFER, "Early short buffer returned %d, error %lu\n", Ret, Error);
}

static void TestCalendarFormatYearRangeStatus(void)
{
    static const struct
    {
        LPCWSTR Locale;
        CALID Calendar;
        UINT Year;
        DWORD Error;
    } Cases[] =
    {
        {L"en-US", CAL_GREGORIAN,     0, ERROR_NOT_OWNER},
        {L"en-US", CAL_GREGORIAN, 10000, ERROR_NOT_OWNER},
        {L"ko-KR", CAL_KOREA,      2333, ERROR_NOT_OWNER},
        {L"ko-KR", CAL_KOREA,     12333, ERROR_NOT_OWNER},
        {L"th-TH", CAL_THAI,        543, ERROR_NOT_OWNER},
        {L"th-TH", CAL_THAI,      10543, ERROR_NOT_OWNER},
        {L"ar-SA", CAL_HIJRI,         0, ERROR_NOT_OWNER},
        {L"ar-SA", CAL_HIJRI,      9667, ERROR_NOT_OWNER},
        {L"fa-IR", CAL_PERSIAN,       0, ERROR_INVALID_PARAMETER},
        {L"fa-IR", CAL_PERSIAN,    9379, ERROR_INVALID_PARAMETER},
        {L"he-IL", CAL_HEBREW,     5342, ERROR_NOT_OWNER},
        {L"he-IL", CAL_HEBREW,     6000, ERROR_NOT_OWNER},
        {L"ar-SA", CAL_UMALQURA,   1317, ERROR_NOT_OWNER},
        {L"ar-SA", CAL_UMALQURA,   1501, ERROR_NOT_OWNER},
        {L"ja-JP", CAL_JAPAN,         0, ERROR_NOT_OWNER},
        {L"ja-JP", CAL_JAPAN,      8133, ERROR_NOT_OWNER},
    };
    WCHAR Buffer[64];
    UINT i;
    DWORD Error;
    int Ret;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        CALDATETIME Date = MakeCal(Cases[i].Calendar, 1, Cases[i].Year, 1, 1);

        SetLastError(0xdeadbeef);
        Ret = pGetCalendarDateFormatEx(Cases[i].Locale, 0, &Date, L"yyyy/MM/dd", Buffer, ARRAYSIZE(Buffer));
        Error = GetLastError();
        ok(!Ret && Error == Cases[i].Error, "Case %u returned %d, error %lu\n", i, Ret, Error);
    }
}

static void TestCalendarZeroDayWeekday(void)
{
    static const struct
    {
        CALID Calendar;
        UINT Era, Year, Month, Weekday;
        BOOL Ret;
        DWORD Error;
    } Cases[] =
    {
        {CAL_GREGORIAN, 1, 2024, 4, 0, TRUE, ERROR_SUCCESS},
        {CAL_GREGORIAN, 1, 1, 1, 0, TRUE, ERROR_SUCCESS},
        {CAL_GREGORIAN, 1, 1601, 1, 0, TRUE, ERROR_SUCCESS},
        {CAL_GREGORIAN_US, 1, 2024, 1, 0, TRUE, ERROR_SUCCESS},
        {CAL_JAPAN, 5, 6, 4, 0, TRUE, ERROR_SUCCESS},
        {CAL_JAPAN, 1, 1, 9, 7, FALSE, ERROR_NOT_OWNER},
        {CAL_KOREA, 1, 4357, 1, 0, TRUE, ERROR_SUCCESS},
        {CAL_HIJRI, 1, 1445, 9, 7, FALSE, ERROR_INVALID_PARAMETER},
        {CAL_PERSIAN, 1, 1403, 1, 7, FALSE, ERROR_INVALID_PARAMETER},
    };
    DWORD Error;
    UINT i;
    BOOL Ret;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        CALDATETIME Date = MakeCal(Cases[i].Calendar, Cases[i].Era, Cases[i].Year, Cases[i].Month, 0);

        Date.DayOfWeek = 7;
        SetLastError(0xdeadbeef);
        Ret = pUpdateCalendarDayOfWeek(&Date);
        Error = GetLastError();
        ok(Ret == Cases[i].Ret && Error == Cases[i].Error && Date.DayOfWeek == Cases[i].Weekday &&
           Date.Day == 0 && Date.Month == Cases[i].Month && Date.Year == Cases[i].Year && Date.Era == Cases[i].Era,
           "Case %u returned %d, error %lu, era %u year %u month %u day %u weekday %u\n",
           i, Ret, Error, Date.Era, Date.Year, Date.Month, Date.Day, Date.DayOfWeek);
    }
}

static void TestCalendarFormatZeroDay(void)
{
    static const struct
    {
        LPCWSTR Locale;
        CALDATETIME Date;
        DWORD Flags;
        LPCWSTR Picture, Text;
        DWORD Error;
    } Cases[] =
    {
        {L"en-US", {CAL_GREGORIAN, 1, 2024, 4, 0, 0}, 0, L"yyyy/MM/dd", L"2024/04/00", ERROR_SUCCESS},
        {L"en-US", {CAL_GREGORIAN, 1, 2024, 2, 0, 3}, DATE_LONGDATE, NULL, L"Wednesday, February 0, 2024", ERROR_SUCCESS},
        {L"en-US", {CAL_GREGORIAN, 1, 1, 1, 0, 0}, 0, L"yyyy/MM/dd", L"01/01/00", ERROR_SUCCESS},
        {L"ja-JP", {CAL_JAPAN, 5, 1, 5, 0, 2}, 0, L"yyyy/MM/dd", L"01/05/00", ERROR_SUCCESS},
        {L"ko-KR", {CAL_KOREA, 1, 4357, 1, 0, 0}, 0, L"yyyy/MM/dd", L"4357/01/00", ERROR_SUCCESS},
        {L"th-TH", {CAL_THAI, 1, 2567, 1, 0, 0}, 0, L"yyyy/MM/dd", L"2567/01/00", ERROR_SUCCESS},
        {L"ja-JP", {CAL_JAPAN, 5, 6, 4, 0, 7}, 0, L"yyyy/MM/dd", NULL, ERROR_NOT_OWNER},
        {L"he-IL", {CAL_HEBREW, 1, 5784, 8, 0, 7}, 0, L"yyyy/MM/dd", NULL, ERROR_INVALID_PARAMETER},
    };
    WCHAR Buffer[64] = {0};
    DWORD Error;
    UINT i;
    int Ret;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        CALDATETIME Date = Cases[i].Date;

        SetLastError(0xdeadbeef);
        Ret = pGetCalendarDateFormatEx(Cases[i].Locale, Cases[i].Flags, &Date, Cases[i].Picture,
                                      Buffer, ARRAYSIZE(Buffer));
        Error = GetLastError();
        ok(Ret == (Cases[i].Text != NULL) && Error == Cases[i].Error &&
           (!Ret || !wcscmp(Buffer, Cases[i].Text)),
           "Case %u returned %d, error %lu, text %s\n", i, Ret, Error, wine_dbgstr_w(Ret ? Buffer : L""));
    }
}

static void TestCalendarReverseZeroDay(void)
{
    static const struct
    {
        CALDATETIME Date;
        WORD Year;
        BOOL Ret;
        DWORD Error;
    } Cases[] =
    {
        {{CAL_GREGORIAN, 1, 2024, 4, 0, 0}, 2024, TRUE, ERROR_SUCCESS},
        {{CAL_GREGORIAN, 1, 1601, 1, 0, 0}, 1601, TRUE, ERROR_SUCCESS},
        {{CAL_JAPAN, 5, 1, 5, 0, 2}, 2019, TRUE, ERROR_SUCCESS},
        {{CAL_KOREA, 1, 4357, 1, 0, 0}, 2024, TRUE, ERROR_SUCCESS},
        {{CAL_GREGORIAN, 1, 1, 1, 0, 0}, 0, FALSE, ERROR_NOT_OWNER},
        {{CAL_PERSIAN, 1, 1403, 1, 0, 0}, 0, FALSE, ERROR_INVALID_PARAMETER},
        {{CAL_GREGORIAN, 1, 2024, 4, 0, 7}, 0, FALSE, ERROR_INVALID_PARAMETER},
    };
    SYSTEMTIME Time = {0};
    BOOL Ret;
    UINT i;
    DWORD Error;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        CALDATETIME Date = Cases[i].Date;

        SetLastError(0xdeadbeef);
        Ret = pConvertCalDateTimeToSystemTime(&Date, &Time);
        Error = GetLastError();
        ok(Ret == Cases[i].Ret && Error == Cases[i].Error &&
           (!Ret || (Time.wYear == Cases[i].Year && Time.wMonth == Date.Month &&
                     Time.wDay == 0 && Time.wDayOfWeek == Date.DayOfWeek)),
           "Case %u returned %d, error %lu, date %u/%u/%u weekday %u\n",
           i, Ret, Error, Time.wYear, Time.wMonth, Time.wDay, Time.wDayOfWeek);
    }
}

static void TestCalendarAdjustZeroDayWeek(void)
{
    static const struct
    {
        CALDATETIME Input;
        CALDATETIME_DATEUNIT Unit;
        INT Amount;
        CALDATETIME Expected;
        DWORD Error;
    } Cases[] =
    {
        {{CAL_GREGORIAN, 1, 2024, 3, 0, 4}, DayUnit, 1, {CAL_GREGORIAN, 1, 2024, 3, 1, 5}, ERROR_SUCCESS},
        {{CAL_GREGORIAN, 1, 2024, 3, 0, 4}, DayUnit, 0, {CAL_GREGORIAN, 1, 2024, 2, 29, 4}, ERROR_SUCCESS},
        {{CAL_GREGORIAN, 1, 2024, 3, 0, 4}, WeekUnit, 1, {CAL_GREGORIAN, 1, 2024, 3, 7, 4}, ERROR_SUCCESS},
        {{CAL_GREGORIAN, 1, 1, 1, 0, 0}, DayUnit, 1, {CAL_GREGORIAN, 1, 1, 1, 1, 1}, ERROR_SUCCESS},
        {{CAL_GREGORIAN, 1, 1601, 1, 0, 0}, DayUnit, 0, {CAL_GREGORIAN, 1, 1600, 12, 31, 0}, ERROR_SUCCESS},
        {{CAL_TAIWAN, 1, 1, 1, 0, 0}, DayUnit, 0, {CAL_TAIWAN, 1, 1, 1, 0, 0}, ERROR_NOT_OWNER},
        {{CAL_TAIWAN, 1, 1, 1, 0, 0}, WeekUnit, 1, {CAL_TAIWAN, 1, 1, 1, 7, 0}, ERROR_SUCCESS},
        {{CAL_JAPAN, 5, 1, 5, 0, 2}, DayUnit, 0, {CAL_JAPAN, 4, 31, 4, 30, 2}, ERROR_SUCCESS},
        {{CAL_JAPAN, 4, 31, 5, 0, 2}, DayUnit, 1, {CAL_JAPAN, 5, 1, 5, 1, 3}, ERROR_SUCCESS},
        {{CAL_JAPAN, 1, 1, 9, 0, 7}, DayUnit, 1, {CAL_JAPAN, 1, 1, 9, 0, 7}, ERROR_NOT_OWNER},
        {{CAL_GREGORIAN, 1, 2024, 3, 0, 5}, DayUnit, 1, {CAL_GREGORIAN, 1, 2024, 3, 0, 5}, ERROR_INVALID_PARAMETER},
        {{CAL_THAI, 1, 2567, 3, 0, 5}, WeekUnit, 1, {CAL_THAI, 1, 2567, 3, 0, 5}, ERROR_NOT_OWNER},
        {{CAL_HIJRI, 1, 1445, 9, 0, 4}, DayUnit, 1, {CAL_HIJRI, 1, 1445, 9, 0, 4}, ERROR_INVALID_PARAMETER},
    };
    CALDATETIME Date;
    DWORD Error;
    BOOL Ret;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Date = Cases[i].Input;
        SetLastError(0xdeadbeef);
        Ret = pAdjustCalendarDate(&Date, Cases[i].Unit, Cases[i].Amount);
        Error = GetLastError();
        ok(Ret == (Cases[i].Error == ERROR_SUCCESS) && Error == Cases[i].Error &&
           !memcmp(&Date, &Cases[i].Expected, sizeof(Date)),
           "Case %u returned %d, error %lu, calendar %lu era %u date %u/%u/%u weekday %u\n",
           i, Ret, Error, Date.CalId, Date.Era, Date.Year, Date.Month, Date.Day, Date.DayOfWeek);
    }
}

static void TestCalendarAdjustZeroDayMonth(void)
{
    static const struct
    {
        CALDATETIME Input;
        CALDATETIME_DATEUNIT Unit;
        INT Amount;
        CALDATETIME Expected;
        DWORD Error;
    } Cases[] =
    {
        {{CAL_GREGORIAN, 1, 1, 1, 0, 0, 17, 25, 33, 1234567}, YearUnit, 0,
         {CAL_GREGORIAN, 1, 1, 1, 0, 0, 17, 25, 33, 1234567}, ERROR_SUCCESS},
        {{CAL_GREGORIAN, 1, 1, 1, 0, 0, 17, 25, 33, 1234567}, MonthUnit, 1,
         {CAL_GREGORIAN, 1, 1, 2, 0, 3, 17, 25, 33, 1234567}, ERROR_SUCCESS},
        {{CAL_GREGORIAN, 1, 2024, 3, 0, 4, 17, 25, 33, 1234567}, MonthUnit, 1,
         {CAL_GREGORIAN, 1, 2024, 4, 0, 0, 17, 25, 33, 1234567}, ERROR_SUCCESS},
        {{CAL_GREGORIAN, 1, 2024, 3, 0, 4, 17, 25, 33, 1234567}, MonthUnit, -1,
         {CAL_GREGORIAN, 1, 2024, 2, 0, 3, 17, 25, 33, 1234567}, ERROR_SUCCESS},
        {{CAL_GREGORIAN, 1, 2024, 3, 0, 4, 17, 25, 33, 1234567}, YearUnit, 1,
         {CAL_GREGORIAN, 1, 2025, 3, 0, 5, 17, 25, 33, 1234567}, ERROR_SUCCESS},
        {{CAL_TAIWAN, 1, 1, 1, 0, 0, 17, 25, 33, 1234567}, MonthUnit, 0,
         {CAL_TAIWAN, 1, 1, 1, 0, 0, 17, 25, 33, 1234567}, ERROR_NOT_OWNER},
        {{CAL_TAIWAN, 1, 1, 1, 0, 0, 17, 25, 33, 1234567}, MonthUnit, 1,
         {CAL_TAIWAN, 1, 1, 2, 0, 3, 17, 25, 33, 1234567}, ERROR_SUCCESS},
        {{CAL_JAPAN, 4, 1, 1, 0, 6, 17, 25, 33, 1234567}, YearUnit, 0,
         {CAL_JAPAN, 3, 64, 1, 0, 6, 17, 25, 33, 1234567}, ERROR_SUCCESS},
        {{CAL_JAPAN, 4, 31, 5, 0, 2, 17, 25, 33, 1234567}, MonthUnit, 1,
         {CAL_JAPAN, 5, 1, 6, 0, 5, 17, 25, 33, 1234567}, ERROR_SUCCESS},
        {{CAL_JAPAN, 5, 1, 5, 0, 2, 17, 25, 33, 1234567}, MonthUnit, 0,
         {CAL_JAPAN, 4, 31, 5, 0, 2, 17, 25, 33, 1234567}, ERROR_SUCCESS},
        {{CAL_JAPAN, 5, 1, 6, 0, 5, 17, 25, 33, 1234567}, MonthUnit, -1,
         {CAL_JAPAN, 4, 31, 5, 0, 2, 17, 25, 33, 1234567}, ERROR_SUCCESS},
        {{CAL_THAI, 1, 2567, 3, 0, 5, 17, 25, 33, 1234567}, YearUnit, 1,
         {CAL_THAI, 1, 2567, 3, 0, 5, 17, 25, 33, 1234567}, ERROR_NOT_OWNER},
        {{CAL_HIJRI, 1, 1445, 9, 0, 7, 17, 25, 33, 1234567}, YearUnit, 1,
         {CAL_HIJRI, 1, 1445, 9, 0, 7, 17, 25, 33, 1234567}, ERROR_INVALID_PARAMETER},
        {{CAL_JAPAN, 1, 1, 10, 0, 3, 17, 25, 33, 1234567}, MonthUnit, -1,
         {CAL_JAPAN, 1, 1, 9, 0, 1, 17, 25, 33, 1234567}, ERROR_NOT_OWNER},
    };
    CALDATETIME Date;
    DWORD Error;
    BOOL Ret;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Date = Cases[i].Input;
        SetLastError(0xdeadbeef);
        Ret = pAdjustCalendarDate(&Date, Cases[i].Unit, Cases[i].Amount);
        Error = GetLastError();
        ok(Ret == (Cases[i].Error == ERROR_SUCCESS) && Error == Cases[i].Error &&
           !memcmp(&Date, &Cases[i].Expected, sizeof(Date)),
           "Case %u returned %d, error %lu, calendar %lu era %u date %u/%u/%u weekday %u\n",
           i, Ret, Error, Date.CalId, Date.Era, Date.Year, Date.Month, Date.Day, Date.DayOfWeek);
    }
}

static void TestCalendarAdjustZeroDayUnit(void)
{
    static const struct
    {
        CALDATETIME Input;
        CALDATETIME_DATEUNIT Unit;
        INT Amount;
        DWORD Error;
    } Cases[] =
    {
        {{CAL_GREGORIAN, 1, 1, 1, 0, 0}, EraUnit, 0, ERROR_SUCCESS},
        {{CAL_GREGORIAN, 1, 2024, 3, 0, 4}, HourUnit, 1, ERROR_SUCCESS},
        {{CAL_TAIWAN, 1, 1, 1, 0, 0}, (CALDATETIME_DATEUNIT)99, 0, ERROR_SUCCESS},
        {{CAL_JAPAN, 1, 1, 9, 0, 7}, EraUnit, 1, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 5, 1, 5, 0, 2}, HourUnit, 1, ERROR_SUCCESS},
        {{CAL_THAI, 1, 2567, 3, 0, 5}, EraUnit, 1, ERROR_NOT_OWNER},
        {{CAL_GREGORIAN, 1, 2024, 3, 0, 5}, HourUnit, 1, ERROR_INVALID_PARAMETER},
        {{CAL_HIJRI, 1, 1445, 9, 0, 7}, EraUnit, 0, ERROR_INVALID_PARAMETER},
        {{CAL_PERSIAN, 1, 1403, 1, 0, 7}, HourUnit, 0, ERROR_INVALID_PARAMETER},
    };
    CALDATETIME Date;
    DWORD Error;
    BOOL Ret;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Date = Cases[i].Input;
        SetLastError(0xdeadbeef);
        Ret = pAdjustCalendarDate(&Date, Cases[i].Unit, Cases[i].Amount);
        Error = GetLastError();
        ok(!Ret && Error == Cases[i].Error && !memcmp(&Date, &Cases[i].Input, sizeof(Date)),
           "Case %u returned %d, error %lu, expected %lu\n",
           i, Ret, Error, Cases[i].Error);
    }
}

static void TestPersianWeekdayTimeFields(void)
{
    static const struct
    {
        CALDATETIME Input;
        DWORD Error;
    } Cases[] =
    {
        {{CAL_PERSIAN, 1, 1403, 1, 20, 0, 24}, 0xdeadbeef},
        {{CAL_PERSIAN, 1, 1403, 1, 20, 0, 12, 60}, 0xdeadbeef},
        {{CAL_PERSIAN, 1, 1403, 1, 20, 0, 12, 0, 60}, 0xdeadbeef},
        {{CAL_PERSIAN, 1, 1403, 1, 20, 0, 12, 0, 1, 10000000}, 0xdeadbeef},
        {{CAL_PERSIAN, 1, 1403, 1, 20, 0, 25, 2, 3, 9999}, 0xdeadbeef},
        {{CAL_PERSIAN, 1, 1403, 1, 20, 0, 24, 61, 60, 10000000}, 0xdeadbeef},
        {{CAL_PERSIAN, 1, 1403, 1, 20, 0, 23, 59, 59, 9999999}, 0xdeadbeef},
        {{CAL_PERSIAN, 1, 1403, 1, 0, 0, 24}, ERROR_INVALID_PARAMETER},
        {{CAL_GREGORIAN, 1, 2024, 4, 8, 0, 24}, ERROR_INVALID_PARAMETER},
    };
    CALDATETIME Date, Expected;
    DWORD Error;
    BOOL Ret;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Date = Expected = Cases[i].Input;
        if (Cases[i].Error == 0xdeadbeef)
            Expected.DayOfWeek = 1;
        SetLastError(0xdeadbeef);
        Ret = pUpdateCalendarDayOfWeek(&Date);
        Error = GetLastError();
        ok(Ret == (Cases[i].Error == 0xdeadbeef) && Error == Cases[i].Error &&
           !memcmp(&Date, &Expected, sizeof(Date)),
           "Case %u returned %d, error %lu, weekday %u\n", i, Ret, Error, Date.DayOfWeek);
    }
}

static void TestHijriAdjustmentLastError(void)
{
    static const struct
    {
        CALDATETIME Input;
        CALDATETIME_DATEUNIT Unit;
        INT Amount;
        CALDATETIME Expected;
        DWORD Error;
    } Cases[] =
    {
        {{CAL_HIJRI, 1, 1, 1, 1, 4, 17, 25, 33, 1234567}, YearUnit, 1,
         {CAL_HIJRI, 1, 2, 1, 1, 1, 17, 25, 33, 1234567}, 0xdeadbeef},
        {{CAL_HIJRI, 1, 1, 1, 1, 4, 17, 25, 33, 1234567}, MonthUnit, 1,
         {CAL_HIJRI, 1, 1, 2, 1, 6, 17, 25, 33, 1234567}, 0xdeadbeef},
        {{CAL_HIJRI, 1, 1, 11, 1, 5, 17, 25, 33, 1234567}, MonthUnit, 1,
         {CAL_HIJRI, 1, 1, 12, 1, 0, 17, 25, 33, 1234567}, 0xdeadbeef},
        {{CAL_HIJRI, 1, 1444, 1, 1, 5, 17, 25, 33, 1234567}, MonthUnit, -1,
         {CAL_HIJRI, 1, 1443, 12, 1, 4, 17, 25, 33, 1234567}, 0xdeadbeef},
        {{CAL_HIJRI, 1, 1444, 11, 1, 6, 17, 25, 33, 1234567}, YearUnit, 1,
         {CAL_HIJRI, 1, 1445, 11, 1, 3, 17, 25, 33, 1234567}, 0xdeadbeef},
        {{CAL_HIJRI, 1, 1445, 11, 1, 3, 17, 25, 33, 1234567}, MonthUnit, 13,
         {CAL_HIJRI, 1, 1446, 12, 1, 3, 17, 25, 33, 1234567}, 0xdeadbeef},
        {{CAL_HIJRI, 1, 1, 4, 1, 2, 17, 25, 33, 1234567}, MonthUnit, 0,
         {CAL_HIJRI, 1, 1, 4, 1, 2, 17, 25, 33, 1234567}, 0xdeadbeef},
        {{CAL_HIJRI, 1, 1445, 9, 1, 0, 17, 25, 33, 1234567}, YearUnit, 0,
         {CAL_HIJRI, 1, 1445, 9, 1, 0, 17, 25, 33, 1234567}, 0xdeadbeef},
        {{CAL_HIJRI, 1, 1, 12, 1, 0, 17, 25, 33, 1234567}, MonthUnit, 1,
         {CAL_HIJRI, 1, 2, 1, 1, 1, 17, 25, 33, 1234567}, ERROR_SUCCESS},
        {{CAL_HIJRI, 1, 1444, 12, 1, 1, 17, 25, 33, 1234567}, YearUnit, 1,
         {CAL_HIJRI, 1, 1445, 12, 1, 5, 17, 25, 33, 1234567}, ERROR_SUCCESS},
        {{CAL_HIJRI, 1, 1, 1, 1, 4, 17, 25, 33, 1234567}, WeekUnit, 1,
         {CAL_HIJRI, 1, 1, 1, 8, 4, 17, 25, 33, 1234567}, ERROR_SUCCESS},
        {{CAL_HIJRI, 1, 1, 1, 1, 4, 17, 25, 33, 1234567}, DayUnit, 1,
         {CAL_HIJRI, 1, 1, 1, 2, 5, 17, 25, 33, 1234567}, ERROR_SUCCESS},
    };
    CALDATETIME Date;
    DWORD Error;
    BOOL Ret;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Date = Cases[i].Input;
        SetLastError(0xdeadbeef);
        Ret = pAdjustCalendarDate(&Date, Cases[i].Unit, Cases[i].Amount);
        Error = GetLastError();
        ok(Ret && Error == Cases[i].Error &&
           !memcmp(&Date, &Cases[i].Expected, sizeof(Date)),
           "Case %u returned %d, error %lu, calendar %lu era %u date %u/%u/%u weekday %u\n",
           i, Ret, Error, Date.CalId, Date.Era, Date.Year, Date.Month, Date.Day, Date.DayOfWeek);
    }
}

static void TestJapaneseAdjustmentLowerResult(void)
{
    static const struct
    {
        CALDATETIME Input;
        CALDATETIME_DATEUNIT Unit;
        INT Amount;
        CALDATETIME Expected;
        DWORD Error;
    } Cases[] =
    {
        {{CAL_JAPAN, 1, 1, 9, 8, 2, 17, 25, 33, 1234567}, DayUnit, -1,
         {CAL_JAPAN, 1, 1, 9, 7, 1, 17, 25, 33, 1234567}, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 1, 1, 9, 8, 2, 17, 25, 33, 1234567}, WeekUnit, -1,
         {CAL_JAPAN, 1, 1, 9, 1, 2, 17, 25, 33, 1234567}, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 1, 1, 9, 8, 2, 17, 25, 33, 1234567}, MonthUnit, -1,
         {CAL_JAPAN, 1, 1, 8, 8, 6, 17, 25, 33, 1234567}, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 1, 1, 9, 30, 3, 17, 25, 33, 1234567}, MonthUnit, -7,
         {CAL_JAPAN, 1, 1, 2, 29, 6, 17, 25, 33, 1234567}, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 1, 2, 1, 1, 5, 17, 25, 33, 1234567}, DayUnit, -366,
         {CAL_JAPAN, 1, 1, 1, 1, 3, 17, 25, 33, 1234567}, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 1, 2, 9, 1, 3, 17, 25, 33, 1234567}, YearUnit, -1,
         {CAL_JAPAN, 1, 1, 9, 1, 2, 17, 25, 33, 1234567}, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 1, 2, 9, 9, 4, 17, 25, 33, 1234567}, MonthUnit, -13,
         {CAL_JAPAN, 1, 1, 8, 9, 0, 17, 25, 33, 1234567}, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 1, 1, 9, 8, 2, 17, 25, 33, 1234567}, YearUnit, -1,
         {CAL_JAPAN, 1, 1, 9, 8, 2, 17, 25, 33, 1234567}, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 1, 1, 9, 7, 7, 17, 25, 33, 1234567}, DayUnit, 1,
         {CAL_JAPAN, 1, 1, 9, 7, 7, 17, 25, 33, 1234567}, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 1, 1, 9, 8, 2, 17, 25, 33, 1234567}, DayUnit, 0,
         {CAL_JAPAN, 1, 1, 9, 8, 2, 17, 25, 33, 1234567}, ERROR_SUCCESS},
    };
    CALDATETIME Date;
    DWORD Error;
    BOOL Ret;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Date = Cases[i].Input;
        SetLastError(0xdeadbeef);
        Ret = pAdjustCalendarDate(&Date, Cases[i].Unit, Cases[i].Amount);
        Error = GetLastError();
        ok(Ret == (Cases[i].Error == ERROR_SUCCESS) && Error == Cases[i].Error &&
           !memcmp(&Date, &Cases[i].Expected, sizeof(Date)),
           "Case %u returned %d, error %lu, calendar %lu era %u date %u/%u/%u weekday %u\n",
           i, Ret, Error, Date.CalId, Date.Era, Date.Year, Date.Month, Date.Day, Date.DayOfWeek);
    }
}

static void TestHijriUnsupportedAdjustmentMonth(void)
{
    static const struct
    {
        CALDATETIME Input;
        CALDATETIME_DATEUNIT Unit;
        INT Amount;
        DWORD Error;
    } Cases[] =
    {
        {{CAL_HIJRI, 1, 1, 12, 1, 0}, EraUnit, 0, ERROR_SUCCESS},
        {{CAL_HIJRI, 1, 1, 12, 1, 0}, HourUnit, 1, ERROR_SUCCESS},
        {{CAL_HIJRI, 1, 1444, 12, 1, 1}, (CALDATETIME_DATEUNIT)99, 13, ERROR_SUCCESS},
        {{CAL_HIJRI, 1, 1444, 12, 1, 1}, EraUnit, -1, ERROR_SUCCESS},
        {{CAL_HIJRI, 1, 1445, 12, 1, 5}, HourUnit, -13, ERROR_SUCCESS},
        {{CAL_HIJRI, 1, 1445, 12, 1, 5}, (CALDATETIME_DATEUNIT)99, 0, ERROR_SUCCESS},
        {{CAL_HIJRI, 1, 1, 11, 1, 5}, EraUnit, 0, 0xdeadbeef},
        {{CAL_HIJRI, 1, 1445, 11, 1, 3}, HourUnit, 1, 0xdeadbeef},
        {{CAL_PERSIAN, 1, 1403, 12, 1, 3}, EraUnit, 1, 0xdeadbeef},
        {{CAL_GREGORIAN, 1, 2024, 12, 1, 0}, HourUnit, 1, ERROR_SUCCESS},
    };
    CALDATETIME Date;
    DWORD Error;
    BOOL Ret;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Date = Cases[i].Input;
        SetLastError(0xdeadbeef);
        Ret = pAdjustCalendarDate(&Date, Cases[i].Unit, Cases[i].Amount);
        Error = GetLastError();
        ok(!Ret && Error == Cases[i].Error && !memcmp(&Date, &Cases[i].Input, sizeof(Date)),
           "Case %u returned %d, error %lu, expected %lu\n",
           i, Ret, Error, Cases[i].Error);
    }
}

static void TestHijriWeekdayLastError(void)
{
    static const struct
    {
        CALDATETIME Input;
        UINT Weekday;
        DWORD Error;
    } Cases[] =
    {
        {{CAL_HIJRI, 1, 1444, 12, 1, 7}, 1, ERROR_SUCCESS},
        {{CAL_HIJRI, 1, 1444, 12, 29, 7}, 1, ERROR_SUCCESS},
        {{CAL_HIJRI, 1, 1445, 12, 30, 7}, 6, ERROR_SUCCESS},
        {{CAL_HIJRI, 1, 1, 12, 29, 7}, 0, ERROR_SUCCESS},
        {{CAL_HIJRI, 1, 1445, 11, 1, 7}, 3, 0xdeadbeef},
        {{CAL_HIJRI, 1, 1, 12, 30, 7}, 7, ERROR_INVALID_PARAMETER},
        {{CAL_PERSIAN, 1, 1403, 12, 1, 7}, 3, 0xdeadbeef},
        {{CAL_GREGORIAN, 1, 2024, 12, 1, 7}, 0, ERROR_SUCCESS},
    };
    CALDATETIME Date;
    DWORD Error;
    BOOL Ret;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Date = Cases[i].Input;
        SetLastError(0xdeadbeef);
        Ret = pUpdateCalendarDayOfWeek(&Date);
        Error = GetLastError();
        ok(Ret == (Cases[i].Error != ERROR_INVALID_PARAMETER) && Error == Cases[i].Error &&
           Date.DayOfWeek == Cases[i].Weekday,
           "Case %u returned %d, error %lu, weekday %u\n", i, Ret, Error, Date.DayOfWeek);
    }
}

static void TestHijriFormatLastError(void)
{
    static const struct
    {
        CALDATETIME Date;
        LPCWSTR Locale, Picture, Expected;
        DWORD Error;
    } Cases[] =
    {
        {{CAL_HIJRI, 1, 1444, 12, 1, 1}, L"ar-SA", L"yyyy/MM/dd", L"1444/12/01", ERROR_SUCCESS},
        {{CAL_HIJRI, 1, 1444, 12, 29, 1}, L"ar-SA", NULL, L"29/12/44", ERROR_SUCCESS},
        {{CAL_HIJRI, 1, 1445, 12, 30, 6}, L"ar-SA", L"yyyy/MM/dd", L"1445/12/30", ERROR_SUCCESS},
        {{CAL_HIJRI, 1, 1, 12, 29, 0}, L"ar-SA", L"yyyy/MM/dd", L"01/12/29", ERROR_SUCCESS},
        {{CAL_HIJRI, 1, 1445, 12, 15, 5}, L"ar-SA", NULL, L"15/12/45", ERROR_SUCCESS},
        {{CAL_HIJRI, 1, 1445, 11, 1, 3}, L"ar-SA", L"yyyy/MM/dd", L"1445/11/01", 0xdeadbeef},
        {{CAL_HIJRI, 1, 1, 12, 30, 7}, L"ar-SA", L"yyyy/MM/dd", NULL, ERROR_INVALID_PARAMETER},
        {{CAL_PERSIAN, 1, 1403, 12, 1, 3}, L"fa-IR", L"yyyy/MM/dd", L"1403/12/01", 0xdeadbeef},
    };
    CALDATETIME Date;
    WCHAR Text[96];
    DWORD Error;
    int Ret;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Date = Cases[i].Date;
        Text[0] = L'X';
        SetLastError(0xdeadbeef);
        Ret = pGetCalendarDateFormatEx(Cases[i].Locale, 0, &Date, Cases[i].Picture,
                                      Text, ARRAYSIZE(Text));
        Error = GetLastError();
        ok(Ret == (Cases[i].Expected != NULL) && Error == Cases[i].Error &&
           (Ret ? !wcscmp(Text, Cases[i].Expected) : Text[0] == L'X'),
           "Case %u returned %d, error %lu, expected %lu\n", i, Ret, Error, Cases[i].Error);
    }
}

static void TestCalendarCustomPictureDirection(void)
{
    static const struct
    {
        CALDATETIME Date;
        LPCWSTR Locale;
        DWORD Flags;
        LPCWSTR Expected;
        DWORD Error;
    } Cases[] =
    {
        {{CAL_GREGORIAN, 1, 2024, 4, 0, 0}, L"en-US", DATE_LTRREADING,
         L"\u200eSun \u200e0 \u200eApr \u200e24 \u200eA.D.", ERROR_SUCCESS},
        {{CAL_GREGORIAN, 1, 2024, 4, 0, 0}, L"en-US", DATE_RTLREADING,
         L"\u200fSun \u200f0 \u200fApr \u200f24 \u200fA.D.", ERROR_SUCCESS},
        {{CAL_GREGORIAN, 1, 2024, 4, 8, 1}, L"en-US", DATE_LTRREADING,
         L"\u200eMon \u200e8 \u200eApr \u200e24 \u200eA.D.", ERROR_SUCCESS},
        {{CAL_GREGORIAN, 1, 2024, 4, 8, 1}, L"en-US", DATE_RTLREADING,
         L"\u200fMon \u200f8 \u200fApr \u200f24 \u200fA.D.", ERROR_SUCCESS},
        {{CAL_JAPAN, 5, 6, 4, 0, 0}, L"ja-JP", DATE_LTRREADING,
         L"\u200e\u65e5 \u200e0 \u200e4 \u200e6 \u200e\u4ee4\u548c", ERROR_SUCCESS},
        {{CAL_HEBREW, 1, 5784, 7, 29, 1}, L"he-IL", DATE_RTLREADING,
         L"\u200f\u05d1 \u200f\u05db\"\u05d8 \u200f\u05d0\u05d3\u05e8 \u05d1 \u200f\u05ea\u05e9\u05e4\"\u05d3 \u200fC.E.", ERROR_SUCCESS},
        {{CAL_PERSIAN, 1, 1403, 1, 20, 1}, L"fa-IR", DATE_LTRREADING,
         L"\u200e\u062f\u0648\u0634\u0646\u0628\u0647 \u200e20 \u200e\u0641\u0631\u0648\u0631\u062f\u06cc\u0646 \u200e3 \u200e\u0647.\u0634", 0xdeadbeef},
        {{CAL_HIJRI, 1, 1445, 9, 30, 1}, L"ar-SA", DATE_RTLREADING,
         L"\u200f\u0627\u0644\u0625\u062b\u0646\u064a\u0646 \u200f30 \u200f\u0631\u0645\u0636\u0627\u0646 \u200f45 \u200f\u0628\u0639\u062f \u0627\u0644\u0647\u062c\u0631\u0629", 0xdeadbeef},
        {{CAL_GREGORIAN, 1, 2024, 4, 0, 1}, L"en-US", DATE_LTRREADING, NULL, ERROR_INVALID_PARAMETER},
        {{CAL_GREGORIAN, 1, 2024, 4, 8, 1}, L"en-US", DATE_LTRREADING | DATE_RTLREADING,
         NULL, ERROR_INVALID_FLAGS},
    };
    static const WCHAR Picture[] = L"ddd d MMM y g";
    CALDATETIME Date;
    WCHAR Text[96] = {0};
    DWORD Error;
    int Ret;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Date = Cases[i].Date;
        Text[0] = L'X';
        SetLastError(0xdeadbeef);
        Ret = pGetCalendarDateFormatEx(Cases[i].Locale, Cases[i].Flags, &Date, Picture, Text, ARRAYSIZE(Text));
        Error = GetLastError();
        ok(Ret == (Cases[i].Expected != NULL) && Error == Cases[i].Error &&
           (Ret ? Cases[i].Expected && !wcscmp(Text, Cases[i].Expected) : Text[0] == L'X'),
           "Case %u returned %d, error %lu, text %s\n", i, Ret, Error, wine_dbgstr_w(Text));
    }
}

static void TestJapaneseZeroDayAdjustmentLowerResult(void)
{
    static const struct
    {
        CALDATETIME Input;
        CALDATETIME_DATEUNIT Unit;
        INT Amount;
        CALDATETIME Expected;
        DWORD Error;
    } Cases[] =
    {
        {{CAL_JAPAN, 1, 1, 10, 0, 3, 17, 25, 33, 1234567}, WeekUnit, -13,
         {CAL_JAPAN, 1, 1, 7, 1, 3, 17, 25, 33, 1234567}, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 1, 1, 10, 0, 3, 17, 25, 33, 1234567}, DayUnit, -26,
         {CAL_JAPAN, 1, 1, 9, 4, 5, 17, 25, 33, 1234567}, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 1, 2, 1, 0, 4, 17, 25, 33, 1234567}, WeekUnit, -26,
         {CAL_JAPAN, 1, 1, 7, 2, 4, 17, 25, 33, 1234567}, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 1, 2, 2, 0, 0, 17, 25, 33, 1234567}, WeekUnit, -26,
         {CAL_JAPAN, 1, 1, 8, 2, 0, 17, 25, 33, 1234567}, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 1, 1, 12, 0, 1, 17, 25, 33, 1234567}, WeekUnit, -13,
         {CAL_JAPAN, 1, 1, 8, 31, 1, 17, 25, 33, 1234567}, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 1, 1, 9, 0, 7, 17, 25, 33, 1234567}, WeekUnit, -26,
         {CAL_JAPAN, 1, 1, 9, 0, 7, 17, 25, 33, 1234567}, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 1, 1, 10, 0, 4, 17, 25, 33, 1234567}, WeekUnit, -13,
         {CAL_JAPAN, 1, 1, 10, 0, 4, 17, 25, 33, 1234567}, ERROR_NOT_OWNER},
        {{CAL_JAPAN, 1, 1, 10, 0, 3, 17, 25, 33, 1234567}, DayUnit, 0,
         {CAL_JAPAN, 1, 1, 9, 30, 3, 17, 25, 33, 1234567}, ERROR_SUCCESS},
        {{CAL_JAPAN, 1, 1, 10, 0, 3, 17, 25, 33, 1234567}, MonthUnit, -1,
         {CAL_JAPAN, 1, 1, 9, 0, 1, 17, 25, 33, 1234567}, ERROR_NOT_OWNER},
    };
    CALDATETIME Date;
    DWORD Error;
    BOOL Ret;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Date = Cases[i].Input;
        SetLastError(0xdeadbeef);
        Ret = pAdjustCalendarDate(&Date, Cases[i].Unit, Cases[i].Amount);
        Error = GetLastError();
        ok(Ret == (Cases[i].Error == ERROR_SUCCESS) && Error == Cases[i].Error &&
           !memcmp(&Date, &Cases[i].Expected, sizeof(Date)),
           "Case %u returned %d, error %lu, era %u date %u/%u/%u weekday %u\n",
           i, Ret, Error, Date.Era, Date.Year, Date.Month, Date.Day, Date.DayOfWeek);
    }
}

static void TestCalendarConversionRejectionOutput(void)
{
    static const struct
    {
        CALID Calendar;
        SYSTEMTIME Input;
        DWORD Error;
        BOOL RecordDate;
    } Cases[] =
    {
        {CAL_GREGORIAN, {1601, 1, 2, 1, 4, 20, 9, 44}, ERROR_INVALID_PARAMETER, FALSE},
        {CAL_GREGORIAN_ARABIC, {1601, 1, 2, 1, 4, 20, 9, 44}, ERROR_INVALID_PARAMETER, FALSE},
        {CAL_THAI, {2000, 2, 3, 29, 4, 20, 9, 44}, ERROR_INVALID_PARAMETER, FALSE},
        {CAL_JAPAN, {2000, 2, 3, 29, 4, 20, 9, 44}, ERROR_INVALID_PARAMETER, FALSE},
        {CAL_JAPAN, {1867, 12, 2, 31, 4, 20, 9, 44}, ERROR_NOT_OWNER, TRUE},
        {CAL_JAPAN, {1867, 12, 3, 31, 4, 20, 9, 44}, ERROR_INVALID_PARAMETER, FALSE},
        {CAL_TAIWAN, {1911, 12, 0, 31, 4, 20, 9, 44}, ERROR_NOT_OWNER, TRUE},
        {CAL_TAIWAN, {1900, 4, 1, 30, 4, 20, 9, 44}, ERROR_NOT_OWNER, TRUE},
        {CAL_HEBREW, {2239, 9, 1, 30, 4, 20, 9, 44}, ERROR_NOT_OWNER, FALSE},
        {CAL_UMALQURA, {2077, 11, 3, 17, 4, 20, 9, 44}, ERROR_NOT_OWNER, FALSE},
        {CAL_KOREA, {9999, 12, 6, 31, 4, 20, 9, 44}, ERROR_INVALID_PARAMETER, FALSE},
    };
    CALDATETIME Result, Expected;
    DWORD Error;
    BOOL Ret;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        const SYSTEMTIME *Input = &Cases[i].Input;

        memset(&Result, 0xcc, sizeof(Result));
        Expected = Result;
        Expected.CalId = Cases[i].Calendar;
        if (Cases[i].RecordDate)
        {
            Expected.Era = 1;
            Expected.Year = Input->wYear;
            Expected.Month = Input->wMonth;
            Expected.Day = Input->wDay;
            Expected.DayOfWeek = Input->wDayOfWeek;
            Expected.Hour = Input->wHour;
            Expected.Minute = Input->wMinute;
            Expected.Second = Input->wSecond;
            Expected.Tick = Input->wMilliseconds * 10000;
        }

        SetLastError(0xdeadbeef);
        Ret = pConvertSystemTimeToCalDateTime(Input, Cases[i].Calendar, &Result);
        Error = GetLastError();
        ok(!Ret && Error == Cases[i].Error && !memcmp(&Result, &Expected, sizeof(Result)),
           "Case %u returned %d, error %lu, calendar %lu era %u date %u/%u/%u weekday %u\n",
           i, Ret, Error, Result.CalId, Result.Era, Result.Year, Result.Month, Result.Day, Result.DayOfWeek);
    }
}

static void TestCalendarExplicitDirectionMarks(void)
{
    static const WCHAR Picture[] = L"\x200f" L"dddd\x200e" L" MMMM 'x\x200f' y";
    static const struct
    {
        LPCWSTR Locale;
        CALDATETIME Date;
        DWORD Flags;
        LPCWSTR Format;
        LPCWSTR Expected;
    } Cases[] =
    {
        {L"en-US", {CAL_GREGORIAN_US, 1, 2024, 4, 8, 1}, DATE_LTRREADING, Picture,
         L"\x200f\x200eMonday\x200e \x200e" L"April \x200ex\x200f \x200e" L"24"},
        {L"en-US", {CAL_GREGORIAN_US, 1, 2024, 4, 8, 1}, DATE_RTLREADING, Picture,
         L"\x200f\x200fMonday\x200e \x200f" L"April \x200fx\x200f \x200f" L"24"},
        {L"ja-JP", {CAL_JAPAN, 5, 1, 5, 1, 3}, DATE_LTRREADING, Picture,
         L"\x200f\x200e\x6c34\x66dc\x65e5\x200e \x200e" L"5\x6708 \x200ex\x200f \x200e" L"1"},
        {L"th-TH", {CAL_THAI, 1, 2567, 4, 8, 1}, DATE_RTLREADING, Picture,
         L"\x200f\x200f\x0e08\x0e31\x0e19\x0e17\x0e23\x0e4c\x200e "
         L"\x200f\x0e40\x0e21\x0e29\x0e32\x0e22\x0e19 \x200fx\x200f \x200f" L"67"},
        {L"he-IL", {CAL_HEBREW, 1, 5784, 7, 29, 1}, DATE_LTRREADING, Picture,
         L"\x200f\x200e\x05d9\x05d5\x05dd\x00a0\x05e9\x05e0\x05d9\x200e "
         L"\x200e\x05d0\x05d3\x05e8 \x05d1 \x200ex\x200f \x200e\x05ea\x05e9\x05e4\"\x05d3"},
        {L"en-US", {CAL_GREGORIAN, 1, 2024, 4, 8, 1}, DATE_LTRREADING, Picture,
         L"\x200f\x200eMonday\x200e \x200e" L"April \x200ex\x200f \x200e" L"24"},
        {L"ja-JP", {CAL_JAPAN, 5, 1, 5, 1, 3}, 0, L"'d' dd", L"d 01"},
        {L"en-US", {CAL_GREGORIAN_US, 1, 2024, 4, 8, 1}, DATE_RTLREADING, L"dd '' MM",
         L"\x200f" L"08 \x200f \x200f" L"04"},
    };
    CALDATETIME Date;
    WCHAR Buffer[96];
    BOOL Ret;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Date = Cases[i].Date;
        Buffer[0] = 0;
        Ret = pGetCalendarDateFormatEx(Cases[i].Locale, Cases[i].Flags, &Date,
                                      Cases[i].Format, Buffer, ARRAYSIZE(Buffer));
        ok(Ret && !wcscmp(Buffer, Cases[i].Expected),
           "Case %u returned %d and %s, expected %s.\n",
           i, Ret, wine_dbgstr_w(Buffer), wine_dbgstr_w(Cases[i].Expected));
    }
}

START_TEST(CalendarDateTime)
{
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");

    pAdjustCalendarDate = (PVOID)GetProcAddress(Kernel32, "AdjustCalendarDate");
    pConvertCalDateTimeToSystemTime = (PVOID)GetProcAddress(Kernel32, "ConvertCalDateTimeToSystemTime");
    pConvertSystemTimeToCalDateTime = (PVOID)GetProcAddress(Kernel32, "ConvertSystemTimeToCalDateTime");
    pGetCalendarDateFormatEx = (PVOID)GetProcAddress(Kernel32, "GetCalendarDateFormatEx");
    pGetCalendarSupportedDateRange = (PVOID)GetProcAddress(Kernel32, "GetCalendarSupportedDateRange");
    pIsCalendarLeapYear = (PVOID)GetProcAddress(Kernel32, "IsCalendarLeapYear");
    pUpdateCalendarDayOfWeek = (PVOID)GetProcAddress(Kernel32, "UpdateCalendarDayOfWeek");
    pGetCalendarInfoEx = (PVOID)GetProcAddress(Kernel32, "GetCalendarInfoEx");
    if (!pAdjustCalendarDate || !pConvertCalDateTimeToSystemTime || !pConvertSystemTimeToCalDateTime ||
        !pGetCalendarDateFormatEx || !pGetCalendarSupportedDateRange || !pIsCalendarLeapYear ||
        !pUpdateCalendarDayOfWeek)
    {
        ok(FALSE, "A CALDATETIME function is not exported\n");
        return;
    }

    TestIsCalendarLeapYear();
    TestEarlyCalendarLeapYears();
    TestJapaneseEraLeapYears();
    TestCalendarLeapYearLastError();
    TestCalendarDateSuccessErrors();
    TestCalendarAdjustmentRangeErrors();
    TestEarlyGregorianAdjustments();
    TestEarlyCalendarWeekdays();
    TestEarlyOwnCalendarAdjustments();
    TestCalendarReverseConversionRange();
    TestEarlyHebrewCalendarDates();
    TestExtendedJapaneseEraDates();
    TestCalendarYearRangeStatus();
    TestCalendarSupportedRangeLowerBounds();
    TestCalendarFormatZeroCapacity();
    TestCalendarFormatSuccessResult();
    TestCalendarFormatNullBuffer();
    TestCalendarFormatShortBuffer();
    TestCalendarFormatValidationOrder();
    TestCalendarFormatLocaleValidationOrder();
    TestCalendarFormatAcpFlag();
    TestCalendarFormatEarlyDates();
    TestCalendarFormatYearRangeStatus();
    TestCalendarZeroDayWeekday();
    TestCalendarFormatZeroDay();
    TestCalendarReverseZeroDay();
    TestCalendarAdjustZeroDayWeek();
    TestCalendarAdjustZeroDayMonth();
    TestCalendarAdjustZeroDayUnit();
    TestPersianWeekdayTimeFields();
    TestHijriAdjustmentLastError();
    TestJapaneseAdjustmentLowerResult();
    TestHijriUnsupportedAdjustmentMonth();
    TestHijriWeekdayLastError();
    TestHijriFormatLastError();
    TestCalendarCustomPictureDirection();
    TestJapaneseZeroDayAdjustmentLowerResult();
    TestCalendarConversionRejectionOutput();
    TestCalendarExplicitDirectionMarks();
    TestCalendarAdjustmentUnitErrors();
    TestConvertSystemTimeToCalDateTime();
    TestSystemTimeCalendarWeekday();
    TestConvertCalDateTimeToSystemTime();
    TestUpdateCalendarDayOfWeek();
    TestAdjustCalendarDate();
    TestGetCalendarSupportedDateRange();
    TestGetCalendarDateFormatEx();
    TestCalendarWeekdayValidation();
    TestJapaneseCalendarFirstYearPictures();
    TestJapaneseCalendarFormatStart();
    TestOwnCalendarLeapYears();
    TestOwnCalendarConversions();
    TestOwnCalendarAdjust();
    TestOwnCalendarRanges();
    TestHijriAdjustment();
    TestOtherCalendarFormat();
    TestThaiCalendarWeekdayAbbreviations();
    TestCalendarYearFieldWidth();
    TestCalendarDefaultPictures();
    TestHebrewCalendarNumerals();
}

START_TEST(CalendarDateReadingOrder)
{
    static const struct
    {
        LPCWSTR Locale;
        CALID Calendar;
        UINT Year, Month, Day, Weekday;
    } Cases[] =
    {
        { L"he-IL", CAL_HEBREW, 5784, 8, 15, 2 },
        { L"ar-SA", CAL_HIJRI, 1421, 10, 6, 1 },
        { L"ar-SA", CAL_UMALQURA, 1445, 9, 1, 1 },
        { L"th-TH", CAL_THAI, 2551, 3, 14, 5 },
    };
    static const struct
    {
        DWORD Flag;
        WCHAR Mark;
    } Directions[] =
    {
        { DATE_LTRREADING, 0x200e },
        { DATE_RTLREADING, 0x200f },
    };
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    UINT i, j;

    pGetCalendarDateFormatEx = (PVOID)GetProcAddress(Kernel32, "GetCalendarDateFormatEx");
    if (!pGetCalendarDateFormatEx)
    {
        skip("GetCalendarDateFormatEx is unavailable\n");
        return;
    }

    for (i = 0; i < ARRAY_SIZE(Cases); ++i)
    {
        CALDATETIME Date = MakeCal(Cases[i].Calendar, 1, Cases[i].Year, Cases[i].Month, Cases[i].Day);
        WCHAR Plain[128], Formatted[128];
        WCHAR *Source, *Target;
        int Result;

        Date.DayOfWeek = Cases[i].Weekday;
        Date.Hour = 6;
        Result = pGetCalendarDateFormatEx(Cases[i].Locale, DATE_SHORTDATE, &Date, NULL, Plain, ARRAY_SIZE(Plain));
        ok(Result > 0, "Case %u: short date returned %d, error %lu\n", i, Result, GetLastError());
        if (!Result)
            continue;

        for (Source = Target = Plain; *Source; ++Source)
            if (*Source != 0x200e && *Source != 0x200f)
                *Target++ = *Source;
        *Target = 0;

        for (j = 0; j < ARRAY_SIZE(Directions); ++j)
        {
            UINT Marks = 0;
            int Length;
            DWORD Flags = DATE_SHORTDATE | Directions[j].Flag;

            Result = pGetCalendarDateFormatEx(Cases[i].Locale, Flags, &Date, NULL, Formatted, ARRAY_SIZE(Formatted));
            ok(Result > 0, "Case %u, direction %u: format returned %d, error %lu\n", i, j, Result, GetLastError());
            if (!Result)
                continue;

            Length = lstrlenW(Formatted);
            ok(Formatted[0] == Directions[j].Mark, "Case %u, direction %u: leading character %#x\n",
               i, j, Formatted[0]);
            for (Source = Target = Formatted; *Source; ++Source)
            {
                if (*Source == Directions[j].Mark)
                    ++Marks;
                else
                    *Target++ = *Source;
            }
            *Target = 0;
            ok(Marks == 3, "Case %u, direction %u: found %u reading-order marks\n", i, j, Marks);
            ok(!wcscmp(Plain, Formatted), "Case %u, direction %u: date text changed from %s to %s\n",
               i, j, wine_dbgstr_w(Plain), wine_dbgstr_w(Formatted));

            Formatted[Length] = 0x5a5a;
            SetLastError(0xdeadbeef);
            Result = pGetCalendarDateFormatEx(Cases[i].Locale, Flags, &Date, NULL, Formatted, Length);
            ok(!Result && GetLastError() == ERROR_INSUFFICIENT_BUFFER,
               "Case %u, direction %u: short buffer returned %d, error %lu\n", i, j, Result, GetLastError());
            ok(Formatted[Length] == 0x5a5a, "Case %u, direction %u: short buffer overrun\n", i, j);
        }
    }
}

START_TEST(FatDateTimePrecision)
{
    static const SYSTEMTIME Start = {2000, 2, 0, 29, 12, 34, 0, 0};
    static const struct
    {
        ULONGLONG Offset;
        WORD PackedTime;
    } Cases[] =
    {
        {        0, 0x6440},
        {        1, 0x6441},
        {  9999999, 0x6441},
        { 10000000, 0x6441},
        { 19999999, 0x6441},
        { 20000000, 0x6441},
        { 39999999, 0x6442},
        {590000000, 0x6460},
        {599999999, 0x6460},
        {600000000, 0x6460},
    };
    FILETIME Base;
    BOOL Valid = SystemTimeToFileTime(&Start, &Base);
    ok(Valid, "Could not prepare the beginning of the minute\n");
    if (!Valid)
        return;
    ULARGE_INTEGER Origin;
    Origin.LowPart = Base.dwLowDateTime;
    Origin.HighPart = Base.dwHighDateTime;

    for (UINT i = 0; i < _countof(Cases); ++i)
    {
        ULARGE_INTEGER Offset;
        Offset.QuadPart = Origin.QuadPart + Cases[i].Offset;
        FILETIME Time = {Offset.LowPart, Offset.HighPart};
        WORD Date = 0, PackedTime = 0;
        Valid = FileTimeToDosDateTime(&Time, &Date, &PackedTime);
        ok(Valid, "Case %u: could not pack the FILETIME\n", i);
        if (Valid)
            ok(Date == 0x285d && PackedTime == Cases[i].PackedTime,
               "Case %u: packed %#x:%#x, expected 0x285d:%#x\n", i, Date, PackedTime, Cases[i].PackedTime);
    }

    static const struct
    {
        SYSTEMTIME Time;
        LONGLONG Adjustment;
    } Boundaries[] =
    {
        {{1980, 1, 0, 1, 0, 0, 0, 0}, -1},
        {{2107, 12, 0, 31, 23, 59, 58, 0}, 1},
    };
    for (UINT i = 0; i < _countof(Boundaries); ++i)
    {
        FILETIME Time;
        Valid = SystemTimeToFileTime(&Boundaries[i].Time, &Time);
        ok(Valid, "Cannot encode boundary %u, error %lu\n", i, GetLastError());
        if (!Valid)
            continue;
        LARGE_INTEGER Adjusted;
        Adjusted.HighPart = Time.dwHighDateTime;
        Adjusted.LowPart = Time.dwLowDateTime;
        Adjusted.QuadPart += Boundaries[i].Adjustment;
        Time.dwHighDateTime = Adjusted.HighPart;
        Time.dwLowDateTime = Adjusted.LowPart;
        WORD Date = 0xaaaa, PackedTime = 0xbbbb;
        SetLastError(0xdeadbeef);
        Valid = FileTimeToDosDateTime(&Time, &Date, &PackedTime);
        if (i == 0)
            ok(Valid && Date == 0x21 && PackedTime == 0,
               "Lower edge returned %d, packed %#x:%#x\n", Valid, Date, PackedTime);
        else
            ok(!Valid && GetLastError() == ERROR_INVALID_PARAMETER && Date == 0xaaaa && PackedTime == 0xbbbb,
               "Upper edge returned %d, packed %#x:%#x, error %lu\n", Valid, Date, PackedTime, GetLastError());
    }

}

typedef struct
{
    WCHAR Day[64], Date[64], Time[64];
    WCHAR EnumDay[64], EnumDayEx[64], DateEx[64];
    CHAR DayA[64];
} LOCALE_CALENDAR_FORMATS;

static WCHAR *CalendarContextFormat;
static CALID CalendarContextId;

static BOOL CALLBACK CaptureCalendarFormat(WCHAR *Format)
{
    lstrcpynW(CalendarContextFormat, Format, 64);
    return FALSE;
}

static BOOL CALLBACK CaptureCalendarFormatEx(WCHAR *Format, CALID Id)
{
    CalendarContextId = Id;
    return CaptureCalendarFormat(Format);
}

static BOOL CALLBACK CaptureCalendarDateEx(WCHAR *Format, CALID Id, LPARAM Parameter)
{
    UNREFERENCED_PARAMETER(Id);
    UNREFERENCED_PARAMETER(Parameter);
    return CaptureCalendarFormat(Format);
}

static BOOL CALLBACK CaptureCalendarTimeEx(WCHAR *Format, LPARAM Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    return CaptureCalendarFormat(Format);
}

static void GetCalendarFormatsForLCID(LCID Lcid, LOCALE_CALENDAR_FORMATS *Formats)
{
    INT Length;
    BOOL Result;

    Length = GetCalendarInfoW(Lcid, CAL_GREGORIAN, CAL_SDAYNAME1, Formats->Day,
                              ARRAYSIZE(Formats->Day), NULL);
    ok(Length > 1, "GetCalendarInfoW for %#lx failed with %lu\n", Lcid, GetLastError());

    Length = GetCalendarInfoA(Lcid, CAL_GREGORIAN, CAL_SDAYNAME1, Formats->DayA,
                              ARRAYSIZE(Formats->DayA), NULL);
    ok(Length > 1, "GetCalendarInfoA for %#lx failed with %lu\n", Lcid, GetLastError());

    CalendarContextFormat = Formats->EnumDay;
    Result = EnumCalendarInfoW(CaptureCalendarFormat, Lcid, CAL_GREGORIAN, CAL_SDAYNAME1);
    ok(Result && Formats->EnumDay[0], "EnumCalendarInfoW for %#lx failed with %lu\n",
       Lcid, GetLastError());

    CalendarContextFormat = Formats->EnumDayEx;
    Result = EnumCalendarInfoExW(CaptureCalendarFormatEx, Lcid, CAL_GREGORIAN, CAL_SDAYNAME1);
    ok(Result && Formats->EnumDayEx[0], "EnumCalendarInfoExW for %#lx failed with %lu\n",
       Lcid, GetLastError());

    CalendarContextFormat = Formats->Date;
    Result = EnumDateFormatsW(CaptureCalendarFormat, Lcid, DATE_LONGDATE);
    ok(Result && Formats->Date[0], "EnumDateFormatsW for %#lx failed with %lu\n",
       Lcid, GetLastError());

    CalendarContextFormat = Formats->DateEx;
    Result = EnumDateFormatsExW(CaptureCalendarFormatEx, Lcid, DATE_LONGDATE);
    ok(Result && Formats->DateEx[0], "EnumDateFormatsExW for %#lx failed with %lu\n",
       Lcid, GetLastError());

    CalendarContextFormat = Formats->Time;
    Result = EnumTimeFormatsW(CaptureCalendarFormat, Lcid, 0);
    ok(Result && Formats->Time[0], "EnumTimeFormatsW for %#lx failed with %lu\n",
       Lcid, GetLastError());
}

START_TEST(CustomLocaleCalendarContext)
{
    static const WCHAR Name[] = L"de-BE";
    LOCALE_CALENDAR_FORMATS Before = {0}, User = {0}, Custom = {0}, Named = {0};
    LCID Lcid;
    INT Length;
    BOOL Result;

    GetCalendarFormatsForLCID(LOCALE_CUSTOM_UNSPECIFIED, &Before);
    Lcid = LocaleNameToLCID(Name, 0);
    ok_eq_hex(Lcid, LOCALE_CUSTOM_UNSPECIFIED);

    GetCalendarFormatsForLCID(LOCALE_CUSTOM_UNSPECIFIED, &Custom);
    GetCalendarFormatsForLCID(LOCALE_USER_DEFAULT, &User);

    Length = GetCalendarInfoEx(Name, CAL_GREGORIAN, NULL, CAL_SDAYNAME1, Named.Day,
                               ARRAYSIZE(Named.Day), NULL);
    ok(Length > 1, "GetCalendarInfoEx failed with %lu\n", GetLastError());

    CalendarContextFormat = Named.Date;
    Result = EnumDateFormatsExEx(CaptureCalendarDateEx, Name, DATE_LONGDATE, 0);
    ok(Result && Named.Date[0], "EnumDateFormatsExEx failed with %lu\n", GetLastError());

    CalendarContextFormat = Named.Time;
    Result = EnumTimeFormatsEx(CaptureCalendarTimeEx, Name, 0, 0);
    ok(Result && Named.Time[0], "EnumTimeFormatsEx failed with %lu\n", GetLastError());
    CalendarContextFormat = NULL;

    Length = WideCharToMultiByte(CP_ACP, 0, Named.Day, -1, Named.DayA,
                                 ARRAYSIZE(Named.DayA), NULL, NULL);
    ok(Length > 1, "WideCharToMultiByte failed with %lu\n", GetLastError());

    ok(!lstrcmpW(User.Day, Before.Day) && !lstrcmpA(User.DayA, Before.DayA) &&
       !lstrcmpW(User.EnumDay, Before.EnumDay) && !lstrcmpW(User.EnumDayEx, Before.EnumDayEx) &&
       !lstrcmpW(User.Date, Before.Date) && !lstrcmpW(User.DateEx, Before.DateEx) &&
       !lstrcmpW(User.Time, Before.Time), "The user default calendar formats changed\n");
    ok(!lstrcmpW(Custom.Day, Named.Day), "GetCalendarInfoW returned %ls, expected %ls\n",
       Custom.Day, Named.Day);
    ok(!lstrcmpW(Custom.Date, Named.Date), "EnumDateFormatsW returned %ls, expected %ls\n",
       Custom.Date, Named.Date);
    ok(!lstrcmpW(Custom.Time, Named.Time), "EnumTimeFormatsW returned %ls, expected %ls\n",
       Custom.Time, Named.Time);
    ok(!lstrcmpA(Custom.DayA, Named.DayA), "GetCalendarInfoA returned %s, expected %s\n",
       Custom.DayA, Named.DayA);
    ok(!lstrcmpW(Custom.EnumDay, Named.Day), "EnumCalendarInfoW returned %ls, expected %ls\n",
       Custom.EnumDay, Named.Day);
    ok(!lstrcmpW(Custom.EnumDayEx, Named.Day), "EnumCalendarInfoExW returned %ls, expected %ls\n",
       Custom.EnumDayEx, Named.Day);
    ok(!lstrcmpW(Custom.DateEx, Named.Date), "EnumDateFormatsExW returned %ls, expected %ls\n",
       Custom.DateEx, Named.Date);
}

static CHAR *CalendarContextFormatA;

static BOOL CALLBACK CaptureCalendarFormatA(CHAR *Format)
{
    lstrcpynA(CalendarContextFormatA, Format, 64);
    return FALSE;
}

static BOOL CALLBACK CaptureCalendarFormatExA(CHAR *Format, CALID Id)
{
    CalendarContextId = Id;
    return CaptureCalendarFormatA(Format);
}

START_TEST(AnsiDateFormatEnumeration)
{
    static const struct
    {
        LCID Locale;
        DWORD Flags;
        UINT CodePage;
    } Cases[] = {
        {LOCALE_USER_DEFAULT, DATE_SHORTDATE | LOCALE_USE_CP_ACP, CP_ACP},
        {LOCALE_USER_DEFAULT, DATE_LONGDATE | LOCALE_USE_CP_ACP, CP_ACP},
        {MAKELCID(MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT), SORT_DEFAULT), DATE_LONGDATE, 932},
        {MAKELCID(MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT), SORT_DEFAULT),
         DATE_LONGDATE | LOCALE_USE_CP_ACP, CP_ACP},
    };
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        CHAR Format[64] = {0}, Expected[64] = {0};
        WCHAR Wide[64] = {0};
        CALID WideId;
        BOOL Result;
        INT Length;

        CalendarContextFormat = Wide;
        Result = EnumDateFormatsExW(CaptureCalendarFormatEx, Cases[Index].Locale,
                                    Cases[Index].Flags & ~LOCALE_USE_CP_ACP);
        WideId = CalendarContextId;
        ok(Result && Wide[0], "EnumDateFormatsExW case %u failed with %lu\n",
           Index, GetLastError());

        Length = WideCharToMultiByte(Cases[Index].CodePage, 0, Wide, -1, Expected,
                                     ARRAYSIZE(Expected), NULL, NULL);
        ok(Length > 1, "WideCharToMultiByte case %u failed with %lu\n", Index, GetLastError());

        CalendarContextFormatA = Format;
        Result = EnumDateFormatsExA(CaptureCalendarFormatExA, Cases[Index].Locale,
                                    Cases[Index].Flags);
        ok(Result && Format[0], "EnumDateFormatsExA case %u failed with %lu\n",
           Index, GetLastError());
        ok(!memcmp(Format, Expected, sizeof(Format)),
           "EnumDateFormatsExA case %u returned %s, expected %s\n", Index, Format, Expected);
        ok_eq_hex(CalendarContextId, WideId);
    }

    CalendarContextFormat = NULL;
    CalendarContextFormatA = NULL;
}

typedef CHAR ENUMERATED_ANSI_FORMATS[5][64];

static void GetAnsiCalendarFormats(LCID Lcid, ENUMERATED_ANSI_FORMATS Formats)
{
    BOOL Result;

    CalendarContextFormatA = Formats[0];
    Result = EnumCalendarInfoA(CaptureCalendarFormatA, Lcid, CAL_GREGORIAN, CAL_SDAYNAME1);
    ok(Result && Formats[0][0], "EnumCalendarInfoA for %#lx failed with %lu\n",
       Lcid, GetLastError());

    CalendarContextFormatA = Formats[1];
    Result = EnumCalendarInfoExA(CaptureCalendarFormatExA, Lcid, CAL_GREGORIAN, CAL_SDAYNAME1);
    ok(Result && Formats[1][0], "EnumCalendarInfoExA for %#lx failed with %lu\n",
       Lcid, GetLastError());

    CalendarContextFormatA = Formats[2];
    Result = EnumDateFormatsA(CaptureCalendarFormatA, Lcid, DATE_LONGDATE);
    ok(Result && Formats[2][0], "EnumDateFormatsA for %#lx failed with %lu\n",
       Lcid, GetLastError());

    CalendarContextFormatA = Formats[3];
    Result = EnumDateFormatsExA(CaptureCalendarFormatExA, Lcid, DATE_LONGDATE);
    ok(Result && Formats[3][0], "EnumDateFormatsExA for %#lx failed with %lu\n",
       Lcid, GetLastError());

    CalendarContextFormatA = Formats[4];
    Result = EnumTimeFormatsA(CaptureCalendarFormatA, Lcid, 0);
    ok(Result && Formats[4][0], "EnumTimeFormatsA for %#lx failed with %lu\n",
       Lcid, GetLastError());
    CalendarContextFormatA = NULL;
}

START_TEST(CustomLocaleAnsiEnumerationContext)
{
    static const WCHAR Name[] = L"de-BE";
    static const char *const Functions[] = {
        "EnumCalendarInfoA", "EnumCalendarInfoExA", "EnumDateFormatsA",
        "EnumDateFormatsExA", "EnumTimeFormatsA",
    };
    ENUMERATED_ANSI_FORMATS Before = {0}, User = {0}, Custom = {0};
    WCHAR Day[64] = {0}, Date[64] = {0}, Time[64] = {0};
    LPCWSTR Wide[] = {Day, Day, Date, Date, Time};
    UINT Index;
    LCID Lcid;
    INT Length;
    BOOL Result;

    GetAnsiCalendarFormats(LOCALE_CUSTOM_UNSPECIFIED, Before);
    Lcid = LocaleNameToLCID(Name, 0);
    ok_eq_hex(Lcid, LOCALE_CUSTOM_UNSPECIFIED);

    GetAnsiCalendarFormats(LOCALE_CUSTOM_UNSPECIFIED, Custom);
    GetAnsiCalendarFormats(LOCALE_USER_DEFAULT, User);

    Length = GetCalendarInfoEx(Name, CAL_GREGORIAN, NULL, CAL_SDAYNAME1, Day, ARRAYSIZE(Day), NULL);
    ok(Length > 1, "GetCalendarInfoEx failed with %lu\n", GetLastError());

    CalendarContextFormat = Date;
    Result = EnumDateFormatsExEx(CaptureCalendarDateEx, Name, DATE_LONGDATE, 0);
    ok(Result && Date[0], "EnumDateFormatsExEx failed with %lu\n", GetLastError());

    CalendarContextFormat = Time;
    Result = EnumTimeFormatsEx(CaptureCalendarTimeEx, Name, 0, 0);
    ok(Result && Time[0], "EnumTimeFormatsEx failed with %lu\n", GetLastError());
    CalendarContextFormat = NULL;

    for (Index = 0; Index < ARRAYSIZE(Functions); ++Index)
    {
        CHAR Expected[64] = {0};

        Length = WideCharToMultiByte(CP_ACP, 0, Wide[Index], -1, Expected,
                                     ARRAYSIZE(Expected), NULL, NULL);
        ok(Length > 1, "WideCharToMultiByte failed with %lu\n", GetLastError());
        ok(!lstrcmpA(Custom[Index], Expected), "%s returned %s, expected %s\n",
           Functions[Index], Custom[Index], Expected);
        ok(!lstrcmpA(User[Index], Before[Index]), "%s changed the user default from %s to %s\n",
           Functions[Index], Before[Index], User[Index]);
    }
}
