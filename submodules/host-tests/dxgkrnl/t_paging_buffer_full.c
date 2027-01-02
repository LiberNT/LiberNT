/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Paging work that fills its buffer continues in the next one, as DxgkDdiBuildPagingBuffer describes
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include "drivers/directx/dxgkrnl/paging.c"
#include "drivers/directx/dxgkrnl/paging_core.c"
#include <hostrt.h>

#define POOL_BUFFERS 4
#define COMMAND_BYTES 64
#define BUFFER_COMMANDS 32
#define RECORD_BYTES 24
#define MAX_OPERATIONS 64
#define MAX_PACKETS 64
#define SYNC_OBJECT 0x40
#define SYNC_VALUE 7
#define SYNC_ADDRESS 0x7000
#define SIGNAL_COMMAND 0x51600000

typedef struct _PACKET
{
    ULONG Commands;
    ULONG PrivateBytes;
    ULONG Signals;
    ULONG References;
    BOOLEAN GpuSignal;
} PACKET;

DPT_BANK g_DxgPresentTrace;
volatile LONG64 DxgkDiagGlobalSequence;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_CONTEXT PagingContext;
static DXGKRNL_DEVICE SignalOwner;
static DXGKRNL_SEGMENT Segment;
static DXGKRNL_DMA_BUFFER Pool[POOL_BUFFERS];
static UCHAR Commands[POOL_BUFFERS][BUFFER_COMMANDS * COMMAND_BYTES];
static UCHAR Records[POOL_BUFFERS][MAX_OPERATIONS * RECORD_BYTES];
static BOOLEAN Held[POOL_BUFFERS];
static ULONG HeldCount, MostHeld, PrivateBytes;
static PACKET Packets[MAX_PACKETS];
static ULONG PacketCount, RefusedPacket, CpuSignals, Waits, LastWait;
static ULONG Ran[2 * MAX_OPERATIONS], RanCount;
static ULONG Passes, SilentFrom, RefusedOperation, Mapped, Unmapped;
static ULONG SignalCommands, SignalReferences;
static BOOLEAN RefusalsWriteRecords;
static LONG Calls;

BOOLEAN NTAPI DxgkAcquireKmdCall(PDXGKRNL_ADAPTER a) { HOST_CHECK(a == &Adapter); ++Calls; return TRUE; }
VOID NTAPI DxgkReleaseKmdCall(PDXGKRNL_ADAPTER a) { HOST_CHECK(a == &Adapter && Calls > 0); --Calls; }
VOID NTAPI DxgkEnterSchedulerClass(PDXGKRNL_ADAPTER a) { HOST_CHECK(a == &Adapter); }
VOID NTAPI DxgkLeaveSchedulerClass(PDXGKRNL_ADAPTER a) { HOST_CHECK(a == &Adapter); }
ULONG DxgkVidMmPagingBufferPrivateDataSize(PDXGKRNL_ADAPTER a) { return PrivateBytes; }
VOID DxgkVidMmNoteApertureOp(PDXGKRNL_ADAPTER a, BOOLEAN Map, ULONG SegmentId, ULONGLONG OffsetInPages, ULONGLONG Pages, HANDLE hAllocation, PVOID Allocation) { }

VOID
NTAPI
DxgkRetireCompletedDmaBuffers(PDXGKRNL_ADAPTER a)
{
    ++Waits;
    LastWait = PacketCount;
    Adapter.LastCompletedSubmissionFenceId = PacketCount;
    Adapter.NodeLastCompletedFenceId[DxgkpPagingNode(&Adapter, 0)] = PacketCount;
}

NTSTATUS
DxgkSyncObjectGpuRetireSignal(D3DKMT_HANDLE SyncObject, ULONG64 Value)
{
    HOST_CHECK(SyncObject == SYNC_OBJECT && Value == SYNC_VALUE);
    HOST_CHECK_MSG(PacketCount == 0 || LastWait == PacketCount, "the fence is signaled before packet %u ran", (unsigned)PacketCount);
    ++CpuSignals;
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkSyncObjectReferenceTrackedSignal(D3DKMT_HANDLE SyncObject, PDXGKRNL_DEVICE Device, PVOID *Reference)
{
    HOST_CHECK(SyncObject == SYNC_OBJECT);
    ++SignalReferences;
    *Reference = &SignalOwner;
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkSyncObjectQueryTrackedSignalAddress(PVOID Reference, PDXGKRNL_DEVICE Device, D3DGPU_VIRTUAL_ADDRESS *GpuVa)
{
    *GpuVa = SYNC_ADDRESS;
    return STATUS_SUCCESS;
}

VOID DxgkSyncObjectPublishTrackedSignal(PVOID Reference, UINT64 FenceValue) { (VOID)DxgkSyncObjectGpuRetireSignal(SYNC_OBJECT, FenceValue); }
VOID NTAPI DxgkSyncObjectReleaseTrackedSignal(PVOID Reference, BOOLEAN Completed, UINT64 FenceValue) { HOST_CHECK(SignalReferences == 1 && !Completed); --SignalReferences; }

NTSTATUS
DxgkAcquirePagingDmaBuffer(PDXGKRNL_ADAPTER a, PDXGKRNL_DMA_BUFFER *Out)
{
    ULONG Index;

    for (Index = 0; Index < POOL_BUFFERS && Held[Index]; ++Index) ;
    HOST_CHECK(Index < POOL_BUFFERS);
    Held[Index] = TRUE;
    if (++HeldCount > MostHeld)
        MostHeld = HeldCount;
    RtlZeroMemory(&Pool[Index], sizeof(Pool[Index]));
    RtlZeroMemory(Commands[Index], sizeof(Commands[Index]));
    Pool[Index].VirtualAddress = Commands[Index];
    Pool[Index].Capacity = sizeof(Commands[Index]);
    Pool[Index].GpuVirtualAddress = 0x4010000 + Index * 0x100000;
    Pool[Index].PrivateData = PrivateBytes != 0 ? Records[Index] : NULL;
    Pool[Index].PrivateDataSize = PrivateBytes;
    *Out = &Pool[Index];
    return STATUS_SUCCESS;
}

VOID
NTAPI
DxgkFreeDmaBuffer(PDXGKRNL_DMA_BUFFER Buffer)
{
    SIZE_T Index = Buffer - Pool;

    HOST_CHECK(Index < POOL_BUFFERS && Held[Index]);
    Held[Index] = FALSE;
    --HeldCount;
}

/* The card runs a packet as soon as it is queued and gives its buffer back. */
NTSTATUS
VidSchSubmitCommandTracked(PDXGKRNL_ADAPTER a, ULONG Node, ULONG Engine, PDXGKRNL_DMA_BUFFER Buffer, const VOID *PrivateData, ULONG PrivateDataSize,
                           const DXGK_ALLOCATIONLIST *AllocationList, ULONG AllocationCount, const D3DDDI_PATCHLOCATIONLIST *Patches, ULONG PatchCount,
                           HANDLE MiniportDevice, HANDLE MiniportContext, LONG Priority, const DXGKRNL_TRACK_DMA_ARGS *Track, ULONG Flags, ULONG Source,
                           PULONG FenceId)
{
    ULONG Offset;

    HOST_CHECK(Flags == VIDSCH_SUBMITFLAG_PAGING && PrivateData == Buffer->PrivateData && PrivateDataSize == Buffer->PrivateDataSize);
    HOST_CHECK(Buffer->SubmissionStartOffset == 0 && Buffer->SubmissionEndOffset != 0 && Buffer->SubmissionEndOffset <= Buffer->Capacity);
    if (PacketCount + 1 == RefusedPacket)
        return STATUS_INSUFFICIENT_RESOURCES;
    HOST_CHECK(PacketCount < MAX_PACKETS);
    for (Offset = 0; Offset < Buffer->SubmissionEndOffset; Offset += COMMAND_BYTES)
    {
        ULONG Command = *(PULONG)((PUCHAR)Buffer->VirtualAddress + Offset);

        if (Command < SIGNAL_COMMAND)
        {
            HOST_CHECK_MSG(SignalCommands == 0, "the fence is written before command %u", (unsigned)Command);
            Ran[RanCount++] = Command;
            continue;
        }
        HOST_CHECK_MSG(Command == SIGNAL_COMMAND + SignalCommands, "signal command %x runs after %u", (unsigned)Command, (unsigned)SignalCommands);
        ++SignalCommands;
    }
    Packets[PacketCount].Commands = Buffer->SubmissionEndOffset / COMMAND_BYTES;
    Packets[PacketCount].PrivateBytes = Buffer->PrivateDataUsed;
    Packets[PacketCount].Signals = Track->hSignalSyncObject != 0;
    Packets[PacketCount].GpuSignal = Track->SignalWrittenByGpu;
    Packets[PacketCount].References = Track->LifetimeAllocationReferenceCount;
    HOST_CHECK(Track->hSignalSyncObject == 0 || (Track->hSignalSyncObject == SYNC_OBJECT && Track->SignalFenceValue == SYNC_VALUE));
    DxgkFreeDmaBuffer(Buffer);
    *FenceId = ++PacketCount;
    return STATUS_SUCCESS;
}

/* Each pass writes one command and one private record, and needs room for both. */
static NTSTATUS
APIENTRY
BuildPagingBuffer(HANDLE Context, DXGKARG_BUILDPAGINGBUFFER *Args)
{
    ULONG Operation;

    HOST_CHECK(Context == &Miniport);
    if (Args->Operation == DXGK_OPERATION_UNMAP_APERTURE_SEGMENT)
    {
        HOST_CHECK(Args->pDmaBuffer == NULL);
        HOST_CHECK_MSG(LastWait == PacketCount, "a page is unmapped before packet %u ran", (unsigned)PacketCount);
        ++Unmapped;
        return STATUS_SUCCESS;
    }
    if (Args->Operation == DXGK_OPERATION_SIGNAL_MONITORED_FENCE)
    {
        HOST_CHECK(Args->SignalMonitoredFence.MonitoredFenceGpuVa == SYNC_ADDRESS && Args->SignalMonitoredFence.MonitoredFenceValue == SYNC_VALUE);
        Operation = SIGNAL_COMMAND / Passes;
    }
    else if (Args->Operation == DXGK_OPERATION_MAP_APERTURE_SEGMENT)
        Operation = (ULONG)Args->MapApertureSegment.OffsetInPages;
    else
    {
        HOST_CHECK(Args->Operation == DXGK_OPERATION_FLUSH_TLB);
        Operation = (ULONG)(Args->FlushTlb.StartVirtualAddress / PAGE_SIZE);
    }
    if (Operation == RefusedOperation)
        return STATUS_INVALID_PARAMETER;
    if (Operation >= SilentFrom && Operation < SIGNAL_COMMAND / Passes)
        return STATUS_SUCCESS;
    for (; Args->MultipassOffset < Passes; ++Args->MultipassOffset)
    {
        if (Args->DmaSize < COMMAND_BYTES || (PrivateBytes != 0 && Args->DmaBufferPrivateDataSize < RECORD_BYTES))
        {
            if (RefusalsWriteRecords && Args->DmaBufferPrivateDataSize >= RECORD_BYTES)
            {
                Args->pDmaBufferPrivateData = (PUCHAR)Args->pDmaBufferPrivateData + RECORD_BYTES;
                Args->DmaBufferPrivateDataSize -= RECORD_BYTES;
            }
            return STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
        }
        *(PULONG)Args->pDmaBuffer = Operation * Passes + Args->MultipassOffset;
        Args->pDmaBuffer = (PUCHAR)Args->pDmaBuffer + COMMAND_BYTES;
        Args->DmaSize -= COMMAND_BYTES;
        if (PrivateBytes != 0)
        {
            Args->pDmaBufferPrivateData = (PUCHAR)Args->pDmaBufferPrivateData + RECORD_BYTES;
            Args->DmaBufferPrivateDataSize -= RECORD_BYTES;
        }
    }
    Mapped += Args->Operation == DXGK_OPERATION_MAP_APERTURE_SEGMENT;
    return STATUS_SUCCESS;
}

static VOID
Reset(ULONG PrivateRecords)
{
    HOST_CHECK(HeldCount == 0 && Calls == 0);
    RtlZeroMemory(Packets, sizeof(Packets));
    PrivateBytes = PrivateRecords * RECORD_BYTES;
    Passes = 1;
    RefusalsWriteRecords = FALSE;
    SilentFrom = RefusedOperation = MAXULONG;
    PacketCount = RefusedPacket = CpuSignals = Waits = LastWait = RanCount = MostHeld = Mapped = Unmapped = SignalCommands = 0;
    Adapter.LastCompletedSubmissionFenceId = 0;
    Adapter.NodeLastCompletedFenceId[DxgkpPagingNode(&Adapter, 0)] = 0;
}

static NTSTATUS
Run(DXGKRNL_PAGING_OP_TYPE Type, ULONG Count, D3DKMT_HANDLE SyncObject, PDXGKRNL_DEVICE SignalDevice, PULONG FenceId, PBOOLEAN Queued)
{
    static PDXGKVMM_ALLOCATION References[2];
    static MDL Mdl;
    DXGKRNL_PAGING_OP Operations[MAX_OPERATIONS];
    ULONG Index;

    RtlZeroMemory(Operations, sizeof(Operations));
    for (Index = 0; Index < Count; ++Index)
    {
        Operations[Index].Type = Type;
        Operations[Index].StartVirtualAddress = (ULONGLONG)Index * PAGE_SIZE;
        Operations[Index].EndVirtualAddress = Operations[Index].StartVirtualAddress + PAGE_SIZE;
        Operations[Index].OffsetInPages = Index;
        Operations[Index].NumberOfPages = 1;
        Operations[Index].DestinationSegmentId = 1;
        Operations[Index].SourceMdl = &Mdl;
    }
    *FenceId = MAXULONG;
    *Queued = 2;
    return DxgkPagingExecuteBatch(&Adapter, NULL, Operations, Count, References, RTL_NUMBER_OF(References), SyncObject, SyncObject != 0 ? SYNC_VALUE : 0,
                                  SignalDevice, FenceId, Queued);
}

/* Everything ran once and in order, each packet keeps its allocations, and only the last one carries the fence. */
static VOID
CheckPackets(PCSTR Case, ULONG Expected, ULONG Commands, ULONG Signals)
{
    ULONG Index, Signaled = 0;

    HOST_CHECK_MSG(PacketCount == Expected, "%s: %u packets, not %u", Case, (unsigned)PacketCount, (unsigned)Expected);
    HOST_CHECK_MSG(RanCount == Commands, "%s: %u commands ran, not %u", Case, (unsigned)RanCount, (unsigned)Commands);
    for (Index = 0; Index < RanCount; ++Index)
        HOST_CHECK_MSG(Ran[Index] == Index, "%s: command %u ran in place %u", Case, (unsigned)Ran[Index], (unsigned)Index);
    for (Index = 0; Index < PacketCount; ++Index)
    {
        HOST_CHECK(Packets[Index].References == 2);
        HOST_CHECK_MSG(Packets[Index].PrivateBytes == (PrivateBytes != 0 ? Packets[Index].Commands * RECORD_BYTES : 0),
                       "%s: packet %u of %u has %u commands and %u bytes of private data", Case, (unsigned)Index, (unsigned)PacketCount,
                       (unsigned)Packets[Index].Commands, (unsigned)Packets[Index].PrivateBytes);
        HOST_CHECK_MSG(!Packets[Index].Signals || Index + 1 == PacketCount, "%s: packet %u of %u signals", Case, (unsigned)Index, (unsigned)PacketCount);
        Signaled += Packets[Index].Signals;
    }
    HOST_CHECK_MSG(Signaled == Signals, "%s: %u packets signal", Case, (unsigned)Signaled);
    HOST_CHECK(HeldCount == 0 && Calls == 0 && MostHeld == 1);
}

int
main(void)
{
    NTSTATUS Status;
    ULONG FenceId, Count;
    BOOLEAN Queued;

    Miniport.InitData.s.DxgkDdiBuildPagingBuffer = BuildPagingBuffer;
    Adapter.MiniportContext = &Miniport;
    Adapter.MiniportDeviceContext = &Miniport;
    Miniport.InitData.s.Version = DXGKDDI_INTERFACE_VERSION;
    Adapter.PagingVirtualReady = 1;
    Adapter.GpuMmuCapsValid = TRUE;
    Adapter.GpuMmuCaps.PageTableUpdateMode = DXGK_PAGETABLEUPDATE_GPU_VIRTUAL;
    PagingContext.hMiniportContext = &PagingContext;
    Adapter.PagingSystemContext = &PagingContext;
    Segment.SegmentId = 1;
    Segment.PagingBufferSize = 256 * 1024;
    Adapter.Segments = &Segment;
    Adapter.SegmentCount = 1;
    KeInitializeEvent(&Adapter.FenceProgressEvent, NotificationEvent, FALSE);

    /* The private data fills up first: 16 records for up to 64 operations, as on a Radeon R7 200 */
    for (Count = 1; Count <= MAX_OPERATIONS; ++Count)
    {
        Reset(16);
        Status = Run(DxgkPagingOpFlushTlb, Count, 0, NULL, &FenceId, &Queued);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%u operations with 16 private records fail with 0x%08x", (unsigned)Count, (unsigned)Status);
        if (!NT_SUCCESS(Status))
            continue;
        CheckPackets("private data", (Count + 15) / 16, Count, 0);
        HOST_CHECK(FenceId == PacketCount && Queued == TRUE);
    }

    /* The commands fill up first */
    Reset(0);
    Status = Run(DxgkPagingOpFlushTlb, MAX_OPERATIONS, SYNC_OBJECT, NULL, &FenceId, &Queued);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "a full command buffer fails with 0x%08x", (unsigned)Status);
    if (NT_SUCCESS(Status))
        CheckPackets("commands", MAX_OPERATIONS / BUFFER_COMMANDS, MAX_OPERATIONS, 1);

    /* The refused operation wrote a private record before it found no room for its command */
    Reset(MAX_OPERATIONS);
    RefusalsWriteRecords = TRUE;
    Status = Run(DxgkPagingOpFlushTlb, MAX_OPERATIONS, SYNC_OBJECT, NULL, &FenceId, &Queued);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "a full command buffer with private data fails with 0x%08x", (unsigned)Status);
    if (NT_SUCCESS(Status))
        CheckPackets("refused record", MAX_OPERATIONS / BUFFER_COMMANDS, MAX_OPERATIONS, 1);

    /* One operation needs several buffers, and one that started in a full buffer goes on where it stopped */
    Reset(5);
    Passes = 12;
    Status = Run(DxgkPagingOpFlushTlb, 3, SYNC_OBJECT, NULL, &FenceId, &Queued);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "an operation of several buffers fails with 0x%08x", (unsigned)Status);
    if (NT_SUCCESS(Status))
        CheckPackets("passes", 8, 36, 1);

    /* The last operations write nothing: no packet carries the fence */
    Reset(4);
    SilentFrom = 4;
    Status = Run(DxgkPagingOpFlushTlb, 6, SYNC_OBJECT, NULL, &FenceId, &Queued);
    HOST_CHECK(Status == STATUS_SUCCESS);
    CheckPackets("silent end, one packet", 1, 4, 1);
    Reset(4);
    SilentFrom = 0;
    Status = Run(DxgkPagingOpFlushTlb, 6, SYNC_OBJECT, &SignalOwner, &FenceId, &Queued);
    HOST_CHECK(Status == STATUS_SUCCESS && PacketCount == 0 && FenceId == 0 && !Queued && CpuSignals == 0);

    /* No buffer can hold the operation: it fails at once and nothing was queued */
    Reset(0);
    PrivateBytes = RECORD_BYTES - 1;
    Status = Run(DxgkPagingOpFlushTlb, 1, 0, NULL, &FenceId, &Queued);
    HOST_CHECK(Status == STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER && PacketCount == 0 && FenceId == 0 && !Queued && HeldCount == 0);

    /* A later part fails: the caller learns which packet still runs */
    Reset(4);
    RefusedOperation = 9;
    Status = Run(DxgkPagingOpFlushTlb, 12, SYNC_OBJECT, NULL, &FenceId, &Queued);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "the refused operation gives 0x%08x", (unsigned)Status);
    if (Status == STATUS_INVALID_PARAMETER)
    {
        CheckPackets("refused operation", 2, 8, 0);
        HOST_CHECK_MSG(FenceId == 2 && !Queued, "the running packet is reported as fence %u", (unsigned)FenceId);
    }
    Reset(4);
    RefusedPacket = 3;
    Status = Run(DxgkPagingOpFlushTlb, 12, SYNC_OBJECT, NULL, &FenceId, &Queued);
    HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES, "the refused packet gives 0x%08x", (unsigned)Status);
    if (Status == STATUS_INSUFFICIENT_RESOURCES)
    {
        CheckPackets("refused packet", 2, 8, 0);
        HOST_CHECK(FenceId == 2 && !Queued);
    }

    /* Aperture pages of the parts that ran are unmapped again once those ran */
    Reset(4);
    Status = Run(DxgkPagingOpMapAperture, 12, 0, NULL, &FenceId, &Queued);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "12 maps fail with 0x%08x", (unsigned)Status);
    HOST_CHECK(Mapped - Unmapped == (NT_SUCCESS(Status) ? 12 : 0));
    Reset(4);
    RefusedOperation = 9;
    Status = Run(DxgkPagingOpMapAperture, 12, 0, NULL, &FenceId, &Queued);
    HOST_CHECK_MSG(Status == STATUS_INVALID_PARAMETER, "the refused map gives 0x%08x", (unsigned)Status);
    HOST_CHECK_MSG(Mapped == Unmapped, "%u pages stay mapped", (unsigned)(Mapped - Unmapped));
    HOST_CHECK(HeldCount == 0 && Calls == 0);

    /* The write of a monitored fence follows all operations, in a new buffer when the last one is full */
    Adapter.GpuMmuCaps.PageTableUpdateMode = DXGK_PAGETABLEUPDATE_CPU_VIRTUAL;
    for (Count = 1; Count <= 9; ++Count)
    {
        Reset(4);
        Status = Run(DxgkPagingOpFlushTlb, Count, SYNC_OBJECT, NULL, &FenceId, &Queued);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%u operations and a fence write fail with 0x%08x", (unsigned)Count, (unsigned)Status);
        HOST_CHECK(SignalReferences == 0);
        if (!NT_SUCCESS(Status))
            continue;
        CheckPackets("fence write", (Count + 4) / 4, Count, 1);
        HOST_CHECK(SignalCommands == 1 && Packets[PacketCount - 1].GpuSignal);
    }
    /* A fence write of two commands is not split between two packets */
    Reset(4);
    Passes = 2;
    Status = Run(DxgkPagingOpFlushTlb, 1, SYNC_OBJECT, NULL, &FenceId, &Queued);
    HOST_CHECK(Status == STATUS_SUCCESS);
    CheckPackets("double fence write", 1, 2, 1);
    HOST_CHECK(SignalCommands == 2);
    Reset(3);
    Passes = 2;
    Status = Run(DxgkPagingOpFlushTlb, 1, SYNC_OBJECT, NULL, &FenceId, &Queued);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "a fence write in the next buffer fails with 0x%08x", (unsigned)Status);
    if (NT_SUCCESS(Status))
    {
        CheckPackets("double fence write in the next buffer", 2, 2, 1);
        HOST_CHECK(SignalCommands == 2 && Packets[0].Commands == 2 && Packets[1].Commands == 2);
    }
    return HOST_CHECK_DONE();
}
