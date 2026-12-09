/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for legacy floating-point helper exports
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <math.h>
#include <string.h>

#define KEEP_ERRNO 12345
#define STATUS_MASK 0x8001f

typedef float (__cdecl *SCALBF)(float, long);
typedef float (__cdecl *F1)(float);
typedef float (__cdecl *F2)(float, float);

typedef struct
{
    const char *Name;
    unsigned long InputBits;
    long Scale;
    unsigned long ResultBits;
    unsigned int Status;
    int Error;
} SCALE_CASE;

typedef struct
{
    const char *Name;
    unsigned long InputBits;
    unsigned long ResultBits;
    unsigned int Status;
    int Error;
} UNARY_CASE;

typedef struct
{
    const char *Name;
    unsigned long InputBits;
    unsigned long TowardBits;
    unsigned long ResultBits;
    unsigned int Status;
    int Error;
} BINARY_CASE;

static float FloatFromBits(unsigned long Bits)
{
    float Value;

    memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

static unsigned long BitsFromFloat(float Value)
{
    unsigned long Bits;

    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}

START_TEST(float_legacy)
{
    static const SCALE_CASE ScaleCases[] =
    {
        { "1,0", 0x3f800000, 0, 0x3f800000, 0, KEEP_ERRNO },
        { "1,1", 0x3f800000, 1, 0x40000000, 0, KEEP_ERRNO },
        { "1,-1", 0x3f800000, -1, 0x3f000000, 0, KEEP_ERRNO },
        { "1,127", 0x3f800000, 127, 0x7f000000, 0, KEEP_ERRNO },
        { "1,128", 0x3f800000, 128, 0x7f800000, 0x5, ERANGE },
        { "1,-126", 0x3f800000, -126, 0x00800000, 0, KEEP_ERRNO },
        { "1,-127", 0x3f800000, -127, 0x00000000, 0, KEEP_ERRNO },
        { "1,-149", 0x3f800000, -149, 0x00000001, 0, KEEP_ERRNO },
        { "1,-150", 0x3f800000, -150, 0x00000000, 0, KEEP_ERRNO },
        { "-1,-127", 0xbf800000, -127, 0x80000000, 0, KEEP_ERRNO },
        { "1.5,-128", 0x3fc00000, -128, 0x00300000, 0, KEEP_ERRNO },
        { "1.5,-127", 0x3fc00000, -127, 0x00400000, 0, KEEP_ERRNO },
        { "1.5,-149", 0x3fc00000, -149, 0x00000001, 0, KEEP_ERRNO },
        { "max,1", 0x7f7fffff, 1, 0x7f800000, 0x5, ERANGE },
        { "min,-1", 0x00800000, -1, 0x00000000, 0, KEEP_ERRNO },
        { "min,-2", 0x00800000, -2, 0x00200000, 0, KEEP_ERRNO },
        { "maxsub,-1", 0x007fffff, -1, 0x001fffff, 0, KEEP_ERRNO },
        { "maxsub,1", 0x007fffff, 1, 0x00fffffe, 0, KEEP_ERRNO },
        { "halfmin,1", 0x00400000, 1, 0x00800000, 0, KEEP_ERRNO },
        { "minsub,-1", 0x00000001, -1, 0x00000000, 0, KEEP_ERRNO },
        { "minsub,1", 0x00000001, 1, 0x00000002, 0, KEEP_ERRNO },
        { "inf,1", 0x7f800000, 1, 0x7f800000, 0, KEEP_ERRNO },
        { "nan,1", 0x7fc00000, 1, 0x7fc00000, 0, EDOM },
        { "nan,-1", 0x7fc00000, -1, 0x7fc00000, 0x1, EDOM },
        { "snan,1", 0x7fa12345, 1, 0x7fe12345, 0, EDOM },
        { "snan,0", 0x7fa12345, 0, 0x7fe12345, 0, EDOM },
        { "snan,-1", 0x7fa12345, -1, 0x7fe12345, 0x1, EDOM },
        { "minsub,longmax", 0x00000001, 0x7fffffff, 0x7f800000, 0x5, ERANGE },
        { "negminsub,longmax", 0x80000001, 0x7fffffff, 0xff800000, 0x5, ERANGE },
    };
    static const UNARY_CASE LogCases[] =
    {
        { "1", 0x3f800000, 0x00000000, 0, KEEP_ERRNO },
        { "half", 0x3f000000, 0xbf800000, 0, KEEP_ERRNO },
        { "2", 0x40000000, 0x3f800000, 0, KEEP_ERRNO },
        { "max", 0x7f7fffff, 0x42fe0000, 0, KEEP_ERRNO },
        { "min", 0x00800000, 0xc2fc0000, 0, KEEP_ERRNO },
        { "minsub", 0x00000001, 0xc3150000, 0, KEEP_ERRNO },
        { "zero", 0x00000000, 0xff800000, 0x8, ERANGE },
        { "negzero", 0x80000000, 0xff800000, 0x8, ERANGE },
        { "inf", 0x7f800000, 0x7f800000, 0, KEEP_ERRNO },
        { "neg2", 0xc0000000, 0x3f800000, 0, KEEP_ERRNO },
    };
    static const BINARY_CASE NextCases[] =
    {
        { "zero,pos", 0x00000000, 0x3f800000, 0x00000001, 0x3, ERANGE },
        { "zero,neg", 0x00000000, 0xbf800000, 0x80000001, 0x3, ERANGE },
        { "1,2", 0x3f800000, 0x40000000, 0x3f800001, 0, KEEP_ERRNO },
        { "1,0", 0x3f800000, 0x00000000, 0x3f7fffff, 0, KEEP_ERRNO },
        { "1,1", 0x3f800000, 0x3f800000, 0x3f800000, 0, KEEP_ERRNO },
        { "max,inf", 0x7f7fffff, 0x7f800000, 0x7f800000, 0x5, ERANGE },
        { "negmax,ninf", 0xff7fffff, 0xff800000, 0xff800000, 0x5, ERANGE },
        { "minsub,zero", 0x00000001, 0x00000000, 0x00000000, 0x80003, ERANGE },
        { "negminsub,zero", 0x80000001, 0x00000000, 0x80000000, 0x80003, ERANGE },
        { "nan,1", 0x7fc00000, 0x3f800000, 0x7fc00000, 0, KEEP_ERRNO },
        { "1,nan", 0x3f800000, 0x7fc00000, 0x7fc00000, 0, KEEP_ERRNO },
        { "inf,1", 0x7f800000, 0x3f800000, 0x7f7fffff, 0, KEEP_ERRNO },
    };
    HMODULE Ucrt = GetModuleHandleW(L"ucrtbase.dll");
    SCALBF pScalbf = (SCALBF)(PVOID)GetProcAddress(Ucrt, "_scalbf");
    F1 pLogbf = (F1)(PVOID)GetProcAddress(Ucrt, "_logbf");
    F2 pNextafterf = (F2)(PVOID)GetProcAddress(Ucrt, "_nextafterf");
    unsigned int Index;

    ok(pScalbf != NULL && pLogbf != NULL && pNextafterf != NULL,
       "exports %p %p %p\n", pScalbf, pLogbf, pNextafterf);
    if (!pScalbf || !pLogbf || !pNextafterf)
    {
        skip("legacy floating-point helpers are not exported\n");
        return;
    }

    for (Index = 0; Index < ARRAYSIZE(ScaleCases); Index++)
    {
        const SCALE_CASE *Row = &ScaleCases[Index];
        float Result;
        unsigned int Status;
        int Error;

        errno = KEEP_ERRNO;
        _clearfp();
        Result = pScalbf(FloatFromBits(Row->InputBits), Row->Scale);
        Status = _statusfp() & STATUS_MASK;
        Error = errno;
        ok(BitsFromFloat(Result) == Row->ResultBits && Status == Row->Status && Error == Row->Error,
           "_scalbf(%s) returned %08lx status %x errno %d, expected %08lx status %x errno %d\n",
           Row->Name, BitsFromFloat(Result), Status, Error, Row->ResultBits, Row->Status, Row->Error);
    }

    for (Index = 0; Index < ARRAYSIZE(LogCases); Index++)
    {
        const UNARY_CASE *Row = &LogCases[Index];
        float Result;
        unsigned int Status;
        int Error;

        errno = KEEP_ERRNO;
        _clearfp();
        Result = pLogbf(FloatFromBits(Row->InputBits));
        Status = _statusfp() & STATUS_MASK;
        Error = errno;
        ok(BitsFromFloat(Result) == Row->ResultBits && Status == Row->Status && Error == Row->Error,
           "_logbf(%s) returned %08lx status %x errno %d, expected %08lx status %x errno %d\n",
           Row->Name, BitsFromFloat(Result), Status, Error, Row->ResultBits, Row->Status, Row->Error);
    }

    for (Index = 0; Index < ARRAYSIZE(NextCases); Index++)
    {
        const BINARY_CASE *Row = &NextCases[Index];
        float Result;
        unsigned int Status;
        int Error;

        errno = KEEP_ERRNO;
        _clearfp();
        Result = pNextafterf(FloatFromBits(Row->InputBits), FloatFromBits(Row->TowardBits));
        Status = _statusfp() & STATUS_MASK;
        Error = errno;
        ok(BitsFromFloat(Result) == Row->ResultBits && Status == Row->Status && Error == Row->Error,
           "_nextafterf(%s) returned %08lx status %x errno %d, expected %08lx status %x errno %d\n",
           Row->Name, BitsFromFloat(Result), Status, Error, Row->ResultBits, Row->Status, Row->Error);
    }
}
