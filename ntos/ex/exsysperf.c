/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     What the system has been doing: the counters it keeps as it runs
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

/*
 * How much paged pool the registry may take and how much it has taken. The
 * configuration manager does not publish these, so the figure a caller sets is
 * the figure it is given back.
 */
ULONG ExpRegistryQuotaAllowed = 0;
ULONG ExpRegistryQuotaUsed = 0;

/* TODO: the memory manager does not hold the system cache working set to these limits */
EX_PUSH_LOCK ExpFileCacheLock;
BOOLEAN ExpFileCacheLimitsSet = FALSE;
SIZE_T ExpFileCacheMinimum = 0;
SIZE_T ExpFileCacheMaximum = 0;
ULONG ExpFileCacheFlags = 0;

/* PRIVATE DATA ***************************************************************/

#define EXP_SYSPERF_TAG 'freP'

FIRMWARE_TYPE NTAPI ExGetFirmwareType(VOID);

VOID NTAPI ExQueryPoolUsage(_Out_ PULONG PagedPoolPages,
    _Out_ PULONG NonPagedPoolPages, _Out_ PULONG PagedPoolAllocs,
    _Out_ PULONG PagedPoolFrees, _Out_ PULONG PagedPoolLookasideHits,
    _Out_ PULONG NonPagedPoolAllocs, _Out_ PULONG NonPagedPoolFrees,
    _Out_ PULONG NonPagedPoolLookasideHits);

/* PRIVATE FUNCTIONS **********************************************************/

/*
 * Most counters are kept on the processor that moved them, so none of them has
 * to be written under a lock. A figure for the whole machine is the sum over
 * every processor, which is what this walks.
 */
static
VOID
ExpSumProcessorCounters(
    _Out_ PSYSTEM_PERFORMANCE_INFORMATION Info)
{
    ULONG Index;

    for (Index = 0; Index < (ULONG)KeNumberProcessors; Index++)
    {
        PKPRCB Prcb = KiProcessorBlock[Index];

        KiRefreshProcessorRunTime(Prcb);
        Info->IdleProcessTime.QuadPart +=
            (LONGLONG)Prcb->IdleThread->KernelTime * KeMaximumIncrement;

        Info->IoReadTransferCount.QuadPart +=
            Prcb->IoReadTransferCount.QuadPart;
        Info->IoWriteTransferCount.QuadPart +=
            Prcb->IoWriteTransferCount.QuadPart;
        Info->IoOtherTransferCount.QuadPart +=
            Prcb->IoOtherTransferCount.QuadPart;

        Info->IoReadOperationCount += Prcb->IoReadOperationCount;
        Info->IoWriteOperationCount += Prcb->IoWriteOperationCount;
        Info->IoOtherOperationCount += Prcb->IoOtherOperationCount;

        Info->PageFaultCount += Prcb->MmPageFaultCount;
        Info->CopyOnWriteCount += Prcb->MmCopyOnWriteCount;
        Info->TransitionCount += Prcb->MmTransitionCount;
        Info->CacheTransitionCount += Prcb->MmCacheTransitionCount;
        Info->DemandZeroCount += Prcb->MmDemandZeroCount;
        Info->PageReadCount += Prcb->MmPageReadCount;
        Info->PageReadIoCount += Prcb->MmPageReadIoCount;
        Info->CacheReadCount += Prcb->MmCacheReadCount;
        Info->CacheIoCount += Prcb->MmCacheIoCount;
        Info->DirtyPagesWriteCount += Prcb->MmDirtyPagesWriteCount;
        Info->DirtyWriteIoCount += Prcb->MmDirtyWriteIoCount;
        Info->MappedPagesWriteCount += Prcb->MmMappedPagesWriteCount;
        Info->MappedWriteIoCount += Prcb->MmMappedWriteIoCount;

        Info->CcFastReadNoWait += Prcb->CcFastReadNoWait;
        Info->CcFastReadWait += ReadULongNoFence(&Prcb->CcFastReadWait);
        Info->CcFastReadNotPossible += Prcb->CcFastReadNotPossible;
        Info->CcCopyReadNoWait += ReadULongNoFence(&Prcb->CcCopyReadNoWait);
        Info->CcCopyReadWait += ReadULongNoFence(&Prcb->CcCopyReadWait);
        Info->CcCopyReadNoWaitMiss += ReadULongNoFence(&Prcb->CcCopyReadNoWaitMiss);

        Info->ContextSwitches += KeGetContextSwitches(Prcb);
        Info->SystemCalls += Prcb->KeSystemCalls;
    }
}

static
ULONG
ExpCountLookasideHits(
    _In_ PLIST_ENTRY ListHead)
{
    PLIST_ENTRY Entry;
    ULONG Hits = 0;

    for (Entry = ListHead->Flink; Entry != ListHead; Entry = Entry->Flink)
    {
        PGENERAL_LOOKASIDE_POOL Lookaside =
            CONTAINING_RECORD(Entry, GENERAL_LOOKASIDE_POOL, ListEntry);

        ULONG Allocates = ReadULongNoFence(&Lookaside->TotalAllocates);
        ULONG Misses = ReadULongNoFence(&Lookaside->AllocateMisses);
        if (Allocates > Misses)
            Hits += Allocates - Misses;
    }

    return Hits;
}

/* PUBLIC FUNCTIONS ***********************************************************/

NTSTATUS
NTAPI
ExpQueryPerformanceInformation(
    _Out_ PSYSTEM_PERFORMANCE_INFORMATION Buffer,
    _In_ ULONG Length,
    _Out_ PULONG ReturnLength)
{
    SYSTEM_PERFORMANCE_INFORMATION Local;
    PSYSTEM_PERFORMANCE_INFORMATION Info = &Local;
    ULONG DirtyPages;
    ULONG DirtyPageThreshold;
    ULONG PagedHeapHits;
    ULONG NonPagedHeapHits;
    SIZE_T PeakCommitment;

    /* A caller built for the older, shorter record gets the fields it has room for */
    if (Length < FIELD_OFFSET(SYSTEM_PERFORMANCE_INFORMATION, CcTotalDirtyPages))
    {
        *ReturnLength = sizeof(SYSTEM_PERFORMANCE_INFORMATION);
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    RtlZeroMemory(Info, sizeof(*Info));

    ExpSumProcessorCounters(Info);

    Info->AvailablePages = (ULONG)MmQueryAvailablePages();
    Info->CommittedPages = (ULONG)MmQuerySystemCommitCharge(&PeakCommitment);
    Info->CommitLimit = (ULONG)MmTotalCommitLimit;
    Info->PeakCommitment = (ULONG)PeakCommitment;
    Info->ResidentAvailablePages = (LONGLONG)MmResidentAvailablePages;
    Info->SharedCommittedPages = MmSharedCommit;

    ExQueryPoolUsage(&Info->PagedPoolPages,
                     &Info->NonPagedPoolPages,
                     &Info->PagedPoolAllocs,
                     &Info->PagedPoolFrees,
                     &PagedHeapHits,
                     &Info->NonPagedPoolAllocs,
                     &Info->NonPagedPoolFrees,
                     &NonPagedHeapHits);

    Info->NonPagedPoolLookasideHits =
        ExpCountLookasideHits(&ExpNonPagedLookasideListHead);
    Info->PagedPoolLookasideHits =
        ExpCountLookasideHits(&ExpPagedLookasideListHead);

    CcNtQueryDirtyPages(&DirtyPages, &DirtyPageThreshold);

    Info->CcMapDataNoWait = ReadULongNoFence(&CcMapDataNoWait);
    Info->CcMapDataWait = ReadULongNoFence(&CcMapDataWait);
    Info->CcPinMappedDataCount = ReadULongNoFence(&CcPinMappedDataCount);
    Info->CcPinReadWait = ReadULongNoFence(&CcPinReadWait);
    Info->CcTotalDirtyPages = DirtyPages;
    Info->CcDirtyPageThreshold = DirtyPageThreshold;

    /* TODO: the free system page-table entries and the resident code and
       driver page counts are not kept. */

    *ReturnLength = min(Length, (ULONG)sizeof(Local));
    RtlCopyMemory(Buffer, &Local, *ReturnLength);

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
ExpQueryInterruptInformation(
    _Out_ PSYSTEM_INTERRUPT_INFORMATION Info,
    _In_ ULONG Length,
    _Out_ PULONG ReturnLength)
{
    ULONG Needed;
    ULONG Index;

    Needed = KeNumberProcessors *
             (ULONG)sizeof(SYSTEM_INTERRUPT_INFORMATION);

    *ReturnLength = Needed;

    if (Length < Needed)
    {
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    for (Index = 0; Index < (ULONG)KeNumberProcessors; Index++)
    {
        PKPRCB Prcb = KiProcessorBlock[Index];

        RtlZeroMemory(&Info[Index], sizeof(Info[Index]));

        Info[Index].ContextSwitches = KeGetContextSwitches(Prcb);
        Info[Index].DpcCount = Prcb->DpcLastCount;
        Info[Index].DpcRate = Prcb->DpcRequestRate;
        Info[Index].TimeIncrement = KeMaximumIncrement;
        Info[Index].DpcBypassCount = 0;
        Info[Index].ApcBypassCount = 0;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
ExpQueryExceptionInformation(
    _Out_ PSYSTEM_EXCEPTION_INFORMATION Info,
    _In_ ULONG Length)
{
    ULONG Index;

    if (Length < sizeof(SYSTEM_EXCEPTION_INFORMATION))
    {
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    RtlZeroMemory(Info, sizeof(*Info));

    for (Index = 0; Index < (ULONG)KeNumberProcessors; Index++)
    {
        PKPRCB Prcb = KiProcessorBlock[Index];

        Info->AlignmentFixupCount += Prcb->KeAlignmentFixupCount;
        Info->ExceptionDispatchCount += Prcb->KeExceptionDispatchCount;
    }

    /* The emulation counts belong to processors that need an emulator. */
    Info->FloatingEmulationCount = 0;
    Info->ByteWordEmulationCount = 0;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
ExpQueryContextSwitchInformation(
    _Out_ PSYSTEM_CONTEXT_SWITCH_INFORMATION Info,
    _In_ ULONG Length)
{
    ULONG Index;

    if (Length < sizeof(SYSTEM_CONTEXT_SWITCH_INFORMATION))
    {
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    RtlZeroMemory(Info, sizeof(*Info));

    for (Index = 0; Index < (ULONG)KeNumberProcessors; Index++)
    {
        Info->ContextSwitches += KeGetContextSwitches(KiProcessorBlock[Index]);
    }

    /* TODO: the scheduler does not count how it chose a processor, so the
       breakdown of those choices is reported as none. */

    return STATUS_SUCCESS;
}

/*
 * The time each processor has spent doing nothing, which is what a caller
 * watching how busy the machine is subtracts from the whole.
 */
NTSTATUS
NTAPI
ExpQueryProcessorIdleInformation(
    _Out_ PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG ReturnLength)
{
    PULONG64 Times = Buffer;
    ULONG Needed;
    ULONG Index;

    Needed = KeNumberProcessors * (ULONG)sizeof(ULONG64);

    *ReturnLength = Needed;

    if (Length < Needed)
    {
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    for (Index = 0; Index < (ULONG)KeNumberProcessors; Index++)
    {
        PKPRCB Prcb = KiProcessorBlock[Index];

        KiRefreshProcessorRunTime(Prcb);
        Times[Index] = (ULONG64)Prcb->IdleThread->KernelTime *
                       KeMaximumIncrement;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
ExpQueryProcessorCycleTimeInformation(
    _Out_ PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG ReturnLength,
    _In_ BOOLEAN IdleOnly)
{
    PULONGLONG Times = Buffer;
    ULONG Needed;
    ULONG Index;

    Needed = KeNumberProcessors * (ULONG)sizeof(ULONGLONG);

    *ReturnLength = Needed;

    if (Length < Needed)
    {
        return IdleOnly ? STATUS_BUFFER_TOO_SMALL : STATUS_INFO_LENGTH_MISMATCH;
    }

    for (Index = 0; Index < (ULONG)KeNumberProcessors; Index++)
    {
        PKPRCB Prcb = KiProcessorBlock[Index];

        KiRefreshProcessorRunTime(Prcb);
        Times[Index] = IdleOnly ? Prcb->IdleThread->CycleTime :
                                  Prcb->CycleTime;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
ExpQueryTimeAdjustment(
    _Out_ PSYSTEM_QUERY_TIME_ADJUST_INFORMATION Info,
    _In_ ULONG Length)
{
    ULONG Adjustment;
    BOOLEAN Enabled;

    if (Length != sizeof(SYSTEM_QUERY_TIME_ADJUST_INFORMATION))
    {
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    KiQueryTimeAdjustment(&Adjustment, &Enabled);
    Info->TimeAdjustment = Adjustment;
    Info->TimeIncrement = KeMaximumIncrement;
    Info->Enable = !Enabled;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
ExpQueryDpcBehaviour(
    _Out_ PSYSTEM_DPC_BEHAVIOR_INFORMATION Info,
    _In_ ULONG Length)
{
    if (Length < sizeof(SYSTEM_DPC_BEHAVIOR_INFORMATION))
    {
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    Info->Spare = 0;
    Info->DpcQueueDepth = KiMaximumDpcQueueDepth;
    Info->MinimumDpcRate = KiMinimumDpcRate;
    Info->AdjustDpcThreshold = KiAdjustDpcThreshold;
    Info->IdealDpcRate = KiIdealDpcRate;

    return STATUS_SUCCESS;
}

/*
 * How much of the paging files is in use. A machine with no paging file has
 * nothing to report, which is not an error.
 */
NTSTATUS
NTAPI
ExpQueryPageFileInformation(
    _Out_opt_ PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG ReturnLength)
{
    PSYSTEM_PAGEFILE_INFORMATION Info;
    UNICODE_STRING Name;
    ULONG64 TotalPages;
    ULONG64 PagesInUse;
    ULONG64 PeakPagesInUse;
    ULONG Used = 0;
    ULONG Needed;

    PAGED_CODE();

    *ReturnLength = 0;

    if (!MmQueryPagingFileUsage(&TotalPages,
                                &PagesInUse,
                                &PeakPagesInUse,
                                &Name))
    {
        return STATUS_SUCCESS;
    }

    Needed = (ULONG)sizeof(SYSTEM_PAGEFILE_INFORMATION) +
             Name.Length + (ULONG)sizeof(WCHAR);
    Needed = (ULONG)ALIGN_UP_BY(Needed, sizeof(ULONG_PTR));

    if ((Buffer == NULL) || (Needed > Length))
    {
        *ReturnLength = Needed;
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    Info = Buffer;

    Info->NextEntryOffset = 0;
    Info->TotalSize = (ULONG)TotalPages;
    Info->TotalInUse = (ULONG)PagesInUse;
    Info->PeakUsage = (ULONG)PeakPagesInUse;

    Info->PageFileName.Length = Name.Length;
    Info->PageFileName.MaximumLength = (USHORT)(Name.Length + sizeof(WCHAR));
    Info->PageFileName.Buffer =
        (PWCHAR)((PUCHAR)Buffer + sizeof(SYSTEM_PAGEFILE_INFORMATION));

    RtlCopyMemory(Info->PageFileName.Buffer, Name.Buffer, Name.Length);
    Info->PageFileName.Buffer[Name.Length / sizeof(WCHAR)] = UNICODE_NULL;

    Used = Needed;

    *ReturnLength = Used;

    return STATUS_SUCCESS;
}

/*
 * How the physical pages of the machine are divided between the lists the
 * memory manager keeps them on.
 */
NTSTATUS
NTAPI
ExpQueryMemoryListInformation(
    _Out_ PSYSTEM_MEMORY_LIST_INFORMATION Info,
    _In_ ULONG Length)
{
    if (Length < sizeof(SYSTEM_MEMORY_LIST_INFORMATION))
    {
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    MM_PAGE_LIST_COUNTS Counts;

    MmQueryPageListCounts(&Counts);

    RtlZeroMemory(Info, sizeof(*Info));

    Info->ZeroPageCount = Counts.Zeroed;
    Info->FreePageCount = Counts.Free;
    Info->ModifiedPageCount = Counts.Modified;
    Info->ModifiedNoWritePageCount = 0; /* TODO: NVS keeps no separate modified-no-write list */
    Info->BadPageCount = Counts.Bad;
    Info->ModifiedPageCountPageFile = Counts.Modified;

    /* The standby pages are reported against the one priority that is kept. */
    Info->PageCountByPriority[0] = Counts.Standby;

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
ExpQueryFileCacheInformation(
    _Out_ PSYSTEM_FILECACHE_INFORMATION Info,
    _In_ ULONG Length)
{
    if (Length < sizeof(SYSTEM_FILECACHE_INFORMATION))
    {
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    ULONG MappedPages;
    ULONG MaximumPages;
    SIZE_T Minimum = 0;
    SIZE_T Maximum;
    ULONG Flags;

    CcNtQueryCachePages(&MappedPages, &MaximumPages);
    Maximum = (SIZE_T)MaximumPages << PAGE_SHIFT;

    KeEnterCriticalRegion();
    ExAcquirePushLockShared(&ExpFileCacheLock);
    if (ExpFileCacheLimitsSet)
    {
        Minimum = ExpFileCacheMinimum;
        Maximum = ExpFileCacheMaximum;
    }
    Flags = ExpFileCacheFlags;
    ExReleasePushLockShared(&ExpFileCacheLock);
    KeLeaveCriticalRegion();

    RtlZeroMemory(Info, sizeof(*Info));

    Info->CurrentSize = (SIZE_T)MappedPages << PAGE_SHIFT;
    Info->PeakSize = Info->CurrentSize;
    Info->MinimumWorkingSet = Minimum;
    Info->MaximumWorkingSet = Maximum;
    Info->CurrentSizeIncludingTransitionInPages = MappedPages;
    Info->PeakSizeIncludingTransitionInPages = MappedPages;
    Info->Flags = Flags;

    /* TODO: the cache manager does not keep a fault count of its own. */

    return STATUS_SUCCESS;
}

static
PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX
ExpQueryProcessorCores(
    _Out_ PULONG Length)
{
    PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX Cores;
    NTSTATUS Status;

    *Length = 0;
    Status = KeQueryLogicalProcessorRelationship(NULL, RelationProcessorCore, NULL, Length);
    if ((Status != STATUS_INFO_LENGTH_MISMATCH) || (*Length == 0))
        return NULL;

    Cores = ExAllocatePoolWithTag(PagedPool, *Length, EXP_SYSPERF_TAG);
    if (Cores == NULL)
        return NULL;

    Status = KeQueryLogicalProcessorRelationship(NULL, RelationProcessorCore, Cores, Length);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Cores, EXP_SYSPERF_TAG);
        return NULL;
    }

    return Cores;
}

static
PSYSTEM_LOGICAL_PROCESSOR_INFORMATION
ExpNextLogicalProcessorRecord(
    _In_ PSYSTEM_LOGICAL_PROCESSOR_INFORMATION Records,
    _Inout_ PULONG Written,
    _In_ ULONG Count,
    _In_ LOGICAL_PROCESSOR_RELATIONSHIP Relationship,
    _In_ KAFFINITY Mask)
{
    PSYSTEM_LOGICAL_PROCESSOR_INFORMATION Record;

    if (*Written >= Count)
    {
        return NULL;
    }

    Record = &Records[(*Written)++];
    RtlZeroMemory(Record, sizeof(*Record));
    Record->ProcessorMask = (ULONG_PTR)Mask;
    Record->Relationship = Relationship;

    return Record;
}

/*
 * How the processors of the machine relate to each other: which of them share
 * a core, a cache or a package, and which node each belongs to. The caches and
 * the packages are the ones the architecture's own code found on the processors.
 */
NTSTATUS
NTAPI
ExpQueryLogicalProcessorInformation(
    _Out_opt_ PVOID Buffer,
    _In_ ULONG Length,
    _Out_ PULONG ReturnLength)
{
    PSYSTEM_LOGICAL_PROCESSOR_INFORMATION Record;
    PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX Cores, Core;
    PKI_CACHE_RECORD Caches;
    PKAFFINITY Packages;
    GROUP_AFFINITY Affinity;
    USHORT HighestNode = KeQueryHighestNodeNumber();
    ULONG CacheCount;
    ULONG PackageCount;
    ULONG CoresLength;
    ULONG Count = 0;
    ULONG Written = 0;
    ULONG Needed;
    ULONG Index;
    ULONG Offset;
    USHORT Node;

    PAGED_CODE();

    Cores = ExpQueryProcessorCores(&CoresLength);
    if (Cores == NULL)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Caches = ExAllocatePoolWithTag(PagedPool,
                                   KI_MAX_CACHE_RECORDS * sizeof(KI_CACHE_RECORD) +
                                   MAXIMUM_PROCESSORS * sizeof(KAFFINITY),
                                   EXP_SYSPERF_TAG);
    if (Caches == NULL)
    {
        ExFreePoolWithTag(Cores, EXP_SYSPERF_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Packages = (PKAFFINITY)(Caches + KI_MAX_CACHE_RECORDS);

    KiQueryProcessorTopology(Caches,
                             KI_MAX_CACHE_RECORDS,
                             &CacheCount,
                             Packages,
                             MAXIMUM_PROCESSORS,
                             &PackageCount);

    if (PackageCount == 0)
    {
        Packages[0] = KeActiveProcessors.Bitmap[0];
        PackageCount = 1;
    }

    for (Offset = 0; Offset < CoresLength; Offset += Core->Size)
    {
        Core = (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)((PUCHAR)Cores + Offset);
        ASSERT(Core->Relationship == RelationProcessorCore && Core->Size != 0);
        Count++;
    }

    for (Node = 0; Node <= HighestNode; Node++)
    {
        KeQueryNodeActiveAffinity(Node, &Affinity, NULL);
        if (Affinity.Mask != 0) Count++;
    }

    Count += CacheCount + PackageCount;
    Needed = Count * (ULONG)sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION);

    *ReturnLength = Needed;

    if ((Buffer == NULL) || (Length < Needed))
    {
        ExFreePoolWithTag(Caches, EXP_SYSPERF_TAG);
        ExFreePoolWithTag(Cores, EXP_SYSPERF_TAG);
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    _SEH2_TRY
    {
        for (Offset = 0; Offset < CoresLength; Offset += Core->Size)
        {
            Core = (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)((PUCHAR)Cores + Offset);

            Record = ExpNextLogicalProcessorRecord(Buffer,
                                                   &Written,
                                                   Count,
                                                   RelationProcessorCore,
                                                   Core->Processor.GroupMask[0].Mask);
            if (Record == NULL) break;

            Record->ProcessorCore.Flags = Core->Processor.Flags;
        }

        for (Index = 0; Index < CacheCount; Index++)
        {
            Record = ExpNextLogicalProcessorRecord(Buffer,
                                                   &Written,
                                                   Count,
                                                   RelationCache,
                                                   Caches[Index].ProcessorSet);
            if (Record == NULL) break;

            Record->Cache = Caches[Index].Descriptor;
        }

        for (Index = 0; Index < PackageCount; Index++)
        {
            if (ExpNextLogicalProcessorRecord(Buffer,
                                              &Written,
                                              Count,
                                              RelationProcessorPackage,
                                              Packages[Index]) == NULL) break;
        }

        for (Node = 0; Node <= HighestNode; Node++)
        {
            KeQueryNodeActiveAffinity(Node, &Affinity, NULL);
            if (Affinity.Mask == 0) continue;

            Record = ExpNextLogicalProcessorRecord(Buffer,
                                                   &Written,
                                                   Count,
                                                   RelationNumaNode,
                                                   Affinity.Mask);
            if (Record == NULL) break;

            Record->NumaNode.NodeNumber = Node;
        }
    }
    _SEH2_FINALLY
    {
        ExFreePoolWithTag(Caches, EXP_SYSPERF_TAG);
        ExFreePoolWithTag(Cores, EXP_SYSPERF_TAG);
    }
    _SEH2_END;

    *ReturnLength = Written * (ULONG)sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION);

    return STATUS_SUCCESS;
}

SYSTEM_BOOT_ENVIRONMENT_INFORMATION ExpBootEnvironmentInformation;

NTSTATUS
NTAPI
ExpQueryBootEnvironmentInformation(
    _Out_ PSYSTEM_BOOT_ENVIRONMENT_INFORMATION Info,
    _In_ ULONG Length)
{
    if (Length < sizeof(SYSTEM_BOOT_ENVIRONMENT_INFORMATION))
    {
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    RtlZeroMemory(Info, sizeof(*Info));

    Info->BootIdentifier = ExpBootEnvironmentInformation.BootIdentifier;
    Info->FirmwareType = ExGetFirmwareType();
    Info->BootFlags = 0;

    return STATUS_SUCCESS;
}

C_ASSERT(sizeof(SYSTEM_BOOT_GRAPHICS_INFORMATION) == 0x20);

static
SYSTEM_PIXEL_FORMAT
ExpBootGraphicsPixelFormat(
    _In_ PLOADER_PARAMETER_FRAMEBUFFER FrameBuffer)
{
    if ((FrameBuffer->PixelFormat == 32) &&
        (FrameBuffer->RedMask == 0x00FF0000) &&
        (FrameBuffer->GreenMask == 0x0000FF00) &&
        (FrameBuffer->BlueMask == 0x000000FF))
    {
        return SystemPixelFormatB8G8R8X8;
    }

    /* TODO: INFO_NEEDED: the formats Windows reports for the other framebuffer layouts */
    return SystemPixelFormatUnknown;
}

NTSTATUS
NTAPI
ExpQueryBootGraphicsInformation(
    _Out_ PSYSTEM_BOOT_GRAPHICS_INFORMATION Info,
    _In_ ULONG Length,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    LOADER_PARAMETER_FRAMEBUFFER FrameBuffer;

    if (Length != sizeof(SYSTEM_BOOT_GRAPHICS_INFORMATION))
    {
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    /* TODO: INFO_NEEDED: what Windows reports when the firmware left no framebuffer */
    if (!InbvGetGopFrameBufferInfo(&FrameBuffer))
    {
        return STATUS_UNSUCCESSFUL;
    }
    ASSERT(FrameBuffer.FrameBufferBase.QuadPart != 0);

    RtlZeroMemory(Info, sizeof(*Info));
    if (PreviousMode == KernelMode)
    {
        Info->FrameBuffer = FrameBuffer.FrameBufferBase;
    }
    Info->Width = FrameBuffer.HorizontalResolution;
    Info->Height = FrameBuffer.VerticalResolution;
    Info->PixelStride = FrameBuffer.PixelsPerScanLine;
    Info->Format = ExpBootGraphicsPixelFormat(&FrameBuffer);
    /* FIXME: a rotated firmware framebuffer is reported unrotated */
    Info->DisplayRotation = 0;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
ExpQueryRegistryQuota(
    _Out_ PSYSTEM_REGISTRY_QUOTA_INFORMATION Info,
    _In_ ULONG Length)
{
    if (Length < sizeof(SYSTEM_REGISTRY_QUOTA_INFORMATION))
    {
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    Info->RegistryQuotaAllowed = ExpRegistryQuotaAllowed;
    Info->RegistryQuotaUsed = ExpRegistryQuotaUsed;
    Info->PagedPoolSize = (SIZE_T)MmPagedPoolCommit << PAGE_SHIFT;

    return STATUS_SUCCESS;
}

static
UCHAR
ExpProcessorNode(
    _In_ ULONG Index)
{
    GROUP_AFFINITY Affinity;
    USHORT HighestNode = KeQueryHighestNodeNumber();
    USHORT Node;

    for (Node = 0; Node <= HighestNode; Node++)
    {
        KeQueryNodeActiveAffinity(Node, &Affinity, NULL);
        if (Affinity.Mask & AFFINITY_MASK(Index)) return (UCHAR)Node;
    }

    return 0;
}

static
UCHAR
ExpLastLevelCacheIndex(
    _In_ ULONG Index,
    _In_reads_(CacheCount) PKI_CACHE_RECORD Caches,
    _In_ ULONG CacheCount)
{
    KAFFINITY Shared = AFFINITY_MASK(Index);
    UCHAR Level = 0;
    ULONG Record;
    ULONG Lowest;

    for (Record = 0; Record < CacheCount; Record++)
    {
        if ((Caches[Record].ProcessorSet & AFFINITY_MASK(Index)) &&
            (Caches[Record].Descriptor.Level >= Level))
        {
            Level = Caches[Record].Descriptor.Level;
            Shared = Caches[Record].ProcessorSet;
        }
    }

    for (Lowest = 0; !(Shared & AFFINITY_MASK(Lowest)); Lowest++);

    return (UCHAR)Lowest;
}

static
UCHAR
ExpCoreIndex(
    _In_ ULONG Index,
    _In_reads_bytes_opt_(CoresLength) PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX Cores,
    _In_ ULONG CoresLength)
{
    PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX Core;
    KAFFINITY Shared = AFFINITY_MASK(Index);
    ULONG Offset;
    ULONG Lowest;

    for (Offset = 0; (Cores != NULL) && (Offset < CoresLength); Offset += Core->Size)
    {
        Core = (PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)((PUCHAR)Cores + Offset);
        if (Core->Size == 0)
            break;

        if (Core->Processor.GroupMask[0].Mask & AFFINITY_MASK(Index))
        {
            Shared = Core->Processor.GroupMask[0].Mask;
            break;
        }
    }

    for (Lowest = 0; !(Shared & AFFINITY_MASK(Lowest)); Lowest++);

    return (UCHAR)Lowest;
}

/* One set per logical processor, named 0x100 plus its index (Windows Internals 7th ed., Part 1, ch. 4) */
NTSTATUS
NTAPI
ExpQueryCpuSetInformation(
    _In_reads_bytes_opt_(InputBufferLength) PVOID InputBuffer,
    _In_ ULONG InputBufferLength,
    _Out_writes_bytes_opt_(Length) PVOID SystemInformation,
    _In_ ULONG Length,
    _Out_opt_ PULONG ResultLength,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    PSYSTEM_CPU_SET_INFORMATION Records = SystemInformation;
    PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX Cores;
    PKI_CACHE_RECORD Caches;
    PEPROCESS Process;
    HANDLE ProcessHandle;
    ULONG CoresLength;
    ULONG CacheCount = 0;
    ULONG SetCount;
    ULONG Count = 0;
    ULONG Needed;
    ULONG Index;
    ULONG Written = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if ((InputBuffer == NULL) || (InputBufferLength != sizeof(HANDLE)))
    {
        return STATUS_INVALID_PARAMETER;
    }

    _SEH2_TRY
    {
        ProcessHandle = *(PHANDLE)InputBuffer;
    }
    _SEH2_EXCEPT(ExSystemExceptionFilter())
    {
        _SEH2_YIELD(return _SEH2_GetExceptionCode());
    }
    _SEH2_END;

    if (ProcessHandle != NULL)
    {
        Status = ObReferenceObjectByHandle(ProcessHandle,
                                           PROCESS_QUERY_LIMITED_INFORMATION,
                                           PsProcessType,
                                           PreviousMode,
                                           (PVOID *)&Process,
                                           NULL);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }

        ObDereferenceObject(Process);
    }

    Count = KeQueryActiveProcessorCountEx(ALL_PROCESSOR_GROUPS);

    Needed = Count * (ULONG)sizeof(SYSTEM_CPU_SET_INFORMATION);

    _SEH2_TRY
    {
        if (PreviousMode != KernelMode)
        {
            if (Length != 0) ProbeForWrite(SystemInformation, Length, sizeof(ULONG));
            if (ResultLength != NULL) ProbeForWriteUlong(ResultLength);
        }

        if (Length < Needed)
        {
            if (ResultLength != NULL) *ResultLength = Needed;
            Status = STATUS_BUFFER_TOO_SMALL;
        }
    }
    _SEH2_EXCEPT(ExSystemExceptionFilter())
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    Caches = ExAllocatePoolWithTag(PagedPool, KI_MAX_CACHE_RECORDS * sizeof(KI_CACHE_RECORD), EXP_SYSPERF_TAG);
    if (Caches != NULL)
    {
        KiQueryProcessorTopology(Caches, KI_MAX_CACHE_RECORDS, &CacheCount, NULL, 0, &SetCount);
    }

    Cores = ExpQueryProcessorCores(&CoresLength);

    _SEH2_TRY
    {
        for (Index = 0; (Index < KeProcessorCount) && (Written < Count); Index++)
        {
            PSYSTEM_CPU_SET_INFORMATION Record = &Records[Written];
            PKPRCB Prcb = KiProcessorBlock[Index];

            if (!KiIsProcessorInSet(KeActiveProcessors.Bitmap, Index)) continue;

            RtlZeroMemory(Record, sizeof(*Record));
            Record->Size = sizeof(*Record);
            Record->Type = CpuSetInformation;
            Record->CpuSet.Id = 0x100 + Index;
            Record->CpuSet.Group = (USHORT)(Index / KiMaximumGroupSize);
            Record->CpuSet.LogicalProcessorIndex = (UCHAR)(Index % KiMaximumGroupSize);
            if (Index < MAXIMUM_PROCESSORS)
            {
                Record->CpuSet.CoreIndex = ExpCoreIndex(Index, Cores, CoresLength);
                Record->CpuSet.LastLevelCacheIndex =
                    ExpLastLevelCacheIndex(Index, Caches, (Caches != NULL) ? CacheCount : 0);
                Record->CpuSet.NumaNodeIndex = ExpProcessorNode(Index);
            }
            else
            {
                /* TODO: the topology records describe only the first word of processors; past it each processor is its own core and cache */
                Record->CpuSet.CoreIndex = Record->CpuSet.LogicalProcessorIndex;
                Record->CpuSet.LastLevelCacheIndex = Record->CpuSet.LogicalProcessorIndex;
            }
            Record->CpuSet.EfficiencyClass = Prcb->PowerState.ArchitecturalEfficiencyClass;
            Record->CpuSet.AllFlags = Prcb->PowerState.Parked ? SYSTEM_CPU_SET_INFORMATION_PARKED : 0;
            Written++;
        }

        if (ResultLength != NULL) *ResultLength = Needed;
    }
    _SEH2_EXCEPT(ExSystemExceptionFilter())
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (Caches != NULL) ExFreePoolWithTag(Caches, EXP_SYSPERF_TAG);
    if (Cores != NULL) ExFreePoolWithTag(Cores, EXP_SYSPERF_TAG);

    return Status;
}

/* EOF */
