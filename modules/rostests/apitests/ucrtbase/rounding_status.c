/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Results, errno and floating-point status of trunc, round, rint and nearbyint
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fenv.h>
#include <float.h>
#include <math.h>
#include <string.h>

#define STATUS_MASK (_SW_INEXACT | _SW_UNDERFLOW | _SW_OVERFLOW | _SW_ZERODIVIDE | _SW_INVALID | _SW_DENORMAL)
#define INX _SW_INEXACT
#define INV _SW_INVALID

typedef double (__cdecl *PROUND)(double);
typedef float (__cdecl *PROUNDF)(float);

static const char *const Names[] = { "trunc", "round", "rint", "nearbyint" };

/* Outside amd64 round and roundf quiet a signaling NaN like the other functions, and on x86 the st(0) return quiets it anyway */
static void SignalingNanResult(unsigned long long *Bits, unsigned int *Status)
{
#ifndef _M_AMD64
    if ((*Bits & 0x7ff0000000000000ULL) == 0x7ff0000000000000ULL &&
        (*Bits & 0x000fffffffffffffULL) != 0 &&
        (*Bits & 0x0008000000000000ULL) == 0)
    {
        *Bits |= 0x0008000000000000ULL;
        *Status |= INV;
    }
#else
    UNREFERENCED_PARAMETER(Bits);
    UNREFERENCED_PARAMETER(Status);
#endif
}

static void SignalingNanResultF(unsigned int *Bits, unsigned int *Status)
{
#ifndef _M_AMD64
    if ((*Bits & 0x7f800000U) == 0x7f800000U && (*Bits & 0x007fffffU) != 0 && (*Bits & 0x00400000U) == 0)
    {
        *Bits |= 0x00400000U;
        *Status |= INV;
    }
#else
    UNREFERENCED_PARAMETER(Bits);
    UNREFERENCED_PARAMETER(Status);
#endif
}

START_TEST(rounding_status)
{
    static const struct
    {
        const char *Name;
        unsigned long long Input;
        unsigned long long Expected[4];
        unsigned int Status[4];
    } Cases[] =
    {
        { "+0", 0x0000000000000000ULL,
          { 0x0000000000000000ULL, 0x0000000000000000ULL, 0x0000000000000000ULL, 0x0000000000000000ULL }, { 0, 0, 0, 0 } },
        { "-0", 0x8000000000000000ULL,
          { 0x8000000000000000ULL, 0x8000000000000000ULL, 0x8000000000000000ULL, 0x8000000000000000ULL }, { 0, 0, 0, 0 } },
        { "0.5", 0x3fe0000000000000ULL,
          { 0x0000000000000000ULL, 0x3ff0000000000000ULL, 0x0000000000000000ULL, 0x0000000000000000ULL }, { 0, 0, INX, 0 } },
        { "-0.5", 0xbfe0000000000000ULL,
          { 0x8000000000000000ULL, 0xbff0000000000000ULL, 0x8000000000000000ULL, 0x8000000000000000ULL }, { 0, 0, INX, 0 } },
        { "largest below 0.5", 0x3fdfffffffffffffULL,
          { 0x0000000000000000ULL, 0x0000000000000000ULL, 0x0000000000000000ULL, 0x0000000000000000ULL }, { 0, 0, INX, 0 } },
        { "2.5", 0x4004000000000000ULL,
          { 0x4000000000000000ULL, 0x4008000000000000ULL, 0x4000000000000000ULL, 0x4000000000000000ULL }, { 0, 0, INX, 0 } },
        { "-3.5", 0xc00c000000000000ULL,
          { 0xc008000000000000ULL, 0xc010000000000000ULL, 0xc010000000000000ULL, 0xc010000000000000ULL }, { 0, 0, INX, 0 } },
        { "2^52 - 0.5", 0x432fffffffffffffULL,
          { 0x432ffffffffffffeULL, 0x4330000000000000ULL, 0x4330000000000000ULL, 0x4330000000000000ULL }, { 0, 0, INX, 0 } },
        { "2^52 + 1", 0x4330000000000001ULL,
          { 0x4330000000000001ULL, 0x4330000000000001ULL, 0x4330000000000001ULL, 0x4330000000000001ULL }, { 0, 0, 0, 0 } },
        { "1e300", 0x7e37e43c8800759cULL,
          { 0x7e37e43c8800759cULL, 0x7e37e43c8800759cULL, 0x7e37e43c8800759cULL, 0x7e37e43c8800759cULL }, { 0, 0, 0, 0 } },
        { "smallest subnormal", 0x0000000000000001ULL,
          { 0x0000000000000000ULL, 0x0000000000000000ULL, 0x0000000000000000ULL, 0x0000000000000000ULL }, { 0, 0, INX, 0 } },
        { "negative subnormal", 0x8000000000000001ULL,
          { 0x8000000000000000ULL, 0x8000000000000000ULL, 0x8000000000000000ULL, 0x8000000000000000ULL }, { 0, 0, INX, 0 } },
        { "+infinity", 0x7ff0000000000000ULL,
          { 0x7ff0000000000000ULL, 0x7ff0000000000000ULL, 0x7ff0000000000000ULL, 0x7ff0000000000000ULL }, { 0, 0, 0, 0 } },
        { "-infinity", 0xfff0000000000000ULL,
          { 0xfff0000000000000ULL, 0xfff0000000000000ULL, 0xfff0000000000000ULL, 0xfff0000000000000ULL }, { 0, 0, 0, 0 } },
        { "quiet NaN", 0x7ff8000000000123ULL,
          { 0x7ff8000000000123ULL, 0x7ff8000000000123ULL, 0x7ff8000000000123ULL, 0x7ff8000000000123ULL }, { 0, 0, 0, 0 } },
        { "negative quiet NaN", 0xfff8000000000000ULL,
          { 0xfff8000000000000ULL, 0xfff8000000000000ULL, 0xfff8000000000000ULL, 0xfff8000000000000ULL }, { 0, 0, 0, 0 } },
        { "signaling NaN", 0x7ff0000000000123ULL,
          { 0x7ff8000000000123ULL, 0x7ff0000000000123ULL, 0x7ff8000000000123ULL, 0x7ff8000000000123ULL }, { INV, 0, INV, INV } },
    };
    static const struct
    {
        const char *Name;
        unsigned int Input;
        unsigned int Expected[4];
        unsigned int Status[4];
    } CasesF[] =
    {
        { "0.5", 0x3f000000, { 0x00000000, 0x3f800000, 0x00000000, 0x00000000 }, { 0, 0, INX, 0 } },
        { "-2.5", 0xc0200000, { 0xc0000000, 0xc0400000, 0xc0000000, 0xc0000000 }, { 0, 0, INX, 0 } },
        { "largest below 0.5", 0x3effffff, { 0x00000000, 0x00000000, 0x00000000, 0x00000000 }, { 0, 0, INX, 0 } },
        { "2^23 - 0.5", 0x4affffff, { 0x4afffffe, 0x4b000000, 0x4b000000, 0x4b000000 }, { 0, 0, INX, 0 } },
        { "2^23 + 1", 0x4b000001, { 0x4b000001, 0x4b000001, 0x4b000001, 0x4b000001 }, { 0, 0, 0, 0 } },
        { "smallest subnormal", 0x00000001, { 0x00000000, 0x00000000, 0x00000000, 0x00000000 }, { 0, 0, INX, 0 } },
        { "+infinity", 0x7f800000, { 0x7f800000, 0x7f800000, 0x7f800000, 0x7f800000 }, { 0, 0, 0, 0 } },
        { "quiet NaN", 0x7fc00123, { 0x7fc00123, 0x7fc00123, 0x7fc00123, 0x7fc00123 }, { 0, 0, 0, 0 } },
        { "signaling NaN", 0x7f800123, { 0x7fc00123, 0x7f800123, 0x7fc00123, 0x7fc00123 }, { INV, 0, INV, INV } },
    };
    PROUND Functions[4];
    PROUNDF FunctionsF[4];
    unsigned int Index, Function;

    Functions[0] = trunc;
    Functions[1] = round;
    Functions[2] = rint;
    Functions[3] = nearbyint;
    FunctionsF[0] = truncf;
    FunctionsF[1] = roundf;
    FunctionsF[2] = rintf;
    FunctionsF[3] = nearbyintf;

    ok_int(fegetround(), FE_TONEAREST);

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        for (Function = 0; Function < ARRAYSIZE(Functions); Function++)
        {
            PROUND volatile Round = Functions[Function];
            unsigned long long Bits, Expected = Cases[Index].Expected[Function];
            unsigned int Status, ExpectedStatus = Cases[Index].Status[Function];
            double Input, Result;
            int Error;

            SignalingNanResult(&Expected, &ExpectedStatus);
#if defined(_M_IX86)
            /* Measured on Windows 11 WoW64: loading a subnormal input into
               the x87 register stack raises the denormal exception */
            if ((Cases[Index].Input & 0x7ff0000000000000ULL) == 0 &&
                (Cases[Index].Input & 0x000fffffffffffffULL) != 0)
                ExpectedStatus |= _SW_DENORMAL;
#endif
            memcpy(&Input, &Cases[Index].Input, sizeof(Input));
            errno = -1;
            _clearfp();
            Result = Round(Input);
            Status = _statusfp() & STATUS_MASK;
            Error = errno;
            memcpy(&Bits, &Result, sizeof(Bits));
            ok(Bits == Expected, "%s(%s) returned %#I64x, expected %#I64x\n",
               Names[Function], Cases[Index].Name, Bits, Expected);
            ok(Status == ExpectedStatus, "%s(%s) left status %#x, expected %#x\n",
               Names[Function], Cases[Index].Name, Status, ExpectedStatus);
            ok(Error == -1, "%s(%s) set errno to %d\n", Names[Function], Cases[Index].Name, Error);
        }
    }

    for (Index = 0; Index < ARRAYSIZE(CasesF); Index++)
    {
        for (Function = 0; Function < ARRAYSIZE(FunctionsF); Function++)
        {
            PROUNDF volatile Round = FunctionsF[Function];
            unsigned int Bits, Expected = CasesF[Index].Expected[Function];
            unsigned int Status, ExpectedStatus = CasesF[Index].Status[Function];
            float Input, Result;
            int Error;

            SignalingNanResultF(&Expected, &ExpectedStatus);
#if defined(_M_IX86)
            if ((CasesF[Index].Input & 0x7f800000U) == 0 &&
                (CasesF[Index].Input & 0x007fffffU) != 0)
                ExpectedStatus |= _SW_DENORMAL;
#endif
            memcpy(&Input, &CasesF[Index].Input, sizeof(Input));
            errno = -1;
            _clearfp();
            Result = Round(Input);
            Status = _statusfp() & STATUS_MASK;
            Error = errno;
            memcpy(&Bits, &Result, sizeof(Bits));
            ok(Bits == Expected, "%sf(%s) returned %#x, expected %#x\n",
               Names[Function], CasesF[Index].Name, Bits, Expected);
            ok(Status == ExpectedStatus, "%sf(%s) left status %#x, expected %#x\n",
               Names[Function], CasesF[Index].Name, Status, ExpectedStatus);
            ok(Error == -1, "%sf(%s) set errno to %d\n", Names[Function], CasesF[Index].Name, Error);
        }
    }
    _clearfp();
}
