#include <apitest.h>
#include <errno.h>
#include <math.h>

START_TEST(sinh_range)
{
    static const struct
    {
        double Input, Expected;
        float InputF, ExpectedF;
        int ExpectedErrno;
    } Cases[] =
    {
        { 0.0, 0.0, 0.0f, 0.0f, -1 },
        { -0.0, -0.0, -0.0f, -0.0f, -1 },
        { 1024.0, INFINITY, 128.0f, INFINITY, ERANGE },
        { -1024.0, -INFINITY, -128.0f, -INFINITY, ERANGE },
        { INFINITY, INFINITY, INFINITY, INFINITY, -1 },
        { -INFINITY, -INFINITY, -INFINITY, -INFINITY, -1 },
    };
    volatile double Tiny = 0x1p-1074;
    volatile float TinyF = 0x1p-149f;
    volatile double NaN = NAN;
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        double Result;
        float ResultF;
        int Error, ErrorF;
        int ExpectedErrnoF = Cases[Index].ExpectedErrno;

#ifdef _M_IX86
        /* The x86 headers define sinhf inline over sinh, so a result that overflows only as a float sets no errno */
        if (isfinite(sinh((double)Cases[Index].InputF)))
            ExpectedErrnoF = -1;
#endif

        errno = -1;
        Result = sinh(Cases[Index].Input);
        Error = errno;
        errno = -1;
        ResultF = sinhf(Cases[Index].InputF);
        ErrorF = errno;

        ok(Result == Cases[Index].Expected && !!signbit(Result) == !!signbit(Cases[Index].Expected),
           "sinh case %u returned %.17g with sign %d\n", Index, Result, !!signbit(Result));
        ok(ResultF == Cases[Index].ExpectedF && !!signbit(ResultF) == !!signbit(Cases[Index].ExpectedF),
           "sinhf case %u returned %.9g with sign %d\n", Index, ResultF, !!signbit(ResultF));
        ok(Error == Cases[Index].ExpectedErrno, "sinh case %u set errno to %d\n", Index, Error);
        ok(ErrorF == ExpectedErrnoF, "sinhf case %u set errno to %d\n", Index, ErrorF);
    }

    ok(sinh(Tiny) == Tiny, "sinh did not preserve the smallest positive subnormal\n");
    ok(sinh(-Tiny) == -Tiny, "sinh did not preserve the smallest negative subnormal\n");
    ok(sinhf(TinyF) == TinyF, "sinhf did not preserve the smallest positive subnormal\n");
    ok(sinhf(-TinyF) == -TinyF, "sinhf did not preserve the smallest negative subnormal\n");
    ok(isnan(sinh(NaN)), "sinh did not propagate NaN\n");
    ok(isnan(sinhf((float)NaN)), "sinhf did not propagate NaN\n");
}
