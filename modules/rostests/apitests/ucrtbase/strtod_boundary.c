/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test strtod/strtof numeric boundary behavior against Windows 11
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct _STRTOD_CASE
{
    const char *Name;
    const char *Text;
    unsigned long long Bits;
    int Error;
    int End;
    int Sign;
} STRTOD_CASE;

typedef struct _STRTOF_CASE
{
    const char *Name;
    const char *Text;
    unsigned int Bits;
    int Error;
    int End;
    int Sign;
} STRTOF_CASE;

static const STRTOD_CASE DoubleCases[] =
{
    { "tie1low", "1.00000000000000011102230246251565404236316680908203125", 0x3ff0000000000000ULL, 0, 55, 0 },
    { "tie1up", "1.00000000000000033306690738754696212708950042724609375", 0x3ff0000000000002ULL, 0, 55, 0 },
    { "tiehalf", "0.500000000000000055511151231257827021181583404541015625", 0x3fe0000000000000ULL, 0, 56, 0 },
    { "tieeven", "2.000000000000000444089209850062616169452667236328125", 0x4000000000000001ULL, 0, 53, 0 },

    { "denormmax", "2.2250738585072008890245868760858598876504231122409594e-308", 0x000fffffffffffffULL, 0, 59, 0 },
    { "normmin", "2.22507385850720113605740979670913197593481954635164564e-308", 0x000fffffffffffffULL, 0, 60, 0 },
    { "mindenorm", "4.94065645841246544176568792868221372365059802614324764e-324", 0x0000000000000001ULL, 0, 60, 0 },
    { "belowmin", "2.4703282292062327208828439643411068618252990130716238e-324", 0x0000000000000000ULL, ERANGE, 59, 0 },
    { "abovemindenormhalf", "7.41098468761869816164853159442044716047559837194037147e-324", 0x0000000000000001ULL, 0, 60, 0 },

    { "inexactdenorm", "1e-320", 0x00000000000007e8ULL, 0, 6, 0 },
    { "exactdenorm", "5e-324", 0x0000000000000001ULL, 0, 6, 0 },
    { "flushzero", "1e-400", 0x0000000000000000ULL, ERANGE, 6, 0 },
    { "tinyexacthalf", "2.47032822920623272088284396434110686182529901307162382e-324", 0x0000000000000000ULL, ERANGE, 60, 0 },

    { "overflow", "1e309", 0x7ff0000000000000ULL, ERANGE, 5, 0 },
    { "maxexact", "1.79769313486231570814527423731704356798070567525844996e308", 0x7fefffffffffffffULL, 0, 59, 0 },
    { "justover", "1.79769313486231590772930519078925287345859381965043417e308", 0x7ff0000000000000ULL, ERANGE, 59, 0 },
    { "negoverflow", "-1e309", 0xfff0000000000000ULL, ERANGE, 6, 1 },

    { "hexmin", "0x1p-1074", 0x0000000000000001ULL, 0, 9, 0 },
    { "hexhalf", "0x1.8p1", 0x4008000000000000ULL, 0, 7, 0 },
    { "hexmax", "0x1.fffffffffffffp1023", 0x7fefffffffffffffULL, 0, 22, 0 },
    { "hextie", "0x1.00000000000008p0", 0x3ff0000000000000ULL, 0, 20, 0 },
    { "hexsubtie", "0x0.00000000000008p-1022", 0x0000000000000000ULL, ERANGE, 24, 0 },
    { "hexnodigit", "0xp1", 0x0000000000000000ULL, 0, 1, 0 },
    { "hexnop", "0x1.8", 0x3ff8000000000000ULL, 0, 5, 0 },

    { "inf", "inf", 0x7ff0000000000000ULL, 0, 3, 0 },
    { "infinity", "INFINITY", 0x7ff0000000000000ULL, 0, 8, 0 },
    { "neginf", "-inf", 0xfff0000000000000ULL, 0, 4, 1 },
    { "nan", "nan", 0x7fffffffffffffffULL, 0, 3, 0 },
    { "nanpayload", "nan(123)", 0x7fffffffffffffffULL, 0, 8, 0 },
    { "nancharpay", "nan(abc)", 0x7fffffffffffffffULL, 0, 8, 0 },
    { "negsnan", "-nan", 0xffffffffffffffffULL, 0, 4, 1 },
    { "nanempty", "nan()", 0x7fffffffffffffffULL, 0, 5, 0 },
};

static const STRTOF_CASE FloatCases[] =
{
    { "ftie", "1.000000059604644775390625", 0x3f800000U, 0, 26, 0 },
    { "fmaxexact", "3.40282346638528859811704183484516925440e38", 0x7f7fffffU, 0, 43, 0 },
    { "fjustover", "3.40282356779733661637539395458142568448e38", 0x7f800000U, ERANGE, 43, 0 },
    { "fmindenorm", "1.401298464324817070923729583289916131280e-45", 0x00000001U, 0, 45, 0 },
    { "finexact", "1e-42", 0x000002caU, 0, 5, 0 },
    { "foverflow", "1e39", 0x7f800000U, ERANGE, 4, 0 },
};

START_TEST(strtod_boundary)
{
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(DoubleCases); ++Index)
    {
        const STRTOD_CASE *Case = &DoubleCases[Index];
        char *End = NULL;
        unsigned long long Bits;
        double Result;
        int Error;

        errno = 0;
        Result = strtod(Case->Text, &End);
        memcpy(&Bits, &Result, sizeof(Bits));
        Error = errno;

        ok(Bits == Case->Bits, "strtod %s bits %I64x expected %I64x\n",
           Case->Name, Bits, Case->Bits);
        ok(Error == Case->Error, "strtod %s errno %d expected %d\n",
           Case->Name, Error, Case->Error);
        ok(End == Case->Text + Case->End, "strtod %s end %p expected %p\n",
           Case->Name, End, Case->Text + Case->End);
        ok((signbit(Result) != 0) == Case->Sign, "strtod %s sign %d expected %d\n",
           Case->Name, signbit(Result) != 0, Case->Sign);
    }

    for (Index = 0; Index < ARRAYSIZE(FloatCases); ++Index)
    {
        const STRTOF_CASE *Case = &FloatCases[Index];
        char *End = NULL;
        unsigned int Bits;
        float Result;
        int Error;

        errno = 0;
        Result = strtof(Case->Text, &End);
        memcpy(&Bits, &Result, sizeof(Bits));
        Error = errno;

        ok(Bits == Case->Bits, "strtof %s bits %x expected %x\n",
           Case->Name, Bits, Case->Bits);
        ok(Error == Case->Error, "strtof %s errno %d expected %d\n",
           Case->Name, Error, Case->Error);
        ok(End == Case->Text + Case->End, "strtof %s end %p expected %p\n",
           Case->Name, End, Case->Text + Case->End);
        ok((signbit(Result) != 0) == Case->Sign, "strtof %s sign %d expected %d\n",
           Case->Name, signbit(Result) != 0, Case->Sign);
    }
}
