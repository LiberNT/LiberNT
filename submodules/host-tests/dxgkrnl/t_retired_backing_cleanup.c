/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Memory that late paging work can write is looked at when work ends, and freed early only once the driver has stopped
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/adapter.c"
#include <hostrt.h>

static DXGKRNL_ADAPTER Adapter;
static ULONG Cleanups, Forced;

VOID
DxgkVidMmReapRetiredBackings(PDXGKRNL_ADAPTER CallAdapter, BOOLEAN Force)
{
    HOST_CHECK(CallAdapter == &Adapter);
    Cleanups++;
    if (Force)
        Forced++;
}

static VOID
Setup(VOID)
{
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    KeInitializeSpinLock(&Adapter.SubmitDmaLock);
    InitializeListHead(&Adapter.SubmitDmaListHead);
    InitializeListHead(&Adapter.SubmitDmaRetireListHead);
    InitializeListHead(&Adapter.DmaBufferDestroyListHead);
    KeInitializeEvent(&Adapter.SubmitDmaRetireDrainedEvent, NotificationEvent, TRUE);
    Adapter.State = DxgkAdapterStateStarted;
    Cleanups = Forced = 0;
}

int
main(void)
{
    Setup();
    Adapter.SubmitDmaRetireWorkQueued = 1;
    Adapter.SubmitDmaRetireActiveWorkers = 1;
    KeClearEvent(&Adapter.SubmitDmaRetireDrainedEvent);
    DxgkpRetireSubmittedDmaBuffersWorker(&Adapter);
    HOST_CHECK(Adapter.SubmitDmaRetireActiveWorkers == 0 && Adapter.SubmitDmaRetireWorkQueued == 0);
    HOST_CHECK_MSG(Cleanups == 1 && Forced == 0, "finished work: %u cleanups, %u forced", (unsigned)Cleanups, (unsigned)Forced);

    Setup();
    DxgkReleaseTrackedDmaBuffers(&Adapter, TRUE);
    HOST_CHECK_MSG(Cleanups == 1 && Forced == 0, "a running driver: %u cleanups, %u forced", (unsigned)Cleanups, (unsigned)Forced);

    Setup();
    Adapter.MiniportDeviceStopped = TRUE;
    DxgkReleaseTrackedDmaBuffers(&Adapter, FALSE);
    HOST_CHECK_MSG(Cleanups == 1 && Forced == 1, "a stopped driver: %u cleanups, %u forced", (unsigned)Cleanups, (unsigned)Forced);
    return HOST_CHECK_DONE();
}
