#include <apitest.h>
#include <math.h>

START_TEST(expm1)
{
    static const double Values[] = { 0.0, -0.0, 0x1p-60, -0x1p-60 };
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
}
