/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Win32 integer scaling with nearest rounding
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <debug.h>

INT
WINAPI
MulDiv(INT Value, INT Numerator, INT Denominator)
{
    LONGLONG Product = (LONGLONG)Value * Numerator;
    LONGLONG Divisor = Denominator;
    LONGLONG Rounded;

    if (!Divisor)
        return -1;
    if (!Product)
        return 0;

    /* Windows rejects a nonzero product involving a factor whose
     * magnitude cannot be represented in a signed INT. */
    if (Value == MINLONG || Numerator == MINLONG)
        return -1;

    if (Divisor < 0)
    {
        Divisor = -Divisor;
        Product = -Product;
    }
    ASSERT(Divisor > 0);
    /* Bias away from zero before the truncating signed division. */
    Rounded = (Product + (Product < 0 ? -(Divisor / 2) : Divisor / 2)) / Divisor;
    if (Rounded < -MAXLONG || Rounded > MAXLONG)
        return -1;
    return (INT)Rounded;
}
