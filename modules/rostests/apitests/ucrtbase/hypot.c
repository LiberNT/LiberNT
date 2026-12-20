#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <math.h>

START_TEST(hypot)
{
    static const struct
    {
        double X;
        double Y;
        double Expected;
    } Cases[] = {
        { -3.0, 4.0, 5.0 },
        { 0.0, -0.0, 0.0 },
        { 0x1.8p1021, 0x1p1022, 0x1.4p1022 },
        { 0x3p-1074, 0x4p-1074, 0x5p-1074 },
        { DBL_MAX, 1.0, DBL_MAX },
    };
    volatile double Max = DBL_MAX;
    double Result;
    unsigned int Index;
    int Error;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        volatile double X = Cases[Index].X;
        volatile double Y = Cases[Index].Y;

        Result = hypot(X, Y);
        ok(Result == Cases[Index].Expected && !signbit(Result),
           "hypot(%.17g, %.17g) returned %.17g, expected %.17g\n",
           X, Y, Result, Cases[Index].Expected);
    }

    errno = 0;
    Result = hypot(Max, Max);
    Error = errno;
    ok(isinf(Result) && !signbit(Result), "hypot(DBL_MAX, DBL_MAX) returned %g\n", Result);
    ok(Error == ERANGE, "hypot(DBL_MAX, DBL_MAX) set errno to %d, expected %d\n", Error, ERANGE);
}
