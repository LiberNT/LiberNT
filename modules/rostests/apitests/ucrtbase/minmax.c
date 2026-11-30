#include <apitest.h>
#include <math.h>

START_TEST(minmax)
{
    static const struct
    {
        double First, Second, Minimum, Maximum;
        float FirstF, SecondF, MinimumF, MaximumF;
    } Cases[] =
    {
        { 3.0, -2.0, -2.0, 3.0, 3.0f, -2.0f, -2.0f, 3.0f },
        { -3.0, -2.0, -3.0, -2.0, -3.0f, -2.0f, -3.0f, -2.0f },
        { INFINITY, -INFINITY, -INFINITY, INFINITY, INFINITY, -INFINITY, -INFINITY, INFINITY },
        { NAN, 2.0, 2.0, 2.0, NAN, 2.0f, 2.0f, 2.0f },
        { -0.0, NAN, -0.0, -0.0, -0.0f, NAN, -0.0f, -0.0f },
        { 0x1p-1074, 0.0, 0.0, 0x1p-1074, 0x1p-149f, 0.0f, 0.0f, 0x1p-149f },
        { -0x1p-1074, -0.0, -0x1p-1074, -0.0, -0x1p-149f, -0.0f, -0x1p-149f, -0.0f },
    };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        double Minimum = fmin(Cases[Index].First, Cases[Index].Second);
        double Maximum = fmax(Cases[Index].First, Cases[Index].Second);
        float MinimumF = fminf(Cases[Index].FirstF, Cases[Index].SecondF);
        float MaximumF = fmaxf(Cases[Index].FirstF, Cases[Index].SecondF);

        ok(Minimum == Cases[Index].Minimum && !!signbit(Minimum) == !!signbit(Cases[Index].Minimum),
           "fmin case %u returned %.17g, expected %.17g with the same sign\n", Index, Minimum, Cases[Index].Minimum);
        ok(Maximum == Cases[Index].Maximum && !!signbit(Maximum) == !!signbit(Cases[Index].Maximum),
           "fmax case %u returned %.17g, expected %.17g with the same sign\n", Index, Maximum, Cases[Index].Maximum);
        ok(MinimumF == Cases[Index].MinimumF && !!signbit(MinimumF) == !!signbit(Cases[Index].MinimumF),
           "fminf case %u returned %.9g, expected %.9g with the same sign\n", Index, MinimumF, Cases[Index].MinimumF);
        ok(MaximumF == Cases[Index].MaximumF && !!signbit(MaximumF) == !!signbit(Cases[Index].MaximumF),
           "fmaxf case %u returned %.9g, expected %.9g with the same sign\n", Index, MaximumF, Cases[Index].MaximumF);
    }

    ok(isnan(fmin(NAN, NAN)), "fmin did not return NaN for two NaN operands\n");
    ok(isnan(fmax(NAN, NAN)), "fmax did not return NaN for two NaN operands\n");
    ok(isnan(fminf(NAN, NAN)), "fminf did not return NaN for two NaN operands\n");
    ok(isnan(fmaxf(NAN, NAN)), "fmaxf did not return NaN for two NaN operands\n");
}
