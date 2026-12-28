#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <math.h>

START_TEST(hypotf_range)
{
    static const struct
    {
        float Left, Right, Expected;
    } Cases[] =
    {
        { -0.0f, -0.0f, 0.0f },
        { FLT_MAX, FLT_MIN, FLT_MAX },
        { FLT_MIN, FLT_MAX, FLT_MAX },
        { 0x1p-149f, -0x1p-149f, 0x1p-149f },
        { NAN, INFINITY, INFINITY },
        { -INFINITY, NAN, INFINITY },
    };
    unsigned int Index;
    volatile float Maximum = FLT_MAX, Minimum = FLT_MIN;
    float Result;
    int Error;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        Result = _hypotf(Cases[Index].Left, Cases[Index].Right);
        ok(Result == Cases[Index].Expected && !signbit(Result),
           "_hypotf case %u returned %.9g with sign %d\n", Index, Result, !!signbit(Result));
    }

    Result = _hypotf(Minimum, Minimum);
    ok(fabsf(Result - 0x1.6a09e6p-126f) <= 0x1p-149f,
       "_hypotf(FLT_MIN, FLT_MIN) returned %.9g\n", Result);

    errno = -1;
    Result = _hypotf(Maximum, Maximum);
    Error = errno;
    ok(Result == INFINITY, "_hypotf(FLT_MAX, FLT_MAX) returned %.9g\n", Result);
#if defined(_M_IX86)
    /* Measured on Windows 11 WoW64: the 32-bit ucrtbase raises the overflow
       and inexact exceptions for the float overflow but does not set errno */
    ok(Error == -1, "_hypotf(FLT_MAX, FLT_MAX) set errno to %d\n", Error);
#else
    ok(Error == ERANGE, "_hypotf(FLT_MAX, FLT_MAX) set errno to %d\n", Error);
#endif
}
