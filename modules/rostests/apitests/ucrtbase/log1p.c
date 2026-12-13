#include <apitest.h>
#include <math.h>

START_TEST(log1p)
{
    static const double Values[] = { 0.0, -0.0, 0x1p-60, -0x1p-60 };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Values); Index++)
    {
        volatile double Input = Values[Index];
        volatile float InputF = (float)Values[Index];
        double Result = log1p(Input);
        float ResultF = log1pf(InputF);

        ok(Result == Input && (!signbit(Result) == !signbit(Input)),
           "log1p returned %.17g for %.17g, expected the input with the same sign\n", Result, Input);
        ok(ResultF == InputF && (!signbit(ResultF) == !signbit(InputF)),
           "log1pf returned %.9g for %.9g, expected the input with the same sign\n", ResultF, InputF);
    }
}
