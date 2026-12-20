#include <apitest.h>
#include <math.h>

START_TEST(remainder)
{
    static const struct
    {
        double Numerator;
        double Denominator;
        double Expected;
    } Cases[] =
    {
        { 5.0, 2.0, 1.0 },
        { 7.0, 2.0, -1.0 },
        { -5.0, 2.0, -1.0 },
        { -7.0, -2.0, 1.0 },
        { -6.0, 2.0, -0.0 },
        { 0.0, -1.0, 0.0 },
    };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        double Result = remainder(Cases[Index].Numerator, Cases[Index].Denominator);
        float ResultF = remainderf((float)Cases[Index].Numerator, (float)Cases[Index].Denominator);

        ok(Result == Cases[Index].Expected && (!signbit(Result) == !signbit(Cases[Index].Expected)),
           "remainder case %u returned %.17g, expected %.17g with the same sign\n",
           Index, Result, Cases[Index].Expected);
        ok(ResultF == (float)Cases[Index].Expected && (!signbit(ResultF) == !signbit(Cases[Index].Expected)),
           "remainderf case %u returned %.9g, expected %.9g with the same sign\n",
           Index, ResultF, Cases[Index].Expected);
    }
}
