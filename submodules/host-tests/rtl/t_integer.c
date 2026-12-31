/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     LARGE_INTEGER shifts, modular products, division and remainders
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include "sdk/lib/rtl/integer.c"

static unsigned Checks;

static void
Check(uint64_t Actual, uint64_t Expected, unsigned Line)
{
    if (Actual != Expected)
    {
        fprintf(stderr, "Line %u got %016llx, expected %016llx\n",
                Line, (unsigned long long)Actual, (unsigned long long)Expected);
        exit(1);
    }
    ++Checks;
}

#define CHECK(Actual, Expected) Check((Actual), (Expected), __LINE__)

static void
CheckPair(uint64_t Left, uint64_t Right)
{
    LARGE_INTEGER A = {(int64_t)Left}, B = {(int64_t)Right}, Rest;
    ULARGE_INTEGER Dividend = {Left};
    uint32_t Factor = (uint32_t)Right, Remainder;
    uint64_t Magnitude = A.QuadPart < 0 ? 0 - Left : Left;
    uint64_t High = (uint64_t)(((__uint128_t)Magnitude * Right) >> 64);

    CHECK(RtlLargeIntegerAdd(A, B).QuadPart, Left + Right);
    CHECK(RtlLargeIntegerSubtract(A, B).QuadPart, Left - Right);
    CHECK(RtlExtendedIntegerMultiply(A, (int32_t)Factor).QuadPart, Left * (int64_t)(int32_t)Factor);
    CHECK(RtlEnlargedIntegerMultiply((int32_t)Left, (int32_t)Factor).QuadPart,
          (int64_t)(int32_t)Left * (int32_t)Factor);
    CHECK(RtlEnlargedUnsignedMultiply((uint32_t)Left, Factor).QuadPart, (uint32_t)Left * (uint64_t)Factor);
    if (Factor)
    {
        CHECK(RtlExtendedLargeIntegerDivide(A, Factor, &Remainder).QuadPart, Left / Factor);
        CHECK(Remainder, Left % Factor);
        CHECK(RtlExtendedLargeIntegerDivide(A, Factor, NULL).QuadPart, Left / Factor);
        CHECK(RtlEnlargedUnsignedDivide(Dividend, Factor, &Remainder), (uint32_t)(Left / Factor));
        CHECK(Remainder, Left % Factor);
    }
    if (Right && !(A.QuadPart == INT64_MIN && B.QuadPart == -1))
    {
        CHECK(RtlLargeIntegerDivide(A, B, &Rest).QuadPart, A.QuadPart / B.QuadPart);
        CHECK(Rest.QuadPart, A.QuadPart % B.QuadPart);
        CHECK(RtlLargeIntegerDivide(A, B, NULL).QuadPart, A.QuadPart / B.QuadPart);
    }
    for (unsigned Shift = 0; Shift < 64; ++Shift)
    {
        uint64_t Expected = High >> Shift;

        CHECK(RtlExtendedMagicDivide(A, B, Shift).QuadPart, A.QuadPart < 0 ? 0 - Expected : Expected);
    }
}

int
main(void)
{
    static const uint64_t Values[] =
    {
        0, 1, 2, 3, 10, INT32_MAX, UINT32_MAX, UINT64_C(0x100000000),
        UINT64_C(0x5555555555555555), UINT64_C(0xaaaaaaaaaaaaaaab),
        INT64_MAX, UINT64_C(0x8000000000000000), UINT64_C(0x80000000ffffffff),
        UINT64_C(0xeeeeeeee11111111), UINT64_MAX - 1, UINT64_MAX
    };
    const size_t Count = sizeof(Values) / sizeof(Values[0]);

    for (size_t Index = 0; Index < Count; ++Index)
    {
        uint64_t Bits = Values[Index];
        LARGE_INTEGER Value = {(int64_t)Bits};

        CHECK(RtlConvertLongToLargeInteger((int32_t)Bits).QuadPart, (int32_t)Bits);
        CHECK(RtlConvertUlongToLargeInteger((uint32_t)Bits).QuadPart, (uint32_t)Bits);
        CHECK(RtlLargeIntegerNegate(Value).QuadPart, 0 - Bits);
        for (unsigned Shift = 0; Shift < 64; ++Shift)
        {
            uint64_t Signed = Value.QuadPart < 0 ? ~((~Bits) >> Shift) : Bits >> Shift;

            CHECK(RtlLargeIntegerArithmeticShift(Value, Shift).QuadPart, Signed);
            CHECK(RtlLargeIntegerShiftLeft(Value, Shift).QuadPart, Bits << Shift);
            CHECK(RtlLargeIntegerShiftRight(Value, Shift).QuadPart, Bits >> Shift);
        }
        for (size_t Other = 0; Other < Count; ++Other)
            CheckPair(Bits, Values[Other]);
    }
    printf("LARGE_INTEGER passed %u checks\n", Checks);
    return 0;
}
