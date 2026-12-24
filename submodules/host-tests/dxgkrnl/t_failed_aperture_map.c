/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A paging request that fails leaves no aperture pages mapped in the driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include "drivers/directx/dxgkrnl/paging.c"
#include "drivers/directx/dxgkrnl/paging_core.c"
#include <hostrt.h>

#define APERTURE_PAGES 8
#define MAP_BYTES 64

DPT_BANK g_DxgPresentTrace;
volatile LONG64 DxgkDiagGlobalSequence;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DXGKRNL_CONTEXT PagingContext;
static DXGKRNL_SEGMENT Segment;
static DXGKRNL_DMA_BUFFER DmaBuffers[2];
static UCHAR Commands[2][2 * PAGE_SIZE];
static ULONG Mapped[APERTURE_PAGES];
static ULONG FirstCapacity, Allocations, Submissions, Unmaps, BuffersHeld, RefusedSubmission;
static SIZE_T RefusedPage;
static BOOLEAN EmitsCommands, TwoPasses, BufferHeld[2];

BOOLEAN NTAPI DxgkAcquireKmdCall(_In_ PDXGKRNL_ADAPTER CallAdapter) { return CallAdapter == &Adapter; }
VOID NTAPI DxgkReleaseKmdCall(_In_ PDXGKRNL_ADAPTER CallAdapter) { HOST_CHECK(CallAdapter == &Adapter); }

VOID NTAPI DxgkEnterSchedulerClass(_In_ PDXGKRNL_ADAPTER CallAdapter) { HOST_CHECK(CallAdapter == &Adapter); }
VOID NTAPI DxgkLeaveSchedulerClass(_In_ PDXGKRNL_ADAPTER CallAdapter) { HOST_CHECK(CallAdapter == &Adapter); }
ULONG DxgkVidMmPagingBufferPrivateDataSize(_In_ PDXGKRNL_ADAPTER CallAdapter) { HOST_CHECK(CallAdapter == &Adapter); return 0; }

VOID
DxgkVidMmNoteApertureOp(PDXGKRNL_ADAPTER CallAdapter, BOOLEAN Map, ULONG SegmentId, ULONGLONG OffsetInPages,
                        ULONGLONG Pages, HANDLE hAllocation, PVOID Allocation)
{
    (void)CallAdapter; (void)Map; (void)SegmentId; (void)OffsetInPages; (void)Pages; (void)hAllocation; (void)Allocation;
}

VOID NTAPI DxgkRetireCompletedDmaBuffers(_In_ PDXGKRNL_ADAPTER CallAdapter)
{
    HOST_CHECK(CallAdapter == &Adapter && Unmaps == 0);
    Adapter.LastCompletedSubmissionFenceId = Submissions;
    Adapter.NodeLastCompletedFenceId[DxgkpPagingNode(&Adapter, 0)] = Submissions;
}

NTSTATUS
DxgkAllocateDmaBufferWithPrivateData(PDXGKRNL_ADAPTER CallAdapter, ULONG Bytes, ULONG PrivateBytes, PDXGKRNL_DMA_BUFFER *Out)
{
    const ULONG Index = BufferHeld[0] ? 1 : 0;

    (void)CallAdapter; (void)Bytes; (void)PrivateBytes;
    HOST_CHECK(!BufferHeld[Index]);
    BufferHeld[Index] = TRUE;
    BuffersHeld++;
    RtlZeroMemory(&DmaBuffers[Index], sizeof(DmaBuffers[Index]));
    DmaBuffers[Index].VirtualAddress = Commands[Index];
    DmaBuffers[Index].Capacity = Allocations++ == 0 ? FirstCapacity : sizeof(Commands[Index]);
    *Out = &DmaBuffers[Index];
    return STATUS_SUCCESS;
}

VOID NTAPI DxgkFreeDmaBuffer(PDXGKRNL_DMA_BUFFER Buffer)
{
    const SIZE_T Index = Buffer - DmaBuffers;

    HOST_CHECK(Index < RTL_NUMBER_OF(DmaBuffers) && BufferHeld[Index]);
    BufferHeld[Index] = FALSE;
    BuffersHeld--;
}

NTSTATUS
VidSchSubmitCommandTracked(PDXGKRNL_ADAPTER CallAdapter, ULONG Node, ULONG Engine, PDXGKRNL_DMA_BUFFER Buffer,
                           const VOID *PrivateData, ULONG PrivateDataSize, const DXGK_ALLOCATIONLIST *AllocationList,
                           ULONG AllocationCount, const D3DDDI_PATCHLOCATIONLIST *Patches, ULONG PatchCount,
                           HANDLE MiniportDevice, HANDLE MiniportContext, LONG Priority,
                           const DXGKRNL_TRACK_DMA_ARGS *Track, ULONG Flags, ULONG Source, PULONG FenceId)
{
    (void)CallAdapter; (void)Node; (void)Engine; (void)PrivateData; (void)PrivateDataSize; (void)AllocationList;
    (void)AllocationCount; (void)Patches; (void)PatchCount; (void)MiniportDevice; (void)MiniportContext;
    (void)Priority; (void)Track; (void)Flags; (void)Source;
    if (Submissions + 1 == RefusedSubmission)
        return STATUS_INSUFFICIENT_RESOURCES;
    DxgkFreeDmaBuffer(Buffer);
    *FenceId = ++Submissions;
    return STATUS_SUCCESS;
}

/* The driver configures the aperture while it builds the packet, as DxgkDdiBuildPagingBuffer allows */
static NTSTATUS APIENTRY BuildPagingBuffer(HANDLE Context, DXGKARG_BUILDPAGINGBUFFER *Args)
{
    const BOOLEAN Map = Args->Operation == DXGK_OPERATION_MAP_APERTURE_SEGMENT;
    SIZE_T Page, Count, Index;

    HOST_CHECK(Context == &Miniport);
    HOST_CHECK(Map || Args->Operation == DXGK_OPERATION_UNMAP_APERTURE_SEGMENT);
    Page = Map ? Args->MapApertureSegment.OffsetInPages : Args->UnmapApertureSegment.OffsetInPages;
    Count = Map ? Args->MapApertureSegment.NumberOfPages : Args->UnmapApertureSegment.NumberOfPages;
    HOST_CHECK(Page + Count <= APERTURE_PAGES);
    if (Map && Page == RefusedPage)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (Args->pDmaBuffer != NULL && EmitsCommands)
    {
        if (Args->DmaSize < MAP_BYTES)
            return STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
        Args->pDmaBuffer = (PUCHAR)Args->pDmaBuffer + MAP_BYTES;
    }
    if (TwoPasses && Map && Args->MultipassOffset == 0)
    {
        Args->MultipassOffset = 1;
        return STATUS_GRAPHICS_INSUFFICIENT_DMA_BUFFER;
    }
    if (!Map)
    {
        Unmaps++;
        HOST_CHECK(Args->UnmapApertureSegment.SegmentId == 1);
        HOST_CHECK(Args->UnmapApertureSegment.DummyPage.QuadPart == Segment.DummyPage.QuadPart);
    }
    for (Index = Page; Index < Page + Count; Index++)
    {
        HOST_CHECK_MSG(Mapped[Index] == (Map ? 0u : 1u), "page %u is %s while mapped %u times", (unsigned)Index,
                       Map ? "mapped" : "unmapped", (unsigned)Mapped[Index]);
        Mapped[Index] = Map ? Mapped[Index] + 1 : 0;
    }
    return STATUS_SUCCESS;
}

static ULONG MappedPages(void)
{
    ULONG Index, Total = 0;

    for (Index = 0; Index < APERTURE_PAGES; Index++)
        Total += Mapped[Index];
    return Total;
}

static void Reset(void)
{
    RtlZeroMemory(Mapped, sizeof(Mapped));
    FirstCapacity = sizeof(Commands);
    Allocations = Submissions = Unmaps = 0;
    RefusedPage = MAXULONG;
    EmitsCommands = TRUE;
    TwoPasses = FALSE;
    RefusedSubmission = 0;
    Adapter.LastCompletedSubmissionFenceId = 0;
    Adapter.NodeLastCompletedFenceId[DxgkpPagingNode(&Adapter, 0)] = 0;
    HOST_CHECK(BuffersHeld == 0);
}

static NTSTATUS Run(BOOLEAN Batch, const DXGKRNL_PAGING_OP *Ops, ULONG Count)
{
    ULONG FenceId;
    BOOLEAN Queued;

    if (!Batch)
        return DxgkPagingExecute(&Adapter, NULL, Ops, 0, 0, &FenceId);
    return DxgkPagingExecuteBatch(&Adapter, NULL, Ops, Count, NULL, 0, 0, 0, NULL, &FenceId, &Queued);
}

int main(void)
{
    static MDL Mdl;
    DXGKRNL_PAGING_OP Ops[2];
    ULONG Index;
    BOOLEAN Batch;

    Miniport.InitData.s.DxgkDdiBuildPagingBuffer = BuildPagingBuffer;
    Adapter.MiniportContext = &Miniport;
    Adapter.MiniportDeviceContext = &Miniport;
    PagingContext.hMiniportContext = &PagingContext;
    Adapter.PagingSystemContext = &PagingContext;
    Segment.SegmentId = 1;
    Segment.DummyPage.QuadPart = 0x5000;
    Adapter.Segments = &Segment;
    Adapter.SegmentCount = 1;
    Adapter.NodeCount = 1;
    RtlZeroMemory(Ops, sizeof(Ops));
    for (Index = 0; Index < RTL_NUMBER_OF(Ops); Index++)
    {
        Ops[Index].Type = DxgkPagingOpMapAperture;
        Ops[Index].DestinationSegmentId = 1;
        Ops[Index].OffsetInPages = Index * 4;
        Ops[Index].NumberOfPages = 3;
        Ops[Index].SourceMdl = &Mdl;
    }

    for (Batch = FALSE; Batch <= TRUE; Batch++)
    {
        Reset();
        HOST_CHECK(Run(Batch, Ops, 1) == STATUS_SUCCESS);
        HOST_CHECK(Submissions == 1 && Unmaps == 0 && MappedPages() == 3);

        Reset();
        EmitsCommands = FALSE;
        HOST_CHECK(Run(Batch, Ops, 1) == STATUS_SUCCESS);
        HOST_CHECK(Submissions == 0 && Unmaps == 0 && MappedPages() == 3);

        Reset();
        RefusedSubmission = 1;
        HOST_CHECK(Run(Batch, Ops, 1) == STATUS_INSUFFICIENT_RESOURCES);
        HOST_CHECK(Submissions == 0);
        HOST_CHECK_MSG(MappedPages() == 0, "%s: %u pages stay mapped after a refused submission",
                       Batch ? "batch" : "single", (unsigned)MappedPages());
        RefusedSubmission = 0;
        HOST_CHECK(Run(Batch, Ops, 1) == STATUS_SUCCESS);
        HOST_CHECK(MappedPages() == 3);

        Reset();
        RefusedPage = Ops[0].OffsetInPages;
        HOST_CHECK(Run(Batch, Ops, 1) == STATUS_INSUFFICIENT_RESOURCES);
        HOST_CHECK(Submissions == 0 && Unmaps == 0 && MappedPages() == 0);
    }

    Reset();
    HOST_CHECK(Run(TRUE, Ops, 2) == STATUS_SUCCESS);
    HOST_CHECK(Submissions == 1 && Unmaps == 0 && MappedPages() == 6);

    Reset();
    RefusedSubmission = 1;
    HOST_CHECK(Run(TRUE, Ops, 2) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK_MSG(MappedPages() == 0, "%u pages of two maps stay mapped", (unsigned)MappedPages());

    Reset();
    RefusedPage = Ops[1].OffsetInPages;
    HOST_CHECK(Run(TRUE, Ops, 2) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK_MSG(MappedPages() == 0, "%u pages stay mapped when a later map is refused", (unsigned)MappedPages());

    Reset();
    FirstCapacity = MAP_BYTES;
    HOST_CHECK(Run(TRUE, Ops, 2) == STATUS_SUCCESS);
    HOST_CHECK(Allocations == 2 && Submissions == 1);
    HOST_CHECK_MSG(MappedPages() == 6, "a larger buffer leaves %u pages mapped", (unsigned)MappedPages());

    Reset();
    TwoPasses = TRUE;
    HOST_CHECK(Run(FALSE, Ops, 1) == STATUS_SUCCESS);
    HOST_CHECK(Submissions == 2 && Unmaps == 0 && MappedPages() == 3);

    Reset();
    TwoPasses = TRUE;
    RefusedSubmission = 2;
    HOST_CHECK(Run(FALSE, Ops, 1) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(Submissions == 1);
    HOST_CHECK_MSG(MappedPages() == 0, "%u pages stay mapped when the second packet is refused", (unsigned)MappedPages());
    HOST_CHECK_MSG(Adapter.LastCompletedSubmissionFenceId == 1, "the pages are unmapped before the first packet ran");
    HOST_CHECK(BuffersHeld == 0);
    return HOST_CHECK_DONE();
}
