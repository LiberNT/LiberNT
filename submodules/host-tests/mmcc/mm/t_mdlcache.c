/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     MDL allocation cache failure regression
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/mm/nt/ntmdl.c"
#include <hostrt.h>

#define FRAMES 64

MI_SYSTEM MiSystem;
MI_PROCESS_MANAGER MiProcessManager;
static MI_PFN Frames[FRAMES];
static UCHAR Pages[FRAMES][PAGE_SIZE];
static LONG64 Commit;
static ULONG NextFrame, Freed, CacheCalls, ZeroedBeforeCache, ZeroedAfterCache;
static BOOLEAN FailCache, Freeing;

BOOLEAN MiChargeCommit(PMI_ADDRESS_SPACE Space, LONG64 Count)
{
    HOST_CHECK(Space == &MiSystem.SystemSpace);
    Commit += Count;
    return TRUE;
}

VOID MiReturnCommit(PMI_ADDRESS_SPACE Space, LONG64 Count)
{
    HOST_CHECK(Space == &MiSystem.SystemSpace && Count <= Commit);
    Commit -= Count;
}

ULONG MiPfnAllocatePageInRange(PMI_PFN_DATABASE Db, ULONG LowFrame, ULONG HighFrame, PULONG Cursor)
{
    (void)Cursor;
    HOST_CHECK(Db == &MiSystem.Pfn && LowFrame == 0 && HighFrame == FRAMES - 1);
    RtlFillMemory(Pages[NextFrame], PAGE_SIZE, 0xA5);
    return NextFrame++;
}

ULONG MiPfnAllocateContiguous(PMI_PFN_DATABASE Db, ULONG Count, ULONG LowFrame, ULONG HighFrame, ULONG Alignment)
{
    HOST_CHECK(Db == &MiSystem.Pfn && Count == 3 && LowFrame == 0 && HighFrame == FRAMES - 1 && Alignment == 0);
    RtlFillMemory(Pages, Count * PAGE_SIZE, 0xA5);
    NextFrame += Count;
    return 0;
}

BOOLEAN MiRelieveFragmentation(PMI_SYSTEM System, PMI_PROCESS_MANAGER Manager, PULONG Pass)
{
    (void)System;
    (void)Manager;
    (void)Pass;
    return FALSE;
}

PVOID MiArchMapFrame(ULONG64 Frame) { return Pages[Frame]; }

VOID KeZeroPages(PVOID Address, ULONG Size)
{
    ULONG Frame = (ULONG)(((PUCHAR)Address - Pages[0]) / PAGE_SIZE);

    HOST_CHECK(Size == PAGE_SIZE);
    RtlZeroMemory(Address, Size);
    if (Frames[Frame].CacheFlags == 0)
        ZeroedBeforeCache++;
    else
        ZeroedAfterCache++;
}

NTSTATUS MiPfnSetCacheFrames(PMI_PFN_DATABASE Db, const MI_FRAME_NUMBER *List, ULONG Count, ULONG Flags)
{
    ULONG Index;

    HOST_CHECK(Db == &MiSystem.Pfn && (Flags == 0) == Freeing);
    CacheCalls += Flags != 0;
    for (Index = 0; Index < Count; Index++)
    {
        if (FailCache && Index == 2)
            return STATUS_NOT_SUPPORTED;
        Frames[List[Index]].CacheFlags = Flags;
    }
    return STATUS_SUCCESS;
}

VOID MiPfnShareDecrement(PMI_PFN_DATABASE Db, ULONG Frame, BOOLEAN Delete)
{
    HOST_CHECK(Db == &MiSystem.Pfn && Delete);
    Frames[Frame].CacheFlags = 0;
    Freed++;
}

static PMDL Allocate(MEMORY_CACHING_TYPE CacheType, ULONG Flags, BOOLEAN Fail)
{
    PHYSICAL_ADDRESS Low, High, Skip;

    Low.QuadPart = Skip.QuadPart = 0;
    High.QuadPart = ((LONGLONG)FRAMES << PAGE_SHIFT) - 1;
    NextFrame = Freed = CacheCalls = ZeroedBeforeCache = ZeroedAfterCache = 0;
    FailCache = Fail;
    return MmAllocatePagesForMdlEx(Low, High, Skip, 3 * PAGE_SIZE, CacheType, Flags | MM_ALLOCATE_FULLY_REQUIRED);
}

static void CheckAllocated(PMDL Mdl, ULONG CacheFlags, UCHAR Content)
{
    ULONG Index;

    HOST_CHECK(Mdl != NULL);
    if (Mdl == NULL)
        return;
    HOST_CHECK(Mdl->ByteCount == 3 * PAGE_SIZE && (Mdl->MdlFlags & MDL_PAGES_LOCKED) && Commit == 3);
    for (Index = 0; Index < 3; Index++)
    {
        HOST_CHECK(MmGetMdlPfnArray(Mdl)[Index] == Index);
        HOST_CHECK(Frames[Index].CacheFlags == CacheFlags);
        HOST_CHECK(Pages[Index][0] == Content && Pages[Index][PAGE_SIZE - 1] == Content);
    }
    Freeing = TRUE;
    MmFreePagesFromMdl(Mdl);
    Freeing = FALSE;
    ExFreePoolWithTag(Mdl, TAG_MDL);
    HOST_CHECK(Commit == 0 && Freed == 3);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
}

static void CheckRefused(PMDL Mdl)
{
    ULONG Index;

    HOST_CHECK(Mdl == NULL && Commit == 0 && Freed == 3 && CacheCalls == 1);
    for (Index = 0; Index < 3; Index++)
        HOST_CHECK(Frames[Index].CacheFlags == 0);
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
}

static void CheckCaching(ULONG Flags)
{
    CheckRefused(Allocate(MmNonCached, Flags | MM_DONT_ZERO_ALLOCATION, TRUE));

    CheckAllocated(Allocate(MmNonCached, Flags | MM_DONT_ZERO_ALLOCATION, FALSE), MI_LEAF_NOCACHE, 0xA5);
    HOST_CHECK(ZeroedBeforeCache == 0 && ZeroedAfterCache == 0);

    CheckAllocated(Allocate(MmWriteCombined, Flags, FALSE), MI_LEAF_WRITECOMBINE, 0);
    HOST_CHECK(ZeroedBeforeCache == 0 && ZeroedAfterCache == 3);

    CheckAllocated(Allocate(MmNonCached, Flags, FALSE), MI_LEAF_NOCACHE, 0);
    HOST_CHECK(ZeroedBeforeCache == 3 && ZeroedAfterCache == 0);

    CheckAllocated(Allocate(MmCached, Flags, FALSE), 0, 0);
    HOST_CHECK(CacheCalls == 0 && ZeroedBeforeCache == 3);

    CheckRefused(Allocate(MmWriteCombined, Flags, TRUE));
    HOST_CHECK(ZeroedBeforeCache == 0 && ZeroedAfterCache == 0);
}

int main(void)
{
    MiSystem.Pfn.Pfn = Frames;
    MiSystem.Pfn.FrameCount = FRAMES;
    MiSystem.Pfn.DirectFrames = FRAMES;

    CheckCaching(0);
    CheckCaching(MM_ALLOCATE_REQUIRE_CONTIGUOUS_CHUNKS);
    return HOST_CHECK_DONE();
}
