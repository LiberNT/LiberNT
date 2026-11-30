#include <apitest.h>
#include <float.h>
#include <math.h>

START_TEST(cbrt)
{
    static const struct
    {
        double Input;
        double Root;
        float InputF;
        float RootF;
    } Cubes[] =
    {
        { 27.0, 3.0, 27.0f, 3.0f },
        { -0.125, -0.5, -0.125f, -0.5f },
        { 0x1p-1074, 0x1p-358, 0x1p-147f, 0x1p-49f },
        { -0x1p-1074, -0x1p-358, -0x1p-147f, -0x1p-49f },
        { 0x1p1023, 0x1p341, 0x1p126f, 0x1p42f },
    };
    static const double Specials[] = { 0.0, -0.0, INFINITY, -INFINITY };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cubes); Index++)
    {
        double Result = cbrt(Cubes[Index].Input);
        float ResultF = cbrtf(Cubes[Index].InputF);

        ok(fabs(Result / Cubes[Index].Root - 1.0) <= 4.0 * DBL_EPSILON,
           "cbrt case %u returned %.17g, expected %.17g\n", Index, Result, Cubes[Index].Root);
        ok(fabsf(ResultF / Cubes[Index].RootF - 1.0f) <= 4.0f * FLT_EPSILON,
           "cbrtf case %u returned %.9g, expected %.9g\n", Index, ResultF, Cubes[Index].RootF);
    }

    for (Index = 0; Index < ARRAYSIZE(Specials); Index++)
    {
        double Result = cbrt(Specials[Index]);
        float ResultF = cbrtf((float)Specials[Index]);

        ok(Result == Specials[Index] && !!signbit(Result) == !!signbit(Specials[Index]),
           "cbrt special case %u returned %.17g\n", Index, Result);
        ok(ResultF == (float)Specials[Index] && !!signbit(ResultF) == !!signbit((float)Specials[Index]),
           "cbrtf special case %u returned %.9g\n", Index, ResultF);
    }

    ok(isnan(cbrt(NAN)), "cbrt did not propagate NaN\n");
    ok(isnan(cbrtf(NAN)), "cbrtf did not propagate NaN\n");
}
