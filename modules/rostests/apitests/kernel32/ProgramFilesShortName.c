/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the 8.3 name of the Program Files directory on the system volume
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

START_TEST(ProgramFilesShortName)
{
    WCHAR ProgramFiles[MAX_PATH], Short[MAX_PATH], Long[MAX_PATH], Alias[MAX_PATH];
    DWORD Length = sizeof(ProgramFiles);
    LONG Error;

    Error = RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion", L"ProgramFilesDir",
                         RRF_RT_REG_SZ, NULL, ProgramFiles, &Length);
    ok(Error == ERROR_SUCCESS, "RegGetValueW failed %ld\n", Error);
    if (Error != ERROR_SUCCESS || wcslen(ProgramFiles) <= 3)
        return;

    Length = GetShortPathNameW(ProgramFiles, Short, RTL_NUMBER_OF(Short));
    ok(Length == 11, "GetShortPathNameW(%ls) returned %lu, %ls, error %lu\n", ProgramFiles, Length, Short, GetLastError());
    ok(!_wcsnicmp(Short, ProgramFiles, 3) && !wcscmp(Short + 3, L"PROGRA~1"), "short name %ls\n", Short);

    StringCchPrintfW(Alias, RTL_NUMBER_OF(Alias), L"%.3sprogra~1", ProgramFiles);
    Length = GetLongPathNameW(Alias, Long, RTL_NUMBER_OF(Long));
    ok(Length == wcslen(ProgramFiles), "GetLongPathNameW(%ls) returned %lu, error %lu\n", Alias, Length, GetLastError());
    ok(!wcscmp(Long, ProgramFiles), "%ls names %ls, expected %ls\n", Alias, Long, ProgramFiles);
}
