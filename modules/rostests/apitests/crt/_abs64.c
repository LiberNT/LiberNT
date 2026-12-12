/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _abs64
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

typedef __int64 (__cdecl *PFN_ABS64)(__int64);

typedef struct _ABS64_CASE {
    unsigned __int64 Input;
    unsigned __int64 Expected;
} ABS64_CASE;

static const ABS64_CASE Cases[] =
{
    { 0x0000000000000000ULL, 0x0000000000000000ULL },
    { 0x0000000000000001ULL, 0x0000000000000001ULL },
    { 0xffffffffffffffffULL, 0x0000000000000001ULL },
    { 0x000000000000002aULL, 0x000000000000002aULL },
    { 0xffffffffffffffd6ULL, 0x000000000000002aULL },
    { 0x000000007fffffffULL, 0x000000007fffffffULL },
    { 0xffffffff80000000ULL, 0x0000000080000000ULL },
    { 0x0000000080000000ULL, 0x0000000080000000ULL },
    { 0x7fffffffffffffffULL, 0x7fffffffffffffffULL },
    { 0x8000000000000001ULL, 0x7fffffffffffffffULL },
    { 0x8000000000000000ULL, 0x8000000000000000ULL },
    { 0x123456789abcdef0ULL, 0x123456789abcdef0ULL },
    { 0xedcba98765432110ULL, 0x123456789abcdef0ULL },
};

START_TEST(_abs64)
{
    HMODULE Msvcrt = GetModuleHandleA("msvcrt.dll");
    PFN_ABS64 p_abs64;
    unsigned int i;

    p_abs64 = (PFN_ABS64)GetProcAddress(Msvcrt, "_abs64");
    ok(p_abs64 != NULL, "_abs64 is not exported\n");
    if (!p_abs64)
        return;

    for (i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        union { unsigned __int64 Bits; __int64 Value; } Input;
        unsigned __int64 Result;

        Input.Bits = Cases[i].Input;
        Result = (unsigned __int64)p_abs64(Input.Value);
        trace("case %u input %I64x result %I64x\n", i + 1, Cases[i].Input, Result);
        ok(Result == Cases[i].Expected, "case %u input %I64x result %I64x, expected %I64x\n",
           i + 1, Cases[i].Input, Result, Cases[i].Expected);
    }
}
