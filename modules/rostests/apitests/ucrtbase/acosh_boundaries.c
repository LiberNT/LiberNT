#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <math.h>

START_TEST(acosh_boundaries)
{
    volatile double Unit = 1.0;
    volatile double NaN = NAN;
    double Result;
    float ResultF;
    int Error, ErrorF;

    Result = acosh(Unit);
    ResultF = acoshf((float)Unit);
    ok(Result == 0.0 && !signbit(Result), "acosh(1) returned %.17g\n", Result);
    ok(ResultF == 0.0f && !signbit(ResultF), "acoshf(1) returned %.9g\n", ResultF);

    Result = acosh(Unit + DBL_EPSILON);
    ResultF = acoshf((float)Unit + FLT_EPSILON);
    ok(fabs(Result - 0x1.6a09e667f3bccp-26) <= 0x1p-77,
       "acosh just above 1 returned %.17g\n", Result);
    ok(fabsf(ResultF - 0x1p-11f) <= 0x1p-34f,
       "acoshf just above 1 returned %.9g\n", ResultF);

    errno = -1;
    Result = acosh(Unit - DBL_EPSILON / 2.0);
    Error = errno;
    errno = -1;
    ResultF = acoshf((float)Unit - FLT_EPSILON / 2.0f);
    ErrorF = errno;
    ok(isnan(Result), "acosh just below 1 returned %.17g\n", Result);
    ok(Error == EDOM, "acosh just below 1 set errno to %d, expected EDOM\n", Error);
    ok(isnan(ResultF), "acoshf just below 1 returned %.9g\n", ResultF);
    ok(ErrorF == EDOM, "acoshf just below 1 set errno to %d, expected EDOM\n", ErrorF);

    Result = acosh(DBL_MAX);
    ResultF = acoshf(FLT_MAX);
    ok(fabs(Result - 710.47586007394394) <= 0x1p-42, "acosh(DBL_MAX) returned %.17g\n", Result);
    ok(fabsf(ResultF - 89.4159862326283f) <= 0x1p-16f, "acoshf(FLT_MAX) returned %.9g\n", ResultF);
    ok(isnan(acosh(NaN)), "acosh did not propagate NaN\n");
    ok(isnan(acoshf((float)NaN)), "acoshf did not propagate NaN\n");
}
