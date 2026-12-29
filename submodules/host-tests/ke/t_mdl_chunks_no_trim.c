/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Blocking MDLs reclaim fragmented pages and no-wait requests do not
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/mm/nt/ntmdl.c"
#include <hostrt.h>

MI_SYSTEM MiSystem;
MI_PROCESS_MANAGER MiProcessManager;
static MI_PFN Frames[0x200];
static ULONG Reliefs;
static ULONG ChunkTries;
static ULONG SingleTries;
static ULONG NextFrame;
static ULONG Committed;
static BOOLEAN Fragmented;

BOOLEAN
MiRelieveFragmentation(
    _Inout_ PMI_SYSTEM System,
    _Inout_ PMI_PROCESS_MANAGER Manager,
    _Inout_ PULONG Pass)
{
    (void)System;
    (void)Manager;
    Reliefs++;
    if (*Pass >= 2)
        return FALSE;
    ++*Pass;
    Fragmented = FALSE;
    return TRUE;
}

ULONG
MiPfnAllocateContiguous(
    _Inout_ PMI_PFN_DATABASE Pfn,
    _In_ ULONG Count,
    _In_ ULONG LowFrame,
    _In_ ULONG HighFrame,
    _In_ ULONG Alignment)
{
    (void)Pfn;
    (void)LowFrame;
    (void)HighFrame;
    HOST_CHECK(Alignment == 0 || Alignment == Count);
    ChunkTries++;
    HOST_CHECK(Count == 16);
    return Fragmented ? MI_FRAME_INVALID : 0x100;
}

ULONG
MiPfnAllocatePageInRange(
    _Inout_ PMI_PFN_DATABASE Pfn,
    _In_ ULONG LowFrame,
    _In_ ULONG HighFrame,
    _Inout_ PULONG Cursor)
{
    (void)Pfn;
    (void)LowFrame;
    (void)HighFrame;
    (void)Cursor;
    SingleTries++;
    return Fragmented ? MI_FRAME_INVALID : NextFrame++;
}

BOOLEAN
MiChargeCommit(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ LONG64 Pages)
{
    (void)Space;
    Committed += (ULONG)Pages;
    return TRUE;
}

VOID
MiReturnCommit(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ LONG64 Pages)
{
    (void)Space;
    HOST_CHECK(Pages > 0 && (ULONG64)Pages <= Committed);
    Committed -= (ULONG)Pages;
}

NTSTATUS
MiPfnSetCacheFrames(
    _Inout_ PMI_PFN_DATABASE Db,
    _In_reads_(Count) const MI_FRAME_NUMBER *Pages,
    _In_ ULONG Count,
    _In_ ULONG Flags)
{
    (void)Db;
    (void)Pages;
    (void)Count;
    HOST_CHECK(Flags == 0);
    return STATUS_SUCCESS;
}

VOID
MiPfnShareDecrement(
    _Inout_ PMI_PFN_DATABASE Db,
    _In_ ULONG Frame,
    _In_ BOOLEAN Delete)
{
    (void)Db;
    HOST_CHECK(Delete && Frame >= 0x100 && Frame < 0x110);
}

static VOID CheckAllocation(ULONG Flags, ULONG SkipBytes, ULONG ExpectedReliefs)
{
    PHYSICAL_ADDRESS Low, High, Skip;
    PMDL Mdl;
    ULONG Pages = (Flags & MM_ALLOCATE_REQUIRE_CONTIGUOUS_CHUNKS) ? 16 : 1;

    Low.QuadPart = 0;
    High.QuadPart = MAXLONGLONG;
    Skip.QuadPart = SkipBytes;
    Fragmented = TRUE;
    Reliefs = ChunkTries = SingleTries = 0;
    NextFrame = 0x100;
    Mdl = MmAllocatePagesForMdlEx(Low, High, Skip, (SIZE_T)Pages * PAGE_SIZE, MmCached, MM_DONT_ZERO_ALLOCATION | Flags);
    HOST_CHECK_MSG(Reliefs == ExpectedReliefs, "flags %#x, skip %#x: expected %u relief passes, got %u",
                   Flags, SkipBytes, ExpectedReliefs, Reliefs);
    HOST_CHECK_MSG((Mdl != NULL) == (ExpectedReliefs != 0), "flags %#x, skip %#x: unexpected MDL %p", Flags, SkipBytes, Mdl);
    HOST_CHECK(ChunkTries == (Pages == 16 ? 1 + ExpectedReliefs : 0));
    HOST_CHECK(SingleTries == (Pages == 1 ? 1 + ExpectedReliefs : 0));
    if (Mdl != NULL)
    {
        HOST_CHECK(MmGetMdlByteCount(Mdl) == Pages * PAGE_SIZE);
        HOST_CHECK(MmGetMdlPfnArray(Mdl)[0] == 0x100);
        HOST_CHECK(MmGetMdlPfnArray(Mdl)[Pages - 1] == 0x100 + Pages - 1);
        HOST_CHECK(Committed == Pages);
        MmFreePagesFromMdl(Mdl);
        ExFreePoolWithTag(Mdl, TAG_MDL);
    }
    HOST_CHECK(Committed == 0);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
}

int main(void)
{
    const ULONG Contiguous = MM_ALLOCATE_REQUIRE_CONTIGUOUS_CHUNKS | MM_ALLOCATE_FULLY_REQUIRED;

    MiSystem.Pfn.Pfn = Frames;
    MiSystem.Pfn.FrameCount = RTL_NUMBER_OF(Frames);
    MiSystem.Pfn.DirectFrames = RTL_NUMBER_OF(Frames);

    CheckAllocation(Contiguous, 0x10000, 1);
    CheckAllocation(Contiguous | MM_ALLOCATE_NO_WAIT, 0x10000, 0);
    CheckAllocation(Contiguous | MM_ALLOCATE_TRIM_IF_NECESSARY, 0x10000, 1);
    CheckAllocation(Contiguous | MM_ALLOCATE_TRIM_IF_NECESSARY | MM_ALLOCATE_NO_WAIT, 0x10000, 0);
    CheckAllocation(Contiguous, 0, 1);
    CheckAllocation(MM_ALLOCATE_FULLY_REQUIRED, 0, 1);
    CheckAllocation(0, 0, 1);
    CheckAllocation(MM_ALLOCATE_FULLY_REQUIRED, PAGE_SIZE, 1);
    CheckAllocation(MM_ALLOCATE_NO_WAIT, 0, 0);
    return HOST_CHECK_DONE();
}
