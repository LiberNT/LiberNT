/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for SystemTimeToTzSpecificLocalTimeEx and TzSpecificLocalTimeToSystemTimeEx
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "precomp.h"
#include <winuser.h>

typedef struct _TZ_CASE
{
    const DYNAMIC_TIME_ZONE_INFORMATION *TimeZone;
    SYSTEMTIME Input;
    WORD ExpectedHour;
} TZ_CASE;

typedef struct _ZONE_RULES
{
    LONG Bias;
    LONG StandardBias;
    LONG DaylightBias;
    SYSTEMTIME StandardDate;
    SYSTEMTIME DaylightDate;
} ZONE_RULES;

static DYNAMIC_TIME_ZONE_INFORMATION TzEast, TzWest, TzSouth;
static HKEY ZonesKey;
static BOOL (WINAPI *pSystemTimeToTzSpecificLocalTimeEx)(const DYNAMIC_TIME_ZONE_INFORMATION *, const SYSTEMTIME *, LPSYSTEMTIME);
static BOOL (WINAPI *pTzSpecificLocalTimeToSystemTimeEx)(const DYNAMIC_TIME_ZONE_INFORMATION *, const SYSTEMTIME *, LPSYSTEMTIME);
static BOOL (WINAPI *pGetTimeZoneInformationForYear)(USHORT, DYNAMIC_TIME_ZONE_INFORMATION *, TIME_ZONE_INFORMATION *);

static void SetRule(SYSTEMTIME *Rule, WORD Month, WORD DayOfWeek, WORD Week, WORD Hour)
{
    ZeroMemory(Rule, sizeof(*Rule));
    Rule->wMonth = Month;
    Rule->wDayOfWeek = DayOfWeek;
    Rule->wDay = Week;
    Rule->wHour = Hour;
}

/* Windows remembers the rules of a zone name, so every zone gets a name of its own */
static HKEY CreateZone(DYNAMIC_TIME_ZONE_INFORMATION *Info, const ZONE_RULES *Rules)
{
    static const WCHAR Standard[] = L"Test Standard", Daylight[] = L"Test Daylight";
    static ULONG Number;
    HKEY Key = NULL;
    LONG Error;

    ZeroMemory(Info, sizeof(*Info));
    wsprintfW(Info->TimeZoneKeyName, L"LiberNT test %lu", ++Number);
    Error = RegCreateKeyExW(ZonesKey, Info->TimeZoneKeyName, 0, NULL, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, NULL, &Key, NULL);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyExW gave %ld\n", Error);
    RegSetValueExW(Key, L"MUI_Std", 0, REG_SZ, (const BYTE *)Standard, sizeof(Standard));
    RegSetValueExW(Key, L"MUI_Dlt", 0, REG_SZ, (const BYTE *)Daylight, sizeof(Daylight));
    RegSetValueExW(Key, L"TZI", 0, REG_BINARY, (const BYTE *)Rules, sizeof(*Rules));
    return Key;
}

static void DeleteZone(const DYNAMIC_TIME_ZONE_INFORMATION *Info, HKEY Key)
{
    if (Key)
    {
        RegDeleteKeyW(Key, L"Dynamic DST");
        RegCloseKey(Key);
    }
    RegDeleteKeyW(ZonesKey, Info->TimeZoneKeyName);
}

static void SetZoneRules(ZONE_RULES *Rules, LONG Bias, WORD StandardMonth, WORD StandardWeek, WORD StandardHour, WORD DaylightMonth, WORD DaylightWeek)
{
    ZeroMemory(Rules, sizeof(*Rules));
    Rules->Bias = Bias;
    Rules->DaylightBias = -60;
    SetRule(&Rules->StandardDate, StandardMonth, 0, StandardWeek, StandardHour);
    SetRule(&Rules->DaylightDate, DaylightMonth, 0, DaylightWeek, 2);
}

static void InitStaticZones(void)
{
    ZONE_RULES Rules;

    SetZoneRules(&Rules, -600, 10, 5, 3, 3, 5);
    RegCloseKey(CreateZone(&TzEast, &Rules));
    SetZoneRules(&Rules, 240, 10, 4, 2, 4, 1);
    RegCloseKey(CreateZone(&TzWest, &Rules));
    SetZoneRules(&Rules, 240, 4, 1, 2, 10, 4);
    RegCloseKey(CreateZone(&TzSouth, &Rules));
}

static void TestLocalToUtcStatic(void)
{
    /* Wine's TzSpecificLocalTimeToSystemTime table for 2004; a skipped local time is standard time for the Ex function */
    static const TZ_CASE Cases[] =
    {
        { &TzEast,  { 2004, 3, 0, 28, 1, 0, 0, 0 }, 15 },
        { &TzEast,  { 2004, 3, 0, 28, 1, 59, 59, 999 }, 15 },
        { &TzEast,  { 2004, 3, 0, 28, 2, 0, 0, 0 }, 16 },
        { &TzEast,  { 2004, 10, 0, 31, 2, 0, 0, 0 }, 15 },
        { &TzEast,  { 2004, 10, 0, 31, 2, 59, 59, 999 }, 15 },
        { &TzEast,  { 2004, 10, 0, 31, 3, 0, 0, 0 }, 17 },
        { &TzWest,  { 2004, 4, 0, 4, 1, 0, 0, 0 }, 5 },
        { &TzWest,  { 2004, 4, 0, 4, 1, 59, 59, 999 }, 5 },
        { &TzWest,  { 2004, 4, 0, 4, 2, 0, 0, 0 }, 6 },
        { &TzWest,  { 2004, 10, 0, 24, 1, 0, 0, 0 }, 4 },
        { &TzWest,  { 2004, 10, 0, 24, 1, 59, 59, 999 }, 4 },
        { &TzWest,  { 2004, 10, 0, 24, 2, 0, 0, 0 }, 6 },
        { &TzSouth, { 2004, 4, 0, 4, 1, 0, 0, 0 }, 4 },
        { &TzSouth, { 2004, 4, 0, 4, 1, 59, 59, 999 }, 4 },
        { &TzSouth, { 2004, 4, 0, 4, 2, 0, 0, 0 }, 6 },
        { &TzSouth, { 2004, 10, 0, 24, 1, 0, 0, 0 }, 5 },
        { &TzSouth, { 2004, 10, 0, 24, 1, 59, 59, 999 }, 5 },
        { &TzSouth, { 2004, 10, 0, 24, 2, 0, 0, 0 }, 6 },
    };
    SYSTEMTIME Result;
    ULONG i;
    BOOL Ret;

    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        memset(&Result, 0xcc, sizeof(Result));
        Ret = pTzSpecificLocalTimeToSystemTimeEx(Cases[i].TimeZone, &Cases[i].Input, &Result);
        ok(Ret, "Case %lu: TzSpecificLocalTimeToSystemTimeEx failed, error %lu\n", i, GetLastError());
        ok(Result.wHour == Cases[i].ExpectedHour, "Case %lu: got %04u-%02u-%02u %02u:%02u, expected hour %u\n",
           i, Result.wYear, Result.wMonth, Result.wDay, Result.wHour, Result.wMinute, Cases[i].ExpectedHour);
    }
}

static void TestUtcToLocalStatic(void)
{
    /* Wine's SystemTimeToTzSpecificLocalTime table for 2004 */
    static const TZ_CASE Cases[] =
    {
        { &TzEast,  { 2004, 3, 0, 27, 15, 0, 0, 0 }, 1 },
        { &TzEast,  { 2004, 3, 0, 27, 15, 59, 59, 999 }, 1 },
        { &TzEast,  { 2004, 3, 0, 27, 16, 0, 0, 0 }, 3 },
        { &TzEast,  { 2004, 10, 0, 30, 15, 0, 0, 0 }, 2 },
        { &TzEast,  { 2004, 10, 0, 30, 15, 59, 59, 999 }, 2 },
        { &TzEast,  { 2004, 10, 0, 30, 16, 0, 0, 0 }, 2 },
        { &TzWest,  { 2004, 4, 0, 4, 5, 0, 0, 0 }, 1 },
        { &TzWest,  { 2004, 4, 0, 4, 5, 59, 59, 999 }, 1 },
        { &TzWest,  { 2004, 4, 0, 4, 6, 0, 0, 0 }, 3 },
        { &TzWest,  { 2004, 10, 0, 24, 4, 0, 0, 0 }, 1 },
        { &TzWest,  { 2004, 10, 0, 24, 4, 59, 59, 999 }, 1 },
        { &TzWest,  { 2004, 10, 0, 24, 5, 0, 0, 0 }, 1 },
        { &TzSouth, { 2004, 4, 0, 4, 4, 0, 0, 0 }, 1 },
        { &TzSouth, { 2004, 4, 0, 4, 4, 59, 59, 999 }, 1 },
        { &TzSouth, { 2004, 4, 0, 4, 5, 0, 0, 0 }, 1 },
        { &TzSouth, { 2004, 10, 0, 24, 5, 0, 0, 0 }, 1 },
        { &TzSouth, { 2004, 10, 0, 24, 5, 59, 59, 999 }, 1 },
        { &TzSouth, { 2004, 10, 0, 24, 6, 0, 0, 0 }, 3 },
    };
    SYSTEMTIME Result;
    ULONG i;
    BOOL Ret;

    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        memset(&Result, 0xcc, sizeof(Result));
        Ret = pSystemTimeToTzSpecificLocalTimeEx(Cases[i].TimeZone, &Cases[i].Input, &Result);
        ok(Ret, "Case %lu: SystemTimeToTzSpecificLocalTimeEx failed, error %lu\n", i, GetLastError());
        ok(Result.wHour == Cases[i].ExpectedHour, "Case %lu: got %04u-%02u-%02u %02u:%02u, expected hour %u\n",
           i, Result.wYear, Result.wMonth, Result.wDay, Result.wHour, Result.wMinute, Cases[i].ExpectedHour);
    }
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

static void CheckYear(ULONG Line, DYNAMIC_TIME_ZONE_INFORMATION *Info, WORD Year, LONG Bias)
{
    TIME_ZONE_INFORMATION Zone;
    BOOL Ret;

    ZeroMemory(&Zone, sizeof(Zone));
    Ret = pGetTimeZoneInformationForYear(Year, Info, &Zone);
    ok_(__FILE__, Line)(Ret, "%u: error %lu\n", Year, GetLastError());
    ok_(__FILE__, Line)(Zone.Bias == Bias && Zone.DaylightBias == -60, "%u: biases %ld %ld\n", Year, Zone.Bias, Zone.DaylightBias);
    ok_(__FILE__, Line)(!wcscmp(Zone.StandardName, L"Test Standard") && !wcscmp(Zone.DaylightName, L"Test Daylight"),
                        "%u: names '%S' '%S'\n", Year, Zone.StandardName, Zone.DaylightName);
}

static void TestDynamic(void)
{
    enum { Full, NoFirst, NoLast, NoRange, Reversed, Kinds };
    DYNAMIC_TIME_ZONE_INFORMATION Info;
    ZONE_RULES Rules, YearRules;
    DWORD First, Last;
    WCHAR Name[8];
    HKEY Key, Dynamic;
    WORD Kind, Year;

    SetZoneRules(&Rules, 300, 11, 1, 2, 3, 2);
    for (Kind = Full; Kind < Kinds; Kind++)
    {
        for (Year = 2012; Year < 2018; Year++)
        {
            Key = CreateZone(&Info, &Rules);
            RegCreateKeyExW(Key, L"Dynamic DST", 0, NULL, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, NULL, &Dynamic, NULL);
            YearRules = Rules;
            for (YearRules.Bias = 360; YearRules.Bias <= 480; YearRules.Bias += 60)
            {
                wsprintfW(Name, L"%ld", 2014 + (YearRules.Bias - 360) / 60);
                RegSetValueExW(Dynamic, Name, 0, REG_BINARY, (const BYTE *)&YearRules, sizeof(YearRules));
            }
            First = Kind == Reversed ? 2016 : 2014;
            Last = Kind == Reversed ? 2014 : 2016;
            if (Kind != NoFirst && Kind != NoRange)
                RegSetValueExW(Dynamic, L"FirstEntry", 0, REG_DWORD, (const BYTE *)&First, sizeof(First));
            if (Kind != NoLast && Kind != NoRange)
                RegSetValueExW(Dynamic, L"LastEntry", 0, REG_DWORD, (const BYTE *)&Last, sizeof(Last));
            RegCloseKey(Dynamic);

            if (Kind == Full)
            {
                CheckYear(__LINE__, &Info, Year, 360 + 60 * (min(max(Year, 2014), 2016) - 2014));
                CheckLocalToUtc(&Info, Year, 12 + 5 + min(max(Year, 2014), 2016) - 2014);
                Info.DynamicDaylightTimeDisabled = TRUE;
                CheckLocalToUtc(&Info, Year, 12 + 4);
            }
            CheckYear(__LINE__, &Info, Year, Kind != Reversed ? 300 : Year > 2014 ? 360 : 480);
            DeleteZone(&Info, Key);
        }
    }
}

static void CheckMissing(ULONG Line, DYNAMIC_TIME_ZONE_INFORMATION *Info)
{
    SYSTEMTIME Time = { 2026, 7, 0, 15, 12 }, Result = { 7, 7 };
    TIME_ZONE_INFORMATION Zone;

    Zone.Bias = 0x7777;
    SetLastError(0xdeadbeef);
    ok_(__FILE__, Line)(!pGetTimeZoneInformationForYear(2026, Info, &Zone) && GetLastError() == ERROR_FILE_NOT_FOUND, "year: error %lu\n", GetLastError());
    ok_(__FILE__, Line)(Zone.Bias == 0x7777, "the output changed\n");
    SetLastError(0xdeadbeef);
    ok_(__FILE__, Line)(!pSystemTimeToTzSpecificLocalTimeEx(Info, &Time, &Result) && GetLastError() == ERROR_FILE_NOT_FOUND, "local: error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    ok_(__FILE__, Line)(!pTzSpecificLocalTimeToSystemTimeEx(Info, &Time, &Result) && GetLastError() == ERROR_FILE_NOT_FOUND, "system: error %lu\n", GetLastError());
    ok_(__FILE__, Line)(Result.wYear == 7 && Result.wMonth == 7, "a time came back\n");
}

static void TestMissing(void)
{
    static const PCWSTR Values[] = { L"MUI_Std", L"MUI_Dlt", L"TZI" };
    DYNAMIC_TIME_ZONE_INFORMATION Info;
    SYSTEMTIME Late = { 30827, 1, 0, 1, 0 }, Result;
    ZONE_RULES Rules;
    HKEY Key;
    ULONG i;

    SetZoneRules(&Rules, 300, 11, 1, 2, 3, 2);
    for (i = 0; i < ARRAY_SIZE(Values); i++)
    {
        Key = CreateZone(&Info, &Rules);
        RegDeleteValueW(Key, Values[i]);
        CheckMissing(__LINE__, &Info);
        DeleteZone(&Info, Key);
    }

    /* The rules that the caller gives do not count */
    ZeroMemory(&Info, sizeof(Info));
    Info.Bias = 300;
    CheckMissing(__LINE__, &Info);
    lstrcpyW(Info.TimeZoneKeyName, L"LiberNT no such zone");
    CheckMissing(__LINE__, &Info);
    SetLastError(0xdeadbeef);
    ok(!pTzSpecificLocalTimeToSystemTimeEx(&Info, &Late, &Result) && GetLastError() == ERROR_FILE_NOT_FOUND, "error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    ok(!pTzSpecificLocalTimeToSystemTimeEx(&TzWest, &Late, &Result) && GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());
    Late.wYear = 30826;
    Late.wMonth = 12;
    Late.wDay = 31;
    SetLastError(0xdeadbeef);
    ok(!pSystemTimeToTzSpecificLocalTimeEx(&TzWest, &Late, &Result) && GetLastError() == ERROR_INVALID_PARAMETER, "error %lu\n", GetLastError());
    ok(pTzSpecificLocalTimeToSystemTimeEx(&TzWest, &Late, &Result), "error %lu\n", GetLastError());
    Late.wDay = 30;
    ok(pSystemTimeToTzSpecificLocalTimeEx(&TzWest, &Late, &Result), "error %lu\n", GetLastError());
    for (i = 0; i < ARRAY_SIZE(Info.TimeZoneKeyName); i++)
        Info.TimeZoneKeyName[i] = L'x';
    CheckMissing(__LINE__, &Info);
}

static void TestRules(void)
{
    static const struct
    {
        WORD StandardMonth, DaylightMonth, StandardWeek, StandardHour;
        WORD Hour, Minute;
    } Cases[] =
    {
        { 11, 3, 1, 2, 8, 0 },
        { 0, 3, 1, 2, 6, 55 },
        { 11, 0, 1, 2, 6, 55 },
        { 0, 0, 1, 2, 6, 55 },
        { 4, 10, 1, 2, 6, 55 },
        { 13, 3, 1, 2, 0, 0 },
        { 11, 13, 1, 2, 0, 0 },
        { 11, 3, 6, 2, 0, 0 },
        { 11, 3, 0, 2, 0, 0 },
        { 11, 3, 1, 24, 0, 0 },
    };
    SYSTEMTIME Time = { 2026, 7, 0, 15, 12 }, Result;
    DYNAMIC_TIME_ZONE_INFORMATION Info;
    TIME_ZONE_INFORMATION Zone;
    ZONE_RULES Rules;
    HKEY Key;
    ULONG i;
    BOOL Ret;

    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        SetZoneRules(&Rules, 300, Cases[i].StandardMonth, Cases[i].StandardWeek, Cases[i].StandardHour, Cases[i].DaylightMonth, 2);
        Rules.StandardBias = 5;
        Key = CreateZone(&Info, &Rules);
        ok(pGetTimeZoneInformationForYear(2026, &Info, &Zone), "Case %lu: error %lu\n", i, GetLastError());
        ZeroMemory(&Result, sizeof(Result));
        SetLastError(0xdeadbeef);
        Ret = pSystemTimeToTzSpecificLocalTimeEx(&Info, &Time, &Result);
        ok(Ret == (Cases[i].Hour != 0) && GetLastError() == (Ret ? 0xdeadbeef : ERROR_INVALID_PARAMETER), "Case %lu: %d/%lu\n", i, Ret, GetLastError());
        ok(Result.wHour == Cases[i].Hour && Result.wMinute == Cases[i].Minute, "Case %lu: local %02u:%02u\n", i, Result.wHour, Result.wMinute);
        SetLastError(0xdeadbeef);
        Ret = pTzSpecificLocalTimeToSystemTimeEx(&Info, &Time, &Result);
        ok(Ret == (Cases[i].Hour != 0) && GetLastError() == (Ret ? 0xdeadbeef : ERROR_INVALID_PARAMETER), "Case %lu: %d/%lu\n", i, Ret, GetLastError());
        if (Ret)
            ok(Result.wHour * 60 + Result.wMinute == 24 * 60 - Cases[i].Hour * 60 - Cases[i].Minute, "Case %lu: system %02u:%02u\n", i, Result.wHour, Result.wMinute);
        DeleteZone(&Info, Key);
    }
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
    SYSTEMTIME BadMonth = { 2004, 13, 0, 1, 12, 0, 0, 0 };
    SYSTEMTIME Result;
    BOOL Ret;

    SetLastError(0xdeadbeef);
    Ret = pSystemTimeToTzSpecificLocalTimeEx(&TzWest, &BadMonth, &Result);
    ok(!Ret, "Month 13 succeeded\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "Got error %lu\n", GetLastError());

    SetLastError(0xdeadbeef);
    Ret = pTzSpecificLocalTimeToSystemTimeEx(&TzWest, &BadMonth, &Result);
    ok(!Ret, "Month 13 succeeded\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "Got error %lu\n", GetLastError());
}

START_TEST(TzSpecificLocalTimeEx)
{
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    LONG Error;

    pSystemTimeToTzSpecificLocalTimeEx = (PVOID)GetProcAddress(Kernel32, "SystemTimeToTzSpecificLocalTimeEx");
    pTzSpecificLocalTimeToSystemTimeEx = (PVOID)GetProcAddress(Kernel32, "TzSpecificLocalTimeToSystemTimeEx");
    pGetTimeZoneInformationForYear = (PVOID)GetProcAddress(Kernel32, "GetTimeZoneInformationForYear");
    if (!pSystemTimeToTzSpecificLocalTimeEx || !pTzSpecificLocalTimeToSystemTimeEx || !pGetTimeZoneInformationForYear)
    {
        ok(FALSE, "a function is not exported\n");
        return;
    }

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Time Zones", 0, KEY_ALL_ACCESS, &ZonesKey);
    ok(Error == ERROR_SUCCESS, "RegOpenKeyExW gave %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return;

    InitStaticZones();
    TestLocalToUtcStatic();
    TestUtcToLocalStatic();
    TestDynamic();
    TestMissing();
    TestRules();
    TestCurrentZone();
    TestInvalid();

    RegDeleteKeyW(ZonesKey, TzEast.TimeZoneKeyName);
    RegDeleteKeyW(ZonesKey, TzWest.TimeZoneKeyName);
    RegDeleteKeyW(ZonesKey, TzSouth.TimeZoneKeyName);
    RegCloseKey(ZonesKey);
}
