/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A direct map cache change flushes each frame once and invalidates each mapping once per call
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ntos/mm/nt/ntinit.c"
#ifdef _M_ARM64
#include "ntos/mm/arch/arm64/pte.c"
#define MUST_BREAK TRUE
#else
#include "ntos/mm/arch/amd64/pte.c"
#define MUST_BREAK FALSE
#endif
#include <hostrt.h>

#define FRAMES 512
#define DIRECT_BASE 0x100000000ULL
#define ALIAS_BASE 0x900000000ULL
#define MAX_INVALIDATES 16

MI_SYSTEM MiSystem;
MI_PROCESS_MANAGER MiProcessManager;
static MI_PTE DirectPtes[FRAMES], AliasPtes[FRAMES];
static BOOLEAN AliasMapped;
static ULONG InvalidatedEarly, InvalidatedLate, TlbCount, EarlyWrites;
static ULONG64 FlushedBytes, FlushedBase, TlbBases[MAX_INVALIDATES], TlbPages[MAX_INVALIDATES];

PVOID MiArchMapFrame(ULONG64 Frame) { return (PVOID)(ULONG_PTR)(DIRECT_BASE + (Frame << PAGE_SHIFT)); }
VOID MiArchUnmapFrame(PVOID Mapping) { (void)Mapping; }
ULONG64 MiArchBootFrameAlias(ULONG Frame) { return ALIAS_BASE + ((ULONG64)Frame << PAGE_SHIFT); }
MI_PTE MiArchPteRead(PMI_PTE Slot) { return *Slot; }

VOID MiArchPteWrite(PMI_PTE Slot, MI_PTE Value)
{
    if (FlushedBytes == 0)
        EarlyWrites++;
    *Slot = Value;
}

PMI_PTE MiPtLookup(PMI_ADDRESS_SPACE Space, ULONG64 Address, PULONG TableFrame)
{
    HOST_CHECK(Space == &MiSystem.SystemSpace && TableFrame == NULL);
    if (Address >= ALIAS_BASE)
        return AliasMapped ? &AliasPtes[(Address - ALIAS_BASE) >> PAGE_SHIFT] : NULL;
    return &DirectPtes[(Address - DIRECT_BASE) >> PAGE_SHIFT];
}

BOOLEAN MiPtTranslate(PMI_ADDRESS_SPACE Space, ULONG64 Address, PULONG64 Physical, PMI_PTE LeafPte)
{
    (void)Physical;
    (void)LeafPte;
    HOST_CHECK(Space == &MiSystem.SystemSpace && Address >= ALIAS_BASE);
    return FALSE;
}

VOID KeInvalidateRangeAllCaches(PVOID Base, ULONG Length)
{
    if (FlushedBytes == 0)
        FlushedBase = (ULONG64)(ULONG_PTR)Base;
    FlushedBytes += Length;
}

VOID MiArchTlbInvalidate(ULONG64 Base, ULONG64 Count, BOOLEAN AllProcessors)
{
    PMI_PTE Ptes = Base >= ALIAS_BASE ? AliasPtes : DirectPtes;
    ULONG64 First = (Base - (Base >= ALIAS_BASE ? ALIAS_BASE : DIRECT_BASE)) >> PAGE_SHIFT, Page;

    HOST_CHECK(AllProcessors);
    HOST_CHECK(First + Count <= FRAMES);
    for (Page = First; Page < First + Count && Page < FRAMES; Page++)
    {
        if (Ptes[Page] == 0)
            InvalidatedEarly++;
        else if (MiArchPteLeafFlags(Ptes[Page]) == MI_LEAF_WRITECOMBINE)
            InvalidatedLate++;
    }
    if (TlbCount < MAX_INVALIDATES)
    {
        TlbBases[TlbCount] = Base;
        TlbPages[TlbCount] = Count;
    }
    TlbCount++;
}

static void CheckMapping(MI_PTE Entry, ULONG Frame, ULONG CacheFlags)
{
    HOST_CHECK(MiArchPteIsValid(Entry) && MiArchPteFrame(Entry) == Frame && MiArchPteIsWritable(Entry));
    HOST_CHECK(MiArchPteLeafFlags(Entry) == CacheFlags);
}

static void Run(BOOLEAN Aliased, ULONG First, ULONG Count)
{
    ULONG Frame, Runs = (Count + MI_FRAME_CACHE_BATCH - 1) / MI_FRAME_CACHE_BATCH;
    ULONG Mappings = Aliased ? 2 : 1;

    for (Frame = 0; Frame < FRAMES; Frame++)
        DirectPtes[Frame] = AliasPtes[Frame] = MiArchPteMakeLeaf(Frame, MI_PROT_READWRITE, MI_LEAF_GLOBAL | MI_LEAF_DIRTY);
    AliasMapped = Aliased;
    FlushedBytes = FlushedBase = 0;
    TlbCount = InvalidatedEarly = InvalidatedLate = EarlyWrites = 0;
    HOST_CHECK(MiSetDirectFrameCache(First, Count, MI_LEAF_WRITECOMBINE) == STATUS_SUCCESS);
    HOST_CHECK(FlushedBytes == ((ULONG64)Count << PAGE_SHIFT));
    HOST_CHECK(FlushedBase == DIRECT_BASE + ((ULONG64)First << PAGE_SHIFT));
    HOST_CHECK(EarlyWrites == 0);
    for (Frame = 0; Frame < FRAMES; Frame++)
    {
        ULONG Expected = Frame >= First && Frame < First + Count ? MI_LEAF_WRITECOMBINE : 0;

        CheckMapping(DirectPtes[Frame], Frame, Expected);
        CheckMapping(AliasPtes[Frame], Frame, Aliased ? Expected : 0);
    }
    if (MUST_BREAK)
    {
        HOST_CHECK_MSG(TlbCount == Runs * Mappings, "%u invalidations, expected %u", TlbCount, Runs * Mappings);
        HOST_CHECK(InvalidatedEarly == Count * Mappings && InvalidatedLate == 0);
        return;
    }
    HOST_CHECK_MSG(TlbCount == Mappings, "%u invalidations, expected %u", TlbCount, Mappings);
    HOST_CHECK(TlbBases[0] == DIRECT_BASE + ((ULONG64)First << PAGE_SHIFT) && TlbPages[0] == Count);
    HOST_CHECK(!Aliased || (TlbBases[1] == ALIAS_BASE + ((ULONG64)First << PAGE_SHIFT) && TlbPages[1] == Count));
    HOST_CHECK(InvalidatedEarly == 0 && InvalidatedLate == Count * Mappings);
}

int main(void)
{
    MiSystem.Pfn.DirectFrames = FRAMES;
    Run(TRUE, 32, 16);
    Run(FALSE, 32, 16);
    Run(TRUE, 32, 200);
    Run(FALSE, 32, 200);
    return HOST_CHECK_DONE();
}
