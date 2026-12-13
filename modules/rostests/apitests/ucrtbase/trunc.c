#include <apitest.h>
#include <math.h>
#include <string.h>

START_TEST(trunc)
{
    static const struct
    {
        const char *Name;
        double Input;
        double Expected;
    } Cases[] = {
        { "+zero", 0.0, 0.0 },
        { "-zero", -0.0, -0.0 },
        { "positive fraction below one", 0.75, 0.0 },
        { "negative fraction above minus one", -0.75, -0.0 },
        { "positive mixed number", 3.75, 3.0 },
        { "negative mixed number", -3.75, -3.0 },
        { "large integer", 0x1p52, 0x1p52 },
        { "+infinity", INFINITY, INFINITY },
        { "-infinity", -INFINITY, -INFINITY },
    };
    volatile double NaN = NAN;
    volatile double Subnormal = -0x1p-1074;
    volatile float SubnormalF = -0x1p-149f;
    double Result;
    float ResultF;
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        volatile double Input = Cases[Index].Input;
        volatile float InputF = (float)Cases[Index].Input;
        float ExpectedF = (float)Cases[Index].Expected;

        Result = trunc(Input);
        ResultF = truncf(InputF);
        ok(!memcmp(&Result, &Cases[Index].Expected, sizeof(Result)),
           "trunc(%s) returned %g, expected %g with the same sign\n",
           Cases[Index].Name, Result, Cases[Index].Expected);
        ok(!memcmp(&ResultF, &ExpectedF, sizeof(ResultF)),
           "truncf(%s) returned %g, expected %g with the same sign\n",
           Cases[Index].Name, ResultF, ExpectedF);
    }

    Result = trunc(Subnormal);
    ResultF = truncf(SubnormalF);
    ok(Result == 0.0 && signbit(Result), "trunc of a negative subnormal returned %g\n", Result);
    ok(ResultF == 0.0f && signbit(ResultF), "truncf of a negative subnormal returned %g\n", ResultF);
    ok(isnan(trunc(NaN)), "trunc of NaN did not return NaN\n");
    ok(isnan(truncf((float)NaN)), "truncf of NaN did not return NaN\n");
}
