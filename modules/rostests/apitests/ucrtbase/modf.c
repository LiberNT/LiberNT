#include <apitest.h>
#include <math.h>

static int
SameValueAndSign(double Actual, double Expected)
{
    return Actual == Expected && (!signbit(Actual) == !signbit(Expected));
}

START_TEST(modf)
{
    static const struct
    {
        double Input;
        double Integer;
        double Fraction;
    } Cases[] = {
        { 0.0, 0.0, 0.0 },
        { -0.0, -0.0, -0.0 },
        { 3.75, 3.0, 0.75 },
        { -3.75, -3.0, -0.75 },
        { -0x1p-1074, -0.0, -0x1p-1074 },
        { -0x1p52, -0x1p52, -0.0 },
        { INFINITY, INFINITY, 0.0 },
        { -INFINITY, -INFINITY, -0.0 },
    };
    volatile double QuietNaN = NAN;
    double Integer = 12.0;
    double Fraction;
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        volatile double Input = Cases[Index].Input;

        Integer = 12.0;
        Fraction = modf(Input, &Integer);
        ok(SameValueAndSign(Integer, Cases[Index].Integer),
           "case %u: modf stored %g, expected %g with the same sign\n",
           Index, Integer, Cases[Index].Integer);
        ok(SameValueAndSign(Fraction, Cases[Index].Fraction),
           "case %u: modf returned %g, expected %g with the same sign\n",
           Index, Fraction, Cases[Index].Fraction);
    }

    Integer = 12.0;
    Fraction = modf(QuietNaN, &Integer);
    ok(isnan(Integer), "modf of NaN stored %g, expected NaN\n", Integer);
    ok(isnan(Fraction), "modf of NaN returned %g, expected NaN\n", Fraction);
}
