#include <apitest.h>
#include <math.h>

START_TEST(tanh_boundaries)
{
    static const struct
    {
        double Input, Expected;
        float InputF, ExpectedF;
    } Cases[] =
    {
        { 0.0, 0.0, 0.0f, 0.0f },
        { -0.0, -0.0, -0.0f, -0.0f },
        { 0x1p-1074, 0x1p-1074, 0x1p-149f, 0x1p-149f },
        { -0x1p-1074, -0x1p-1074, -0x1p-149f, -0x1p-149f },
        { 0x1p-36, 0x1p-36, 0x1p-15f, 0x1p-15f },
        { -0x1p-36, -0x1p-36, -0x1p-15f, -0x1p-15f },
        { 32.0, 1.0, 12.0f, 1.0f },
        { -32.0, -1.0, -12.0f, -1.0f },
        { INFINITY, 1.0, INFINITY, 1.0f },
        { -INFINITY, -1.0, -INFINITY, -1.0f },
    };
    volatile double NaN = NAN;
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        double Result = tanh(Cases[Index].Input);
        float ResultF = tanhf(Cases[Index].InputF);

        ok(Result == Cases[Index].Expected &&
           !!signbit(Result) == !!signbit(Cases[Index].Expected),
           "tanh case %u returned %.17g with sign %d\n", Index, Result, !!signbit(Result));
        ok(ResultF == Cases[Index].ExpectedF &&
           !!signbit(ResultF) == !!signbit(Cases[Index].ExpectedF),
           "tanhf case %u returned %.9g with sign %d\n", Index, ResultF, !!signbit(ResultF));
    }

    ok(isnan(tanh(NaN)), "tanh did not propagate NaN\n");
    ok(isnan(tanhf((float)NaN)), "tanhf did not propagate NaN\n");
}
