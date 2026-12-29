/*
 * PROJECT:     LiberNT NDK
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     LoongArch64 page table entry storage
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#ifndef PAGE_SHIFT
#define PAGE_SHIFT 12L
#endif
#ifndef PAGE_SIZE
#define PAGE_SIZE 0x1000
#endif

#define MM_ALLOCATION_GRANULARITY 0x10000
#define MI_HIGHEST_USER_ADDRESS ((PVOID)((1ULL << 47) - MM_ALLOCATION_GRANULARITY - 1))
#define MM_PAGE_FRAME_NUMBER_SIZE (64 - PAGE_SHIFT)

typedef struct _MMPDE *PMMPDE;

typedef struct _MMPTE
{
    union
    {
        ULONG64 Long;
        volatile ULONG64 VolatileLong;
    } u;
} MMPTE, *PMMPTE;
