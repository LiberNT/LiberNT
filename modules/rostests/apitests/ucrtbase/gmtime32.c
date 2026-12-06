/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover the signed 32-bit UTC timestamp limit
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <time.h>

START_TEST(gmtime32)
{
    const __time32_t Last = 2147483647;
    struct tm Output = {0};
    errno_t Status = _gmtime32_s(&Output, &Last);
    ok(Status == 0, "Last positive timestamp returned %d\n", Status);
    ok(Output.tm_year == 138 && Output.tm_mon == 0 && Output.tm_mday == 19,
       "Last positive timestamp gave the wrong UTC date\n");
    ok(Output.tm_hour == 3 && Output.tm_min == 14 && Output.tm_sec == 7,
       "Last positive timestamp gave the wrong UTC time\n");
    ok(Output.tm_wday == 2 && Output.tm_yday == 18 && Output.tm_isdst == 0,
       "Last positive timestamp gave the wrong calendar fields\n");

    const __time32_t Lowest = (-2147483647 - 1);
    Status = _gmtime32_s(&Output, &Lowest);
    ok(Status == EINVAL, "Lowest timestamp returned %d\n", Status);
    ok(Output.tm_sec == -1 && Output.tm_min == -1 && Output.tm_hour == -1 &&
       Output.tm_mday == -1 && Output.tm_mon == -1 && Output.tm_year == -1 &&
       Output.tm_wday == -1 && Output.tm_yday == -1 && Output.tm_isdst == -1,
       "Rejected time did not clear all output fields to -1\n");
}
