#include <apitest.h>
#include <math.h>

START_TEST(expm1)
{
    static const double Values[] = { 0.0, -0.0, 0x1p-60, -0x1p-60 };
    static const struct
    {
        double Input;
        double Expected;
    } Limits[] =
    {
        { -128.0, -1.0 },
        { -INFINITY, -1.0 },
        { INFINITY, INFINITY },
    };
    volatile double NaN = NAN;
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Values); Index++)
    {
        volatile double Input = Values[Index];
        volatile float InputF = (float)Values[Index];
        double Result = expm1(Input);
        float ResultF = expm1f(InputF);

        ok(Result == Input && (!signbit(Result) == !signbit(Input)),
           "expm1 returned %.17g for %.17g, expected the input with the same sign\n", Result, Input);
        ok(ResultF == InputF && (!signbit(ResultF) == !signbit(InputF)),
           "expm1f returned %.9g for %.9g, expected the input with the same sign\n", ResultF, InputF);
    }

    for (Index = 0; Index < ARRAYSIZE(Limits); Index++)
    {
        volatile double Input = Limits[Index].Input;
        volatile float InputF = (float)Input;
        double Result = expm1(Input);
        float ResultF = expm1f(InputF);

        ok(Result == Limits[Index].Expected,
           "expm1 returned %.17g for %.17g, expected %.17g\n", Result, Input, Limits[Index].Expected);
        ok(ResultF == (float)Limits[Index].Expected,
           "expm1f returned %.9g for %.9g, expected %.9g\n", ResultF, InputF, Limits[Index].Expected);
    }

    ok(isnan(expm1(NaN)), "expm1 did not propagate NaN\n");
    ok(isnan(expm1f((float)NaN)), "expm1f did not propagate NaN\n");
}
