#include <apitest.h>
#include <math.h>

START_TEST(erf_special)
{
    static const struct
    {
        double Input, ExpectedErf, ExpectedErfc;
    } Cases[] =
    {
        { 0.0, 0.0, 1.0 },
        { -0.0, -0.0, 1.0 },
        { INFINITY, 1.0, 0.0 },
        { -INFINITY, -1.0, 2.0 },
    };
    volatile double NaN = NAN;
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        double Input = Cases[Index].Input;
        double ExpectedErf = Cases[Index].ExpectedErf;
        double ExpectedErfc = Cases[Index].ExpectedErfc;
        double Erf = erf(Input);
        double Erfc = erfc(Input);
        float ErfF = erff((float)Input);
        float ErfcF = erfcf((float)Input);

        ok(Erf == ExpectedErf && !!signbit(Erf) == !!signbit(ExpectedErf),
           "erf case %u returned %g with sign %d\n", Index, Erf, !!signbit(Erf));
        ok(Erfc == ExpectedErfc && !signbit(Erfc),
           "erfc case %u returned %g with sign %d\n", Index, Erfc, !!signbit(Erfc));
        ok(ErfF == (float)ExpectedErf && !!signbit(ErfF) == !!signbit(ExpectedErf),
           "erff case %u returned %g with sign %d\n", Index, ErfF, !!signbit(ErfF));
        ok(ErfcF == (float)ExpectedErfc && !signbit(ErfcF),
           "erfcf case %u returned %g with sign %d\n", Index, ErfcF, !!signbit(ErfcF));
    }

    ok(isnan(erf(NaN)), "erf did not propagate NaN\n");
    ok(isnan(erfc(NaN)), "erfc did not propagate NaN\n");
    ok(isnan(erff((float)NaN)), "erff did not propagate NaN\n");
    ok(isnan(erfcf((float)NaN)), "erfcf did not propagate NaN\n");
}
