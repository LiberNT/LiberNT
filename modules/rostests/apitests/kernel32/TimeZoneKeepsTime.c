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

static VOID
CheckDynamicZone(
    _In_ PCWSTR KeyName,
    _In_ LONG Bias,
    _In_ BOOLEAN Disabled)
{
    DYNAMIC_TIME_ZONE_INFORMATION Zone = {0}, Current;
    TIME_ZONE_INFORMATION Rule;
    SYSTEMTIME Now;
    FILETIME Before;
    ULONGLONG InterruptBefore;
    DWORD Id;

    Zone.Bias = Bias;
    Zone.DynamicDaylightTimeDisabled = Disabled;
    lstrcpyW(Zone.StandardName, L"LiberNT Test Standard Time");
    lstrcpyW(Zone.DaylightName, L"LiberNT Test Daylight Time");
    lstrcpyW(Zone.TimeZoneKeyName, KeyName);

    QueryUnbiasedInterruptTime(&InterruptBefore);
    GetSystemTimeAsFileTime(&Before);
    SetLastError(0xdeadbeef);
    ok(SetDynamicTimeZoneInformation(&Zone), "SetDynamicTimeZoneInformation(%s) failed: %lu\n",
       wine_dbgstr_w(KeyName), GetLastError());
    ok(GetLastError() == 0xdeadbeef, "SetDynamicTimeZoneInformation changed last error to %lu\n", GetLastError());
    CheckTimeAfterZone(Bias, FileTimeValue(&Before), InterruptBefore);

    Id = GetDynamicTimeZoneInformation(&Current);
    ok(Id == TIME_ZONE_ID_UNKNOWN, "Dynamic zone ID is %lu\n", Id);
    if (Id == TIME_ZONE_ID_INVALID)
        return;

    ok(Current.Bias == Bias, "Dynamic zone bias is %ld, expected %ld\n", Current.Bias, Bias);
    ok(!lstrcmpW(Current.TimeZoneKeyName, KeyName), "Dynamic zone key is %s, expected %s\n",
       wine_dbgstr_w(Current.TimeZoneKeyName), wine_dbgstr_w(KeyName));
    ok(Current.DynamicDaylightTimeDisabled == Disabled, "Dynamic daylight disabled is %u, expected %u\n",
       Current.DynamicDaylightTimeDisabled, Disabled);

    GetSystemTime(&Now);
    ZeroMemory(&Rule, sizeof(Rule));
    SetLastError(0xdeadbeef);
    ok(GetTimeZoneInformationForYear(Now.wYear, NULL, &Rule),
       "Getting the active rule failed: %lu\n", GetLastError());
    ok(GetLastError() == 0xdeadbeef, "Getting the active rule changed last error to %lu\n", GetLastError());
    ok(Rule.Bias == Bias, "Active rule bias is %ld, expected %ld\n", Rule.Bias, Bias);

    SetLastError(0xdeadbeef);
    ok(!GetTimeZoneInformationForYear(Now.wYear, &Current, &Rule),
       "Lookup accepted the explicit key %s\n", wine_dbgstr_w(KeyName));
    ok(GetLastError() == ERROR_FILE_NOT_FOUND, "Explicit lookup returned error %lu\n", GetLastError());
}

static VOID
CheckRegisteredRuleLookups(VOID)
{
    static const WCHAR StandardName[] = L"LiberNT Test Current Standard";
    static const WCHAR DaylightName[] = L"LiberNT Test Current Daylight";
    static const WORD Years[] = { 2005, 2099 };
    static const struct
    {
        PCWSTR Key;
        BOOLEAN Fixed;
    }
    Cases[] =
    {
        { NULL, FALSE },
        { L"UTC", FALSE },
        { L"utc", FALSE },
        { L"UTC", TRUE },
    };
    DYNAMIC_TIME_ZONE_INFORMATION Zone = {0}, Request;
    TIME_ZONE_INFORMATION Rule;
    SYSTEMTIME Input = {0}, Local, Utc;
    BOOLEAN Fixed;
    BOOL Applied, UseActive;
    ULONG Index, YearIndex;

    Zone.Bias = 73;
    lstrcpyW(Zone.TimeZoneKeyName, L"UTC");
    lstrcpyW(Zone.StandardName, StandardName);
    lstrcpyW(Zone.DaylightName, DaylightName);

    Input.wMonth = 7;
    Input.wDay = 1;
    Input.wHour = 12;
    for (Fixed = FALSE; Fixed <= TRUE; Fixed++)
    {
        Zone.DynamicDaylightTimeDisabled = Fixed;
        Applied = SetDynamicTimeZoneInformation(&Zone);
        ok(Applied, "Setting the current UTC rule with fixed rules %u failed: %lu\n", Fixed, GetLastError());
        if (!Applied)
            continue;

        for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
        {
            BOOL Explicit = Cases[Index].Key != NULL;

            Request = Zone;
            Request.Bias = 11;
            Request.DynamicDaylightTimeDisabled = Cases[Index].Fixed;
            if (Explicit)
                lstrcpyW(Request.TimeZoneKeyName, Cases[Index].Key);
            UseActive = !Explicit || (!Cases[Index].Fixed && !wcscmp(Cases[Index].Key, Zone.TimeZoneKeyName));

            for (YearIndex = 0; YearIndex < ARRAYSIZE(Years); YearIndex++)
            {
                Input.wYear = Years[YearIndex];
                ZeroMemory(&Rule, sizeof(Rule));
                ok(GetTimeZoneInformationForYear(Input.wYear, Explicit ? &Request : NULL, &Rule),
                   "Case %lu fixed %u year %u: rule lookup failed: %lu\n", Index, Fixed, Input.wYear, GetLastError());
                ok(Rule.Bias == (UseActive ? Zone.Bias : 0),
                   "Case %lu fixed %u year %u: returned bias %ld\n", Index, Fixed, Input.wYear, Rule.Bias);
                ok((!lstrcmpW(Rule.StandardName, StandardName) && !lstrcmpW(Rule.DaylightName, DaylightName)) == UseActive,
                   "Case %lu fixed %u year %u: unexpected rule names\n", Index, Fixed, Input.wYear);

                ZeroMemory(&Local, sizeof(Local));
                ok(SystemTimeToTzSpecificLocalTimeEx(Explicit ? &Request : NULL, &Input, &Local) &&
                   Local.wHour == (UseActive ? 10 : 12) && Local.wMinute == (UseActive ? 47 : 0),
                   "Case %lu fixed %u year %u: local time %02u:%02u\n", Index, Fixed, Input.wYear, Local.wHour, Local.wMinute);
                ZeroMemory(&Utc, sizeof(Utc));
                ok(TzSpecificLocalTimeToSystemTimeEx(Explicit ? &Request : NULL, &Input, &Utc) &&
                   Utc.wHour == (UseActive ? 13 : 12) && Utc.wMinute == (UseActive ? 13 : 0),
                   "Case %lu fixed %u year %u: UTC time %02u:%02u\n", Index, Fixed, Input.wYear, Utc.wHour, Utc.wMinute);
            }
        }
    }
}

static VOID
CheckRegisteredSetter(VOID)
{
    DYNAMIC_TIME_ZONE_INFORMATION Zone = {0}, Current;
    TIME_ZONE_INFORMATION Annual, Legacy;
    SYSTEMTIME Now;
    FILETIME Before;
    ULONGLONG InterruptBefore;
    DWORD Id;
    BOOL Result;

    lstrcpyW(Zone.TimeZoneKeyName, L"Pacific Standard Time");
    GetLocalTime(&Now);
    Result = GetTimeZoneInformationForYear(Now.wYear, &Zone, &Annual);
    ok(Result, "Pacific time-zone rule for %u failed: %lu\n", Now.wYear, GetLastError());
    if (!Result)
        return;

    Zone.Bias = 37;
    lstrcpyW(Zone.StandardName, L"LiberNT Test Current Standard");
    lstrcpyW(Zone.DaylightName, L"LiberNT Test Current Daylight");
    QueryUnbiasedInterruptTime(&InterruptBefore);
    GetSystemTimeAsFileTime(&Before);
    Result = SetDynamicTimeZoneInformation(&Zone);
    ok(Result, "Setting automatic Pacific time failed: %lu\n", GetLastError());
    if (!Result)
        return;

    Id = GetTimeZoneInformation(&Legacy);
    ok(Id != TIME_ZONE_ID_INVALID, "Getting Pacific time failed: %lu\n", GetLastError());
    if (Id == TIME_ZONE_ID_INVALID)
        return;

    ok(Legacy.Bias == Annual.Bias && Legacy.StandardBias == Annual.StandardBias &&
       Legacy.DaylightBias == Annual.DaylightBias,
       "Pacific time biases were %ld / %ld / %ld\n", Legacy.Bias, Legacy.StandardBias, Legacy.DaylightBias);
    ok(!memcmp(&Legacy.StandardDate, &Annual.StandardDate, sizeof(Legacy.StandardDate)) &&
       !memcmp(&Legacy.DaylightDate, &Annual.DaylightDate, sizeof(Legacy.DaylightDate)),
       "Pacific time transition dates differ from the annual rule\n");
    CheckTimeAfterZone(Annual.Bias + (Id == TIME_ZONE_ID_DAYLIGHT ? Annual.DaylightBias : Annual.StandardBias),
                       FileTimeValue(&Before), InterruptBefore);

    Id = GetDynamicTimeZoneInformation(&Current);
    ok(Id != TIME_ZONE_ID_INVALID, "Getting dynamic Pacific time failed: %lu\n", GetLastError());
    if (Id == TIME_ZONE_ID_INVALID)
        return;

    ok(Current.Bias == Annual.Bias, "Dynamic Pacific bias was %ld, expected %ld\n", Current.Bias, Annual.Bias);
    ok(!lstrcmpW(Current.TimeZoneKeyName, Zone.TimeZoneKeyName), "Dynamic Pacific zone key changed\n");
    ok(!lstrcmpW(Current.StandardName, Zone.StandardName) &&
       !lstrcmpW(Current.DaylightName, Zone.DaylightName), "Dynamic Pacific zone names changed\n");
    ok(!Current.DynamicDaylightTimeDisabled, "Dynamic daylight adjustments were disabled\n");
}

START_TEST(TimeZoneKeepsTime)
{
    DYNAMIC_TIME_ZONE_INFORMATION Original, Current;
    TIME_ZONE_INFORMATION Zone;
    FILETIME Before;
    ULONGLONG InterruptBefore;
    LONG Bias;
    WCHAR FullKey[ARRAYSIZE(Original.TimeZoneKeyName)];
    DWORD Id, Index;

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
    Id = GetDynamicTimeZoneInformation(&Current);
    ok(Id == TIME_ZONE_ID_UNKNOWN, "Legacy zone ID is %lu\n", Id);
    if (Id != TIME_ZONE_ID_INVALID)
    {
        ok(!Current.TimeZoneKeyName[0], "Legacy zone key is %s\n", wine_dbgstr_w(Current.TimeZoneKeyName));
        ok(Current.DynamicDaylightTimeDisabled, "Legacy zone left dynamic daylight enabled\n");
    }

    CheckDynamicZone(L"LiberNT Test Zone Missing", Bias - 30, FALSE);
    CheckDynamicZone(L"", Bias + 30, TRUE);

    for (Index = 0; Index < ARRAYSIZE(FullKey) - 1; ++Index)
        FullKey[Index] = L'x';
    FullKey[Index] = L'\0';
    CheckDynamicZone(FullKey, Bias + 60, FALSE);
    CheckRegisteredRuleLookups();
    CheckRegisteredSetter();

    QueryUnbiasedInterruptTime(&InterruptBefore);
    GetSystemTimeAsFileTime(&Before);
    ok(SetDynamicTimeZoneInformation(&Original), "SetDynamicTimeZoneInformation failed: %lu\n", GetLastError());
    Id = GetTimeZoneInformation(&Zone);
    ok(Id != TIME_ZONE_ID_INVALID, "GetTimeZoneInformation failed: %lu\n", GetLastError());
    CheckTimeAfterZone(Zone.Bias + ((Id == TIME_ZONE_ID_DAYLIGHT) ? Zone.DaylightBias : Zone.StandardBias),
                       FileTimeValue(&Before), InterruptBefore);
}
