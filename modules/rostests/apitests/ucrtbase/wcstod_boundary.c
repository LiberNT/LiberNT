/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test wcstod/wcstof numeric boundary behavior against Windows 11
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef struct _STRTOD_CASE
{
    const char *Name;
    const wchar_t *Text;
    unsigned long long Bits;
    int Error;
    int End;
    int Sign;
} STRTOD_CASE;

typedef struct _STRTOF_CASE
{
    const char *Name;
    const wchar_t *Text;
    unsigned int Bits;
    int Error;
    int End;
    int Sign;
} STRTOF_CASE;

/* Exact half-way decimal values: round-to-nearest-even discrimination.
   Each of these decimal strings is exactly representable as written and
   sits exactly half way between two adjacent doubles.  Validated on
   Windows 11: the ties resolve to the neighbor with the even mantissa
   bit and none of them set errno. */
static const STRTOD_CASE DoubleCases[] =
{
    /* 1 + 2^-53: half way between 1.0 and 1+2^-52, rounds down to even 1.0 */
    { "tie1low", L"1.00000000000000011102230246251565404236316680908203125", 0x3ff0000000000000ULL, 0, 55, 0 },
    /* 1 + 3*2^-53: half way between 1+2^-52 and 1+2^-51, rounds up to even 1+2^-51 */
    { "tie1up", L"1.00000000000000033306690738754696212708950042724609375", 0x3ff0000000000002ULL, 0, 55, 0 },
    /* 0.5 + 2^-54: half way between 0.5 and its successor 0.5+2^-53, rounds down to even 0.5 */
    { "tiehalf", L"0.500000000000000055511151231257827021181583404541015625", 0x3fe0000000000000ULL, 0, 56, 0 },
    /* 2 + 2^-51: exactly representable, mantissa bit 0 set */
    { "tieeven", L"2.000000000000000444089209850062616169452667236328125", 0x4000000000000001ULL, 0, 53, 0 },

    /* Denormal boundary: the exact largest subnormal, a value just below
       the subnormal/normal half-way point that rounds down to the largest
       subnormal, and the exact minimum subnormal. */
    { "denormmax", L"2.2250738585072008890245868760858598876504231122409594e-308", 0x000fffffffffffffULL, 0, 59, 0 },
    { "normmin", L"2.22507385850720113605740979670913197593481954635164564e-308", 0x000fffffffffffffULL, 0, 60, 0 },
    { "mindenorm", L"4.94065645841246544176568792868221372365059802614324764e-324", 0x0000000000000001ULL, 0, 60, 0 },
    /* a finite decimal below half of the minimum subnormal rounds to zero and sets ERANGE */
    { "belowmin", L"2.4703282292062327208828439643411068618252990130716238e-324", 0x0000000000000000ULL, ERANGE, 59, 0 },
    /* a finite decimal strictly below the half-way point between the minimum
       subnormal and twice the minimum subnormal rounds down to the minimum
       subnormal without setting ERANGE: an inexact subnormal result is not
       an error */
    { "abovemindenormhalf", L"7.41098468761869816164853159442044716047559837194037147e-324", 0x0000000000000001ULL, 0, 60, 0 },

    /* Underflow errno semantics: an inexact subnormal keeps errno clear,
       only a result flushing to zero sets ERANGE */
    { "inexactdenorm", L"1e-320", 0x00000000000007e8ULL, 0, 6, 0 },
    { "exactdenorm", L"5e-324", 0x0000000000000001ULL, 0, 6, 0 },
    { "flushzero", L"1e-400", 0x0000000000000000ULL, ERANGE, 6, 0 },
    /* a finite decimal strictly below half of the minimum subnormal rounds to zero, with ERANGE */
    { "tinyexacthalf", L"2.47032822920623272088284396434110686182529901307162382e-324", 0x0000000000000000ULL, ERANGE, 60, 0 },

    /* Overflow semantics */
    { "overflow", L"1e309", 0x7ff0000000000000ULL, ERANGE, 5, 0 },
    { "maxexact", L"1.79769313486231570814527423731704356798070567525844996e308", 0x7fefffffffffffffULL, 0, 59, 0 },
    { "justover", L"1.79769313486231590772930519078925287345859381965043417e308", 0x7ff0000000000000ULL, ERANGE, 59, 0 },
    { "negoverflow", L"-1e309", 0xfff0000000000000ULL, ERANGE, 6, 1 },

    /* Hexadecimal input forms: exact subnormal, rounding of the 53rd bit,
       half-way subnormal flushing to zero with ERANGE, and forms without
       digits or without a binary exponent */
    { "hexmin", L"0x1p-1074", 0x0000000000000001ULL, 0, 9, 0 },
    { "hexhalf", L"0x1.8p1", 0x4008000000000000ULL, 0, 7, 0 },
    { "hexmax", L"0x1.fffffffffffffp1023", 0x7fefffffffffffffULL, 0, 22, 0 },
    /* the 53rd significand bit is a sticky half-way bit: rounds to even 1.0 */
    { "hextie", L"0x1.00000000000008p0", 0x3ff0000000000000ULL, 0, 20, 0 },
    /* half of the minimum subnormal in hex form flushes to zero with ERANGE */
    { "hexsubtie", L"0x0.00000000000008p-1022", 0x0000000000000000ULL, ERANGE, 24, 0 },
    /* no hex digits after 0x: only the leading 0 is consumed */
    { "hexnodigit", L"0xp1", 0x0000000000000000ULL, 0, 1, 0 },
    /* the binary exponent is optional: parsed as 1.5 */
    { "hexnop", L"0x1.8", 0x3ff8000000000000ULL, 0, 5, 0 },

    /* nan and infinity input forms: every nan payload form yields the same
       all-ones quiet nan, the payload text is consumed but ignored */
    { "inf", L"inf", 0x7ff0000000000000ULL, 0, 3, 0 },
    { "infinity", L"INFINITY", 0x7ff0000000000000ULL, 0, 8, 0 },
    { "neginf", L"-inf", 0xfff0000000000000ULL, 0, 4, 1 },
    { "nan", L"nan", 0x7fffffffffffffffULL, 0, 3, 0 },
    { "nanpayload", L"nan(123)", 0x7fffffffffffffffULL, 0, 8, 0 },
    { "nancharpay", L"nan(abc)", 0x7fffffffffffffffULL, 0, 8, 0 },
    { "negsnan", L"-nan", 0xffffffffffffffffULL, 0, 4, 1 },
    { "nanempty", L"nan()", 0x7fffffffffffffffULL, 0, 5, 0 },
};

/* Single precision rounding boundaries: half-way tie resolving to even,
   exact maximum, just-over-overflow, minimum subnormal, inexact subnormal
   without ERANGE and overflow */
static const STRTOF_CASE FloatCases[] =
{
    /* 1 + 2^-24: half way between 1.0f and 1+2^-23, rounds down to even 1.0f */
    { "ftie", L"1.000000059604644775390625", 0x3f800000U, 0, 26, 0 },
    { "fmaxexact", L"3.40282346638528859811704183484516925440e38", 0x7f7fffffU, 0, 43, 0 },
    { "fjustover", L"3.40282356779733661637539395458142568448e38", 0x7f800000U, ERANGE, 43, 0 },
    { "fmindenorm", L"1.401298464324817070923729583289916131280e-45", 0x00000001U, 0, 45, 0 },
    /* an inexact subnormal keeps errno clear */
    { "finexact", L"1e-42", 0x000002caU, 0, 5, 0 },
    { "foverflow", L"1e39", 0x7f800000U, ERANGE, 4, 0 },
};

START_TEST(wcstod_boundary)
{
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(DoubleCases); ++Index)
    {
        const STRTOD_CASE *Case = &DoubleCases[Index];
        wchar_t *End = NULL;
        unsigned long long Bits;
        double Result;
        int Error;

        errno = 0;
        Result = wcstod(Case->Text, &End);
        memcpy(&Bits, &Result, sizeof(Bits));
        Error = errno;

        ok(Bits == Case->Bits, "wcstod %s bits %I64x expected %I64x\n",
           Case->Name, Bits, Case->Bits);
        ok(Error == Case->Error, "wcstod %s errno %d expected %d\n",
           Case->Name, Error, Case->Error);
        ok(End == Case->Text + Case->End, "wcstod %s end %p expected %p\n",
           Case->Name, End, Case->Text + Case->End);
        ok((signbit(Result) != 0) == Case->Sign, "wcstod %s sign %d expected %d\n",
           Case->Name, signbit(Result) != 0, Case->Sign);
    }

    for (Index = 0; Index < ARRAYSIZE(FloatCases); ++Index)
    {
        const STRTOF_CASE *Case = &FloatCases[Index];
        wchar_t *End = NULL;
        unsigned int Bits;
        float Result;
        int Error;

        errno = 0;
        Result = wcstof(Case->Text, &End);
        memcpy(&Bits, &Result, sizeof(Bits));
        Error = errno;

        ok(Bits == Case->Bits, "wcstof %s bits %x expected %x\n",
           Case->Name, Bits, Case->Bits);
        ok(Error == Case->Error, "wcstof %s errno %d expected %d\n",
           Case->Name, Error, Case->Error);
        ok(End == Case->Text + Case->End, "wcstof %s end %p expected %p\n",
           Case->Name, End, Case->Text + Case->End);
        ok((signbit(Result) != 0) == Case->Sign, "wcstof %s sign %d expected %d\n",
           Case->Name, signbit(Result) != 0, Case->Sign);
    }
}
