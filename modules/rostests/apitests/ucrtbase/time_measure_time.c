/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test plain time-of-day measurement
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

static unsigned long
AbsDiff32(__time32_t Left, __time32_t Right)
{
    return Left >= Right ? (unsigned long)(Left - Right) : (unsigned long)(Right - Left);
}

START_TEST(time_measure_time)
{
    __time32_t Out32;
    __time32_t Ret32;
    __time32_t Null32;
    __time32_t Next32;
    __time64_t Out64;
    __time64_t Ret64;
    __time64_t Null64;
    __time64_t Next64;
    int Error;

    Out32 = 0x55555555;
    errno = 7;
    Ret32 = _time32(&Out32);
    Error = errno;
    ok(Ret32 == Out32, "time32 return %ld output %ld\n", (long)Ret32, (long)Out32);
    ok(Error == 7, "time32 errno %d\n", Error);
    ok(Out32 > 0, "time32 value %ld\n", (long)Out32);

    errno = 7;
    Null32 = _time32(NULL);
    Error = errno;
    ok(Null32 > 0, "time32 null return %ld\n", (long)Null32);
    ok(Error == 7, "time32 null errno %d\n", Error);
    ok(AbsDiff32(Null32, Ret32) <= 1, "time32 null delta %lu\n", AbsDiff32(Null32, Ret32));

    Next32 = _time32(NULL);
    ok(Next32 >= Null32, "time32 order %ld then %ld\n", (long)Null32, (long)Next32);
    ok(AbsDiff32(Next32, Null32) <= 1, "time32 repeat delta %lu\n", AbsDiff32(Next32, Null32));

    Out64 = 0x5555555555555555LL;
    errno = 7;
    Ret64 = _time64(&Out64);
    Error = errno;
    ok(Ret64 == Out64, "time64 return %lld output %lld\n", (long long)Ret64, (long long)Out64);
    ok(Error == 7, "time64 errno %d\n", Error);
    ok(Out64 > 0, "time64 value %lld\n", (long long)Out64);

    errno = 7;
    Null64 = _time64(NULL);
    Error = errno;
    ok(Null64 > 0, "time64 null return %lld\n", (long long)Null64);
    ok(Error == 7, "time64 null errno %d\n", Error);
    ok(AbsDiff64(Null64, Ret64) <= 1, "time64 null delta %llu\n", AbsDiff64(Null64, Ret64));

    Next64 = _time64(NULL);
    ok(Next64 >= Null64, "time64 order %lld then %lld\n", (long long)Null64, (long long)Next64);
    ok(AbsDiff64(Next64, Null64) <= 1, "time64 repeat delta %llu\n", AbsDiff64(Next64, Null64));

    ok(AbsDiff64(Null64, Null32) <= 1, "time width delta %llu\n", AbsDiff64(Null64, Null32));
    ok(AbsDiff64(Next64, Next32) <= 1, "time repeat width delta %llu\n", AbsDiff64(Next64, Next32));
}
