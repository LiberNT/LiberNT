#include <apitest.h>
#include <errno.h>
#include <fenv.h>
#include <float.h>
#include <math.h>

START_TEST(scalbn)
{
    static const struct
    {
        double Input;
        int Exponent;
        double Expected;
        float InputF;
        int ExponentF;
        float ExpectedF;
    } Cases[] =
    {
        { -1.5, 4, -24.0, -1.5f, 4, -24.0f },
        { -0.0, 4096, -0.0, -0.0f, 4096, -0.0f },
        { 1.0, -1074, 0x1p-1074, 1.0f, -149, 0x1p-149f },
        { 0x1p-1074, 1074, 1.0, 0x1p-149f, 149, 1.0f },
    };
    double Result;
    float ResultF;
    int Error;
    int Rounding;
    int Status;
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Result = scalbn(Cases[Index].Input, Cases[Index].Exponent);
        ResultF = scalbnf(Cases[Index].InputF, Cases[Index].ExponentF);
        ok(Result == Cases[Index].Expected && (!signbit(Result) == !signbit(Cases[Index].Expected)),
           "scalbn case %u returned %.17g, expected %.17g with the same sign\n",
           Index, Result, Cases[Index].Expected);
        ok(ResultF == Cases[Index].ExpectedF && (!signbit(ResultF) == !signbit(Cases[Index].ExpectedF)),
           "scalbnf case %u returned %.9g, expected %.9g with the same sign\n",
           Index, ResultF, Cases[Index].ExpectedF);
    }

    errno = 0;
    Result = scalbn(DBL_MAX, 1);
    Error = errno;
    ok(isinf(Result) && !signbit(Result), "scalbn(DBL_MAX, 1) returned %.17g\n", Result);
    ok(Error == ERANGE, "scalbn overflow set errno to %d, expected ERANGE\n", Error);

    errno = 0;
    ResultF = scalbnf(-FLT_MAX, 1);
    Error = errno;
    ok(isinf(ResultF) && signbit(ResultF), "scalbnf(-FLT_MAX, 1) returned %.9g\n", ResultF);
    ok(Error == ERANGE, "scalbnf overflow set errno to %d, expected ERANGE\n", Error);

    Rounding = fegetround();
    Status = fesetround(FE_TOWARDZERO);
    ok_int(Status, 0);
    if (Status)
        return;

    errno = 0;
    Result = scalbn(DBL_MAX, 1);
    Error = errno;
    ok(isinf(Result) && !signbit(Result), "scalbn overflow rounded toward zero returned %.17g\n", Result);
    ok(Error == ERANGE, "scalbn overflow rounded toward zero set errno to %d, expected ERANGE\n", Error);

    errno = 0;
    ResultF = scalbnf(-FLT_MAX, 1);
    Error = errno;
    ok(isinf(ResultF) && signbit(ResultF), "scalbnf overflow rounded toward zero returned %.9g\n", ResultF);
    ok(Error == ERANGE, "scalbnf overflow rounded toward zero set errno to %d, expected ERANGE\n", Error);

    errno = 0;
    Result = scalbn(DBL_MAX, 0);
    Error = errno;
    ok(Result == DBL_MAX && Error == 0, "scalbn did not preserve DBL_MAX or errno for exponent zero\n");

    errno = 0;
    ResultF = scalbnf(-FLT_MAX, 0);
    Error = errno;
    ok(ResultF == -FLT_MAX && Error == 0, "scalbnf did not preserve -FLT_MAX or errno for exponent zero\n");
    ok_int(fesetround(Rounding), 0);
}
