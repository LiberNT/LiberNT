/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Validate UTC timestamp conversion behavior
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

static void CheckTm(const char *Prefix, unsigned int Index, const char *Kind,
                    const struct tm *Output, const struct tm *Expected)
{
    ok(Output->tm_sec == Expected->tm_sec, "%s%u %s sec %d expected %d\n", Prefix, Index, Kind, Output->tm_sec, Expected->tm_sec);
    ok(Output->tm_min == Expected->tm_min, "%s%u %s min %d expected %d\n", Prefix, Index, Kind, Output->tm_min, Expected->tm_min);
    ok(Output->tm_hour == Expected->tm_hour, "%s%u %s hour %d expected %d\n", Prefix, Index, Kind, Output->tm_hour, Expected->tm_hour);
    ok(Output->tm_mday == Expected->tm_mday, "%s%u %s mday %d expected %d\n", Prefix, Index, Kind, Output->tm_mday, Expected->tm_mday);
    ok(Output->tm_mon == Expected->tm_mon, "%s%u %s mon %d expected %d\n", Prefix, Index, Kind, Output->tm_mon, Expected->tm_mon);
    ok(Output->tm_year == Expected->tm_year, "%s%u %s year %d expected %d\n", Prefix, Index, Kind, Output->tm_year, Expected->tm_year);
    ok(Output->tm_wday == Expected->tm_wday, "%s%u %s wday %d expected %d\n", Prefix, Index, Kind, Output->tm_wday, Expected->tm_wday);
    ok(Output->tm_yday == Expected->tm_yday, "%s%u %s yday %d expected %d\n", Prefix, Index, Kind, Output->tm_yday, Expected->tm_yday);
    ok(Output->tm_isdst == Expected->tm_isdst, "%s%u %s isdst %d expected %d\n", Prefix, Index, Kind, Output->tm_isdst, Expected->tm_isdst);
}

typedef struct
{
    __time64_t Time;
    int PlainNull;
    int PlainError;
    unsigned int PlainHandlers;
    struct tm Plain;
    errno_t SecureStatus;
    int SecureError;
    unsigned int SecureHandlers;
    struct tm Secure;
} GMTIME_CASE;

static const GMTIME_CASE Cases[] =
{
        {-43201,1,22,0,{-99,-99,-99,-99,-99,-99,-99,-99,-99},22,22,0,{-1,-1,-1,-1,-1,-1,-1,-1,-1}},
        {-43200,0,7,0,{0,0,12,31,11,69,4,364,0},0,7,0,{0,0,12,31,11,69,4,364,0}},
        {-1,0,7,0,{59,59,23,31,11,69,4,364,0},0,7,0,{59,59,23,31,11,69,4,364,0}},
        {0,0,7,0,{0,0,0,1,0,70,4,0,0},0,7,0,{0,0,0,1,0,70,4,0,0}},
        {1,0,7,0,{1,0,0,1,0,70,4,0,0},0,7,0,{1,0,0,1,0,70,4,0,0}},
        {86399,0,7,0,{59,59,23,1,0,70,4,0,0},0,7,0,{59,59,23,1,0,70,4,0,0}},
        {86400,0,7,0,{0,0,0,2,0,70,5,1,0},0,7,0,{0,0,0,2,0,70,5,1,0}},
        {951782400,0,7,0,{0,0,0,29,1,100,2,59,0},0,7,0,{0,0,0,29,1,100,2,59,0}},
        {2147483647,0,7,0,{7,14,3,19,0,138,2,18,0},0,7,0,{7,14,3,19,0,138,2,18,0}},
        {2147483648,0,7,0,{8,14,3,19,0,138,2,18,0},0,7,0,{8,14,3,19,0,138,2,18,0}},
        {32536799999,0,7,0,{59,59,7,19,0,1101,1,18,0},0,7,0,{59,59,7,19,0,1101,1,18,0}},
        {32536850399,0,7,0,{59,59,21,19,0,1101,1,18,0},0,7,0,{59,59,21,19,0,1101,1,18,0}},
        {32536850400,1,22,0,{-99,-99,-99,-99,-99,-99,-99,-99,-99},22,22,0,{-1,-1,-1,-1,-1,-1,-1,-1,-1}},
        {0,1,22,1,{-99,-99,-99,-99,-99,-99,-99,-99,-99},22,22,1,{-1,-1,-1,-1,-1,-1,-1,-1,-1}},
};

START_TEST(gmtime64utc)
{
    unsigned int Index;

    _set_invalid_parameter_handler(CountInvalidParameter);

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        const GMTIME_CASE *Expected = &Cases[Index];
        const __time64_t *Time = Index + 1 == ARRAYSIZE(Cases) ? NULL : &Cases[Index].Time;
        struct tm SecureOut = {0};
        struct tm PlainOut;
        const struct tm *Plain;
        errno_t SecureStatus;
        int SecureError;
        int PlainError;

        errno = 7;
        InvalidParameters = 0;
        Plain = _gmtime64(Time);
        PlainError = errno;
        ok((Plain == NULL) == Expected->PlainNull, "g64%u plain null %d expected %d\n", Index, Plain == NULL, Expected->PlainNull);
        ok(PlainError == Expected->PlainError, "g64%u plain errno %d expected %d\n", Index, PlainError, Expected->PlainError);
        ok(InvalidParameters == Expected->PlainHandlers, "g64%u plain handlers %u expected %u\n", Index, InvalidParameters, Expected->PlainHandlers);
        if (Plain)
        {
            PlainOut = *Plain;
            CheckTm("g64", Index, "plain", &PlainOut, &Expected->Plain);
        }

        errno = 7;
        InvalidParameters = 0;
        SecureStatus = _gmtime64_s(&SecureOut, Time);
        SecureError = errno;
        ok(SecureStatus == Expected->SecureStatus, "g64%u secure status %d expected %d\n", Index, SecureStatus, Expected->SecureStatus);
        ok(SecureError == Expected->SecureError, "g64%u secure errno %d expected %d\n", Index, SecureError, Expected->SecureError);
        ok(InvalidParameters == Expected->SecureHandlers, "g64%u secure handlers %u expected %u\n", Index, InvalidParameters, Expected->SecureHandlers);
        CheckTm("g64", Index, "secure", &SecureOut, &Expected->Secure);
    }
}
