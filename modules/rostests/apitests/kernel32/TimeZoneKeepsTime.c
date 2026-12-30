/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that changing the time zone keeps the system time and moves only the local time
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define SECOND_100NS 10000000LL
#define MINUTE_100NS (60 * SECOND_100NS)

static LONGLONG
FileTimeValue(
    _In_ const FILETIME *Time)
{
    return ((LONGLONG)Time->dwHighDateTime << 32) | Time->dwLowDateTime;
}

static LONGLONG
SystemTimeValue(
    _In_ const SYSTEMTIME *Time)
{
    FILETIME File;

    if (!SystemTimeToFileTime(Time, &File))
        return 0;
    return FileTimeValue(&File);
}

static BOOL
EnableTimeZonePrivilege(VOID)
{
    TOKEN_PRIVILEGES Privileges;
    HANDLE Token;
    BOOL Result;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &Token))
        return FALSE;
    Privileges.PrivilegeCount = 1;
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    Result = LookupPrivilegeValueW(NULL, L"SeTimeZonePrivilege", &Privileges.Privileges[0].Luid) &&
             AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) &&
             GetLastError() == ERROR_SUCCESS;
    CloseHandle(Token);
    return Result;
}

static VOID
CheckTimeAfterZone(
    _In_ LONG ExpectedBias,
    _In_ LONGLONG Before,
    _In_ ULONGLONG InterruptBefore)
{
    SYSTEMTIME Universal1, Local, Universal2;
    FILETIME After;
    ULONGLONG InterruptAfter;
    DWORD Adjustment, Increment;
    BOOL AdjustmentDisabled;
    LONGLONG Delta, Bias;

    GetSystemTimeAsFileTime(&After);
    QueryUnbiasedInterruptTime(&InterruptAfter);
    ok(GetSystemTimeAdjustment(&Adjustment, &Increment, &AdjustmentDisabled), "GetSystemTimeAdjustment failed: %lu\n", GetLastError());

    /* The system time read between two interrupt time reads advances no more than they do */
    Delta = FileTimeValue(&After) - Before;
    ok(Delta >= 0 && Delta <= (LONGLONG)(InterruptAfter - InterruptBefore) + 2LL * Increment,
       "System time moved by %I64d ms across the time zone change, interrupt time by %I64u ms\n",
       Delta / 10000, (InterruptAfter - InterruptBefore) / 10000);

    GetSystemTime(&Universal1);
    GetLocalTime(&Local);
    GetSystemTime(&Universal2);
    Bias = (LONGLONG)ExpectedBias * MINUTE_100NS;
    ok(SystemTimeValue(&Universal1) - Bias <= SystemTimeValue(&Local) &&
       SystemTimeValue(&Local) <= SystemTimeValue(&Universal2) - Bias,
       "Local time %I64d s is not UTC %I64d..%I64d s minus %ld min\n", SystemTimeValue(&Local) / SECOND_100NS,
       SystemTimeValue(&Universal1) / SECOND_100NS, SystemTimeValue(&Universal2) / SECOND_100NS, ExpectedBias);
}

START_TEST(TimeZoneKeepsTime)
{
    DYNAMIC_TIME_ZONE_INFORMATION Original;
    TIME_ZONE_INFORMATION Zone;
    FILETIME Before;
    ULONGLONG InterruptBefore;
    LONG Bias;
    DWORD Id;

    if (!EnableTimeZonePrivilege())
    {
        skip("SeTimeZonePrivilege is not available: %lu\n", GetLastError());
        return;
    }

    Id = GetDynamicTimeZoneInformation(&Original);
    ok(Id != TIME_ZONE_ID_INVALID, "GetDynamicTimeZoneInformation failed: %lu\n", GetLastError());
    if (Id == TIME_ZONE_ID_INVALID)
        return;

    Bias = (Original.Bias > 0) ? Original.Bias - 300 : Original.Bias + 300;
    ZeroMemory(&Zone, sizeof(Zone));
    Zone.Bias = Bias;
    lstrcpyW(Zone.StandardName, L"LiberNT Test Standard Time");
    lstrcpyW(Zone.DaylightName, L"LiberNT Test Daylight Time");

    QueryUnbiasedInterruptTime(&InterruptBefore);
    GetSystemTimeAsFileTime(&Before);
    ok(SetTimeZoneInformation(&Zone), "SetTimeZoneInformation failed: %lu\n", GetLastError());
    CheckTimeAfterZone(Bias, FileTimeValue(&Before), InterruptBefore);

    QueryUnbiasedInterruptTime(&InterruptBefore);
    GetSystemTimeAsFileTime(&Before);
    ok(SetDynamicTimeZoneInformation(&Original), "SetDynamicTimeZoneInformation failed: %lu\n", GetLastError());
    Id = GetTimeZoneInformation(&Zone);
    ok(Id != TIME_ZONE_ID_INVALID, "GetTimeZoneInformation failed: %lu\n", GetLastError());
    CheckTimeAfterZone(Zone.Bias + ((Id == TIME_ZONE_ID_DAYLIGHT) ? Zone.DaylightBias : Zone.StandardBias),
                       FileTimeValue(&Before), InterruptBefore);
}
