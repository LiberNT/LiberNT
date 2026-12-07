/*
 * PROJECT:     LiberNT UCRT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     fabs, which clears the sign of every value, NaNs included
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <math.h>
#include <string.h>

double __cdecl fabs(double x)
{
    unsigned __int64 Bits;

    memcpy(&Bits, &x, sizeof(Bits));
    Bits &= ~(1ull << 63);
    memcpy(&x, &Bits, sizeof(x));
    return x;
}
