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
static ULONG Releases, Copies, NoMemory;
static BOOLEAN HardwareCopies;
static NTSTATUS CopyStatus;

static ULONG LostDevices;
static DXGKRNL_DEVICE Device;
static BOOLEAN ScanoutPins;
static ULONG QueueWaits, Maps;
static SIZE_T MappedOffset;

VOID
DxgkDeviceSetExecutionState(PDXGKRNL_DEVICE Target, D3DKMT_DEVICEEXECUTION_STATE State)
{
    HOST_CHECK(Target == NULL || (Target == &Device && State == D3DKMT_DEVICEEXECUTION_ERROR_OUTOFMEMORY));
    LostDevices += Target != NULL;
}

/* Nothing reaches the hardware while the adapter is exclusively owned */
BOOLEAN DxgkRefreshAllocationMappings(PDXGKRNL_ADAPTER Owner, PDXGKVMM_ALLOCATION Allocation, BOOLEAN Flush) { return !Flush || Owner->KmdExclusiveOwnerThread == NULL; }
BOOLEAN DxgkPagingOperationSupported(PDXGKRNL_ADAPTER Owner, DXGKRNL_PAGING_OP_TYPE Type) { return HardwareCopies && Type == DxgkPagingOpTransfer; }
VOID DxgkGpuVaRecordEvent(CHAR Kind, ULONGLONG A, ULONGLONG B, ULONG C) { }
VOID DxgkpRequestAdapterTimeoutRecovery(PDXGKRNL_ADAPTER Owner) { HOST_CHECK(FALSE); }
VOID FASTCALL KeInvalidateRangeAllCaches(PVOID BaseAddress, ULONG Length) { }
BOOLEAN DxgkPresentHasScanoutPins(PDXGKRNL_ADAPTER Owner) { return ScanoutPins; }
BOOLEAN DxgkSubmissionResidencyPinIsHeld(volatile const LONG *PinCount) { return *PinCount != 0; }

/* A job that waits for a signal stays queued as long as the system sleeps */
NTSTATUS DxgkDeviceWorkWaitForQueued(PDXGKRNL_DEVICE Target, ULONG TimeoutMs)
{
    QueueWaits++;
    return STATUS_TIMEOUT;
}

/* The hardware's own copy, which each call of the test ends at once */
NTSTATUS
DxgkPagingExecuteSynchronous(PDXGKRNL_ADAPTER Owner, PDXGKRNL_DEVICE Device, const DXGKRNL_PAGING_OP *Op)
{
    ULONG Index = (ULONG)((PDXGKVMM_ALLOCATION)Op->Allocation - Allocations);

    HOST_CHECK_MSG(Owner->KmdExclusiveOwnerThread == NULL, "the hardware takes no work from the exclusive owner");
    if (Op->Type == DxgkPagingOpMapAperture)
    {
        HOST_CHECK(Op->DestinationSegmentId == 1 && Op->SourceMdl != NULL && Op->NumberOfPages == SIZE / PAGE_SIZE);
        MappedOffset = Op->OffsetInPages;
        Maps++;
        return CopyStatus;
    }
    Copies++;
    if (NoMemory)
    {
        NoMemory--;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    if (!NT_SUCCESS(CopyStatus))
    {
        if (CopyStatus == STATUS_IO_TIMEOUT)
            HostSetInterruptTime(KeQueryInterruptTime() + 2000 * 10000ULL);
        return CopyStatus;
    }
    if (Op->DestinationSegmentId == 0)
        memcpy(System[Index], Video + Index * SIZE, SIZE);
    else
        memcpy(Video + Index * SIZE, System[Index], SIZE);
    return STATUS_SUCCESS;
}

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
    Releases = Copies = NoMemory = 0;
    HardwareCopies = FALSE;
    CopyStatus = STATUS_SUCCESS;
}

/* Memory that only the hardware reads */
static VOID
SetupHidden(VOID)
{
    Setup();
    Segment.Flags.CpuVisible = 0;
    HardwareCopies = TRUE;
    Adapter.KmdExclusiveOwnerThread = NULL;
}

static VOID
PowerCycle(VOID)
{
    Adapter.KmdExclusiveOwnerThread = PsGetCurrentThread();
    HOST_CHECK(DxgkVidMmPrepareForPowerDown(&Adapter) == STATUS_SUCCESS);
    memset(Video, 0x5A, sizeof(Video));
    HOST_CHECK(DxgkVidMmRestoreAfterPowerUp(&Adapter) == STATUS_SUCCESS);
    Adapter.KmdExclusiveOwnerThread = NULL;
    HOST_CHECK(DxgkVidMmRestoreAfterPowerUp(&Adapter) == STATUS_SUCCESS);
}

static VOID
CheckRestored(const char *Case)
{
    ULONG Index;

    for (Index = Locked; Index < Count; ++Index)
    {
        HOST_CHECK_MSG(!Allocations[Index].SavedInPlace && !Allocations[Index].ContentLost && Differences(Video + Index * SIZE, Index) == 0,
                       "%s, %s: %u bytes lost", Case, Names[Index], (unsigned)Differences(Video + Index * SIZE, Index));
        HOST_CHECK_MSG(Allocations[Index].ReferenceCount == 1, "%s, %s: %d references", Case, Names[Index], (int)Allocations[Index].ReferenceCount);
    }
}

int main(void)
{
    static DXGKVMM_DESTROY_BATCH Batch;
    PDXGKVMM_ALLOCATION Waiting = &Allocations[Locked];
    NTSTATUS Status;
    ULONG Index;
    LONG Fail;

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

    /* The display still reads a pinned frame, so the adapter must not lose power */
    Setup();
    Allocations[Unused].SubmissionResidencyPinCount = 1;
    ScanoutPins = TRUE;
    HOST_CHECK(DxgkVidMmPrepareForPowerDown(&Adapter) == STATUS_DEVICE_BUSY && Allocations[Unused].Resident);
    ScanoutPins = FALSE;

    /* A job that waits for a signal has the address in its commands, so the memory keeps its place */
    Setup();
    for (Index = 0; Index < Count; ++Index)
    {
        Allocations[Index].Device = &Device;
        Allocations[Index].SubmissionResidencyPinCount = 1;
    }
    PowerCycle();
    HOST_CHECK(Releases == 0);
    for (Index = 0; Index < Count; ++Index)
    {
        HOST_CHECK_MSG(Allocations[Index].Resident && !Allocations[Index].SavedInPlace && !Allocations[Index].ContentLost && Differences(Video + Index * SIZE, Index) == 0,
                       "a waiting job uses it, %s: %u bytes lost", Names[Index], (unsigned)Differences(Video + Index * SIZE, Index));
        HOST_CHECK(Allocations[Index].SubmissionResidencyPinCount == 1);
    }
    SetupHidden();
    for (Index = 0; Index < Count; ++Index)
    {
        Allocations[Index].Device = &Device;
        Allocations[Index].SubmissionResidencyPinCount = 1;
    }
    DxgkVidMmSaveBeforeSleep(&Adapter, 5000);
    PowerCycle();
    HOST_CHECK_MSG(Copies == 2 * Count, "%u copies of memory that a waiting job uses", (unsigned)Copies);
    CheckRestored("a waiting job uses it, only the hardware reads it");

    /* System memory in an aperture keeps its content, but the hardware forgets where it is */
    for (Index = 0; Index < 2; ++Index)
    {
        Setup();
        Segment.Flags.Aperture = 1;
        Adapter.KmdExclusiveOwnerThread = NULL;
        Allocations[Reserved].Device = &Device;
        Allocations[Reserved].ApertureMapped = TRUE;
        Allocations[Reserved].SubmissionResidencyPinCount = 1;
        CopyStatus = Index ? STATUS_IO_TIMEOUT : STATUS_SUCCESS;
        LostDevices = Maps = 0;
        DxgkVidMmSaveBeforeSleep(&Adapter, 5000);
        HOST_CHECK(Allocations[Reserved].ApertureMapped);
        Adapter.KmdExclusiveOwnerThread = PsGetCurrentThread();
        HOST_CHECK(DxgkVidMmPrepareForPowerDown(&Adapter) == STATUS_SUCCESS);
        HOST_CHECK(Allocations[Reserved].Resident && !Allocations[Reserved].ApertureMapped);
        HOST_CHECK(DxgkVidMmRestoreAfterPowerUp(&Adapter) == STATUS_SUCCESS && Maps == 0);
        Adapter.KmdExclusiveOwnerThread = NULL;
        HOST_CHECK(DxgkVidMmRestoreAfterPowerUp(&Adapter) == CopyStatus);
        HOST_CHECK_MSG(Maps == 1 && MappedOffset == Reserved * SIZE / PAGE_SIZE, "a waiting job uses an aperture: mapped %u times", (unsigned)Maps);
        HOST_CHECK(Allocations[Reserved].ApertureMapped == !Index && Allocations[Reserved].ContentLost == !!Index && LostDevices == Index);
        HOST_CHECK(!Allocations[Reserved].SavedInPlace);
    }

    /* Memory of a program with a waiting job is given up without waiting for the job */
    Setup();
    for (Index = 0; Index < Count; ++Index)
        Allocations[Index].Device = &Device;
    PowerCycle();
    HOST_CHECK(!Allocations[Unused].Resident && Differences(System[Unused], Unused) == 0);
    CheckRestored("a job of the program waits");
    SetupHidden();
    for (Index = 0; Index < Count; ++Index)
        Allocations[Index].Device = &Device;
    DxgkVidMmSaveBeforeSleep(&Adapter, 5000);
    HOST_CHECK_MSG(Copies == Count, "%u allocations copied while a job waits", (unsigned)Copies);
    PowerCycle();
    CheckRestored("a job of the program waits, only the hardware reads it");
    HOST_CHECK_MSG(QueueWaits == 0, "the sleep waited %u times for a job that cannot run", (unsigned)QueueWaits);

    /* Memory that cannot be copied now is lost, as after a reset, and does not keep the adapter from sleeping */
    Setup();
    Segment.Flags.CpuVisible = 0;
    Status = DxgkVidMmPrepareForPowerDown(&Adapter);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "memory without a CPU view: 0x%08x", (unsigned)Status);
    HOST_CHECK(!Allocations[Unused].Resident && Allocations[Unused].ContentLost);
    HOST_CHECK(!Allocations[Reserved].Resident && Allocations[Reserved].ContentLost);
    HOST_CHECK(Allocations[Locked].Resident && !Allocations[Locked].SavedInPlace);
    HOST_CHECK_MSG(Allocations[Locked].ContentLost, "%s: it lost its content and nobody was told", Names[Locked]);

    SetupHidden();
    DxgkVidMmSaveBeforeSleep(&Adapter, 5000);
    HOST_CHECK_MSG(Copies == Count, "%u allocations copied by the hardware", (unsigned)Copies);
    PowerCycle();
    HOST_CHECK(!Allocations[Unused].Resident && !Allocations[Unused].ContentLost && Differences(System[Unused], Unused) == 0);
    for (Index = Locked; Index < Count; ++Index)
    {
        HOST_CHECK_MSG(Allocations[Index].Resident && !Allocations[Index].SavedInPlace && !Allocations[Index].ContentLost &&
                       Differences(Video + Index * SIZE, Index) == 0, "%s, only the hardware reads it: %u bytes lost", Names[Index],
                       (unsigned)Differences(Video + Index * SIZE, Index));
    }

    /* The adapter stays on after all, and programs change the memory again */
    SetupHidden();
    DxgkVidMmSaveBeforeSleep(&Adapter, 5000);
    HOST_CHECK(DxgkVidMmRestoreAfterPowerUp(&Adapter) == STATUS_SUCCESS && !Allocations[Locked].SavedInPlace);

    /* A place that was given up between the copy and the power down is not written again */
    SetupHidden();
    DxgkVidMmSaveBeforeSleep(&Adapter, 5000);
    DxgkpVidMmReleaseSegmentPlacement(&Allocations[Reserved]);
    PowerCycle();
    HOST_CHECK(!Allocations[Reserved].Resident && Video[Reserved * SIZE] == 0x5A);

    /* A hung copy ends the saving, and what is left is lost instead of the sleep */
    SetupHidden();
    CopyStatus = STATUS_IO_TIMEOUT;
    DxgkVidMmSaveBeforeSleep(&Adapter, 5000);
    HOST_CHECK_MSG(Copies == 1, "%u copies tried on hung hardware", (unsigned)Copies);
    PowerCycle();
    HOST_CHECK(!Allocations[Reserved].Resident && Allocations[Reserved].ContentLost);

    /* Whichever request for memory fails at the wake, the content comes back */
    for (Fail = 0; Fail < 8; ++Fail)
    {
        Setup();
        HOST_CHECK(DxgkVidMmPrepareForPowerDown(&Adapter) == STATUS_SUCCESS);
        memset(Video, 0x5A, sizeof(Video));
        HostPoolFailAfter = Fail;
        DxgkVidMmRestoreAfterPowerUp(&Adapter);
        Adapter.KmdExclusiveOwnerThread = NULL;
        DxgkVidMmRestoreAfterPowerUp(&Adapter);
        HostPoolFailAfter = -1;
        CheckRestored("a wake without memory");

        SetupHidden();
        DxgkVidMmSaveBeforeSleep(&Adapter, 5000);
        Adapter.KmdExclusiveOwnerThread = PsGetCurrentThread();
        HOST_CHECK(DxgkVidMmPrepareForPowerDown(&Adapter) == STATUS_SUCCESS);
        memset(Video, 0x5A, sizeof(Video));
        HostPoolFailAfter = Fail;
        DxgkVidMmRestoreAfterPowerUp(&Adapter);
        Adapter.KmdExclusiveOwnerThread = NULL;
        DxgkVidMmRestoreAfterPowerUp(&Adapter);
        HostPoolFailAfter = -1;
        CheckRestored("a wake without memory for the hardware");
    }

    /* The hardware's copy finds no memory for a while */
    for (Index = 1; Index <= 10; ++Index)
    {
        SetupHidden();
        DxgkVidMmSaveBeforeSleep(&Adapter, 5000);
        NoMemory = Index;
        PowerCycle();
        CheckRestored("a wake short of memory");
    }

    /* Without any memory the content is lost, and the wake ends */
    SetupHidden();
    DxgkVidMmSaveBeforeSleep(&Adapter, 5000);
    Adapter.KmdExclusiveOwnerThread = PsGetCurrentThread();
    HOST_CHECK(DxgkVidMmPrepareForPowerDown(&Adapter) == STATUS_SUCCESS);
    Adapter.KmdExclusiveOwnerThread = NULL;
    NoMemory = MAXLONG;
    LostDevices = 0;
    Allocations[Locked].Device = &Device;
    HOST_CHECK(DxgkVidMmRestoreAfterPowerUp(&Adapter) == STATUS_INSUFFICIENT_RESOURCES);
    for (Index = Locked; Index < Count; ++Index)
        HOST_CHECK(!Allocations[Index].SavedInPlace && Allocations[Index].ContentLost && Allocations[Index].ReferenceCount == 1);
    HOST_CHECK_MSG(LostDevices == 1, "%u programs were told that their memory is lost", (unsigned)LostDevices);

    /* An allocation that waits for its destruction comes back too, as the hardware may still read it */
    Setup();
    RemoveEntryList(&Allocations[Locked].GlobalAllocationEntry);
    InitializeListHead(&Allocations[Locked].GlobalAllocationEntry);
    Batch.Adapter = &Adapter;
    Batch.Listed = Batch.LifetimeReferenceCount = Batch.PendingAllocationCount = 1;
    Batch.AllocationCount = 1;
    Batch.Allocations = &Waiting;
    InsertTailList(&DxgkVidMmDestroyBatchListHead, &Batch.QuarantineEntry);
    HOST_CHECK(DxgkVidMmPrepareForPowerDown(&Adapter) == STATUS_SUCCESS);
    memset(Video, 0x5A, sizeof(Video));
    HostPoolFailAfter = 0;
    HOST_CHECK(DxgkVidMmRestoreAfterPowerUp(&Adapter) == STATUS_SUCCESS);
    HostPoolFailAfter = -1;
    CheckRestored("waiting for destruction");
    HOST_CHECK(Batch.LifetimeReferenceCount == 1 && Batch.PendingAllocationCount == 1);
    RemoveEntryList(&Batch.QuarantineEntry);

    SetupHidden();
    DxgkVidMmSaveBeforeSleep(&Adapter, 0);
    HOST_CHECK_MSG(Copies == 0, "%u copies after the time was up", (unsigned)Copies);
    return HOST_CHECK_DONE();
}
