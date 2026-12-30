/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for atoi, atol and _atoi64
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

typedef int (__cdecl *PFN_ATOI)(const char *);
typedef long (__cdecl *PFN_ATOL)(const char *);
typedef __int64 (__cdecl *PFN_ATOI64)(const char *);

typedef struct _ATOI_CASE {
    const char *Input;
    long Expected;
} ATOI_CASE;

typedef struct _ATOI64_CASE {
    const char *Input;
    __int64 Expected;
} ATOI64_CASE;

static const ATOI_CASE Cases32[] =
{
    { "0", 0 },
    { "123", 123 },
    { "-123", -123 },
    { "+123", 123 },
    { " \t\r\n42", 42 },
    { " -42x", -42 },
    { "abc", 0 },
    { "+", 0 },
    { "-", 0 },
    { "  +000123abc", 123 },
    { "000", 0 },
    { "12 34", 12 },
    { "2147483647", 2147483647L },
    { "-2147483648", -2147483647L - 1 },
};

static const ATOI64_CASE Cases64[] =
{
    { "9223372036854775807", 9223372036854775807LL },
    { "-9223372036854775808", -9223372036854775807LL - 1LL },
    { "  +000123abc", 123 },
    { "-00000000000000000000000123", -123 },
};

START_TEST(_atoi)
{
    HMODULE Msvcrt = GetModuleHandleA("msvcrt.dll");
    PFN_ATOI p_atoi = (PFN_ATOI)GetProcAddress(Msvcrt, "atoi");
    PFN_ATOL p_atol = (PFN_ATOL)GetProcAddress(Msvcrt, "atol");
    PFN_ATOI64 p_atoi64 = (PFN_ATOI64)GetProcAddress(Msvcrt, "_atoi64");

    ok(p_atoi != NULL, "atoi is not exported\n");
    ok(p_atol != NULL, "atol is not exported\n");
    ok(p_atoi64 != NULL, "_atoi64 is not exported\n");
    if (!p_atoi || !p_atol || !p_atoi64)
        return;

    for (unsigned int i = 0; i < ARRAY_SIZE(Cases32); i++)
    {
        int IntResult = p_atoi(Cases32[i].Input);
        long LongResult = p_atol(Cases32[i].Input);
        __int64 Int64Result = p_atoi64(Cases32[i].Input);

        ok(IntResult == (int)Cases32[i].Expected,
           "case %u atoi result %d, expected %ld\n", i + 1, IntResult, Cases32[i].Expected);
        ok(LongResult == Cases32[i].Expected,
           "case %u atol result %ld, expected %ld\n", i + 1, LongResult, Cases32[i].Expected);
        ok(Int64Result == Cases32[i].Expected,
           "case %u _atoi64 result %I64d, expected %ld\n", i + 1, Int64Result, Cases32[i].Expected);
    }

    for (unsigned int i = 0; i < ARRAY_SIZE(Cases64); i++)
    {
        __int64 Int64Result = p_atoi64(Cases64[i].Input);

        ok(Int64Result == Cases64[i].Expected,
           "64-bit case %u _atoi64 result %I64d, expected %I64d\n",
           i + 1, Int64Result, Cases64[i].Expected);
    }
}
