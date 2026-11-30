#include <apitest.h>
#include <float.h>
#include <math.h>

START_TEST(logb)
{
    static const struct
    {
        double Input;
        double Exponent;
        float InputF;
        float ExponentF;
    } Cases[] =
    {
        { -8.0, 3.0, -8.0f, 3.0f },
        { 0x1p-1074, -1074.0, 0x1p-149f, -149.0f },
        { -0x1.8p-1073, -1073.0, -0x1.8p-148f, -148.0f },
        { DBL_MIN, -1022.0, FLT_MIN, -126.0f },
        { DBL_MAX, 1023.0, FLT_MAX, 127.0f },
    };
    static const double Zeros[] = { 0.0, -0.0 };
    unsigned int Index;
    double Result;
    float ResultF;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Result = logb(Cases[Index].Input);
        ResultF = logbf(Cases[Index].InputF);
        ok(Result == Cases[Index].Exponent, "logb case %u returned %.17g, expected %.17g\n",
           Index, Result, Cases[Index].Exponent);
        ok(ResultF == Cases[Index].ExponentF, "logbf case %u returned %.9g, expected %.9g\n",
           Index, ResultF, Cases[Index].ExponentF);
    }

    for (Index = 0; Index < ARRAYSIZE(Zeros); Index++)
    {
        Result = logb(Zeros[Index]);
        ResultF = logbf((float)Zeros[Index]);
        ok(isinf(Result) && signbit(Result), "logb zero case %u returned %.17g\n", Index, Result);
        ok(isinf(ResultF) && signbit(ResultF), "logbf zero case %u returned %.9g\n", Index, ResultF);
    }

    Result = logb(-INFINITY);
    ResultF = logbf(-INFINITY);
    ok(isinf(Result) && !signbit(Result), "logb(-infinity) returned %.17g\n", Result);
    ok(isinf(ResultF) && !signbit(ResultF), "logbf(-infinity) returned %.9g\n", ResultF);
    ok(isnan(logb(NAN)), "logb did not propagate NaN\n");
    ok(isnan(logbf(NAN)), "logbf did not propagate NaN\n");
}
