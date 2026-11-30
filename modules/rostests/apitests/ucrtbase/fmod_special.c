#include <apitest.h>
#include <errno.h>
#include <math.h>

START_TEST(fmod_special)
{
    static const struct
    {
        double Dividend, Divisor, Expected;
        int ExpectedErrno;
    } Cases[] =
    {
        { -4.0, 2.0, -0.0, -1 },
        { 4.0, -2.0, 0.0, -1 },
        { -3.0, INFINITY, -3.0, -1 },
        { 3.0, -INFINITY, 3.0, -1 },
        { INFINITY, 2.0, NAN, EDOM },
        { -INFINITY, 2.0, NAN, EDOM },
        { 1.0, 0.0, NAN, EDOM },
        { -1.0, -0.0, NAN, EDOM },
        { NAN, 1.0, NAN, -1 },
        { 1.0, NAN, NAN, -1 },
    };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        double Expected = Cases[Index].Expected;
        double Result;
        float ResultF;
        int Error, ErrorF;

        errno = -1;
        Result = fmod(Cases[Index].Dividend, Cases[Index].Divisor);
        Error = errno;
        errno = -1;
        ResultF = fmodf((float)Cases[Index].Dividend, (float)Cases[Index].Divisor);
        ErrorF = errno;

        ok(isnan(Expected) ? isnan(Result) : Result == Expected && !!signbit(Result) == !!signbit(Expected),
           "fmod case %u returned %.17g with sign %d\n", Index, Result, !!signbit(Result));
        ok(isnan(Expected) ? isnan(ResultF) : ResultF == (float)Expected && !!signbit(ResultF) == !!signbit(Expected),
           "fmodf case %u returned %.9g with sign %d\n", Index, ResultF, !!signbit(ResultF));
        ok(Error == Cases[Index].ExpectedErrno, "fmod case %u set errno to %d\n", Index, Error);
        ok(ErrorF == Cases[Index].ExpectedErrno, "fmodf case %u set errno to %d\n", Index, ErrorF);
    }
}
