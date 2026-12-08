/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test plain timespec measurement validation and output
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <time.h>

static unsigned long long
AbsDiff64(__time64_t Left, __time64_t Right)
{
    return Left >= Right ? (unsigned long long)(Left - Right) : (unsigned long long)(Right - Left);
}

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
    struct _timespec32 Ts32;
    struct _timespec64 Ts64;
    __time32_t Time32;
    __time64_t Time64;
    int Result;
    int Error;

    Ts32.tv_sec = 0;
    Ts32.tv_nsec = -1;
    errno = 7;
    Result = _timespec32_get(&Ts32, TIME_UTC);
    Error = errno;
    Time32 = _time32(NULL);
    ok(Result == TIME_UTC, "ts32 utc result %d\n", Result);
    ok(Error == 7, "ts32 utc errno %d\n", Error);
    ok(Ts32.tv_sec > 0, "ts32 utc sec %ld\n", (long)Ts32.tv_sec);
    ok(AbsDiff64(Ts32.tv_sec, Time32) <= 1, "ts32 utc delta %llu\n", AbsDiff64(Ts32.tv_sec, Time32));
    ok(Ts32.tv_nsec >= 0 && Ts32.tv_nsec < 1000000000, "ts32 utc nsec %ld\n", Ts32.tv_nsec);

    Ts64.tv_sec = 0;
    Ts64.tv_nsec = -1;
    errno = 7;
    Result = _timespec64_get(&Ts64, TIME_UTC);
    Error = errno;
    Time64 = _time64(NULL);
    ok(Result == TIME_UTC, "ts64 utc result %d\n", Result);
    ok(Error == 7, "ts64 utc errno %d\n", Error);
    ok(Ts64.tv_sec > 0, "ts64 utc sec %lld\n", (long long)Ts64.tv_sec);
    ok(AbsDiff64(Ts64.tv_sec, Time64) <= 1, "ts64 utc delta %llu\n", AbsDiff64(Ts64.tv_sec, Time64));
    ok(Ts64.tv_nsec >= 0 && Ts64.tv_nsec < 1000000000, "ts64 utc nsec %ld\n", Ts64.tv_nsec);

    ok(AbsDiff64(Ts32.tv_sec, Ts64.tv_sec) <= 1, "timespec width sec delta %llu\n", AbsDiff64(Ts32.tv_sec, Ts64.tv_sec));

    CheckInvalidBase32(0);
    CheckInvalidBase32(2);
    CheckInvalidBase32(-1);
    CheckInvalidBase64(0);
    CheckInvalidBase64(2);
    CheckInvalidBase64(-1);
}
