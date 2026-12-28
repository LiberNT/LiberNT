/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Video memory keeps its content while the graphics adapter has no power
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/vidmm.c"
#include <hostrt.h>

#define SIZE 8192

enum { Unused, Locked, Painted, Persistent, Reserved, Count };

static const char *const Names[Count] = { "unused", "locked by a program", "painted by the display driver", "always mapped",
                                           "made resident by a program" };
static DECLSPEC_ALIGN(4096) UCHAR Video[Count * SIZE], System[Count][SIZE];
static DXGKVMM_ALLOCATION Allocations[Count];
static DXGKRNL_SEGMENT Segment;
static DXGKRNL_ADAPTER Adapter;
static ULONG Releases;

/* Nothing reaches the hardware while the adapter is exclusively owned */
BOOLEAN DxgkRefreshAllocationMappings(PDXGKRNL_ADAPTER Owner, PDXGKVMM_ALLOCATION Allocation, BOOLEAN Flush) { return !Flush; }
BOOLEAN DxgkPagingOperationSupported(PDXGKRNL_ADAPTER Owner, DXGKRNL_PAGING_OP_TYPE Type) { return FALSE; }
VOID DxgkGpuVaRecordEvent(CHAR Kind, ULONGLONG A, ULONGLONG B, ULONG C) { }
VOID DxgkpRequestAdapterTimeoutRecovery(PDXGKRNL_ADAPTER Owner) { HOST_CHECK(FALSE); }
VOID FASTCALL KeInvalidateRangeAllCaches(PVOID BaseAddress, ULONG Length) { }
BOOLEAN DxgkSubmissionResidencyPinIsHeld(volatile const LONG *PinCount) { return *PinCount != 0; }

PHYSICAL_ADDRESS NTAPI
MmGetPhysicalAddress(PVOID BaseAddress)
{
    PHYSICAL_ADDRESS Address;

    Address.QuadPart = (LONGLONG)(ULONG_PTR)BaseAddress;
    return Address;
}

static NTSTATUS NTAPI
ReleasePlacement(DXGMMS2_VIDMM_HANDLE Handle, ULONG SegmentIndex, ULONGLONG OwnerCookie)
{
    Releases++;
    return STATUS_SUCCESS;
}

static UCHAR
Content(ULONG Index, ULONG Offset)
{
    return (UCHAR)(Offset * 7 + Index * 31 + 1);
}

static ULONG
Differences(const UCHAR *Memory, ULONG Index)
{
    ULONG Offset, Wrong = 0;

    for (Offset = 0; Offset < SIZE; ++Offset)
        Wrong += Memory[Offset] != Content(Index, Offset);
    return Wrong;
}

static VOID
Setup(VOID)
{
    ULONG Index, Offset;

    RtlZeroMemory(&Segment, sizeof(Segment));
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(System, sizeof(System));
    InitializeListHead(&DxgkVidMmAllocationListHead);
    ExInitializeFastMutex(&Segment.Lock);
    ExInitializeFastMutex(&DxgkVidMmPolicyLock);
    InitializeListHead(&Segment.AllocationList);
    Segment.SegmentId = 1;
    Segment.Size = Segment.CommitLimit = sizeof(Video);
    Segment.Flags.CpuVisible = 1;
    Segment.CpuBase = Video;
    Adapter.Segments = &Segment;
    Adapter.SegmentCount = 1;
    Adapter.Mms2VidMmInterface.ReleasePlacement = ReleasePlacement;
    Adapter.Mms2VidMmValid = TRUE;
    Adapter.VidMmDestroyQueuesBlocked = 1;
    Adapter.KmdExclusiveOwnerThread = PsGetCurrentThread();
    for (Index = 0; Index < Count; ++Index)
    {
        PDXGKVMM_ALLOCATION Allocation = &Allocations[Index];

        RtlZeroMemory(Allocation, sizeof(*Allocation));
        DxgkpVidMmInitializeAllocationLifetime(Allocation);
        KeInitializeMutex(&Allocation->ResidencyLock, 0);
        InitializeListHead(&Allocation->ResidencyBudgetChargeList);
        Allocation->Adapter = &Adapter;
        Allocation->Size = SIZE;
        Allocation->Alignment = PAGE_SIZE;
        Allocation->SegmentId = 1;
        Allocation->SegmentOffset = Index * SIZE;
        Allocation->SegmentCpuMapping = VidMmMapsWholeSegments() ? NULL : Video + Index * SIZE;
        Allocation->SystemMemory = System[Index];
        Allocation->Resident = TRUE;
        InitializeListHead(&Allocation->SegmentEntry);
        ExAcquireFastMutex(&Segment.Lock);
        DxgkpVidMmInsertSegmentEntryLocked(&Segment, Allocation);
        ExReleaseFastMutex(&Segment.Lock);
        InsertTailList(&DxgkVidMmAllocationListHead, &Allocation->GlobalAllocationEntry);
        for (Offset = 0; Offset < SIZE; ++Offset)
            Video[Index * SIZE + Offset] = Content(Index, Offset);
    }
    Allocations[Locked].UserModeMappingCount = 1;
    Allocations[Painted].RedirectionSurfaceHandle = 1;
    Allocations[Painted].CpuAddress = Video + Painted * SIZE;
    Allocations[Persistent].PersistentCpuMapping = TRUE;
    for (Index = 0; Index < Reserved; ++Index)
        Allocations[Index].ResidencyReferenceCount = 0;
    Releases = 0;
}

int main(void)
{
    NTSTATUS Status;
    ULONG Index;

    DxgkpVidMmEnsureGlobalsInitialized();
    Setup();
    Status = DxgkVidMmPrepareForPowerDown(&Adapter);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "power down: 0x%08x", (unsigned)Status);
    HOST_CHECK_MSG(!Allocations[Unused].Resident && Releases == 1, "power down: %u placements given up", (unsigned)Releases);

    memset(Video, 0x5A, sizeof(Video));
    Status = DxgkVidMmRestoreAfterPowerUp(&Adapter);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "power up: 0x%08x", (unsigned)Status);
    HOST_CHECK_MSG(!Allocations[Unused].Resident && Differences(System[Unused], Unused) == 0, "%s: %u bytes lost", Names[Unused],
                   (unsigned)Differences(System[Unused], Unused));
    for (Index = Locked; Index < Count; ++Index)
    {
        HOST_CHECK_MSG(Allocations[Index].Resident && Allocations[Index].SegmentOffset == Index * SIZE, "%s: it moved", Names[Index]);
        HOST_CHECK_MSG(Differences(Video + Index * SIZE, Index) == 0, "%s: %u bytes lost", Names[Index],
                       (unsigned)Differences(Video + Index * SIZE, Index));
    }

    /* What was copied once is not copied over newer content later */
    Video[Locked * SIZE] ^= 0xFF;
    HOST_CHECK(DxgkVidMmRestoreAfterPowerUp(&Adapter) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Differences(Video + Locked * SIZE, Locked) == 1, "a second power up changed the memory");

    /* The hardware still reads a pinned frame, so the adapter must not lose power */
    Setup();
    Allocations[Unused].SubmissionResidencyPinCount = 1;
    HOST_CHECK(DxgkVidMmPrepareForPowerDown(&Adapter) == STATUS_DEVICE_BUSY && Allocations[Unused].Resident);

    /* Memory that cannot be copied now is lost, as after a reset, and does not keep the adapter from sleeping */
    Setup();
    Segment.Flags.CpuVisible = 0;
    Status = DxgkVidMmPrepareForPowerDown(&Adapter);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "memory without a CPU view: 0x%08x", (unsigned)Status);
    HOST_CHECK(!Allocations[Unused].Resident && Allocations[Unused].ContentLost);
    HOST_CHECK(!Allocations[Reserved].Resident && Allocations[Reserved].ContentLost);
    HOST_CHECK(Allocations[Locked].Resident && !Allocations[Locked].SavedInPlace);
    return HOST_CHECK_DONE();
}
