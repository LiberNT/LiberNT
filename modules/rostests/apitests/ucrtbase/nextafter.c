#include <apitest.h>
#include <math.h>

START_TEST(nextafter)
{
    static const struct
    {
        double From;
        double Toward;
        double Expected;
        float FromF;
        float TowardF;
        float ExpectedF;
    } Cases[] =
    {
        { 1.0, 2.0, 0x1.0000000000001p0, 1.0f, 2.0f, 0x1.000002p0f },
        { 1.0, 0.0, 0x1.fffffffffffffp-1, 1.0f, 0.0f, 0x1.fffffep-1f },
        { 0.0, 1.0, 0x1p-1074, 0.0f, 1.0f, 0x1p-149f },
        { -0.0, -1.0, -0x1p-1074, -0.0f, -1.0f, -0x1p-149f },
        { -0x1p-1074, 1.0, -0.0, -0x1p-149f, 1.0f, -0.0f },
        { 0.0, -0.0, -0.0, 0.0f, -0.0f, -0.0f },
        { -0.0, 0.0, 0.0, -0.0f, 0.0f, 0.0f },
    };
    static const struct
    {
        double From;
        long double Toward;
        double Expected;
    } NextTowardDoubleCases[] =
    {
        { 1.0, 0x1.0000000000001p0L, 0x1.0000000000001p0 },
        { 1.0, 0x1.fffffffffffffp-1L, 0x1.fffffffffffffp-1 },
        { -1.0, -0x1.0000000000001p0L, -0x1.0000000000001p0 },
        { -1.0, -0x1.fffffffffffffp-1L, -0x1.fffffffffffffp-1 },
        { 0.0, -0x1p-1074L, -0x1p-1074 },
        { -0.0, 0x1p-1074L, 0x1p-1074 },
        { 0.0, -0.0L, -0.0 },
        { -0.0, 0.0L, 0.0 },
        { 0x1.0000000000001p0, 0x1.0000000000001p0L, 0x1.0000000000001p0 },
        { -0x1.0000000000001p0, -0x1.0000000000001p0L, -0x1.0000000000001p0 },
    };
    static const struct
    {
        float From;
        double Toward;
        float Expected;
    } NextTowardCases[] =
    {
        { 1.0f, 0x1.0000000000001p0, 0x1.000002p0f },
        { 1.0f, 0x1.fffffffffffffp-1, 0x1.fffffep-1f },
        { -1.0f, -0x1.0000000000001p0, -0x1.000002p0f },
        { -1.0f, -0x1.fffffffffffffp-1, -0x1.fffffep-1f },
        { 0.0f, -0x1p-1074, -0x1p-149f },
        { -0.0f, 0x1p-1074, 0x1p-149f },
        { 0.0f, -0.0, -0.0f },
        { -0.0f, 0.0, 0.0f },
        { 0x1.000002p0f, 0x1.000002p0, 0x1.000002p0f },
        { -0x1.000002p0f, -0x1.000002p0, -0x1.000002p0f },
    };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        double Result = nextafter(Cases[Index].From, Cases[Index].Toward);
        float ResultF = nextafterf(Cases[Index].FromF, Cases[Index].TowardF);
        long double ResultL = nextafterl(Cases[Index].From, Cases[Index].Toward);

        ok(Result == Cases[Index].Expected && (!signbit(Result) == !signbit(Cases[Index].Expected)),
           "nextafter case %u returned %.17g, expected %.17g with the same sign\n",
           Index, Result, Cases[Index].Expected);
        ok(ResultF == Cases[Index].ExpectedF && (!signbit(ResultF) == !signbit(Cases[Index].ExpectedF)),
           "nextafterf case %u returned %.9g, expected %.9g with the same sign\n",
           Index, ResultF, Cases[Index].ExpectedF);
        ok(ResultL == Cases[Index].Expected && (!signbit(ResultL) == !signbit(Cases[Index].Expected)),
           "nextafterl case %u returned %.17g, expected %.17g with the same sign\n",
           Index, (double)ResultL, Cases[Index].Expected);
    }

    for (Index = 0; Index < ARRAYSIZE(NextTowardDoubleCases); Index++)
    {
        double Result = nexttoward(NextTowardDoubleCases[Index].From, NextTowardDoubleCases[Index].Toward);
        long double ResultL = nexttowardl(NextTowardDoubleCases[Index].From, NextTowardDoubleCases[Index].Toward);
        double Expected = NextTowardDoubleCases[Index].Expected;

        ok(Result == Expected && (!signbit(Result) == !signbit(Expected)),
           "nexttoward case %u returned %.17g, expected %.17g with the same sign\n",
           Index, Result, Expected);
        ok(ResultL == Expected && (!signbit(ResultL) == !signbit(Expected)),
           "nexttowardl case %u returned %.17g, expected %.17g with the same sign\n",
           Index, (double)ResultL, Expected);
    }

    for (Index = 0; Index < ARRAYSIZE(NextTowardCases); Index++)
    {
        float Result = nexttowardf(NextTowardCases[Index].From, NextTowardCases[Index].Toward);
        float Expected = NextTowardCases[Index].Expected;
        ok(Result == Expected && (!signbit(Result) == !signbit(Expected)),
           "nexttowardf case %u returned %.9g, expected %.9g with the same sign\n",
           Index, Result, Expected);
    }
}
