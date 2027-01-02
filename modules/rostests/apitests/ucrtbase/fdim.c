#include <apitest.h>
#include <float.h>
#include <math.h>

START_TEST(fdim)
{
    static const struct
    {
        double X;
        double Y;
        double Expected;
    } Cases[] =
    {
        { 5.0, 2.0, 3.0 },
        { 2.0, 5.0, 0.0 },
        { -2.0, -5.0, 3.0 },
        { 1.0, 1.0, 0.0 },
        { -0.0, 0.0, 0.0 },
    };
    unsigned int Index;
    double Result;
    float ResultF;
    long double ResultL;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Result = fdim(Cases[Index].X, Cases[Index].Y);
        ResultF = fdimf((float)Cases[Index].X, (float)Cases[Index].Y);
        ResultL = fdiml(Cases[Index].X, Cases[Index].Y);

        ok(Result == Cases[Index].Expected && !signbit(Result),
           "fdim case %u returned %.17g, expected %.17g with a positive sign\n",
           Index, Result, Cases[Index].Expected);
        ok(ResultF == (float)Cases[Index].Expected && !signbit(ResultF),
           "fdimf case %u returned %.9g, expected %.9g with a positive sign\n",
           Index, ResultF, Cases[Index].Expected);
        ok(ResultL == Cases[Index].Expected && !signbit(ResultL),
           "fdiml case %u returned %.17g, expected %.17g with a positive sign\n",
           Index, (double)ResultL, Cases[Index].Expected);
    }

    Result = fdim(DBL_MAX, -DBL_MAX);
    ResultF = fdimf(FLT_MAX, -FLT_MAX);
    ResultL = fdiml(LDBL_MAX, -LDBL_MAX);
    ok(isinf(Result) && !signbit(Result), "fdim overflow returned %.17g, expected positive infinity\n", Result);
    ok(isinf(ResultF) && !signbit(ResultF), "fdimf overflow returned %.9g, expected positive infinity\n", ResultF);
    ok(isinf(ResultL) && !signbit(ResultL), "fdiml overflow returned %.17g, expected positive infinity\n", (double)ResultL);
    ok(isnan(fdim(NAN, 1.0)), "fdim did not propagate NaN from the first operand\n");
    ok(isnan(fdimf(1.0f, NAN)), "fdimf did not propagate NaN from the second operand\n");
    ok(isnan(fdiml(NAN, 1.0)), "fdiml did not propagate NaN from the first operand\n");
    ok(isnan(fdiml(1.0, NAN)), "fdiml did not propagate NaN from the second operand\n");
}
