/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Validate UTC calendar normalization behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <time.h>

static unsigned InvalidParameters;

static void __cdecl
CountInvalidParameter(const wchar_t *Expression, const wchar_t *Function,
                      const wchar_t *File, unsigned Line, uintptr_t Reserved)
{
    ++InvalidParameters;
}

#define TM(sec, min, hour, mday, mon, year) {sec, min, hour, mday, mon, year, -1, -1, 0}

static void CheckTm(const char *Prefix, unsigned int Index, const struct tm *Output,
                    const struct tm *Expected)
{
    ok(Output->tm_sec == Expected->tm_sec, "%s%u sec %d expected %d\n", Prefix, Index, Output->tm_sec, Expected->tm_sec);
    ok(Output->tm_min == Expected->tm_min, "%s%u min %d expected %d\n", Prefix, Index, Output->tm_min, Expected->tm_min);
    ok(Output->tm_hour == Expected->tm_hour, "%s%u hour %d expected %d\n", Prefix, Index, Output->tm_hour, Expected->tm_hour);
    ok(Output->tm_mday == Expected->tm_mday, "%s%u mday %d expected %d\n", Prefix, Index, Output->tm_mday, Expected->tm_mday);
    ok(Output->tm_mon == Expected->tm_mon, "%s%u mon %d expected %d\n", Prefix, Index, Output->tm_mon, Expected->tm_mon);
    ok(Output->tm_year == Expected->tm_year, "%s%u year %d expected %d\n", Prefix, Index, Output->tm_year, Expected->tm_year);
    ok(Output->tm_wday == Expected->tm_wday, "%s%u wday %d expected %d\n", Prefix, Index, Output->tm_wday, Expected->tm_wday);
    ok(Output->tm_yday == Expected->tm_yday, "%s%u yday %d expected %d\n", Prefix, Index, Output->tm_yday, Expected->tm_yday);
    ok(Output->tm_isdst == Expected->tm_isdst, "%s%u isdst %d expected %d\n", Prefix, Index, Output->tm_isdst, Expected->tm_isdst);
}

typedef struct
{
    __time64_t Result;
    int Error;
    unsigned int Handlers;
    struct tm Output;
} MKGMTIME_EXPECTED;

static const struct tm Inputs[] =
{
        TM(0, 0, 0, 1, 0, 70),
        TM(59, 59, 23, 31, 11, 69),
        TM(0, 0, 12, 31, 11, 69),
        TM(59, 59, 11, 31, 11, 69),
        TM(0, 0, 0, 1, 0, 68),
        TM(0, 0, 0, 1, 0, 69),
        TM(7, 14, 3, 19, 0, 138),
        TM(8, 14, 3, 19, 0, 138),
        TM(59, 59, 23, 31, 11, 137),
        TM(0, 0, 0, 32, 0, 100),
        TM(0, 0, 0, 1, 12, 100),
        TM(0, 0, 0, 1, -1, 100),
        TM(0, 0, 0, 0, 2, 100),
        TM(60, 60, 24, 1, 0, 100),
        TM(-1, -1, -1, 1, 0, 100),
        TM(0, 0, 0, 29, 1, 119),
        TM(0, 0, 0, 29, 1, 120),
        TM(0, 0, 0, 1, 0, 139),
        TM(0, 0, 0, 1, 0, 140),
        TM(59, 59, 21, 19, 0, 1101),
        TM(0, 0, 22, 19, 0, 1101),
        TM(0, 0, 0, 1, 0, 1101),
        TM(0, 0, 0, 1, 0, 1102),
        TM(59, 59, 23, 31, 11, 1101)
};

static const MKGMTIME_EXPECTED Expected[] =
{
        {0,7,0,{0,0,0,1,0,70,4,0,0}},
        {-1,7,0,{59,59,23,31,11,69,4,364,0}},
        {-43200,7,0,{0,0,12,31,11,69,4,364,0}},
        {-1,22,0,{59,59,11,31,11,69,-1,-1,0}},
        {-1,22,0,{0,0,0,1,0,68,-1,-1,0}},
        {-1,22,0,{0,0,0,1,0,69,-1,-1,0}},
        {2147483647,7,0,{7,14,3,19,0,138,2,18,0}},
        {2147483648,7,0,{8,14,3,19,0,138,2,18,0}},
        {2145916799,7,0,{59,59,23,31,11,137,4,364,0}},
        {949363200,7,0,{0,0,0,1,1,100,2,31,0}},
        {978307200,7,0,{0,0,0,1,0,101,1,0,0}},
        {944006400,7,0,{0,0,0,1,11,99,3,334,0}},
        {951782400,7,0,{0,0,0,29,1,100,2,59,0}},
        {946774860,7,0,{0,1,1,2,0,100,0,1,0}},
        {946681139,7,0,{59,58,22,31,11,99,5,364,0}},
        {1551398400,7,0,{0,0,0,1,2,119,5,59,0}},
        {1582934400,7,0,{0,0,0,29,1,120,6,59,0}},
        {2177452800,7,0,{0,0,0,1,0,139,6,0,0}},
        {2208988800,7,0,{0,0,0,1,0,140,0,0,0}},
        {32536850399,7,0,{59,59,21,19,0,1101,1,18,0}},
        {-1,22,0,{0,0,22,19,0,1101,-1,-1,0}},
        {32535216000,7,0,{0,0,0,1,0,1101,4,0,0}},
        {-1,22,0,{0,0,0,1,0,1102,-1,-1,0}},
        {-1,22,0,{59,59,23,31,11,1101,-1,-1,0}},
        {-1,22,1,{-99,-99,-99,-99,-99,-99,-99,-99,-99}},
};

START_TEST(mkgmtime64)
{
    unsigned int Index;

    _set_invalid_parameter_handler(CountInvalidParameter);

    for (Index = 0; Index < ARRAYSIZE(Inputs); ++Index)
    {
        const MKGMTIME_EXPECTED *Expect = &Expected[Index];
        struct tm Output = Inputs[Index];
        __time64_t Result;
        int Error;

        errno = 7;
        InvalidParameters = 0;
        Result = _mkgmtime64(&Output);
        Error = errno;
        ok(Result == Expect->Result, "m64%u result %I64d expected %I64d\n", Index, Result, Expect->Result);
        ok(Error == Expect->Error, "m64%u errno %d expected %d\n", Index, Error, Expect->Error);
        ok(InvalidParameters == Expect->Handlers, "m64%u handlers %u expected %u\n", Index, InvalidParameters, Expect->Handlers);
        CheckTm("m64", Index, &Output, &Expect->Output);
    }

    {
        const MKGMTIME_EXPECTED *Expect = &Expected[ARRAYSIZE(Expected) - 1];
        __time64_t Result;
        int Error;

        errno = 7;
        InvalidParameters = 0;
        Result = _mkgmtime64(NULL);
        Error = errno;
        ok(Result == Expect->Result, "m64null result %I64d expected %I64d\n", Result, Expect->Result);
        ok(Error == Expect->Error, "m64null errno %d expected %d\n", Error, Expect->Error);
        ok(InvalidParameters == Expect->Handlers, "m64null handlers %u expected %u\n", InvalidParameters, Expect->Handlers);
    }
}
