/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS system libraries
 * FILE:            dll/win32/kernel32/wine/muldiv.c
 * PURPOSE:         
 * PROGRAMMER:      Casper S. Hornstrup
 *                  Gunnar Andre Dalsnes
 * UPDATE HISTORY:
 *                  Created 06/12/2002
 */

#include <k32.h>

/***********************************************************************
 *           MulDiv   (KERNEL32.@)
 * RETURNS
 *      Result of multiplication and division
 *      -1: Overflow occurred or Divisor was 0
 * FIXME! move to correct file
 *
 * @implemented
 */
INT
WINAPI
MulDiv(INT nNumber,
       INT nNumerator,
       INT nDenominator)
{
    ULARGE_INTEGER Result;
    ULONG Number;
    ULONG Numerator;
    ULONG Denominator;
    LONG Negative;
 
    /* Find out if this will be a negative result */
    Negative = nNumber ^ nNumerator ^ nDenominator;
 
    if ((nNumber == -2147483647 - 1 && nNumerator != 0) ||
        (nNumerator == -2147483647 - 1 && nNumber != 0))
    {
        return -1;
    }

    /* Turn all the parameters into absolute values */
    Number = nNumber < 0 ? 0UL - (ULONG)nNumber : (ULONG)nNumber;
    Numerator = nNumerator < 0 ? 0UL - (ULONG)nNumerator : (ULONG)nNumerator;
    Denominator = nDenominator < 0 ? 0UL - (ULONG)nDenominator : (ULONG)nDenominator;
 
    /* Calculate the result */
    Result.QuadPart = UInt32x32To64(Number, Numerator) + (Denominator / 2);
 
    /* Now check for overflow */
    if (Denominator > Result.HighPart)
    {
        /* Divide the product to get the quotient and remainder */
        Result.LowPart = RtlEnlargedUnsignedDivide(Result,
                                                   Denominator,
                                                   &Result.HighPart);
 
        /* Do the sign changes */
        if ((LONG)Result.LowPart >= 0)
        {
            return (Negative >= 0) ? (LONG)Result.LowPart : -(LONG)Result.LowPart;
        }
    }
 
    /* Return overflow */
    return - 1;
}

