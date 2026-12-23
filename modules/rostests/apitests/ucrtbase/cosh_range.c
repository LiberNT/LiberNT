#include <apitest.h>
#include <errno.h>
#include <math.h>

START_TEST(cosh_range)
{
    static const struct
    {
        double Input, Expected;
        float InputF;
        int ExpectedErrno;
    } Cases[] =
    {
        { 0.0, 1.0, 0.0f, -1 },
        { -0.0, 1.0, -0.0f, -1 },
        { 711.0, INFINITY, 90.0f, ERANGE },
        { -711.0, INFINITY, -90.0f, ERANGE },
        { INFINITY, INFINITY, INFINITY, -1 },
        { -INFINITY, INFINITY, -INFINITY, -1 },
    };
    volatile double Large = 710.0;
    volatile float LargeF = 89.0f;
    volatile double NaN = NAN;
    unsigned int Index;
    double Result;
    float ResultF;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        int Error, ErrorF;
        int ExpectedErrnoF = Cases[Index].ExpectedErrno;

#ifdef _M_IX86
        /* The x86 headers define coshf inline over cosh, so a result that overflows only as a float sets no errno */
        if (isfinite(cosh((double)Cases[Index].InputF)))
            ExpectedErrnoF = -1;
#endif

        errno = -1;
        Result = cosh(Cases[Index].Input);
        Error = errno;
        errno = -1;
        ResultF = coshf(Cases[Index].InputF);
        ErrorF = errno;

        ok(Result == Cases[Index].Expected, "cosh case %u returned %.17g\n", Index, Result);
        ok(ResultF == (float)Cases[Index].Expected, "coshf case %u returned %.9g\n", Index, ResultF);
        ok(Error == Cases[Index].ExpectedErrno, "cosh case %u set errno to %d\n", Index, Error);
        ok(ErrorF == ExpectedErrnoF, "coshf case %u set errno to %d\n", Index, ErrorF);
    }

    Result = cosh(Large);
    ok(fabs(Result - 0x1.3e21a464507f9p+1023) <= 0x1p+973, "cosh(710) returned %.17g\n", Result);
    Result = cosh(-Large);
    ok(fabs(Result - 0x1.3e21a464507f9p+1023) <= 0x1p+973, "cosh(-710) returned %.17g\n", Result);
    ResultF = coshf(LargeF);
    ok(fabsf(ResultF - 0x1.51c2ccp+127f) <= 0x1p+106f, "coshf(89) returned %.9g\n", ResultF);
    ResultF = coshf(-LargeF);
    ok(fabsf(ResultF - 0x1.51c2ccp+127f) <= 0x1p+106f, "coshf(-89) returned %.9g\n", ResultF);
    ok(isnan(cosh(NaN)), "cosh did not propagate NaN\n");
    ok(isnan(coshf((float)NaN)), "coshf did not propagate NaN\n");
}
