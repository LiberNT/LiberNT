/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     LARGE_INTEGER shifts, modular products, division and remainders
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sdk/lib/rtl/integer.c"
#include <hostcheck.h>
#include <stdint.h>

#define CHECK(Actual, Expected) \
    do \
    { \
        ULONGLONG Got = (Actual), Wanted = (Expected); \
        HOST_CHECK_MSG(Got == Wanted, "got %016llx, expected %016llx", Got, Wanted); \
    } while (0)

static void
CheckPair(uint64_t Left, uint64_t Right)
{
    LARGE_INTEGER A = { .QuadPart = (LONGLONG)Left }, B = { .QuadPart = (LONGLONG)Right }, Rest;
    ULARGE_INTEGER Dividend = { .QuadPart = Left };
    ULONG Factor = (ULONG)Right, Remainder;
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
        LARGE_INTEGER Value = { .QuadPart = (LONGLONG)Bits };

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
    return HOST_CHECK_DONE();
}
