#include <apitest.h>
#include <math.h>

START_TEST(exp2_range)
{
    static const struct
    {
        double Exponent, Expected;
        float ExponentF, ExpectedF;
    } Cases[] =
    {
        { 0.0, 1.0, 0.0f, 1.0f },
        { -0.0, 1.0, -0.0f, 1.0f },
        { 1.0, 2.0, 1.0f, 2.0f },
        { -1.0, 0.5, -1.0f, 0.5f },
        { -1022.0, 0x1p-1022, -126.0f, 0x1p-126f },
        { -1074.0, 0x1p-1074, -149.0f, 0x1p-149f },
        { -1075.0, 0.0, -150.0f, 0.0f },
        { 1023.0, 0x1p1023, 127.0f, 0x1p127f },
        { 1024.0, INFINITY, 128.0f, INFINITY },
        { -INFINITY, 0.0, -INFINITY, 0.0f },
        { INFINITY, INFINITY, INFINITY, INFINITY },
    };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        double Result = exp2(Cases[Index].Exponent);
        float ResultF = exp2f(Cases[Index].ExponentF);

        ok(Result == Cases[Index].Expected && !signbit(Result),
           "exp2 case %u returned %.17g, expected %.17g with a positive sign\n", Index, Result, Cases[Index].Expected);
        ok(ResultF == Cases[Index].ExpectedF && !signbit(ResultF),
           "exp2f case %u returned %.9g, expected %.9g with a positive sign\n", Index, ResultF, Cases[Index].ExpectedF);
    }

    ok(isnan(exp2(NAN)), "exp2 did not propagate NaN\n");
    ok(isnan(exp2f(NAN)), "exp2f did not propagate NaN\n");
}
