/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test scanf floating-point input boundary behavior against Windows 11
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Windows 11 scanf floating input semantics, oracle-harvested: hexadecimal
   input is accepted through every floating conversion (%lf/%le/%lg/%la
   alike), errno is never set even on overflow or flush-to-zero, degenerate
   inputs report EOF (-1) or matching failure (0) with no assignment, and
   0x without digits fails the conversion entirely rather than scanning
   the leading zero like strtod does */

typedef struct _SCANF_CASE
{
    const char *Name;
    const char *Format;
    const char *Text;
    unsigned long long Bits;
    int Error;
    int Count;
    int End;
    int Sign;
} SCANF_CASE;

static const SCANF_CASE DoubleCases[] =
{
    { "lf_tie1low", "%lf", "1.00000000000000011102230246251565404236316680908203125", 0x3ff0000000000000ULL, 0, 1, 55, 0 },
    { "lf_tie1up", "%lf", "1.00000000000000033306690738754696212708950042724609375", 0x3ff0000000000002ULL, 0, 1, 55, 0 },
    { "lf_mindenorm", "%lf", "4.94065645841246544176568792868221372365059802614324764e-324", 0x0000000000000001ULL, 0, 1, 60, 0 },
    { "lf_inexactdenorm", "%lf", "1e-320", 0x00000000000007e8ULL, 0, 1, 6, 0 },
    { "lf_belowmin", "%lf", "2.4703282292062327208828439643411068618252990130716238e-324", 0x0000000000000000ULL, 0, 1, 59, 0 },
    { "lf_overflow", "%lf", "1e309", 0x7ff0000000000000ULL, 0, 1, 5, 0 },
    { "lf_negoverflow", "%lf", "-1e309", 0xfff0000000000000ULL, 0, 1, 6, 1 },
    { "lf_maxexact", "%lf", "1.79769313486231570814527423731704356798070567525844996e308", 0x7fefffffffffffffULL, 0, 1, 59, 0 },
    { "lf_hexhalf", "%lf", "0x1.8p1", 0x4008000000000000ULL, 0, 1, 7, 0 },
    { "lf_hextie", "%lf", "0x1.00000000000008p0", 0x3ff0000000000000ULL, 0, 1, 20, 0 },
    { "lf_hexmin", "%lf", "0x1p-1074", 0x0000000000000001ULL, 0, 1, 9, 0 },
    { "lf_hexnodigit", "%lf", "0xp1", 0x0123456789abcdefULL, 0, 0, -1, 0 },
    { "la_hexhalf", "%la", "0x1.8p1", 0x4008000000000000ULL, 0, 1, 7, 0 },
    { "la_hextie", "%la", "0x1.00000000000008p0", 0x3ff0000000000000ULL, 0, 1, 20, 0 },
    { "la_dechalf", "%la", "1.5", 0x3ff8000000000000ULL, 0, 1, 3, 0 },
    { "le_hexhalf", "%le", "0x1.8p1", 0x4008000000000000ULL, 0, 1, 7, 0 },
    { "lg_hexhalf", "%lg", "0x1.8p1", 0x4008000000000000ULL, 0, 1, 7, 0 },
    { "lf_inf", "%lf", "inf", 0x7ff0000000000000ULL, 0, 1, 3, 0 },
    { "lf_infinity", "%lf", "INFINITY", 0x7ff0000000000000ULL, 0, 1, 8, 0 },
    { "lf_neginf", "%lf", "-inf", 0xfff0000000000000ULL, 0, 1, 4, 1 },
    { "lf_nan", "%lf", "nan", 0x7fffffffffffffffULL, 0, 1, 3, 0 },
    { "lf_nanpayload", "%lf", "nan(123)", 0x7fffffffffffffffULL, 0, 1, 8, 0 },
    { "lf_nancharpay", "%lf", "nan(abc)", 0x7fffffffffffffffULL, 0, 1, 8, 0 },
    { "lf_negsnan", "%lf", "-nan", 0xffffffffffffffffULL, 0, 1, 4, 1 },
    { "lf_width5", "%5lf", "1.5e300xyz", 0x4097700000000000ULL, 0, 1, 5, 0 },
    { "lf_width3tie", "%3lf", "1.00000000000000011102230246251565404236316680908203125", 0x3ff0000000000000ULL, 0, 1, 3, 0 },
    { "lf_widthhex", "%9lf", "0x1.8p1", 0x4008000000000000ULL, 0, 1, 7, 0 },
    { "lf_empty", "%lf", "", 0x0123456789abcdefULL, 0, -1, -1, 0 },
    { "lf_alpha", "%lf", "abc", 0x0123456789abcdefULL, 0, 0, -1, 0 },
    { "lf_dot", "%lf", ".", 0x0123456789abcdefULL, 0, -1, -1, 0 },
    { "lf_plusdot", "%lf", "+.", 0x0123456789abcdefULL, 0, -1, -1, 0 },
    { "lf_space", "%lf", "  1.5", 0x3ff8000000000000ULL, 0, 1, 5, 0 },
};


/* width-limited and suppressed conversion edges: the width budget interacts
   with token lexing, incomplete exponents are pushed back, and suppressed
   conversions consume input without counting as assignments */
static const SCANF_CASE EdgeCases[] =
{
    { "e_widthexp", "%4lf", "1.5e300", 0x0123456789abcdefULL, 0, 0, -1, 0 },
    { "e_widthnanpay", "%6lf", "nan(123)", 0x0123456789abcdefULL, 0, 0, -1, 0 },
    { "e_widthhexdot", "%4lf", "0x1.8p1", 0x3ff0000000000000ULL, 0, 1, 4, 0 },
    { "e_widthhexint", "%3lf", "0x1.8p1", 0x3ff0000000000000ULL, 0, 1, 3, 0 },
    { "e_width1digit", "%1lf", "5", 0x4014000000000000ULL, 0, 1, 1, 0 },
    { "e_width1dot", "%1lf", ".5", 0x0123456789abcdefULL, 0, 0, -1, 0 },
    { "e_widthspace", "%5lf", "  1.5", 0x3ff8000000000000ULL, 0, 1, 5, 0 },
    { "e_widthalpha", "%2lf", "abc", 0x0123456789abcdefULL, 0, 0, -1, 0 },
    { "e_widthexp5", "%5lf", "1.5e300", 0x4097700000000000ULL, 0, 1, 5, 0 },
    { "e_widthsign", "%1lf", "-5", 0x0123456789abcdefULL, 0, 0, -1, 0 },
    { "e_widthhexp", "%6lf", "0x1.8p1", 0x0123456789abcdefULL, 0, 0, -1, 0 },
    { "e_infexp", "%lf", "1.5e", 0x0123456789abcdefULL, 0, -1, -1, 0 },
    { "e_infnanpay", "%lf", "nan(12", 0x0123456789abcdefULL, 0, -1, -1, 0 },
};

/* suppressed conversions consume their input but do not count as assignments;
   %n still records what they consumed */
typedef struct _SCANF_SUPPRESS_CASE
{
    const char *Name;
    const char *Format;
    const char *Text;
    int UseChar;
    int Count;
    int End;
    int Char;
} SCANF_SUPPRESS_CASE;

static const SCANF_SUPPRESS_CASE SuppressCases[] =
{
    { "s_basicc", "%*lf%c", "1.5xyz", 1, 1, -1, 'x' },
    { "s_basicn", "%*lf%n", "1.5xyz", 0, 0, 3, 0 },
    { "s_nanc", "%*lf%c", "nan(123)x", 1, 1, -1, 'x' },
    { "s_hexc", "%*lf%c", "0x1.8p1z", 1, 1, -1, 'z' },
    { "s_alphac", "%*lf%c", "abc", 1, 0, -1, 0 },
    { "s_emptyc", "%*lf%c", "", 1, -1, -1, 0 },
};

/* the wide entry point shares the conversion machinery: the same bit-exact
   boundary semantics pinned through swscanf */
typedef struct _SCANF_WIDE_CASE
{
    const char *Name;
    const wchar_t *Format;
    const wchar_t *Text;
    unsigned long long Bits;
    int Error;
    int Count;
    int End;
    int Sign;
} SCANF_WIDE_CASE;

static const SCANF_WIDE_CASE WideCases[] =
{
    { "wlf_tie1low", L"%lf", L"1.00000000000000011102230246251565404236316680908203125", 0x3ff0000000000000ULL, 0, 1, 55, 0 },
    { "wlf_tie1up", L"%lf", L"1.00000000000000033306690738754696212708950042724609375", 0x3ff0000000000002ULL, 0, 1, 55, 0 },
    { "wlf_mindenorm", L"%lf", L"4.94065645841246544176568792868221372365059802614324764e-324", 0x0000000000000001ULL, 0, 1, 60, 0 },
    { "wlf_inexactdenorm", L"%lf", L"1e-320", 0x00000000000007e8ULL, 0, 1, 6, 0 },
    { "wlf_belowmin", L"%lf", L"2.4703282292062327208828439643411068618252990130716238e-324", 0x0000000000000000ULL, 0, 1, 59, 0 },
    { "wlf_overflow", L"%lf", L"1e309", 0x7ff0000000000000ULL, 0, 1, 5, 0 },
    { "wlf_negoverflow", L"%lf", L"-1e309", 0xfff0000000000000ULL, 0, 1, 6, 1 },
    { "wlf_hexhalf", L"%lf", L"0x1.8p1", 0x4008000000000000ULL, 0, 1, 7, 0 },
    { "wlf_hextie", L"%lf", L"0x1.00000000000008p0", 0x3ff0000000000000ULL, 0, 1, 20, 0 },
    { "wlf_hexnodigit", L"%lf", L"0xp1", 0x0123456789abcdefULL, 0, 0, -1, 0 },
    { "wlf_inf", L"%lf", L"inf", 0x7ff0000000000000ULL, 0, 1, 3, 0 },
    { "wlf_nan", L"%lf", L"nan", 0x7fffffffffffffffULL, 0, 1, 3, 0 },
    { "wlf_nanpayload", L"%lf", L"nan(123)", 0x7fffffffffffffffULL, 0, 1, 8, 0 },
    { "wlf_negsnan", L"%lf", L"-nan", 0xffffffffffffffffULL, 0, 1, 4, 1 },
    { "wlf_width5", L"%5lf", L"1.5e300xyz", 0x4097700000000000ULL, 0, 1, 5, 0 },
    { "wlf_widthhex", L"%9lf", L"0x1.8p1", 0x4008000000000000ULL, 0, 1, 7, 0 },
    { "wlf_empty", L"%lf", L"", 0x0123456789abcdefULL, 0, -1, -1, 0 },
    { "wlf_alpha", L"%lf", L"abc", 0x0123456789abcdefULL, 0, 0, -1, 0 },
    { "wlf_dot", L"%lf", L".", 0x0123456789abcdefULL, 0, -1, -1, 0 },
    { "wlf_space", L"%lf", L"  1.5", 0x3ff8000000000000ULL, 0, 1, 5, 0 },
};

START_TEST(scanf_boundary)
{
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(DoubleCases); ++Index)
    {
        const SCANF_CASE *Case = &DoubleCases[Index];
        double Result;
        unsigned long long Bits;
        static const unsigned long long Untouched = 0x0123456789abcdefULL;
        char FormatN[32];
        int End = -1;
        int Count;
        int Error;

        snprintf(FormatN, sizeof(FormatN), "%s%%n", Case->Format);
        memcpy(&Result, &Untouched, sizeof(Result));
        errno = 0;
        Count = sscanf(Case->Text, FormatN, &Result, &End);
        memcpy(&Bits, &Result, sizeof(Bits));
        Error = errno;

        ok(Bits == Case->Bits, "scanf %s bits %I64x expected %I64x\n",
           Case->Name, Bits, Case->Bits);
        ok(Error == Case->Error, "scanf %s errno %d expected %d\n",
           Case->Name, Error, Case->Error);
        ok(Count == Case->Count, "scanf %s count %d expected %d\n",
           Case->Name, Count, Case->Count);
        ok(End == Case->End, "scanf %s end %d expected %d\n",
           Case->Name, End, Case->End);
        ok((signbit(Result) != 0) == Case->Sign, "scanf %s sign %d expected %d\n",
           Case->Name, signbit(Result) != 0, Case->Sign);
    }

    /* single precision: the float tie rounds down to even, the inexact
       subnormal keeps errno clear */
    {
        static const struct
        {
            const char *Name;
            const char *Text;
            unsigned int Bits;
            int Error;
            int Count;
            int End;
            int Sign;
        } FloatCases[] =
        {
            { "f_ftie", "1.000000059604644775390625", 0x3f800000U, 0, 1, 26, 0 },
            { "f_finexact", "1e-42", 0x000002caU, 0, 1, 5, 0 },
        };

        for (Index = 0; Index < ARRAYSIZE(FloatCases); ++Index)
        {
            float Result = 0.0f;
            unsigned int Bits;
            int End = -1;
            int Count;
            int Error;

            errno = 0;
            Count = sscanf(FloatCases[Index].Text, "%f%n", &Result, &End);
            memcpy(&Bits, &Result, sizeof(Bits));
            Error = errno;

            ok(Bits == FloatCases[Index].Bits, "scanf %s bits %x expected %x\n",
               FloatCases[Index].Name, Bits, FloatCases[Index].Bits);
            ok(Error == FloatCases[Index].Error, "scanf %s errno %d expected %d\n",
               FloatCases[Index].Name, Error, FloatCases[Index].Error);
            ok(Count == FloatCases[Index].Count, "scanf %s count %d expected %d\n",
               FloatCases[Index].Name, Count, FloatCases[Index].Count);
            ok(End == FloatCases[Index].End, "scanf %s end %d expected %d\n",
               FloatCases[Index].Name, End, FloatCases[Index].End);
            ok((signbit(Result) != 0) == FloatCases[Index].Sign, "scanf %s sign %d expected %d\n",
               FloatCases[Index].Name, signbit(Result) != 0, FloatCases[Index].Sign);
        }
    }

    for (Index = 0; Index < ARRAYSIZE(EdgeCases); ++Index)
    {
        const SCANF_CASE *Case = &EdgeCases[Index];
        double Result;
        unsigned long long Bits;
        static const unsigned long long Untouched = 0x0123456789abcdefULL;
        char FormatN[32];
        int End = -1;
        int Count;
        int Error;

        snprintf(FormatN, sizeof(FormatN), "%s%%n", Case->Format);
        memcpy(&Result, &Untouched, sizeof(Result));
        errno = 0;
        Count = sscanf(Case->Text, FormatN, &Result, &End);
        memcpy(&Bits, &Result, sizeof(Bits));
        Error = errno;

        ok(Bits == Case->Bits, "scanf %s bits %I64x expected %I64x\n",
           Case->Name, Bits, Case->Bits);
        ok(Error == Case->Error, "scanf %s errno %d expected %d\n",
           Case->Name, Error, Case->Error);
        ok(Count == Case->Count, "scanf %s count %d expected %d\n",
           Case->Name, Count, Case->Count);
        ok(End == Case->End, "scanf %s end %d expected %d\n",
           Case->Name, End, Case->End);
        ok((signbit(Result) != 0) == Case->Sign, "scanf %s sign %d expected %d\n",
           Case->Name, signbit(Result) != 0, Case->Sign);
    }

    for (Index = 0; Index < ARRAYSIZE(SuppressCases); ++Index)
    {
        const SCANF_SUPPRESS_CASE *Case = &SuppressCases[Index];
        int End = -1;
        char CharDest = 0;
        int Char;
        int Count;
        int Error;

        /* a suppressed conversion consumes no argument, so the first
           variadic argument belongs to %c or %n */
        errno = 0;
        if (Case->UseChar)
            Count = sscanf(Case->Text, Case->Format, &CharDest);
        else
            Count = sscanf(Case->Text, Case->Format, &End);
        Char = (unsigned char)CharDest;
        Error = errno;

        ok(Error == 0, "scanf %s errno %d expected 0\n",
           Case->Name, Error);
        ok(Count == Case->Count, "scanf %s count %d expected %d\n",
           Case->Name, Count, Case->Count);
        ok(End == Case->End, "scanf %s end %d expected %d\n",
           Case->Name, End, Case->End);
        ok(Char == Case->Char, "scanf %s char %d expected %d\n",
           Case->Name, Char, Case->Char);
    }

    for (Index = 0; Index < ARRAYSIZE(WideCases); ++Index)
    {
        const SCANF_WIDE_CASE *Case = &WideCases[Index];
        double Result;
        unsigned long long Bits;
        static const unsigned long long Untouched = 0x0123456789abcdefULL;
        wchar_t FormatN[32];
        int End = -1;
        int Count;
        int Error;

        _snwprintf(FormatN, sizeof(FormatN) / sizeof(FormatN[0]), L"%ls%%n", Case->Format);
        FormatN[(sizeof(FormatN) / sizeof(FormatN[0])) - 1] = L'\0';
        memcpy(&Result, &Untouched, sizeof(Result));
        errno = 0;
        Count = swscanf(Case->Text, FormatN, &Result, &End);
        memcpy(&Bits, &Result, sizeof(Bits));
        Error = errno;

        ok(Bits == Case->Bits, "scanf %s bits %I64x expected %I64x\n",
           Case->Name, Bits, Case->Bits);
        ok(Error == Case->Error, "scanf %s errno %d expected %d\n",
           Case->Name, Error, Case->Error);
        ok(Count == Case->Count, "scanf %s count %d expected %d\n",
           Case->Name, Count, Case->Count);
        ok(End == Case->End, "scanf %s end %d expected %d\n",
           Case->Name, End, Case->End);
        ok((signbit(Result) != 0) == Case->Sign, "scanf %s sign %d expected %d\n",
           Case->Name, signbit(Result) != 0, Case->Sign);
    }
}
