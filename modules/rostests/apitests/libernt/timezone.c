/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the default time zone LiberNT Setup picks for each region
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <windows.h>
#include <strsafe.h>
#include "../../../../base/setup/libernt/tzdefault.h"

static PCWSTR
RegionTimeZone(
    _In_ PCWSTR LocaleName)
{
    WCHAR Country[3];
    ULONG Index;

    if (!GetLocaleInfoEx(LocaleName, LOCALE_SISO3166CTRYNAME, Country, ARRAYSIZE(Country)))
        return NULL;
    for (Index = 0; Index < ARRAYSIZE(RegionTimeZones); Index++)
    {
        if (!_wcsicmp(RegionTimeZones[Index].Country, Country))
            return RegionTimeZones[Index].TimeZone;
    }
    return NULL;
}

START_TEST(timezone)
{
    static const struct
    {
        PCWSTR Locale;
        PCWSTR TimeZone;
    } Tests[] =
    {
        { L"en-US", L"Pacific Standard Time" },
        { L"es-US", L"Pacific Standard Time" },
        { L"ja-JP", L"Tokyo Standard Time" },
        { L"en-GB", L"GMT Standard Time" },
        { L"en-CA", L"Eastern Standard Time" },
        { L"fr-FR", L"Romance Standard Time" },
        { L"de-DE", L"W. Europe Standard Time" },
        { L"zh-CN", L"China Standard Time" },
        { L"pt-BR", L"E. South America Standard Time" },
        { L"en-AU", L"AUS Eastern Standard Time" },
    };
    WCHAR Path[MAX_PATH];
    PCWSTR TimeZone;
    HKEY Key;
    ULONG Index;
    LONG Error;

    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        TimeZone = RegionTimeZone(Tests[Index].Locale);
        ok(TimeZone && !wcscmp(TimeZone, Tests[Index].TimeZone), "%ls: got %ls, expected %ls\n",
           Tests[Index].Locale, TimeZone ? TimeZone : L"(none)", Tests[Index].TimeZone);
    }

    for (Index = 0; Index < ARRAYSIZE(RegionTimeZones); Index++)
    {
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Time Zones\\%s",
                         RegionTimeZones[Index].TimeZone);
        Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Path, 0, KEY_QUERY_VALUE, &Key);
        ok(Error == ERROR_SUCCESS, "%ls: time zone %ls not installed (%ld)\n", RegionTimeZones[Index].Country,
           RegionTimeZones[Index].TimeZone, Error);
        if (Error == ERROR_SUCCESS)
            RegCloseKey(Key);
    }
}
