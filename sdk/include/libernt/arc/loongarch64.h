/*
 * PROJECT:     LiberNT LoongArch64
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Decode the loader address limits from LoongArch CPUCFG.1
 * COPYRIGHT:   Copyright 2026 Zhou Ji Yang <yinglanxing@gmail.com>
 */

#pragma once

static __inline ULONG64
La64PhysicalLimitFromCpuCfg1(ULONG64 CpuCfg1)
{
    ULONG Valen = ((CpuCfg1 >> 12) & 0xFF) + 1;
    ULONG Palen = ((CpuCfg1 >> 4) & 0xFF) + 1;

    if (Valen != 48 || (Palen != 47 && Palen != 48))
        return 0;
    return 1ULL << Palen;
}
