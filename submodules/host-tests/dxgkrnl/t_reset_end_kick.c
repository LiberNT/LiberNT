/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The end of an engine or adapter reset restarts every engine, so work that waited for it runs
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/adapter.c"
#include <hostrt.h>

static DXGKRNL_ADAPTER Adapter;
static ULONG QueuedKicks;

VOID
ExQueueWorkItem(
    PWORK_QUEUE_ITEM WorkItem,
    WORK_QUEUE_TYPE QueueType)
{
    (void)QueueType;
    HOST_CHECK_MSG(WorkItem == &Adapter.SchedulerClassKickWorkItem, "only the engine kick is queued");
    QueuedKicks++;
}

VOID DxgkVidMmKickDeferredDestroyBatches(PDXGKRNL_ADAPTER CallAdapter) { HOST_CHECK(CallAdapter == &Adapter); }

static VOID
Setup(VOID)
{
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    KeInitializeMutex(&Adapter.KmdExclusiveMutex, 0);
    Adapter.KmdExclusiveMutex.Header.SignalState = 0;
    Adapter.KmdExclusiveOwnerThread = PsGetCurrentThread();
    Adapter.KmdCallsBlocked = 1;
    QueuedKicks = 0;
}

int
main(void)
{
    Setup();
    DxgkEndKmdExclusive(&Adapter, TRUE);
    HOST_CHECK(Adapter.KmdCallsBlocked == 0);
    HOST_CHECK_MSG(QueuedKicks == 1, "the end of a reset restarts the engines");
    HOST_CHECK_MSG(Adapter.SchedulerClassKickQueued == 1, "the restart is queued once");

    Setup();
    DxgkEndKmdExclusive(&Adapter, FALSE);
    HOST_CHECK(Adapter.KmdCallsBlocked == 1);
    HOST_CHECK_MSG(QueuedKicks == 0, "engines stay idle while driver calls stay blocked");

    Setup();
    Adapter.DeviceFailed = 1;
    DxgkEndKmdExclusive(&Adapter, TRUE);
    HOST_CHECK(Adapter.KmdCallsBlocked == 1);
    HOST_CHECK_MSG(QueuedKicks == 0, "a failed adapter's engines are not restarted");

    Setup();
    Adapter.RundownStarted = 1;
    DxgkEndKmdExclusive(&Adapter, TRUE);
    HOST_CHECK_MSG(QueuedKicks == 0, "an adapter being removed is not restarted");
    return HOST_CHECK_DONE();
}
