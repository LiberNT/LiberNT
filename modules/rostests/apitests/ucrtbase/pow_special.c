#include <apitest.h>
#include <errno.h>
#include <math.h>

START_TEST(pow_special)
{
    static const struct
    {
        double Base, Exponent, Expected;
        int ExpectedErrno;
    } Cases[] =
    {
        { -0.0, -3.0, -INFINITY, ERANGE },
        { -0.0, -2.0, INFINITY, ERANGE },
        { 0.0, -1.0, INFINITY, ERANGE },
        { -0.0, 3.0, -0.0, -1 },
        { -0.0, 2.0, 0.0, -1 },
        { -2.0, 0.5, NAN, EDOM },
        { NAN, 0.0, 1.0, -1 },
        { 1.0, NAN, 1.0, -1 },
    };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        double Expected = Cases[Index].Expected;
        double Result;
        float ResultF;
        int Error, ErrorF;

        errno = -1;
        Result = pow(Cases[Index].Base, Cases[Index].Exponent);
        Error = errno;
        errno = -1;
        ResultF = powf((float)Cases[Index].Base, (float)Cases[Index].Exponent);
        ErrorF = errno;

        ok(isnan(Expected) ? isnan(Result) : Result == Expected && !!signbit(Result) == !!signbit(Expected),
           "pow case %u returned %.17g with sign %d\n", Index, Result, !!signbit(Result));
        ok(isnan(Expected) ? isnan(ResultF) : ResultF == (float)Expected && !!signbit(ResultF) == !!signbit(Expected),
           "powf case %u returned %.9g with sign %d\n", Index, ResultF, !!signbit(ResultF));
        ok(Error == Cases[Index].ExpectedErrno, "pow case %u set errno to %d\n", Index, Error);
        ok(ErrorF == Cases[Index].ExpectedErrno, "powf case %u set errno to %d\n", Index, ErrorF);
    }
}
