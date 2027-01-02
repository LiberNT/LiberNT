/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     High-bit quotients and remainders for extended division
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

START_TEST(RtlIntegerMath)
{
    static const struct
    {
        ULONGLONG Dividend;
        ULONG Divisor;
        ULONGLONG Quotient;
        ULONG Remainder;
    } Cases[] =
    {
        {0, 3, 0, 0},
        {0x7fffffffffffffffULL, 3, 0x2aaaaaaaaaaaaaaaULL, 1},
        {0x8000000000000000ULL, 3, 0x2aaaaaaaaaaaaaaaULL, 2},
        {0xffffffffffffffffULL, 3, 0x5555555555555555ULL, 0},
        {0xffffffffffffffffULL, 0xffffffff, 0x100000001ULL, 0},
        {0x8000000000000000ULL, 1, 0x8000000000000000ULL, 0}
    };

    for (ULONG Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        LARGE_INTEGER Value, Quotient;
        ULONG Remainder = 0xaaaaaaaa;

        Value.QuadPart = (LONGLONG)Cases[Index].Dividend;
        Quotient = RtlExtendedLargeIntegerDivide(Value, Cases[Index].Divisor, &Remainder);
        ok((ULONGLONG)Quotient.QuadPart == Cases[Index].Quotient, "Wrong quotient at %lu\n", Index);
        ok_long(Remainder, Cases[Index].Remainder);
        Quotient = RtlExtendedLargeIntegerDivide(Value, Cases[Index].Divisor, NULL);
        ok((ULONGLONG)Quotient.QuadPart == Cases[Index].Quotient, "No remainder at %lu\n", Index);
    }
}
