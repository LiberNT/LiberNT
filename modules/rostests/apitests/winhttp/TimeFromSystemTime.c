/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Convert times with fields outside their range
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windef.h>
#include <winbase.h>
#include <winhttp.h>

START_TEST(TimeFromSystemTime)
{
    static const struct { WORD Month, DayOfWeek; BOOL Valid; } Cases[] =
    {
        { 1, 0, TRUE }, { 12, 6, TRUE }, { 0, 1, FALSE }, { 13, 1, FALSE }, { 200, 200, FALSE },
    };
    WCHAR Text[WINHTTP_TIME_FORMAT_BUFSIZE];
    SYSTEMTIME Time;
    UINT Index;
    BOOL Result;

    for (Index = 0; Index < _countof(Cases); Index++)
    {
        ZeroMemory(&Time, sizeof(Time));
        Time.wYear = 2026;
        Time.wMonth = Cases[Index].Month;
        Time.wDay = 5;
        Time.wDayOfWeek = Cases[Index].DayOfWeek;
        SetLastError(0xdeadbeef);
        Result = WinHttpTimeFromSystemTime(&Time, Text);
        ok(Result == Cases[Index].Valid, "Month %u, day of week %u: result %d\n", Time.wMonth, Time.wDayOfWeek, Result);
        if (!Cases[Index].Valid)
            ok(GetLastError() == ERROR_INVALID_PARAMETER, "Month %u, day of week %u: error %lu\n", Time.wMonth,
               Time.wDayOfWeek, GetLastError());
    }
}
