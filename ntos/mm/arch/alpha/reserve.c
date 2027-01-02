/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Reserve free Alpha RAM without losing firmware or loader ownership
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include "reserve.h"

int AlphaReserveBootPages(AlphaMemoryRange *Ranges, uint32_t *Count,
                         uint32_t Capacity, uint64_t First, uint64_t Pages)
{
    const uint64_t Limit = UINT64_C(1) << (40 - ALPHA_PAGE_SHIFT);
    AlphaMemoryRange Parts[3], Old;
    uint64_t End = 0;
    uint32_t Index, Selected, PartCount = 0, Delta, At;
    if (!Ranges || !Count || !Capacity || Capacity > ALPHA_MAX_MEMORY_RANGES ||
        !*Count || *Count > Capacity || !Pages || First >= Limit || Pages > Limit - First)
        return 0;
    Selected = *Count;
    for (Index = 0; Index < *Count; ++Index)
    {
        const AlphaMemoryRange *Range = Ranges + Index;
        if (!Range->PageCount || Range->BasePage < End || Range->BasePage >= Limit ||
            Range->PageCount > Limit - Range->BasePage || Range->Flags ||
            Range->Kind < AlphaMemoryUsable || Range->Kind > AlphaMemoryKernel)
            return 0;
        End = Range->BasePage + Range->PageCount;
        if (First >= Range->BasePage && First < End && Pages <= End - First)
            Selected = Index;
    }
    if (Selected == *Count || Ranges[Selected].Kind != AlphaMemoryUsable)
        return 0;
    Old = Ranges[Selected];
    if (First > Old.BasePage)
    {
        Parts[PartCount] = Old;
        Parts[PartCount++].PageCount = First - Old.BasePage;
    }
    Parts[PartCount] = (AlphaMemoryRange){First, Pages, AlphaMemoryBootstrap, 0};
    ++PartCount;
    if (First + Pages < Old.BasePage + Old.PageCount)
        Parts[PartCount++] = (AlphaMemoryRange){First + Pages,
            Old.BasePage + Old.PageCount - First - Pages, AlphaMemoryUsable, 0};
    Delta = PartCount - 1;
    if (Delta > Capacity - *Count)
        return 0;
    for (At = *Count; At > Selected + 1; --At)
        Ranges[At - 1 + Delta] = Ranges[At - 1];
    for (At = 0; At < PartCount; ++At)
        Ranges[Selected + At] = Parts[At];
    *Count += Delta;
    return 1;
}
