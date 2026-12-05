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

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Result = fdim(Cases[Index].X, Cases[Index].Y);
        ResultF = fdimf((float)Cases[Index].X, (float)Cases[Index].Y);

        ok(Result == Cases[Index].Expected && !signbit(Result),
           "fdim case %u returned %.17g, expected %.17g with a positive sign\n",
           Index, Result, Cases[Index].Expected);
        ok(ResultF == (float)Cases[Index].Expected && !signbit(ResultF),
           "fdimf case %u returned %.9g, expected %.9g with a positive sign\n",
           Index, ResultF, Cases[Index].Expected);
    }

    Result = fdim(DBL_MAX, -DBL_MAX);
    ResultF = fdimf(FLT_MAX, -FLT_MAX);
    ok(isinf(Result) && !signbit(Result), "fdim overflow returned %.17g, expected positive infinity\n", Result);
    ok(isinf(ResultF) && !signbit(ResultF), "fdimf overflow returned %.9g, expected positive infinity\n", ResultF);
    ok(isnan(fdim(NAN, 1.0)), "fdim did not propagate NaN from the first operand\n");
    ok(isnan(fdimf(1.0f, NAN)), "fdimf did not propagate NaN from the second operand\n");
}
