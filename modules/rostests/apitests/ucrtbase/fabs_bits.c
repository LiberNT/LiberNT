/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Call fabs with the exact input representation
 * COPYRIGHT:   Copyright 2026 Vivyy <21315274+enginelesscc@users.noreply.github.com>
 */

#include <string.h>

unsigned long long __cdecl CallFabsBits(double (__cdecl *Function)(double), unsigned long long Bits)
{
    double Value;
    memcpy(&Value, &Bits, sizeof(Value));
    Value = Function(Value);
    memcpy(&Bits, &Value, sizeof(Bits));
    return Bits;
}
