/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Check UTC decomposition across the 32-bit boundary
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <time.h>

START_TEST(gmtime64utc)
{
    static const struct
    {
        __time64_t Timestamp;
        struct tm Expected;
    } Cases[] =
    {
        {0, {0, 0, 0, 1, 0, 70, 4, 0, 0}},
        {951782400, {0, 0, 0, 29, 1, 100, 2, 59, 0}},
        {2147483648LL, {8, 14, 3, 19, 0, 138, 2, 18, 0}},
    };

    for (unsigned int i = 0; i < _countof(Cases); ++i)
    {
        struct tm Output = {0};
        const struct tm *Expected = &Cases[i].Expected;
        errno_t Status = _gmtime64_s(&Output, &Cases[i].Timestamp);
        ok(Status == 0, "Case %u: returned %d\n", i, Status);
        ok(Output.tm_year == Expected->tm_year && Output.tm_mon == Expected->tm_mon &&
           Output.tm_mday == Expected->tm_mday, "Case %u: wrong UTC date\n", i);
        ok(Output.tm_hour == Expected->tm_hour && Output.tm_min == Expected->tm_min &&
           Output.tm_sec == Expected->tm_sec, "Case %u: wrong UTC time\n", i);
        ok(Output.tm_wday == Expected->tm_wday && Output.tm_yday == Expected->tm_yday &&
           Output.tm_isdst == 0, "Case %u: wrong weekday, day of year or DST flag\n", i);
    }
}
