/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the conversions between local and universal time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define KEPT 0xdead

static TIME_ZONE_INFORMATION Zone =
{
    300, L"", { 0, 11, 0, 1, 2 }, 0, L"", { 0, 3, 0, 2, 2 }, -60
};

static void
CheckToLocal(int Line, const TIME_ZONE_INFORMATION *Info, SYSTEMTIME Time, WORD Day, WORD Hour, WORD Minute)
{
    SYSTEMTIME Local = { 0 };
    BOOL Result;

    SetLastError(KEPT);
    Result = SystemTimeToTzSpecificLocalTime(Info, &Time, &Local);
    ok_(__FILE__, Line)(Result, "failed\n");
    ok_(__FILE__, Line)(GetLastError() == KEPT, "error %lu\n", GetLastError());
    ok_(__FILE__, Line)(Local.wDay == Day && Local.wHour == Hour && Local.wMinute == Minute, "%u %u:%u\n", Local.wDay, Local.wHour, Local.wMinute);
}

static void
CheckToSystem(int Line, SYSTEMTIME Time, WORD Day, WORD Hour, WORD Minute)
{
    SYSTEMTIME System = { 0 };
    BOOL Result;

    SetLastError(KEPT);
    Result = TzSpecificLocalTimeToSystemTime(&Zone, &Time, &System);
    ok_(__FILE__, Line)(Result, "failed\n");
    ok_(__FILE__, Line)(GetLastError() == KEPT, "error %lu\n", GetLastError());
    ok_(__FILE__, Line)(System.wDay == Day && System.wHour == Hour && System.wMinute == Minute, "%u %u:%u\n", System.wDay, System.wHour, System.wMinute);
}

static void
CheckRefused(int Line, const TIME_ZONE_INFORMATION *Info, SYSTEMTIME Time)
{
    SYSTEMTIME Other = { 7, 7 };
    BOOL Result;

    SetLastError(KEPT);
    Result = SystemTimeToTzSpecificLocalTime(Info, &Time, &Other);
    ok_(__FILE__, Line)(!Result && GetLastError() == ERROR_INVALID_PARAMETER, "local %d/%lu\n", Result, GetLastError());
    ok_(__FILE__, Line)(Other.wYear == 7 && Other.wMonth == 7, "a time came back\n");
    SetLastError(KEPT);
    Result = TzSpecificLocalTimeToSystemTime(Info, &Time, &Other);
    ok_(__FILE__, Line)(!Result && GetLastError() == ERROR_INVALID_PARAMETER, "system %d/%lu\n", Result, GetLastError());
    ok_(__FILE__, Line)(Other.wYear == 7 && Other.wMonth == 7, "a time came back\n");
}

START_TEST(TimeZones)
{
    SYSTEMTIME January = { 2026, 1, 0, 15, 12 }, July = { 2026, 7, 0, 15, 12 }, Time;
    TIME_ZONE_INFORMATION Info, Current;
    DYNAMIC_TIME_ZONE_INFORMATION Dynamic;
    DWORD Id;

#define TO_LOCAL(Month, D, H, M, Day, Hour, Minute) \
    do { SYSTEMTIME T = { 2026, Month, 0, D, H, M }; CheckToLocal(__LINE__, &Zone, T, Day, Hour, Minute); } while (0)
#define TO_SYSTEM(Month, D, H, M, Day, Hour, Minute) \
    do { SYSTEMTIME T = { 2026, Month, 0, D, H, M }; CheckToSystem(__LINE__, T, Day, Hour, Minute); } while (0)

    /* The first conversion of a process can leave a last error of its own */
    SystemTimeToTzSpecificLocalTime(&Zone, &January, &Time);
    TO_LOCAL(1, 15, 12, 0, 15, 7, 0);
    TO_LOCAL(7, 15, 12, 0, 15, 8, 0);
    TO_LOCAL(3, 8, 6, 59, 8, 1, 59);
    TO_LOCAL(3, 8, 7, 0, 8, 3, 0);
    TO_LOCAL(11, 1, 5, 59, 1, 1, 59);
    TO_LOCAL(11, 1, 6, 0, 1, 1, 0);
    TO_LOCAL(1, 1, 4, 59, 31, 23, 59);
    TO_SYSTEM(1, 15, 12, 0, 15, 17, 0);
    TO_SYSTEM(7, 15, 12, 0, 15, 16, 0);
    TO_SYSTEM(3, 8, 1, 59, 8, 6, 59);
    TO_SYSTEM(3, 8, 2, 0, 8, 6, 0);
    TO_SYSTEM(3, 8, 2, 59, 8, 6, 59);
    TO_SYSTEM(3, 8, 3, 0, 8, 7, 0);
    TO_SYSTEM(11, 1, 0, 59, 1, 4, 59);
    TO_SYSTEM(11, 1, 1, 0, 1, 5, 0);
    TO_SYSTEM(11, 1, 1, 59, 1, 5, 59);
    TO_SYSTEM(11, 1, 2, 0, 1, 7, 0);

    /* Daylight time around the turn of the year */
    Info = Zone;
    Info.DaylightDate = Zone.StandardDate;
    Info.StandardDate = Zone.DaylightDate;
    CheckToLocal(__LINE__, &Info, January, 15, 8, 0);
    CheckToLocal(__LINE__, &Info, July, 15, 7, 0);

    /* The last such day of the month */
    Info = Zone;
    Info.DaylightDate.wDay = 5;
    Time = July;
    Time.wMonth = 3;
    Time.wDay = 28;
    CheckToLocal(__LINE__, &Info, Time, 28, 7, 0);
    Time.wDay = 29;
    CheckToLocal(__LINE__, &Info, Time, 29, 8, 0);

    Info = Zone;
    Info.StandardDate.wMonth = 0;
    CheckToLocal(__LINE__, &Info, July, 15, 7, 0);
    Info.StandardDate.wMonth = 13;
    CheckRefused(__LINE__, &Info, July);
    CheckRefused(__LINE__, &Info, January);
    Info = Zone;
    Info.DaylightDate.wMonth = 0;
    CheckToLocal(__LINE__, &Info, July, 15, 7, 0);
    Info.DaylightDate.wMonth = 13;
    CheckRefused(__LINE__, &Info, July);
    Info = Zone;
    Info.StandardDate.wDay = 6;
    CheckRefused(__LINE__, &Info, July);
    Info.StandardDate.wDay = 0;
    CheckRefused(__LINE__, &Info, July);
    Info = Zone;
    Info.StandardDate.wHour = 24;
    CheckRefused(__LINE__, &Info, July);
    Info.StandardDate.wHour = 2;
    Info.StandardDate.wMinute = 60;
    CheckRefused(__LINE__, &Info, July);
    Info = Zone;
    Info.StandardDate.wYear = Info.DaylightDate.wYear = 2026;
    Info.StandardDate.wDay = Info.DaylightDate.wDay = 20;
    CheckToLocal(__LINE__, &Info, July, 15, 8, 0);
    CheckToLocal(__LINE__, &Info, January, 15, 7, 0);
    Info.StandardDate.wDay = 31;
    CheckRefused(__LINE__, &Info, July);

    Time = July;
    Time.wMonth = 13;
    CheckRefused(__LINE__, &Zone, Time);

    Id = GetTimeZoneInformation(&Current);
    ok(Id <= TIME_ZONE_ID_DAYLIGHT, "zone id %lu\n", Id);
    ok(GetDynamicTimeZoneInformation(&Dynamic) == Id, "two zone ids\n");
    ok(!memcmp(&Dynamic, &Current, FIELD_OFFSET(TIME_ZONE_INFORMATION, StandardName)), "two biases\n");
    ok(Id != TIME_ZONE_ID_UNKNOWN || !Current.StandardDate.wMonth || !Current.DaylightDate.wMonth, "no zone id\n");
    CheckToLocal(__LINE__, NULL, July, 15, (WORD)(12 - (Current.Bias + (Current.DaylightDate.wMonth ? Current.DaylightBias : 0)) / 60),
                 (WORD)((60 - Current.Bias % 60) % 60));
}
