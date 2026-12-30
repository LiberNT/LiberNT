/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A GPU that needs an idle address space for page-table updates gets none of the process's work meanwhile
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include "drivers/directx/dxgkrnl/vidsch.c"
#include <hostrt.h>

#define NODE_COUNT 2

DPT_BANK g_DxgPresentTrace;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static VIDSCH_CONTEXT Scheduler;
static VIDSCH_ENGINE Engines[NODE_COUNT];
static DXGKRNL_PROCESS Process;
static DXGKRNL_PROCESS OtherProcess;
static DXGKRNL_DEVICE Device;
static DXGKRNL_DEVICE OtherDevice;
static VIDSCH_DMA_PACKET Packet;
static DXGKRNL_CONTEXT Context;
static DXGKRNL_CONTEXT OtherContext;
static VIDSCH_DMA_PACKET Running;
static ULONG Claims;
static ULONG ReadyMarks;
static ULONG Wakes;
static ULONG Kicks;
static ULONG Delays;
static BOOLEAN CompleteOnDelay;
static BOOLEAN FinishDispatchOnDelay;

BOOLEAN NTAPI DxgkAcquireKmdCall(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; return TRUE; }
VOID NTAPI DxgkReleaseKmdCall(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID NTAPI DxgkBeginKmdExclusive(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID NTAPI DxgkEndKmdExclusive(_In_ PDXGKRNL_ADAPTER CallAdapter, _In_ BOOLEAN Success) { (void)CallAdapter; (void)Success; }
VOID NTAPI DxgkEnterSchedulerClass(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID NTAPI DxgkLeaveSchedulerClass(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID NTAPI KeFlushQueuedDpcs(VOID) { }

BOOLEAN
DxgkGpuVaRootPageTableNeedsUpdate(
    _In_ PDXGKRNL_ADAPTER CallAdapter,
    _In_ PDXGKRNL_PROCESS CallProcess,
    _In_ PDXGKRNL_CONTEXT Context)
{
    (void)CallAdapter; (void)CallProcess; (void)Context;
    return FALSE;
}

VOID
DxgkContextOrderScheduleReferenced(
    _Inout_ PDXGKRNL_CONTEXT WokenContext)
{
    HOST_CHECK_MSG(WokenContext == &Context, "the held context's stream is woken");
    HOST_CHECK_MSG(WokenContext->PageTableIdleEntry.Flink == NULL, "a woken context can be held again");
    HOST_CHECK_MSG(WokenContext->ReferenceCount == 2, "the waiter list keeps the context alive until it is woken");
    Wakes++;
}

VOID
DxgkDereferenceContext(
    _In_ PDXGKRNL_CONTEXT DereferencedContext)
{
    LONG References = InterlockedDecrement(&DereferencedContext->ReferenceCount);

    HOST_CHECK_MSG(References >= 1, "the waiter list never drops the last context reference");
}

NTSTATUS
NTAPI
KeDelayExecutionThread(
    _In_ KPROCESSOR_MODE Mode,
    _In_ BOOLEAN Alertable,
    _In_opt_ PLARGE_INTEGER Interval)
{
    (void)Mode; (void)Alertable;
    HOST_CHECK_MSG(Interval != NULL, "the idle wait sleeps a bounded slice");
    Delays++;
    HOST_CHECK_MSG(Delays < 8, "the idle wait ends once the address space is idle");
    if (CompleteOnDelay && !IsListEmpty(&Running.ActiveEngineEntry))
    {
        RemoveEntryList(&Running.ActiveEngineEntry);
        InitializeListHead(&Running.ActiveEngineEntry);
    }
    if (FinishDispatchOnDelay && Process.PageTableIdleDispatching != 0)
        Process.PageTableIdleDispatching--;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI ClaimNextPacket(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, DXGMMS2_SCHEDULER_CLAIM_V1 *Claim)
{
    (void)Handle; (void)EngineOrdinal; (void)Claim;
    Claims++;
    return STATUS_NO_MORE_ENTRIES;
}

static NTSTATUS NTAPI MarkPacketReady(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, ULONGLONG PacketCookie)
{
    (void)Handle; (void)EngineOrdinal;
    HOST_CHECK_MSG(PacketCookie == (ULONGLONG)(ULONG_PTR)&Packet, "only the tested packet is marked ready");
    ReadyMarks++;
    return STATUS_SUCCESS;
}

static BOOLEAN NTAPI PeekNextPacket(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, PULONGLONG PacketCookie)
{
    (void)Handle; (void)EngineOrdinal;
    *PacketCookie = 0;
    Kicks++;
    return FALSE;
}

static ULONG NTAPI ReadEngineState(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal)
{
    (void)Handle; (void)EngineOrdinal;
    return VidSchEngineIdle;
}

static NTSTATUS NTAPI QueryEngineStatus(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, DXGMMS2_SCHEDULER_ENGINE_STATUS_V1 *Status)
{
    (void)Handle; (void)EngineOrdinal;
    Status->State = VidSchEngineIdle;
    return STATUS_SUCCESS;
}

static VOID
Setup(VOID)
{
    ULONG Node;

    RtlZeroMemory(&Scheduler, sizeof(Scheduler));
    RtlZeroMemory(Engines, sizeof(Engines));
    RtlZeroMemory(&Packet, sizeof(Packet));
    RtlZeroMemory(&Running, sizeof(Running));
    RtlZeroMemory(&Process, sizeof(Process));
    RtlZeroMemory(&OtherProcess, sizeof(OtherProcess));
    RtlZeroMemory(&Context, sizeof(Context));
    RtlZeroMemory(&OtherContext, sizeof(OtherContext));
    Context.ReferenceCount = 1;
    OtherContext.ReferenceCount = 1;
    Claims = 0;
    ReadyMarks = 0;
    Wakes = 0;
    Kicks = 0;
    Delays = 0;
    CompleteOnDelay = FALSE;
    FinishDispatchOnDelay = FALSE;
    Adapter.KmdCallsBlocked = 0;
    Adapter.VidSchStopping = 0;
    Adapter.VidSchActiveCalls = 0;
    for (Node = 0; Node < NODE_COUNT; Node++)
    {
        Engines[Node].Adapter = &Adapter;
        Engines[Node].Scheduler = &Scheduler;
        Engines[Node].SchedulerOrdinal = Node;
        KeInitializeSpinLock(&Engines[Node].QueueLock);
        InitializeListHead(&Engines[Node].ActivePacketList);
    }
    Scheduler.Engines = Engines;
    Scheduler.EngineCount = NODE_COUNT;
    Scheduler.Initialized = TRUE;
    Scheduler.LifecycleState = VidSchSchedulerRunning;
    Process.Adapter = &Adapter;
    OtherProcess.Adapter = &Adapter;
    KeInitializeSpinLock(&Process.PageTableIdleLock);
    InitializeListHead(&Process.PageTableIdleWaiters);
    KeInitializeSpinLock(&OtherProcess.PageTableIdleLock);
    InitializeListHead(&OtherProcess.PageTableIdleWaiters);
    Device.ProcessRecord = &Process;
    OtherDevice.ProcessRecord = &OtherProcess;

    Packet.VirtualAddressing = TRUE;
    Packet.Device = &Device;
    Packet.Context = &Context;
    Packet.OwnerEngine = &Engines[0];
    Packet.UnboundFence = TRUE;
    Packet.ContextOrderAbortStatus = STATUS_PENDING;
    InitializeListHead(&Packet.ActiveEngineEntry);

    Running.VirtualAddressing = TRUE;
    Running.Device = &Device;
    Running.OwnerEngine = &Engines[1];
    InitializeListHead(&Running.ActiveEngineEntry);
}

int main(void)
{
    NTSTATUS Status;

    Adapter.VidSchContext = &Scheduler;
    Adapter.MiniportContext = &Miniport;
    Adapter.Mms2SchedulerValid = 1;
    Adapter.Mms2SchedulerInterface.ClaimNextPacket = ClaimNextPacket;
    Adapter.Mms2SchedulerInterface.MarkPacketReady = MarkPacketReady;
    Adapter.Mms2SchedulerInterface.PeekNextPacket = PeekNextPacket;
    Adapter.Mms2SchedulerInterface.ReadEngineState = ReadEngineState;
    Adapter.Mms2SchedulerInterface.QueryEngineStatus = QueryEngineStatus;

    Setup();
    Packet.ContextOrderState = VIDSCH_CONTEXT_ORDER_CLAIMED;
    Process.PageTableIdleHold = 1;
    VidSchDispatchClaimedContextOrderPacket(&Packet);
    HOST_CHECK_MSG(Claims == 0, "a held process's claimed work is not handed to the engine");
    HOST_CHECK_MSG(Packet.ContextOrderState == VIDSCH_CONTEXT_ORDER_CLAIMED, "held work keeps its claim for later");
    HOST_CHECK_MSG(Process.PageTableIdleDispatching == 0, "a held dispatch leaves no dispatch in progress");
    HOST_CHECK_MSG(Process.PageTableIdleWaiters.Flink == &Context.PageTableIdleEntry, "held work waits to be woken when the hold ends");
    HOST_CHECK_MSG(Context.ReferenceCount == 2, "a waiting context is referenced");
    VidSchDispatchClaimedContextOrderPacket(&Packet);
    HOST_CHECK_MSG(Context.ReferenceCount == 2 && Process.PageTableIdleWaiters.Blink == &Context.PageTableIdleEntry, "a context waits once however often it is held");
    VidSchReleaseAddressSpace(&Adapter, &Process);
    HOST_CHECK_MSG(Wakes == 1, "the held context is woken when the hold ends");
    HOST_CHECK_MSG(Context.ReferenceCount == 1, "the woken context's reference is dropped");
    HOST_CHECK_MSG(IsListEmpty(&Process.PageTableIdleWaiters), "no context waits after the hold ends");

    Setup();
    Packet.ContextOrderState = VIDSCH_CONTEXT_ORDER_CLAIMED;
    VidSchDispatchClaimedContextOrderPacket(&Packet);
    HOST_CHECK_MSG(Claims == 1, "work of a process that is not held goes to the engine");
    HOST_CHECK_MSG(Process.PageTableIdleDispatching == 0, "the dispatch is no longer in progress once it returns");

    Setup();
    Packet.ContextOrderState = VIDSCH_CONTEXT_ORDER_SUBMITTED;
    Packet.ContextOrderOperation = (PVOID)&Packet;
    Packet.ContextOrderResubmissionPending = 1;
    Process.PageTableIdleHold = 1;
    HOST_CHECK_MSG(!VidSchDispatchContextOrderPacketResubmission(&Packet), "a held process's preempted work is not resubmitted");
    HOST_CHECK_MSG(Claims == 0, "held resubmission does not claim the engine");
    HOST_CHECK_MSG(Process.PageTableIdleDispatching == 0, "a held resubmission leaves no dispatch in progress");

    Setup();
    Packet.ContextOrderState = VIDSCH_CONTEXT_ORDER_ADMITTED;
    Process.PageTableIdleHold = 1;
    HOST_CHECK_MSG(!VidSchIsContextOrderPacketDispatchable(&Packet), "a held process's work is not dispatchable");
    HOST_CHECK_MSG(ReadyMarks == 0, "held work is never marked ready, so it cannot block other work");

    Setup();
    Packet.ContextOrderState = VIDSCH_CONTEXT_ORDER_ADMITTED;
    (void)VidSchIsContextOrderPacketDispatchable(&Packet);
    HOST_CHECK_MSG(ReadyMarks == 1, "work of a process that is not held is marked ready");

    Setup();
    Packet.ContextOrderState = VIDSCH_CONTEXT_ORDER_ADMITTED;
    Packet.Device = &OtherDevice;
    Packet.Context = &OtherContext;
    Process.PageTableIdleHold = 1;
    (void)VidSchIsContextOrderPacketDispatchable(&Packet);
    HOST_CHECK_MSG(ReadyMarks == 1, "another process's work is not held");
    HOST_CHECK_MSG(OtherContext.PageTableIdleEntry.Flink == NULL, "another process's context does not wait");

    Setup();
    Status = VidSchIdleAddressSpace(&Adapter, &Process);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "an address space with no work is idle at once");
    HOST_CHECK_MSG(Delays == 0, "an idle address space is not waited for");
    HOST_CHECK_MSG(Process.PageTableIdleHold == 1, "the address space stays held after the wait");
    VidSchReleaseAddressSpace(&Adapter, &Process);
    HOST_CHECK_MSG(Process.PageTableIdleHold == 0, "the hold ends");
    HOST_CHECK_MSG(Wakes == 0, "nothing is woken when no work was held");

    Setup();
    InsertTailList(&Engines[1].ActivePacketList, &Running.ActiveEngineEntry);
    CompleteOnDelay = TRUE;
    Status = VidSchIdleAddressSpace(&Adapter, &Process);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the address space becomes idle");
    HOST_CHECK_MSG(Delays == 1, "the wait lasts until the process's running work completes");
    VidSchReleaseAddressSpace(&Adapter, &Process);

    Setup();
    Running.Device = &OtherDevice;
    InsertTailList(&Engines[1].ActivePacketList, &Running.ActiveEngineEntry);
    Status = VidSchIdleAddressSpace(&Adapter, &Process);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Delays == 0, "another process's running work does not delay the update");
    VidSchReleaseAddressSpace(&Adapter, &Process);

    Setup();
    Process.PageTableIdleDispatching = 1;
    FinishDispatchOnDelay = TRUE;
    Status = VidSchIdleAddressSpace(&Adapter, &Process);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the address space becomes idle after a dispatch in progress");
    HOST_CHECK_MSG(Delays == 1, "a dispatch already past the hold check is waited for");
    VidSchReleaseAddressSpace(&Adapter, &Process);

    Setup();
    InsertTailList(&Engines[1].ActivePacketList, &Running.ActiveEngineEntry);
    Adapter.KmdCallsBlocked = 1;
    Status = VidSchIdleAddressSpace(&Adapter, &Process);
    HOST_CHECK_MSG(Status == STATUS_DELETE_PENDING, "a reset in progress ends the wait so the flush waits the reset out");
    HOST_CHECK_MSG(Process.PageTableIdleHold == 0, "a failed wait leaves no hold");

    Setup();
    Status = VidSchIdleAddressSpace(&Adapter, &Process);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the first flush holds the address space");
    Status = VidSchIdleAddressSpace(&Adapter, &Process);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "a second flush holds it too");
    Packet.ContextOrderState = VIDSCH_CONTEXT_ORDER_CLAIMED;
    VidSchDispatchClaimedContextOrderPacket(&Packet);
    HOST_CHECK_MSG(Claims == 0, "work is held while either flush holds the address space");
    VidSchReleaseAddressSpace(&Adapter, &Process);
    HOST_CHECK_MSG(Wakes == 0, "held work stays held while another flush holds the address space");
    VidSchReleaseAddressSpace(&Adapter, &Process);
    HOST_CHECK_MSG(Wakes == 1, "held work is woken once the last hold ends");
    HOST_CHECK_MSG(IsListEmpty(&Process.PageTableIdleWaiters), "the wake request is consumed");

    Setup();
    Status = VidSchIdleAddressSpace(&Adapter, &Process);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "the flush holds the address space");
    Packet.ContextOrderState = VIDSCH_CONTEXT_ORDER_CLAIMED;
    VidSchDispatchClaimedContextOrderPacket(&Packet);
    HOST_CHECK_MSG(Claims == 0, "work on the paging engine is held while the update is built");
    VidSchOpenAddressSpaceEngine(&Adapter, &Process, 0);
    HOST_CHECK_MSG(Wakes == 1, "work held on the paging engine is woken once the update is queued");
    HOST_CHECK_MSG(Process.PageTableIdleHold == 1, "the address space stays held while the update runs");
    Claims = 0;
    VidSchDispatchClaimedContextOrderPacket(&Packet);
    HOST_CHECK_MSG(Claims == 1, "work on the paging engine runs in order with the queued update");
    Packet.OwnerEngine = &Engines[1];
    Packet.ContextOrderState = VIDSCH_CONTEXT_ORDER_CLAIMED;
    VidSchDispatchClaimedContextOrderPacket(&Packet);
    HOST_CHECK_MSG(Claims == 1, "work on another engine stays held until the update completes");
    VidSchReleaseAddressSpace(&Adapter, &Process);
    HOST_CHECK_MSG(Wakes == 2 && Process.PageTableIdleOpenEngine == NULL, "the end of the hold wakes the rest and closes the paging engine");
    return HOST_CHECK_DONE();
}
