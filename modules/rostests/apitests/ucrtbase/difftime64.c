/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Validate timestamp difference behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static unsigned InvalidParameters;

static void __cdecl
CountInvalidParameter(const wchar_t *Expression, const wchar_t *Function,
                      const wchar_t *File, unsigned Line, uintptr_t Reserved)
{
    ++InvalidParameters;
}

typedef struct
{
    unsigned long long Bits;
    int Error;
    unsigned int Handlers;
} DIFFTIME_EXPECTED;

static const struct { __time32_t End; __time32_t Start; } Cases32[] =
{
    {0, 0}, {1, 0}, {0, 1}, {3, 2147483647}, {2147483647, 3},
    {2147483647, 0}, {0, 2147483647}, {-1, 0}, {0, -1}, {-1, -1},
    {-2147483647 - 1, 0}, {0, -2147483647 - 1}
};

static const DIFFTIME_EXPECTED Expected32[] =
{
        {0x0,7,0},
        {0x3ff0000000000000,7,0},
        {0xbff0000000000000,7,0},
        {0xc1dfffffff000000,7,0},
        {0x41dfffffff000000,7,0},
        {0x41dfffffffc00000,7,0},
        {0xc1dfffffffc00000,7,0},
        {0x0,22,0},
        {0x0,22,0},
        {0x0,22,0},
        {0x0,22,0},
        {0x0,22,0},
};

static const struct { __time64_t End; __time64_t Start; } Cases64[] =
{
    {0, 0}, {1, 0}, {0, 1}, {2147483650LL, 2147483647LL},
    {2147483647LL, 2147483650LL}, {4102444800LL, 1}, {1, 4102444800LL},
    {9223372036854775807LL, 0}, {0, 9223372036854775807LL},
    {-1, 0}, {0, -1}, {-1, -1},
    {(-9223372036854775807LL - 1), 0}, {0, (-9223372036854775807LL - 1)}
};

static const DIFFTIME_EXPECTED Expected64[] =
{
        {0x0,7,0},
        {0x3ff0000000000000,7,0},
        {0xbff0000000000000,7,0},
        {0x4008000000000000,7,0},
        {0xc008000000000000,7,0},
        {0x41ee90cadfe00000,7,0},
        {0xc1ee90cadfe00000,7,0},
        {0x43e0000000000000,7,0},
        {0xc3e0000000000000,7,0},
        {0x0,22,0},
        {0x0,22,0},
        {0x0,22,0},
        {0x0,22,0},
        {0x0,22,0},
};

START_TEST(difftime64)
{
    unsigned int Index;

    _set_invalid_parameter_handler(CountInvalidParameter);

    for (Index = 0; Index < ARRAYSIZE(Cases32); ++Index)
    {
        double Result;
        unsigned long long Bits = 0;
        int Error;

        errno = 7;
        InvalidParameters = 0;
        Result = _difftime32(Cases32[Index].End, Cases32[Index].Start);
        Error = errno;
        memcpy(&Bits, &Result, sizeof(Bits));
        ok(Bits == Expected32[Index].Bits, "d32%u bits %I64x expected %I64x\n", Index, Bits, Expected32[Index].Bits);
        ok(Error == Expected32[Index].Error, "d32%u errno %d expected %d\n", Index, Error, Expected32[Index].Error);
        ok(InvalidParameters == Expected32[Index].Handlers, "d32%u handlers %u expected %u\n", Index, InvalidParameters, Expected32[Index].Handlers);
    }

    for (Index = 0; Index < ARRAYSIZE(Cases64); ++Index)
    {
        double Result;
        unsigned long long Bits = 0;
        int Error;

        errno = 7;
        InvalidParameters = 0;
        Result = _difftime64(Cases64[Index].End, Cases64[Index].Start);
        Error = errno;
        memcpy(&Bits, &Result, sizeof(Bits));
        ok(Bits == Expected64[Index].Bits, "d64%u bits %I64x expected %I64x\n", Index, Bits, Expected64[Index].Bits);
        ok(Error == Expected64[Index].Error, "d64%u errno %d expected %d\n", Index, Error, Expected64[Index].Error);
        ok(InvalidParameters == Expected64[Index].Handlers, "d64%u handlers %u expected %u\n", Index, InvalidParameters, Expected64[Index].Handlers);
    }
}
