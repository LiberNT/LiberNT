/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test plain time-of-day measurement
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <time.h>

#include "time_measure_testlib.h"

START_TEST(time_measure_time)
{
    TIME_MEASURE_BRACKET Bracket;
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
    TimeMeasureBegin(&Bracket);
    Ret32 = _time32(&Out32);
    TimeMeasureEnd(&Bracket);
    Error = errno;
    ok(Ret32 == Out32, "time32 return %ld output %ld\n", (long)Ret32, (long)Out32);
    ok(Error == 7, "time32 errno %d\n", Error);
    ok(Out32 > 0, "time32 value %ld\n", (long)Out32);
    ok(TimeMeasureSecondsInBracket((unsigned long long)(__int64)Ret32, &Bracket),
       "time32 outside reference bracket %ld\n", (long)Ret32);

    errno = 7;
    TimeMeasureBegin(&Bracket);
    Null32 = _time32(NULL);
    TimeMeasureEnd(&Bracket);
    Error = errno;
    ok(Null32 > 0, "time32 null return %ld\n", (long)Null32);
    ok(Error == 7, "time32 null errno %d\n", Error);
    ok(TimeMeasureSecondsInBracket((unsigned long long)(__int64)Null32, &Bracket),
       "time32 null outside reference bracket %ld\n", (long)Null32);

    TimeMeasureBegin(&Bracket);
    Next32 = _time32(NULL);
    TimeMeasureEnd(&Bracket);
    ok(Next32 > 0, "time32 repeat return %ld\n", (long)Next32);
    ok(TimeMeasureSecondsInBracket((unsigned long long)(__int64)Next32, &Bracket),
       "time32 repeat outside reference bracket %ld\n", (long)Next32);

    Out64 = 0x5555555555555555LL;
    errno = 7;
    TimeMeasureBegin(&Bracket);
    Ret64 = _time64(&Out64);
    TimeMeasureEnd(&Bracket);
    Error = errno;
    ok(Ret64 == Out64, "time64 return %lld output %lld\n", (long long)Ret64, (long long)Out64);
    ok(Error == 7, "time64 errno %d\n", Error);
    ok(Out64 > 0, "time64 value %lld\n", (long long)Out64);
    ok(TimeMeasureSecondsInBracket((unsigned long long)Ret64, &Bracket),
       "time64 outside reference bracket %lld\n", (long long)Ret64);

    errno = 7;
    TimeMeasureBegin(&Bracket);
    Null64 = _time64(NULL);
    TimeMeasureEnd(&Bracket);
    Error = errno;
    ok(Null64 > 0, "time64 null return %lld\n", (long long)Null64);
    ok(Error == 7, "time64 null errno %d\n", Error);
    ok(TimeMeasureSecondsInBracket((unsigned long long)Null64, &Bracket),
       "time64 null outside reference bracket %lld\n", (long long)Null64);

    TimeMeasureBegin(&Bracket);
    Next64 = _time64(NULL);
    TimeMeasureEnd(&Bracket);
    ok(Next64 > 0, "time64 repeat return %lld\n", (long long)Next64);
    ok(TimeMeasureSecondsInBracket((unsigned long long)Next64, &Bracket),
       "time64 repeat outside reference bracket %lld\n", (long long)Next64);
}
