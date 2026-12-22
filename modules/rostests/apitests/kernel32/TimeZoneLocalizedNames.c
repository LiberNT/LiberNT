/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test localized names of the active Tokyo time zone
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static VOID
CheckNames(PCSTR Function, PCWSTR Standard, PCWSTR Daylight,
           PCWSTR ExpectedStandard, PCWSTR ExpectedDaylight)
{
    ok(!lstrcmpW(Standard, ExpectedStandard), "%s returned standard name %s, expected %s\n",
       Function, wine_dbgstr_w(Standard), wine_dbgstr_w(ExpectedStandard));
    ok(!lstrcmpW(Daylight, ExpectedDaylight), "%s returned daylight name %s, expected %s\n",
       Function, wine_dbgstr_w(Daylight), wine_dbgstr_w(ExpectedDaylight));
}

START_TEST(TimeZoneLocalizedNames)
{
    static const WCHAR TokyoKey[] = L"Tokyo Standard Time";
    static const WCHAR TokyoStandardJapanese[] = L"\x6771\x4eac (\x6a19\x6e96\x6642)";
    static const WCHAR TokyoDaylightJapanese[] = L"\x6771\x4eac (\x590f\x6642\x9593)";
    DYNAMIC_TIME_ZONE_INFORMATION Dynamic;
    TIME_ZONE_INFORMATION Legacy;
    PCWSTR Standard, Daylight;
    DWORD Status;
    LANGID Language;

    Status = GetDynamicTimeZoneInformation(&Dynamic);
    ok(Status != TIME_ZONE_ID_INVALID, "GetDynamicTimeZoneInformation failed: %lu\n", GetLastError());
    if (Status == TIME_ZONE_ID_INVALID)
        return;
    if (lstrcmpW(Dynamic.TimeZoneKeyName, TokyoKey))
    {
        skip("The Tokyo time zone is inactive: %s\n", wine_dbgstr_w(Dynamic.TimeZoneKeyName));
        return;
    }

    Language = GetUserDefaultUILanguage();
    trace("Tokyo time zone, user UI %04x, thread UI %04x\n", Language, GetThreadUILanguage());
    switch (PRIMARYLANGID(Language))
    {
        case LANG_JAPANESE:
            Standard = TokyoStandardJapanese;
            Daylight = TokyoDaylightJapanese;
            break;
        case LANG_ENGLISH:
            Standard = TokyoKey;
            Daylight = L"Tokyo Daylight Time";
            break;
        default:
            skip("Expected Tokyo names are unavailable for UI language %04x\n", Language);
            return;
    }

    ok(Status == TIME_ZONE_ID_UNKNOWN, "Dynamic Tokyo status is %lu\n", Status);
    ok(Dynamic.Bias == -540, "Dynamic Tokyo bias is %ld\n", Dynamic.Bias);
    CheckNames("GetDynamicTimeZoneInformation", Dynamic.StandardName, Dynamic.DaylightName,
               Standard, Daylight);

    Status = GetTimeZoneInformation(&Legacy);
    ok(Status == TIME_ZONE_ID_UNKNOWN, "Legacy Tokyo status is %lu\n", Status);
    if (Status == TIME_ZONE_ID_INVALID)
        return;
    ok(Legacy.Bias == -540, "Legacy Tokyo bias is %ld\n", Legacy.Bias);
    CheckNames("GetTimeZoneInformation", Legacy.StandardName, Legacy.DaylightName, Standard, Daylight);
}
