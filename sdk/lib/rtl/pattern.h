/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Scalar loads and stores for word pattern operations
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* The freestanding build disables implicit memcpy intrinsics. Keep fixed
 * size, possibly unaligned copies in the loop free of CRT calls. */
#if defined(__clang__) || defined(__GNUC__)
#define RtlpCopyScalar __builtin_memcpy
#else
#pragma intrinsic(memcpy)
#define RtlpCopyScalar memcpy
#endif

static inline SIZE_T
RtlpMatchingBytes(const UCHAR *Bytes, SIZE_T Length, ULONG Pattern)
{
    SIZE_T Count = 0;
    ULONG Value;

    while (Length - Count >= sizeof(Value))
    {
        RtlpCopyScalar(&Value, Bytes + Count, sizeof(Value));
        if (Value != Pattern)
            break;
        Count += sizeof(Value);
    }
    return Count;
}
