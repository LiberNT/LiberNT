/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A paging packet counts as finished only when its own node is past it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include "drivers/directx/dxgkrnl/paging.c"
#include <hostrt.h>

#define RENDER_NODE 0
#define PAGING_NODE 3
#define PAGING_FENCE 95
#define RENDER_FENCE 100

static DXGKRNL_ADAPTER Adapter;
static ULONG Pumps;

VOID
NTAPI
DxgkRetireCompletedDmaBuffers(_In_ PDXGKRNL_ADAPTER CallAdapter)
{
    HOST_CHECK(CallAdapter == &Adapter);
    KeSetEvent(&Adapter.FenceProgressEvent, 0, FALSE);
    if (++Pumps == 2)
        Adapter.NodeLastTerminalFenceId[PAGING_NODE] = PAGING_FENCE;
}

static VOID
Finished(ULONG RenderFence, ULONG PagingFence)
{
    Adapter.NodeLastCompletedFenceId[RENDER_NODE] = RenderFence;
    Adapter.NodeLastTerminalFenceId[RENDER_NODE] = RenderFence;
    Adapter.NodeLastCompletedFenceId[PAGING_NODE] = PagingFence;
    Adapter.NodeLastTerminalFenceId[PAGING_NODE] = PagingFence;
    Adapter.LastCompletedSubmissionFenceId = (LONG)(RenderFence - PagingFence) > 0 ? RenderFence : PagingFence;
}

int main(void)
{
    Adapter.NodeCount = PAGING_NODE + 1;
    Adapter.PhysicalAdapterCapsValid = TRUE;
    Adapter.PhysicalAdapterCaps.PagingNodeIndex = PAGING_NODE;
    KeInitializeEvent(&Adapter.FenceProgressEvent, NotificationEvent, FALSE);

    Finished(RENDER_FENCE, PAGING_FENCE - 1);
    HOST_CHECK_MSG(!DxgkPagingFenceCompleted(&Adapter, PAGING_FENCE), "later work of another node finishes a running paging packet");
    Finished(RENDER_FENCE, 0);
    HOST_CHECK_MSG(!DxgkPagingFenceCompleted(&Adapter, PAGING_FENCE), "work of another node finishes the first paging packet");
    Finished(PAGING_FENCE - 1, PAGING_FENCE);
    HOST_CHECK_MSG(DxgkPagingFenceCompleted(&Adapter, PAGING_FENCE), "a finished paging packet waits for another node");
    Finished(RENDER_FENCE, PAGING_FENCE - 1);
    Adapter.NodeLastTerminalFenceId[PAGING_NODE] = PAGING_FENCE;
    HOST_CHECK_MSG(DxgkPagingFenceCompleted(&Adapter, PAGING_FENCE), "a paging packet aborted by a reset is still running");
    Finished(0xFFFFFFF0, 5);
    HOST_CHECK_MSG(DxgkPagingFenceCompleted(&Adapter, 0xFFFFFFFE), "a finished paging packet from before the fence wrapped is still running");
    Finished(RENDER_FENCE, PAGING_FENCE);
    Adapter.NodeLastTerminalFenceId[PAGING_NODE] = 0;
    HOST_CHECK_MSG(DxgkPagingFenceCompleted(&Adapter, PAGING_FENCE), "an adapter reset makes a finished paging packet run again");
    HOST_CHECK(DxgkPagingFenceCompleted(&Adapter, 0));

    Finished(RENDER_FENCE, PAGING_FENCE - 1);
    HOST_CHECK(DxgkPagingWaitForFence(&Adapter, PAGING_FENCE, MAXULONG) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Pumps == 2, "the wait ends after %u looks, before the paging node reaches the packet", (unsigned)Pumps);
    return HOST_CHECK_DONE();
}
