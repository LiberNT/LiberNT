/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover UTC calendar normalization in mkgmtime64
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <time.h>

START_TEST(mkgmtime64)
{
    static const struct
    {
        struct tm Input;
        struct tm Normalized;
        __time64_t Timestamp;
    } Cases[] =
    {
        {{0, 0, 0, 32, 11, 99, -1, -1, -1}, {0, 0, 0, 1, 0, 100, 6, 0, 0}, 946684800},
        {{0, 0, 0, 29, 1, 119, -1, -1, -1}, {0, 0, 0, 1, 2, 119, 5, 59, 0}, 1551398400},
        {{60, 14, 3, 19, 0, 138, -1, -1, -1}, {0, 15, 3, 19, 0, 138, 2, 18, 0}, 2147483700LL},
    };

    for (unsigned int i = 0; i < _countof(Cases); ++i)
    {
        struct tm Output = Cases[i].Input;
        const struct tm *Expected = &Cases[i].Normalized;
        __time64_t Timestamp = _mkgmtime64(&Output);
        ok(Timestamp == Cases[i].Timestamp, "Case %u: returned %I64d\n", i, Timestamp);
        ok(Output.tm_year == Expected->tm_year && Output.tm_mon == Expected->tm_mon &&
           Output.tm_mday == Expected->tm_mday, "Case %u: wrong normalized date\n", i);
        ok(Output.tm_hour == Expected->tm_hour && Output.tm_min == Expected->tm_min &&
           Output.tm_sec == Expected->tm_sec, "Case %u: wrong normalized time\n", i);
        ok(Output.tm_wday == Expected->tm_wday && Output.tm_yday == Expected->tm_yday,
           "Case %u: wrong normalized weekday or day of year\n", i);
    }
}
