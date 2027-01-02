/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Native Alpha signed and unsigned integer division runtime
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include "arithmetic.h"

static uint64_t DivideUnsigned(uint64_t Numerator, uint64_t Denominator, uint64_t *Remainder)
{
    uint64_t Bit = 1, Quotient = 0;
    if (!Denominator)
        KiAlphaArithmeticFault(ALPHA_ARITHMETIC_DIVIDE_BY_ZERO);
    while (Denominator <= (Numerator >> 1))
    {
        Denominator <<= 1;
        Bit <<= 1;
    }
    do
    {
        if (Numerator >= Denominator)
        {
            Numerator -= Denominator;
            Quotient |= Bit;
        }
        Denominator >>= 1;
        Bit >>= 1;
    } while (Bit);
    *Remainder = Numerator;
    return Quotient;
}

static uint64_t Magnitude(int64_t Value)
{
    return Value < 0 ? UINT64_C(0) - (uint64_t)Value : (uint64_t)Value;
}

int64_t _OtsDivide64(int64_t Numerator, int64_t Denominator)
{
    uint64_t Remainder, Quotient;
    Quotient = DivideUnsigned(Magnitude(Numerator), Magnitude(Denominator), &Remainder);
    if ((Numerator < 0) != (Denominator < 0))
        return Quotient == (UINT64_C(1) << 63) ? INT64_MIN : -(int64_t)Quotient;
    if (Quotient > INT64_MAX)
        KiAlphaArithmeticFault(ALPHA_ARITHMETIC_OVERFLOW);
    return (int64_t)Quotient;
}

int64_t _OtsRemainder64(int64_t Numerator, int64_t Denominator)
{
    uint64_t Remainder;
    if (Numerator == INT64_MIN && Denominator == -1)
        KiAlphaArithmeticFault(ALPHA_ARITHMETIC_OVERFLOW);
    DivideUnsigned(Magnitude(Numerator), Magnitude(Denominator), &Remainder);
    return Numerator < 0 ? -(int64_t)Remainder : (int64_t)Remainder;
}

uint64_t _OtsDivide64Unsigned(uint64_t Numerator, uint64_t Denominator)
{
    uint64_t Remainder;
    return DivideUnsigned(Numerator, Denominator, &Remainder);
}

uint64_t _OtsRemainder64Unsigned(uint64_t Numerator, uint64_t Denominator)
{
    uint64_t Remainder;
    DivideUnsigned(Numerator, Denominator, &Remainder);
    return Remainder;
}

int32_t _OtsDivide32(int32_t Numerator, int32_t Denominator)
{
    if (Numerator == INT32_MIN && Denominator == -1)
        KiAlphaArithmeticFault(ALPHA_ARITHMETIC_OVERFLOW);
    return (int32_t)_OtsDivide64(Numerator, Denominator);
}

int32_t _OtsRemainder32(int32_t Numerator, int32_t Denominator)
{
    if (Numerator == INT32_MIN && Denominator == -1)
        KiAlphaArithmeticFault(ALPHA_ARITHMETIC_OVERFLOW);
    return (int32_t)_OtsRemainder64(Numerator, Denominator);
}

uint32_t _OtsDivide32Unsigned(uint32_t Numerator, uint32_t Denominator)
{
    return (uint32_t)_OtsDivide64Unsigned(Numerator, Denominator);
}

uint32_t _OtsRemainder32Unsigned(uint32_t Numerator, uint32_t Denominator)
{
    return (uint32_t)_OtsRemainder64Unsigned(Numerator, Denominator);
}
