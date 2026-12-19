/*
 * PROJECT:     LiberNT CRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Implementation of nan and nanf.
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <stdint.h>

double __cdecl nan(const char *Input)
{
    union
    {
        uint64_t Bits;
        double Value;
    } Result = { UINT64_C(0x7ff8000000000000) };

    (void)Input;
    return Result.Value;
}

float __cdecl nanf(const char *Input)
{
    union
    {
        uint32_t Bits;
        float Value;
    } Result = { UINT32_C(0x7fc00000) };

    (void)Input;
    return Result.Value;
}
