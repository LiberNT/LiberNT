/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test strtold/wcstold numeric boundary behavior against Windows 11
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

/* long double follows MSVC semantics (same range as double); the conversion
   result is compared through a double cast exactly like numeric_float does,
   which is lossless because the conversion itself computes double precision */

typedef struct _STRTOLD_CASE
{
    const char *Name;
    unsigned long long Bits;
    int Error;
    int End;
    int Sign;
} STRTOLD_CASE;

static const struct
{
    const char *Name;
    const char *Text;
    unsigned long long Bits;
    int Error;
    int End;
    int Sign;
} NarrowCases[] =
{
    { "tie1low", "1.00000000000000011102230246251565404236316680908203125", 0x3ff0000000000000ULL, 0, 55, 0 },
    { "tie1up", "1.00000000000000033306690738754696212708950042724609375", 0x3ff0000000000002ULL, 0, 55, 0 },
    { "mindenorm", "4.94065645841246544176568792868221372365059802614324764e-324", 0x0000000000000001ULL, 0, 60, 0 },
    { "inexactdenorm", "1e-320", 0x00000000000007e8ULL, 0, 6, 0 },
    { "belowmin", "2.4703282292062327208828439643411068618252990130716238e-324", 0x0000000000000000ULL, ERANGE, 59, 0 },
    { "overflow", "1e309", 0x7ff0000000000000ULL, ERANGE, 5, 0 },
    { "negoverflow", "-1e309", 0xfff0000000000000ULL, ERANGE, 6, 1 },
    { "maxexact", "1.79769313486231570814527423731704356798070567525844996e308", 0x7fefffffffffffffULL, 0, 59, 0 },
    { "hextie", "0x1.00000000000008p0", 0x3ff0000000000000ULL, 0, 20, 0 },
    { "hexsubtie", "0x0.00000000000008p-1022", 0x0000000000000000ULL, ERANGE, 24, 0 },
    { "hexnodigit", "0xp1", 0x0000000000000000ULL, 0, 1, 0 },
    { "hexnop", "0x1.8", 0x3ff8000000000000ULL, 0, 5, 0 },
    { "inf", "inf", 0x7ff0000000000000ULL, 0, 3, 0 },
    { "neginf", "-inf", 0xfff0000000000000ULL, 0, 4, 1 },
    { "nan", "nan", 0x7fffffffffffffffULL, 0, 3, 0 },
    { "nanpayload", "nan(123)", 0x7fffffffffffffffULL, 0, 8, 0 },
};

static const struct
{
    const char *Name;
    const wchar_t *Text;
    unsigned long long Bits;
    int Error;
    int End;
    int Sign;
} WideCases[] =
{
    { "wtie1low", L"1.00000000000000011102230246251565404236316680908203125", 0x3ff0000000000000ULL, 0, 55, 0 },
    { "wmindenorm", L"4.94065645841246544176568792868221372365059802614324764e-324", 0x0000000000000001ULL, 0, 60, 0 },
    { "winexactdenorm", L"1e-320", 0x00000000000007e8ULL, 0, 6, 0 },
    { "woverflow", L"1e309", 0x7ff0000000000000ULL, ERANGE, 5, 0 },
    { "whextie", L"0x1.00000000000008p0", 0x3ff0000000000000ULL, 0, 20, 0 },
    { "wnan", L"nan", 0x7fffffffffffffffULL, 0, 3, 0 },
};

START_TEST(strtold_boundary)
{
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(NarrowCases); ++Index)
    {
        char *End = NULL;
        unsigned long long Bits;
        double Result;
        int Error;

        errno = 0;
        Result = (double)strtold(NarrowCases[Index].Text, &End);
        memcpy(&Bits, &Result, sizeof(Bits));
        Error = errno;

        ok(Bits == NarrowCases[Index].Bits, "strtold %s bits %I64x expected %I64x\n",
           NarrowCases[Index].Name, Bits, NarrowCases[Index].Bits);
        ok(Error == NarrowCases[Index].Error, "strtold %s errno %d expected %d\n",
           NarrowCases[Index].Name, Error, NarrowCases[Index].Error);
        ok((int)(End - NarrowCases[Index].Text) == NarrowCases[Index].End, "strtold %s end %d expected %d\n",
           NarrowCases[Index].Name, (int)(End - NarrowCases[Index].Text), NarrowCases[Index].End);
        ok((signbit(Result) != 0) == NarrowCases[Index].Sign, "strtold %s sign %d expected %d\n",
           NarrowCases[Index].Name, signbit(Result) != 0, NarrowCases[Index].Sign);
    }

    for (Index = 0; Index < ARRAYSIZE(WideCases); ++Index)
    {
        wchar_t *End = NULL;
        unsigned long long Bits;
        double Result;
        int Error;

        errno = 0;
        Result = (double)wcstold(WideCases[Index].Text, &End);
        memcpy(&Bits, &Result, sizeof(Bits));
        Error = errno;

        ok(Bits == WideCases[Index].Bits, "wcstold %s bits %I64x expected %I64x\n",
           WideCases[Index].Name, Bits, WideCases[Index].Bits);
        ok(Error == WideCases[Index].Error, "wcstold %s errno %d expected %d\n",
           WideCases[Index].Name, Error, WideCases[Index].Error);
        ok((int)(End - WideCases[Index].Text) == WideCases[Index].End, "wcstold %s end %d expected %d\n",
           WideCases[Index].Name, (int)(End - WideCases[Index].Text), WideCases[Index].End);
        ok((signbit(Result) != 0) == WideCases[Index].Sign, "wcstold %s sign %d expected %d\n",
           WideCases[Index].Name, signbit(Result) != 0, WideCases[Index].Sign);
    }
}
