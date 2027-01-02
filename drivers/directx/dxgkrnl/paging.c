/*
 * PROJECT:     LiberNT WDDM DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     VidMm paging-operation state machine
 * COPYRIGHT:   Copyright 2026 LiberNT WDDM Team
 *
 * One owned state machine for every WDDM paging packet kind: transfer, fill,
 * discard, map/unmap aperture, page-table update, TLB flush, and residency
 * notification.  Each public operation runs the documented multipass
 * DxgkDdiBuildPagingBuffer protocol, submits every produced pass as a tracked
 * paging packet, and reaches exactly one terminal edge — the caller's paging
 * fence is signaled once, either by the final packet's retirement or, when the
 * miniport produced no hardware work at all, synchronously.
 *
 * Placement is not published by the build: an allocation whose content is in
 * flight keeps its committed placement until the packet that moves it retires
 * (DxgkPagingSyncPlacement).  Scheduler admission consumes the same fence, so
 * no render packet can execute against a placement its paging work has not
 * finished establishing.
 */

#include "dxgkrnl_private.h"
#include "paging_core.h"
#include "gpuva_core.h"
#include "vidmm.h"
#include "vidsch.h"

#define DXGKP_PAGING_MAX_PASSES         256
#define DXGKP_PAGING_MIN_BUFFER_BYTES   PAGE_SIZE
#define DXGKP_PAGING_MAX_BUFFER_BYTES   (1024 * 1024)
#define DXGKP_PAGING_SYNC_TIMEOUT_MS    2000
#define DXGKP_PAGING_APERTURE_BUFFERS   16

static ULONG
DxgkpPagingBufferBytes(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKRNL_SEGMENT Segments;
    ULONG Bytes = DXGKP_PAGING_MIN_BUFFER_BYTES;

    Segments = (PDXGKRNL_SEGMENT)Adapter->Segments;
    if (Segments != NULL && Adapter->SegmentCount != 0 && Segments[0].PagingBufferSize != 0)
        Bytes = Segments[0].PagingBufferSize;
    if (Bytes < DXGKP_PAGING_MIN_BUFFER_BYTES)
        Bytes = DXGKP_PAGING_MIN_BUFFER_BYTES;
    if (Bytes > DXGKP_PAGING_MAX_BUFFER_BYTES)
        Bytes = DXGKP_PAGING_MAX_BUFFER_BYTES;
    return Bytes;
}

static VOID
DxgkpPagingPreparePrivateData(
    _In_ PDXGKRNL_DMA_BUFFER DmaBuffer,
    _Inout_ DXGKARG_BUILDPAGINGBUFFER *BuildArgs)
{
    ASSERT(DmaBuffer->PrivateDataUsed <= DmaBuffer->PrivateDataSize);

    if (DmaBuffer->PrivateDataSize == 0)
    {
        BuildArgs->pDmaBufferPrivateData = NULL;
        BuildArgs->DmaBufferPrivateDataSize = 0;
        return;
    }

    BuildArgs->pDmaBufferPrivateData =
        (PUCHAR)DmaBuffer->PrivateData + DmaBuffer->PrivateDataUsed;
    BuildArgs->DmaBufferPrivateDataSize =
        DmaBuffer->PrivateDataSize - DmaBuffer->PrivateDataUsed;
}

static NTSTATUS
DxgkpPagingFinishPrivateData(
    _Inout_ PDXGKRNL_DMA_BUFFER DmaBuffer,
    _In_ const DXGKARG_BUILDPAGINGBUFFER *BuildArgs)
{
    PUCHAR Base;
    PUCHAR Cursor;
    ULONG UsedByPointer;
    ULONG UsedBySize;
    ULONG Remaining;

    if (DmaBuffer->PrivateDataSize == 0)
    {
        return (BuildArgs->pDmaBufferPrivateData == NULL &&
                BuildArgs->DmaBufferPrivateDataSize == 0)
                   ? STATUS_SUCCESS
                   : STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
    }
    if (DmaBuffer->PrivateData == NULL ||
        DmaBuffer->PrivateDataUsed > DmaBuffer->PrivateDataSize)
    {
        return STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
    }

    Base = DmaBuffer->PrivateData;
    Cursor = BuildArgs->pDmaBufferPrivateData;
    Remaining = DmaBuffer->PrivateDataSize - DmaBuffer->PrivateDataUsed;
    if (Cursor < Base + DmaBuffer->PrivateDataUsed ||
        Cursor > Base + DmaBuffer->PrivateDataSize ||
        BuildArgs->DmaBufferPrivateDataSize > Remaining)
    {
        return STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
    }

    UsedByPointer = (ULONG)(Cursor - Base);
    UsedBySize = DmaBuffer->PrivateDataSize -
                 BuildArgs->DmaBufferPrivateDataSize;
    DmaBuffer->PrivateDataUsed = max(UsedByPointer, UsedBySize);
    return STATUS_SUCCESS;
}

static VOID
DxgkpPagingPrepareBuildBuffer(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_DMA_BUFFER DmaBuffer,
    _In_ PUCHAR Cursor,
    _Inout_ DXGKARG_BUILDPAGINGBUFFER *BuildArgs)
{
    ULONG WriteOffset;

    ASSERT(Adapter->PagingSystemContext != NULL);
    ASSERT(Adapter->PagingSystemContext->hMiniportContext != NULL);
    ASSERT(Cursor >= (PUCHAR)DmaBuffer->VirtualAddress);
    ASSERT(Cursor <= (PUCHAR)DmaBuffer->VirtualAddress + DmaBuffer->Capacity);

    WriteOffset = (ULONG)(Cursor - (PUCHAR)DmaBuffer->VirtualAddress);
    BuildArgs->pDmaBuffer = Cursor;
    BuildArgs->DmaSize = DmaBuffer->Capacity - WriteOffset;
    BuildArgs->hSystemContext =
        Adapter->PagingSystemContext->hMiniportContext;
#if (LIBERNT_WDDM_TARGET_LEVEL >= 2000)
    BuildArgs->DmaBufferGpuVirtualAddress = DmaBuffer->GpuVirtualAddress;
    BuildArgs->DmaBufferWriteOffset = WriteOffset;
#endif
    DxgkpPagingPreparePrivateData(DmaBuffer, BuildArgs);
}

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2200)
static BOOLEAN
DxgkpPagingMonitoredFenceSignalSupported(
    _In_opt_ PDXGKRNL_ADAPTER Adapter)
{
    return Adapter != NULL &&
           Adapter->MiniportContext != NULL &&
           !Adapter->MiniportContext->UseDodLayout &&
           (!Adapter->GpuMmuCapsValid ||
            Adapter->GpuMmuCaps.PageTableUpdateMode == DXGK_PAGETABLEUPDATE_CPU_VIRTUAL) &&
           DxgkPagingCoreShouldAppendMonitoredSignal(
               LIBERNT_WDDM_TARGET_LEVEL,
               DxgkCapsCoreInterfaceVersionToLevel(
                   Adapter->MiniportContext->InitData.s.Version),
               TRUE,
               TRUE);
}
#endif

/*
 * Idle: the allocation was made idle for this one build call after the
 * miniport refused it with STATUS_GRAPHICS_ALLOCATION_BUSY.
 */
static VOID
DxgkpPagingFillBuildArgs(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ CONST DXGKRNL_PAGING_OP *Op,
    _In_ BOOLEAN Idle,
    _Inout_ DXGKARG_BUILDPAGINGBUFFER *BuildArgs)
{
    switch (Op->Type)
    {
        case DxgkPagingOpTransfer:
            BuildArgs->Operation = DXGK_OPERATION_TRANSFER;
            /* Sub-transfer boundaries, not DMA-buffer passes: a sub-transfer
             * that takes several buffers carries the same flags in each
             * call, and a whole-allocation transfer carries both. */
            BuildArgs->Transfer.Flags.TransferStart = Op->ContinuesTransfer ? 0 : 1;
            BuildArgs->Transfer.Flags.TransferEnd = Op->TransferContinues ? 0 : 1;
            BuildArgs->Transfer.Flags.AllocationIsIdle = (Idle || Op->AllocationIsIdle) ? 1 : 0;
            BuildArgs->Transfer.Flags.Swizzle = Op->Swizzle ? 1 : 0;
            BuildArgs->Transfer.Flags.Unswizzle = Op->Unswizzle ? 1 : 0;
            BuildArgs->Transfer.hAllocation = Op->hMiniportAllocation;
            BuildArgs->Transfer.TransferOffset = Op->TransferOffset;
            BuildArgs->Transfer.TransferSize = Op->TransferSize;
            BuildArgs->Transfer.Source.SegmentId = Op->SourceSegmentId;
            if (Op->SourceSegmentId == 0)
                BuildArgs->Transfer.Source.pMdl = Op->SourceMdl;
            else
                BuildArgs->Transfer.Source.SegmentAddress = Op->SourceSegmentAddress;
            BuildArgs->Transfer.Destination.SegmentId = Op->DestinationSegmentId;
            if (Op->DestinationSegmentId == 0)
                BuildArgs->Transfer.Destination.pMdl = Op->DestinationMdl;
            else
                BuildArgs->Transfer.Destination.SegmentAddress = Op->DestinationSegmentAddress;
            BuildArgs->Transfer.MdlOffset = Op->MdlOffset;
            break;

        case DxgkPagingOpFill:
            BuildArgs->Operation = DXGK_OPERATION_FILL;
            BuildArgs->Fill.hAllocation = Op->hMiniportAllocation;
            BuildArgs->Fill.FillSize = Op->FillSize;
            BuildArgs->Fill.FillPattern = Op->FillPattern;
            BuildArgs->Fill.Destination.SegmentId = Op->DestinationSegmentId;
            BuildArgs->Fill.Destination.SegmentAddress = Op->DestinationSegmentAddress;
            break;

        case DxgkPagingOpDiscardContent:
            BuildArgs->Operation = DXGK_OPERATION_DISCARD_CONTENT;
            BuildArgs->DiscardContent.hAllocation = Op->hMiniportAllocation;
            BuildArgs->DiscardContent.Flags.AllocationIsIdle = (Idle || Op->AllocationIsIdle) ? 1 : 0;
            BuildArgs->DiscardContent.SegmentId = Op->DestinationSegmentId;
            BuildArgs->DiscardContent.SegmentAddress.QuadPart = Op->DestinationSegmentAddress.QuadPart;
            break;

        case DxgkPagingOpMapAperture:
            BuildArgs->Operation = DXGK_OPERATION_MAP_APERTURE_SEGMENT;
            BuildArgs->MapApertureSegment.hDevice = Op->hMiniportDevice;
            BuildArgs->MapApertureSegment.hAllocation = Op->hMiniportAllocation;
            BuildArgs->MapApertureSegment.SegmentId = Op->DestinationSegmentId;
            BuildArgs->MapApertureSegment.OffsetInPages = Op->OffsetInPages;
            BuildArgs->MapApertureSegment.NumberOfPages = Op->NumberOfPages;
            BuildArgs->MapApertureSegment.pMdl = Op->SourceMdl;
            BuildArgs->MapApertureSegment.MdlOffset = Op->MdlOffset;
            DxgkVidMmNoteApertureOp(Adapter, TRUE, Op->DestinationSegmentId, Op->OffsetInPages, Op->NumberOfPages, Op->hMiniportAllocation, NULL);
            break;

        case DxgkPagingOpUnmapAperture:
            BuildArgs->Operation = DXGK_OPERATION_UNMAP_APERTURE_SEGMENT;
            BuildArgs->UnmapApertureSegment.hDevice = Op->hMiniportDevice;
            BuildArgs->UnmapApertureSegment.hAllocation = Op->hMiniportAllocation;
            BuildArgs->UnmapApertureSegment.SegmentId = Op->DestinationSegmentId;
            BuildArgs->UnmapApertureSegment.OffsetInPages = Op->OffsetInPages;
            BuildArgs->UnmapApertureSegment.NumberOfPages = Op->NumberOfPages;
            BuildArgs->UnmapApertureSegment.DummyPage = Op->DummyPage;
            DxgkVidMmNoteApertureOp(Adapter, FALSE, Op->DestinationSegmentId, Op->OffsetInPages, Op->NumberOfPages, Op->hMiniportAllocation, NULL);
            break;

#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_0)
        case DxgkPagingOpUpdatePageTable:
            BuildArgs->Operation = DXGK_OPERATION_UPDATE_PAGE_TABLE;
            BuildArgs->UpdatePageTable.PageTableLevel = Op->PageTableLevel;
            BuildArgs->UpdatePageTable.hAllocation = Op->hMiniportAllocation;
            BuildArgs->UpdatePageTable.PageTableAddress = Op->PageTableAddress;
            BuildArgs->UpdatePageTable.pPageTableEntries = Op->PageTableEntries;
            BuildArgs->UpdatePageTable.pPageTableEntries64KB = Op->PageTableEntries64KB;
            BuildArgs->UpdatePageTable.StartIndex = Op->StartIndex;
            BuildArgs->UpdatePageTable.NumPageTableEntries = Op->NumPageTableEntries;
            BuildArgs->UpdatePageTable.Flags.Repeat = Op->Repeat ? 1 : 0;
            BuildArgs->UpdatePageTable.Flags.InitialUpdate = Op->InitialUpdate ? 1 : 0;
            BuildArgs->UpdatePageTable.Flags.Use64KBPages = Op->Use64KBPages ? 1 : 0;
            BuildArgs->UpdatePageTable.AllocationOffsetInBytes = Op->AllocationOffsetInBytes;
            BuildArgs->UpdatePageTable.hProcess = Op->hMiniportProcess;
            BuildArgs->UpdatePageTable.UpdateMode = Op->UpdateMode;
            BuildArgs->UpdatePageTable.FirstPteVirtualAddress = Op->StartVirtualAddress;
            BuildArgs->UpdatePageTable.DriverProtection = Op->DriverProtection;
            break;

        case DxgkPagingOpTransferVirtual:
            BuildArgs->Operation = DXGK_OPERATION_VIRTUAL_TRANSFER;
            BuildArgs->TransferVirtual.hAllocation = Op->hMiniportAllocation;
            BuildArgs->TransferVirtual.AllocationOffsetInBytes = Op->AllocationOffsetInBytes;
            BuildArgs->TransferVirtual.TransferSizeInBytes = Op->TransferSize;
            BuildArgs->TransferVirtual.SourceVirtualAddress = Op->SourceVirtualAddress;
            BuildArgs->TransferVirtual.DestinationVirtualAddress = Op->DestinationGpuVirtualAddress;
            BuildArgs->TransferVirtual.SourcePageTable = Op->SourcePageTableVa;
            BuildArgs->TransferVirtual.DestinationPageTable = Op->DestinationPageTableVa;
            BuildArgs->TransferVirtual.TransferDirection = (DXGK_MEMORY_TRANSFER_DIRECTION)Op->TransferDirection;
            BuildArgs->TransferVirtual.Flags.Src64KBPages = Op->Source64KBPages ? 1 : 0;
            BuildArgs->TransferVirtual.Flags.Dst64KBPages = Op->Destination64KBPages ? 1 : 0;
            break;

        case DxgkPagingOpFillVirtual:
            BuildArgs->Operation = DXGK_OPERATION_VIRTUAL_FILL;
            BuildArgs->FillVirtual.hAllocation = Op->hMiniportAllocation;
            BuildArgs->FillVirtual.AllocationOffsetInBytes = Op->AllocationOffsetInBytes;
            BuildArgs->FillVirtual.FillSizeInBytes = Op->FillSize;
            BuildArgs->FillVirtual.FillPattern = Op->FillPattern;
            BuildArgs->FillVirtual.DestinationVirtualAddress = Op->DestinationGpuVirtualAddress;
            break;

        case DxgkPagingOpFlushTlb:
            BuildArgs->Operation = DXGK_OPERATION_FLUSH_TLB;
            BuildArgs->FlushTlb.RootPageTableAddress = Op->RootPageTableAddress;
            BuildArgs->FlushTlb.hProcess = Op->hMiniportProcess;
            BuildArgs->FlushTlb.StartVirtualAddress = Op->StartVirtualAddress;
            BuildArgs->FlushTlb.EndVirtualAddress = Op->EndVirtualAddress;
            break;

        case DxgkPagingOpNotifyResidency:
            BuildArgs->Operation = DXGK_OPERATION_NOTIFY_RESIDENCY;
            BuildArgs->NotifyResidency.hAllocation = Op->hMiniportAllocation;
            BuildArgs->NotifyResidency.PhysicalAddress = Op->NotifyPhysicalAddress;
            BuildArgs->NotifyResidency.Resident = Op->NotifyResident ? 1 : 0;
            break;

        case DxgkPagingOpUpdateContextAllocation:
            BuildArgs->Operation = DXGK_OPERATION_UPDATE_CONTEXT_ALLOCATION;
            BuildArgs->UpdateContextAllocation.ContextAllocation = Op->ContextGpuVirtualAddress;
            BuildArgs->UpdateContextAllocation.ContextAllocationSize = Op->ContextAllocationSize;
            BuildArgs->UpdateContextAllocation.pDriverPrivateData = Op->PrivateDriverData;
            BuildArgs->UpdateContextAllocation.DriverPrivateDataSize = Op->PrivateDriverDataSize;
            break;
#endif

#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WIN8)
        case DxgkPagingOpInitContextResource:
            BuildArgs->Operation = DXGK_OPERATION_INIT_CONTEXT_RESOURCE;
            BuildArgs->InitContextResource.hAllocation = Op->hContextAllocation;
            BuildArgs->InitContextResource.Destination.SegmentId = Op->DestinationSegmentId;
            if (Op->DestinationSegmentId == 0)
                BuildArgs->InitContextResource.Destination.pMdl = Op->DestinationMdl;
            else
                BuildArgs->InitContextResource.Destination.SegmentAddress = Op->DestinationSegmentAddress;
            BuildArgs->InitContextResource.Destination.VirtualAddress = Op->DestinationVirtualAddress;
#if (DXGKDDI_INTERFACE_VERSION >= DXGKDDI_INTERFACE_VERSION_WDDM2_0)
            BuildArgs->InitContextResource.Destination.GpuVirtualAddress =
                Op->DestinationGpuVirtualAddress;
#endif
            break;
#endif

        default:
            break;
    }
}

/* Operations whose build the miniport may refuse until the allocation is
 * idle, and which take the AllocationIsIdle retry. */
static BOOLEAN
DxgkpPagingOpRetriesWhenIdle(
    _In_ CONST DXGKRNL_PAGING_OP *Op)
{
    return Op->Allocation != NULL &&
           (Op->Type == DxgkPagingOpTransfer || Op->Type == DxgkPagingOpDiscardContent);
}

/*
 * DxgkpPagingWaitAllocationIdle
 *
 * The miniport refused to build an operation while the GPU may still use
 * the allocation (STATUS_GRAPHICS_ALLOCATION_BUSY).  Every paging caller
 * holds the allocation's residency transaction, which keeps new submission
 * pins -- and so new GPU use -- out until it ends.  Idle therefore means:
 * every command that referenced the allocation, the paging packet that last
 * moved it, and the passes of this operation already submitted
 * (SubmittedFenceId) have retired.
 *
 * IRQL: PASSIVE_LEVEL
 */
static NTSTATUS
DxgkpPagingWaitAllocationIdle(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ CONST DXGKRNL_PAGING_OP *Op,
    _In_ ULONG SubmittedFenceId)
{
    NTSTATUS Status;

    PAGED_CODE();
    Status = DxgkVidMmWaitForTrackedSubmissions(Op->Allocation, FALSE);
    if (NT_SUCCESS(Status))
        Status = DxgkPagingWaitForFence(Adapter, Op->Allocation->PagingFenceId, DXGKP_PAGING_SYNC_TIMEOUT_MS);
    if (NT_SUCCESS(Status))
        Status = DxgkPagingWaitForFence(Adapter, SubmittedFenceId, DXGKP_PAGING_SYNC_TIMEOUT_MS);
    if (Status == STATUS_IO_TIMEOUT)
        Status = STATUS_GRAPHICS_ALLOCATION_BUSY;
    return Status;
}

static NTSTATUS
DxgkpPagingAddApertureBuffer(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG SegmentId,
    _In_ ULONG Bytes,
    _Out_opt_ PDXGKRNL_DMA_BUFFER *OutDmaBuffer);

static NTSTATUS
DxgkpPagingAllocateDmaBuffer(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG Bytes,
    _In_ BOOLEAN Grown,
    _Out_ PDXGKRNL_DMA_BUFFER *OutDmaBuffer)
{
    NTSTATUS Status;

    if (InterlockedCompareExchange(&Adapter->PagingVirtualReady, 0, 0) != 0)
        return DxgkAcquirePagingDmaBuffer(Adapter, OutDmaBuffer);
    if (InterlockedCompareExchange(&Adapter->PagingApertureReady, 0, 0) != 0 &&
        Grown && Bytes > DxgkpPagingBufferBytes(Adapter))
    {
        Status = DxgkTakePagingDmaBufferAtLeast(Adapter, Bytes, OutDmaBuffer);
        if (NT_SUCCESS(Status))
            return Status;
        return DxgkpPagingAddApertureBuffer(Adapter,
                                            ((PDXGKRNL_SEGMENT)Adapter->Segments)[0].PagingBufferSegmentId,
                                            Bytes,
                                            OutDmaBuffer);
    }
    while (InterlockedCompareExchange(&Adapter->PagingApertureReady, 0, 0) != 0)
    {
        Status = DxgkAcquirePagingDmaBuffer(Adapter, OutDmaBuffer);
        if (Status != STATUS_IO_TIMEOUT)
            return Status;
    }
    return DxgkAllocateDmaBufferWithPrivateData(Adapter,
                                                Bytes,
                                                DxgkVidMmPagingBufferPrivateDataSize(Adapter),
                                                OutDmaBuffer);
}

BOOLEAN
DxgkPagingOperationSupported(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ DXGKRNL_PAGING_OP_TYPE Type)
{
    if (Adapter == NULL || DXGK_CB_FULL(Adapter, DxgkDdiBuildPagingBuffer) == NULL)
        return FALSE;
    switch (Type)
    {
        case DxgkPagingOpTransfer:
        case DxgkPagingOpFill:
        case DxgkPagingOpDiscardContent:
        case DxgkPagingOpMapAperture:
        case DxgkPagingOpUnmapAperture:
            return TRUE;
        case DxgkPagingOpInitContextResource:
            /*
             * DXGK_OPERATION_INIT_CONTEXT_RESOURCE is a Windows 8 (WDDM 1.2)
             * operation, not a WDDM 2 one: it is how every context allocation
             * the miniport creates through DxgkCbCreateContextAllocation gets
             * initialized.  Leaving it out of this gate made
             * DxgkPagingExecute refuse the operation, so
             * DxgkCbCreateContextAllocation returned STATUS_NOT_SUPPORTED,
             * DxgkDdiCreateContext failed, and no GPU context -- and so no
             * OpenGL context -- could ever be created.
             */
            return Adapter->MiniportContext != NULL &&
                   DxgkCapsCoreInterfaceVersionAtLeast(
                       Adapter->MiniportContext->InitData.s.Version,
                       DXGK_CAPS_CORE_LEVEL_WDDM_1_2);
        case DxgkPagingOpUpdatePageTable:
        case DxgkPagingOpFlushTlb:
        case DxgkPagingOpNotifyResidency:
        case DxgkPagingOpUpdateContextAllocation:
            return Adapter->MiniportContext != NULL &&
                   DxgkCapsCoreInterfaceVersionAtLeast(
                       Adapter->MiniportContext->InitData.s.Version,
                       DXGK_CAPS_CORE_LEVEL_WDDM_2_0);
        case DxgkPagingOpTransferVirtual:
        case DxgkPagingOpFillVirtual:
            /* The GpuMmu content-move operations run in the paging process. */
            return Adapter->MiniportContext != NULL &&
                   Adapter->GpuMmuCapsValid &&
                   DxgkCapsCoreInterfaceVersionAtLeast(
                       Adapter->MiniportContext->InitData.s.Version,
                       DXGK_CAPS_CORE_LEVEL_WDDM_2_0);
        default:
            return FALSE;
    }
}

/*
 * DxgkpPagingNode
 *
 * The execution node a paging packet belongs on.
 *
 * DXGK_PHYSICALADAPTERCAPS.PagingNodeIndex names the node the miniport builds
 * paging buffers for.  Every packet submitted from here carries
 * VIDSCH_SUBMITFLAG_PAGING, so it belongs on that node.  The operations are
 * zero-initialised by their builders and nothing ever assigns NodeOrdinal, so
 * without this they all ran on node 0 -- a different engine from the one the
 * miniport prepared them for whenever the adapter declares a non-zero paging
 * node.  An operation that names a node explicitly keeps it.
 */
ULONG
DxgkpPagingNode(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG RequestedNode)
{
    if (RequestedNode != 0 ||
        Adapter == NULL ||
        !Adapter->PhysicalAdapterCapsValid ||
        Adapter->PhysicalAdapterCaps.PagingNodeIndex >= Adapter->NodeCount)
    {
        return RequestedNode;
    }
    return Adapter->PhysicalAdapterCaps.PagingNodeIndex;
}

/*
 * DxgkDdiBuildPagingBuffer may configure the aperture while it builds the
 * packet, so a map that never reaches the GPU can still be in effect.
 */
static VOID
DxgkpPagingUndoApertureMaps(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_reads_(OperationCount) CONST DXGKRNL_PAGING_OP *Operations,
    _In_ ULONG OperationCount)
{
    DXGKARG_BUILDPAGINGBUFFER BuildArgs;
    PDXGKRNL_SEGMENT Segments = (PDXGKRNL_SEGMENT)Adapter->Segments;
    DXGKRNL_PAGING_OP Unmap;
    NTSTATUS Status;

    PAGED_CODE();
    /* FIXME: an aperture unmap whose packet is not submitted is not mapped again */
    while (OperationCount != 0)
    {
        CONST DXGKRNL_PAGING_OP *Map = &Operations[--OperationCount];

        if (Map->Type != DxgkPagingOpMapAperture)
            continue;
        ASSERT(Segments != NULL);
        ASSERT(Map->DestinationSegmentId >= 1);
        ASSERT(Map->DestinationSegmentId <= Adapter->SegmentCount);
        Unmap = *Map;
        Unmap.Type = DxgkPagingOpUnmapAperture;
        Unmap.DummyPage = Segments[Map->DestinationSegmentId - 1].DummyPage;
        RtlZeroMemory(&BuildArgs, sizeof(BuildArgs));
        DxgkpPagingFillBuildArgs(Adapter, &Unmap, FALSE, &BuildArgs);
        if (!DxgkAcquireKmdCall(Adapter))
            return;
        DxgkEnterSchedulerClass(Adapter);
        Status = DXGK_CB_FULL(Adapter, DxgkDdiBuildPagingBuffer)(Adapter->MiniportDeviceContext, &BuildArgs);
        DxgkLeaveSchedulerClass(Adapter);
        DxgkReleaseKmdCall(Adapter);
        if (!NT_SUCCESS(Status))
            DXGKRNL_ERR("DxgkpPagingUndoApertureMaps: segment %lu page 0x%Ix stays mapped, 0x%08lX\n",
                        Map->DestinationSegmentId, Map->OffsetInPages, Status);
    }
}

static NTSTATUS
DxgkpPagingSubmitBuffer(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ CONST DXGKRNL_PAGING_OP *Operation,
    _In_ PDXGKRNL_DMA_BUFFER DmaBuffer,
    _In_ ULONG BytesUsed,
    _In_ CONST DXGKRNL_TRACK_DMA_ARGS *TrackArgs,
    _Inout_ PULONG FenceId)
{
    ULONG SubmittedFenceId = 0;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(BytesUsed != 0);
    ASSERT(BytesUsed <= DmaBuffer->Capacity);
    ASSERT(!Adapter->GpuMmuCapsValid || DxgkGpuVaCorePagingBufferReachable(Adapter->GpuMmuCaps.PageTableUpdateMode, Adapter->PagingProcessInitializing, DmaBuffer->GpuVirtualAddress != 0));
    DmaBuffer->SubmissionStartOffset = 0;
    DmaBuffer->SubmissionEndOffset = BytesUsed;
    Status = VidSchSubmitCommandTracked(Adapter,
                                        DxgkpPagingNode(Adapter, Operation->NodeOrdinal),
                                        Operation->EngineOrdinal,
                                        DmaBuffer,
                                        DmaBuffer->PrivateData,
                                        DmaBuffer->PrivateDataSize,
                                        NULL,
                                        0,
                                        NULL,
                                        0,
                                        Adapter->SchedulingCaps.MultiEngineAware
                                            ? NULL
                                            : Operation->hMiniportDevice,
                                        Adapter->SchedulingCaps.MultiEngineAware
                                            ? Adapter->PagingSystemContext->hMiniportContext
                                            : NULL,
                                        0,
                                        TrackArgs,
                                        VIDSCH_SUBMITFLAG_PAGING,
                                        0,
                                        &SubmittedFenceId);
    if (NT_SUCCESS(Status))
        *FenceId = SubmittedFenceId;
    return Status;
}

/*
 * DxgkPagingExecuteBatch
 *
 * Builds a set of paging operations, packed into one DMA buffer when they
 * fit.  A buffer that is full and cannot be replaced by a larger one is
 * submitted, and the build goes on in the next buffer.  Only the last packet
 * carries the caller's fence.
 *
 * *OutPagingFenceId is the last packet queued, also after a failure: packets
 * before the failing one still run.  *OutQueued is TRUE when the work, with
 * the signal of the caller's fence, is queued.
 *
 * All operations must target the same paging engine and miniport device,
 * because the scheduler metadata is attached once to the combined buffer.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
DxgkPagingExecuteBatch(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_DEVICE Device,
    _In_reads_(OperationCount) CONST DXGKRNL_PAGING_OP *Operations,
    _In_ ULONG OperationCount,
    _In_reads_opt_(LifetimeAllocationReferenceCount)
        PDXGKVMM_ALLOCATION const *LifetimeAllocationReferences,
    _In_ UINT LifetimeAllocationReferenceCount,
    _In_ D3DKMT_HANDLE hSignalSyncObject,
    _In_ ULONG64 SignalFenceValue,
    _In_opt_ PDXGKRNL_DEVICE SignalDevice,
    _Out_opt_ PULONG OutPagingFenceId,
    _Out_opt_ PBOOLEAN OutQueued)
{
    PDXGKRNL_DMA_BUFFER DmaBuffer = NULL;
    DXGKRNL_TRACK_DMA_ARGS TrackArgs;
    PUCHAR FinalCursor = NULL;
#if (LIBERNT_WDDM_TARGET_LEVEL >= 2200)
    PVOID SignalSyncObjectReference = NULL;
    D3DGPU_VIRTUAL_ADDRESS SignalFenceGpuVa = 0;
    BOOLEAN BuildGpuSignal = FALSE;
    BOOLEAN SignalWrittenByGpu = FALSE;
#endif
    ULONG BufferBytes;
    BOOLEAN Grown = FALSE;
    ULONG LastFenceId = 0;
    ULONG OperationIndex;
    ULONG BuiltOperations = 0;
    ULONG MultipassOffset = 0;
    ULONG Pass = 0;
    ULONG BytesUsed;
    NTSTATUS Status;

    PAGED_CODE();

    if (OutPagingFenceId != NULL)
        *OutPagingFenceId = 0;
    if (OutQueued != NULL)
        *OutQueued = FALSE;
    if (Adapter == NULL ||
        Operations == NULL ||
        OperationCount == 0 ||
        (LifetimeAllocationReferenceCount != 0 &&
         LifetimeAllocationReferences == NULL) ||
        (SIZE_T)LifetimeAllocationReferenceCount >
            MAXULONG_PTR / sizeof(*LifetimeAllocationReferences))
        return STATUS_INVALID_PARAMETER;
    if (Adapter->MiniportDeviceContext == NULL)
        return STATUS_DEVICE_NOT_READY;
    if (Adapter->PagingSystemContext == NULL ||
        Adapter->PagingSystemContext->hMiniportContext == NULL)
    {
        return STATUS_DEVICE_NOT_READY;
    }

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2200)
    /* A fence of another device is published when the packet retires. */
    if (hSignalSyncObject != 0 && SignalDevice == NULL &&
        DxgkpPagingMonitoredFenceSignalSupported(Adapter))
    {
        Status =
            DxgkSyncObjectReferenceTrackedSignal(
                hSignalSyncObject,
                Device,
                &SignalSyncObjectReference);
        if (!NT_SUCCESS(Status))
            return Status;

        Status =
            DxgkSyncObjectQueryTrackedSignalAddress(
                SignalSyncObjectReference,
                Device,
                &SignalFenceGpuVa);
        if (NT_SUCCESS(Status))
        {
            BuildGpuSignal = TRUE;
        }
        else if (Status != STATUS_NOT_SUPPORTED)
        {
            goto Cleanup;
        }
    }
#endif

    for (OperationIndex = 0; OperationIndex < OperationCount; ++OperationIndex)
    {
        if (!DxgkPagingOperationSupported(Adapter,
                                          Operations[OperationIndex].Type))
        {
            Status = STATUS_NOT_SUPPORTED;
            goto Cleanup;
        }
        if (Operations[OperationIndex].NodeOrdinal != Operations[0].NodeOrdinal ||
            Operations[OperationIndex].EngineOrdinal != Operations[0].EngineOrdinal ||
            Operations[OperationIndex].hMiniportDevice != Operations[0].hMiniportDevice)
        {
            Status = STATUS_INVALID_PARAMETER;
            goto Cleanup;
        }
    }

    BufferBytes = DxgkpPagingBufferBytes(Adapter);
    if (OperationCount <=
        DXGKP_PAGING_MAX_BUFFER_BYTES / PAGE_SIZE
#if (LIBERNT_WDDM_TARGET_LEVEL >= 2200)
            - (BuildGpuSignal ? 1 : 0)
#endif
        )
    {
        ULONG Estimate =
            OperationCount
#if (LIBERNT_WDDM_TARGET_LEVEL >= 2200)
            + (BuildGpuSignal ? 1 : 0)
#endif
            ;

        Estimate *= PAGE_SIZE;

        if (Estimate > BufferBytes)
            BufferBytes = Estimate;
    }
    else
    {
        BufferBytes = DXGKP_PAGING_MAX_BUFFER_BYTES;
    }
    if (InterlockedCompareExchange(&Adapter->PagingApertureReady, 0, 0) != 0)
        BufferBytes = DxgkpPagingBufferBytes(Adapter);
    Grown = BufferBytes > DxgkpPagingBufferBytes(Adapter);

    RtlZeroMemory(&TrackArgs, sizeof(TrackArgs));
    TrackArgs.Device = Device;
    TrackArgs.LifetimeAllocationReferences = LifetimeAllocationReferences;
    TrackArgs.LifetimeAllocationReferenceCount = LifetimeAllocationReferenceCount;
    OperationIndex = 0;
    for (;;)
    {
        PUCHAR Cursor;
        PUCHAR End;
        ULONG FirstOperation = OperationIndex;
        ULONG FirstMultipassOffset = MultipassOffset;
        BOOLEAN BufferFull = FALSE;

        Status = DxgkpPagingAllocateDmaBuffer(Adapter, BufferBytes, Grown, &DmaBuffer);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
        Cursor = (PUCHAR)DmaBuffer->VirtualAddress;
        End = Cursor + DmaBuffer->Capacity;

        while (OperationIndex < OperationCount)
        {
            BOOLEAN Complete = FALSE;
            BOOLEAN Idle;

            for (; Pass < DXGKP_PAGING_MAX_PASSES; ++Pass)
            {
                DXGKARG_BUILDPAGINGBUFFER BuildArgs;
                ULONG PreviousMultipassOffset = MultipassOffset;
                ULONG PreviousPrivateDataUsed = DmaBuffer->PrivateDataUsed;
                PUCHAR PreviousCursor = Cursor;
                NTSTATUS BuildStatus = STATUS_UNSUCCESSFUL;

                for (Idle = FALSE;;)
                {
                    RtlZeroMemory(&BuildArgs, sizeof(BuildArgs));
                    DxgkpPagingPrepareBuildBuffer(Adapter,
                                                  DmaBuffer,
                                                  Cursor,
                                                  &BuildArgs);
                    BuildArgs.MultipassOffset = MultipassOffset;
                    DxgkpPagingFillBuildArgs(Adapter, &Operations[OperationIndex],
                                             Idle,
                                             &BuildArgs);

                    if (!DxgkAcquireKmdCall(Adapter))
                    {
                        Status = STATUS_DELETE_PENDING;
                        goto Cleanup;
                    }
                    DxgkEnterSchedulerClass(Adapter);
                    BuildStatus =
                        DXGK_CB_FULL(Adapter, DxgkDdiBuildPagingBuffer)(
                            Adapter->MiniportDeviceContext,
                            &BuildArgs);
                    DxgkLeaveSchedulerClass(Adapter);
                    DxgkReleaseKmdCall(Adapter);
                    Status = DxgkpPagingFinishPrivateData(DmaBuffer, &BuildArgs);
                    if (!NT_SUCCESS(Status))
                        goto Cleanup;
                    if (BuildStatus != STATUS_GRAPHICS_ALLOCATION_BUSY || Idle ||
                        !DxgkpPagingOpRetriesWhenIdle(&Operations[OperationIndex]))
                    {
                        break;
                    }
                    /* Nothing of this batch is queued yet. */
                    Status = DxgkpPagingWaitAllocationIdle(Adapter, &Operations[OperationIndex], 0);
                    if (!NT_SUCCESS(Status))
                        goto Cleanup;
                    Idle = TRUE;
                }

                if (!NT_SUCCESS(BuildStatus) &&
                    BuildStatus != STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER)
                {
                    Status = BuildStatus;
                    goto Cleanup;
                }
                if (BuildArgs.pDmaBuffer == NULL ||
                    (PUCHAR)BuildArgs.pDmaBuffer < PreviousCursor ||
                    (PUCHAR)BuildArgs.pDmaBuffer > End)
                {
                    Status = STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
                    goto Cleanup;
                }

                Cursor = (PUCHAR)BuildArgs.pDmaBuffer;
                MultipassOffset = BuildArgs.MultipassOffset;
                Complete = NT_SUCCESS(BuildStatus);
                if (Complete)
                {
                    BuiltOperations = OperationIndex + 1;
                    break;
                }

                if (Cursor == PreviousCursor &&
                    MultipassOffset == PreviousMultipassOffset)
                {
                    ASSERT(DmaBuffer->PrivateDataUsed >= PreviousPrivateDataUsed);
                    DmaBuffer->PrivateDataUsed = PreviousPrivateDataUsed;
                    BufferFull = TRUE;
                    break;
                }
                BuiltOperations = OperationIndex + 1;
            }

            if (BufferFull)
                break;
            if (!Complete)
            {
                Status = STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
                goto Cleanup;
            }
            ++OperationIndex;
            MultipassOffset = 0;
            Pass = 0;
        }

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2200)
        if (BuildGpuSignal && !BufferFull)
        {
            ULONG SignalOffset = 0;
            ULONG SignalPass;
            BOOLEAN Complete = FALSE;
            PUCHAR SignalStartCursor = Cursor;
            ULONG SignalStartPrivateDataUsed = DmaBuffer->PrivateDataUsed;

            Status =
                DxgkPagingCoreBeginMonitoredSignal(
                    OperationIndex == OperationCount);
            if (!NT_SUCCESS(Status))
                goto Cleanup;

            for (SignalPass = 0; SignalPass < DXGKP_PAGING_MAX_PASSES; ++SignalPass)
            {
                DXGKARG_BUILDPAGINGBUFFER BuildArgs;
                ULONG PreviousSignalOffset = SignalOffset;
                PUCHAR PreviousCursor = Cursor;
                NTSTATUS BuildStatus = STATUS_UNSUCCESSFUL;

                RtlZeroMemory(&BuildArgs, sizeof(BuildArgs));
                DxgkpPagingPrepareBuildBuffer(Adapter,
                                              DmaBuffer,
                                              Cursor,
                                              &BuildArgs);
                BuildArgs.MultipassOffset = SignalOffset;
                BuildArgs.Operation =
                    DXGK_OPERATION_SIGNAL_MONITORED_FENCE;
                BuildArgs.SignalMonitoredFence.MonitoredFenceGpuVa =
                    SignalFenceGpuVa;
                BuildArgs.SignalMonitoredFence.MonitoredFenceValue =
                    SignalFenceValue;

                if (!DxgkAcquireKmdCall(Adapter))
                {
                    Status = STATUS_DELETE_PENDING;
                    goto Cleanup;
                }
                DxgkEnterSchedulerClass(Adapter);
                BuildStatus =
                    DXGK_CB_FULL(Adapter, DxgkDdiBuildPagingBuffer)(
                        Adapter->MiniportDeviceContext,
                        &BuildArgs);
                DxgkLeaveSchedulerClass(Adapter);
                DxgkReleaseKmdCall(Adapter);
                Status = DxgkpPagingFinishPrivateData(DmaBuffer, &BuildArgs);
                if (!NT_SUCCESS(Status))
                    goto Cleanup;

                if (!NT_SUCCESS(BuildStatus) &&
                    BuildStatus !=
                        STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER)
                {
                    Status = BuildStatus;
                    goto Cleanup;
                }
                if (BuildArgs.pDmaBuffer == NULL ||
                    (PUCHAR)BuildArgs.pDmaBuffer < PreviousCursor ||
                    (PUCHAR)BuildArgs.pDmaBuffer > End)
                {
                    Status =
                        STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
                    goto Cleanup;
                }

                Cursor = (PUCHAR)BuildArgs.pDmaBuffer;
                SignalOffset = BuildArgs.MultipassOffset;
                Complete = NT_SUCCESS(BuildStatus);
                if (Complete)
                    break;

                if (Cursor == PreviousCursor &&
                    SignalOffset == PreviousSignalOffset)
                {
                    /* The signal is written whole in the next buffer. */
                    ASSERT(DmaBuffer->PrivateDataUsed >= SignalStartPrivateDataUsed);
                    Cursor = SignalStartCursor;
                    DmaBuffer->PrivateDataUsed = SignalStartPrivateDataUsed;
                    BufferFull = TRUE;
                    break;
                }
            }

            if (!BufferFull && !Complete)
            {
                Status =
                    STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
                goto Cleanup;
            }

            /*
             * A successful build that emitted no bytes did not put a GPU
             * write in the stream.  Keep the ordinary retire-time CPU
             * publication enabled instead of claiming a GPU-written fence.
             */
            if (!BufferFull)
            {
                Status =
                    DxgkPagingCoreFinishMonitoredSignal(
                        STATUS_SUCCESS,
                        (ULONG)(Cursor - SignalStartCursor),
                        &SignalWrittenByGpu);
                if (!NT_SUCCESS(Status))
                    goto Cleanup;
            }
        }
#endif

        if (!BufferFull)
        {
            FinalCursor = Cursor;
            break;
        }
        if (LastFenceId == 0 &&
            BufferBytes < DXGKP_PAGING_MAX_BUFFER_BYTES &&
            InterlockedCompareExchange(&Adapter->PagingVirtualReady, 0, 0) == 0)
        {
            DxgkpPagingUndoApertureMaps(Adapter, Operations, BuiltOperations);
            BuiltOperations = 0;
            OperationIndex = 0;
            MultipassOffset = 0;
            Pass = 0;
            BufferBytes = min(BufferBytes * 2,
                              (ULONG)DXGKP_PAGING_MAX_BUFFER_BYTES);
            Grown = TRUE;
        }
        else
        {
            BytesUsed = (ULONG)(Cursor - (PUCHAR)DmaBuffer->VirtualAddress);
            if (BytesUsed != 0)
            {
                Status = DxgkpPagingSubmitBuffer(Adapter, &Operations[0], DmaBuffer, BytesUsed, &TrackArgs, &LastFenceId);
                if (!NT_SUCCESS(Status))
                    goto Cleanup;
                DmaBuffer = NULL;
            }
            else if (OperationIndex == FirstOperation && MultipassOffset == FirstMultipassOffset)
            {
                Status = STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
                goto Cleanup;
            }
        }
        if (DmaBuffer != NULL)
            DxgkFreeDmaBuffer(DmaBuffer);
        DmaBuffer = NULL;
    }

    ASSERT(FinalCursor != NULL);
    BytesUsed = (ULONG)(FinalCursor - (PUCHAR)DmaBuffer->VirtualAddress);
    if (BytesUsed == 0)
    {
        /* The owner of the fence learns from OutQueued that nothing signals it. */
        if (SignalDevice != NULL || hSignalSyncObject == 0)
        {
            if (OutQueued != NULL)
                *OutQueued = LastFenceId != 0 && hSignalSyncObject == 0;
            Status = STATUS_SUCCESS;
            goto Cleanup;
        }
        /* The value must not pass one that a queued page-table packet still has to signal. */
        ASSERT(Adapter->KmdTransactionOwnerThread != PsGetCurrentThread());
        Status = DxgkPagingWaitForFence(Adapter,
                                        (ULONG)InterlockedCompareExchange(&Adapter->QueuedPageTableFenceId, 0, 0),
                                        DXGKP_PAGING_SYNC_TIMEOUT_MS);
        if (NT_SUCCESS(Status))
            Status = DxgkPagingWaitForFence(Adapter, LastFenceId, DXGKP_PAGING_SYNC_TIMEOUT_MS);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
#if (LIBERNT_WDDM_TARGET_LEVEL >= 2200)
        if (DxgkPagingCoreNoWorkSignalRoute(
                TRUE,
                SignalSyncObjectReference != NULL) ==
            DxgkPagingNoWorkSignalRetainedReference)
        {
            DxgkSyncObjectPublishTrackedSignal(
                SignalSyncObjectReference,
                SignalFenceValue);
            Status = STATUS_SUCCESS;
        }
        else
#endif
        {
            Status = DxgkSyncObjectGpuRetireSignal(
                         hSignalSyncObject,
                         SignalFenceValue);
        }
        goto Cleanup;
    }

    TrackArgs.hSignalSyncObject = hSignalSyncObject;
    TrackArgs.SignalFenceValue = SignalFenceValue;
    TrackArgs.SignalDevice = SignalDevice;
#if (LIBERNT_WDDM_TARGET_LEVEL >= 2200)
    TrackArgs.SignalSyncObjectReference =
        SignalSyncObjectReference;
    TrackArgs.SignalWrittenByGpu = SignalWrittenByGpu;
#endif
    Status = DxgkpPagingSubmitBuffer(Adapter, &Operations[0], DmaBuffer, BytesUsed, &TrackArgs, &LastFenceId);
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    DmaBuffer = NULL;
    if (OutQueued != NULL)
        *OutQueued = TRUE;
    Status = STATUS_SUCCESS;

Cleanup:
    if (OutPagingFenceId != NULL)
        *OutPagingFenceId = LastFenceId;
    if (!NT_SUCCESS(Status) && BuiltOperations != 0)
    {
        /* Packets that were already submitted must not map the pages after this */
        if (LastFenceId != 0 && Operations[0].Type == DxgkPagingOpMapAperture)
            (VOID)DxgkPagingWaitForFence(Adapter, LastFenceId, DXGKP_PAGING_SYNC_TIMEOUT_MS);
        DxgkpPagingUndoApertureMaps(Adapter, Operations, BuiltOperations);
    }
    if (DmaBuffer != NULL)
        DxgkFreeDmaBuffer(DmaBuffer);
#if (LIBERNT_WDDM_TARGET_LEVEL >= 2200)
    if (SignalSyncObjectReference != NULL)
    {
        DxgkSyncObjectReleaseTrackedSignal(
            SignalSyncObjectReference,
            FALSE,
            SignalFenceValue);
    }
#endif
    return Status;
}

/*
 * DxgkPagingExecute
 *
 * Runs one paging operation to a single terminal edge.
 *
 * The multipass protocol is the documented one: DxgkDdiBuildPagingBuffer is
 * called with the running MultipassOffset until it reports the operation is
 * fully described.  Every pass that produced bytes is submitted as a tracked
 * paging packet in adapter fence order, and only the last submitted packet
 * carries the caller's paging fence, so the fence retires exactly once and
 * only after all passes have executed.
 *
 * On success *OutPagingFenceId receives the adapter-wide fence the caller's
 * work must wait for, or 0 when the operation completed with no GPU work.
 *
 * IRQL: PASSIVE_LEVEL
 */
/* The paging DMA buffers the miniport builds, for the lost-context-image
 * fault (T2.6): every fault of 2026-09-06 followed a paging packet on the
 * system context a few fences earlier.  What those packets contain decides
 * whether they can disturb the render context they interleave with. */
#define DXGKP_PAGING_RING 16
#define DXGKP_PAGING_RING_WORDS 32
typedef struct _DXGKP_PAGING_RECORD
{
    LONG64  Sequence;
    ULONG   Type;
    ULONG   Node;
    ULONG   Bytes;
    ULONG   Words[DXGKP_PAGING_RING_WORDS];
} DXGKP_PAGING_RECORD;
static DXGKP_PAGING_RECORD DxgkpPagingRing[DXGKP_PAGING_RING];
static volatile LONG DxgkpPagingRingNext;

VOID
DxgkPagingNoteBuffer(
    _In_ ULONG Type,
    _In_ ULONG Node,
    _In_ ULONG Bytes,
    _In_reads_bytes_(Bytes) const VOID *Buffer)
{
    ULONG Slot = (ULONG)(InterlockedIncrement(&DxgkpPagingRingNext) - 1) % DXGKP_PAGING_RING;
    DXGKP_PAGING_RECORD *Record = &DxgkpPagingRing[Slot];
    ULONG Copy = min(Bytes, sizeof(Record->Words));

    Record->Sequence = DxgkDiagSequence();
    Record->Type = Type;
    Record->Node = Node;
    Record->Bytes = Bytes;
    RtlZeroMemory(Record->Words, sizeof(Record->Words));
    if (Buffer != NULL && Copy != 0)
        RtlCopyMemory(Record->Words, Buffer, Copy);
}

VOID
DxgkPagingDumpRecentOps(VOID)
{
    ULONG Next = (ULONG)DxgkpPagingRingNext;
    ULONG Index, Row;

    DXGKRNL_ERR("recent paging buffers (oldest first; #=global seq, type=DXGKRNL_PAGING_OP_TYPE):\n");
    for (Index = 0; Index < DXGKP_PAGING_RING; Index++)
    {
        DXGKP_PAGING_RECORD Record = DxgkpPagingRing[(Next + Index) % DXGKP_PAGING_RING];

        if (Record.Sequence == 0)
            continue;
        DXGKRNL_ERR("  #%I64d type=%lu node=%lu bytes=%lu\n", Record.Sequence, Record.Type, Record.Node, Record.Bytes);
        for (Row = 0; Row < DXGKP_PAGING_RING_WORDS / 8 && Row * 32 < Record.Bytes; Row++)
        {
            DXGKRNL_ERR("  PAGING[%04lx] %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx\n", Row * 32,
                        Record.Words[Row * 8], Record.Words[Row * 8 + 1], Record.Words[Row * 8 + 2], Record.Words[Row * 8 + 3],
                        Record.Words[Row * 8 + 4], Record.Words[Row * 8 + 5], Record.Words[Row * 8 + 6], Record.Words[Row * 8 + 7]);
        }
    }
}

NTSTATUS
DxgkPagingExecute(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_DEVICE Device,
    _In_ CONST DXGKRNL_PAGING_OP *Op,
    _In_ D3DKMT_HANDLE hSignalSyncObject,
    _In_ ULONG64 SignalFenceValue,
    _Out_opt_ PULONG OutPagingFenceId)
{
    PDXGKRNL_DMA_BUFFER DmaBuffer = NULL;
    PDXGKRNL_DMA_BUFFER PendingBuffer = NULL;
    DXGKARG_BUILDPAGINGBUFFER BuildArgs;
    DXGKRNL_TRACK_DMA_ARGS TrackArgs;
    ULONG BufferBytes;
    ULONG MultipassOffset = 0;
    ULONG PendingBytes = 0;
    ULONG LastFenceId = 0;
    ULONG SubmittedFenceId = 0;
    ULONG Pass;
    NTSTATUS Status;
    NTSTATUS BuildStatus = STATUS_UNSUCCESSFUL;
    BOOLEAN Complete = FALSE;
    BOOLEAN Built = FALSE;
    BOOLEAN Idle;

    PAGED_CODE();

    if (OutPagingFenceId != NULL)
        *OutPagingFenceId = 0;
    if (Adapter == NULL || Op == NULL)
        return STATUS_INVALID_PARAMETER;
    if (!DxgkPagingOperationSupported(Adapter, Op->Type))
        return STATUS_NOT_SUPPORTED;
    if (Adapter->MiniportDeviceContext == NULL)
        return STATUS_DEVICE_NOT_READY;
    if (Adapter->PagingSystemContext == NULL ||
        Adapter->PagingSystemContext->hMiniportContext == NULL)
    {
        return STATUS_DEVICE_NOT_READY;
    }

#if (LIBERNT_WDDM_TARGET_LEVEL >= 2200)
    if (hSignalSyncObject != 0 &&
        DxgkpPagingMonitoredFenceSignalSupported(Adapter))
    {
        BOOLEAN Queued;

        return DxgkPagingExecuteBatch(
                   Adapter,
                   Device,
                   Op,
                   1,
                   NULL,
                   0,
                   hSignalSyncObject,
                   SignalFenceValue,
                   NULL,
                   OutPagingFenceId,
                   &Queued);
    }
#endif

    BufferBytes = DxgkpPagingBufferBytes(Adapter);

    for (Pass = 0; Pass < DXGKP_PAGING_MAX_PASSES && !Complete; Pass++)
    {
        ULONG PreviousMultipassOffset = MultipassOffset;
        ULONG BytesUsed;

        Status = DxgkpPagingAllocateDmaBuffer(Adapter, BufferBytes, BufferBytes > DxgkpPagingBufferBytes(Adapter), &DmaBuffer);
        if (!NT_SUCCESS(Status))
            goto Cleanup;

        for (Idle = FALSE;;)
        {
            RtlZeroMemory(&BuildArgs, sizeof(BuildArgs));
            DxgkpPagingPrepareBuildBuffer(Adapter,
                                          DmaBuffer,
                                          DmaBuffer->VirtualAddress,
                                          &BuildArgs);
            BuildArgs.MultipassOffset = MultipassOffset;
            DxgkpPagingFillBuildArgs(Adapter, Op, Idle, &BuildArgs);

            if (!DxgkAcquireKmdCall(Adapter))
            {
                Status = STATUS_DELETE_PENDING;
                goto Cleanup;
            }
            DxgkEnterSchedulerClass(Adapter);
            BuildStatus = DXGK_CB_FULL(Adapter, DxgkDdiBuildPagingBuffer)(Adapter->MiniportDeviceContext, &BuildArgs);
            DxgkLeaveSchedulerClass(Adapter);
            DxgkReleaseKmdCall(Adapter);
            Status = DxgkpPagingFinishPrivateData(DmaBuffer, &BuildArgs);
            if (!NT_SUCCESS(Status))
                goto Cleanup;
            if (BuildStatus != STATUS_GRAPHICS_ALLOCATION_BUSY || Idle ||
                !DxgkpPagingOpRetriesWhenIdle(Op))
            {
                break;
            }
            /* The held-back pass is not queued yet, so it is no GPU use;
             * the passes already submitted are. */
            Status = DxgkpPagingWaitAllocationIdle(Adapter, Op, LastFenceId);
            if (!NT_SUCCESS(Status))
                goto Cleanup;
            Idle = TRUE;
        }

        if (!NT_SUCCESS(BuildStatus) && BuildStatus != STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER)
        {
            Status = BuildStatus;
            goto Cleanup;
        }

        if (BuildArgs.pDmaBuffer == NULL ||
            (PUCHAR)BuildArgs.pDmaBuffer < (PUCHAR)DmaBuffer->VirtualAddress ||
            (PUCHAR)BuildArgs.pDmaBuffer > (PUCHAR)DmaBuffer->VirtualAddress + DmaBuffer->Capacity)
        {
            Status = STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
            goto Cleanup;
        }
        BytesUsed = (ULONG)((PUCHAR)BuildArgs.pDmaBuffer - (PUCHAR)DmaBuffer->VirtualAddress);
        DxgkPagingNoteBuffer((ULONG)Op->Type, DxgkpPagingNode(Adapter, Op->NodeOrdinal), BytesUsed, DmaBuffer->VirtualAddress);
        MultipassOffset = BuildArgs.MultipassOffset;
        Complete = NT_SUCCESS(BuildStatus);
        if (Complete || BytesUsed != 0 || MultipassOffset != PreviousMultipassOffset)
            Built = TRUE;

        if (BytesUsed == 0)
        {
            DxgkFreeDmaBuffer(DmaBuffer);
            DmaBuffer = NULL;
            if (Complete)
                break;
            /* No progress and no bytes: the pass cannot be described in this
             * buffer, so grow once and retry rather than spin forever. */
            if (MultipassOffset == PreviousMultipassOffset)
            {
                if (BufferBytes >= DXGKP_PAGING_MAX_BUFFER_BYTES)
                {
                    Status = STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
                    goto Cleanup;
                }
                BufferBytes = min(BufferBytes * 2, (ULONG)DXGKP_PAGING_MAX_BUFFER_BYTES);
            }
            continue;
        }

        if (BytesUsed > DmaBuffer->Capacity)
        {
            Status = STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
            goto Cleanup;
        }
        DmaBuffer->SubmissionStartOffset = 0;
        DmaBuffer->SubmissionEndOffset = BytesUsed;

        /* Hold this pass back one iteration: only the final pass may carry
         * the caller's paging fence, and the final pass is not known until
         * the build reports completion. */
        if (PendingBuffer != NULL)
        {
            RtlZeroMemory(&TrackArgs, sizeof(TrackArgs));
            TrackArgs.Device = Device;
            ASSERT(!Adapter->GpuMmuCapsValid || DxgkGpuVaCorePagingBufferReachable(Adapter->GpuMmuCaps.PageTableUpdateMode, Adapter->PagingProcessInitializing, PendingBuffer->GpuVirtualAddress != 0));
            Status = VidSchSubmitCommandTracked(Adapter, DxgkpPagingNode(Adapter, Op->NodeOrdinal), Op->EngineOrdinal, PendingBuffer, PendingBuffer->PrivateData, PendingBuffer->PrivateDataSize, NULL, 0, NULL, 0, Adapter->SchedulingCaps.MultiEngineAware ? NULL : Op->hMiniportDevice, Adapter->SchedulingCaps.MultiEngineAware ? Adapter->PagingSystemContext->hMiniportContext : NULL, 0, &TrackArgs, VIDSCH_SUBMITFLAG_PAGING, 0, &SubmittedFenceId);
            if (!NT_SUCCESS(Status))
                goto Cleanup;
            LastFenceId = SubmittedFenceId;
            PendingBuffer = NULL;
        }
        PendingBuffer = DmaBuffer;
        PendingBytes = BytesUsed;
        DmaBuffer = NULL;
    }

    if (!Complete)
    {
        Status = STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
        goto Cleanup;
    }

    if (PendingBuffer == NULL)
    {
        /* The miniport described no hardware work, so the operation is
         * already finished; publish the caller's fence synchronously. */
        Status = hSignalSyncObject != 0 ? DxgkSyncObjectGpuRetireSignal(hSignalSyncObject, SignalFenceValue) : STATUS_SUCCESS;
        if (!NT_SUCCESS(Status))
            goto Cleanup;
        if (OutPagingFenceId != NULL)
            *OutPagingFenceId = LastFenceId;
        return Status;
    }

    UNREFERENCED_PARAMETER(PendingBytes);
    RtlZeroMemory(&TrackArgs, sizeof(TrackArgs));
    TrackArgs.Device = Device;
    TrackArgs.hSignalSyncObject = hSignalSyncObject;
    TrackArgs.SignalFenceValue = SignalFenceValue;
    ASSERT(!Adapter->GpuMmuCapsValid || DxgkGpuVaCorePagingBufferReachable(Adapter->GpuMmuCaps.PageTableUpdateMode, Adapter->PagingProcessInitializing, PendingBuffer->GpuVirtualAddress != 0));
    Status = VidSchSubmitCommandTracked(Adapter, DxgkpPagingNode(Adapter, Op->NodeOrdinal), Op->EngineOrdinal, PendingBuffer, PendingBuffer->PrivateData, PendingBuffer->PrivateDataSize, NULL, 0, NULL, 0, Adapter->SchedulingCaps.MultiEngineAware ? NULL : Op->hMiniportDevice, Adapter->SchedulingCaps.MultiEngineAware ? Adapter->PagingSystemContext->hMiniportContext : NULL, 0, &TrackArgs, VIDSCH_SUBMITFLAG_PAGING, 0, &SubmittedFenceId);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    LastFenceId = SubmittedFenceId;
    PendingBuffer = NULL;
    if (OutPagingFenceId != NULL)
        *OutPagingFenceId = LastFenceId;
    return STATUS_SUCCESS;

Cleanup:
    ASSERT(!NT_SUCCESS(Status));
    if (OutPagingFenceId != NULL)
        *OutPagingFenceId = LastFenceId;
    if (Built && Op->Type == DxgkPagingOpMapAperture)
    {
        /* Passes that were already submitted must not map the pages after this */
        (VOID)DxgkPagingWaitForFence(Adapter, LastFenceId, DXGKP_PAGING_SYNC_TIMEOUT_MS);
        DxgkpPagingUndoApertureMaps(Adapter, Op, 1);
    }
    if (DmaBuffer != NULL)
        DxgkFreeDmaBuffer(DmaBuffer);
    if (PendingBuffer != NULL)
        DxgkFreeDmaBuffer(PendingBuffer);
    return Status;
}

/*
 * DxgkPagingWaitForFence
 *
 * Bounded wait for a paging packet to retire.  Retirement is normally driven
 * by the completion DPC; this also pumps the retirement list so a caller that
 * blocks here cannot deadlock behind a DPC that already ran.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
DxgkPagingWaitForFence(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG PagingFenceId,
    _In_ ULONG TimeoutMs)
{
    LARGE_INTEGER Interval;
    ULONGLONG Start100ns;

    PAGED_CODE();
    if (PagingFenceId == 0)
        return STATUS_SUCCESS;
    if (Adapter == NULL)
        return STATUS_INVALID_PARAMETER;

    Start100ns = KeQueryInterruptTime();
    Interval.QuadPart = -10 * 10000LL;
    for (;;)
    {
        KeClearEvent(&Adapter->FenceProgressEvent);
        DxgkRetireCompletedDmaBuffers(Adapter);
        if (DxgkPagingFenceCompleted(Adapter, PagingFenceId))
            return STATUS_SUCCESS;
        if (InterlockedCompareExchange(&Adapter->SubmitDmaStopping, 0, 0) != 0)
            return STATUS_DEVICE_REMOVED;
        /* Waits are rounded to the timer resolution. Count elapsed time,
         * not requested waits, and never report a timeout as success. */
        if (KeQueryInterruptTime() - Start100ns >= (ULONGLONG)TimeoutMs * 10000)
        {
            DXGKRNL_WARN("DxgkPaging: the GPU did not finish paging fence %u in %lu ms\n", PagingFenceId, TimeoutMs);
            return STATUS_IO_TIMEOUT;
        }
        (VOID)KeWaitForSingleObject(&Adapter->FenceProgressEvent, Executive, KernelMode, FALSE, &Interval);
    }
}

/* Updates of one context allocation can run at the same time, so the newest fence stays */
static VOID
DxgkpPagingNoteUnfinishedFence(
    _Inout_ PDXGKVMM_ALLOCATION Allocation,
    _In_ ULONG PagingFenceId)
{
    LONG Noted;

    do
    {
        Noted = InterlockedCompareExchange(&Allocation->UnfinishedPagingFenceId, 0, 0);
        if (Noted != 0 && (LONG)(PagingFenceId - (ULONG)Noted) <= 0)
            return;
    } while (InterlockedCompareExchange(&Allocation->UnfinishedPagingFenceId, (LONG)PagingFenceId, Noted) != Noted);
}

/*
 * DxgkPagingExecuteSynchronous
 *
 * Runs a paging operation and waits for it, for the internal residency paths
 * whose callers hold placement state and must observe the finished move.
 *
 * IRQL: PASSIVE_LEVEL
 */
NTSTATUS
DxgkPagingExecuteSynchronous(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_opt_ PDXGKRNL_DEVICE Device,
    _In_ CONST DXGKRNL_PAGING_OP *Op)
{
    ULONG FenceId = 0;
    NTSTATUS Status;

    PAGED_CODE();
    Status = DxgkPagingExecute(Adapter, Device, Op, 0, 0, &FenceId);
    if (NT_SUCCESS(Status))
        Status = DxgkPagingWaitForFence(Adapter, FenceId, DXGKP_PAGING_SYNC_TIMEOUT_MS);
    if (!NT_SUCCESS(Status) && Op->Allocation != NULL && !DxgkPagingFenceCompleted(Adapter, FenceId))
        DxgkpPagingNoteUnfinishedFence(Op->Allocation, FenceId);
    return Status;
}

/* ========================================================================
 * Placement publication
 *
 * A paging packet that moves an allocation does not take effect until it
 * retires.  The allocation therefore records the pending placement plus the
 * adapter fence that establishes it, and only publishes it once the adapter's
 * completed-fence watermark has passed.
 * ====================================================================== */

ULONG
DxgkPagingNewestFinishedFence(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    ULONG Completed;
    ULONG Terminal;
    ULONG Node;

    ASSERT(Adapter != NULL);
    Node = DxgkpPagingNode(Adapter, 0);
    ASSERT(Node < DXGK_MAX_TRACKED_NODES);
    Completed = (ULONG)InterlockedCompareExchange((volatile LONG *)&Adapter->NodeLastCompletedFenceId[Node], 0, 0);
    Terminal = (ULONG)InterlockedCompareExchange((volatile LONG *)&Adapter->NodeLastTerminalFenceId[Node], 0, 0);
    if (Completed == 0 || (Terminal != 0 && (LONG)(Terminal - Completed) > 0))
        return Terminal;
    return Completed;
}

BOOLEAN
DxgkPagingFenceCompleted(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG PagingFenceId)
{
    ULONG Finished;

    if (PagingFenceId == 0)
        return TRUE;
    if (Adapter == NULL)
        return FALSE;
    Finished = DxgkPagingNewestFinishedFence(Adapter);
    return Finished != 0 && (LONG)(Finished - PagingFenceId) >= 0;
}

VOID
DxgkPagingBeginPlacement(
    _Inout_ PDXGKVMM_ALLOCATION Allocation,
    _In_ ULONG SegmentId,
    _In_ ULONGLONG SegmentOffset,
    _In_ ULONG PagingFenceId)
{
    if (Allocation == NULL)
        return;
    Allocation->PendingSegmentId = SegmentId;
    Allocation->PendingSegmentOffset = SegmentOffset;
    Allocation->PagingFenceId = PagingFenceId;
    Allocation->PendingPlacement = PagingFenceId != 0;
}

BOOLEAN
DxgkPagingSyncPlacement(
    _Inout_ PDXGKVMM_ALLOCATION Allocation)
{
    if (Allocation == NULL)
        return TRUE;
    if (!Allocation->PendingPlacement)
        return TRUE;
    if (!DxgkPagingFenceCompleted(Allocation->Adapter, Allocation->PagingFenceId))
        return FALSE;
    Allocation->PendingPlacement = FALSE;
    Allocation->PagingFenceId = 0;
    return TRUE;
}

VOID
DxgkPagingAbandonPlacement(
    _Inout_ PDXGKVMM_ALLOCATION Allocation)
{
    if (Allocation == NULL)
        return;
    Allocation->PendingPlacement = FALSE;
    Allocation->PendingSegmentId = 0;
    Allocation->PendingSegmentOffset = 0;
    Allocation->PagingFenceId = 0;
}

/*
 * DxgkPagingAllocationReadyForSubmission
 *
 * Scheduler admission predicate: an allocation whose paging packet has not
 * retired cannot back GPU work yet.
 */
BOOLEAN
DxgkPagingAllocationReadyForSubmission(
    _In_ PDXGKVMM_ALLOCATION Allocation)
{
    if (Allocation == NULL)
        return TRUE;
    if (!Allocation->PendingPlacement)
        return TRUE;
    return DxgkPagingFenceCompleted(Allocation->Adapter, Allocation->PagingFenceId);
}

VOID
DxgkPagingDumpStats(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    ULONG Type;

    if (Adapter == NULL)
        return;
    for (Type = 0; Type < RTL_NUMBER_OF(Adapter->PagingBuildCount); Type++)
    {
        if (Adapter->PagingBuildCount[Type] == 0)
            continue;
        DXGKRNL_ERR("TDR paging type=%lu builds=%ld zero-byte=%ld bytes=%I64d packets=%ld\n",
                    Type, Adapter->PagingBuildCount[Type], Adapter->PagingZeroByteBuildCount[Type],
                    Adapter->PagingBuildBytes[Type], Adapter->PagingPacketCount[Type]);
    }
}


static VOID
DxgkpPagingUnmapApertureBuffer(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_DMA_BUFFER DmaBuffer)
{
    PDXGKRNL_SEGMENT Segment = &((PDXGKRNL_SEGMENT)Adapter->Segments)[DmaBuffer->SegmentId - 1];
    DXGKARG_BUILDPAGINGBUFFER BuildArgs;
    DXGKRNL_PAGING_OP Op;

    RtlZeroMemory(&Op, sizeof(Op));
    Op.Type = DxgkPagingOpUnmapAperture;
    Op.hMiniportDevice = Adapter->PagingSystemDevice->hMiniportDevice;
    Op.DestinationSegmentId = DmaBuffer->SegmentId;
    Op.OffsetInPages = (SIZE_T)(((ULONGLONG)DmaBuffer->SegmentAddress.QuadPart -
                                 (ULONGLONG)Segment->BaseAddress.QuadPart) / PAGE_SIZE);
    Op.NumberOfPages = ROUND_TO_PAGES(DmaBuffer->Capacity) / PAGE_SIZE;
    Op.DummyPage = Segment->DummyPage;
    DmaBuffer->PrivateDataUsed = 0;
    RtlZeroMemory(&BuildArgs, sizeof(BuildArgs));
    DxgkpPagingPrepareBuildBuffer(Adapter, DmaBuffer, DmaBuffer->VirtualAddress, &BuildArgs);
    DxgkpPagingFillBuildArgs(Adapter, &Op, FALSE, &BuildArgs);
    if (Adapter->MiniportDeviceStopped ||
        InterlockedCompareExchange(&Adapter->MiniportCallbacksValid, 0, 0) == 0 ||
        !DxgkAcquireMiniportCallback(Adapter))
    {
        return;
    }
    DxgkEnterSchedulerClass(Adapter);
    (VOID)DXGK_CB_FULL(Adapter, DxgkDdiBuildPagingBuffer)(Adapter->MiniportDeviceContext, &BuildArgs);
    DxgkLeaveSchedulerClass(Adapter);
    DxgkReleaseMiniportCallback(Adapter);
}

static VOID
DxgkpPagingReleaseApertureBuffer(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ PDXGKRNL_DMA_BUFFER DmaBuffer)
{
    DmaBuffer->PagingPoolOwned = FALSE;
    if (DmaBuffer->PagingApertureMdl != NULL)
    {
        IoFreeMdl(DmaBuffer->PagingApertureMdl);
        DmaBuffer->PagingApertureMdl = NULL;
        DxgkVidMmReleaseSegmentRange(Adapter,
                                     DmaBuffer->SegmentId,
                                     (ULONGLONG)(ULONG_PTR)DmaBuffer);
    }
    DmaBuffer->SegmentId = 0;
    DmaBuffer->SegmentAddress = MmGetPhysicalAddress(DmaBuffer->VirtualAddress);
    DxgkFreeDmaBuffer(DmaBuffer);
}

static VOID
DxgkpPagingDrainAperturePool(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ BOOLEAN Unmap)
{
    for (;;)
    {
        PDXGKRNL_DMA_BUFFER PagingBuffer = NULL;
        PLIST_ENTRY Link;
        KIRQL OldIrql;

        KeAcquireSpinLock(&Adapter->PagingBufferPoolLock, &OldIrql);
        for (Link = Adapter->PagingBufferPoolList.Flink;
             Link != &Adapter->PagingBufferPoolList;
             Link = Link->Flink)
        {
            PDXGKRNL_DMA_BUFFER Candidate = CONTAINING_RECORD(Link, DXGKRNL_DMA_BUFFER, CacheListEntry);

            if (Candidate->PagingApertureMdl != NULL)
            {
                RemoveEntryList(Link);
                PagingBuffer = Candidate;
                break;
            }
        }
        KeReleaseSpinLock(&Adapter->PagingBufferPoolLock, OldIrql);
        if (PagingBuffer == NULL)
            break;
        InitializeListHead(&PagingBuffer->CacheListEntry);
        if (Unmap)
            DxgkpPagingUnmapApertureBuffer(Adapter, PagingBuffer);
        DxgkpPagingReleaseApertureBuffer(Adapter, PagingBuffer);
        InterlockedDecrement(&Adapter->PagingAperturePoolCount);
    }
}

VOID
DxgkPagingDiscardAperturePool(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PAGED_CODE();

    if (Adapter == NULL ||
        InterlockedCompareExchange(&Adapter->PagingApertureReady, 0, 0) != 0)
    {
        return;
    }
    DxgkpPagingDrainAperturePool(Adapter, FALSE);
}

static NTSTATUS
DxgkpPagingAddApertureBuffer(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ ULONG SegmentId,
    _In_ ULONG Bytes,
    _Out_opt_ PDXGKRNL_DMA_BUFFER *OutDmaBuffer)
{
    PDXGKRNL_SEGMENT Segment = &((PDXGKRNL_SEGMENT)Adapter->Segments)[SegmentId - 1];
    PDXGKRNL_DMA_BUFFER DmaBuffer;
    DXGKARG_BUILDPAGINGBUFFER BuildArgs;
    DXGKRNL_PAGING_OP Op;
    ULONGLONG Offset = 0;
    PMDL Mdl = NULL;
    ULONG MapBytes;
    NTSTATUS BuildStatus = STATUS_UNSUCCESSFUL;
    NTSTATUS Status;

    Status = DxgkAllocateDmaBufferWithPrivateData(Adapter,
                                                  Bytes,
                                                  DxgkVidMmPagingBufferPrivateDataSize(Adapter),
                                                  &DmaBuffer);
    if (!NT_SUCCESS(Status))
        return Status;
    if (DmaBuffer->BackingKind != DxgkDmaBackingContiguousMemory ||
        ((ULONG_PTR)DmaBuffer->VirtualAddress & (PAGE_SIZE - 1)) != 0)
    {
        DxgkFreeDmaBuffer(DmaBuffer);
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    MapBytes = (ULONG)ROUND_TO_PAGES(DmaBuffer->Capacity);
    Status = DxgkVidMmReserveApertureRange(Adapter,
                                           SegmentId,
                                           DmaBuffer->VirtualAddress,
                                           MapBytes,
                                           PAGE_SIZE,
                                           (ULONGLONG)(ULONG_PTR)DmaBuffer,
                                           &Offset,
                                           &Mdl);
    if (!NT_SUCCESS(Status))
    {
        DxgkFreeDmaBuffer(DmaBuffer);
        return Status;
    }
    DmaBuffer->PagingApertureMdl = Mdl;
    DmaBuffer->SegmentId = SegmentId;
    DmaBuffer->SegmentAddress.QuadPart =
        (LONGLONG)((ULONGLONG)Segment->BaseAddress.QuadPart + Offset);

    RtlZeroMemory(&Op, sizeof(Op));
    Op.Type = DxgkPagingOpMapAperture;
    Op.hMiniportDevice = Adapter->PagingSystemDevice->hMiniportDevice;
    Op.DestinationSegmentId = SegmentId;
    Op.OffsetInPages = (SIZE_T)(Offset / PAGE_SIZE);
    Op.NumberOfPages = MapBytes / PAGE_SIZE;
    Op.SourceMdl = Mdl;
    RtlZeroMemory(&BuildArgs, sizeof(BuildArgs));
    DxgkpPagingPrepareBuildBuffer(Adapter,
                                  DmaBuffer,
                                  DmaBuffer->VirtualAddress,
                                  &BuildArgs);
    DxgkpPagingFillBuildArgs(Adapter, &Op, FALSE, &BuildArgs);
    if (!DxgkAcquireKmdCall(Adapter))
    {
        DxgkpPagingReleaseApertureBuffer(Adapter, DmaBuffer);
        return STATUS_DELETE_PENDING;
    }
    DxgkEnterSchedulerClass(Adapter);
    BuildStatus = DXGK_CB_FULL(Adapter, DxgkDdiBuildPagingBuffer)(Adapter->MiniportDeviceContext, &BuildArgs);
    DxgkLeaveSchedulerClass(Adapter);
    DxgkReleaseKmdCall(Adapter);
    if (!NT_SUCCESS(BuildStatus))
    {
        DxgkpPagingReleaseApertureBuffer(Adapter, DmaBuffer);
        return BuildStatus;
    }
    if (BuildArgs.pDmaBuffer != DmaBuffer->VirtualAddress)
    {
        DxgkpPagingUnmapApertureBuffer(Adapter, DmaBuffer);
        DxgkpPagingReleaseApertureBuffer(Adapter, DmaBuffer);
        return STATUS_NOT_SUPPORTED;
    }

    DmaBuffer->PrivateDataUsed = 0;
    DmaBuffer->PagingPoolOwned = TRUE;
    InterlockedIncrement(&Adapter->PagingAperturePoolCount);
    if (OutDmaBuffer != NULL)
    {
        if (DmaBuffer->PrivateData != NULL)
            RtlZeroMemory(DmaBuffer->PrivateData, DmaBuffer->PrivateDataSize);
        *OutDmaBuffer = DmaBuffer;
        return STATUS_SUCCESS;
    }
    DxgkFreeDmaBuffer(DmaBuffer);
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkPagingInitializeAperturePool(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    PDXGKRNL_SEGMENT Segments;
    PDXGKRNL_SEGMENT Segment;
    ULONG SegmentId;
    ULONG Bytes;
    ULONG Index;
    NTSTATUS Status;

    PAGED_CODE();

    Segments = (PDXGKRNL_SEGMENT)Adapter->Segments;
    if (Segments == NULL || Adapter->SegmentCount == 0 ||
        Adapter->GpuMmuCapsValid ||
        Adapter->PagingSystemDevice == NULL ||
        Adapter->PagingSystemContext == NULL ||
        DXGK_CB_FULL(Adapter, DxgkDdiBuildPagingBuffer) == NULL ||
        InterlockedCompareExchange(&Adapter->PagingVirtualReady, 0, 0) != 0 ||
        InterlockedCompareExchange(&Adapter->PagingApertureReady, 0, 0) != 0)
    {
        return STATUS_SUCCESS;
    }
    SegmentId = Segments[0].PagingBufferSegmentId;
    if (SegmentId == 0 || SegmentId > Adapter->SegmentCount)
        return STATUS_SUCCESS;
    Segment = &Segments[SegmentId - 1];
    if (!Segment->Flags.Aperture && !Segment->Flags.Agp)
        return STATUS_SUCCESS;

    DxgkpPagingDrainAperturePool(Adapter, FALSE);
    Bytes = DxgkpPagingBufferBytes(Adapter);
    for (Index = 0; Index < DXGKP_PAGING_APERTURE_BUFFERS; ++Index)
    {
        Status = DxgkpPagingAddApertureBuffer(Adapter, SegmentId, Bytes, NULL);
        if (!NT_SUCCESS(Status))
        {
            DxgkpPagingDrainAperturePool(Adapter, TRUE);
            DXGKRNL_WARN("DxgkPaging: aperture segment %lu paging buffers unavailable 0x%08lX; using system memory\n",
                         SegmentId, Status);
            return STATUS_SUCCESS;
        }
    }
    InterlockedExchange(&Adapter->PagingApertureReady, 1);
    DXGKRNL_TRACE("DxgkPaging: %lu paging buffers of 0x%lx bytes in aperture segment %lu\n",
                  (ULONG)DXGKP_PAGING_APERTURE_BUFFERS, Bytes, SegmentId);
    return STATUS_SUCCESS;
}

VOID
DxgkPagingReleaseAperturePool(
    _In_ PDXGKRNL_ADAPTER Adapter)
{
    LARGE_INTEGER Timeout;
    ULONG Waits;

    PAGED_CODE();

    if (Adapter == NULL ||
        InterlockedExchange(&Adapter->PagingApertureReady, 0) == 0)
    {
        return;
    }
    Timeout.QuadPart = -10000LL * 100;
    for (Waits = 0;; ++Waits)
    {
        DxgkpPagingDrainAperturePool(Adapter, TRUE);
        if (InterlockedCompareExchange(&Adapter->PagingAperturePoolCount, 0, 0) <= 0 ||
            Waits >= 50)
        {
            break;
        }
        (VOID)KeWaitForSingleObject(&Adapter->PagingBufferPoolEvent, Executive, KernelMode, FALSE, &Timeout);
    }
    if (InterlockedCompareExchange(&Adapter->PagingAperturePoolCount, 0, 0) > 0)
    {
        DXGKRNL_WARN("DxgkPaging: %ld aperture paging buffers still in flight at release\n",
                     Adapter->PagingAperturePoolCount);
    }
}

/* EOF */
