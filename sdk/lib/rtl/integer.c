/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     LARGE_INTEGER arithmetic and byte order for callers of the out-of-line ABI
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

#undef RtlUshortByteSwap
#undef RtlUlongByteSwap
#undef RtlUlonglongByteSwap

static LARGE_INTEGER
RtlpIntegerBits(ULONGLONG Bits)
{
    LARGE_INTEGER Value;

    Value.QuadPart = (LONGLONG)Bits;
    return Value;
}

LARGE_INTEGER
NTAPI
RtlConvertLongToLargeInteger(LONG Value)
{
    return RtlpIntegerBits((ULONGLONG)(LONGLONG)Value);
}

LARGE_INTEGER
NTAPI
RtlConvertUlongToLargeInteger(ULONG Value)
{
    return RtlpIntegerBits(Value);
}

LARGE_INTEGER
NTAPI
RtlLargeIntegerAdd(LARGE_INTEGER Left, LARGE_INTEGER Right)
{
    return RtlpIntegerBits((ULONGLONG)Left.QuadPart + (ULONGLONG)Right.QuadPart);
}

LARGE_INTEGER
NTAPI
RtlLargeIntegerSubtract(LARGE_INTEGER Left, LARGE_INTEGER Right)
{
    return RtlpIntegerBits((ULONGLONG)Left.QuadPart - (ULONGLONG)Right.QuadPart);
}

LARGE_INTEGER
NTAPI
RtlLargeIntegerNegate(LARGE_INTEGER Value)
{
    return RtlpIntegerBits(0ULL - (ULONGLONG)Value.QuadPart);
}

LARGE_INTEGER
NTAPI
RtlLargeIntegerShiftLeft(LARGE_INTEGER Value, CCHAR Shift)
{
    return RtlpIntegerBits((ULONGLONG)Value.QuadPart << (Shift & 63));
}

LARGE_INTEGER
NTAPI
RtlLargeIntegerShiftRight(LARGE_INTEGER Value, CCHAR Shift)
{
    return RtlpIntegerBits((ULONGLONG)Value.QuadPart >> (Shift & 63));
}

LARGE_INTEGER
NTAPI
RtlLargeIntegerArithmeticShift(LARGE_INTEGER Value, CCHAR Shift)
{
    return RtlpIntegerBits((ULONGLONG)(Value.QuadPart >> (Shift & 63)));
}

LARGE_INTEGER
NTAPI
RtlEnlargedIntegerMultiply(LONG Left, LONG Right)
{
    return RtlpIntegerBits((ULONGLONG)((LONGLONG)Left * Right));
}

LARGE_INTEGER
NTAPI
RtlEnlargedUnsignedMultiply(ULONG Left, ULONG Right)
{
    return RtlpIntegerBits((ULONGLONG)Left * Right);
}

LARGE_INTEGER
NTAPI
RtlExtendedIntegerMultiply(LARGE_INTEGER Value, LONG Factor)
{
    return RtlpIntegerBits((ULONGLONG)Value.QuadPart * (ULONGLONG)(LONGLONG)Factor);
}

static ULONGLONG
RtlpDivideUnsigned(ULONGLONG Dividend, ULONG Divisor, PULONG Remainder)
{
    ULONGLONG Quotient = Dividend / Divisor;

    if (Remainder)
    {
        ULONG Residue = (ULONG)(Dividend - Quotient * Divisor);

        ASSERT(Residue < Divisor);
        *Remainder = Residue;
    }
    return Quotient;
}

ULONG
NTAPI
RtlEnlargedUnsignedDivide(ULARGE_INTEGER Dividend, ULONG Divisor, PULONG Remainder)
{
    return (ULONG)RtlpDivideUnsigned(Dividend.QuadPart, Divisor, Remainder);
}

LARGE_INTEGER
NTAPI
RtlExtendedLargeIntegerDivide(LARGE_INTEGER Dividend, ULONG Divisor, PULONG Remainder)
{
    return RtlpIntegerBits(RtlpDivideUnsigned((ULONGLONG)Dividend.QuadPart, Divisor, Remainder));
}

LARGE_INTEGER
NTAPI
RtlLargeIntegerDivide(LARGE_INTEGER Dividend, LARGE_INTEGER Divisor, PLARGE_INTEGER Remainder)
{
    LONGLONG Quotient;

    if (Divisor.QuadPart == -1)
    {
        if (Remainder)
            Remainder->QuadPart = 0;
        return RtlLargeIntegerNegate(Dividend);
    }
    Quotient = Dividend.QuadPart / Divisor.QuadPart;
    if (Remainder)
        Remainder->QuadPart = Dividend.QuadPart % Divisor.QuadPart;
    return RtlpIntegerBits((ULONGLONG)Quotient);
}

static ULONGLONG
RtlpUpperProduct(ULONGLONG Left, ULONGLONG Right)
{
    ULONG LeftLow = (ULONG)Left, LeftHigh = (ULONG)(Left >> 32);
    ULONG RightLow = (ULONG)Right, RightHigh = (ULONG)(Right >> 32);
    ULONGLONG Carry = ((ULONGLONG)LeftLow * RightLow) >> 32;
    ULONGLONG First = (ULONGLONG)LeftHigh * RightLow + Carry;
    ULONGLONG Second = (ULONGLONG)LeftLow * RightHigh + (ULONG)First;

    return (ULONGLONG)LeftHigh * RightHigh + (First >> 32) + (Second >> 32);
}

LARGE_INTEGER
NTAPI
RtlExtendedMagicDivide(LARGE_INTEGER Dividend, LARGE_INTEGER Factor, CCHAR Shift)
{
    ULONGLONG Magnitude = (ULONGLONG)Dividend.QuadPart;
    ULONGLONG Result;

    if (Dividend.QuadPart < 0)
        Magnitude = 0ULL - Magnitude;
    Result = RtlpUpperProduct(Magnitude, (ULONGLONG)Factor.QuadPart) >> (Shift & 63);
    return RtlpIntegerBits(Dividend.QuadPart < 0 ? 0ULL - Result : Result);
}

USHORT
FASTCALL
RtlUshortByteSwap(USHORT Value)
{
    return (USHORT)((Value >> 8) | (Value << 8));
}

ULONG
FASTCALL
RtlUlongByteSwap(ULONG Value)
{
    return (Value >> 24) | ((Value >> 8) & 0x0000ff00UL) |
           ((Value << 8) & 0x00ff0000UL) | (Value << 24);
}

ULONGLONG
FASTCALL
RtlUlonglongByteSwap(ULONGLONG Value)
{
    ULONG Low = RtlUlongByteSwap((ULONG)Value);
    ULONG High = RtlUlongByteSwap((ULONG)(Value >> 32));

    return ((ULONGLONG)Low << 32) | High;
}
