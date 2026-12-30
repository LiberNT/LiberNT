/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An allocation that becomes resident again goes to the segment its miniport prefers
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/dxgkrnl_private.h"

static BOOLEAN RefreshMappings(PDXGKRNL_ADAPTER Owner, PDXGKVMM_ALLOCATION Moved);
#define DxgkRefreshAllocationMappings(Owner, Moved, Flush) RefreshMappings(Owner, Moved)

#include "drivers/directx/dxgkrnl/vidmm.c"
#include <hostrt.h>

#define SYSTEM_SEGMENT 1
#define VIDEO_SEGMENT  2

static DXGKRNL_SEGMENT Segments[2];
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKVMM_ALLOCATION Allocation;
static UCHAR Backing[PAGE_SIZE];
static UCHAR VideoMemory[PAGE_SIZE];
static ULONG FullSegments;
static ULONG Attempts[8];
static ULONG AttemptCount;
static ULONG RefusedCopies;
static ULONG ReleasedSegments;

static BOOLEAN RefreshMappings(PDXGKRNL_ADAPTER Owner, PDXGKVMM_ALLOCATION Moved)
{
    HOST_CHECK(Owner == &Adapter && Moved == &Allocation);
    return TRUE;
}

PHYSICAL_ADDRESS NTAPI MmGetPhysicalAddress(PVOID Address)
{
    PHYSICAL_ADDRESS Physical;

    HOST_CHECK(Address == Backing);
    Physical.QuadPart = (LONGLONG)(ULONG_PTR)Address;
    return Physical;
}

/* The miniport cannot copy into video memory now, as before its paging engine runs */
BOOLEAN DxgkPagingOperationSupported(PDXGKRNL_ADAPTER Owner, DXGKRNL_PAGING_OP_TYPE Type)
{
    HOST_CHECK(Owner == &Adapter && Type == DxgkPagingOpTransfer);
    ++RefusedCopies;
    return FALSE;
}

static NTSTATUS NTAPI
Release(PVOID Handle, ULONG SegmentIndex, ULONGLONG OwnerCookie)
{
    (void)Handle;
    (void)OwnerCookie;
    ReleasedSegments |= 1UL << SegmentIndex;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
Reserve(PVOID Handle, ULONG SegmentIndex, CONST DXGMMS2_VIDMM_RESERVE_INFO_V1 *Info, PULONGLONG Offset)
{
    (void)Handle;
    HOST_CHECK(Info->Size == sizeof(Backing) && AttemptCount < RTL_NUMBER_OF(Attempts));
    Attempts[AttemptCount++] = SegmentIndex + 1;
    if (FullSegments & (1UL << SegmentIndex))
        return STATUS_NO_MEMORY;
    *Offset = 0;
    return STATUS_SUCCESS;
}

static ULONG
Place(ULONG Supported, ULONG First, ULONG Second, ULONG Full)
{
    ULONG SegmentId;

    RtlZeroMemory(&Allocation, sizeof(Allocation));
    DxgkpVidMmInitializeAllocationLifetime(&Allocation);
    InitializeListHead(&Allocation.SegmentEntry);
    InitializeListHead(&Allocation.ResidencyBudgetChargeList);
    Allocation.Adapter = &Adapter;
    Allocation.Size = sizeof(Backing);
    Allocation.Alignment = PAGE_SIZE;
    Allocation.SystemMemory = Backing;
    Allocation.SupportedWriteSegmentSet = Supported;
    Allocation.PreferredSegment.SegmentId0 = First;
    Allocation.PreferredSegment.SegmentId1 = Second;
    FullSegments = Full;
    AttemptCount = 0;

    HOST_CHECK(NT_SUCCESS(DxgkpVidMmMakeResidentOwned(&Allocation, &Adapter, FALSE, NULL)));
    HOST_CHECK(Allocation.Resident);
    SegmentId = Allocation.SegmentId;
    if (SegmentId == 0)
        return 0;
    ExAcquireFastMutex(&Segments[SegmentId - 1].Lock);
    DxgkpVidMmRemoveSegmentEntryLocked(&Segments[SegmentId - 1], &Allocation);
    ExReleaseFastMutex(&Segments[SegmentId - 1].Lock);
    return SegmentId;
}

int main(void)
{
    ULONG Index;

    DxgkpVidMmEnsureGlobalsInitialized();

    /* System memory comes first in the segment table of a discrete card */
    Segments[0].Flags.Aperture = 1;
    Segments[0].Flags.CpuVisible = 1;
    Segments[1].Flags.CpuVisible = 1;
    Segments[1].CpuBase = VideoMemory;
    for (Index = 0; Index < RTL_NUMBER_OF(Segments); ++Index)
    {
        Segments[Index].SegmentId = Index + 1;
        Segments[Index].Size = 0x100000;
        Segments[Index].CommitLimit = 0x100000;
        InitializeListHead(&Segments[Index].AllocationList);
        ExInitializeFastMutex(&Segments[Index].Lock);
    }
    Adapter.Segments = Segments;
    Adapter.SegmentCount = RTL_NUMBER_OF(Segments);
    Adapter.MiniportContext = &Miniport;
    Adapter.Mms2VidMmInterface.ReservePlacement = Reserve;
    Adapter.Mms2VidMmInterface.ReleasePlacement = Release;
    Adapter.Mms2VidMmValid = TRUE;

    HOST_CHECK_MSG(Place(0x3, VIDEO_SEGMENT, 0, 0) == VIDEO_SEGMENT, "video memory is preferred and has room");
    HOST_CHECK_MSG(Place(0x3, VIDEO_SEGMENT, SYSTEM_SEGMENT, 0) == VIDEO_SEGMENT, "the first preference wins over the second");
    HOST_CHECK_MSG(Place(0x3, SYSTEM_SEGMENT, VIDEO_SEGMENT, 0) == SYSTEM_SEGMENT, "system memory is preferred and has room");

    HOST_CHECK_MSG(Place(0x3, VIDEO_SEGMENT, 0, 0x2) == SYSTEM_SEGMENT, "with video memory full another supported segment is used");
    HOST_CHECK_MSG(AttemptCount == 2 && Attempts[0] == VIDEO_SEGMENT, "the preferred segment is tried first, and only once");

    HOST_CHECK_MSG(Place(0x1, VIDEO_SEGMENT, 0, 0) == SYSTEM_SEGMENT, "a preferred segment outside the supported set is not used");
    HOST_CHECK_MSG(Place(0x3, 7, 0, 0) == SYSTEM_SEGMENT, "a preferred segment that does not exist is not used");
    HOST_CHECK_MSG(Place(0x3, 0, 0, 0) == SYSTEM_SEGMENT, "without a preference the segment table gives the order");

    HOST_CHECK(RefusedCopies == 0);
    ReleasedSegments = 0;
    Segments[1].Flags.CpuVisible = 0;
    HOST_CHECK_MSG(Place(0x3, VIDEO_SEGMENT, 0, 0) == SYSTEM_SEGMENT, "memory that cannot be copied into video memory stays usable in system memory");
    HOST_CHECK_MSG(RefusedCopies == 1, "the copy into the preferred segment was tried first");
    HOST_CHECK_MSG(ReleasedSegments == 0x2 && IsListEmpty(&Segments[1].AllocationList), "the video memory it could not use is free again");
    HOST_CHECK_MSG(Allocation.SystemMemory == Backing, "the content stays where it was");
    return HOST_CHECK_DONE();
}
