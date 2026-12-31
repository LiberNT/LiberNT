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
#define WAIT_MS 30
#define LOOK_MS 10

static DXGKRNL_ADAPTER Adapter;
static ULONG Pumps;
static ULONG FinishingPump;
static ULONG TimeoutMessages;

ULONG
vDbgPrintEx(ULONG ComponentId, ULONG Level, PCSTR Format, va_list ap)
{
    if (strstr(Format, "the GPU did not finish paging fence") != NULL)
        ++TimeoutMessages;
    return 0;
}

/* Every wait lasts as long as it was asked to */
NTSTATUS
NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Object == &Adapter.FenceProgressEvent && Timeout != NULL && Timeout->QuadPart == -(LOOK_MS * 10000LL));
    HostSetInterruptTime(KeQueryInterruptTime() + LOOK_MS * 10000);
    return STATUS_TIMEOUT;
}

VOID
NTAPI
DxgkRetireCompletedDmaBuffers(_In_ PDXGKRNL_ADAPTER CallAdapter)
{
    HOST_CHECK(CallAdapter == &Adapter);
    KeSetEvent(&Adapter.FenceProgressEvent, 0, FALSE);
    if (++Pumps == FinishingPump)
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

static VOID
CheckWait(PCSTR Case, ULONG Finishing, ULONG TimeoutMs, NTSTATUS Expected, ULONG ExpectedPumps, ULONG ExpectedMessages)
{
    ULONGLONG Start = KeQueryInterruptTime();
    ULONG ElapsedMs;
    NTSTATUS Status;

    Finished(RENDER_FENCE, PAGING_FENCE - 1);
    Pumps = 0;
    TimeoutMessages = 0;
    FinishingPump = Finishing;
    Status = DxgkPagingWaitForFence(&Adapter, PAGING_FENCE, TimeoutMs);
    ElapsedMs = (ULONG)((KeQueryInterruptTime() - Start) / 10000);
    HOST_CHECK_MSG(Status == Expected, "%s: the wait returns 0x%08x", Case, (unsigned)Status);
    HOST_CHECK_MSG(Pumps == ExpectedPumps && ElapsedMs == (ExpectedPumps - 1) * LOOK_MS, "%s: the wait ends after %u looks and %u ms", Case,
                   (unsigned)Pumps, (unsigned)ElapsedMs);
    HOST_CHECK_MSG(TimeoutMessages == ExpectedMessages, "%s: the log blames the GPU %u times", Case, (unsigned)TimeoutMessages);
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

    CheckWait("finished during the wait", 2, MAXULONG, STATUS_SUCCESS, 2, 0);
    CheckWait("finished at the last look", 1 + WAIT_MS / LOOK_MS, WAIT_MS, STATUS_SUCCESS, 1 + WAIT_MS / LOOK_MS, 0);
    CheckWait("never finished", 0, WAIT_MS, STATUS_IO_TIMEOUT, 1 + WAIT_MS / LOOK_MS, 1);
    return HOST_CHECK_DONE();
}
