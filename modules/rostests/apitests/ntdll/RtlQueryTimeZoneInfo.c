/*
 * PROJECT:     ntdll_apitest
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Tests for RtlQueryTimeZoneInformation
 * COPYRIGHT:   Copyright 2018 Doug Lyons
 */

#include "precomp.h"

static NTSTATUS (WINAPI *pRtlQueryTimeZoneInformation)( RTL_TIME_ZONE_INFORMATION *);

static void test_RtlQueryTimeZoneInformation(void)
{
    RTL_TIME_ZONE_INFORMATION tzinfo;
    NTSTATUS status;
    TIME_ZONE_INFORMATION tziOld, tziNew, tziTest;
    DWORD dwRet;

    // Retrieve the current time zone information

    dwRet = GetTimeZoneInformation(&tziOld);

    ok(dwRet == TIME_ZONE_ID_STANDARD || dwRet == TIME_ZONE_ID_UNKNOWN || dwRet == TIME_ZONE_ID_DAYLIGHT,
        "Get Time Zone Name failed with error = %ld.\n", GetLastError());

    // Adjust the time zone information

    ZeroMemory(&tziNew, sizeof(tziNew));
    tziNew.Bias = 360;
    wcscpy(tziNew.StandardName, L"Test Standard Zone");
    tziNew.StandardDate.wMonth = 11;
    tziNew.StandardDate.wDayOfWeek = 5;
    tziNew.StandardDate.wDay = 3;
    tziNew.StandardDate.wHour = 2;
    tziNew.StandardBias = 120;

    wcscpy(tziNew.DaylightName, L"Test Daylight Zone");
    tziNew.DaylightDate.wMonth = 4;
    tziNew.DaylightDate.wDayOfWeek = 6;
    tziNew.DaylightDate.wDay = 2;
    tziNew.DaylightDate.wHour = 2;
    tziNew.DaylightBias = -60;

    // Set up SetLastError with known value for later testing

    SetLastError(0xDEADBEEF);

    ok(SetTimeZoneInformation(&tziNew) ,
        "Set Time Zone Information failed with error = %ld.\n", GetLastError());

    // if we got an error the function failed, so there is not much else we can do

    if(GetLastError() != 0xDEADBEEF)
    {
        win_skip("SetTimeZoneInformation() is not available, so tests cannot be run.\n");
        return;
    }

    // Retrieve and display the newly set time zone information

    dwRet = GetTimeZoneInformation(&tziTest);

    ok(dwRet == TIME_ZONE_ID_STANDARD || dwRet == TIME_ZONE_ID_UNKNOWN || dwRet == TIME_ZONE_ID_DAYLIGHT,
        "Get Time Zone Information Returned failed with error = %ld.\n", GetLastError());

    ok(!wcscmp(tziTest.StandardName, tziNew.StandardName),
        "Standard Time Zone Name = %ls, expected %ls.\n", tziTest.StandardName, tziNew.StandardName);

    ok(!wcscmp(tziTest.DaylightName, tziNew.DaylightName),
        "Standard Time Zone Name = %ls, expected %ls.\n", tziTest.DaylightName, tziNew.DaylightName);

    /* test RtlQueryTimeZoneInformation returns a TIME_ZONE_INFORMATION structure */

    if (!pRtlQueryTimeZoneInformation)
    {
        win_skip("pRtlQueryTimeZoneInformation() fails, so tests cannot be run.\n");
        return;
    }

    /* Clear Time Zone Info field */
    memset(&tzinfo, 0, sizeof(tzinfo));

    /* Read Time Zone Info */
    status = pRtlQueryTimeZoneInformation(&tzinfo);
    ok(status == STATUS_SUCCESS, "pRtlQueryTimeZoneInformation failed, got %08lx\n", status);

    /* Check for the Daylight Date Info */
    ok(tzinfo.DaylightDate.Month == 4, "tzinfo.DaylightDate.wMonth expected '4', got '%d'.\n", tzinfo.DaylightDate.Month);
    ok(tzinfo.DaylightDate.Day == 2, "tzinfo.DaylightDate.wDay expected '2', got '%d'.\n", tzinfo.DaylightDate.Day);
    ok(tzinfo.DaylightDate.Weekday == 6, "tzinfo.DaylightDate.wDayOfWeek expected '6', got '%d'.\n", tzinfo.DaylightDate.Weekday);
    ok(tzinfo.DaylightDate.Year == 0, "tzinfo.DaylightDate.wYear expected '0', got '%d'.\n", tzinfo.DaylightDate.Year);

    /* Check for the Standard Data Info */
    ok(tzinfo.StandardDate.Month == 11, "tzinfo.StandardDate.wMonth expected '11', got '%d'.\n", tzinfo.StandardDate.Month);
    ok(tzinfo.StandardDate.Day == 3, "tzinfo.StandardDate.wDay expected '3', got '%d'.\n", tzinfo.StandardDate.Day);
    ok(tzinfo.StandardDate.Weekday == 5, "tzinfo.StandardDate.wDayOfWeek expected '5', got '%d'.\n", tzinfo.StandardDate.Weekday);
    ok(tzinfo.StandardDate.Year == 0, "tzinfo.StandardDate.wYear expected '0', got '%d'.\n", tzinfo.StandardDate.Year);

    /* Check for the Bias Info */
    ok(tzinfo.Bias == 360, "tzinfo.Bias expected '360', got '%ld'.\n", tzinfo.Bias);
    ok(tzinfo.DaylightBias == -60, "tzinfo.DaylightBias expected '-60', got '%ld'.\n", tzinfo.DaylightBias);
    ok(tzinfo.StandardBias == 120, "tzinfo.StandardBias expected '120', got '%ld'.\n", tzinfo.StandardBias);

    // Restore the original time zone information and put things back like we found them originally
    ok(SetTimeZoneInformation(&tziOld),
        "Set Time Zone Information failed with error = %ld.\n", GetLastError());

}


START_TEST(RtlQueryTimeZoneInformation)
{
    /* Test modeled after reactos\modules\rostests\winetests\ntdll\time.c for Vista+ */
    HMODULE mod = GetModuleHandleA("ntdll.dll");
    RTL_TIME_ZONE_INFORMATION Current;
    BOOLEAN WasEnabled = FALSE;
    BOOLEAN Ignored;
    NTSTATUS Status;

    pRtlQueryTimeZoneInformation = (void *)GetProcAddress(mod, "RtlQueryTimeZoneInformation");

    Status = NtQuerySystemInformation(SystemCurrentTimeZoneInformation, &Current, sizeof(Current), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);

    Status = RtlAdjustPrivilege(SE_TIME_ZONE_PRIVILEGE, FALSE, FALSE, &WasEnabled);
    if (!NT_SUCCESS(Status))
    {
        skip("Cannot adjust SeTimeZonePrivilege (Status 0x%08lx)\n", Status);
        return;
    }

    Status = NtSetSystemInformation(SystemCurrentTimeZoneInformation, &Current, sizeof(Current));
    ok_ntstatus(Status, STATUS_PRIVILEGE_NOT_HELD);

    RtlAdjustPrivilege(SE_TIME_ZONE_PRIVILEGE, TRUE, FALSE, &Ignored);

    test_RtlQueryTimeZoneInformation();

    RtlAdjustPrivilege(SE_TIME_ZONE_PRIVILEGE, WasEnabled, FALSE, &Ignored);
}

typedef NTSTATUS (NTAPI *TIME_CONVERSION)(PLARGE_INTEGER, PLARGE_INTEGER);

START_TEST(RtlTimeZoneConversion)
{
    static const LONGLONG Times[] = {116444736001234567LL, 132537600000000001LL};
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    TIME_CONVERSION LocalToSystem = (TIME_CONVERSION)GetProcAddress(Ntdll, "RtlLocalTimeToSystemTime");
    TIME_CONVERSION SystemToLocal = (TIME_CONVERSION)GetProcAddress(Ntdll, "RtlSystemTimeToLocalTime");
    TIME_ZONE_INFORMATION Zone;
    DWORD ZoneId;
    LONGLONG Bias;

    if (!LocalToSystem || !SystemToLocal)
    {
        skip("NTDLL time zone conversion functions are unavailable\n");
        return;
    }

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

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Times); ++Index)
    {
        LARGE_INTEGER SystemTime, LocalTime, Result;
        NTSTATUS Status;

        SystemTime.QuadPart = Times[Index];
        LocalTime.QuadPart = Times[Index] - Bias;
        Result.QuadPart = -1;
        Status = SystemToLocal(&SystemTime, &Result);
        ok(Status == STATUS_SUCCESS && Result.QuadPart == LocalTime.QuadPart,
           "Case %u: SystemToLocal returned %#lx and %lld ticks, expected %lld ticks\n",
           Index, (ULONG)Status, Result.QuadPart, LocalTime.QuadPart);

        Result.QuadPart = -1;
        Status = LocalToSystem(&LocalTime, &Result);
        ok(Status == STATUS_SUCCESS && Result.QuadPart == SystemTime.QuadPart,
           "Case %u: LocalToSystem returned %#lx and %lld ticks, expected %lld ticks\n",
           Index, (ULONG)Status, Result.QuadPart, SystemTime.QuadPart);
    }
}

START_TEST(RtlCutoverTimeToSystemTime)
{
    static const struct
    {
        TIME_FIELDS Fields;
        LONGLONG CurrentTicks;
        LONGLONG CutoverTicks;
    } Cases[] =
    {
        {{2023, 1, 1, 0, 0, 0, 0, 0}, 133485408000000000LL, 133170048000000000LL},
        {{2024, 2, 29, 1, 2, 3, 4, 4}, 133485408000000000LL, 133536421230040000LL},
        {{0, 3, 2, 2, 3, 4, 5, 0}, 133485408000000000LL, 133545097840050000LL},
        {{0, 10, 5, 0, 30, 0, 1, 4}, 133801632000000000LL, 134062578000010000LL},
    };

    for (unsigned int Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        TIME_FIELDS Fields = Cases[Index].Fields;
        LARGE_INTEGER Current, Result;
        BOOLEAN Success;

        Current.QuadPart = Cases[Index].CurrentTicks;
        Result.QuadPart = -1;
        Success = RtlCutoverTimeToSystemTime(&Fields, &Result, &Current, TRUE);
        ok(Success && Result.QuadPart == Cases[Index].CutoverTicks,
           "Case %u: returned %u and %lld ticks, expected %lld ticks\n",
           Index, (unsigned int)Success, Result.QuadPart, Cases[Index].CutoverTicks);
    }

    {
        TIME_FIELDS Fixed = {2023, 1, 1, 0, 0, 0, 0, 0};
        TIME_FIELDS LastSunday = {0, 3, 5, 1, 0, 0, 0, 0};
        LARGE_INTEGER Current, Result;
        BOOLEAN Success;

        Current.QuadPart = 133564896000000000LL; /* 2024-04-02 */
        Result.QuadPart = -1;
        Success = RtlCutoverTimeToSystemTime(&Fixed, &Result, &Current, FALSE);
        ok(!Success && Result.QuadPart == 133170048000000000LL,
           "Past fixed transition returned %u, %lld ticks\n", (unsigned int)Success, Result.QuadPart);
        Success = RtlCutoverTimeToSystemTime(&LastSunday, &Result, &Current, FALSE);
        ok(Success && Result.QuadPart == 133877700000000000LL,
           "Next last Sunday returned %u, %lld ticks\n", (unsigned int)Success, Result.QuadPart);
    }
}
