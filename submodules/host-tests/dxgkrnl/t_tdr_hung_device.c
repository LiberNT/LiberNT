/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A GPU timeout names the device whose scheduler packet hung
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/adapter.c"
#include <hostrt.h>

static DXGKRNL_ADAPTER Adapter;
static VIDSCH_CONTEXT Scheduler;
static VIDSCH_ENGINE Engines[12];
static VIDSCH_DMA_PACKET Packets[3];
static DXGKRNL_DEVICE Devices[3];
static LONG References[3];

BOOLEAN DxgkReferenceDevice(PDXGKRNL_DEVICE Device)
{
    ULONG Index = (ULONG)(Device - Devices);

    HOST_CHECK(Index < RTL_NUMBER_OF(Devices));
    References[Index]++;
    return TRUE;
}

static VOID Queue(ULONG Index, ULONG EngineIndex, ULONG Fence)
{
    PVIDSCH_DMA_PACKET Packet = &Packets[Index];

    Packet->NodeOrdinal = EngineIndex;
    Packet->EngineOrdinal = 0;
    Packet->SubmissionFenceId = Fence;
    Packet->VirtualAddressing = TRUE;
    Packet->Device = &Devices[Index];
    Packet->OwnerEngine = &Engines[EngineIndex];
    InsertTailList(&Engines[EngineIndex].ActivePacketList, &Packet->ActiveEngineEntry);
}

int main(void)
{
    PDXGKRNL_DEVICE Device;
    ULONG Index;

    InitializeListHead(&Adapter.SubmitDmaListHead);
    KeInitializeSpinLock(&Adapter.SubmitDmaLock);
    for (Index = 0; Index < RTL_NUMBER_OF(Engines); Index++)
    {
        KeInitializeSpinLock(&Engines[Index].QueueLock);
        InitializeListHead(&Engines[Index].ActivePacketList);
    }
    Scheduler.Adapter = &Adapter;
    Scheduler.Engines = Engines;
    Scheduler.EngineCount = RTL_NUMBER_OF(Engines);
    Scheduler.Initialized = TRUE;
    Adapter.VidSchContext = &Scheduler;
    Adapter.NodeCount = RTL_NUMBER_OF(Engines);

    Queue(0, 0, 186013);
    Queue(1, 9, 185937);
    Queue(2, 9, 185944);

    Device = DxgkpReferenceTimedOutDevice(&Adapter, 9, 185944);
    HOST_CHECK_MSG(Device == &Devices[2], "the hung compute packet named device %p instead of %p", Device, &Devices[2]);
    HOST_CHECK_MSG(References[2] == 1, "the hung device was referenced %ld times", (long)References[2]);
    HOST_CHECK_MSG(References[0] == 0 && References[1] == 0, "another device was referenced");

    Device = DxgkpReferenceTimedOutDevice(&Adapter, 0, 186013);
    HOST_CHECK_MSG(Device == &Devices[0], "the hung 3D packet named device %p instead of %p", Device, &Devices[0]);
    HOST_CHECK(References[0] == 1);

    Device = DxgkpReferenceTimedOutDevice(&Adapter, 9, 185945);
    HOST_CHECK_MSG(Device == NULL, "a fence no packet carries named device %p", Device);
    HOST_CHECK(References[0] == 1 && References[1] == 0 && References[2] == 1);
    return HOST_CHECK_DONE();
}
