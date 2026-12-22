/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Work another program submits while an engine is reset waits for the reset instead of failing
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include "drivers/directx/dxgkrnl/vidsch.c"
#include <hostrt.h>

#define NODE_COUNT 2
#define CLAIM_TOKEN 7

DPT_BANK g_DxgPresentTrace;
volatile LONG64 DxgkDiagGlobalSequence;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static VIDSCH_CONTEXT Scheduler;
static VIDSCH_ENGINE Engines[NODE_COUNT];
static DXGKRNL_PROCESS Process;
static DXGKRNL_DEVICE Device;
static DXGKRNL_CONTEXT Context;
static VIDSCH_DMA_PACKET Packet;
static ULONG Claims, Submits, Completions, Commits, QueuedKicks, ActiveCalls, Refusals;
static NTSTATUS CompletionStatus, CommitStatus;
static BOOLEAN ClaimAvailable, ResetEndsOnRefusal;

static BOOLEAN
Admit(VOID)
{
    if (Adapter.KmdCallsBlocked != 0)
    {
        Refusals++;
        if (ResetEndsOnRefusal && Refusals == 2)
            Adapter.KmdCallsBlocked = 0;
        return FALSE;
    }
    ActiveCalls++;
    return TRUE;
}

BOOLEAN NTAPI DxgkAcquireKmdCall(_In_ PDXGKRNL_ADAPTER CallAdapter) { HOST_CHECK(CallAdapter == &Adapter); return Admit(); }
BOOLEAN NTAPI DxgkAcquireKmdCallForDispatch(_In_ PDXGKRNL_ADAPTER CallAdapter) { HOST_CHECK(CallAdapter == &Adapter); return Admit(); }
VOID NTAPI DxgkReleaseKmdCall(_In_ PDXGKRNL_ADAPTER CallAdapter) { HOST_CHECK(CallAdapter == &Adapter); HOST_CHECK(ActiveCalls != 0); ActiveCalls--; }
VOID NTAPI DxgkEnterSchedulerClass(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID NTAPI DxgkLeaveSchedulerClass(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID NTAPI DxgkQueueEngineKick(_In_ PDXGKRNL_ADAPTER CallAdapter) { HOST_CHECK(CallAdapter == &Adapter); QueuedKicks++; }
VOID NTAPI DxgkPublishSubmittedFence(_In_ PDXGKRNL_ADAPTER CallAdapter, _In_ ULONG NodeOrdinal, _In_ ULONG FenceId) { (void)CallAdapter; (void)NodeOrdinal; (void)FenceId; }
VOID NTAPI KeFlushQueuedDpcs(VOID) { }
VOID NTAPI DxgkRetireCompletedDmaBuffers(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; }
VOID DxgkNodeStatsCoreOpen(_Inout_ PDXGK_NODE_STATS Stats, _In_ ULONG PacketType, _In_ LONG64 Now) { (void)Stats; (void)PacketType; (void)Now; }
VOID DxgkNodeStatsCoreClose(_Inout_ PDXGK_NODE_STATS Stats, _In_ ULONG PacketType, _In_ LONG64 Now) { (void)Stats; (void)PacketType; (void)Now; }
LONG64 DxgkNodeStatsCoreRunningTicks(_In_ const DXGK_NODE_STATS *Stats, _In_ LONG64 Now) { (void)Stats; (void)Now; return 0; }
BOOLEAN DxgkCapsCoreInterfaceVersionAtLeast(_In_ ULONG InterfaceVersion, _In_ ULONG MinimumLevel) { (void)InterfaceVersion; (void)MinimumLevel; return TRUE; }
VOID DxgPresentTracePacket(ULONG Pid, ULONG Node, ULONG Fence, DPT_SCOPE Queue, DPT_SCOPE Dispatch, BOOLEAN Complete, ULONGLONG Visit, ULONGLONG Claim, ULONGLONG RootTicks) { (void)Pid; (void)Node; (void)Fence; (void)Queue; (void)Dispatch; (void)Complete; (void)Visit; (void)Claim; (void)RootTicks; }

BOOLEAN
DxgkGpuVaRootPageTableNeedsUpdate(
    _In_ PDXGKRNL_ADAPTER CallAdapter,
    _In_ PDXGKRNL_PROCESS CallProcess,
    _In_ PDXGKRNL_CONTEXT CallContext)
{
    (void)CallAdapter; (void)CallProcess; (void)CallContext;
    return FALSE;
}

VOID
DxgkContextOrderAbortPacket(
    _Inout_ PVIDSCH_DMA_PACKET AbortedPacket,
    _In_ NTSTATUS AbortStatus)
{
    HOST_CHECK(AbortedPacket == &Packet);
    HOST_CHECK(!NT_SUCCESS(AbortStatus));
}

NTSTATUS
DxgkGpuVaSetRootPageTable(
    _In_ PDXGKRNL_ADAPTER CallAdapter,
    _In_ PDXGKRNL_PROCESS CallProcess,
    _In_ PDXGKRNL_CONTEXT CallContext)
{
    HOST_CHECK(CallAdapter == &Adapter && CallProcess == &Process && CallContext == &Context);
    return STATUS_SUCCESS;
}

VOID
DxgkContextOrderCommitPacket(
    _Inout_ PVIDSCH_DMA_PACKET CommittedPacket,
    _In_ NTSTATUS SubmissionStatus)
{
    HOST_CHECK(CommittedPacket == &Packet);
    Commits++;
    CommitStatus = SubmissionStatus;
}

VOID
DxgkContextOrderScheduleReferenced(
    _Inout_ PDXGKRNL_CONTEXT WokenContext)
{
    HOST_CHECK(WokenContext == &Context);
}

static NTSTATUS APIENTRY
SubmitCommandVirtual(
    _In_ CONST HANDLE hAdapter,
    _In_ CONST DXGKARG_SUBMITCOMMANDVIRTUAL *pSubmitCommandVirtual)
{
    (void)hAdapter;
    HOST_CHECK_MSG(Adapter.KmdCallsBlocked == 0, "nothing reaches the driver while its calls are blocked for a reset");
    HOST_CHECK(pSubmitCommandVirtual->SubmissionFenceId == Packet.SubmissionFenceId);
    Submits++;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
ClaimNextPacket(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, DXGMMS2_SCHEDULER_CLAIM_V1 *Claim)
{
    (void)Handle;
    if (!ClaimAvailable || EngineOrdinal != 0)
        return STATUS_NO_MORE_ENTRIES;
    ClaimAvailable = FALSE;
    Claims++;
    Claim->PacketCookie = (ULONGLONG)(ULONG_PTR)&Packet;
    Claim->ClaimToken = CLAIM_TOKEN;
    Claim->SubmissionFenceId = 41;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
CompleteDispatch(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, ULONGLONG ClaimToken, NTSTATUS Status)
{
    (void)Handle;
    HOST_CHECK(EngineOrdinal == 0);
    HOST_CHECK_MSG(ClaimToken == CLAIM_TOKEN, "the claim handed out is the one completed");
    Completions++;
    CompletionStatus = Status;
    if (NT_SUCCESS(Status) && Submits == 0)
        ClaimAvailable = TRUE;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI PublishDispatch(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, ULONGLONG ClaimToken) { (void)Handle; (void)EngineOrdinal; (void)ClaimToken; return STATUS_SUCCESS; }
static NTSTATUS NTAPI DrainRetirements(DXGMMS2_SCHEDULER_HANDLE Handle, DXGMMS2_SCHEDULER_RETIREMENT_V1 *Records, ULONG Capacity, PULONG Count) { (void)Handle; (void)Records; (void)Capacity; *Count = 0; return STATUS_SUCCESS; }
static BOOLEAN NTAPI PeekNextPacket(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, PULONGLONG PacketCookie) { (void)Handle; (void)EngineOrdinal; *PacketCookie = 0; return FALSE; }
static ULONG NTAPI ReadEngineState(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal) { (void)Handle; (void)EngineOrdinal; return VidSchEngineIdle; }

static NTSTATUS NTAPI
QueryEngineStatus(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, DXGMMS2_SCHEDULER_ENGINE_STATUS_V1 *Status)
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
    RtlZeroMemory(&Process, sizeof(Process));
    RtlZeroMemory(&Device, sizeof(Device));
    RtlZeroMemory(&Context, sizeof(Context));
    Claims = Submits = Completions = Commits = QueuedKicks = ActiveCalls = Refusals = 0;
    CompletionStatus = CommitStatus = STATUS_PENDING;
    ClaimAvailable = TRUE;
    ResetEndsOnRefusal = FALSE;
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.MiniportCallbacksValid = 1;
    Adapter.KmdCallsBlocked = 0;
    Adapter.DeviceFailed = 0;
    Adapter.RundownStarted = 0;
    Adapter.RemoveRundownStarted = 0;
    Adapter.SubmitDmaStopping = 0;
    Adapter.VidSchStopping = 0;
    Adapter.VidSchActiveCalls = 0;
    for (Node = 0; Node < NODE_COUNT; Node++)
    {
        Engines[Node].Adapter = &Adapter;
        Engines[Node].Scheduler = &Scheduler;
        Engines[Node].SchedulerOrdinal = Node;
        KeInitializeSpinLock(&Engines[Node].QueueLock);
        InitializeListHead(&Engines[Node].ActivePacketList);
        KeInitializeEvent(&Engines[Node].CompletionEvent, NotificationEvent, FALSE);
    }
    Scheduler.Engines = Engines;
    Scheduler.EngineCount = NODE_COUNT;
    Scheduler.Initialized = TRUE;
    Scheduler.LifecycleState = VidSchSchedulerRunning;
    Process.Adapter = &Adapter;
    KeInitializeSpinLock(&Process.PageTableIdleLock);
    InitializeListHead(&Process.PageTableIdleWaiters);
    Device.Adapter = &Adapter;
    Device.ProcessRecord = &Process;
    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    Context.Device = &Device;
    Context.ReferenceCount = 1;

    Packet.VirtualAddressing = TRUE;
    Packet.Device = &Device;
    Packet.Context = &Context;
    Packet.OwnerEngine = &Engines[0];
    Packet.ReferenceCount = 1;
    Packet.ContextOrderOperation = (PVOID)&Packet;
    Packet.ContextOrderState = VIDSCH_CONTEXT_ORDER_CLAIMED;
    Packet.ContextOrderAbortStatus = STATUS_PENDING;
    InitializeListHead(&Packet.ActiveEngineEntry);
}

static VOID
CheckWaitsForReset(PCSTR Case)
{
    HOST_CHECK_MSG(Submits == 0, "%s: the work is not submitted while the reset runs", Case);
    HOST_CHECK_MSG(Completions == 1 && NT_SUCCESS(CompletionStatus), "%s: the work is put back in its queue, not failed (0x%08lX)", Case, (unsigned long)CompletionStatus);
    HOST_CHECK_MSG(Commits == 0, "%s: the program is not told its work failed", Case);
    HOST_CHECK_MSG(Packet.ContextOrderState == VIDSCH_CONTEXT_ORDER_CLAIMED, "%s: the work keeps its turn for after the reset", Case);
    HOST_CHECK_MSG(!Packet.Kicked, "%s: the work is not marked as given to the engine", Case);
    HOST_CHECK_MSG(Packet.SchedulerClaimToken == 0, "%s: the returned claim is forgotten", Case);
    HOST_CHECK_MSG(Device.ExecutionState == D3DKMT_DEVICEEXECUTION_ACTIVE, "%s: the program's device stays usable", Case);
    HOST_CHECK_MSG(ActiveCalls == 0, "%s: no driver call is left open", Case);
}

int main(void)
{
    Adapter.VidSchContext = &Scheduler;
    Adapter.MiniportContext = &Miniport;
    Miniport.InitData.s.DxgkDdiSubmitCommandVirtual = SubmitCommandVirtual;
    Adapter.Mms2SchedulerValid = 1;
    Adapter.Mms2SchedulerInterface.ClaimNextPacket = ClaimNextPacket;
    Adapter.Mms2SchedulerInterface.CompleteDispatch = CompleteDispatch;
    Adapter.Mms2SchedulerInterface.PublishDispatch = PublishDispatch;
    Adapter.Mms2SchedulerInterface.DrainRetirements = DrainRetirements;
    Adapter.Mms2SchedulerInterface.PeekNextPacket = PeekNextPacket;
    Adapter.Mms2SchedulerInterface.ReadEngineState = ReadEngineState;
    Adapter.Mms2SchedulerInterface.QueryEngineStatus = QueryEngineStatus;

    Setup();
    VidSchDispatchClaimedContextOrderPacket(&Packet);
    HOST_CHECK_MSG(Claims == 1 && Submits == 1, "work is submitted when no reset runs");
    HOST_CHECK_MSG(Commits == 1 && CommitStatus == STATUS_SUCCESS, "the submitted work is committed");
    HOST_CHECK(ActiveCalls == 0);

    Setup();
    Adapter.KmdCallsBlocked = 1;
    VidSchDispatchClaimedContextOrderPacket(&Packet);
    CheckWaitsForReset("an engine reset in progress");
    HOST_CHECK_MSG(QueuedKicks == 0, "the end of the reset, not this refusal, restarts the engine");
    Adapter.KmdCallsBlocked = 0;
    VidSchDispatchClaimedContextOrderPacket(&Packet);
    HOST_CHECK_MSG(Submits == 1 && Commits == 1 && CommitStatus == STATUS_SUCCESS, "the work is submitted once the reset ends");

    Setup();
    Adapter.KmdCallsBlocked = 1;
    ResetEndsOnRefusal = TRUE;
    VidSchDispatchClaimedContextOrderPacket(&Packet);
    HOST_CHECK(Refusals == 2);
    CheckWaitsForReset("a reset that ends right after the refusal");
    HOST_CHECK_MSG(QueuedKicks == 1, "work refused just as the reset ended restarts the engine itself");

    Setup();
    Adapter.KmdCallsBlocked = 1;
    Adapter.RemoveRundownStarted = 1;
    VidSchDispatchClaimedContextOrderPacket(&Packet);
    HOST_CHECK_MSG(Submits == 0 && Completions == 1 && !NT_SUCCESS(CompletionStatus), "work of an adapter being removed still fails");

    Setup();
    Adapter.KmdCallsBlocked = 1;
    Adapter.DeviceFailed = 1;
    VidSchDispatchClaimedContextOrderPacket(&Packet);
    HOST_CHECK_MSG(Submits == 0 && Completions == 1 && !NT_SUCCESS(CompletionStatus), "work of a failed adapter still fails");
    return HOST_CHECK_DONE();
}
