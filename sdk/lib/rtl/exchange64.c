/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exported 64-bit compare exchange for 32-bit callers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

LONGLONG
NTAPI
RtlInterlockedCompareExchange64(LONGLONG volatile *Target, LONGLONG Exchange, LONGLONG Comparand)
{
    return InterlockedCompareExchange64(Target, Exchange, Comparand);
}
