/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Check the last representable UTC second in mkgmtime32
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <time.h>

START_TEST(mkgmtime32)
{
    struct tm Last = {7, 14, 3, 19, 0, 138, -1, -1, -1};
    __time32_t Result = _mkgmtime32(&Last);
    ok(Result == 2147483647, "Last positive timestamp returned %ld\n", (long)Result);
    ok(Last.tm_wday == 2 && Last.tm_yday == 18,
       "Last positive timestamp gave the wrong weekday or day of year\n");

    struct tm TooLate = {8, 14, 3, 19, 0, 138, -1, -1, -1};
    Result = _mkgmtime32(&TooLate);
    ok(Result == -1, "First unrepresentable timestamp returned %ld\n", (long)Result);

    struct tm Epoch = {0, 0, 0, 1, 0, 70, -1, -1, -1};
    Result = _mkgmtime32(&Epoch);
    ok(Result == 0, "Epoch returned %ld\n", (long)Result);
    ok(Epoch.tm_wday == 4 && Epoch.tm_yday == 0, "Epoch gave the wrong weekday or day of year\n");
}
