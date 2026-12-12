/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test plain millisecond time measurement
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/timeb.h>
#include <time.h>

#include "time_measure_testlib.h"

START_TEST(time_measure_ftime)
{
    TIME_MEASURE_BRACKET Bracket;
    struct __timeb32 Timeb32;
    struct __timeb64 Timeb64;
    unsigned long long Milliseconds32;
    unsigned long long Milliseconds64;
    long TimezoneSeconds = 0x55555555;
    int Error;
    errno_t Status;

    _tzset();
    Status = _get_timezone(&TimezoneSeconds);
    ok(Status == 0, "timezone status %d\n", Status);
    ok(TimezoneSeconds % 60 == 0, "timezone seconds %ld\n", TimezoneSeconds);

    memset(&Timeb32, 0x55, sizeof(Timeb32));
    errno = 7;
    TimeMeasureBegin(&Bracket);
    _ftime32(&Timeb32);
    TimeMeasureEnd(&Bracket);
    Error = errno;
    Milliseconds32 = (unsigned long long)(__int64)Timeb32.time * 1000 + Timeb32.millitm;
    ok(Error == 7, "ftime32 errno %d\n", Error);
    ok(Timeb32.time > 0, "ftime32 time %ld\n", (long)Timeb32.time);
    ok(TimeMeasureMillisecondsInBracket(Milliseconds32, &Bracket),
       "ftime32 outside reference bracket %llu\n", Milliseconds32);
    ok(Timeb32.millitm < 1000, "ftime32 millis %u\n", Timeb32.millitm);
    ok(Timeb32.timezone == TimezoneSeconds / 60, "ftime32 timezone %d expected %ld\n", Timeb32.timezone, TimezoneSeconds / 60);
    ok(Timeb32.dstflag == 0 || Timeb32.dstflag == 1, "ftime32 dst %d\n", Timeb32.dstflag);

    memset(&Timeb64, 0x55, sizeof(Timeb64));
    errno = 7;
    TimeMeasureBegin(&Bracket);
    _ftime64(&Timeb64);
    TimeMeasureEnd(&Bracket);
    Error = errno;
    Milliseconds64 = (unsigned long long)Timeb64.time * 1000 + Timeb64.millitm;
    ok(Error == 7, "ftime64 errno %d\n", Error);
    ok(Timeb64.time > 0, "ftime64 time %lld\n", (long long)Timeb64.time);
    ok(TimeMeasureMillisecondsInBracket(Milliseconds64, &Bracket),
       "ftime64 outside reference bracket %llu\n", Milliseconds64);
    ok(Timeb64.millitm < 1000, "ftime64 millis %u\n", Timeb64.millitm);
    ok(Timeb64.timezone == TimezoneSeconds / 60, "ftime64 timezone %d expected %ld\n", Timeb64.timezone, TimezoneSeconds / 60);
    ok(Timeb64.dstflag == 0 || Timeb64.dstflag == 1, "ftime64 dst %d\n", Timeb64.dstflag);

    ok(Timeb32.timezone == Timeb64.timezone, "ftime timezone width %d/%d\n", Timeb32.timezone, Timeb64.timezone);
    ok(Timeb32.dstflag == Timeb64.dstflag, "ftime dst width %d/%d\n", Timeb32.dstflag, Timeb64.dstflag);
}
