#include <apitest.h>
#include <errno.h>
#include <math.h>

START_TEST(atanh_negative)
{
    static const struct
    {
        double Input, Expected;
        int ExpectedErrno;
    } Cases[] =
    {
        { -0.0, -0.0, -1 },
        { -1.0, -INFINITY, ERANGE },
        { -2.0, NAN, EDOM },
    };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        double Input = Cases[Index].Input;
        double Expected = Cases[Index].Expected;
        double Result;
        float ResultF;
        int Error, ErrorF;

        errno = -1;
        Result = atanh(Input);
        Error = errno;
        errno = -1;
        ResultF = atanhf((float)Input);
        ErrorF = errno;

        ok(isnan(Expected) ? isnan(Result) : Result == Expected && signbit(Result),
           "atanh(%g) returned %g with sign %d\n", Input, Result, !!signbit(Result));
        ok(Error == Cases[Index].ExpectedErrno,
           "atanh(%g) set errno to %d, expected %d\n", Input, Error, Cases[Index].ExpectedErrno);
        ok(isnan(Expected) ? isnan(ResultF) : ResultF == (float)Expected && signbit(ResultF),
           "atanhf(%g) returned %g with sign %d\n", Input, ResultF, !!signbit(ResultF));
        ok(ErrorF == Cases[Index].ExpectedErrno,
           "atanhf(%g) set errno to %d, expected %d\n", Input, ErrorF, Cases[Index].ExpectedErrno);
    }
}
