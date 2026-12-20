#include <apitest.h>
#include <math.h>

START_TEST(atan2_quadrants)
{
    static const struct
    {
        double Y, X, Expected;
    } Cases[] =
    {
        { 0.0, 0.0, 0.0 },
        { -0.0, 0.0, -0.0 },
        { 0.0, -0.0, 0x1.921fb54442d18p+1 },
        { -0.0, -0.0, -0x1.921fb54442d18p+1 },
        { 1.0, 0.0, 0x1.921fb54442d18p+0 },
        { -1.0, 0.0, -0x1.921fb54442d18p+0 },
        { INFINITY, INFINITY, 0x1.921fb54442d18p-1 },
        { -INFINITY, INFINITY, -0x1.921fb54442d18p-1 },
        { INFINITY, -INFINITY, 0x1.2d97c7f3321d2p+1 },
        { -INFINITY, -INFINITY, -0x1.2d97c7f3321d2p+1 },
        { 1.0, INFINITY, 0.0 },
        { -1.0, INFINITY, -0.0 },
    };
    volatile double NaN = NAN;
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        double Expected = Cases[Index].Expected;
        double Result = atan2(Cases[Index].Y, Cases[Index].X);
        float ResultF = atan2f((float)Cases[Index].Y, (float)Cases[Index].X);

        ok(Result == Expected && !!signbit(Result) == !!signbit(Expected),
           "atan2 case %u returned %.17g with sign %d\n", Index, Result, !!signbit(Result));
        ok(ResultF == (float)Expected && !!signbit(ResultF) == !!signbit(Expected),
           "atan2f case %u returned %.9g with sign %d\n", Index, ResultF, !!signbit(ResultF));
    }

    ok(isnan(atan2(NaN, 1.0)), "atan2 did not propagate a NaN ordinate\n");
    ok(isnan(atan2(1.0, NaN)), "atan2 did not propagate a NaN abscissa\n");
    ok(isnan(atan2f((float)NaN, 1.0f)), "atan2f did not propagate a NaN ordinate\n");
    ok(isnan(atan2f(1.0f, (float)NaN)), "atan2f did not propagate a NaN abscissa\n");
}
