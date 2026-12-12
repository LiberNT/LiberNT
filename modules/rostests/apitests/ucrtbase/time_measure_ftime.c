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

static unsigned long long
AbsDiff64(__time64_t Left, __time64_t Right)
{
    return Left >= Right ? (unsigned long long)(Left - Right) : (unsigned long long)(Right - Left);
}

START_TEST(time_measure_ftime)
{
    struct __timeb32 Timeb32;
    struct __timeb64 Timeb64;
    __time32_t Time32;
    __time64_t Time64;
    long TimezoneSeconds = 0x55555555;
    int Error;
    errno_t Status;

    _tzset();
    Status = _get_timezone(&TimezoneSeconds);
    ok(Status == 0, "timezone status %d\n", Status);
    ok(TimezoneSeconds % 60 == 0, "timezone seconds %ld\n", TimezoneSeconds);

    memset(&Timeb32, 0x55, sizeof(Timeb32));
    errno = 7;
    _ftime32(&Timeb32);
    Error = errno;
    Time32 = _time32(NULL);
    ok(Error == 7, "ftime32 errno %d\n", Error);
    ok(Timeb32.time > 0, "ftime32 time %ld\n", (long)Timeb32.time);
    ok(AbsDiff64(Timeb32.time, Time32) <= 1, "ftime32 time delta %llu\n", AbsDiff64(Timeb32.time, Time32));
    ok(Timeb32.millitm < 1000, "ftime32 millis %u\n", Timeb32.millitm);
    ok(Timeb32.timezone == TimezoneSeconds / 60, "ftime32 timezone %d expected %ld\n", Timeb32.timezone, TimezoneSeconds / 60);
    ok(Timeb32.dstflag == 0 || Timeb32.dstflag == 1, "ftime32 dst %d\n", Timeb32.dstflag);

    memset(&Timeb64, 0x55, sizeof(Timeb64));
    errno = 7;
    _ftime64(&Timeb64);
    Error = errno;
    Time64 = _time64(NULL);
    ok(Error == 7, "ftime64 errno %d\n", Error);
    ok(Timeb64.time > 0, "ftime64 time %lld\n", (long long)Timeb64.time);
    ok(AbsDiff64(Timeb64.time, Time64) <= 1, "ftime64 time delta %llu\n", AbsDiff64(Timeb64.time, Time64));
    ok(Timeb64.millitm < 1000, "ftime64 millis %u\n", Timeb64.millitm);
    ok(Timeb64.timezone == TimezoneSeconds / 60, "ftime64 timezone %d expected %ld\n", Timeb64.timezone, TimezoneSeconds / 60);
    ok(Timeb64.dstflag == 0 || Timeb64.dstflag == 1, "ftime64 dst %d\n", Timeb64.dstflag);

    ok(AbsDiff64(Timeb32.time, Timeb64.time) <= 1, "ftime width time delta %llu\n", AbsDiff64(Timeb32.time, Timeb64.time));
    ok(Timeb32.timezone == Timeb64.timezone, "ftime timezone width %d/%d\n", Timeb32.timezone, Timeb64.timezone);
    ok(Timeb32.dstflag == Timeb64.dstflag, "ftime dst width %d/%d\n", Timeb32.dstflag, Timeb64.dstflag);
}
