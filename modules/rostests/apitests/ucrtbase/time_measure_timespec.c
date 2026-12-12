/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test plain timespec measurement validation and output
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <time.h>

#include "time_measure_testlib.h"

static void
CheckInvalidBase32(int Base)
{
    struct _timespec32 Ts;
    int Result;
    int Error;

    Ts.tv_sec = 0x12345678;
    Ts.tv_nsec = 0x23456789;
    errno = 7;
    Result = _timespec32_get(&Ts, Base);
    Error = errno;
    ok(Result == 0, "ts32 invalid base %d result %d\n", Base, Result);
    ok(Error == 7, "ts32 invalid base %d errno %d\n", Base, Error);
    ok(Ts.tv_sec == 0x12345678, "ts32 invalid base %d sec %ld\n", Base, (long)Ts.tv_sec);
    ok(Ts.tv_nsec == 0x23456789, "ts32 invalid base %d nsec %ld\n", Base, Ts.tv_nsec);
}

static void
CheckInvalidBase64(int Base)
{
    struct _timespec64 Ts;
    int Result;
    int Error;

    Ts.tv_sec = 0x123456789abcdef0LL;
    Ts.tv_nsec = 0x23456789;
    errno = 7;
    Result = _timespec64_get(&Ts, Base);
    Error = errno;
    ok(Result == 0, "ts64 invalid base %d result %d\n", Base, Result);
    ok(Error == 7, "ts64 invalid base %d errno %d\n", Base, Error);
    ok(Ts.tv_sec == 0x123456789abcdef0LL, "ts64 invalid base %d sec %lld\n", Base, (long long)Ts.tv_sec);
    ok(Ts.tv_nsec == 0x23456789, "ts64 invalid base %d nsec %ld\n", Base, Ts.tv_nsec);
}

START_TEST(time_measure_timespec)
{
    TIME_MEASURE_BRACKET Bracket;
    struct _timespec32 Ts32;
    struct _timespec64 Ts64;
    unsigned long long Milliseconds32;
    unsigned long long Milliseconds64;
    int Result;
    int Error;

    Ts32.tv_sec = 0;
    Ts32.tv_nsec = -1;
    errno = 7;
    TimeMeasureBegin(&Bracket);
    Result = _timespec32_get(&Ts32, TIME_UTC);
    TimeMeasureEnd(&Bracket);
    Error = errno;
    Milliseconds32 = (unsigned long long)(__int64)Ts32.tv_sec * 1000 + (unsigned long long)Ts32.tv_nsec / 1000000;
    ok(Result == TIME_UTC, "ts32 utc result %d\n", Result);
    ok(Error == 7, "ts32 utc errno %d\n", Error);
    ok(Ts32.tv_sec > 0, "ts32 utc sec %ld\n", (long)Ts32.tv_sec);
    ok(TimeMeasureMillisecondsInBracket(Milliseconds32, &Bracket),
       "ts32 utc outside reference bracket %llu\n", Milliseconds32);
    ok(Ts32.tv_nsec >= 0 && Ts32.tv_nsec < 1000000000, "ts32 utc nsec %ld\n", Ts32.tv_nsec);

    Ts64.tv_sec = 0;
    Ts64.tv_nsec = -1;
    errno = 7;
    TimeMeasureBegin(&Bracket);
    Result = _timespec64_get(&Ts64, TIME_UTC);
    TimeMeasureEnd(&Bracket);
    Error = errno;
    Milliseconds64 = (unsigned long long)Ts64.tv_sec * 1000 + (unsigned long long)Ts64.tv_nsec / 1000000;
    ok(Result == TIME_UTC, "ts64 utc result %d\n", Result);
    ok(Error == 7, "ts64 utc errno %d\n", Error);
    ok(Ts64.tv_sec > 0, "ts64 utc sec %lld\n", (long long)Ts64.tv_sec);
    ok(TimeMeasureMillisecondsInBracket(Milliseconds64, &Bracket),
       "ts64 utc outside reference bracket %llu\n", Milliseconds64);
    ok(Ts64.tv_nsec >= 0 && Ts64.tv_nsec < 1000000000, "ts64 utc nsec %ld\n", Ts64.tv_nsec);

    CheckInvalidBase32(0);
    CheckInvalidBase32(2);
    CheckInvalidBase32(-1);
    CheckInvalidBase64(0);
    CheckInvalidBase64(2);
    CheckInvalidBase64(-1);
}
