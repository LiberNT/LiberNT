/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Years with their own daylight saving rules, asked through advapi32
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef DWORD (WINAPI *PEFFECTIVE_YEARS)(const DYNAMIC_TIME_ZONE_INFORMATION *, LPDWORD, LPDWORD);
typedef DWORD (WINAPI *PENUM_ZONES)(DWORD, PDYNAMIC_TIME_ZONE_INFORMATION);

static
BOOL
ReadYears(
    _In_ PCWSTR Zone,
    _Out_ PDWORD First,
    _Out_ PDWORD Last)
{
    WCHAR Path[256];
    DWORD Size = sizeof(*First);

    *First = *Last = 0;
    StringCchPrintfW(Path, ARRAYSIZE(Path), L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Time Zones\\%s\\Dynamic DST", Zone);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, Path, L"FirstEntry", RRF_RT_REG_DWORD, NULL, First, &Size)) return FALSE;
    Size = sizeof(*Last);
    return !RegGetValueW(HKEY_LOCAL_MACHINE, Path, L"LastEntry", RRF_RT_REG_DWORD, NULL, Last, &Size);
}

START_TEST(TimeZoneEffectiveYears)
{
    DWORD First, Last, StoredFirst, StoredLast, Error, With = 0, Without = 0, i;
    HMODULE Module = GetModuleHandleW(L"advapi32.dll");
    PEFFECTIVE_YEARS EffectiveYears;
    DYNAMIC_TIME_ZONE_INFORMATION Zone;
    PENUM_ZONES EnumZones;
    BOOL Stored;

    EnumZones = (PENUM_ZONES)GetProcAddress(Module, "EnumDynamicTimeZoneInformation");
    EffectiveYears = (PEFFECTIVE_YEARS)GetProcAddress(Module, "GetDynamicTimeZoneInformationEffectiveYears");
    ok(EnumZones != NULL, "EnumDynamicTimeZoneInformation is not exported\n");
    ok(EffectiveYears != NULL, "GetDynamicTimeZoneInformationEffectiveYears is not exported\n");
    if (!EnumZones || !EffectiveYears) return;

    for (i = 0; EnumZones(i, &Zone) == ERROR_SUCCESS; i++)
    {
        Stored = ReadYears(Zone.TimeZoneKeyName, &StoredFirst, &StoredLast);
        First = Last = 0;
        Error = EffectiveYears(&Zone, &First, &Last);
        ok(Error == (Stored ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND), "%S: error %lu\n", Zone.TimeZoneKeyName, Error);
        if (Stored)
        {
            ok(First == StoredFirst && Last == StoredLast, "%S: %lu to %lu, expected %lu to %lu\n", Zone.TimeZoneKeyName,
               First, Last, StoredFirst, StoredLast);
            With++;
        }
        else Without++;
    }
    trace("%lu zones with their own years, %lu without\n", With, Without);
    ok(i != 0, "No time zones\n");

    ZeroMemory(&Zone, sizeof(Zone));
    StringCchCopyW(Zone.TimeZoneKeyName, ARRAYSIZE(Zone.TimeZoneKeyName), L"LiberNT No Such Time Zone");
    Error = EffectiveYears(&Zone, &First, &Last);
    ok(Error == ERROR_FILE_NOT_FOUND, "Unknown zone: error %lu\n", Error);
}
