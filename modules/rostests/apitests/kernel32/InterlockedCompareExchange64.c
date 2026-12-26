/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Verify the original value returned by 64-bit compare and exchange
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#include "precomp.h"

START_TEST(InterlockedCompareExchange64)
{
    DECLSPEC_ALIGN(8) volatile LONGLONG Value = 0;
    const LONGLONG Wide = 0x1234567812345678LL;
    LONGLONG Previous;

    Previous = InterlockedCompareExchange64(&Value, Wide, 0);
    ok(Previous == 0 && Value == Wide, "Initial exchange: %I64d, %I64d\n", Previous, Value);
    Previous = InterlockedCompareExchange64(&Value, 7, 0);
    ok(Previous == Wide && Value == Wide, "Mismatch: %I64d, %I64d\n", Previous, Value);
    Previous = InterlockedCompareExchange64(&Value, -9, Wide);
    ok(Previous == Wide && Value == -9, "Wide exchange: %I64d, %I64d\n", Previous, Value);
    Previous = InterlockedCompareExchange64(&Value, 0, 0);
    ok(Previous == -9 && Value == -9, "Read: %I64d, %I64d\n", Previous, Value);
}
