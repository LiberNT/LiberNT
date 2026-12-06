#include <apitest.h>
#include <float.h>
#include <math.h>

START_TEST(asinh_range)
{
    static const struct
    {
        double Input;
        float InputF;
    } Exact[] =
    {
        { 0.0, 0.0f },
        { -0.0, -0.0f },
        { 0x1p-1074, 0x1p-149f },
        { -0x1p-1074, -0x1p-149f },
        { 0x1p-36, 0x1p-15f },
        { -0x1p-36, -0x1p-15f },
        { INFINITY, INFINITY },
        { -INFINITY, -INFINITY },
    };
    static const double Large = 710.47586007394394;
    static const float LargeF = 89.4159862326283f;
    volatile double NaN = NAN;
    unsigned int Index;
    double Result;
    float ResultF;

    for (Index = 0; Index < ARRAYSIZE(Exact); Index++)
    {
        Result = asinh(Exact[Index].Input);
        ResultF = asinhf(Exact[Index].InputF);

        ok(Result == Exact[Index].Input &&
           !!signbit(Result) == !!signbit(Exact[Index].Input),
           "asinh case %u returned %.17g with sign %d\n", Index, Result, !!signbit(Result));
        ok(ResultF == Exact[Index].InputF &&
           !!signbit(ResultF) == !!signbit(Exact[Index].InputF),
           "asinhf case %u returned %.9g with sign %d\n", Index, ResultF, !!signbit(ResultF));
    }

    Result = asinh(DBL_MAX);
    ok(fabs(Result - Large) <= 0x1p-42, "asinh(DBL_MAX) returned %.17g\n", Result);
    Result = asinh(-DBL_MAX);
    ok(fabs(Result + Large) <= 0x1p-42, "asinh(-DBL_MAX) returned %.17g\n", Result);
    ResultF = asinhf(FLT_MAX);
    ok(fabsf(ResultF - LargeF) <= 0x1p-16f, "asinhf(FLT_MAX) returned %.9g\n", ResultF);
    ResultF = asinhf(-FLT_MAX);
    ok(fabsf(ResultF + LargeF) <= 0x1p-16f, "asinhf(-FLT_MAX) returned %.9g\n", ResultF);
    ok(isnan(asinh(NaN)), "asinh did not propagate NaN\n");
    ok(isnan(asinhf((float)NaN)), "asinhf did not propagate NaN\n");
}
