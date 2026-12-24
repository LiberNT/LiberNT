/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Paging work done for a device survives the failure of that device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include "drivers/directx/dxgkrnl/vidsch.c"
#include <hostrt.h>

#define PACKET_FENCE 7

DPT_BANK g_DxgPresentTrace;
volatile LONG64 DxgkDiagGlobalSequence;
static DXGKRNL_ADAPTER Adapter;
static VIDSCH_CONTEXT Scheduler;
static VIDSCH_ENGINE Engine;
static DXGKRNL_DEVICE Device;
static VIDSCH_DMA_PACKET Packets[6];
static PVIDSCH_DMA_PACKET Packet;
static ULONGLONG AdmittedOwner;
static BOOLEAN Retired;

BOOLEAN NTAPI DxgkAcquireKmdCall(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; return TRUE; }
VOID NTAPI DxgkReleaseKmdCall(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID NTAPI DxgkRetireCompletedDmaBuffers(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID DxgkDeviceWorkComplete(_Inout_opt_ PDXGKRNL_DEVICE_WORK Work) { HOST_CHECK(Work == NULL); }
VOID NTAPI DxgkContextOrderCompletePacket(_Inout_ struct _VIDSCH_DMA_PACKET *Completed, _In_ NTSTATUS Status) { HOST_CHECK(Completed == Packet && Status == STATUS_SUCCESS); }

static NTSTATUS NTAPI AdmitPacket(DXGMMS2_SCHEDULER_HANDLE Handle, const DXGMMS2_SCHEDULER_ADMIT_INFO_V1 *Info, PULONG FenceId)
{
    (void)Handle;
    HOST_CHECK(Info->PacketCookie == (ULONGLONG)(ULONG_PTR)Packet);
    AdmittedOwner = Info->OwnerCookie;
    *FenceId = Info->SubmissionFenceId;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI DrainRetirements(DXGMMS2_SCHEDULER_HANDLE Handle, DXGMMS2_SCHEDULER_RETIREMENT_V1 *Records, ULONG Capacity, PULONG Count)
{
    (void)Handle;
    HOST_CHECK(Capacity != 0);
    *Count = 0;
    if (Retired)
        return STATUS_SUCCESS;
    Retired = TRUE;
    RtlZeroMemory(&Records[0], sizeof(Records[0]));
    Records[0].PacketCookie = (ULONGLONG)(ULONG_PTR)Packet;
    Records[0].OwnerCookie = AdmittedOwner;
    Records[0].SubmissionFenceId = PACKET_FENCE;
    Records[0].Reason = Dxgmms2RetireCompleted;
    *Count = 1;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI QueryEngine(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, DXGMMS2_SCHEDULER_ENGINE_STATUS_V1 *Status)
{
    (void)Handle; (void)EngineOrdinal;
    Status->State = Dxgmms2EngineIdle;
    Status->PendingPacketCount = 0;
    return STATUS_SUCCESS;
}

static VOID
RunPacket(PCSTR Name, ULONG SubmitFlags, LONG FailedState, BOOLEAN Survives)
{
    ULONG FenceId;

    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    HOST_CHECK(Packet < &Packets[RTL_NUMBER_OF(Packets)]);
    InitializeListHead(&Packet->ActiveEngineEntry);
    Packet->OwnerEngine = &Engine;
    Packet->Device = &Device;
    Packet->SubmitFlags = SubmitFlags;
    Packet->SubmissionFenceId = PACKET_FENCE;
    Packet->ReferenceCount = 2;
    Retired = FALSE;
    AdmittedOwner = ~0ULL;

    HOST_CHECK(VidSchpAdmitPacket(&Adapter, Packet, 0, &FenceId) == STATUS_SUCCESS);
    HOST_CHECK_MSG((AdmittedOwner == (ULONGLONG)(ULONG_PTR)&Device) == !Survives,
                   "%s: cancelling the device %s it", Name, Survives ? "takes" : "misses");

    Device.ExecutionState = FailedState;
    (VOID)VidSchpDrainRetirements(&Adapter);
    HOST_CHECK(Retired);
    HOST_CHECK_MSG((Packet->FaultCleanupQueued == 0) == Survives,
                   "%s: completed work of a device in state %ld ends as %s", Name, FailedState, Survives ? "failed" : "done");
    HOST_CHECK_MSG(Packet->ReferenceCount == (Survives ? 1 : 2), "%s: %ld references left", Name, Packet->ReferenceCount);
    Packet++;
}

int main(void)
{
    static const LONG States[] =
    {
        D3DKMT_DEVICEEXECUTION_HUNG,
        D3DKMT_DEVICEEXECUTION_ERROR_DMAFAULT,
        D3DKMT_DEVICEEXECUTION_ERROR_DMAPAGEFAULT,
    };
    ULONG Index;

    Adapter.VidSchContext = &Scheduler;
    Adapter.Mms2SchedulerValid = 1;
    Adapter.Mms2SchedulerInterface.AdmitPacket = AdmitPacket;
    Adapter.Mms2SchedulerInterface.DrainRetirements = DrainRetirements;
    Adapter.Mms2SchedulerInterface.QueryEngineStatus = QueryEngine;
    Engine.Adapter = &Adapter;
    Engine.Scheduler = &Scheduler;
    KeInitializeSpinLock(&Engine.QueueLock);
    InitializeListHead(&Engine.ActivePacketList);
    Scheduler.Engines = &Engine;
    Scheduler.EngineCount = 1;
    Scheduler.Initialized = TRUE;
    Scheduler.LifecycleState = VidSchSchedulerRunning;
    ExInitializeFastMutex(&Scheduler.LifecycleMutex);
    Device.Adapter = &Adapter;
    Packet = Packets;

    for (Index = 0; Index < RTL_NUMBER_OF(States); Index++)
    {
        RunPacket("paging", VIDSCH_SUBMITFLAG_PAGING, States[Index], TRUE);
        RunPacket("rendering", 0, States[Index], FALSE);
    }
    return HOST_CHECK_DONE();
}
