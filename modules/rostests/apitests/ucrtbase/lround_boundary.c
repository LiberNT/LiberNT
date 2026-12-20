#include <apitest.h>
#include <limits.h>
#include <math.h>

START_TEST(lround_boundary)
{
    static const struct
    {
        double Input;
        long Expected;
    } DoubleCases[] =
    {
        { 0.5, 1 },
        { -0.5, -1 },
        { 0.25, 0 },
        { -0.25, 0 },
        { 2147483646.5, LONG_MAX },
        { 2147483647.25, LONG_MAX },
        { -2147483647.5, LONG_MIN },
        { -2147483648.25, LONG_MIN },
    };
    static const struct
    {
        float Input;
        long Expected;
    } FloatCases[] =
    {
        { 0.5f, 1 },
        { -0.5f, -1 },
        { 0.25f, 0 },
        { -0.25f, 0 },
        { 4194303.5f, 4194304 },
        { -4194303.5f, -4194304 },
        { 0x1.fffffep30f, LONG_MAX - 127 },
        { -0x1p31f, LONG_MIN },
    };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(DoubleCases); Index++)
    {
        long Result = lround(DoubleCases[Index].Input);
        ok(Result == DoubleCases[Index].Expected,
           "lround case %u returned %ld, expected %ld\n", Index, Result, DoubleCases[Index].Expected);
    }

    for (Index = 0; Index < ARRAYSIZE(FloatCases); Index++)
    {
        long Result = lroundf(FloatCases[Index].Input);
        ok(Result == FloatCases[Index].Expected,
           "lroundf case %u returned %ld, expected %ld\n", Index, Result, FloatCases[Index].Expected);
    }
}
