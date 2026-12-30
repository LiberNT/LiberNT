/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check Pacific time after changing the daylight saving preference
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static VOID
CheckPacificRules(PCSTR Api, LONG Bias, LONG DaylightBias, WORD DaylightMonth,
                  WORD StandardMonth, PCWSTR StandardName, PCWSTR DaylightName, BOOL Disabled)
{
    ok(Bias == 480, "%s returned base bias %ld\n", Api, Bias);
    ok(DaylightBias == (Disabled ? 0 : -60), "%s returned daylight bias %ld\n", Api, DaylightBias);
    ok(DaylightMonth == (Disabled ? 0 : 3) && StandardMonth == (Disabled ? 0 : 11),
       "%s returned transition months %u and %u\n", Api, DaylightMonth, StandardMonth);
    ok((lstrcmpW(StandardName, DaylightName) == 0) == Disabled,
       "%s returned standard name %s and daylight name %s\n",
       Api, wine_dbgstr_w(StandardName), wine_dbgstr_w(DaylightName));
}

START_TEST(TimeZonePanelDisabledDst)
{
    DYNAMIC_TIME_ZONE_INFORMATION Dynamic = { 0 };
    TIME_ZONE_INFORMATION Legacy = { 0 };
    WCHAR State[2];
    BOOL Disabled;
    DWORD Result;

    if (GetEnvironmentVariableW(L"LIBERNT_TEST_DST_DISABLED", State, ARRAYSIZE(State)) != 1 ||
        (State[0] != L'0' && State[0] != L'1'))
    {
        skip("Set LIBERNT_TEST_DST_DISABLED after selecting the Pacific zone and its daylight saving preference\n");
        return;
    }
    Disabled = State[0] == L'1';
    Result = GetDynamicTimeZoneInformation(&Dynamic);
    ok(Result != TIME_ZONE_ID_INVALID, "GetDynamicTimeZoneInformation failed: %lu\n", GetLastError());
    ok(!lstrcmpW(Dynamic.TimeZoneKeyName, L"Pacific Standard Time"),
       "Current time zone key is %s\n", wine_dbgstr_w(Dynamic.TimeZoneKeyName));
    ok(!!Dynamic.DynamicDaylightTimeDisabled == Disabled,
       "GetDynamicTimeZoneInformation returned disabled flag %u\n", Dynamic.DynamicDaylightTimeDisabled);
    CheckPacificRules("GetDynamicTimeZoneInformation", Dynamic.Bias, Dynamic.DaylightBias,
                      Dynamic.DaylightDate.wMonth, Dynamic.StandardDate.wMonth,
                      Dynamic.StandardName, Dynamic.DaylightName, Disabled);

    Result = GetTimeZoneInformation(&Legacy);
    ok(Result != TIME_ZONE_ID_INVALID, "GetTimeZoneInformation failed: %lu\n", GetLastError());
    CheckPacificRules("GetTimeZoneInformation", Legacy.Bias, Legacy.DaylightBias,
                      Legacy.DaylightDate.wMonth, Legacy.StandardDate.wMonth,
                      Legacy.StandardName, Legacy.DaylightName, Disabled);
}
