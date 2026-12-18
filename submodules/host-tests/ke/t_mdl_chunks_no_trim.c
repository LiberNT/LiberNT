/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A chunked MDL allocation trims working sets only when the caller asks for it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/mm/nt/ntmdl.c"
#include <hostrt.h>

MI_SYSTEM MiSystem;
MI_PROCESS_MANAGER MiProcessManager;
static MI_PFN Frames[0x200];
static ULONG Reliefs;
static ULONG ChunkTries;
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
    (void)Alignment;
    ChunkTries++;
    HOST_CHECK(Count == 16);
    return Fragmented ? MI_FRAME_INVALID : 0x100;
}

BOOLEAN
MiChargeCommit(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ LONG64 Pages)
{
    (void)Space;
    (void)Pages;
    return TRUE;
}

VOID
MiReturnCommit(
    _Inout_ PMI_ADDRESS_SPACE Space,
    _In_ LONG64 Pages)
{
    (void)Space;
    (void)Pages;
}

static PMDL Allocate(ULONG Flags)
{
    PHYSICAL_ADDRESS Low, High, Skip;

    Low.QuadPart = 0;
    High.QuadPart = MAXLONGLONG;
    Skip.QuadPart = 0x10000;
    return MmAllocatePagesForMdlEx(Low, High, Skip, 0x10000, MmCached,
                                   MM_ALLOCATE_REQUIRE_CONTIGUOUS_CHUNKS | MM_ALLOCATE_FULLY_REQUIRED |
                                   MM_DONT_ZERO_ALLOCATION | Flags);
}

int main(void)
{
    PMDL Mdl;

    MiSystem.Pfn.Pfn = Frames;
    MiSystem.Pfn.FrameCount = RTL_NUMBER_OF(Frames);
    MiSystem.Pfn.DirectFrames = RTL_NUMBER_OF(Frames);

    Fragmented = TRUE;
    Mdl = Allocate(0);
    HOST_CHECK_MSG(Reliefs == 0, "a chunked allocation without MM_ALLOCATE_TRIM_IF_NECESSARY trimmed working sets %u times",
                   Reliefs);
    HOST_CHECK_MSG(Mdl == NULL, "a fragmented chunked allocation returned an MDL");
    HOST_CHECK(ChunkTries >= 1);

    Reliefs = 0;
    Fragmented = TRUE;
    Mdl = Allocate(MM_ALLOCATE_TRIM_IF_NECESSARY);
    HOST_CHECK_MSG(Reliefs == 1, "MM_ALLOCATE_TRIM_IF_NECESSARY relieved fragmentation %u times", Reliefs);
    HOST_CHECK_MSG(Mdl != NULL, "the allocation failed after the trim freed a chunk");
    if (Mdl != NULL)
    {
        HOST_CHECK(MmGetMdlByteCount(Mdl) == 0x10000);
        HOST_CHECK(MmGetMdlPfnArray(Mdl)[0] == 0x100);
        HOST_CHECK(MmGetMdlPfnArray(Mdl)[15] == 0x10F);
    }
    return HOST_CHECK_DONE();
}
